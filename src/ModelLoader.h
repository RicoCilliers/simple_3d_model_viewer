#ifndef Simple3dModelViewer_ModelLoader_h
#define Simple3dModelViewer_ModelLoader_h
/*
    Picks the loader for a file.
*/

#include <cstdint>
#include <optional>
#include <string>

#include "Mesh.h"

namespace ModelLoader {

/** @brief Load a model file of any supported format
 *
 * The format is recognized from the content where it has a signature, and from
 * the extension otherwise. Anything unknown is tried as an OBJ.
 *
 * @param filename      file to read, in UTF-8
 * @param error         filled with a message when the load fails
 * @param invalidFaces  receives the number of broken faces that were left out
 */
std::optional<Mesh> loadModel(const std::string& filename, std::string& error,
    std::uint32_t& invalidFaces);

/** @brief Whether @p filename has the extension of a supported format */
bool isSupported(const std::string& filename);

}  // namespace ModelLoader

#endif
