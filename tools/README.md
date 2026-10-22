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
| `test_geometry/model.obj` | 0.06 MB | 4.7 ms | 1.0 ms | 4.7x | 5 MB |
| `grid_1k_quads.obj` | 0.14 MB | 9.1 ms | 1.7 ms | 5.4x | 6 MB |
| `tris_100k.obj` | 7.0 MB | 542 ms | 100 ms | 5.4x | 23 MB (was 28) |
| `grid_100k_quads.obj` | 15.7 MB | 928 ms | 139 ms | 6.7x | 25 MB (was 31) |
| `suzanne_subd4.obj` | 19.3 MB | 1330 ms | 171 ms | 7.8x | 28 MB (was 38) |
| `grid_1m_quads.obj` | 167.4 MB | 9393 ms | 1459 ms | 6.4x | 173 MB (was 265) |
| `grid_2m_quads.obj` | 347.8 MB | 19145 ms | 2970 ms | 6.4x | 342 MB (was 526) |

That is 113-117 MB/s on the large files. Blender's own importer manages
167.7 MB/s on `suzanne_subd4.obj` and 151.7 MB/s on `grid_1m_quads.obj`
(measured through `bpy.ops.wm.obj_import`, which also builds a heavier
corner-based mesh on top).

Peak memory is below what the iostream loader needed on every file, even though
the mesh that comes out is identical: the file is read through a 1 MB buffer
instead of being resident whole, and the corner merge uses one flat
open-addressing table instead of a `std::map` node per corner. What is left is
mostly the fan-triangulated corner array -- six corners for a quad that has
four -- so storing polygons and triangulating while writing the index buffer
would take another ~50 MB off the 2M case.

The 2M case is not part of the default file set; it was made with

```bat
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_grid('bench/grid_2m_quads.obj', 1414)"
```

`peak=` is Windows-only; elsewhere the line ends in `peak=n/a`.
