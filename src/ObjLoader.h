#ifndef Simple3dModelViewer_ObjLoader_h
#define Simple3dModelViewer_ObjLoader_h
/*
    Minimal Wavefront OBJ loader used by the viewer.

    Magnum's ObjImporter plugin is not used because it explicitly does not
    support polygons (quads etc.), which is what Blender exports by default --
    see http://doc.magnum.graphics/magnum/classMagnum_1_1Trade_1_1ObjImporter.html
*/

#include <string>

#include <Corrade/Containers/Optional.h>

#include <Magnum/Magnum.h>
#include <Magnum/Trade/MeshData.h>

namespace ObjLoader {

/** @brief Load a Wavefront OBJ file
 *
 * Reads vertex positions, normals and 2D texture coordinates from @p filename
 * and returns them as an indexed triangle @ref Magnum::Trade::MeshData with
 * @ref Magnum::Trade::MeshAttribute::Position and
 * @ref Magnum::Trade::MeshAttribute::Normal attributes, plus
 * @ref Magnum::Trade::MeshAttribute::TextureCoordinates if the file has any.
 * Faces with more than three vertices (quads etc.) are triangulated using a
 * triangle fan. If the file has no normals, smooth ones are generated.
 *
 * Materials, smoothing groups and multiple objects are ignored, all objects are
 * merged into a single mesh.
 *
 * Returns @ref Corrade::Containers::NullOpt and fills @p error in case the file
 * cannot be opened or parsed.
 */
Corrade::Containers::Optional<Magnum::Trade::MeshData> loadObj(const std::string& filename, std::string& error);

}  // namespace ObjLoader

#endif
