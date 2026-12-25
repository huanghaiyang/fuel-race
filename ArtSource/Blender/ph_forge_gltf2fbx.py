"""Blender headless: convert PolyForge-downloaded Poly Haven desert glTF models to UE-ready FBX.

Usage:  D:\\blender\\blender.exe -b -P ArtSource/Blender/ph_forge_gltf2fbx.py
Reads  Tools/ph_forge_models.json  (gltf paths, mesh names)
Writes RawAssets/Meshes/SM_FH_<Name>.fbx  (joined, transforms applied, pivot moved to bottom-centre of the bbox so
       every instance sits flush on the terrain when placed at ground height)
       .tmp/pf/convert_report.json        (per-model Blender-space dims / tris / material slots)
"""
import json
import os
import time

import bpy
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')
DST = os.path.join(ROOT, 'RawAssets', 'Meshes')
REPORT = os.path.join(ROOT, '.tmp', 'pf', 'convert_report.json')
os.makedirs(DST, exist_ok=True)
os.makedirs(os.path.dirname(REPORT), exist_ok=True)
DECIMATE_MAX_TRIS = int(os.environ.get('PH_DECIMATE_MAX_TRIS', '110000'))


def bounds_world(obj):
    mw = obj.matrix_world
    xs = []; ys = []; zs = []
    for v in obj.data.vertices:
        p = mw @ v.co
        xs.append(p.x); ys.append(p.y); zs.append(p.z)
    return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))


def convert(rec):
    name = rec['mesh']
    src = os.path.join(ROOT, rec['gltf'])
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=src)
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    if not meshes:
        print('PHFBX SKIP (no mesh): ' + rec['id'])
        return None
    # glTF instancing shares mesh datablocks between nodes -> single-user copy before transform_apply / join
    for o in meshes:
        if o.data.users > 1:
            o.data = o.data.copy()
    bpy.ops.object.select_all(action='DESELECT')
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = name
    obj.data.name = name
    # re-apply transform so object matrix is identity, then move mesh so pivot = bottom-centre
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    # P22: photogrammetry assets can be 100k-2M tris each.  Anything above DECIMATE_MAX_TRIS is collapsed
    # (keeps the silhouette + material slots, ~20x smaller FBX / cook time / GPU cost; P22 perf pass).
    tris0 = sum(len(p.vertices) - 2 for p in obj.data.polygons)
    if tris0 > DECIMATE_MAX_TRIS:
        mod = obj.modifiers.new('Decimate', 'DECIMATE')
        mod.decimate_type = 'COLLAPSE'
        mod.ratio = float(DECIMATE_MAX_TRIS) / float(tris0)
        mod.use_collapse_triangulate = True
        bpy.context.view_layer.objects.active = obj
        with bpy.context.temp_override(object=obj, active_object=obj, selected_objects=[obj]):
            bpy.ops.object.modifier_apply(modifier=mod.name)
        print('PHFBX decimate %s %d -> %d tris' % (name, tris0, sum(len(p.vertices) - 2 for p in obj.data.polygons)))
    mn, mx = bounds_world(obj)
    cx = (mn[0] + mx[0]) * 0.5
    cy = (mn[1] + mx[1]) * 0.5
    obj.data.transform(Matrix.Translation(Vector((-cx, -cy, -mn[2]))))
    obj.location = (0.0, 0.0, 0.0)
    obj.data.update()
    mn2, mx2 = bounds_world(obj)
    dims = [round(mx2[i] - mn2[i], 3) for i in range(3)]
    tris = sum(len(p.vertices) - 2 for p in obj.data.polygons)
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
    rep = {'id': rec['id'], 'mesh': name, 'dims_blender_xyz_m': dims, 'min': [round(v, 3) for v in mn2],
           'max': [round(v, 3) for v in mx2], 'tris': tris, 'materials': mats, 'fbx': fp,
           'fbx_mb': round(os.path.getsize(fp) / 1048576.0, 2)}
    print('PHFBX %-28s dims=(%.2f,%.2f,%.2f) tris=%d mats=%s' % (name, dims[0], dims[1], dims[2], tris, ','.join(mats)))
    return rep


def main():
    recs = json.load(open(MANIFEST, 'r', encoding='utf-8'))
    only = os.environ.get('PH_ONLY', '')
    out = []
    if only and os.path.exists(REPORT):
        try:
            out = [r for r in json.load(open(REPORT, 'r', encoding='utf-8')) if r.get('id') not in set(only.split(','))]
        except Exception:
            out = []
    t0 = time.time()
    for rec in recs:
        if only and rec['id'] not in only.split(','):
            continue
        try:
            r = convert(rec)
            if r:
                out.append(r)
        except Exception as e:
            print('PHFBX FAIL %s: %s' % (rec['id'], e))
    json.dump(out, open(REPORT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print('PHFBX DONE %d models in %.1fs' % (len(out), time.time() - t0))


if __name__ == '__main__':
    main()