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
so the hash must not move -- that is a much stronger check than comparing
vertex counts, and it caught nothing so far only because it was added before
the parser rewrite, which is the point. Vertex order is first-seen order, so it
is stable as long as the file is read in order.

### Numbers recorded so far (MSVC 19.51, Release, RTX 3090 machine, warm cache)

| File | Size | iostream parser | pointer parser | speedup |
| --- | --- | --- | --- | --- |
| `test_geometry/model.obj` | 0.06 MB | 4.7 ms | 1.3 ms | 3.6x |
| `grid_1k_quads.obj` | 0.14 MB | 9.1 ms | 1.8 ms | 5.1x |
| `tris_100k.obj` | 7.0 MB | 542 ms | 137 ms | 4.0x |
| `grid_100k_quads.obj` | 15.7 MB | 928 ms | 176 ms | 5.3x |
| `suzanne_subd4.obj` | 19.3 MB | 1330 ms | 224 ms | 5.9x |
| `grid_1m_quads.obj` | 167.4 MB | 9393 ms | 1822 ms | 5.2x |

Blender's own importer manages 167.7 MB/s on `suzanne_subd4.obj` and
151.7 MB/s on `grid_1m_quads.obj` (measured through `bpy.ops.wm.obj_import`,
which also builds a heavier corner-based mesh).

Peak memory is roughly unchanged for small files (5 MB process baseline, 45 MB
for the 19 MB Suzanne). For `grid_1m_quads.obj` it went from 265 MB to 318 MB:
the 167 MB file buffer is now resident during parsing. Reading in chunks rather
than all at once would remove that again, and the remaining big win on that
axis is replacing the `std::map` that merges face corners with a flat hash
table -- see the plan discussed with the project owner.

`peak=` is Windows-only; elsewhere the line ends in `peak=n/a`.
