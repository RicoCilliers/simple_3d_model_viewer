#include "StlLoader.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <vector>

#include "TextReader.h"

namespace StlLoader {

namespace {

using namespace TextReader;

/* Binary layout: 80 bytes of free text, the triangle count, and for every
   triangle a normal, three corners and two spare bytes. Everything is
   little-endian and nothing is aligned. */
constexpr std::size_t HeaderSize = 84;
constexpr std::size_t TriangleSize = 50;
constexpr std::size_t NormalSize = 12;
constexpr std::size_t CornersSize = 36;

bool loadBinary(std::ifstream& file, std::uint32_t triangleCount, Mesh& mesh) {
    file.seekg(HeaderSize);
    mesh.positions.resize(std::size_t(triangleCount)*3);

    std::vector<char> buffer(TriangleSize*20000);
    char* output = reinterpret_cast<char*>(mesh.positions.data());
    for(std::size_t left = triangleCount; left; ) {
        const std::size_t count = std::min(left, buffer.size()/TriangleSize);
        if(!file.read(buffer.data(), std::streamsize(count*TriangleSize))) return false;
        for(std::size_t i = 0; i != count; ++i, output += CornersSize)
            std::memcpy(output, buffer.data() + i*TriangleSize + NormalSize, CornersSize);
        left -= count;
    }
    return true;
}

/** Reads just the `vertex` lines; every three of them are a triangle */
bool loadAscii(const std::string& filename, Mesh& mesh) {
    LineReader reader{filename};
    const char* line;
    const char* end;
    while(reader.next(line, end)) {
        const char* cursor = dropWhitespace(line, end);
        if(!parseKeyword(cursor, end, "vertex", 6)) continue;
        Vec3 position;
        if(!parseFloat(cursor, end, position.x) || !parseFloat(cursor, end, position.y) ||
           !parseFloat(cursor, end, position.z)) return false;
        mesh.positions.push_back(position);
    }
    return mesh.positions.size() % 3 == 0;
}

}  // namespace

std::optional<Mesh> loadStl(const std::string& filename, std::string& error) {
    std::ifstream file{filename, std::ios::binary | std::ios::ate};
    if(!file) {
        error = "Cannot open " + filename;
        return {};
    }
    const std::uint64_t fileSize = std::uint64_t(std::streamoff(file.tellg()));

    try {
        char header[HeaderSize]{};
        file.seekg(0);
        file.read(header, std::streamsize(std::min<std::uint64_t>(fileSize, HeaderSize)));
        file.clear();
        std::uint32_t triangleCount;
        std::memcpy(&triangleCount, header + 80, 4);
        const std::uint64_t binarySize = HeaderSize + std::uint64_t(triangleCount)*TriangleSize;

        /* An ASCII file starts with "solid", but so do some binary ones, so it's
           only believed when the size doesn't match a binary file exactly */
        const char* const text = dropWhitespace(header, header + 80);
        const bool ascii = fileSize != binarySize &&
            header + 80 - text >= 5 && std::memcmp(text, "solid", 5) == 0;

        Mesh mesh;
        mesh.zUp = true;
        /* The size is checked first, so a damaged count can't ask for memory the
           file has no data for */
        if(!ascii && fileSize < HeaderSize) {
            error = filename + " is not an STL file";
            return {};
        }
        if(ascii ? !loadAscii(filename, mesh) :
                   fileSize < binarySize || !loadBinary(file, triangleCount, mesh)) {
            error = filename + " is damaged or cut off";
            return {};
        }
        if(mesh.positions.empty()) {
            error = "No triangles found in " + filename;
            return {};
        }
        return mesh;

    } catch(const std::exception& e) {
        error = "Cannot load " + filename + ": " + e.what();
        return {};
    }
}

}  // namespace StlLoader
