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

#include <string>

#include <Corrade/Containers/Optional.h>

#include <Magnum/Magnum.h>
#include <Magnum/Trade/MeshData.h>

namespace FbxLoader {

/** @brief Load a binary or ASCII FBX file through ufbx
 *
 * Returns all meshes of the file merged into one indexed triangle
 * @ref Magnum::Trade::MeshData with
 * @ref Magnum::Trade::MeshAttribute::Position and
 * @ref Magnum::Trade::MeshAttribute::Normal attributes, plus
 * @ref Magnum::Trade::MeshAttribute::TextureCoordinates if any mesh has them.
 *
 * Node transforms are baked into the vertices, so a mesh instanced by several
 * nodes appears once per instance and everything can be drawn by the existing
 * single-mesh renderer. Z-up files are converted to Y-up and meshes without
 * normals get some generated. Materials, skinning and animation are ignored --
 * only static geometry is read.
 *
 * Returns @ref Corrade::Containers::NullOpt and fills @p error in case the file
 * cannot be opened or parsed.
 */
Corrade::Containers::Optional<Magnum::Trade::MeshData> loadFbx(const std::string& filename, std::string& error);

}  // namespace FbxLoader

#endif
