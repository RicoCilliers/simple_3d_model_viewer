#include "ModelLoader.h"

#include <cctype>
#include <cstring>
#include <fstream>

#include "FbxLoader.h"
#include "GltfLoader.h"
#include "ObjLoader.h"
#include "PlyLoader.h"
#include "StlLoader.h"

namespace ModelLoader {

namespace {

/** @brief Lowercase extension of @p filename, including the dot
 *
 * Returns an empty string if the file name has no extension. Dots in directory
 * names are ignored.
 */
std::string lowercaseExtension(const std::string& filename) {
    const std::size_t slash = filename.find_last_of("/\\");
    const std::size_t dot = filename.find_last_of('.');
    if(dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};

    std::string extension = filename.substr(dot);
    for(char& c: extension)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return extension;
}

}  // namespace

std::optional<Mesh> loadModel(const std::string& filename, std::string& error,
                              std::uint32_t& invalidFaces) {
    invalidFaces = 0;

    /* A file that can't be opened has no signature either, and the loader the
       extension stands for reports it */
    char signature[18]{};
    std::ifstream{filename, std::ios::binary}.read(signature, sizeof(signature));
    const std::string extension = lowercaseExtension(filename);

    if(std::memcmp(signature, "glTF", 4) == 0 || extension == ".gltf" || extension == ".glb")
        return GltfLoader::loadGltf(filename, error, invalidFaces);
    if(std::memcmp(signature, "Kaydara FBX Binary", 18) == 0 || extension == ".fbx")
        return FbxLoader::loadFbx(filename, error);
    if(std::memcmp(signature, "ply\n", 4) == 0 || std::memcmp(signature, "ply\r", 4) == 0 || extension == ".ply")
        return PlyLoader::loadPly(filename, error, invalidFaces);
    if(extension == ".stl")
        return StlLoader::loadStl(filename, error);

    ObjLoader::LoadStats stats;
    std::optional<Mesh> mesh = ObjLoader::loadObj(filename, error, &stats);
    invalidFaces = stats.invalidFaces;
    return mesh;
}

bool isSupported(const std::string& filename) {
    const std::string extension = lowercaseExtension(filename);
    for(const char* const supported: {".obj", ".fbx", ".glb", ".gltf", ".ply", ".stl"})
        if(extension == supported) return true;
    return false;
}

}  // namespace ModelLoader
