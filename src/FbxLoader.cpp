#include "FbxLoader.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <ufbx.h>

/*
    Pipeline:

    1. load the file with ufbx, asking for a Y-up right-handed scene and for
       normals to be generated where the file has none,
    2. iterate the scene's nodes rather than its meshes, so a mesh instanced by
       several nodes is emitted once per instance with that node's transform
       baked in,
    3. flatten every mesh into shared position/normal/UV/index arrays, welding
       corners that agree on all three attributes.

    FBX is a scene format, but this viewer draws a single mesh with a fixed
    material, so the scene is flattened instead of kept as a hierarchy.
    Materials, skinning and animation are ignored.
*/

namespace FbxLoader {

namespace {

Vec3 vec3(const ufbx_vec3& v) {
    return {v.x, v.y, v.z};
}

Vec2 vec2(const ufbx_vec2& v) {
    return {v.x, v.y};
}

/** @brief Value indices of one face corner, and the vertex they were merged into */
struct Corner {
    std::uint32_t position, normal, textureCoordinate, vertex;
};

}  // namespace

std::optional<Mesh> loadFbx(const std::string& filename, std::string& error) {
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

    Mesh out;
    bool hasTextureCoordinates = false;

    /* Kept across meshes so their capacity is reused */
    std::vector<Corner> unique;
    std::vector<std::uint32_t> slots;
    std::vector<std::uint32_t> faceVertexToVertex;
    std::vector<std::uint32_t> triangles;

    /* Nodes, not meshes: a mesh instanced by several nodes is emitted once per
       instance, each with that node's transform baked in. */
    for(std::size_t n = 0; n != scene->nodes.count; ++n) {
        const ufbx_node* node = scene->nodes.data[n];
        const ufbx_mesh* mesh = node->mesh;
        if(!mesh || !mesh->num_indices) continue;

        /* Normals need the inverse transpose: with a different scale per axis,
           transforming them like the surface tilts them off it */
        const ufbx_matrix normalToWorld = ufbx_matrix_for_normals(&node->geometry_to_world);

        /* Weld corners that agree on position, normal and UV. ufbx gives each
           attribute its own value index, so those three make a stable key --
           merged through the same open-addressing table ObjLoader uses, see
           there for how it works. */
        std::size_t tableSize = 16;
        while(tableSize <= mesh->num_indices) tableSize <<= 1;
        slots.assign(tableSize, 0); /* 0 = empty, else index into unique + 1 */
        const std::size_t slotMask = tableSize - 1;
        unique.clear();
        faceVertexToVertex.resize(mesh->num_indices);
        for(std::size_t i = 0; i != mesh->num_indices; ++i) {
            Corner corner{
                mesh->vertex_position.indices.data[i],
                mesh->vertex_normal.exists ? mesh->vertex_normal.indices.data[i] : 0u,
                mesh->vertex_uv.exists ? mesh->vertex_uv.indices.data[i] : 0u,
                0u};
            std::uint64_t hash =
                std::uint64_t(corner.position)*0x9E3779B185EBCA87ull ^
                std::uint64_t(corner.normal)*0xC2B2AE3D27D4EB4Full ^
                std::uint64_t(corner.textureCoordinate)*0x165667B19E3779F9ull;
            hash ^= hash >> 31;

            std::size_t slot = std::size_t(hash) & slotMask;
            bool found = false;
            while(const std::uint32_t entry = slots[slot]) {
                const Corner& candidate = unique[entry - 1];
                if(candidate.position == corner.position &&
                   candidate.normal == corner.normal &&
                   candidate.textureCoordinate == corner.textureCoordinate) {
                    faceVertexToVertex[i] = candidate.vertex;
                    found = true;
                    break;
                }
                slot = (slot + 1) & slotMask;
            }
            if(found) continue;

            corner.vertex = std::uint32_t(out.positions.size());
            unique.push_back(corner);
            slots[slot] = std::uint32_t(unique.size());
            faceVertexToVertex[i] = corner.vertex;

            /* Bake the node transform, so every mesh ends up in one space */
            out.positions.push_back(vec3(ufbx_transform_position(&node->geometry_to_world,
                ufbx_get_vertex_vec3(&mesh->vertex_position, i))));

            /* generate_missing_normals guarantees normals exist; the fallback
               just keeps a malformed file from crashing */
            out.normals.push_back(normalizedOrZ(mesh->vertex_normal.exists ?
                vec3(ufbx_transform_direction(&normalToWorld,
                    ufbx_get_vertex_vec3(&mesh->vertex_normal, i))) : Vec3{}));

            /* Only UV channel 0 is read. Meshes without UVs get zeros, and they
               are kept if any mesh has them at all. FBX stores V top-down while
               the OBJ loader passes it through unchanged, so the two formats'
               UVs are mirrored relative to each other -- it only matters once
               textures are used. */
            if(mesh->vertex_uv.exists) hasTextureCoordinates = true;
            out.textureCoordinates.push_back(mesh->vertex_uv.exists ?
                vec2(ufbx_get_vertex_vec2(&mesh->vertex_uv, i)) : Vec2{});
        }

        /* Triangulate; ufbx splits quads along the shorter diagonal and copes
           with concave polygons, unlike a naive fan. It writes absolute
           face-vertex indices for this mesh, which the table above maps to the
           merged vertex list. */
        triangles.resize(std::max<std::size_t>(mesh->max_face_triangles*3, 3));
        for(std::size_t f = 0; f != mesh->faces.count; ++f) {
            const std::uint32_t triangleCount = ufbx_triangulate_face(
                triangles.data(), triangles.size(), mesh, mesh->faces.data[f]);
            for(std::size_t t = 0; t != std::size_t(triangleCount)*3; ++t)
                out.indices.push_back(faceVertexToVertex[triangles[t]]);
        }
    }

    /* Nothing below reads from the ufbx scene anymore */
    ufbx_free_scene(scene);

    if(out.indices.empty()) {
        error = "No meshes found in " + filename;
        return {};
    }

    if(!hasTextureCoordinates) out.textureCoordinates.clear();
    return out;
}

}  // namespace FbxLoader
