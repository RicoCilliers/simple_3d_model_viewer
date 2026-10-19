#include "FbxLoader.h"

#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <ufbx.h>

#include <Corrade/Containers/Array.h>
#include <Corrade/Containers/ArrayView.h>

#include <Magnum/Math/Functions.h>
#include <Magnum/Math/Vector2.h>
#include <Magnum/Math/Vector3.h>
#include <Magnum/Trade/MeshData.h>

/*
    Pipeline:

    1. load the file with ufbx, asking for a Y-up right-handed scene and for
       normals to be generated where the file has none,
    2. iterate the scene's nodes rather than its meshes, so a mesh instanced by
       several nodes is emitted once per instance with that node's transform
       baked in,
    3. flatten every mesh into shared position/normal/UV/index arrays, welding
       corners that agree on all three attributes,
    4. pack everything into a Trade::MeshData, the same way ObjLoader does.

    FBX is a scene format, but this viewer draws a single mesh with a fixed
    material, so the scene is flattened instead of kept as a hierarchy.
    Materials, skinning and animation are ignored.
*/

using namespace Magnum;

namespace FbxLoader {

namespace {

Vector3 vector3(const ufbx_vec3& v) {
    return Vector3{v.x, v.y, v.z};
}

Vector2 vector2(const ufbx_vec2& v) {
    return Vector2{v.x, v.y};
}

}  // namespace

Containers::Optional<Trade::MeshData> loadFbx(const std::string& filename, std::string& error) {
    ufbx_load_opts options{};
    /* Y-up right-handed, like the OBJ path and the viewer's camera expect --
       without this a Z-up FBX arrives lying on its side. Missing normals are
       generated so every mesh has them. */
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.generate_missing_normals = true;

    ufbx_error loadError;
    ufbx_scene* scene = ufbx_load_file(filename.c_str(), &options, &loadError);
    if(!scene) {
        error = "Cannot load " + filename + ": " + loadError.description.data;
        return {};
    }

    std::vector<Vector3> positions;
    std::vector<Vector3> normals;
    std::vector<Vector2> textureCoordinates;
    std::vector<UnsignedInt> indices;
    bool hasTextureCoordinates = false;

    /* Nodes, not meshes: a mesh instanced by several nodes is emitted once per
       instance, each with that node's transform baked in. */
    for(std::size_t n = 0; n != scene->nodes.count; ++n) {
        const ufbx_node* node = scene->nodes.data[n];
        const ufbx_mesh* mesh = node->mesh;
        if(!mesh || !mesh->num_indices) continue;

        /* Weld corners that agree on position, normal and UV. ufbx gives each
           attribute its own value index, so those three make a stable key --
           the same trick the OBJ loader uses with its parsed indices. */
        std::map<std::tuple<UnsignedInt, UnsignedInt, UnsignedInt>, UnsignedInt> unique;
        std::vector<UnsignedInt> faceVertexToVertex(mesh->num_indices);
        for(std::size_t i = 0; i != mesh->num_indices; ++i) {
            const std::tuple<UnsignedInt, UnsignedInt, UnsignedInt> key{
                mesh->vertex_position.indices.data[i],
                mesh->vertex_normal.exists ? mesh->vertex_normal.indices.data[i] : 0u,
                mesh->vertex_uv.exists ? mesh->vertex_uv.indices.data[i] : 0u};
            auto found = unique.find(key);
            if(found == unique.end()) {
                found = unique.emplace(key, UnsignedInt(positions.size())).first;

                /* Bake the node transform, so every mesh ends up in one space */
                positions.push_back(vector3(ufbx_transform_position(&node->geometry_to_world,
                    ufbx_get_vertex_vec3(&mesh->vertex_position, i))));

                /* generate_missing_normals guarantees normals exist; the
                   fallback just keeps a malformed file from crashing */
                const Vector3 normal = mesh->vertex_normal.exists ?
                    vector3(ufbx_transform_direction(&node->geometry_to_world,
                        ufbx_get_vertex_vec3(&mesh->vertex_normal, i))) : Vector3::zAxis();
                const Float length = normal.length();
                normals.push_back(length > 0.0f ? normal/length : Vector3::zAxis());

                /* Only UV channel 0 is read. Meshes without UVs get zeros, and
                   the attribute is emitted if any mesh has them at all. FBX
                   stores V top-down while the OBJ loader passes it through
                   unchanged, so the two formats' UVs are mirrored relative to
                   each other -- it only matters once textures are used. */
                if(mesh->vertex_uv.exists) {
                    hasTextureCoordinates = true;
                    textureCoordinates.push_back(vector2(ufbx_get_vertex_vec2(&mesh->vertex_uv, i)));
                } else {
                    textureCoordinates.push_back(Vector2{0.0f});
                }
            }

            faceVertexToVertex[i] = found->second;
        }

        /* Triangulate; ufbx splits quads along the shorter diagonal and copes
           with concave polygons, unlike a naive fan. It writes absolute
           face-vertex indices for this mesh, which the table above maps to the
           merged vertex list. */
        std::vector<uint32_t> triangles(Math::max<std::size_t>(mesh->max_face_triangles*3, 3));
        for(std::size_t f = 0; f != mesh->faces.count; ++f) {
            const uint32_t triangleCount = ufbx_triangulate_face(
                triangles.data(), triangles.size(), mesh, mesh->faces.data[f]);
            for(std::size_t t = 0; t != std::size_t(triangleCount)*3; ++t)
                indices.push_back(faceVertexToVertex[triangles[t]]);
        }
    }

    if(indices.empty()) {
        ufbx_free_scene(scene);
        error = "No meshes found in " + filename;
        return {};
    }

    /* Nothing below reads from the ufbx scene anymore */
    ufbx_free_scene(scene);

    /* Pack the attributes into a single vertex buffer exactly like ObjLoader
       does: positions first, then normals, then optionally texture coordinates.
       MeshData takes ownership of the buffers and stores the attributes
       relative to them, so nothing dangles once the vectors above go away. */
    const std::size_t vertexCount = positions.size();
    const std::size_t positionByteCount = vertexCount*sizeof(Vector3);
    const std::size_t normalByteCount = vertexCount*sizeof(Vector3);
    const std::size_t textureCoordinateByteCount =
        hasTextureCoordinates ? vertexCount*sizeof(Vector2) : 0;
    Containers::Array<char> vertexData{
        positionByteCount + normalByteCount + textureCoordinateByteCount};
    const Containers::ArrayView<Vector3> vertexPositions{
        reinterpret_cast<Vector3*>(vertexData.data()), vertexCount};
    const Containers::ArrayView<Vector3> vertexNormalsView{
        reinterpret_cast<Vector3*>(vertexData.data() + positionByteCount), vertexCount};
    for(std::size_t i = 0; i != vertexCount; ++i) {
        vertexPositions[i] = positions[i];
        vertexNormalsView[i] = normals[i];
    }
    if(hasTextureCoordinates) {
        const Containers::ArrayView<Vector2> uvView{
            reinterpret_cast<Vector2*>(vertexData.data() + positionByteCount + normalByteCount),
            vertexCount};
        for(std::size_t i = 0; i != vertexCount; ++i)
            uvView[i] = textureCoordinates[i];
    }

    Containers::Array<char> indexData{indices.size()*sizeof(UnsignedInt)};
    std::memcpy(indexData.data(), indices.data(), indexData.size());
    const Containers::ArrayView<const UnsignedInt> indexView{
        reinterpret_cast<const UnsignedInt*>(indexData.data()), indices.size()};

    const Trade::MeshAttributeData positionAttribute{Trade::MeshAttribute::Position,
        Containers::ArrayView<const Vector3>{vertexPositions}};
    const Trade::MeshAttributeData normalAttribute{Trade::MeshAttribute::Normal,
        Containers::ArrayView<const Vector3>{vertexNormalsView}};

    if(hasTextureCoordinates) {
        const Containers::ArrayView<const Vector2> textureCoordinateView{
            reinterpret_cast<const Vector2*>(vertexData.data() + positionByteCount + normalByteCount),
            vertexCount};
        return Trade::MeshData{MeshPrimitive::Triangles,
            std::move(indexData),
            Trade::MeshIndexData{indexView},
            std::move(vertexData),
            {positionAttribute, normalAttribute,
             Trade::MeshAttributeData{Trade::MeshAttribute::TextureCoordinates,
                 textureCoordinateView}}};
    }

    return Trade::MeshData{MeshPrimitive::Triangles,
        std::move(indexData),
        Trade::MeshIndexData{indexView},
        std::move(vertexData),
        {positionAttribute, normalAttribute}};
}

}  // namespace FbxLoader
