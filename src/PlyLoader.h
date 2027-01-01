#ifndef Simple3dModelViewer_PlyLoader_h
#define Simple3dModelViewer_PlyLoader_h
/*
    PLY loader, for ASCII files and both byte orders of binary ones.
*/

#include <cstdint>
#include <optional>
#include <string>

#include "Mesh.h"

namespace PlyLoader {

/** @brief Load a PLY file
 *
 * Reads positions, normals, texture coordinates, faces and triangle strips.
 * Everything else a file can hold, such as colors, is skipped. Files without
 * normals get smooth ones generated from the triangles.
 *
 * The format doesn't say which axis points up. Blender and most scanning tools
 * use Z, so @ref Mesh::zUp is set.
 *
 * Faces that refer to vertices that aren't there are left out and counted in
 * @p invalidFaces.
 *
 * @p filename is in UTF-8. Returns @ref std::nullopt and fills @p error if the
 * file cannot be opened, is cut off, or has no surface, which is the case for
 * point clouds.
 */
std::optional<Mesh> loadPly(const std::string& filename, std::string& error,
                            std::uint32_t& invalidFaces);

}  // namespace PlyLoader

#endif
