#ifndef Simple3dModelViewer_FbxLoader_h
#define Simple3dModelViewer_FbxLoader_h
/*
    Minimal FBX loader used by the viewer, built on Assimp.

    Magnum has no native FBX reader -- its FBX support lives in the separate
    AssimpImporter plugin, which would also need plugin deployment next to the
    executable. Linking Assimp directly keeps that out of the picture and gives
    us control over how the scene is flattened into a single mesh.
*/

#include <string>

#include <Corrade/Containers/Optional.h>

#include <Magnum/Magnum.h>
#include <Magnum/Trade/MeshData.h>

namespace FbxLoader {

/** @brief Load a binary or ASCII FBX file through Assimp
 *
 * Returns all meshes of the file merged into one indexed triangle
 * @ref Magnum::Trade::MeshData with
 * @ref Magnum::Trade::MeshAttribute::Position and
 * @ref Magnum::Trade::MeshAttribute::Normal attributes, plus
 * @ref Magnum::Trade::MeshAttribute::TextureCoordinates if any mesh has them.
 *
 * The node hierarchy is baked into the vertices, so object transforms are
 * applied and several meshes can be drawn with the existing single-mesh
 * renderer. Meshes without normals get smooth ones generated. Materials,
 * textures, skinning and animation are ignored -- only static geometry is read.
 *
 * Returns @ref Corrade::Containers::NullOpt and fills @p error in case the file
 * cannot be opened or parsed.
 */
Corrade::Containers::Optional<Magnum::Trade::MeshData> loadFbx(const std::string& filename, std::string& error);

}  // namespace FbxLoader

#endif
