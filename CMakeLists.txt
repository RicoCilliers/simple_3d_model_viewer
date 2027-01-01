cmake_minimum_required(VERSION 3.21)

# A static C++ runtime, so the viewer is a single executable that runs without
# installing anything. The equivalent for GCC and Clang is further below.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The version is shown by F1 and in the properties of the Windows executable, and
# a release is tagged with it, see README.md
project(simple_3d_model_viewer
    VERSION 1.2.0
    DESCRIPTION "Minimal 3D model viewer"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Window, OpenGL context and input. All it needs from the system on Linux are the
# X11 and Wayland headers, see README.md; the libraries are looked up when the
# viewer starts.
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/glfw)
# Declarations and loading of the OpenGL functions, comes with GLFW
add_library(glad STATIC third_party/glad.c)
target_include_directories(glad PUBLIC third_party/glfw/deps)

# ufbx is vendored as a single C file (third_party/ufbx, MIT or public domain),
# so FBX support costs nothing to install and no extra DLL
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
foreach(library glfw glad ufbx cgltf meshoptimizer)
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
# and the tests, and independent of the window and OpenGL
add_library(loaders STATIC
    src/FbxLoader.cpp
    src/GltfLoader.cpp
    src/ModelFolder.cpp
    src/ModelLoader.cpp
    src/ObjLoader.cpp
    src/PlyLoader.cpp
    src/StlLoader.cpp)
target_include_directories(loaders PUBLIC src)
target_link_libraries(loaders PRIVATE cgltf fast_float meshoptimizer ufbx)
if(WIN32)
    # Sorts file names like Explorer does
    target_link_libraries(loaders PRIVATE shlwapi)
endif()

# The viewer is a windowed application, otherwise a console opens next to it
add_executable(model_viewer WIN32
    src/Dialogs.cpp
    src/FontData.cpp
    src/main.cpp
    src/OpenWith.cpp
    src/PhongShader.cpp
    src/Shader.cpp
    src/TextOverlay.cpp
    src/WindowIconData.cpp)

configure_file(src/Version.h.in generated/Version.h @ONLY)
target_include_directories(model_viewer PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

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
    # the old one. The same goes for the version.
    set_source_files_properties(resources/viewer.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/viewer.ico;${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h")
endif()
# A windowed application starts in WinMain() by default, this one has main()
if(MSVC)
    target_link_options(model_viewer PRIVATE /ENTRY:mainCRTStartup)
endif()

# Makes file names UTF-8 everywhere: in argv, std::ifstream and std::filesystem.
# Needs Windows 10 1903, older versions ignore it.
if(WIN32)
    target_sources(model_viewer PRIVATE resources/utf8.manifest)
endif()

find_package(Threads REQUIRED)
target_link_libraries(model_viewer PRIVATE glad glfw loaders Threads::Threads)
if(WIN32)
    # The open-file dialog
    target_link_libraries(model_viewer PRIVATE comdlg32)
endif()
if(MSVC)
    # The texts contain a few non-English characters
    target_compile_options(model_viewer PRIVATE /utf-8)
endif()
# Runs on Linux distributions with an older C++ library than the one it was built
# with. The C library stays shared, so build on the oldest one to be supported.
if(UNIX AND NOT APPLE)
    target_link_options(model_viewer PRIVATE -static-libstdc++ -static-libgcc)
endif()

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
