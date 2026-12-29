cmake_minimum_required(VERSION 3.21)

# Static libraries and a static C++ runtime, so the viewer is a single executable
# that runs without installing anything. The two settings have to match, and the
# vcpkg toolchain reads the triplet in project(), so it has to be set before.
if(CMAKE_HOST_WIN32)
    set(VCPKG_TARGET_TRIPLET x64-windows-static CACHE STRING "vcpkg triplet to link against")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(simple_3d_model_viewer
    DESCRIPTION "Minimal 3D model viewer built with Corrade + Magnum"
    LANGUAGES C CXX)

# Magnum 2020.06 needs at least C++11, C++17 is used here as well.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Corrade and Magnum are expected to come from vcpkg (C:/dev/vcpkg), so configure
# with e.g.
#
#   vcpkg install magnum[core,gl,sdl2application] --triplet x64-windows-static
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
#       -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake
#
find_package(Corrade REQUIRED Utility)
find_package(Magnum REQUIRED GL Sdl2Application)

# ufbx is vendored as a single C file (third_party/ufbx, MIT or public domain),
# so FBX support costs neither a vcpkg package nor an extra DLL
add_library(ufbx STATIC third_party/ufbx/ufbx.c)
target_include_directories(ufbx PUBLIC third_party/ufbx)
# ufbx defaults to double precision; float halves the loaded scene and is what
# the renderer consumes. Must match in ufbx.c and every includer, hence PUBLIC.
target_compile_definitions(ufbx PUBLIC UFBX_REAL_IS_FLOAT)
set_target_properties(ufbx PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

# glTF parsing and the decoders for compressed glTF files, both MIT
add_library(cgltf STATIC third_party/cgltf/cgltf.c)
target_include_directories(cgltf PUBLIC third_party/cgltf)
add_library(meshoptimizer STATIC
    third_party/meshoptimizer/allocator.cpp
    third_party/meshoptimizer/indexcodec.cpp
    third_party/meshoptimizer/vertexcodec.cpp
    third_party/meshoptimizer/vertexfilter.cpp)
target_include_directories(meshoptimizer PUBLIC third_party/meshoptimizer)

# Third-party code -- build it warning-free rather than policing someone else's
foreach(library ufbx cgltf meshoptimizer)
    if(MSVC)
        target_compile_options(${library} PRIVATE /w)
    else()
        target_compile_options(${library} PRIVATE -w)
    endif()
endforeach()

# fast_float is a single MIT-licensed header for string-to-float conversion,
# vendored in third_party/fast_float -- see third_party/README.md. Header-only,
# so an interface target is all it needs.
add_library(fast_float INTERFACE)
target_include_directories(fast_float INTERFACE third_party/fast_float)

# Everything that turns a file into a Mesh; shared by the viewer, the benchmark
# and the tests, and independent of Magnum
add_library(loaders STATIC
    src/FbxLoader.cpp
    src/GltfLoader.cpp
    src/ModelLoader.cpp
    src/ObjLoader.cpp
    src/StlLoader.cpp)
target_include_directories(loaders PUBLIC src)
target_link_libraries(loaders PRIVATE cgltf fast_float meshoptimizer ufbx)

# The viewer is a windowed application, otherwise a console opens next to it
add_executable(model_viewer WIN32
    src/main.cpp
    src/PhongShader.cpp
    src/WindowIconData.cpp)

# Two kinds of icon, see resources/README.md: the runtime window icon comes from
# the C++ array in src/WindowIconData.cpp, while the icon of the executable file
# itself has to be compiled into it as a Windows resource.
if(WIN32)
    enable_language(RC)
    # rc.exe resolves "viewer.ico" inside the script against the working
    # directory, which is the build directory, so point it at resources/
    string(APPEND CMAKE_RC_FLAGS " /I\"${CMAKE_CURRENT_SOURCE_DIR}/resources\"")
    target_sources(model_viewer PRIVATE resources/viewer.rc)
    # rc.exe reads viewer.ico by name, which CMake can't see, so without this a
    # regenerated icon wouldn't trigger a rebuild and the executable would keep
    # the old one
    set_source_files_properties(resources/viewer.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/viewer.ico")
endif()
# A windowed application starts in WinMain() by default, Magnum defines main()
if(MSVC)
    target_link_options(model_viewer PRIVATE /ENTRY:mainCRTStartup)
endif()

# Makes file names UTF-8 everywhere: in argv, std::ifstream and std::filesystem.
# Needs Windows 10 1903, older versions ignore it.
if(WIN32)
    target_sources(model_viewer PRIVATE resources/utf8.manifest)
endif()

target_link_libraries(model_viewer PRIVATE
    Corrade::Utility
    Magnum::GL
    Magnum::Sdl2Application
    loaders)

# Benchmark for the loaders, see tools/README.md. It loads a file a few times,
# reports timings and peak memory, and prints a hash over the resulting mesh so a
# rewrite can be checked for byte-identical output.
add_executable(obj_loader_bench tools/bench_obj.cpp)
target_link_libraries(obj_loader_bench PRIVATE loaders)

# Loads the small files in test_geometry/ and checks the result; run with ctest
enable_testing()
add_executable(loader_tests tests/test_loaders.cpp)
target_link_libraries(loader_tests PRIVATE loaders)
if(WIN32)
    target_sources(loader_tests PRIVATE resources/utf8.manifest)
endif()
add_test(NAME loader_tests
    COMMAND loader_tests ${CMAKE_CURRENT_SOURCE_DIR}/test_geometry)
