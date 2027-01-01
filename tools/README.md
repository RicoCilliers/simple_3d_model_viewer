# Tools

Scripts for the assets and for measuring the loaders. None of them is needed to build or run the viewer.

| File | What it does |
| --- | --- |
| `make_icon.ps1` | Turns `resources/icon-source.png` into `resources/viewer.ico` and `src/WindowIconData.{h,cpp}`, see `resources/README.md` |
| `make_font.py` | Turns the characters of a font into `src/FontData.cpp`, see `third_party/README.md` |
| `make_bench_obj.py` | Generates OBJ, GLB, STL and PLY files for the benchmark (~450 MB) |
| `make_bench_blend.py` | Exports a realistic OBJ with 126k quads from Blender, for the benchmark |
| `bench_obj.cpp` | The benchmark itself, built as `obj_loader_bench` |

## Benchmarking the loaders

```bat
:: 1. test files, ~450 MB, into test_geometry\ (gitignored)
python tools\make_bench_obj.py

:: 2. optional: a real Blender export, test_geometry\suzanne_subd4.obj
blender --background --python tools\make_bench_blend.py

:: 3. load a file 5 times
build\obj_loader_bench.exe test_geometry\grid_1m_quads.obj 5
```

It prints the fastest load, the throughput, the number of vertices and indices, a hash of the mesh, and the peak memory of the process (Windows only):

```
test_geometry\grid_1m_quads.obj   167.4 MB     645.6 ms    259.2 MB/s  v=1002001  i=6000000   337237be29473e89  peak=170 MB
```

**The hash is the useful part.** If a loader change isn't meant to change the mesh, the hash must stay the same. Compare the times of the old and the new build on the same machine, running them in turns.

### Recorded numbers

Fastest of several loads on one Windows PC, Release build, with the file already in the disk cache.

| File | Size | Time | Peak memory |
| --- | --- | --- | --- |
| `model.obj` | 0.06 MB | 0.7 ms | 3 MB |
| `grid_1k_quads.obj` | 0.14 MB | 0.9 ms | 4 MB |
| `tris_100k.obj` | 7.0 MB | 31 ms | 16 MB |
| `grid_100k_quads.obj` | 15.7 MB | 57 ms | 23 MB |
| `suzanne_subd4.obj` | 19.3 MB | 68 ms | 25 MB |
| `grid_1m_quads.obj` | 167 MB | 644 ms | 170 MB |
| `grid_1m_quads.glb` | 48 MB | 58 ms | 117 MB |
| `grid_1m_quads.stl` | 100 MB | 85 ms | 72 MB |
| `grid_1m_quads.ply` | 38 MB | 89 ms | 48 MB |
| `grid_1m_quads_ascii.ply` | 74 MB | 246 ms | 48 MB |
| `scan_2m_tris.obj` | 234 MB | 978 ms | 372 MB |
| `grid_2m_quads.obj` | 348 MB | 1356 ms | 339 MB |
| a real scan, 25M triangles, OBJ | 1.39 GB | 4.8 s | 1.5 GB |

Scans are the hard case for the OBJ loader, and the one worth measuring.

`test_geometry/README.md` describes the files and how to make the ones that `make_bench_obj.py` leaves out by default.
