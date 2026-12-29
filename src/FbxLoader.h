#ifndef Simple3dModelViewer_FbxLoader_h
#define Simple3dModelViewer_FbxLoader_h
/*
    Minimal FBX loader used by the viewer, built on the vendored ufbx library
    (third_party/ufbx, MIT or public domain).

    Magnum has no native FBX reader; its FBX support lives in the separate
    AssimpImporter plugin, which needs another vcpkg port plus plugin DLLs next
    to the executable. ufbx is a single C file that compiles into the viewer, so
    FBX costs no extra DLLs at all -- only FBX import is needed here, which is
    exactly what ufbx does.
*/

#include <optional>
#include <string>

#include "Mesh.h"

namespace FbxLoader {

/** @brief Load a binary or ASCII FBX file through ufbx
 *
 * Returns all meshes of the file merged into one indexed triangle @ref Mesh,
 * with texture coordinates only if any mesh has them. @p filename is in UTF-8.
 *
 * Node transforms are baked into the vertices, so a mesh instanced by several
 * nodes appears once per instance and everything can be drawn by the existing
 * single-mesh renderer. Z-up files are converted to Y-up and meshes without
 * normals get some generated. Materials, skinning and animation are ignored --
 * only static geometry is read.
 *
 * Returns @ref std::nullopt and fills @p error in case the file
 * cannot be opened or parsed.
 */
std::optional<Mesh> loadFbx(const std::string& filename, std::string& error);

}  // namespace FbxLoader

#endif
