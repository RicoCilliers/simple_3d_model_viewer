# Tools

Helper scripts for the assets and for measuring the loaders. None of them is
needed to build or run the viewer.

| File | What it does |
| --- | --- |
| `make_icon.ps1` | Turns `resources/icon-source.png` into `resources/viewer.ico` and `src/WindowIconData.{h,cpp}` -- see `resources/README.md` |
| `make_font.py` | Turns the characters of a font into `src/FontData.cpp` -- see `third_party/README.md` |
| `make_bench_obj.py` | Generates synthetic OBJ, GLB and STL files for the loader benchmark (~340 MB) |
| `make_bench_blend.py` | Exports a realistic 126k-quad OBJ out of Blender (needs Blender) |
| `bench_obj.cpp` | The benchmark itself, built as the `obj_loader_bench` target |

## Benchmarking the loaders

```bat
:: 1. test files, ~340 MB, into test_geometry\ (gitignored)
python tools\make_bench_obj.py

:: 2. optional: one real Blender export, test_geometry\suzanne_subd4.obj
blender --background --python tools\make_bench_blend.py

:: 3. build and run
cmake --build build
build\obj_loader_bench.exe test_geometry\grid_1m_quads.obj 1
```

It prints the fastest of N loads, the throughput, the vertex and index counts,
a hash over every attribute byte and the index buffer, and the peak working set
of the process:

```
test_geometry\grid_1m_quads.obj  167.4 MB  717.1 ms  233.4 MB/s  v=1002001  i=6000000  337237be29473e89  peak=173 MB
```

**The hash is the useful part.** A loader rewrite has to produce the same mesh,
so the hash must not move -- a much stronger check than comparing vertex counts.
Vertex order is first-seen order, which is why it is stable across
implementations as long as the file is read in order.

### Numbers recorded so far (MSVC 19.51, Release, warm cache)

Compared against the iostream-based loader that was replaced; peak memory is
the process working set high-water mark, not the mesh itself.

| File | Size | iostream parser | now | speedup | peak memory |
| --- | --- | --- | --- | --- | --- |
| `test_geometry/model.obj` | 0.06 MB | 4.7 ms | 0.6 ms | 7.8x | 5 MB |
| `grid_1k_quads.obj` | 0.14 MB | 9.1 ms | 0.9 ms | 10x | 6 MB |
| `tris_100k.obj` | 7.0 MB | 542 ms | 40 ms | 13.6x | 23 MB (was 28) |
| `grid_100k_quads.obj` | 15.7 MB | 928 ms | 62 ms | 15.0x | 25 MB (was 31) |
| `suzanne_subd4.obj` | 19.3 MB | 1330 ms | 76 ms | 17.5x | 28 MB (was 38) |
| `grid_1m_quads.obj` | 167.4 MB | 9393 ms | 717 ms | 13.1x | 173 MB (was 265) |
| `grid_2m_quads.obj` | 347.8 MB | 19145 ms | 1448 ms | 13.2x | 342 MB (was 526) |
| `scan_2m_tris.obj` | 233.9 MB | n/a | 1030 ms | n/a | 396 MB |

That is 233-260 MB/s on the polygon files and 227 MB/s on `scan_2m_tris` --
disconnected triangles have no shared corners, so the merge does maximum work and
every corner becomes a vertex. **Scan-shaped files are the hard case, and the one
worth measuring against.** A real 1.39 GB photogrammetry scan (12.5M vertices,
25M triangles, no UVs or normals) loads in 5.1 s, i.e. 273 MB/s and 1.5 GB
resident, down from 15.8 s when the session started; that file is far too big to
commit, so it lives in `test_geometry/` untracked.

Blender's own importer manages 167.7 MB/s on `suzanne_subd4.obj` and
151.7 MB/s on `grid_1m_quads.obj` (measured through `bpy.ops.wm.obj_import`,
which also builds a heavier corner-based mesh on top), so the loader is now
faster than the importer it is modelled on.

Where the remaining time goes on the 1.39 GB scan: the parse loop is ~85% of it
(4.31 s measured before the merge change, and nothing else moved). The merge used
to be the second cost at 2.20 s until files without `vt`/`vn` started merging
through a direct position-indexed array instead of a hash table -- by subtraction
that is now roughly 0.15 s. Generated normals 0.38 s, packing 0.15 s.

Peak memory is below what the iostream loader needed on every file, even though
the mesh that comes out is identical: the file is read through a 1 MB buffer
instead of being resident whole, and the corner merge uses one flat
open-addressing table instead of a `std::map` node per corner. What is left is
mostly the fan-triangulated corner array -- six corners for a quad that has
four -- so storing polygons and triangulating while writing the index buffer
would take another ~50 MB off the 2M case.

The 2M and scan cases are not part of the default file set; they were made with

```bat
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_grid('test_geometry/grid_2m_quads.obj', 1414)"
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_scan('test_geometry/scan_2m_tris.obj', 2000000)"
```

`write_scan()` writes disconnected triangles with no UVs, normals or shared
corners -- the shape of a photogrammetry scan or a decimated ZBrush export, and
the opposite of the grids, which share every vertex perfectly.

`peak=` is Windows-only; elsewhere the line ends in `peak=n/a`.
