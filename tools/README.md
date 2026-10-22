# Tools

Helper scripts for the assets and for measuring the loaders. None of them is
needed to build or run the viewer.

| File | What it does |
| --- | --- |
| `make_icon.ps1` | Turns `resources/icon-source.png` into `resources/viewer.ico` and `src/WindowIconData.{h,cpp}` -- see `resources/README.md` |
| `make_bench_obj.py` | Generates synthetic OBJ files for the loader benchmark (~190 MB) |
| `make_bench_blend.py` | Exports a realistic 126k-quad OBJ out of Blender (needs Blender) |
| `bench_obj.cpp` | The benchmark itself, built as the `obj_loader_bench` target |

## Benchmarking the OBJ loader

```bat
:: 1. test files, ~190 MB, into bench\ (gitignored)
python tools\make_bench_obj.py

:: 2. optional: one real Blender export, bench\suzanne_subd4.obj
blender --background --python tools\make_bench_blend.py

:: 3. build and run
cmake --build build
build\obj_loader_bench.exe bench\grid_1m_quads.obj 1
```

It prints the fastest of N loads, the throughput, the vertex and index counts,
a hash over every attribute byte and the index buffer, and the peak working set
of the process:

```
bench\grid_1m_quads.obj  167.4 MB  1822.1 ms  91.9 MB/s  v=1002001  i=6000000  337237be29473e89  peak=318 MB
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
| `test_geometry/model.obj` | 0.06 MB | 4.7 ms | 0.9 ms | 5.2x | 5 MB |
| `grid_1k_quads.obj` | 0.14 MB | 9.1 ms | 1.4 ms | 6.5x | 6 MB |
| `tris_100k.obj` | 7.0 MB | 542 ms | 59 ms | 9.2x | 23 MB (was 28) |
| `grid_100k_quads.obj` | 15.7 MB | 928 ms | 109 ms | 8.5x | 25 MB (was 31) |
| `suzanne_subd4.obj` | 19.3 MB | 1330 ms | 142 ms | 9.4x | 28 MB (was 38) |
| `grid_1m_quads.obj` | 167.4 MB | 9393 ms | 1171 ms | 8.0x | 173 MB (was 265) |
| `grid_2m_quads.obj` | 347.8 MB | 19145 ms | 2389 ms | 8.0x | 342 MB (was 526) |
| `scan_2m_tris.obj` | 233.9 MB | n/a | 2693 ms | n/a | 428 MB |

That is 143-146 MB/s on the polygon files, but only 87 MB/s on `scan_2m_tris`
-- disconnected triangles have no shared corners, so the vertex merge probes at
its worst and every corner becomes a vertex. **Scan-shaped files are the hard
case, and the one worth measuring against.** A real 1.39 GB photogrammetry scan
(12.5M vertices, 25M triangles, no UVs or normals) loads in 11.5 s, i.e.
121 MB/s, down from 15.8 s before the triangle fast path; that file is far too
big to commit, so it lives in `test_geometry/` untracked.

Blender's own importer manages 167.7 MB/s on `suzanne_subd4.obj` and
151.7 MB/s on `grid_1m_quads.obj` (measured through `bpy.ops.wm.obj_import`,
which also builds a heavier corner-based mesh on top).

Where the remaining time goes on the 1.39 GB scan, from the instrumented copy:
parse 8.68 s (76%), merge 2.12 s (18%), generated normals 0.34 s, packing
0.18 s. So the next lever is number parsing, not memory.

Peak memory is below what the iostream loader needed on every file, even though
the mesh that comes out is identical: the file is read through a 1 MB buffer
instead of being resident whole, and the corner merge uses one flat
open-addressing table instead of a `std::map` node per corner. What is left is
mostly the fan-triangulated corner array -- six corners for a quad that has
four -- so storing polygons and triangulating while writing the index buffer
would take another ~50 MB off the 2M case.

The 2M and scan cases are not part of the default file set; they were made with

```bat
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_grid('bench/grid_2m_quads.obj', 1414)"
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_scan('bench/scan_2m_tris.obj', 2000000)"
```

`write_scan()` writes disconnected triangles with no UVs, normals or shared
corners -- the shape of a photogrammetry scan or a decimated ZBrush export, and
the opposite of the grids, which share every vertex perfectly.

`peak=` is Windows-only; elsewhere the line ends in `peak=n/a`.
