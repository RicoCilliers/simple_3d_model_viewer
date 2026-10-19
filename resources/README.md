# Icon

`icon-source.png` (1024×1024, with transparency) is the artwork, rendered from
`icon_render.blend`. Everything else in here and in `src/WindowIconData.*` is
generated from that PNG by `tools/make_icon.ps1`.

The application uses two separate icons, because Windows has two separate
places to show one:

| Where it shows up                                                   | What serves it                                   |
| ------------------------------------------------------------------- | ------------------------------------------------ |
| Explorer, shortcuts, pinned taskbar entry, "open with" dialog, default-app entry | `viewer.ico` compiled into the .exe by `viewer.rc` |
| Title bar, Alt+Tab, taskbar button of the running window            | `src/WindowIconData.{h,cpp}`, set on the SDL window |

The first one is a Windows resource (`RT_GROUP_ICON`), which is why it has to be
a `.ico` and why it only exists on Windows -- `CMakeLists.txt` compiles the
resource script under `if(WIN32)`. `viewer.ico` holds seven sizes (16, 24, 32,
48, 64, 128 and 256 px, the small ones as uncompressed 32-bit bitmaps and the
two largest as PNG), so Explorer can pick an exactly matching image per view
size.

The second one can't reuse the `.ico`: that would need an icon decoder at
runtime, and linking one in just for this would defeat the point of the viewer
(a single executable). Instead the same artwork is baked in as a 64×64 RGBA
array and handed to `SDL_SetWindowIcon()` at startup.

## Re-rendering the artwork

`icon_render.blend` is the scene `icon-source.png` came from: Suzanne with a
camera and lighting set up for a 1024×1024 Cycles render with a transparent
film, so the PNG drops straight into the icon pipeline. Open it in Blender 5.1
(the version that saved it), render, save the result over `icon-source.png` and
rerun `tools/make_icon.ps1`. The scene is stored compressed, which is Blender's
default and of no consequence -- it opens like any other `.blend`.

## Changing the icon

Replace `icon-source.png` -- square, transparent background, one bold shape
that still reads at 16×16 -- and rerun

```bat
powershell -ExecutionPolicy Bypass -File tools\make_icon.ps1
```

then rebuild. The script needs nothing but `System.Drawing`, i.e. a stock
Windows PowerShell. It takes `-IcoSizes` and `-WindowIconSize` if the defaults
don't fit.

## Gotchas

* Windows caches executable icons aggressively. If a rebuilt `model_viewer.exe`
  still shows the old icon, rename it, run `ie4uinit.exe -show`, or restart
  Explorer.
* The window icon is a single 64×64 image that the OS scales for the title bar
  (16×16) and the taskbar, so those are interpolated; Explorer instead picks the
  best matching size out of the `.ico`.
* Per-file-type icons (`.obj`/`.fbx` files looking different from the
  executable) would need a `DefaultIcon` entry in the registry, they can't come
  from the executable.
* Magnum 2020.06's `Sdl2Application::setWindowIcon()` doesn't work with SDL 2.30
  and newer: it flips the image into a view with a negative stride, which
  `SDL_CreateRGBSurfaceWithFormatFrom()` now rejects, so the icon silently never
  appears. `applyWindowIcon()` in `src/main.cpp` builds the surface itself for
  that reason.
