/*
    Loads the small files in test_geometry/ and checks what comes out.

    Every file is checked for a sane mesh (see checkMesh()) and for the number of
    triangles it is known to hold. When a loader bug gets fixed, add the smallest
    file that shows it here.

    Usage: loader_tests <test_geometry directory>
*/

#include "ModelFolder.h"
#include "ModelLoader.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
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
    check(mesh.normals.empty() || mesh.normals.size() == mesh.positions.size(), name,
        "one normal per vertex");
    check(mesh.textureCoordinates.empty() ||
          mesh.textureCoordinates.size() == mesh.positions.size(), name, "one UV per vertex");

    bool indicesInRange = true;
    for(const std::uint32_t index: mesh.indices)
        if(index >= mesh.positions.size()) indicesInRange = false;
    check(indicesInRange, name, "indices in range");

    /* Zero has the vertex drawn flat-shaded */
    bool unitNormals = true;
    for(const Vec3& normal: mesh.normals)
        if(length(normal) != 0.0f && !(std::abs(length(normal) - 1.0f) < 0.01f)) unitNormals = false;
    check(unitNormals, name, "normals of unit length");
}

/** Whether the normal of every corner that has one is perpendicular to its
    triangle, which holds for flat-shaded meshes only. Mirrored instances have
    the triangle running the other way around, so the sign doesn't matter. */
bool normalsMatchFaces(const Mesh& mesh) {
    for(std::size_t i = 0; i != mesh.indices.size(); i += 3) {
        const Vec3& a = mesh.positions[mesh.indices[i]];
        const Vec3 face = normalizedOrZ(cross(mesh.positions[mesh.indices[i + 1]] - a,
                                              mesh.positions[mesh.indices[i + 2]] - a));
        for(std::size_t j = 0; j != 3; ++j) {
            const Vec3& normal = mesh.normals[mesh.indices[i + j]];
            const float cosine = face.x*normal.x + face.y*normal.y + face.z*normal.z;
            if(length(normal) != 0.0f && std::abs(cosine) < 0.999f) return false;
        }
    }
    return true;
}

/** Whether all triangles of a convex mesh around @p center face away from it */
bool facesPointOutwards(const Mesh& mesh, const Vec3& center) {
    for(std::size_t i = 0; i != mesh.indices.size(); i += 3) {
        const Vec3& a = mesh.positions[mesh.indices[i]];
        const Vec3 face = cross(mesh.positions[mesh.indices[i + 1]] - a,
                                mesh.positions[mesh.indices[i + 2]] - a);
        const Vec3 outwards = a - center;
        if(face.x*outwards.x + face.y*outwards.y + face.z*outwards.z <= 0.0f) return false;
    }
    return true;
}

/** Loads @p path, which has to work and give @p triangles triangles */
std::optional<Mesh> expectMesh(const std::string& path, std::size_t triangles) {
    std::string error;
    std::uint32_t invalidFaces;
    std::optional<Mesh> mesh = ModelLoader::loadModel(path, error, invalidFaces);
    check(bool(mesh), path, error.c_str());
    if(!mesh) return {};

    checkMesh(*mesh, path);
    check(mesh->triangleCount() == triangles, path, "expected number of triangles");
    check(invalidFaces == 0, path, "no face dropped");
    return mesh;
}

/** Loads @p path, which has to fail with a message containing @p expected */
void expectError(const std::string& path, const char* expected) {
    std::string error;
    std::uint32_t invalidFaces;
    check(!ModelLoader::loadModel(path, error, invalidFaces), path, "fails");
    check(error.find(expected) != std::string::npos, path, "explains what is wrong");
}

