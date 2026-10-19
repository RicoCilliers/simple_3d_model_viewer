"""Regenerate the FBX samples sitting next to this script.

Blender 4.0 or newer (it uses `wm.obj_import`):

    "C:\\Program Files\\Blender Foundation\\Blender 5.1\\blender.exe" ^
        -b --factory-startup --python test_geometry\\make_fbx_samples.py
"""
import os
import bpy

here = os.path.dirname(os.path.abspath(__file__))
obj_path = os.path.join(here, "model.obj")

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.wm.obj_import(filepath=obj_path)
meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
print("IMPORTED", [(o.name, len(o.data.vertices), len(o.data.polygons)) for o in meshes])
src = meshes[0]


def export(name, **kwargs):
    path = os.path.join(here, name)
    bpy.ops.export_scene.fbx(
        filepath=path, use_selection=False, object_types={'MESH'},
        use_mesh_modifiers=True, mesh_smooth_type='OFF', use_tspace=False,
        use_triangles=False, bake_anim=False, path_mode='AUTO', embed_textures=False,
        **kwargs)
    print("EXPORTED", path, os.path.getsize(path), "bytes")


# Y-up, Blender's default FBX axes
export("suzanne_yup.fbx", axis_forward='-Z', axis_up='Y')
# Z-up, to exercise the up-axis conversion on import
export("suzanne_zup.fbx", axis_forward='Y', axis_up='Z')

# A second copy with a transform, to exercise node baking and merging
dup = src.copy()
dup.data = src.data.copy()
bpy.context.collection.objects.link(dup)
dup.location = (1.5, 0.0, 0.4)
dup.rotation_euler = (0.0, 0.0, 1.2)
dup.scale = (0.5, 0.5, 0.5)
print("SCENE_OBJECTS", [(o.name, tuple(round(v, 2) for v in o.location)) for o in bpy.context.scene.objects])
export("two_objects.fbx", axis_forward='-Z', axis_up='Y')
