#include "ObjLoader.h"

#include <charconv>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include <Corrade/Containers/Array.h>
#include <Corrade/Containers/ArrayView.h>

#include <Magnum/Math/Vector2.h>
#include <Magnum/Math/Vector3.h>
#include <Magnum/Trade/MeshData.h>

/*
    Pipeline (see ObjLoader.h for what is and isn't supported):

    1. read the v / vn / vt lists and the faces in one pass,
    2. split every face into triangles,
    3. merge identical (position, normal, texture coordinate) triples into an
       indexed vertex list,
    4. generate smooth normals if the file has none,
    5. pack the attributes into a Trade::MeshData with an index buffer.

    Only geometry is handled -- materials, groups and smoothing groups are
    ignored, and texture coordinates are passed through without any texture.
*/

using namespace Magnum;

namespace ObjLoader {

namespace {

/* OBJ is a plain ASCII format: any byte up to and including space separates
   tokens. Comparing against that instead of calling isspace() keeps the hot
   loops free of locale lookups -- the same trick Blender's importer uses. */
bool isWhitespace(char c) {
    return c <= ' ';
}

/** @brief Skips whitespace, returns the first non-whitespace position */
const char* dropWhitespace(const char* p, const char* end) {
    while(p != end && isWhitespace(*p)) ++p;
    return p;
}

/** @brief Skips a token, returns the whitespace position after it */
const char* dropNonWhitespace(const char* p, const char* end) {
    while(p != end && !isWhitespace(*p)) ++p;
    return p;
}

/** @brief Matches @p keyword at @p p, followed by whitespace
 *
 * On success @p p is moved past the keyword and the whitespace behind it, so a
 * @cb{.obj} vn @ce line doesn't match the @cb{.obj} v @ce keyword.
 */
bool parseKeyword(const char*& p, const char* end, const char* keyword, std::size_t length) {
    if(std::size_t(end - p) < length + 1) return false;
    if(std::memcmp(p, keyword, length) != 0) return false;
    if(!isWhitespace(p[length])) return false;
    p += length + 1;
    return true;
}

/** @brief Parses an integer, returns @cpp false @ce if @p p doesn't start with one
 *
 * On failure @p p is left untouched, so a caller parsing a fixed number of
 * values stops at the first malformed one instead of resynchronizing.
 */
bool parseInt(const char*& p, const char* end, Int& value) {
    const char* const start = dropWhitespace(p, end);
    const std::from_chars_result result = std::from_chars(start, end, value);
    if(result.ec != std::errc{} || result.ptr == start) return false;
    p = result.ptr;
    return true;
}

/** @brief Parses a float, returns @cpp false @ce if @p p doesn't start with one */
bool parseFloat(const char*& p, const char* end, Float& value) {
    const char* start = dropWhitespace(p, end);
    /* from_chars() deliberately rejects a leading '+', OBJ files do use it */
    if(start != end && *start == '+') ++start;

    const std::from_chars_result result = std::from_chars(start, end, value);
    if(result.ec != std::errc{} || result.ptr == start) return false;
    p = result.ptr;
    return true;
}

/** @brief Reads the whole file into memory
 *
 * Returns @ref Corrade::Containers::NullOpt if it can't be opened or read. The
 * parser then works on pointers into this buffer instead of allocating a string
 * per line and per token.
 */
Containers::Optional<Containers::Array<char>> readFile(const std::string& filename) {
    std::ifstream file{filename, std::ios::binary};
    if(!file) return {};

    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if(size < 0) return {};
    file.seekg(0, std::ios::beg);

    Containers::Array<char> data{std::size_t(size)};
    if(size && !file.read(data.data(), size)) return {};
    return data;
}

/** @brief Resolve a 1-based OBJ index
 *
 * Positive values are made 0-based, negative values count from the end of the
 * array, and @cpp 0 @ce (the attribute wasn't present in the file) becomes
 * @cpp -1 @ce so the caller can tell it apart from a valid index.
 */
Int resolveIndex(Int index, std::size_t count) {
    if(index > 0) return index - 1;
    if(index < 0) return Int(count) + index;
    return -1;
}

/** @brief Parse a single @cb{.obj} v/vt/vn @ce face vertex
 *
 * Accepts all forms the format allows -- @cb{.obj} v @ce, @cb{.obj} v/vt @ce,
 * @cb{.obj} v//vn @ce and @cb{.obj} v/vt/vn @ce -- with missing components
 * returned as @cpp 0 @ce. The indices are 1-based and may be negative at this
 * point, see resolveIndex(). Parses in place, without copying the token out.
 */
void parseFaceVertex(const char*& p, const char* end, Int& position, Int& textureCoordinate, Int& normal) {
    position = textureCoordinate = normal = 0;

    parseInt(p, end, position);
    if(p == end || *p != '/') return;
    ++p;

    if(p != end && *p != '/') parseInt(p, end, textureCoordinate);
    if(p == end || *p != '/') return;
    ++p;

    parseInt(p, end, normal);
}

}  // namespace

Containers::Optional<Trade::MeshData> loadObj(const std::string& filename, std::string& error) {
    /* Problems are reported through @p error instead of exceptions, so a caller
       can keep showing the previous model when a load fails */
    Containers::Optional<Containers::Array<char>> fileData = readFile(filename);
    if(!fileData) {
        error = "Cannot open " + filename;
        return {};
    }

    try {
        std::vector<Vector3> positions;
        std::vector<Vector3> normals;
        std::vector<Vector2> textureCoordinates;

        /** Face vertex as written in the file, with resolved indices */
        struct FaceVertex {
            Int position;
            Int normal;
            Int textureCoordinate;
        };
        /* All face vertices of the file, already split into triangles */
        std::vector<FaceVertex> faceVertices;

        /* The file is in memory, so the loop below only moves pointers: no
           stream per line, no string per token. Dispatch on the first character
           keeps the common lines cheap; anything unrecognized is skipped by not
           matching a keyword -- comments, materials, groups, smoothing groups,
           object names and so on are all ignored. */
        const char* p = fileData->data();
        const char* const end = p + fileData->size();
        while(p != end) {
            const char* lineEnd = static_cast<const char*>(std::memchr(p, '\n', std::size_t(end - p)));
            if(!lineEnd) lineEnd = end;
            const char* cursor = dropWhitespace(p, lineEnd);
            p = lineEnd == end ? end : lineEnd + 1;

            /* An empty line is more common than any keyword in a hand-edited
               file, so check for it before the keyword comparisons */
            if(cursor == lineEnd) continue;

            if(*cursor == 'v') {
                /* Only the first three components of a vertex and the first two
                   of a texture coordinate are read; a trailing w or per-vertex
                   colors are ignored. A malformed line leaves the missing
                   components at zero, as Magnum's vectors are zero-initialized. */
                if(parseKeyword(cursor, lineEnd, "v", 1)) {
                    Vector3 position;
                    parseFloat(cursor, lineEnd, position.x());
                    parseFloat(cursor, lineEnd, position.y());
                    parseFloat(cursor, lineEnd, position.z());
                    positions.push_back(position);

                } else if(parseKeyword(cursor, lineEnd, "vn", 2)) {
                    Vector3 normal;
                    parseFloat(cursor, lineEnd, normal.x());
                    parseFloat(cursor, lineEnd, normal.y());
                    parseFloat(cursor, lineEnd, normal.z());
                    normals.push_back(normal);

                } else if(parseKeyword(cursor, lineEnd, "vt", 2)) {
                    Vector2 textureCoordinate;
                    parseFloat(cursor, lineEnd, textureCoordinate.x());
                    parseFloat(cursor, lineEnd, textureCoordinate.y());
                    textureCoordinates.push_back(textureCoordinate);
                }

            } else if(parseKeyword(cursor, lineEnd, "f", 1)) {
                /* Gather the whole face and triangulate it with a triangle fan:
                   (0,1,2), (0,2,3), ... which is correct for the convex polygons
                   Blender and most other exporters write */
                std::vector<FaceVertex> face;
                while((cursor = dropWhitespace(cursor, lineEnd)) != lineEnd && *cursor != '#') {
                    Int position, textureCoordinate, normal;
                    parseFaceVertex(cursor, lineEnd, position, textureCoordinate, normal);

                    /* Validate against what was read so far; without this a
                       malformed file would index out of bounds in the next
                       steps */
                    const Int resolvedPosition = resolveIndex(position, positions.size());
                    const Int resolvedNormal = resolveIndex(normal, normals.size());
                    const Int resolvedTextureCoordinate = resolveIndex(textureCoordinate, textureCoordinates.size());
                    if(resolvedPosition < 0 || resolvedPosition >= Int(positions.size()) ||
                       resolvedNormal >= Int(normals.size()) ||
                       resolvedTextureCoordinate >= Int(textureCoordinates.size()))
                        throw std::runtime_error{"invalid vertex index"};

                    face.push_back({resolvedPosition, resolvedNormal, resolvedTextureCoordinate});

                    /* Skip the rest of the token, in case a file writes more
                       than the three indices the format defines */
                    cursor = dropNonWhitespace(cursor, lineEnd);
                }

                for(std::size_t i = 2; i < face.size(); ++i) {
                    faceVertices.push_back(face[0]);
                    faceVertices.push_back(face[i - 1]);
                    faceVertices.push_back(face[i]);
                }
            }
        }

        /* Nothing below looks at the file again, and on a large file the buffer
           is the biggest single allocation there is -- release it before the
           merging and packing steps so the peak stays roughly what the mesh
           itself needs */
        fileData = Containers::NullOpt;

        /* Also catches files that aren't OBJ at all -- they simply have no
           faces */
        if(faceVertices.empty()) {
            error = "No faces found in " + filename;
            return {};
        }

        /* Merge duplicate (position, normal, texture coordinate) triples so the
           mesh can be indexed. All three have to be part of the key: the same
           position needs separate vertices where two faces disagree on the
           normal (hard edges) or on the UV (texture seams). A std::map is plenty
           fast for viewer-sized files and keeps the vertex order deterministic.
         */
        std::map<std::tuple<Int, Int, Int>, UnsignedInt> uniqueVertices;
        std::vector<UnsignedInt> sourcePositions;
        std::vector<Vector3> vertexNormals;
        std::vector<Vector2> vertexTextureCoordinates;
        bool hasTextureCoordinates = false;
        std::vector<UnsignedInt> indices;
        indices.reserve(faceVertices.size());
        for(const FaceVertex& vertex: faceVertices) {
            const std::tuple<Int, Int, Int> key{vertex.position, vertex.normal, vertex.textureCoordinate};
            auto found = uniqueVertices.find(key);
            if(found == uniqueVertices.end()) {
                found = uniqueVertices.emplace(key, UnsignedInt(sourcePositions.size())).first;
                sourcePositions.push_back(UnsignedInt(vertex.position));
                /* Missing attributes are stored as zeros for now; normals are
                   replaced below if the file has none at all, and the UV
                   attribute is only emitted if at least one face used it */
                vertexNormals.push_back(vertex.normal >= 0 ? normals[vertex.normal] : Vector3{0.0f});
                vertexTextureCoordinates.push_back(vertex.textureCoordinate >= 0 ?
                    textureCoordinates[vertex.textureCoordinate] : Vector2{0.0f});
                if(vertex.textureCoordinate >= 0) hasTextureCoordinates = true;
            }

            indices.push_back(found->second);
        }

        /* If the file has no normals, generate smooth ones from the triangles.
           They're accumulated per position (not per vertex) so that UV seams
           don't introduce a shading discontinuity. */
        if(normals.empty()) {
            std::vector<Vector3> positionNormals(positions.size(), Vector3{0.0f});
            for(std::size_t i = 0; i != indices.size(); i += 3) {
                const UnsignedInt a = sourcePositions[indices[i]];
                const UnsignedInt b = sourcePositions[indices[i + 1]];
                const UnsignedInt c = sourcePositions[indices[i + 2]];

                /* Deliberately not normalized so that bigger triangles
                   contribute more to the resulting vertex normal */
                const Vector3 normal = Math::cross(positions[b] - positions[a],
                                                   positions[c] - positions[a]);
                positionNormals[a] += normal;
                positionNormals[b] += normal;
                positionNormals[c] += normal;
            }

            for(Vector3& normal: positionNormals) {
                /* A position that only belongs to degenerate (zero-area)
                   triangles has a zero-length sum; give it an arbitrary
                   direction instead of dividing by zero */
                const Float length = normal.length();
                normal = length > 0.0f ? normal/length : Vector3::zAxis();
            }

            for(std::size_t i = 0; i != vertexNormals.size(); ++i)
                vertexNormals[i] = positionNormals[sourcePositions[i]];
        }

        /* Trade::MeshData describes one contiguous block of vertex memory, so
           all attributes are packed into a single Array<char>: positions first,
           then normals, then optionally texture coordinates. The offsets are
           multiples of 4 (one Vector3) and 8 (two Vector3s), so the typed views
           created by reinterpret_cast are properly aligned.

           These views only fill the buffer and describe the attributes;
           MeshData takes over the buffer and stores the attributes relative to
           it, so nothing dangles once the local vectors above go away. */
        const std::size_t vertexCount = sourcePositions.size();
        const std::size_t positionByteCount = vertexCount*sizeof(Vector3);
        const std::size_t normalByteCount = vertexCount*sizeof(Vector3);
        const std::size_t textureCoordinateByteCount =
            hasTextureCoordinates ? vertexCount*sizeof(Vector2) : 0;
        Containers::Array<char> vertexData{
            positionByteCount + normalByteCount + textureCoordinateByteCount};
        const Containers::ArrayView<Vector3> vertexPositions{
            reinterpret_cast<Vector3*>(vertexData.data()), vertexCount};
        const Containers::ArrayView<Vector3> vertexNormalsView{
            reinterpret_cast<Vector3*>(vertexData.data() + positionByteCount), vertexCount};
        for(std::size_t i = 0; i != vertexCount; ++i) {
            vertexPositions[i] = positions[sourcePositions[i]];
            vertexNormalsView[i] = vertexNormals[i];
        }
        if(hasTextureCoordinates) {
            const Containers::ArrayView<Vector2> uvView{
                reinterpret_cast<Vector2*>(vertexData.data() + positionByteCount + normalByteCount),
                vertexCount};
            for(std::size_t i = 0; i != vertexCount; ++i)
                uvView[i] = vertexTextureCoordinates[i];
        }

        /* 4-byte indices are enough for any mesh this loader will ever see;
           MeshData wants them as raw bytes plus a MeshIndexData describing the
           type, both pointing into the same block */
        Containers::Array<char> indexData{indices.size()*sizeof(UnsignedInt)};
        std::memcpy(indexData.data(), indices.data(), indexData.size());
        const Containers::ArrayView<const UnsignedInt> indexView{
            reinterpret_cast<const UnsignedInt*>(indexData.data()), indices.size()};

        const Trade::MeshAttributeData positionAttribute{Trade::MeshAttribute::Position,
            Containers::ArrayView<const Vector3>{vertexPositions}};
        const Trade::MeshAttributeData normalAttribute{Trade::MeshAttribute::Normal,
            Containers::ArrayView<const Vector3>{vertexNormalsView}};

        /* Two separate returns instead of an attribute list built at runtime:
           MeshData takes it as an initializer_list, whose size is fixed at the
           call site */
        if(hasTextureCoordinates) {
            const Containers::ArrayView<const Vector2> textureCoordinateView{
                reinterpret_cast<const Vector2*>(vertexData.data() + positionByteCount + normalByteCount),
                vertexCount};
            return Trade::MeshData{MeshPrimitive::Triangles,
                std::move(indexData),
                Trade::MeshIndexData{indexView},
                std::move(vertexData),
                {positionAttribute, normalAttribute,
                 Trade::MeshAttributeData{Trade::MeshAttribute::TextureCoordinates,
                     textureCoordinateView}}};
        }

        return Trade::MeshData{MeshPrimitive::Triangles,
            std::move(indexData),
            Trade::MeshIndexData{indexView},
            std::move(vertexData),
            {positionAttribute, normalAttribute}};

    } catch(const std::exception& e) {
        /* std::stoi throws on malformed indices; turn that into an error string
           instead of letting it escape into the application */
        error = "Cannot parse " + filename + ": " + e.what();
        return {};
    }
}

}  // namespace ObjLoader
