#ifndef Simple3dModelViewer_StlLoader_h
#define Simple3dModelViewer_StlLoader_h
/*
    Binary and ASCII STL loader.
*/

#include <optional>
#include <string>

#include "Mesh.h"

namespace StlLoader {

/** @brief Load a binary or ASCII STL file
 *
 * STL is a plain list of triangles, so that is what the returned mesh is: no
 * indices, and no normals, which has it drawn flat-shaded. The normals stored in
 * the file are ignored because many exporters write zeros or wrong ones.
 *
 * The format doesn't say which axis points up. CAD and 3D printing tools, where
 * these files come from, mostly use Z, so @ref Mesh::zUp is set.
 *
 * @p filename is in UTF-8. Returns @ref std::nullopt and fills @p error if the
 * file cannot be opened, is cut off, or has no triangles.
 */
std::optional<Mesh> loadStl(const std::string& filename, std::string& error);

}  // namespace StlLoader

#endif