/** Goes through a folder in both directions */
void checkFolder(const std::filesystem::path& temporary) {
    const std::filesystem::path folder = temporary/std::filesystem::u8path("loader_tests_\xc3\xa9_\xe6\xa8\xa1");
    std::error_code errorCode;
    std::filesystem::create_directories(folder/"folder.obj", errorCode);
    /* In the order they have to come, apart from the last three, which aren't models */
    const char* const names[]{"10.stl", "a.OBJ", "B.ply", "part2.glb", "part3b.glb", "Part10.gltf",
        "part0100.fbx", "part2000.obj", "\xd0\xb6.obj", "notes.txt", "scene.bin", "._a.obj"};
    constexpr std::size_t count = 9;
    for(const char* const name: names) std::ofstream{folder/std::filesystem::u8path(name)};
    const auto path = [&folder](const char* name) { return (folder/std::filesystem::u8path(name)).u8string(); };

    for(std::size_t i = 0; i != count; ++i) {
        const std::size_t after = (i + 1) % count;
        const std::optional<FolderEntry> next = findNextModel(path(names[i]), true);
        check(next && next->filename == path(names[after]) && next->position == after + 1 &&
            next->count == count, names[i], "is followed by the next model");
        const std::optional<FolderEntry> previous = findNextModel(path(names[after]), false);
        check(previous && previous->filename == path(names[i]) && previous->position == i + 1, names[i],
            "is the previous model of the next one");
    }

    /* Deleted in the meantime */
    std::filesystem::remove(folder/"B.ply", errorCode);
    std::optional<FolderEntry> entry = findNextModel(path("B.ply"), true);
    check(entry && entry->filename == path("part2.glb") && entry->count == count - 1, "B.ply",
        "goes on after a deleted file");
    entry = findNextModel(path("B.ply"), false);
    check(entry && entry->filename == path("a.OBJ"), "B.ply", "goes back from a deleted file");

    for(const char* const name: names) std::filesystem::remove(folder/std::filesystem::u8path(name), errorCode);
    check(!findNextModel(path("a.OBJ"), true), "a.OBJ", "has no next model in an empty folder");
    std::ofstream{folder/"a.OBJ"};
    check(!findNextModel(path("a.OBJ"), true), "a.OBJ", "has no next model when it is alone");
    std::filesystem::remove(folder/"a.OBJ", errorCode);
    std::filesystem::remove(folder/"folder.obj", errorCode);
    std::filesystem::remove(folder, errorCode);
    check(!findNextModel(path("a.OBJ"), true), "a.OBJ", "has no next model without the folder");
}

/** Loads cut off and altered copies of @p path. Anything goes but a crash, a hang
    or an invalid mesh. */
