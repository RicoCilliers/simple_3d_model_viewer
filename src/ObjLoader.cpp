#include "ObjLoader.h"

#include <charconv>
#include <cstring>
#include <exception>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <Corrade/Containers/Array.h>
#include <Corrade/Containers/ArrayView.h>

#include <Magnum/Math/Vector2.h>
#include <Magnum/Math/Vector3.h>
#include <Magnum/Trade/MeshData.h>

#include <fast_float.h>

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

/** @brief Parses a float, returns @cpp false @ce if @p p doesn't start with one
 *
 * fast_float rather than @ref std::from_chars: the standard library's float
 * parser is not the Eisel-Lemire algorithm, and measured ~130 ns per value on
 * the decimals an OBJ contains against ~35 ns here -- and a third of the load
 * time of a big model goes into this one call. The parsed values are identical,
 * including the @cpp nan @ce / @cpp inf @ce forms and out-of-range input, which
 * both reject.
 */
bool parseFloat(const char*& p, const char* end, Float& value) {
    const char* start = dropWhitespace(p, end);
    /* from_chars() deliberately rejects a leading '+', OBJ files do use it */
    if(start != end && *start == '+') ++start;

    const fast_float::from_chars_result result = fast_float::from_chars(start, end, value);
    if(result.ec != std::errc{} || result.ptr == start) return false;
    p = result.ptr;
    return true;
}

/** @brief Reads a file line by line through a fixed-size buffer
 *
 * The parser needs one line at a time, so there is no reason to hold a whole
 * model file in memory: this keeps a chunk and carries the tail of a line that
 * got cut off by a chunk boundary over to the next read, which is the only
 * tricky part. Lines are returned without their newline and without a trailing
 * @cb{.obj} \\r @ce being stripped, because the tokenizer treats every byte up
 * to space as whitespace anyway.
 */
class LineReader {
    public:
        explicit LineReader(const std::string& filename):
            _file{filename, std::ios::binary}, _buffer(chunkSize) {}

        /** Whether the file could be opened */
        explicit operator bool() const { return bool(_file); }

        /** @brief Next line, or @cpp false @ce at the end of the file */
        bool next(const char*& begin, const char*& end) {
            while(true) {
                if(_consume != _size) {
                    char* const data = _buffer.data();
                    const char* const newline = static_cast<const char*>(
                        std::memchr(data + _consume, '\n', _size - _consume));
                    if(newline) {
                        begin = data + _consume;
                        end = newline;
                        _consume = std::size_t(newline - data) + 1;
                        return true;
                    }
                    if(_eof) {
                        /* Last line, without a trailing newline */
                        begin = data + _consume;
                        end = data + _size;
                        _consume = _size;
                        return true;
                    }

                } else if(_eof) {
                    return false;
                }

                /* Move the beginning of the unfinished line to the front and
                   read another chunk behind it */
                if(_consume) {
                    std::memmove(_buffer.data(), _buffer.data() + _consume, _size - _consume);
                    _size -= _consume;
                    _consume = 0;
                }
                if(_size == _buffer.size()) {
                    /* A single line longer than the chunk: an n-gon with
                       thousands of corners, or a very long comment */
                    _buffer.resize(_buffer.size()*2);
                }

                const std::size_t space = _buffer.size() - _size;
                _file.read(_buffer.data() + _size, std::streamsize(space));
                const std::size_t read = std::size_t(_file.gcount());
                _size += read;
                /* A short read means the file ended */
                if(read != space) _eof = true;
            }
        }

    private:
        /* Big enough that the per-chunk overhead disappears, small enough to
           stay out of the way of the mesh data */
        static constexpr std::size_t chunkSize = 1 << 20;

        std::ifstream _file;
        std::vector<char> _buffer;
        /** Valid bytes in @ref _buffer */
        std::size_t _size = 0;
        /** Offset of the start of the next line in @ref _buffer */
        std::size_t _consume = 0;
        bool _eof = false;
};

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

