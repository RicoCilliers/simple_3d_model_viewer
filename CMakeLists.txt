cmake_minimum_required(VERSION 3.21)

project(simple_3d_model_viewer
    DESCRIPTION "Minimal OBJ/FBX model viewer built with Corrade + Magnum"
    LANGUAGES C CXX)

# Magnum 2020.06 needs at least C++11, C++17 is used here as well.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Corrade and Magnum are expected to come from vcpkg (C:/dev/vcpkg), so configure
# with e.g.
#
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
#       -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake
#
find_package(Corrade REQUIRED Utility)
find_package(Magnum REQUIRED GL MeshTools Shaders Sdl2Application Trade)

# ufbx is vendored as a single C file (third_party/ufbx, MIT or public domain),
# so FBX support costs neither a vcpkg package nor an extra DLL
add_library(ufbx STATIC third_party/ufbx/ufbx.c)
target_include_directories(ufbx PUBLIC third_party/ufbx)
# ufbx defaults to double precision; float halves the loaded scene and is what
# the renderer consumes. Must match in ufbx.c and every includer, hence PUBLIC.
target_compile_definitions(ufbx PUBLIC UFBX_REAL_IS_FLOAT)
set_target_properties(ufbx PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
# Third-party code -- build it warning-free rather than policing someone else's
if(MSVC)
    target_compile_options(ufbx PRIVATE /w)
else()
    target_compile_options(ufbx PRIVATE -w)
endif()

add_executable(model_viewer
    src/main.cpp
    src/FbxLoader.cpp
    src/ObjLoader.cpp)

target_link_libraries(model_viewer PRIVATE
    Corrade::Utility
    Magnum::GL
    Magnum::MeshTools
    Magnum::Shaders
    Magnum::Sdl2Application
    Magnum::Trade
    ufbx)

# The shared libraries of everything the executable links against (SDL2, Magnum,
# Corrade, ...) are copied next to the executable so it can be run straight from
# the build directory. vcpkg usually does that on its own, this is just a safety
# net.
add_custom_command(TARGET model_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_RUNTIME_DLLS:model_viewer>
        $<TARGET_FILE_DIR:model_viewer>
    COMMAND_EXPAND_LISTS)