void damage(const std::filesystem::path& path, const std::filesystem::path& temporary) {
    std::ifstream file{path, std::ios::binary};
    const std::string original{std::istreambuf_iterator<char>{file}, {}};
    const std::filesystem::path copy =
        temporary/("loader_tests_damaged" + path.extension().u8string());

    const auto tryLoading = [&](const std::string& data) {
        std::ofstream{copy, std::ios::binary}.write(data.data(), std::streamsize(data.size()));
        std::string error;
        std::uint32_t invalidFaces;
        if(const std::optional<Mesh> mesh = ModelLoader::loadModel(copy.u8string(), error, invalidFaces)) {
            bool indicesInRange = true;
            for(const std::uint32_t index: mesh->indices)
                if(index >= mesh->positions.size()) indicesInRange = false;
            check(indicesInRange && mesh->triangleCount(), path.u8string(),
                "a damaged copy gives a valid mesh or none");
        } else check(!error.empty(), path.u8string(), "a damaged copy fails with a message");
    };

    for(std::size_t i = 0; i != 40; ++i)
        tryLoading(original.substr(0, original.size()*i/40));
    /* Not random, so a failure can be reproduced */
    std::uint32_t random = 1;
    const auto next = [&random] { return (random = random*1664525u + 1013904223u) >> 8; };
    for(std::size_t i = 0; i != 200; ++i) {
        std::string data = original;
        for(std::size_t j = 0; j != 1 + i % 4; ++j) data[next() % data.size()] = char(next());
        tryLoading(data);
    }

    std::error_code errorCode;
    std::filesystem::remove(copy, errorCode);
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

    /* Two cubes with uneven scale, one of them mirrored, one without normals, and
       a strip and a fan next to lines that aren't drawn */
    for(const char* const name: {"scene.glb", "scene.gltf"}) {
        if(const std::optional<Mesh> mesh = expectMesh(directory + name, 3*12 + 3 + 2)) {
            check(normalsMatchFaces(*mesh), name, "normals perpendicular to the faces");
            check(!mesh->textureCoordinates.empty(), name, "keeps its UVs");
        }
    }
    if(const std::optional<Mesh> mesh = expectMesh(directory + "meshopt_cube.glb", 12)) {
        check(normalsMatchFaces(*mesh), "meshopt_cube.glb", "normals perpendicular to the faces");
        check(!mesh->normals.empty(), "meshopt_cube.glb", "keeps its normals");
    }

    for(const char* const name: {"wedge_binary.stl", "wedge_ascii.stl", "wedge_solid_header.stl"}) {
        if(const std::optional<Mesh> mesh = expectMesh(directory + name, 8)) {
            check(mesh->zUp, name, "has Z pointing up");
            check(mesh->positions[1].x == 2.0f && mesh->positions[1].y == 1.0f, name,
                "expected coordinates");
        }
    }

    /* The same box four times: as text, in both byte orders and as strips, each with
       other types and extra properties */
    for(const char* const name: {"box_ascii.ply", "box_little_endian.ply", "box_big_endian.ply",
            "box_strips.ply"}) {
        if(const std::optional<Mesh> mesh = expectMesh(directory + name, 12)) {
            check(mesh->zUp, name, "has Z pointing up");
            check(facesPointOutwards(*mesh, {1.0f, 0.5f, 1.5f}), name, "faces point outwards");
            Vec3 min = mesh->positions[0], max = min;
            for(const Vec3& position: mesh->positions) {
                min = ::min(min, position);
                max = ::max(max, position);
            }
            check(length(min) == 0.0f && max.x == 2.0f && max.y == 1.0f && max.z == 3.0f, name,
                "expected size");
        }
    }
    if(const std::optional<Mesh> mesh = expectMesh(directory + "box_little_endian.ply", 12))
        check(normalsMatchFaces(*mesh), "box_little_endian.ply", "keeps its normals");
    if(const std::optional<Mesh> mesh = expectMesh(directory + "box_ascii.ply", 12))
        check(mesh->textureCoordinates.size() == 8 && mesh->textureCoordinates[2].x == 1.0f &&
            mesh->textureCoordinates[2].y == 1.0f, "box_ascii.ply", "keeps its UVs");
    {
        std::string error;
        std::uint32_t invalidFaces;
        const std::optional<Mesh> mesh =
            ModelLoader::loadModel(directory + "broken_face.ply", error, invalidFaces);
        check(mesh && mesh->triangleCount() == 1 && invalidFaces == 2, "broken_face.ply",
            "leaves out and counts the broken faces");
    }

    /* Paths outside of any single 8-bit code page. Copied here rather than
       stored under such a name, which not every archive tool survives. */
    const std::filesystem::path temporary = std::filesystem::temp_directory_path();
    const struct {
        const char* file;
        const char* copy;
        std::size_t triangles;
    } unicode[]{
        {"model.obj", "loader_tests_\xc3\xa9_\xd0\xb6_\xe6\xa8\xa1.obj", 968},
        {"suzanne_yup.fbx", "loader_tests_\xc3\xa9_\xd0\xb6_\xe6\xa8\xa1.fbx", 968},
        {"scene.glb", "loader_tests_\xc3\xa9_\xd0\xb6_\xe6\xa8\xa1.glb", 41},
        {"wedge_ascii.stl", "loader_tests_\xc3\xa9_\xd0\xb6_\xe6\xa8\xa1.stl", 8},
        {"box_ascii.ply", "loader_tests_\xc3\xa9_\xd0\xb6_\xe6\xa8\xa1.ply", 12}
    };
    for(const auto& i: unicode) {
        const std::filesystem::path copy = temporary/std::filesystem::u8path(i.copy);
        std::error_code errorCode;
        std::filesystem::copy_file(std::filesystem::u8path(directory + i.file), copy,
            std::filesystem::copy_options::overwrite_existing, errorCode);
        check(!errorCode, i.copy, "can be created");
        expectMesh(copy.u8string(), i.triangles);
        std::filesystem::remove(copy, errorCode);
    }

    for(const char* const extension: {"obj", "fbx", "glb", "gltf", "ply", "stl"})
        expectError(directory + "does_not_exist." + extension, "annot");
    expectError(directory + "missing_bin.gltf", "not_there.bin is missing");
    expectError(directory + "draco.gltf", "KHR_draco_mesh_compression");
    expectError(directory + "point_cloud.ply", "point cloud");
    expectError(directory + "splats.ply", "Gaussian splats");
    /* No known format */
    expectError(directory + "README.md", "No faces");

    for(const char* const name: {"mixed_attributes.obj", "uneven_scale.fbx", "suzanne_yup.fbx",
            "scene.glb", "meshopt_cube.glb", "wedge_binary.stl", "wedge_ascii.stl", "box_ascii.ply",
            "box_little_endian.ply", "box_big_endian.ply", "box_strips.ply"})
        damage(std::filesystem::u8path(directory + name), temporary);

    checkFolder(temporary);

    if(failures) std::printf("%d checks failed\n", failures);
    else std::printf("all loader tests passed\n");
    return failures ? 1 : 0;
}
