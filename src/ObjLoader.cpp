#include "ObjLoader.h"

#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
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
 * point, see resolveIndex().
 */
void parseFaceVertex(const std::string& token, Int& position, Int& textureCoordinate, Int& normal) {
    position = textureCoordinate = normal = 0;

    const std::size_t firstSlash = token.find('/');
    const std::string positionString = token.substr(0, firstSlash);
    if(!positionString.empty()) position = std::stoi(positionString);
    if(firstSlash == std::string::npos) return;

    const std::size_t secondSlash = token.find('/', firstSlash + 1);
    const std::string textureCoordinateString = token.substr(firstSlash + 1,
        secondSlash == std::string::npos ? std::string::npos : secondSlash - firstSlash - 1);
    if(!textureCoordinateString.empty()) textureCoordinate = std::stoi(textureCoordinateString);
    if(secondSlash == std::string::npos) return;

    const std::string normalString = token.substr(secondSlash + 1);
    if(!normalString.empty()) normal = std::stoi(normalString);
}

}  // namespace

Containers::Optional<Trade::MeshData> loadObj(const std::string& filename, std::string& error) {
    /* Problems are reported through @p error instead of exceptions, so a caller
       can keep showing the previous model when a load fails */
    std::ifstream file{filename};
    if(!file) {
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

        std::string line;
        while(std::getline(file, line)) {
            std::istringstream stream{line};
            std::string keyword;
            stream >> keyword;

            /* Only the first three components of a vertex and the first two of a
               texture coordinate are read; a trailing w or per-vertex colors are
               ignored. A malformed line leaves the missing components at zero,
               as Magnum's vectors are zero-initialized. */
            if(keyword == "v") {
                Vector3 position;
                stream >> position.x() >> position.y() >> position.z();
                positions.push_back(position);

            } else if(keyword == "vn") {
                Vector3 normal;
                stream >> normal.x() >> normal.y() >> normal.z();
                normals.push_back(normal);

            } else if(keyword == "vt") {
                Vector2 textureCoordinate;
                stream >> textureCoordinate.x() >> textureCoordinate.y();
                textureCoordinates.push_back(textureCoordinate);

            } else if(keyword == "f") {
                /* Gather the whole face and triangulate it with a triangle fan:
                   (0,1,2), (0,2,3), ... which is correct for the convex polygons
                   Blender and most other exporters write */
                std::vector<FaceVertex> face;
                std::string token;
                while(stream >> token) {
                    Int position, textureCoordinate, normal;
                    parseFaceVertex(token, position, textureCoordinate, normal);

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
                }

                for(std::size_t i = 2; i < face.size(); ++i) {
                    faceVertices.push_back(face[0]);
                    faceVertices.push_back(face[i - 1]);
                    faceVertices.push_back(face[i]);
                }
            }

            /* Everything else (comments, materials, groups, smoothing groups,
               ...) is ignored */
        }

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