Containers::Optional<Trade::MeshData> loadObj(const std::string& filename, std::string& error,
                                              LoadStats* stats) {
    /* Problems are reported through @p error instead of exceptions, so a caller
       can keep showing the previous model when a load fails */
    LineReader reader{filename};
    if(!reader) {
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

        /* What the repair in the merging step below threw away, so the caller
           can mention it instead of silently showing a partial model */
        UnsignedInt invalidFaces = 0;
        UnsignedInt degenerateTriangles = 0;

        /* Lines arrive from a fixed-size buffer, so the loop below only moves
           pointers and a model file never has to be resident in one piece.
           Dispatch on the first character keeps the common lines cheap;
           anything unrecognized is skipped by not matching a keyword --
           comments, materials, groups, smoothing groups, object names and so on
           are all ignored. */
        /* Scratch buffer for polygons with four or more corners. Kept across
           faces so the capacity of the largest face is allocated once instead of
           a heap allocation per face line -- on a 25M-face scan that alone was
           worth several percent. */
        std::vector<FaceVertex> face;

        const char* line;
        const char* lineEnd;
        while(reader.next(line, lineEnd)) {
            const char* cursor = dropWhitespace(line, lineEnd);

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
                   Blender and most other exporters write.

                   A face with an index outside the v/vt/vn lists is dropped and
                   counted, not fatal: this is a viewer, it should show what it
                   can instead of refusing a model because one face is broken.

                   UV and normal indices are ignored outright when the file has
                   no vt/vn lists at all. Files that write `f 1//1` against
                   normals they never define exist in the wild, and treating
                   those references as errors would reject otherwise fine models
                   -- Blender's importer does the same. */
                bool faceValid = true;
                std::size_t cornerCount = 0;
                /* The first three corners land in locals, so a triangle -- which
                   is all a scan or a decimated export is made of -- never
                   touches the heap. Only a fourth corner switches to the vector */
                FaceVertex triangle[3];
                bool usingFaceVector = false;
                while((cursor = dropWhitespace(cursor, lineEnd)) != lineEnd && *cursor != '#') {
                    Int position, textureCoordinate, normal;
                    parseFaceVertex(cursor, lineEnd, position, textureCoordinate, normal);

                    /* The only check the ingestion does: the indices address the
                       v/vt/vn arrays and end up in the vertex keys, so they have
                       to be in range before anything is stored */
                    const Int resolvedPosition = resolveIndex(position, positions.size());
                    if(resolvedPosition < 0 || resolvedPosition >= Int(positions.size())) {
                        faceValid = false;
                        break;
                    }

                    Int resolvedNormal = -1;
                    if(!normals.empty()) {
                        resolvedNormal = resolveIndex(normal, normals.size());
                        if(resolvedNormal < 0 || resolvedNormal >= Int(normals.size())) {
                            faceValid = false;
                            break;
                        }
                    }

                    Int resolvedTextureCoordinate = -1;
                    if(!textureCoordinates.empty()) {
                        resolvedTextureCoordinate = resolveIndex(textureCoordinate,
                                                                 textureCoordinates.size());
                        if(resolvedTextureCoordinate < 0 ||
                           resolvedTextureCoordinate >= Int(textureCoordinates.size())) {
                            faceValid = false;
                            break;
                        }
                    }

                    const FaceVertex corner{resolvedPosition, resolvedNormal, resolvedTextureCoordinate};
                    if(cornerCount < 3) {
                        triangle[cornerCount] = corner;
                    } else {
                        if(!usingFaceVector) {
                            usingFaceVector = true;
                            face.clear();
                            face.push_back(triangle[0]);
                            face.push_back(triangle[1]);
                            face.push_back(triangle[2]);
                        }
                        face.push_back(corner);
                    }
                    ++cornerCount;

                    /* Skip the rest of the token, in case a file writes more
                       than the three indices the format defines */
                    cursor = dropNonWhitespace(cursor, lineEnd);
                }

                if(!faceValid) {
                    ++invalidFaces;
                    continue;
                }

                /* Triangulate with a triangle fan: (0,1,2), (0,2,3), ..., which is
                   correct for the convex polygons Blender and most other
                   exporters write. Fewer than three corners produce nothing */
                if(usingFaceVector) {
                    for(std::size_t i = 2; i < face.size(); ++i) {
                        faceVertices.push_back(face[0]);
                        faceVertices.push_back(face[i - 1]);
                        faceVertices.push_back(face[i]);
                    }
                } else if(cornerCount == 3) {
                    faceVertices.push_back(triangle[0]);
                    faceVertices.push_back(triangle[1]);
                    faceVertices.push_back(triangle[2]);
                }
            }
        }

        /* Also catches files that aren't OBJ at all -- they simply have no
           faces */
        if(faceVertices.empty()) {
            error = "No faces found in " + filename;
            return {};
        }

        /* Repair: a triangle that uses the same position twice has no area, so
           drop it. Done as an in-place compaction of the corner list, which
           keeps the merging loop below as tight as it was -- routing the merge
           through a per-corner helper instead cost ~8% of the whole load, far
           more than this check is worth. */
        std::size_t writeIndex = 0;
        for(std::size_t i = 0; i != faceVertices.size(); i += 3) {
            const FaceVertex a = faceVertices[i];
            const FaceVertex b = faceVertices[i + 1];
            const FaceVertex c = faceVertices[i + 2];
            if(a.position == b.position ||
               b.position == c.position ||
               a.position == c.position) {
                ++degenerateTriangles;
                continue;
            }
            faceVertices[writeIndex++] = a;
            faceVertices[writeIndex++] = b;
            faceVertices[writeIndex++] = c;
        }
        faceVertices.resize(writeIndex);

        /* One entry per vertex, holding the three source indices it was built
           from; the attribute values are looked up at the end, which keeps this
           array at 12 bytes per vertex instead of 32 */
        std::vector<FaceVertex> vertices;
        bool hasTextureCoordinates = false;

        std::vector<UnsignedInt> indices;
        indices.reserve(faceVertices.size());

        if(normals.empty() && textureCoordinates.empty()) {
            /* No vt/vn in the file at all -- which is what a scan or a decimated
               export is -- so a corner's key is nothing but its position index.
               Then the merge is a direct lookup: one array indexed by position
               instead of a hash table with a slot per corner. On a 1.4 GB scan
               that is ~50 MB and a single memory access per corner, against
               537 MB and a probe. */
            std::vector<UnsignedInt> positionToVertex(positions.size(), ~UnsignedInt{});
            vertices.reserve(positions.size());
            for(const FaceVertex& corner: faceVertices) {
                UnsignedInt& vertex = positionToVertex[UnsignedInt(corner.position)];
                if(vertex == ~UnsignedInt{}) {
                    vertex = UnsignedInt(vertices.size());
                    vertices.push_back(corner);
                }
                indices.push_back(vertex);
            }

        } else {
            /* Merge duplicate (position, normal, texture coordinate) triples so
               the mesh can be indexed. All three have to be part of the key: the
               same position needs separate vertices where two faces disagree on
               the normal (hard edges) or on the UV (texture seams).

               An open-addressing table instead of a std::map: one flat
               allocation rather than a heap node per corner, and probing rather
               than a tree walk. Vertices are appended in first-seen order, so
               the mesh is as deterministic as before. The table has at least one
               slot per corner plus one, so even a file where no corner repeats
               -- every corner its own vertex -- cannot fill it. */
            std::size_t tableSize = 16;
            while(tableSize <= faceVertices.size()) tableSize <<= 1;
            std::vector<UnsignedInt> slots(tableSize, 0); /* 0 = empty, else index + 1 */
            const std::size_t slotMask = tableSize - 1;

            for(const FaceVertex& corner: faceVertices) {
                /* The indices are small and mostly sequential, so multiplying
                   each by a different odd constant and folding the high bits down
                   spreads them well enough for linear probing */
                UnsignedLong hash =
                    UnsignedLong(UnsignedInt(corner.position))*0x9E3779B185EBCA87ull ^
                    UnsignedLong(UnsignedInt(corner.normal))*0xC2B2AE3D27D4EB4Full ^
                    UnsignedLong(UnsignedInt(corner.textureCoordinate))*0x165667B19E3779F9ull;
                hash ^= hash >> 31;

                std::size_t slot = std::size_t(hash) & slotMask;
                UnsignedInt index = ~UnsignedInt{};
                while(const UnsignedInt entry = slots[slot]) {
                    const FaceVertex& candidate = vertices[entry - 1];
                    if(candidate.position == corner.position &&
                       candidate.normal == corner.normal &&
                       candidate.textureCoordinate == corner.textureCoordinate) {
                        index = entry - 1;
                        break;
                    }
                    slot = (slot + 1) & slotMask;
                }

                if(index == ~UnsignedInt{}) {
                    index = UnsignedInt(vertices.size());
                    vertices.push_back(corner);
                    slots[slot] = index + 1;
                    if(corner.textureCoordinate >= 0) hasTextureCoordinates = true;
                }

                indices.push_back(index);
            }
        }

        if(stats) *stats = LoadStats{invalidFaces, degenerateTriangles};

        /* Every face can be broken, in which case there is nothing to show. The
           caller must not get an empty mesh -- it would index positions[0] */
        if(indices.empty()) {
            error = "No usable faces in " + filename;
            return {};
        }

        /* The corners are of no further use, and on a big file they are the
           largest block of memory in the loader */
        std::vector<FaceVertex>().swap(faceVertices);

        /* If the file has no normals, generate smooth ones from the triangles.
           They're accumulated per position (not per vertex) so that UV seams
           don't introduce a shading discontinuity, and picked up again when the
           vertices are packed below. */
        std::vector<Vector3> generatedNormals;
        if(normals.empty()) {
            generatedNormals.assign(positions.size(), Vector3{0.0f});
            for(std::size_t i = 0; i != indices.size(); i += 3) {
                const UnsignedInt a = UnsignedInt(vertices[indices[i]].position);
                const UnsignedInt b = UnsignedInt(vertices[indices[i + 1]].position);
                const UnsignedInt c = UnsignedInt(vertices[indices[i + 2]].position);

                /* Deliberately not normalized so that bigger triangles
                   contribute more to the resulting vertex normal */
                const Vector3 normal = Math::cross(positions[b] - positions[a],
                                                   positions[c] - positions[a]);
                generatedNormals[a] += normal;
                generatedNormals[b] += normal;
                generatedNormals[c] += normal;
            }

            for(Vector3& normal: generatedNormals) {
                /* A position that only belongs to degenerate (zero-area)
                   triangles has a zero-length sum; give it an arbitrary
                   direction instead of dividing by zero */
                const Float length = normal.length();
                normal = length > 0.0f ? normal/length : Vector3::zAxis();
            }
        }

        /* Trade::MeshData describes one contiguous block of vertex memory, so
           all attributes are packed into a single Array<char>: positions first,
           then normals, then optionally texture coordinates. The offsets are
           multiples of 4 (one Vector3) and 8 (two Vector3s), so the typed views
           created by reinterpret_cast are properly aligned.

           These views only fill the buffer and describe the attributes;
           MeshData takes over the buffer and stores the attributes relative to
           it, so nothing dangles once the local vectors above go away. */
        const std::size_t vertexCount = vertices.size();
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
            const FaceVertex& vertex = vertices[i];
            vertexPositions[i] = positions[UnsignedInt(vertex.position)];
            /* A corner whose face didn't write a normal gets a zero one; if the
               file has no normals at all they were generated above */
            vertexNormalsView[i] = generatedNormals.empty() ?
                (vertex.normal >= 0 ? normals[vertex.normal] : Vector3{0.0f}) :
                generatedNormals[UnsignedInt(vertex.position)];
        }
        if(hasTextureCoordinates) {
            const Containers::ArrayView<Vector2> uvView{
                reinterpret_cast<Vector2*>(vertexData.data() + positionByteCount + normalByteCount),
                vertexCount};
            for(std::size_t i = 0; i != vertexCount; ++i)
                uvView[i] = vertices[i].textureCoordinate >= 0 ?
                    textureCoordinates[vertices[i].textureCoordinate] : Vector2{0.0f};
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
