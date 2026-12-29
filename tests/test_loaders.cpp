/*
    Loads the small files in test_geometry/ and checks what comes out.

    Every file is checked for a sane mesh (see checkMesh()) and for the number of
    triangles it is known to hold. When a loader bug gets fixed, add the smallest
    file that shows it here.

    Usage: loader_tests <test_geometry directory>
*/

#include "FbxLoader.h"
#include "ObjLoader.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& name, const char* what) {
    if(condition) return;
    std::printf("FAILED  %s: %s\n", name.c_str(), what);
    ++failures;
}

/** What has to hold for every mesh, no matter which file it came from */
void checkMesh(const Mesh& mesh, const std::string& name) {
    check(mesh.normals.size() == mesh.positions.size(), name, "one normal per vertex");
    check(mesh.textureCoordinates.empty() ||
          mesh.textureCoordinates.size() == mesh.positions.size(), name, "one UV per vertex");

    bool indicesInRange = true;
    for(const std::uint32_t index: mesh.indices)
        if(index >= mesh.positions.size()) indicesInRange = false;
    check(indicesInRange, name, "indices in range");

    bool unitNormals = true;
    for(const Vec3& normal: mesh.normals)
        if(!(std::abs(length(normal) - 1.0f) < 0.01f)) unitNormals = false;
    check(unitNormals, name, "normals of unit length");
}

/** Whether the normal of every corner is perpendicular to its triangle, which
    holds for flat-shaded meshes only */
bool normalsMatchFaces(const Mesh& mesh) {
    for(std::size_t i = 0; i != mesh.indices.size(); i += 3) {
        const Vec3& a = mesh.positions[mesh.indices[i]];
        const Vec3 face = normalizedOrZ(cross(mesh.positions[mesh.indices[i + 1]] - a,
                                              mesh.positions[mesh.indices[i + 2]] - a));
        for(std::size_t j = 0; j != 3; ++j) {
            const Vec3& normal = mesh.normals[mesh.indices[i + j]];
            if(face.x*normal.x + face.y*normal.y + face.z*normal.z < 0.999f) return false;
        }
    }
    return true;
}

std::optional<Mesh> load(const std::string& path, std::string& error,
                         ObjLoader::LoadStats* stats = nullptr) {
    const bool fbx = path.size() > 4 && path.compare(path.size() - 4, 4, ".fbx") == 0;
    return fbx ? FbxLoader::loadFbx(path, error) : ObjLoader::loadObj(path, error, stats);
}

/** Loads @p path, which has to work and give @p triangles triangles */
std::optional<Mesh> expectMesh(const std::string& path, std::size_t triangles) {
    std::string error;
    ObjLoader::LoadStats stats;
    std::optional<Mesh> mesh = load(path, error, &stats);
    check(bool(mesh), path, error.c_str());
    if(!mesh) return {};

    checkMesh(*mesh, path);
    check(mesh->indices.size() == triangles*3, path, "expected number of triangles");
    check(stats.invalidFaces == 0, path, "no face dropped");
    return mesh;
}

void expectError(const std::string& path) {
    std::string error;
    check(!load(path, error) && !error.empty(), path, "fails with a message");
}

}

int main(int argc, char** argv) {
    if(argc != 2) {
        std::printf("usage: loader_tests <test_geometry directory>\n");
        return 1;
    }
    const std::string directory = std::string(argv[1]) + "/";

    expectMesh(directory + "model.obj", 968);
    expectMesh(directory + "suzanne_yup.fbx", 968);
    expectMesh(directory + "suzanne_zup.fbx", 968);
    expectMesh(directory + "two_objects.fbx", 2*968);

    /* Faces that leave out UVs, or UVs and normals, in a file that has both */
    if(const std::optional<Mesh> mesh = expectMesh(directory + "mixed_attributes.obj", 3*12))
        check(!mesh->textureCoordinates.empty(), "mixed_attributes.obj", "keeps its UVs");

    /* A different scale on each axis */
    if(const std::optional<Mesh> mesh = expectMesh(directory + "uneven_scale.fbx", 8))
        check(normalsMatchFaces(*mesh), "uneven_scale.fbx", "normals perpendicular to the faces");

    /* Paths outside of any single 8-bit code page. Copied here rather than
       stored under such a name, which not every archive tool survives. */
    const std::filesystem::path temporary = std::filesystem::temp_directory_path();
    for(const char* const extension: {".obj", ".fbx"}) {
        const std::string name = std::string("loader_tests_\xc3\xa9_\xd0\xb6_\xe6\xa8\xa1") + extension;
        const std::filesystem::path copy = temporary/std::filesystem::u8path(name);
        std::error_code errorCode;
        std::filesystem::copy_file(std::filesystem::u8path(directory +
            (extension[1] == 'o' ? "model.obj" : "suzanne_yup.fbx")), copy,
            std::filesystem::copy_options::overwrite_existing, errorCode);
        check(!errorCode, name, "can be created");
        expectMesh(copy.u8string(), 968);
        std::filesystem::remove(copy, errorCode);
    }

    expectError(directory + "does_not_exist.obj");
    expectError(directory + "does_not_exist.fbx");
    /* Neither format */
    expectError(directory + "README.md");

    if(failures) std::printf("%d checks failed\n", failures);
    else std::printf("all loader tests passed\n");
    return failures ? 1 : 0;
}
