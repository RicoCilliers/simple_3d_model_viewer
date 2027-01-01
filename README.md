# Simple 3D model viewer

A small, fast viewer for 3D models on Windows and Linux. It is a single file that runs without installing anything, and it opens OBJ, FBX, glTF (`.glb` and `.gltf`), PLY and STL.

![the viewer showing a detailed sculpture of a winged creature](docs/screenshot.png)

## Download

- [Windows](../../releases/latest/download/model_viewer-windows-x64.zip)
- [Linux](../../releases/latest/download/model_viewer-linux-x64.tar.gz), for Ubuntu 22.04, Debian 12 and anything newer

Unpack it and start `model_viewer`. All versions are on the [releases page](../../releases).

### "Windows protected your PC"

Windows may show this warning when you start the viewer for the first time, because the program isn't signed. A signature tells Windows who made a program, but the certificate for it usually costs money. The warning doesn't mean that something harmful was found.

If you downloaded the viewer from the releases page above, click **More info** and then **Run anyway**. Don't do that with a copy from anywhere else.

On Windows 11, Smart App Control can block the viewer without offering that button. In that case you can [build it yourself](#building), though Smart App Control may block that copy too.

## Using it

Drop a model into the window, press `Ctrl+O`, or drop a file onto the program itself. Loading another file replaces the current model.

| Input | Action |
| --- | --- |
| left or middle drag | orbit |
| right drag, or `Shift` + left or middle drag | pan |
| mouse wheel, or `Ctrl` + left or middle drag | zoom |
| `Home` or numpad `.` | fit the model into the window |
| `U` | switch between Y and Z pointing up |
| `Ctrl+O` | open a file |
| left and right arrow | previous and next model in the same folder |
| `F1` | show the controls, press again for the licences |
| `F2` | add the viewer to the "Open with" menu, press again to remove it |
| `Esc` | quit |

The middle button works like in Blender.

Files load in the background, so the window stays usable meanwhile. A file that can't be loaded gives a message and leaves the current model alone. If a model has broken faces, they are left out and the window title says how many.

The arrow keys go through the models of a folder by name, and start again at the first one after the last. The view angle stays, and so does the up axis if you switched it with `U`, so models are easy to compare. On Windows, files that are only in the cloud, for example with Dropbox or OneDrive, are skipped because opening them would download them.

From a terminal, pass the file as the first argument:

```bat
model_viewer.exe D:\models\thing.fbx
```

Without one the viewer opens empty, except in the root of this repository, where it shows `test_geometry/model.obj`.

### Opening files with a double click

Press `F2` in the viewer. That adds it to the "Open with" menu for all supported files, for the current user only. Then make it the default for the formats you want:

- **Windows**: right-click a file, choose **Open with** > **Choose another app**, pick Simple 3D Model Viewer and click **Always**. On Windows 10, tick **Always use this app** instead.
- **Linux**: look for "Open with" when right-clicking a file, or in its properties. The viewer also appears in the applications menu.

The entry points to where the viewer is at that moment, so put it in its final place first. If you move it later, or replace it with a new version, press `F2` again. Before deleting it, press `F2` to remove the entry.

### What it shows

Every model is drawn in the same plain material, as one mesh, to show its shape. Colours, textures, animation and skinning are ignored.

| Format | Notes |
| --- | --- |
| OBJ | Polygons are triangulated. |
| FBX | Binary and ASCII. The up axis comes from the file. |
| glTF | Files compressed with meshoptimizer load. Ones that need Draco or GPU instancing are refused with a message. |
| PLY | Binary and ASCII. The format doesn't say which way is up, so Z is assumed. Point clouds and Gaussian splats have no surface to show and are refused with a message. |
| STL | Binary and ASCII. The format doesn't say which way is up, so Z is assumed. |

### Requirements

- OpenGL 3.3.
- Windows 10 version 1903 or newer. On older versions, file names with non-English characters may not work.
- On Linux, X11 or Wayland, and a C library at least as new as the one on the machine the viewer was built on. `Ctrl+O` needs `zenity` or `kdialog`.

## Building

All libraries are part of this repository, so nothing is downloaded and only a compiler and CMake 3.21 or newer are needed. The result is a single executable, `model_viewer`, in the build directory.

**Windows**, with Visual Studio 2022 or newer, from its "x64 Native Tools Command Prompt":

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

**Linux**, with GCC or Clang and the headers of the window system. On Debian and Ubuntu:

```sh
sudo apt install build-essential cmake pkg-config xorg-dev libwayland-dev libxkbcommon-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The executable works on both X11 and Wayland. `-DGLFW_BUILD_WAYLAND=OFF` or `-DGLFW_BUILD_X11=OFF` leaves one of them out, along with its headers.

### Testing

`loader_tests` loads the small files in `test_geometry/` and checks the resulting meshes. It also loads damaged copies of them, which must not crash. Run it after touching a loader:

```bat
ctest --test-dir build --output-on-failure
```

The tests don't open a window, so start the viewer as well after touching the rendering.

`obj_loader_bench` measures how fast a file loads, whatever its format, and prints a hash that shows whether the resulting mesh changed. See `tools/README.md`.

### Making a release

1. Set the new version in `CMakeLists.txt`, then commit and push it.
2. Tag that commit with the version and push the tag, for example `git tag v1.0.0` and `git push origin v1.0.0`.
3. GitHub builds and tests both downloads and puts them into a draft release, see `.github/workflows/release.yml`. Try them, write the notes and publish the draft.

To try the build without a release, start the workflow by hand on the Actions page.

## Libraries

| Library | Licence | Used for |
| --- | --- | --- |
| [GLFW](https://www.glfw.org) | zlib | window, input, file drops |
| [glad](https://github.com/Dav1dde/glad) | CC0, Apache-2.0 and MIT | loading the OpenGL functions |
| [ufbx](https://github.com/ufbx/ufbx) | MIT or Unlicense | FBX |
| [cgltf](https://github.com/jkuhlmann/cgltf) | MIT | glTF |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | MIT | compressed glTF |
| [fast_float](https://github.com/fastfloat/fast_float) | MIT | parsing numbers |
| [Go Mono](https://go.dev/blog/go-fonts) | BSD-3-Clause | the on-screen text |

They are compiled into the executable. `third_party/README.md` has the exact versions and how to update them.

Some ideas in the OBJ loader come from reading Blender's importer. Blender is GPL, so none of its code is used here.

## How it works

| Files in `src/` | What they do |
| --- | --- |
| `main.cpp` | The window, the camera and everything the user does |
| `ModelLoader` | Picks the loader for a file |
| `ObjLoader`, `FbxLoader`, `GltfLoader`, `PlyLoader`, `StlLoader` | One per format, all return a `Mesh` |
| `TextReader.h` | Reading text files quickly, shared by OBJ and ASCII PLY and STL |
| `Mesh.h` | The mesh type and the vector operations the loaders need |
| `Matrix.h` | The matrix operations the camera needs |
| `PhongShader`, `Shader` | Drawing the model |
| `TextOverlay`, `FontData`, `HelpText.h` | The on-screen text |
| `Dialogs` | Error messages and the open dialog |
| `OpenWith` | The entry in the "Open with" menu |
| `ModelFolder` | The list of models that the arrow keys go through |
| `WindowIconData` | The window icon, see `resources/README.md` |
| `Version.h.in` | The version, filled in from `CMakeLists.txt` |

- **Drawing** happens only when something changed. The rest of the time the viewer sleeps.
- **Loading** runs in a second thread, one file at a time. The main thread uploads the result to the graphics card, as only that one can use OpenGL.
- **Scale**: every model is centred and scaled into a sphere of radius 1, so the camera works the same for all of them.
- **Normals**: a vertex without one is shaded flat, and the fragment shader works the normal out from the triangle. STL files and glTF files without normals rely on this. OBJ, FBX and PLY files without normals get generated ones.
- **Dialogs**: Linux has no dialogs of its own, so the viewer starts `zenity` or `kdialog`. Error messages can also use `xmessage`, and are printed to the terminal.

### Loaders

- **OBJ** is written for speed, and reads the file through a 1 MB buffer without ever holding all of it. Broken files are repaired where possible: faces with indices that don't exist are left out and counted, and triangles that use the same position twice are left out.
- **FBX and glTF** apply the transformation of every node and merge all meshes into one. A mesh used by several nodes appears once for each.
- **glTF** takes the default scene only. Skinned models show in their rest pose.
- **PLY** files list in their header which values they hold, in which order and of which type. The loader follows that and skips what it has no use for, such as vertex colours.
- **STL**: binary files are recognized by their exact size, because some of them start with `solid` like ASCII ones.

Texture coordinates are kept in memory for future features such as mask painting, but nothing uses them yet.

## Licence

Public domain under the [Unlicense](LICENSE): do whatever you like with it, no attribution needed. The libraries keep their own licences, listed above and shown by pressing `F1` twice in the viewer.
