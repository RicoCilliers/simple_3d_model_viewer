# Simple 3D model viewer

A minimal C++ OpenGL viewer that displays a single model file in a window. It
reads OBJ, FBX, glTF (`.glb` and `.gltf`) and STL. Built with [Corrade](https://corrade.graphics) + [Magnum](https://magnum.graphics)
(installed via [vcpkg](https://vcpkg.io)), SDL2, and a few
vendored single-purpose libraries for the file formats.

![the viewer showing test_geometry/model.obj](docs/screenshot.png)

## Controls

Navigation follows Blender's default keymap:

| Input                     | Action                   |
| ------------------------- | ------------------------ |
| middle mouse drag         | orbit                    |
| shift + middle mouse drag | pan                      |
| ctrl + middle mouse drag  | zoom                     |
| mouse wheel               | zoom, 1.2x per notch     |
| drag & drop               | load / replace the model |
| `numpad .` / `Home`       | frame the model          |
| `U`                       | switch between Y and Z up |
| `Esc`                     | quit                     |

## Dependencies

| Dependency | Version | Licence | How | What it does here |
| --- | --- | --- | --- | --- |
| [Corrade](https://corrade.graphics) | 2020.06 | MIT | vcpkg | `Containers` (array views) and `Utility::Debug`, plus the vocabulary types the Magnum API is built on |
| [Magnum](https://magnum.graphics) | 2020.06 | MIT | vcpkg | `GL` (mesh, buffer and shader program wrappers), `Platform::Sdl2Application` (window, GL context, input) |
| [SDL2](https://www.libsdl.org) | 2.32.10 | zlib | vcpkg | window, OpenGL context, input, file drops |
| [ufbx](https://github.com/ufbx/ufbx) | 0.23.1 | MIT or Unlicense | vendored | FBX reading, compiled straight into the executable |
| [fast_float](https://github.com/fastfloat/fast_float) | 5.0.0 | MIT | vendored | correctly rounded string-to-float conversion |
| [cgltf](https://github.com/jkuhlmann/cgltf) | 1.15+ | MIT | vendored | glTF parsing |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | 1.3 | MIT | vendored | decompressing glTF buffers |
| OpenGL | system `opengl32` | -- | system | rendering |

The three vcpkg packages (pin `C:/dev/vcpkg`, `x64-windows-static` triplet) are the
only thing that has to exist on the machine to configure the project. Everything
is linked statically, the C++ runtime included, so `model_viewer.exe` is the whole
application: it runs on its own, with no DLLs and nothing to install;
`third_party/README.md` pins each of them, records the licence and describes how
to update it.

Everything in this list is permissively licensed, which is deliberate: code can be
read and adapted as long as the notice is kept. The notable exception is Blender,
which is GPL-2.0-or-later -- its importer is where several OBJ ideas come from
(pointer scanning, deferred repair, the `fast_float` choice), but no Blender code
is copied.

Nothing else is needed -- the CMake project does not install anything and does
not download anything.

## Building

MSVC (Visual Studio 2022/2026) and CMake 3.21+ are required.

```bat
:: from a shell with the MSVC environment, e.g. after
::   "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"

:: once, to get the static libraries
C:\dev\vcpkg\vcpkg install "magnum[core,gl,sdl2application]" --triplet x64-windows-static

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

Without Ninja, drop `-G Ninja` and let CMake pick the Visual Studio generator.

A `build/` directory configured for the `x64-windows` triplet keeps using it;
add `--fresh` to the first command to switch it over.

## Testing

`loader_tests` loads the small files in `test_geometry/` and checks the meshes
that come out. Run it after touching a loader:

```bat
ctest --test-dir build --output-on-failure
```

## Running

With no arguments the viewer opens empty and waits for a file to be dropped into
it -- unless it is started from the project root, where it loads
`test_geometry/model.obj`. Any model file can be
passed as the first argument instead:

```bat
build\model_viewer.exe
build\model_viewer.exe test_geometry\some-other-model.obj
build\model_viewer.exe D:\models\thing.fbx
```

If the file is missing or can't be parsed a message box says why, and the window
stays open and waits -- drag a model file from Explorer onto it to load
it. Dropping another file replaces the current model and re-frames it; a file
that fails to load leaves the current model untouched. The window title shows
the loaded file, and how many broken faces had to be skipped if there were any.

File names can contain any character. That relies on `resources/utf8.manifest`,
which needs Windows 10 version 1903 or newer.

`test_geometry/` holds the sample models used for testing and benchmarking -- a
few small files of every format, and a set of generated meshes for the loader benchmark
that are gitignored -- see `test_geometry/README.md`.

## Benchmarking

`obj_loader_bench` builds with the project and measures the loaders: it loads a file
of any format a few times and prints the fastest run, the throughput, the mesh it
produced, a hash over its vertex and index bytes, and the process peak memory.

```bat
python tools\make_bench_obj.py                              :: ~340 MB into test_geometry\ (ignored)
blender --background --python tools\make_bench_blend.py     :: optional, one real export
build\obj_loader_bench.exe test_geometry\grid_1m_quads.obj 1
```

The hash is what makes a loader change verifiable -- the output has to stay
byte-identical, so it must not move. `tools/README.md` documents the workflow
and keeps the recorded numbers.

## Implementation notes

* `src/main.cpp` -- the application: SDL2 window, Phong-shaded mesh,
  Blender-style navigation (middle button orbit, shift+middle pan, ctrl+middle
  zoom; the drag mode is latched when the button goes down, like Blender),
  model centering/scaling and framing. File drops are handled by overriding
  `Sdl2Application::anyEvent()` and reacting to `SDL_DROPFILE` (Magnum 2020.06
  has no dedicated drop event).
* `src/PhongShader.{h,cpp}` -- the Blinn-Phong shader the model is drawn with:
  two point lights, an ambient term, a diffuse term per light and a specular
  one wherever the surface faces the light. It is written here instead of using
  `Magnum::Shaders::Phong`, which is the only thing that made `MagnumShaders.dll`
  part of the deployment; it exposes the same setters and reproduces that
  shader's maths, so the frame it renders is pixel-identical (checked by
  diffing screenshots of both builds). Vertex attributes are expected at
  location 0 (position) and 5 (normal).
* `src/Mesh.h` -- the mesh type both loaders return, and the few vector operations
  they need. It uses no library types, so the loaders don't depend on Magnum.
* `src/ModelLoader.{h,cpp}` -- picks the loader, by signature for binary FBX and GLB
  and by extension for the rest.
* `src/ObjLoader.{h,cpp}` -- a small self-contained Wavefront OBJ loader. Lines
  arrive through a 1 MB buffer and are scanned with pointers and `memcmp` keyword
  matching instead of `std::getline`/`std::istringstream`/`std::stoi`, floats are
  parsed with fast_float and indices with `std::from_chars`, and duplicate corners
  are merged through a flat open-addressing table instead of a `std::map` -- or,
  when the file has no UVs or normals at all (a scan, a decimated export), through
  a direct position-indexed array, which needs no hashing. That is 8-20x faster
  than the iostream version (13x on a 350 MB model, 17x on a Blender export, 3x on
  a 1.4 GB scan), peaks lower in memory, and no longer depends on the global
  locale (a comma-decimal machine used to parse `1.5` as `1`). Numbers and how to
  reproduce them are in `tools/README.md`.

  Broken files are repaired rather than refused, like Blender's importer: a face
  whose indices point outside the v/vt/vn lists is dropped, a triangle that uses
  the same position twice is dropped, and `ObjLoader::LoadStats` reports both so
  the viewer can print how much of the file it had to skip. UV and normal
  indices are ignored when the file defines no vt/vn list at all, and a face may
  leave them out even if others have them. Nothing else
  is validated -- this is a previewer, and the mesh is not checked for
  manifoldness, winding or duplicate faces.
* `src/FbxLoader.{h,cpp}` -- FBX support through the vendored
  [ufbx](https://github.com/ufbx/ufbx) single-file loader. Magnum 2020.06 has no
  native FBX reader (its plugin lives in a separate vcpkg port and needs DLLs
  deployed), so ufbx is compiled straight into the executable instead. The
  loader walks the scene's *nodes* rather than its meshes, baking each node
  transform into the vertices, so a mesh instanced by several nodes is emitted
  once per instance and every mesh can be merged into one `Mesh` for
  the existing single-mesh renderer. Load options ask for a Y-up right-handed
  scene (so Z-up files arrive upright) with generated normals where a file has
  none; polygons are triangulated with ufbx's helper, which also handles quads
  and concave faces. Materials, skinning and animation are ignored, and FBX UVs
  are passed through unchanged (their V axis runs top-down, unlike OBJ's).
* `src/GltfLoader.{h,cpp}` -- glTF 2.0 through the vendored cgltf. Like the FBX
  loader it bakes the node transforms of the default scene and merges everything
  into one mesh; skinned models show in their rest pose. Files compressed with
  meshoptimizer load, ones that require Draco or GPU instancing are refused with a
  message.
* `src/StlLoader.{h,cpp}` -- binary and ASCII STL. The file is told apart by its
  exact size, as binary files may start with `solid` too. STL doesn't say which
  way is up, Z is assumed; `U` switches it for any model.
* Flat shading -- a vertex without a normal gets one in the fragment shader, from
  the screen-space derivatives of the position. STL and glTF files without normals
  use it, so they need neither duplicated vertices nor stored normals.
* `resources/` -- the application icon. `icon-source.png` is the artwork;
  `viewer.ico` (compiled into the executable by `viewer.rc`, which is what
  Explorer and shortcuts show) and `src/WindowIconData.{h,cpp}` (the same
  picture as a pixel array, set on the window for the title bar, Alt+Tab and
  taskbar) are generated from it by `tools/make_icon.ps1`. See
  `resources/README.md` for how to replace it.

Magnum's `ObjImporter` plugin is *not* used, because it explicitly does not
support polygons (quads etc.) -- see its
[documentation](http://doc.magnum.graphics/magnum/classMagnum_1_1Trade_1_1ObjImporter.html):
"Polygons (quads etc.) and material properties are currently not supported."
Blender exports quads by default (the bundled `test_geometry/model.obj` is made of
quads), so
the plugin returns no mesh for it. The built-in loader triangulates polygons
with a triangle fan and generates smooth normals for faces that have none.

Texture coordinates are loaded and stay available in the mesh for
future features (mask painting), but no texture is bound -- the shader in
`src/PhongShader.{h,cpp}` reads only position and normal, so UVs have no
visual effect yet. Materials and multiple objects are ignored; all objects are
merged into a single mesh.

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
