#include "GltfLoader.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <vector>

#include <cgltf.h>
#include <meshoptimizer.h>

/*
    Pipeline:

    1. parse the file, load the buffers it refers to and validate it, which is
       what makes the unchecked accessor reads below safe,
    2. decompress the buffers that need it,
    3. walk the node hierarchy and list every primitive to draw together with its
       transform,
    4. append all of them to one mesh.
*/

namespace GltfLoader {

namespace {

/** Column-major 4x4 matrix, as cgltf has it */
struct Matrix {
    float m[16];
};

struct Instance {
    const cgltf_primitive* primitive;
    Matrix transform;
};

const char* describe(cgltf_result result) {
    switch(result) {
        case cgltf_result_data_too_short: return "the file is cut off";
        case cgltf_result_unknown_format: return "it is not a glTF file";
        case cgltf_result_invalid_json: return "its JSON is damaged";
        case cgltf_result_file_not_found: return "cannot open it";
        case cgltf_result_out_of_memory: return "not enough memory";
        case cgltf_result_legacy_gltf: return "glTF 1.0 is not supported";
        default: return "the file is damaged";
    }
}

/** @brief Name of a required feature this loader lacks, or @cpp nullptr @ce
 *
 * Only the ones that affect geometry; an unknown material extension is no reason
 * to refuse a file.
 */
const char* unsupportedExtension(const cgltf_data& data) {
    for(std::size_t i = 0; i != data.extensions_required_count; ++i)
        for(const char* const name: {"KHR_draco_mesh_compression", "EXT_mesh_gpu_instancing"})
            if(std::strcmp(data.extensions_required[i], name) == 0) return name;
    return nullptr;
}

/** @brief Decompresses all buffer views compressed with meshoptimizer
 *
 * The result goes where cgltf looks for it, and cgltf also frees it.
 */
bool decompress(cgltf_data& data) {
    for(std::size_t i = 0; i != data.buffer_views_count; ++i) {
        cgltf_buffer_view& view = data.buffer_views[i];
        if(!view.has_meshopt_compression) continue;

        const cgltf_meshopt_compression& compression = view.meshopt_compression;
        if(!compression.buffer->data) return false;
        const unsigned char* const source =
            static_cast<const unsigned char*>(compression.buffer->data) + compression.offset;
        const std::size_t count = compression.count, stride = compression.stride;
        void* const output = std::malloc(std::max<std::size_t>(count*stride, 1));
        if(!output) return false;
        view.data = output;

        int result = -1;
        switch(compression.mode) {
            case cgltf_meshopt_compression_mode_attributes:
                result = meshopt_decodeVertexBuffer(output, count, stride, source, compression.size);
                break;
            case cgltf_meshopt_compression_mode_triangles:
                result = meshopt_decodeIndexBuffer(output, count, stride, source, compression.size);
                break;
            case cgltf_meshopt_compression_mode_indices:
                result = meshopt_decodeIndexSequence(output, count, stride, source, compression.size);
                break;
            default: break;
        }
        if(result != 0) return false;

        switch(compression.filter) {
            case cgltf_meshopt_compression_filter_octahedral:
                meshopt_decodeFilterOct(output, count, stride);
                break;
            case cgltf_meshopt_compression_filter_quaternion:
                meshopt_decodeFilterQuat(output, count, stride);
                break;
            case cgltf_meshopt_compression_filter_exponential:
                meshopt_decodeFilterExp(output, count, stride);
                break;
            case cgltf_meshopt_compression_filter_color:
                meshopt_decodeFilterColor(output, count, stride);
                break;
            default: break;
        }
    }
    return true;
}

bool isTriangles(const cgltf_primitive& primitive) {
    return primitive.type == cgltf_primitive_type_triangles ||
           primitive.type == cgltf_primitive_type_triangle_strip ||
           primitive.type == cgltf_primitive_type_triangle_fan;
}

/** @brief Lists what the default scene draws
 *
 * Files don't have to say which scene that is, or have any; the first scene, or
 * all nodes, are used then.
 */
std::vector<Instance> collectInstances(const cgltf_data& data) {
    std::vector<const cgltf_node*> pending;
    if(const cgltf_scene* const scene = data.scene ? data.scene :
                                        data.scenes_count ? data.scenes : nullptr) {
        pending.assign(scene->nodes, scene->nodes + scene->nodes_count);
    } else {
        for(std::size_t i = 0; i != data.nodes_count; ++i)
            if(!data.nodes[i].parent) pending.push_back(data.nodes + i);
    }
    /* Taken from the back below, so this keeps the order of the file */
    std::reverse(pending.begin(), pending.end());

    std::vector<Instance> instances;
    while(!pending.empty()) {
        const cgltf_node* const node = pending.back();
        pending.pop_back();
        for(std::size_t i = node->children_count; i != 0; --i)
            pending.push_back(node->children[i - 1]);
        if(!node->mesh) continue;

        Instance instance;
        cgltf_node_transform_world(node, instance.transform.m);
        for(std::size_t i = 0; i != node->mesh->primitives_count; ++i) {
            instance.primitive = node->mesh->primitives + i;
            if(isTriangles(*instance.primitive)) instances.push_back(instance);
        }
    }
    return instances;
}

/** Accessor of the given attribute if it has data in the expected shape */
const cgltf_accessor* findAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type,
                                    cgltf_type shape) {
    const cgltf_accessor* const accessor = cgltf_find_accessor(&primitive, type, 0);
    return accessor && accessor->type == shape && accessor->count &&
        (accessor->buffer_view || accessor->is_sparse) ? accessor : nullptr;
}

/** @brief Reads @p accessor to the end of @p values
 *
 * Integer and normalized formats are converted to floats.
 */
template<class T> bool appendAttribute(const cgltf_accessor& accessor, std::vector<T>& values) {
    const std::size_t offset = values.size();
    values.resize(offset + accessor.count);
    const std::size_t floatCount = accessor.count*(sizeof(T)/sizeof(float));
    return cgltf_accessor_unpack_floats(&accessor, &values[offset].x, floatCount) == floatCount;
}

void transformPositions(const Matrix& transform, Vec3* values, std::size_t count) {
    const float* const m = transform.m;
    for(std::size_t i = 0; i != count; ++i) {
        const Vec3 v = values[i];
        values[i] = {m[0]*v.x + m[4]*v.y + m[8]*v.z + m[12],
                     m[1]*v.x + m[5]*v.y + m[9]*v.z + m[13],
                     m[2]*v.x + m[6]*v.y + m[10]*v.z + m[14]};
    }
}

/** Normals need the inverse transpose to stay perpendicular under uneven scale.
    That equals the cofactor matrix up to a scale, which normalizing removes. */
void transformNormals(const Matrix& transform, Vec3* values, std::size_t count) {
    const float* const m = transform.m;
    const Vec3 x{m[0], m[1], m[2]}, y{m[4], m[5], m[6]}, z{m[8], m[9], m[10]};
    Vec3 a = cross(y, z), b = cross(z, x), c = cross(x, y);
    /* Mirroring flips the cofactors */
    if(x.x*a.x + x.y*a.y + x.z*a.z < 0.0f) {
        a = Vec3{} - a;
        b = Vec3{} - b;
        c = Vec3{} - c;
    }
    for(std::size_t i = 0; i != count; ++i) {
        const Vec3 v = values[i];
        const Vec3 normal{a.x*v.x + b.x*v.y + c.x*v.z,
                          a.y*v.x + b.y*v.y + c.y*v.z,
                          a.z*v.x + b.z*v.y + c.z*v.z};
        /* Zero stays zero and has the vertex drawn flat-shaded */
        const float l = length(normal);
        values[i] = l > 0.0f ? normal/l : Vec3{};
    }
}

/** @brief Appends the triangles of @p primitive to @p output
 *
 * Expects the indices as they are in the file and adds @p vertexOffset to them.
 * Returns how many triangles had to be dropped.
 */
std::uint32_t appendTriangles(cgltf_primitive_type type, const std::vector<std::uint32_t>& indices,
                              std::size_t vertexCount, std::uint32_t vertexOffset,
                              std::vector<std::uint32_t>& output) {
    std::uint32_t dropped = 0;
    const auto add = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        if(a >= vertexCount || b >= vertexCount || c >= vertexCount) {
            ++dropped;
            return;
        }
        output.push_back(a + vertexOffset);
        output.push_back(b + vertexOffset);
        output.push_back(c + vertexOffset);
    };

