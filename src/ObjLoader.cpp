#include "ObjLoader.h"

#include <charconv>
#include <cstdint>
#include <cstring>
#include <exception>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "TextReader.h"

/*
    Pipeline (see ObjLoader.h for what is and isn't supported):

    1. read the v / vn / vt lists and the faces in one pass,
    2. split every face into triangles,
    3. merge identical (position, normal, texture coordinate) triples into an
       indexed vertex list,
    4. generate smooth normals for the faces that have none,
    5. look the attribute values up into a Mesh.

    Only geometry is handled -- materials, groups and smoothing groups are
    ignored, and texture coordinates are passed through without any texture.
*/

namespace ObjLoader {

namespace {

using namespace TextReader;

/** @brief Parses an integer, returns @cpp false @ce if @p p doesn't start with one
 *
 * On failure @p p is left untouched, so a caller parsing a fixed number of
 * values stops at the first malformed one instead of resynchronizing.
 */
bool parseInt(const char*& p, const char* end, std::int32_t& value) {
    const char* const start = dropWhitespace(p, end);
    const std::from_chars_result result = std::from_chars(start, end, value);
    if(result.ec != std::errc{} || result.ptr == start) return false;
    p = result.ptr;
    return true;
}

/** @brief Resolve a 1-based OBJ index
 *
 * Positive values are made 0-based, negative values count from the end of the
 * array, and @cpp 0 @ce (the attribute wasn't present in the file) becomes
 * @cpp -1 @ce so the caller can tell it apart from a valid index.
 */
std::int32_t resolveIndex(std::int32_t index, std::size_t count) {
    if(index > 0) return index - 1;
    if(index < 0) return std::int32_t(count) + index;
    return -1;
}

/** @brief Parse a single @cb{.obj} v/vt/vn @ce face vertex
 *
 * Accepts all forms the format allows -- @cb{.obj} v @ce, @cb{.obj} v/vt @ce,
 * @cb{.obj} v//vn @ce and @cb{.obj} v/vt/vn @ce -- with missing components
 * returned as @cpp 0 @ce. The indices are 1-based and may be negative at this
 * point, see resolveIndex(). Parses in place, without copying the token out.
 */
void parseFaceVertex(const char*& p, const char* end, std::int32_t& position, std::int32_t& textureCoordinate, std::int32_t& normal) {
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

std::optional<Mesh> loadObj(const std::string& filename, std::string& error, LoadStats* stats) {
    /* Problems are reported through @p error instead of exceptions, so a caller
       can keep showing the previous model when a load fails */
    LineReader reader{filename};
    if(!reader) {
        error = "Cannot open " + filename;
        return {};
    }

    try {
        std::vector<Vec3> positions;
        std::vector<Vec3> normals;
        std::vector<Vec2> textureCoordinates;

        /** Face vertex as written in the file, with resolved indices */
        struct FaceVertex {
            std::int32_t position;
            std::int32_t normal;
            std::int32_t textureCoordinate;
        };
        /* All face vertices of the file, already split into triangles */
        std::vector<FaceVertex> faceVertices;

        /* What the repair in the merging step below threw away, so the caller
           can mention it instead of silently showing a partial model */
        std::uint32_t invalidFaces = 0;
        std::uint32_t degenerateTriangles = 0;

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
                   components at zero. */
                if(parseKeyword(cursor, lineEnd, "v", 1)) {
                    Vec3 position;
                    parseFloat(cursor, lineEnd, position.x);
                    parseFloat(cursor, lineEnd, position.y);
                    parseFloat(cursor, lineEnd, position.z);
                    positions.push_back(position);

                } else if(parseKeyword(cursor, lineEnd, "vn", 2)) {
                    Vec3 normal;
                    parseFloat(cursor, lineEnd, normal.x);
                    parseFloat(cursor, lineEnd, normal.y);
                    parseFloat(cursor, lineEnd, normal.z);
                    normals.push_back(normal);

                } else if(parseKeyword(cursor, lineEnd, "vt", 2)) {
                    Vec2 textureCoordinate;
                    parseFloat(cursor, lineEnd, textureCoordinate.x);
                    parseFloat(cursor, lineEnd, textureCoordinate.y);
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
                   -- Blender's importer does the same.

                   Leaving a UV or normal out is not an error either: the format
                   allows it per face, and exporters do it when only some of the
                   objects in a scene have UVs. Such an index is 0 here. */
                bool faceValid = true;
                std::size_t cornerCount = 0;
                /* The first three corners land in locals, so a triangle -- which
                   is all a scan or a decimated export is made of -- never
                   touches the heap. Only a fourth corner switches to the vector */
                FaceVertex triangle[3];
                bool usingFaceVector = false;
                while((cursor = dropWhitespace(cursor, lineEnd)) != lineEnd && *cursor != '#') {
                    std::int32_t position, textureCoordinate, normal;
                    parseFaceVertex(cursor, lineEnd, position, textureCoordinate, normal);

                    /* The only check the ingestion does: the indices address the
                       v/vt/vn arrays and end up in the vertex keys, so they have
                       to be in range before anything is stored */
                    const std::int32_t resolvedPosition = resolveIndex(position, positions.size());
                    if(resolvedPosition < 0 || resolvedPosition >= std::int32_t(positions.size())) {
                        faceValid = false;
                        break;
                    }

                    std::int32_t resolvedNormal = -1;
                    if(normal != 0 && !normals.empty()) {
                        resolvedNormal = resolveIndex(normal, normals.size());
                        if(resolvedNormal < 0 || resolvedNormal >= std::int32_t(normals.size())) {
                            faceValid = false;
                            break;
                        }
                    }

                    std::int32_t resolvedTextureCoordinate = -1;
                    if(textureCoordinate != 0 && !textureCoordinates.empty()) {
                        resolvedTextureCoordinate = resolveIndex(textureCoordinate,
                                                                 textureCoordinates.size());
                        if(resolvedTextureCoordinate < 0 ||
                           resolvedTextureCoordinate >= std::int32_t(textureCoordinates.size())) {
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
        bool missingNormals = normals.empty();

        std::vector<std::uint32_t> indices;
        indices.reserve(faceVertices.size());

        if(normals.empty() && textureCoordinates.empty()) {
            /* No vt/vn in the file at all -- which is what a scan or a decimated
               export is -- so a corner's key is nothing but its position index.
               Then the merge is a direct lookup: one array indexed by position
               instead of a hash table with a slot per corner. On a 1.4 GB scan
               that is ~50 MB and a single memory access per corner, against
               537 MB and a probe. */
            std::vector<std::uint32_t> positionToVertex(positions.size(), ~std::uint32_t{});
            vertices.reserve(positions.size());
            for(const FaceVertex& corner: faceVertices) {
                std::uint32_t& vertex = positionToVertex[std::uint32_t(corner.position)];
                if(vertex == ~std::uint32_t{}) {
                    vertex = std::uint32_t(vertices.size());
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
            std::vector<std::uint32_t> slots(tableSize, 0); /* 0 = empty, else index + 1 */
            const std::size_t slotMask = tableSize - 1;

            for(const FaceVertex& corner: faceVertices) {
                /* The indices are small and mostly sequential, so multiplying
                   each by a different odd constant and folding the high bits down
                   spreads them well enough for linear probing */
                std::uint64_t hash =
                    std::uint64_t(std::uint32_t(corner.position))*0x9E3779B185EBCA87ull ^
                    std::uint64_t(std::uint32_t(corner.normal))*0xC2B2AE3D27D4EB4Full ^
                    std::uint64_t(std::uint32_t(corner.textureCoordinate))*0x165667B19E3779F9ull;
                hash ^= hash >> 31;

                std::size_t slot = std::size_t(hash) & slotMask;
                std::uint32_t index = ~std::uint32_t{};
                while(const std::uint32_t entry = slots[slot]) {
                    const FaceVertex& candidate = vertices[entry - 1];
                    if(candidate.position == corner.position &&
                       candidate.normal == corner.normal &&
                       candidate.textureCoordinate == corner.textureCoordinate) {
                        index = entry - 1;
                        break;
                    }
                    slot = (slot + 1) & slotMask;
                }

                if(index == ~std::uint32_t{}) {
                    index = std::uint32_t(vertices.size());
                    vertices.push_back(corner);
                    slots[slot] = index + 1;
                    if(corner.textureCoordinate >= 0) hasTextureCoordinates = true;
                    if(corner.normal < 0) missingNormals = true;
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

        /* If any corner has no normal, generate smooth ones from the triangles.
           They're accumulated per position (not per vertex) so that UV seams
           don't introduce a shading discontinuity, and picked up again when the
           vertices are packed below. */
        std::vector<Vec3> generatedNormals;
        if(missingNormals) {
            generatedNormals.assign(positions.size(), Vec3{});
            for(std::size_t i = 0; i != indices.size(); i += 3) {
                const std::uint32_t a = std::uint32_t(vertices[indices[i]].position);
                const std::uint32_t b = std::uint32_t(vertices[indices[i + 1]].position);
                const std::uint32_t c = std::uint32_t(vertices[indices[i + 2]].position);

                /* Deliberately not normalized so that bigger triangles
                   contribute more to the resulting vertex normal */
                const Vec3 normal = cross(positions[b] - positions[a],
                                          positions[c] - positions[a]);
                generatedNormals[a] = generatedNormals[a] + normal;
                generatedNormals[b] = generatedNormals[b] + normal;
                generatedNormals[c] = generatedNormals[c] + normal;
            }

            /* A position that only belongs to degenerate (zero-area) triangles
               has a zero-length sum and gets an arbitrary direction */
            for(Vec3& normal: generatedNormals) normal = normalizedOrZ(normal);
        }

        /* Look up the values the merged vertices refer to */
        const std::size_t vertexCount = vertices.size();
        Mesh mesh;
        mesh.positions.resize(vertexCount);
        mesh.normals.resize(vertexCount);
        for(std::size_t i = 0; i != vertexCount; ++i) {
            const FaceVertex& vertex = vertices[i];
            mesh.positions[i] = positions[std::uint32_t(vertex.position)];
            mesh.normals[i] = vertex.normal >= 0 ? normals[std::uint32_t(vertex.normal)] :
                generatedNormals[std::uint32_t(vertex.position)];
        }
        if(hasTextureCoordinates) {
            mesh.textureCoordinates.resize(vertexCount);
            for(std::size_t i = 0; i != vertexCount; ++i)
                if(vertices[i].textureCoordinate >= 0)
                    mesh.textureCoordinates[i] =
                        textureCoordinates[std::uint32_t(vertices[i].textureCoordinate)];
        }
        mesh.indices = std::move(indices);
        return mesh;

    } catch(const std::exception& e) {
        /* std::stoi throws on malformed indices; turn that into an error string
           instead of letting it escape into the application */
        error = "Cannot parse " + filename + ": " + e.what();
        return {};
    }
}

}  // namespace ObjLoader
