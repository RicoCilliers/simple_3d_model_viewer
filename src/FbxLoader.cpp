#include "FbxLoader.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <Corrade/Containers/Array.h>
#include <Corrade/Containers/ArrayView.h>

#include <Magnum/Math/Functions.h>
#include <Magnum/Math/Vector2.h>
#include <Magnum/Math/Vector3.h>
#include <Magnum/Trade/MeshData.h>

/*
    Pipeline:

    1. let Assimp parse the file, triangulate it and bake the node hierarchy
       into the vertices, so every mesh ends up in one common space,
    2. copy all meshes one after another into flat position/normal/UV/index
       arrays, generating smooth normals for meshes that have none,
    3. pack everything into a Trade::MeshData the same way ObjLoader does.

    FBX is a scene format, but this viewer draws a single mesh with a fixed
    material, so the scene is flattened rather than kept as a hierarchy.
*/

using namespace Magnum;

namespace FbxLoader {

namespace {

Vector3 position(const aiVector3D& v) {
    return Vector3{v.x, v.y, v.z};
}

/** @brief Smooth normals for a mesh that doesn't provide any
 *
 * Face normals are accumulated per vertex and normalized, so vertices shared
 * between triangles end up with an averaged normal. Deliberately not normalized
 * while accumulating so bigger triangles contribute more.
 */
std::vector<Vector3> generateNormals(const aiMesh& mesh) {
    std::vector<Vector3> normals(mesh.mNumVertices, Vector3{0.0f});
    for(unsigned int i = 0; i != mesh.mNumFaces; ++i) {
        const aiFace& face = mesh.mFaces[i];
        /* Triangles for a triangulated mesh, but handle any polygon */
        for(unsigned int j = 2; j < face.mNumIndices; ++j) {
            const unsigned int ia = face.mIndices[0],
                ib = face.mIndices[j - 1],
                ic = face.mIndices[j];
            const Vector3 normal = Math::cross(position(mesh.mVertices[ib]) - position(mesh.mVertices[ia]),
                                               position(mesh.mVertices[ic]) - position(mesh.mVertices[ia]));
            normals[ia] += normal;
            normals[ib] += normal;
            normals[ic] += normal;
        }
    }

    for(Vector3& normal: normals) {
        /* Degenerate triangles leave a zero-length sum; avoid dividing by zero */
        const Float length = normal.length();
        normal = length > 0.0f ? normal/length : Vector3::zAxis();
    }

    return normals;
}

}  // namespace

Containers::Optional<Trade::MeshData> loadFbx(const std::string& filename, std::string& error) {
    Assimp::Importer importer;

    /* Triangulate, weld identical vertices, and bake node transforms into the
       vertices so all meshes share one space and can be merged. Assimp keeps
       the right-handed CCW convention Magnum expects, so no axis flipping. */
    const aiScene* scene = importer.ReadFile(filename,
        aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_PreTransformVertices);
    if(!scene) {
        error = "Cannot load " + filename + ": " + importer.GetErrorString();
        return {};
    }
    if(scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) {
        error = "Incomplete scene in " + filename + ": " + importer.GetErrorString();
        return {};
    }

    std::vector<Vector3> positions;
    std::vector<Vector3> normals;
    std::vector<Vector2> textureCoordinates;
    std::vector<UnsignedInt> indices;
    bool hasTextureCoordinates = false;

    for(unsigned int m = 0; m != scene->mNumMeshes; ++m) {
        const aiMesh& mesh = *scene->mMeshes[m];
        if(!mesh.mNumVertices) continue;

        const UnsignedInt firstVertex = positions.size();

        /* Positions */
        positions.reserve(positions.size() + mesh.mNumVertices);
        for(unsigned int i = 0; i != mesh.mNumVertices; ++i)
            positions.push_back(position(mesh.mVertices[i]));

        /* Normals: copied as-is, or generated for a mesh that has none */
        if(mesh.mNormals) {
            normals.reserve(normals.size() + mesh.mNumVertices);
            for(unsigned int i = 0; i != mesh.mNumVertices; ++i)
                normals.push_back(position(mesh.mNormals[i]));
        } else {
            const std::vector<Vector3> generated = generateNormals(mesh);
            normals.insert(normals.end(), generated.begin(), generated.end());
        }

        /* Texture coordinates: only UV channel 0 is read; meshes without them
           get zeros, and the attribute is emitted if any mesh has them at all.
           Note FBX stores V top-down while the OBJ loader passes it through
           unchanged, so the two formats' UVs are vertically mirrored relative
           to each other -- it only matters once textures are actually used. */
        if(mesh.HasTextureCoords(0)) {
            hasTextureCoordinates = true;
            textureCoordinates.reserve(textureCoordinates.size() + mesh.mNumVertices);
            for(unsigned int i = 0; i != mesh.mNumVertices; ++i) {
                const aiVector3D& uv = mesh.mTextureCoords[0][i];
                textureCoordinates.push_back(Vector2{uv.x, uv.y});
            }
        } else {
            textureCoordinates.insert(textureCoordinates.end(), mesh.mNumVertices, Vector2{0.0f});
        }

        /* Indices, fan-triangulated if Assimp handed us polygons anyway */
        for(unsigned int i = 0; i != mesh.mNumFaces; ++i) {
            const aiFace& face = mesh.mFaces[i];
            for(unsigned int j = 2; j < face.mNumIndices; ++j) {
                indices.push_back(firstVertex + face.mIndices[0]);
                indices.push_back(firstVertex + face.mIndices[j - 1]);
                indices.push_back(firstVertex + face.mIndices[j]);
            }
        }
    }

    if(indices.empty()) {
        error = "No meshes found in " + filename;
        return {};
    }

    /* Pack the attributes into a single vertex buffer exactly like ObjLoader
       does: positions first, then normals, then optionally texture coordinates.
       MeshData takes ownership of the buffers and stores the attributes
       relative to them, so nothing dangles once the vectors above go away. */
    const std::size_t vertexCount = positions.size();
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
        vertexPositions[i] = positions[i];
        vertexNormalsView[i] = normals[i];
    }
    if(hasTextureCoordinates) {
        const Containers::ArrayView<Vector2> uvView{
            reinterpret_cast<Vector2*>(vertexData.data() + positionByteCount + normalByteCount),
            vertexCount};
        for(std::size_t i = 0; i != vertexCount; ++i)
            uvView[i] = textureCoordinates[i];
    }

    Containers::Array<char> indexData{indices.size()*sizeof(UnsignedInt)};
    std::memcpy(indexData.data(), indices.data(), indexData.size());
    const Containers::ArrayView<const UnsignedInt> indexView{
        reinterpret_cast<const UnsignedInt*>(indexData.data()), indices.size()};

    const Trade::MeshAttributeData positionAttribute{Trade::MeshAttribute::Position,
        Containers::ArrayView<const Vector3>{vertexPositions}};
    const Trade::MeshAttributeData normalAttribute{Trade::MeshAttribute::Normal,
        Containers::ArrayView<const Vector3>{vertexNormalsView}};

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
}

}  // namespace FbxLoader