    if(type == cgltf_primitive_type_triangles) {
        for(std::size_t i = 2; i < indices.size(); i += 3)
            add(indices[i - 2], indices[i - 1], indices[i]);
    } else if(type == cgltf_primitive_type_triangle_strip) {
        /* Every other triangle of a strip runs the other way around */
        for(std::size_t i = 2; i < indices.size(); ++i)
            add(indices[i - 2], indices[i - 1 + i % 2], indices[i - i % 2]);
    } else {
        for(std::size_t i = 2; i < indices.size(); ++i)
            add(indices[0], indices[i - 1], indices[i]);
    }
    return dropped;
}

}  // namespace

std::optional<Mesh> loadGltf(const std::string& filename, std::string& error,
                             std::uint32_t& invalidFaces) {
    invalidFaces = 0;
    const auto fail = [&](const std::string& reason) {
        error = "Cannot load " + filename + ": " + reason;
        return std::nullopt;
    };

    const cgltf_options options{};
    cgltf_data* parsed = nullptr;
    cgltf_result result = cgltf_parse_file(&options, filename.c_str(), &parsed);
    if(result != cgltf_result_success) return fail(describe(result));
    const std::unique_ptr<cgltf_data, void(*)(cgltf_data*)> data{parsed, cgltf_free};

    if(const char* const name = unsupportedExtension(*data))
        return fail(std::string{"it uses "} + name + ", which is not supported");

    result = cgltf_load_buffers(&options, data.get(), filename.c_str());
    if(result != cgltf_result_success) {
        /* Usually a .gltf that was copied without its .bin, so say which one */
        for(std::size_t i = 0; i != data->buffers_count; ++i) {
            const cgltf_buffer& buffer = data->buffers[i];
            if(!buffer.data && buffer.uri && std::strncmp(buffer.uri, "data:", 5) != 0)
                return fail("its data file " + std::string{buffer.uri} +
                    (result == cgltf_result_file_not_found ? " is missing" : " is damaged"));
        }
        return fail(describe(result));
    }
    result = cgltf_validate(data.get());
    if(result != cgltf_result_success) return fail(describe(result));

    try {
        if(!decompress(*data)) return fail("its compressed data is damaged");

        const std::vector<Instance> instances = collectInstances(*data);

        /* Reserving everything up front avoids holding two copies of a big mesh
           while the arrays grow */
        std::size_t vertexCount = 0, indexCount = 0;
        for(const Instance& instance: instances) {
            const cgltf_accessor* const positions = findAttribute(*instance.primitive,
                cgltf_attribute_type_position, cgltf_type_vec3);
            if(!positions) continue;
            const std::size_t count = instance.primitive->indices ?
                instance.primitive->indices->count : positions->count;
            vertexCount += positions->count;
            indexCount += instance.primitive->type == cgltf_primitive_type_triangles ?
                count : count*3;
        }
        if(vertexCount > ~std::uint32_t{}) return fail("it has too many vertices");

        Mesh mesh;
        mesh.positions.reserve(vertexCount);
        mesh.indices.reserve(indexCount);
        std::vector<std::uint32_t> indices;
        for(const Instance& instance: instances) {
            const cgltf_primitive& primitive = *instance.primitive;
            const cgltf_accessor* const positions = findAttribute(primitive,
                cgltf_attribute_type_position, cgltf_type_vec3);
            if(!positions) continue;

            const std::size_t offset = mesh.positions.size();
            if(!appendAttribute(*positions, mesh.positions)) return fail("its positions are damaged");
            transformPositions(instance.transform, &mesh.positions[offset], positions->count);

            /* Primitives without an attribute the others have get zeros. Also
               done below for the ones at the end. */
            if(const cgltf_accessor* const normals = findAttribute(primitive,
                cgltf_attribute_type_normal, cgltf_type_vec3)) {
                mesh.normals.reserve(vertexCount);
                mesh.normals.resize(offset);
                if(!appendAttribute(*normals, mesh.normals)) return fail("its normals are damaged");
                transformNormals(instance.transform, &mesh.normals[offset], normals->count);
            }
            if(const cgltf_accessor* const textureCoordinates = findAttribute(primitive,
                cgltf_attribute_type_texcoord, cgltf_type_vec2)) {
                mesh.textureCoordinates.reserve(vertexCount);
                mesh.textureCoordinates.resize(offset);
                if(!appendAttribute(*textureCoordinates, mesh.textureCoordinates))
                    return fail("its texture coordinates are damaged");
            }

            if(primitive.indices) {
                indices.resize(primitive.indices->count);
                if(cgltf_accessor_unpack_indices(primitive.indices, indices.data(),
                    sizeof(indices[0]), indices.size()) != indices.size())
                    return fail("its indices are damaged");
            } else {
                indices.resize(positions->count);
                for(std::size_t i = 0; i != indices.size(); ++i) indices[i] = std::uint32_t(i);
            }
            invalidFaces += appendTriangles(primitive.type, indices, positions->count,
                std::uint32_t(offset), mesh.indices);
        }
        if(!mesh.normals.empty()) mesh.normals.resize(mesh.positions.size());
        if(!mesh.textureCoordinates.empty())
            mesh.textureCoordinates.resize(mesh.positions.size());

        if(mesh.indices.empty()) return fail("it has no triangles");
        return mesh;

    } catch(const std::exception& e) {
        return fail(e.what());
    }
}

}  // namespace GltfLoader
