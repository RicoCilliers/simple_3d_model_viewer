# Simple 3D model viewer

A minimal C++ OpenGL viewer that displays a single `.obj` or `.fbx` file in a
window. Built with [Corrade](https://corrade.graphics) + [Magnum](https://magnum.graphics)
(installed via [vcpkg](https://vcpkg.io)), SDL2, and [Assimp](https://github.com/assimp/assimp)
for FBX.

![the viewer showing model.obj](docs/screenshot.png)

## Controls

Navigation follows Blender's default keymap:

| Input                     | Action                   |
| ------------------------- | ------------------------ |
| middle mouse drag         | orbit                    |
| shift + middle mouse drag | pan                      |
| ctrl + middle mouse drag  | zoom                     |
| mouse wheel               | zoom, 1.2x per notch     |
| drag & drop               | load / replace the model |
| `Esc`                     | quit                     |

## Dependencies

Everything is taken from the vcpkg installation at `C:/dev/vcpkg`
(`x64-windows` triplet):

* `corrade` (`utility`, `containers`)
* `magnum` (`gl`, `sdl2application`, `shaders`, `trade`, `meshtools`)
* `sdl2` (pulled in by the Magnum `sdl2application` feature)
* `assimp` (reads FBX; the viewer links it directly instead of going through
  Magnum's AssimpImporter plugin)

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
different file can be passed as the first argument. OBJ and FBX (binary or
ASCII) are supported:

```bat
cd build && model_viewer.exe
cd build && model_viewer.exe ..\some-other-model.obj
cd build && model_viewer.exe D:\models\thing.fbx
```

If the file is missing or can't be parsed the window stays open (it does not
exit) and waits -- drag an `.obj` or `.fbx` file from Explorer onto it to load
it. Dropping another file replaces the current model and re-frames it; a file
that fails to load leaves the current model untouched. The window title shows
the loaded file.

All required DLLs (SDL2, Magnum, Corrade, Assimp) are copied next to the
executable by the build, so it can be run straight from the build directory.

## Implementation notes

* `src/main.cpp` -- the application: SDL2 window, Phong-shaded mesh,
  Blender-style navigation (middle button orbit, shift+middle pan, ctrl+middle
  zoom; the drag mode is latched when the button goes down, like Blender),
  model centering/scaling. File drops are handled by overriding
  `Sdl2Application::anyEvent()` and reacting to `SDL_DROPFILE` (Magnum 2020.06
  has no dedicated drop event).
* `src/ObjLoader.{h,cpp}` -- a small self-contained Wavefront OBJ loader.
* `src/FbxLoader.{h,cpp}` -- FBX support through Assimp, linked directly rather
  than through Magnum's AssimpImporter plugin: Magnum 2020.06 has no native FBX
  reader, and that plugin lives in a separate vcpkg port and needs its DLL
  deployed next to the executable. Assimp triangulates, welds duplicate vertices
  and bakes the node hierarchy into the vertices, so every mesh of the file can
  be merged into one `Trade::MeshData` and drawn by the existing single-mesh
  renderer. Meshes without normals get smooth ones; the up axis is normalised by
  Assimp, so Y-up and Z-up files both come out upright. Materials, skinning and
  animation are ignored, and FBX UVs are passed through unchanged (their V axis
  runs top-down, unlike OBJ's).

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
constructed with an empty flag set (no `AmbientTexture`/`DiffuseTexture`/
`SpecularTexture`), so UVs have no visual effect yet. Materials and multiple
objects are ignored; all objects are merged into a single mesh.

## Version control

The project is tracked with Git. `build/` is ignored (see `.gitignore`) because
it is generated by CMake, and `.gitattributes` keeps line endings consistent --
files are stored with LF in the repository regardless of the working tree.

The everyday loop:

```bat
git status                  :: what changed
git add -A                  :: move the changes to the staging area
git commit -m "message"     :: save a snapshot
git log --oneline           :: list the snapshots
```

`git restore <file>` discards uncommitted edits to a file, and
`git show <commit>` shows what a snapshot contains.
