# Test geometry

Sample models used to exercise the loaders and to measure them. Nothing here is
needed to build the viewer -- it just needs *some* model to display.

## Tracked samples

| File | What it is |
| --- | --- |
| `model.obj` | Blender's Suzanne exported with quads, to exercise OBJ polygon triangulation |
| `model.mtl` | The (empty) material library `model.obj` references; materials are ignored |
| `suzanne_yup.fbx` | The same mesh as binary FBX with Y-up axes |
| `suzanne_zup.fbx` | The same mesh with Z-up axes, to exercise the up-axis conversion |
| `two_objects.fbx` | Two Suzannes, the second offset/rotated/half-scaled, to exercise node baking and merging |
| `make_fbx_samples.py` | Blender script that regenerates the three FBX files above from `model.obj` |
| `mixed_attributes.obj` | Three cubes with UVs and normals, only normals, and neither; hand-made |
| `uneven_scale.fbx` | An octahedron scaled differently on each axis, to exercise normals; hand-made ASCII FBX |

`tests/test_loaders.cpp` loads all of them. When fixing a loader bug, add the
smallest file that shows it here and to that test.

The Suzanne FBX files are binary -- Blender's exporter cannot write ASCII FBX.

## Benchmark meshes (generated, not tracked)

`tools/make_bench_obj.py` and `tools/make_bench_blend.py` write these here. They
are gitignored: together they are about 800 MB, and each one is reproduced in a
minute or two. The numbers they produce are in `tools/README.md`.

| File | Size | What it is for |
| --- | --- | --- |
| `grid_1k_quads.obj` | 0.14 MB | 32×32 quads with `v`/`vt`/`vn`; smoke test |
| `grid_100k_quads.obj` | 15.7 MB | 317×317 quads; the ordinary model case |
| `grid_1m_quads.obj` | 167 MB | 1000×1000 quads |
| `grid_2m_quads.obj` | 348 MB | 1414×1414 quads; the top of the range the viewer is used at |
| `tris_100k.obj` | 7.0 MB | triangles with `v` only; exercises generated normals |
| `scan_2m_tris.obj` | 234 MB | 2M disconnected triangles, no `vt`/`vn`; the shape of a photogrammetry scan, where the vertex merge has nothing to merge |
| `suzanne_subd4.obj` | 19.3 MB | level-4 subdivision applied and exported by Blender; real topology, UVs and normals |

Regenerate them from the project root:

```bat
:: the default set: grid_1k, grid_100k, grid_1m, tris_100k
python tools\make_bench_obj.py

:: the two extras, which are too slow to generate by default
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_grid('test_geometry/grid_2m_quads.obj', 1414)"
python -c "import sys; sys.path.insert(0,'tools'); import make_bench_obj; make_bench_obj.write_scan('test_geometry/scan_2m_tris.obj', 2000000)"

:: a real Blender export
blender --background --python tools\make_bench_blend.py
```

## Large scans (not tracked)

`large_*.obj` is where a multi-gigabyte scan goes when the loader needs measuring
against a real one; the pattern is gitignored, so dropping something like
`large_rock_01_high.obj` (1.39 GB, 12.5M vertices, 25M triangles) into this
folder is harmless. `tools/README.md` records what it measured.

## Regenerating the FBX files

With Blender 4.0 or newer on `PATH` (or the full path to `blender.exe`), from the
project root:

```bat
"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe" -b --factory-startup ^
    --python test_geometry\make_fbx_samples.py
```
