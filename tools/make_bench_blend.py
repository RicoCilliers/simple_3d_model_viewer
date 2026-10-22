"""Export a realistic OBJ from Blender for the ObjLoader benchmark.

Suzanne with a level-4 subdivision applied gives ~126k quads with real UVs and
vertex normals -- the topology, normals and UV layout a user's model actually
has, as opposed to the generated grids from make_bench_obj.py.

    blender --background --python tools/make_bench_blend.py

Writes test_geometry/suzanne_subd4.obj (~19 MB) next to the other sample
geometry, where it is gitignored like the rest of the generated meshes.
"""

import os

import bpy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'test_geometry', 'suzanne_subd4.obj')

bpy.ops.wm.read_factory_settings(use_empty=True)

bpy.ops.mesh.primitive_monkey_add(location=(0.0, 0.0, 0.0))
obj = bpy.context.active_object

modifier = obj.modifiers.new('subsurf', 'SUBSURF')
modifier.levels = 4
modifier.render_levels = 4
bpy.ops.object.modifier_apply(modifier='subsurf')

bpy.ops.object.shade_smooth()

print('MESH faces=%d verts=%d' % (len(obj.data.polygons), len(obj.data.vertices)))

os.makedirs(os.path.dirname(OUT), exist_ok=True)
bpy.ops.wm.obj_export(
    filepath=OUT,
    export_selected_objects=True,
    export_uv=True,
    export_normals=True,
    export_materials=False,
    forward_axis='Y',
    up_axis='Z',
)

print('WROTE %s %.1f MB' % (OUT, os.path.getsize(OUT) / 1e6))
