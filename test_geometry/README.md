# Test geometry

Sample models used to exercise the loaders. Nothing here is needed to build the
viewer -- it just needs *some* model to display.

| File | What it is |
| --- | --- |
| `model.obj` | Blender's Suzanne exported with quads, to exercise OBJ polygon triangulation |
| `model.mtl` | The (empty) material library `model.obj` references; materials are ignored |
| `suzanne_yup.fbx` | The same mesh as binary FBX with Y-up axes |
| `suzanne_zup.fbx` | The same mesh with Z-up axes, to exercise the up-axis conversion |
| `two_objects.fbx` | Two Suzannes, the second offset/rotated/half-scaled, to exercise node baking and merging |
| `make_fbx_samples.py` | Blender script that regenerates the three FBX files from `model.obj` |

The FBX files are binary -- Blender's exporter cannot write ASCII FBX.

## Regenerating the FBX files

With Blender 4.0 or newer on `PATH` (or the full path to `blender.exe`), from the
project root:

```bat
"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe" -b --factory-startup ^
    --python test_geometry\make_fbx_samples.py
```
