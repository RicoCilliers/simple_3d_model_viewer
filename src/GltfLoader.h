#ifndef Simple3dModelViewer_GltfLoader_h
#define Simple3dModelViewer_GltfLoader_h
/*
    glTF 2.0 loader, built on the vendored cgltf parser and, for compressed
    files, the meshoptimizer decoders (see third_party/README.md).
*/

#include <cstdint>
#include <optional>
#include <string>

#include "Mesh.h"

namespace GltfLoader {

/** @brief Load a binary .glb or a .gltf with its .bin files
 *
 * Returns all meshes of the default scene merged into one @ref Mesh, with the
 * node transforms baked in. Meshes without normals are drawn flat-shaded, as the
 * format asks for. Points and lines are skipped, and materials, skinning, morph
 * targets and animation are ignored.
 *
 * Files compressed with meshoptimizer are supported, Draco isn't.
 *
 * @param filename      file to read, in UTF-8
 * @param error         filled with a message when the load fails
 * @param invalidFaces  receives the number of triangles dropped because of an
 *      index outside of their vertex list
 *
 * Returns @ref std::nullopt and fills @p error if the file cannot be read, needs
 * something unsupported, or has no triangles.
 */
std::optional<Mesh> loadGltf(const std::string& filename, std::string& error,
    std::uint32_t& invalidFaces);

}  // namespace GltfLoader

#endif
