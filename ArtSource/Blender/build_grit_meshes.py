"""Blender headless: derive 4 flight-ready low-poly gravel meshes (SM_Grit_01..04) from the scanned Poly Haven
rocks that already ship with the project (RawAssets/Meshes/SM_FH_*.fbx).

Why: the scanned FH meshes are 12k-53k tris (far too heavy for hundreds of ballistic wheel-spray instances).
Decimating them (collapse, UV preserving) keeps the scanned silhouette + PBR UVs at ~200 tris per chunk.
Each output is scaled to its real world chunk size (3-11 cm) and re-pivoted to its bounding-box CENTRE, so the
instanced-static-mesh spin rotates about the chunk's own centre (no orbiting).

Usage:  D:\\blender\\blender.exe -b -P ArtSource/Blender/build_grit_meshes.py
Writes  RawAssets/Meshes/SM_Grit_01..04.fbx   +   .tmp/pf/grit_report.json
"""
import json
import os
import time

import bpy
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'RawAssets', 'Meshes')
DST = os.path.join(ROOT, 'RawAssets', 'Meshes')
REPORT = os.path.join(ROOT, '.tmp', 'pf', 'grit_report.json')
os.makedirs(os.path.dirname(REPORT), exist_ok=True)

# (output name, source fbx, target tris, max dimension m, extra yaw deg, z squash)
RECIPES = [
    ('SM_Grit_01', 'SM_FH_Stone01.fbx', 240, 0.086, 0.0, 1.0),
    ('SM_Grit_02', 'SM_FH_Rock09.fbx', 200, 0.060, 0.0, 1.0),
    ('SM_Grit_03', 'SM_FH_Rock07.fbx', 230, 0.105, 0.0, 1.0),
    ('SM_Grit_04', 'SM_FH_Stone01.fbx', 170, 0.068, 70.0, 0.82),
]


def tris_of(obj):
    return sum(len(p.vertices) - 2 for p in obj.data.polygons)


def bounds_local(obj):
    xs = [v.co.x for v in obj.data.vertices]
    ys = [v.co.y for v in obj.data.vertices]
    zs = [v.co.z for v in obj.data.vertices]
    return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))


def build(name, src_name, target_tris, max_dim, yaw_deg, z_squash):
    src = os.path.join(SRC, src_name)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=src)
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    if not meshes:
        raise RuntimeError('no mesh in ' + src_name)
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

    # 1) triangulate so the collapse ratio maps directly to triangle counts
    tm = obj.modifiers.new('Tri', 'TRIANGULATE')
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=tm.name)
    tris0 = tris_of(obj)
    # 2) collapse decimation (UV + shape preserving)
    dm = obj.modifiers.new('Dec', 'DECIMATE')
    dm.decimate_type = 'COLLAPSE'
    dm.ratio = max(0.004, min(1.0, float(target_tris) / max(1, tris0)))
    dm.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier=dm.name)

    # 3) optional yaw + z squash (breaks the silhouette family resemblance for the 4th variant)
    if abs(yaw_deg) > 0.01:
        obj.data.transform(Matrix.Rotation(yaw_deg * 3.141592653589793 / 180.0, 4, 'Z'))
    if abs(z_squash - 1.0) > 0.001:
        obj.data.transform(Matrix.Diagonal(Vector((1.0, 1.0, z_squash, 1.0))))

    # 4) uniform scale to real-world size, then pivot -> bounding-box centre
    mn, mx = bounds_local(obj)
    dims = [mx[i] - mn[i] for i in range(3)]
    s = max_dim / max(0.0001, max(dims))
    obj.data.transform(Matrix.Scale(s, 4))
    mn, mx = bounds_local(obj)
    c = Vector(((mn[0] + mx[0]) * 0.5, (mn[1] + mx[1]) * 0.5, (mn[2] + mx[2]) * 0.5))
    obj.data.transform(Matrix.Translation(-c))
    obj.data.update()
    obj.location = (0.0, 0.0, 0.0)

    # smooth normals from the decimated surface
    for p in obj.data.polygons:
        p.use_smooth = True

    mn2, mx2 = bounds_local(obj)
    dims2 = [round(mx2[i] - mn2[i], 4) for i in range(3)]
    tris = tris_of(obj)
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
    print('GRIT %-10s src=%-18s tris %6d -> %4d dims_m=(%.3f,%.3f,%.3f) fbx_kb=%d' % (
        name, src_name, tris0, tris, dims2[0], dims2[1], dims2[2], os.path.getsize(fp) // 1024))
    return {'mesh': name, 'source': src_name, 'src_tris': tris0, 'tris': tris, 'dims_m': dims2, 'fbx': fp}


def main():
    t0 = time.time()
    out = []
    for rec in RECIPES:
        try:
            out.append(build(*rec))
        except Exception as e:
            print('GRIT FAIL %s: %s' % (rec[0], e))
    json.dump(out, open(REPORT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print('GRIT DONE %d meshes in %.1fs' % (len(out), time.time() - t0))


if __name__ == '__main__':
    main()