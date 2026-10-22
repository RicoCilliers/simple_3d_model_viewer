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

/** @brief What the loader had to drop to come up with a mesh
 *
 * Like Blender's importer, the loader repairs instead of refusing a file: a
 * viewer should show what it can. Faces whose indices point outside the file's
 * v/vt/vn lists, and triangles that use the same position twice, are skipped
 * and counted here, so the caller can mention them instead of quietly showing
 * a partial model.
 */
struct LoadStats {
    /** Faces dropped because an index pointed outside the v/vt/vn lists */
    Magnum::UnsignedInt invalidFaces = 0;
    /** Triangles dropped because they used the same position twice */
    Magnum::UnsignedInt degenerateTriangles = 0;
};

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
 * Parsing is deliberately lenient -- there are no geometry checks while the
 * file is read, and a broken face is dropped rather than failing the load. UV
 * and normal indices are ignored when the file defines no vt/vn list at all,
 * and if the file has no normals, smooth ones are generated. See @ref LoadStats
 * for what a caller can report back.
 *
 * Materials, smoothing groups and multiple objects are ignored, all objects are
 * merged into a single mesh.
 *
 * @param filename  file to read
 * @param error     filled with a message when the load fails
 * @param stats     if not @cpp nullptr @ce, receives what had to be dropped
 *
 * Returns @ref Corrade::Containers::NullOpt and fills @p error if the file
 * cannot be opened, or if it holds no face that could be used.
 */
Corrade::Containers::Optional<Magnum::Trade::MeshData> loadObj(const std::string& filename,
    std::string& error, LoadStats* stats = nullptr);

}  // namespace ObjLoader

#endif
