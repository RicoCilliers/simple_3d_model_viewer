# Simple 3D model viewer

A minimal C++ OpenGL viewer for Windows and Linux that displays a single model
file in a window. It reads OBJ, FBX, glTF (`.glb` and `.gltf`) and STL. The few
libraries it uses are part of this repository, so there is nothing else to
install.

![the viewer showing test_geometry/model.obj](docs/screenshot.png)

## Controls

Navigation follows Blender's default keymap, with the left button doing the same as
the middle one. `F1` shows the controls in the viewer.

| Input                     | Action                   |
| ------------------------- | ------------------------ |
| left / middle drag        | orbit                    |
| shift + left / middle drag, right drag | pan         |
| ctrl + left / middle drag | zoom                     |
| mouse wheel               | zoom, 1.2x per notch     |
| drag & drop, `Ctrl+O`     | load / replace the model |
| `numpad .` / `Home`       | frame the model          |
| `U`                       | switch between Y and Z up |
| `F1`                      | controls, then licences  |
| `Esc`                     | quit                     |

## Dependencies

| Dependency | Version | Licence | How | What it does here |
| --- | --- | --- | --- | --- |
| [GLFW](https://www.glfw.org) | 3.5.1 | zlib | vendored | window, OpenGL context, input, file drops |
| [glad](https://github.com/Dav1dde/glad) | 2.0.0-beta | CC0, Apache-2.0 and MIT | vendored | loading the OpenGL functions, comes with GLFW |
| [ufbx](https://github.com/ufbx/ufbx) | 0.23.1 | MIT or Unlicense | vendored | FBX reading, compiled straight into the executable |
| [fast_float](https://github.com/fastfloat/fast_float) | 5.0.0 | MIT | vendored | correctly rounded string-to-float conversion |
| [Go Mono](https://go.dev/blog/go-fonts) | v0.49.0 | BSD-3-Clause | as pictures | the on-screen text |
| [cgltf](https://github.com/jkuhlmann/cgltf) | 1.15+ | MIT | vendored | glTF parsing |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | 1.3 | MIT | vendored | decompressing glTF buffers |
| OpenGL | 3.3 | -- | graphics driver | rendering |

Everything vendored is linked statically, the C++ runtime included, so the
executable is the whole application: it runs on its own, with nothing to install.
On Linux it only needs the C library, and at least the version of the machine it
was built on. `third_party/README.md` pins each library, records the licence and
describes how to update it.

Everything in this list is permissively licensed, which is deliberate: code can be
read and adapted as long as the notice is kept. The notable exception is Blender,
which is GPL-2.0-or-later -- its importer is where several OBJ ideas come from
(pointer scanning, deferred repair, the `fast_float` choice), but no Blender code
is copied.

Nothing else is needed -- the CMake project does not install anything and does
not download anything.

## Building

CMake 3.21+ is required, and on Windows MSVC (Visual Studio 2022/2026):

```bat
:: from a shell with the MSVC environment, e.g. after
::   "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Without Ninja, drop `-G Ninja` and let CMake pick the Visual Studio generator.

A `build/` directory from when the libraries still came from vcpkg needs `--fresh`
added to the first command once.

On Linux GCC or Clang and the headers of the window system are needed, on Debian
and Ubuntu:

```sh
sudo apt install build-essential cmake pkg-config xorg-dev libwayland-dev libxkbcommon-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

That makes an executable for both X11 and Wayland. `-DGLFW_BUILD_WAYLAND=OFF` or
`-DGLFW_BUILD_X11=OFF` leaves one of them, and its headers, out.

## Testing

`loader_tests` loads the small files in `test_geometry/` and checks the meshes
that come out. Run it after touching a loader:

```bat
ctest --test-dir build --output-on-failure
```

## Running

With no arguments the viewer opens empty and waits for a file, dropped into it or
chosen with `Ctrl+O` -- unless it is started from the project root, where it loads
`test_geometry/model.obj`. Any model file can be
passed as the first argument instead:

```bat
build\model_viewer.exe
build\model_viewer.exe test_geometry\some-other-model.obj
build\model_viewer.exe D:\models\thing.fbx
```

If the file is missing or can't be parsed a message box says why, and the window
stays open and waits. Loading another file replaces the current model and re-frames
it; a file that fails to load leaves the current model untouched. Files load in the
background, so the current model stays usable meanwhile. The window title shows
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

* `src/main.cpp` -- the application: GLFW window, Phong-shaded mesh,
  Blender-style navigation (the drag mode is latched when the button goes down, like Blender),
  model centering/scaling and framing. It draws only when something changed and
  sleeps the rest of the time. A thread loads the file, one at a time; the main one
  uploads the result, as only that has the OpenGL context.
* `src/PhongShader.{h,cpp}` -- the shader the model is drawn with: two point
  lights, an ambient term, a diffuse term per light and a specular one wherever the
  surface faces the light. Lights and material are constants in the shader.
* `src/Matrix.h` -- the matrix operations the camera needs.
* `src/Dialogs.{h,cpp}` -- error messages and choosing a file, as GLFW has no
  dialogs. Native ones on Windows; Linux has no such thing, so there it starts
  zenity or kdialog, whichever is installed (or xmessage, for errors only).
* `src/TextOverlay.{h,cpp}` -- the on-screen text: one quad per character, with a
  picture of it from `src/FontData.{h,cpp}`, which `tools/make_font.py` generates.
  `src/HelpText.h` has what `F1` shows, including the notices the licences of the
  vendored code ask for.
* `src/Mesh.h` -- the mesh type all loaders return, and the few vector operations
  they need. It uses no library types.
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
  manifoldness, winding or duplicate faces. Polygons are triangulated with a
  triangle fan, and faces without normals get smooth ones.
* `src/FbxLoader.{h,cpp}` -- FBX support through the vendored
  [ufbx](https://github.com/ufbx/ufbx) single-file loader. It
  walks the scene's *nodes* rather than its meshes, baking each node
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
