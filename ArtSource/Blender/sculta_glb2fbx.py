"""Blender headless: batch-convert Sculta GLB exports to FBX for UE 5.9 import.

Usage:  D:\\blender\\blender.exe -b -P ArtSource/Blender/sculta_glb2fbx.py
Reads  RawAssets/Sculta/*.glb   ->  writes RawAssets/Meshes/*.fbx (same basename)
"""
import os
import sys
import bpy

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'RawAssets', 'Sculta')
DST = os.path.join(ROOT, 'RawAssets', 'Meshes')
os.makedirs(DST, exist_ok=True)


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def convert(glb):
    name = os.path.splitext(os.path.basename(glb))[0]
    reset()
    bpy.ops.import_scene.gltf(filepath=glb)
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    if not meshes:
        print('SCULTA2FBX SKIP (no mesh): ' + name)
        return
    bpy.ops.object.select_all(action='DESELECT')
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    # apply transforms and join into one object named like the asset
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = name
    obj.data.name = name
    # sanity: report Blender-space dimensions (Z-up metres here, matching Sculta)
    d = obj.dimensions
    mats = [m.name for m in obj.data.materials if m]
    fp = os.path.join(DST, name + '.fbx')
    bpy.ops.export_scene.fbx(
        filepath=fp,
        use_selection=True,
        global_scale=1.0,
        apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_NONE',
        axis_forward='-Z',
        axis_up='Y',
        object_types={'MESH'},
        mesh_smooth_type='FACE',
        use_mesh_modifiers=True,
        bake_anim=False,
        add_leaf_bones=False,
        path_mode='AUTO',
        embed_textures=False,
    )
    print('SCULTA2FBX %-28s dims=(%.3f,%.3f,%.3f) tris=%d mats=%d' % (
        name, d.x, d.y, d.z, len(obj.data.polygons), len(mats)))


def main():
    files = sorted(f for f in os.listdir(SRC) if f.lower().endswith('.glb'))
    for f in files:
        try:
            convert(os.path.join(SRC, f))
        except Exception as e:
            print('SCULTA2FBX FAIL %s: %s' % (f, e))
    print('SCULTA2FBX DONE %d files' % len(files))


if __name__ == '__main__':
    main()