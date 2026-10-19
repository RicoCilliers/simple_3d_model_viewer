# Simple 3D model viewer

A minimal C++ OpenGL viewer that displays a single Wavefront `.obj` file in a
window. Built with [Corrade](https://corrade.graphics) + [Magnum](https://magnum.graphics)
(installed via [vcpkg](https://vcpkg.io)) and SDL2.

![the viewer showing model.obj](docs/screenshot.png)

## Controls

| Input             | Action                          |
| ----------------- | ------------------------------- |
| drag & drop       | load / replace the model        |
| left mouse drag   | orbit the model                 |
| mouse wheel       | zoom                            |
| `R`               | reset the camera                |
| `Esc`             | quit                            |

## Dependencies

Everything is taken from the vcpkg installation at `C:/dev/vcpkg`
(`x64-windows` triplet):

* `corrade` (`utility`, `containers`)
* `magnum` (`gl`, `sdl2application`, `shaders`, `trade`, `meshtools`)
* `sdl2` (pulled in by the Magnum `sdl2application` feature)

Nothing else is needed -- the CMake project does not install anything and does
not download anything.

## Building

MSVC (Visual Studio 2022/2026) and CMake 3.21+ are required.

```bat
:: from a shell with the MSVC environment, e.g. after
::   "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

Without Ninja, drop `-G Ninja` and let CMake pick the Visual Studio generator.

## Running

The executable looks for `model.obj` in the current working directory; a
different file can be passed as the first argument:

```bat
cd build && model_viewer.exe
cd build && model_viewer.exe ..\some-other-model.obj
```

If the file is missing or can't be parsed the window stays open (it does not
exit) and waits -- drag an `.obj` file from Explorer onto it to load it. Dropping
another file replaces the current model and re-frames it; a file that fails to
load leaves the current model untouched. The window title shows the loaded file.

All required DLLs (SDL2, Magnum, Corrade) are copied next to the executable by
the build, so it can be run straight from the build directory.

## Implementation notes

* `src/main.cpp` -- the application: SDL2 window, Phong-shaded mesh, orbit
  camera, model centering/scaling. File drops are handled by overriding
  `Sdl2Application::anyEvent()` and reacting to `SDL_DROPFILE` (Magnum 2020.06
  has no dedicated drop event).
* `src/ObjLoader.{h,cpp}` -- a small self-contained Wavefront OBJ loader.

Magnum's `ObjImporter` plugin is *not* used, because it explicitly does not
support polygons (quads etc.) -- see its
[documentation](http://doc.magnum.graphics/magnum/classMagnum_1_1Trade_1_1ObjImporter.html):
"Polygons (quads etc.) and material properties are currently not supported."
Blender exports quads by default (the bundled `model.obj` is made of quads), so
the plugin returns no mesh for it. The built-in loader triangulates polygons
with a triangle fan, generates smooth normals when the file has none, and
produces a `Trade::MeshData` that is then uploaded with `MeshTools::compile()`.

Texture coordinates are loaded as
`Trade::MeshAttribute::TextureCoordinates` and stay available in the mesh for
future features (mask painting), but no texture is bound -- the Phong shader is
created without the `Textured` flag, so UVs have no visual effect yet. Materials
and multiple objects are ignored; all objects are merged into a single mesh.
