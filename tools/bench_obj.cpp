/*
    Benchmark for the loaders.

    Loads one file a number of times and reports the fastest run, the mesh that
    came out of it and the process peak memory. Besides the timings it prints a
    hash over all vertex and index bytes, which is what makes a loader rewrite
    checkable: the output has to stay byte-identical, so the hash must not move.

    See tools/README.md for the workflow and the numbers recorded so far.

    Usage: obj_loader_bench <file> [iterations]
*/

#include "ModelLoader.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#ifdef _WIN32
    #define NOMINMAX
    #include <windows.h>
    #include <psapi.h>
#endif

namespace {

/** FNV-1a; not a security hash, just a compact fingerprint of a buffer */
std::uint64_t fnv1a(const void* data, std::size_t size,
                    std::uint64_t hash = 1469598103934665603ull) {
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    for(std::size_t i = 0; i != size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/** Covers every attribute in a fixed order plus the index buffer, so it catches
    reordered vertices as well as changed values. The number hashed in front of
    each attribute only identifies it; the values are historical, and changing
    them would invalidate every hash recorded in tools/README.md. */
std::uint64_t hashMesh(const Mesh& mesh) {
    std::uint64_t hash = 1469598103934665603ull;

    const auto attribute = [&hash](std::uint64_t name, const auto& values) {
        if(values.empty()) return;
        hash = fnv1a(&name, sizeof(name), hash);
        hash = fnv1a(values.data(), values.size()*sizeof(values[0]), hash);
    };
    attribute(1, mesh.positions);
    attribute(4, mesh.normals);
    attribute(5, mesh.textureCoordinates);

    return fnv1a(mesh.indices.data(), mesh.indices.size()*sizeof(mesh.indices[0]), hash);
}

/** Peak resident set of the process, or @cpp 0 @ce where that isn't available */
std::size_t peakMemory() {
    #ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if(!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) return 0;
    return std::size_t(counters.PeakWorkingSetSize);
    #else
    return 0;
    #endif
}

}

int main(int argc, char** argv) {
    if(argc < 2) {
        std::printf("usage: obj_loader_bench <file> [iterations]\n");
        return 1;
    }
    const char* path = argv[1];
    const int iterations = argc > 2 ? std::atoi(argv[2]) : 3;

    std::error_code errorCode;
    const std::uintmax_t size = std::filesystem::file_size(path, errorCode);
    if(errorCode) {
        std::printf("cannot stat %s: %s\n", path, errorCode.message().c_str());
        return 1;
    }
    const double megabytes = double(size)/1e6;

    std::string error;
    std::uint32_t invalidFaces;
    double bestMs = 1e30;
    std::size_t vertexCount = 0, indexCount = 0;
    std::uint64_t hash = 0;
    std::uint64_t previousHash = 0;

    for(int i = 0; i != iterations; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const std::optional<Mesh> mesh = ModelLoader::loadModel(path, error, invalidFaces);
        const auto end = std::chrono::steady_clock::now();

        if(!mesh) {
            std::printf("%-24s LOAD FAILED: %s\n", path, error.c_str());
            return 1;
        }

        bestMs = std::min(bestMs, std::chrono::duration<double, std::milli>(end - start).count());

        /* The mesh is dropped at the end of every iteration, so the next load
           starts from an empty heap instead of measuring a warm allocator */
        hash = hashMesh(*mesh);
        if(i && hash != previousHash)
            std::printf("WARNING: load %d produced a different mesh\n", i);
        previousHash = hash;
        vertexCount = mesh->positions.size();
        indexCount = mesh->indices.size();
    }

    std::printf("%-24s %7.1f MB %9.1f ms %8.1f MB/s  v=%-8u i=%-8u  %016llx",
        path, megabytes, bestMs, megabytes/(bestMs/1000.0),
        unsigned(vertexCount), unsigned(indexCount),
        static_cast<unsigned long long>(hash));

    const std::size_t peak = peakMemory();
    if(peak)
        std::printf("  peak=%zu MB\n", peak/(1024*1024));
    else
        std::printf("  peak=n/a\n");
    return 0;
}
