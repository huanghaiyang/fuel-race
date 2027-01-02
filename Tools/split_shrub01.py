# -*- coding: utf-8 -*-
"""P100 item 9: split SM_FH_Shrub01 (a single FBX that welded 9 independent shrub specimens in a row,
2.59m x 0.22m x 0.40m) into SM_FH_Shrub01V1..V9, one specimen per FBX.

Run: D:/Blender/blender.exe -b --factory-startup --python Tools/split_shrub01.py
"""
import bpy, bmesh, os, json
from mathutils import Vector, Matrix

ROOT = r'D:\sgames\fuel-race'
SRC = os.path.join(ROOT, 'RawAssets', 'Meshes', 'SM_FH_Shrub01.fbx')
DST = os.path.join(ROOT, 'RawAssets', 'Meshes')
OUT = os.path.join(ROOT, '.tmp', 'p100_shrub_split.json')
CELL = 0.05
MIN_VERTS = 20

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=SRC)
objs = [o for o in bpy.context.scene.objects if o.type == 'MESH']
assert len(objs) == 1, 'expected one welded mesh object, got %d' % len(objs)
src = objs[0]
# bake world transform into mesh (Z-up Blender space, same as glTF import pipeline)
src.data.transform(src.matrix_world)
src.matrix_world = Matrix.Identity(4)
me = src.data
n = len(me.vertices)
co = [v.co.copy() for v in me.vertices]
# voxel grid connected components (26-neighbourhood)
cellmap = {}
for i, c in enumerate(co):
    k = (int(c.x // CELL), int(c.y // CELL), int(c.z // CELL))
    cellmap.setdefault(k, []).append(i)
occ = set(cellmap.keys())
parent = {k: k for k in occ}
def find(a):
    while parent[a] != a:
        parent[a] = parent[parent[a]]
        a = parent[a]
    return a
for k in occ:
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                nk = (k[0] + dx, k[1] + dy, k[2] + dz)
                if nk in occ:
                    ra, rb = find(k), find(nk)
                    if ra != rb:
                        parent[ra] = rb
comp_of = {}
for k, idxs in cellmap.items():
    r = find(k)
    for i in idxs:
        comp_of[i] = r
clusters = {}
for i, r in comp_of.items():
    clusters.setdefault(r, []).append(i)
clusters = [v for v in clusters.values() if len(v) >= MIN_VERTS]
# sort left -> right (X) for stable V1..Vn
info = []
for verts in clusters:
    xs = [co[i].x for i in verts]
    info.append((min(xs) + max(xs), verts))
info.sort(key=lambda t: t[0])
print('P100 clusters:', len(info), [len(v) for _, v in info])
mat_names = [m.name if m else 'MAT' for m in me.materials]
report = []
for k, (_, vids) in enumerate(info, 1):
    vset = set(vids)
    vname = 'SM_FH_Shrub01V%d' % k
    # build new mesh from faces fully inside this cluster
    bm = bmesh.new()
    src_bm = bmesh.new()
    src_bm.from_mesh(me)
    src_bm.verts.ensure_lookup_table()
    src_bm.faces.ensure_lookup_table()
    uv_src = src_bm.loops.layers.uv.active
    uv_dst = bm.loops.layers.uv.new('UVMap')
    vmap = {}
    for f in src_bm.faces:
        if not all(v.index in vset for v in f.verts):
            continue
        nvs = []
        for v in f.verts:
            if v.index not in vmap:
                vmap[v.index] = bm.verts.new(co[v.index])
            nvs.append(vmap[v.index])
        nf = bm.faces.new(nvs)
        nf.material_index = f.material_index
        nf.smooth = f.smooth
        if uv_src:
            for l_src, l_dst in zip(f.loops, nf.loops):
                l_dst[uv_dst].uv = l_src[uv_src].uv
    src_bm.free()
    # recenter XY at bbox centre, min Z to 0 (same convention as ph_forge export_fbx)
    vs = [v.co for v in bm.verts]
    mnx = min(v.x for v in vs); mxx = max(v.x for v in vs)
    mny = min(v.y for v in vs); mxy = max(v.y for v in vs)
    mnz = min(v.z for v in vs)
    cx = (mnx + mxx) * 0.5; cy = (mny + mxy) * 0.5
    for v in bm.verts:
        v.co.x -= cx; v.co.y -= cy; v.co.z -= mnz
    bm.normal_update()
    nm = bpy.data.meshes.new(vname)
    bm.to_mesh(nm)
    bm.free()
    for m in me.materials:
        nm.materials.append(m)
    nm.update()
    ob = bpy.data.objects.new(vname, nm)
    bpy.context.scene.collection.objects.link(ob)
    ob.location = (0, 0, 0)
    dims = [round(mxx - mnx, 3), round(mxy - mny, 3), round(max(v.co.z for v in nm.vertices) - min(v.co.z for v in nm.vertices), 3)]
    tris = sum(len(p.vertices) - 2 for p in nm.polygons)
    fp = os.path.join(DST, vname + '.fbx')
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(
        filepath=fp, use_selection=True, global_scale=1.0, apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_NONE', axis_forward='-Z', axis_up='Y',
        object_types={'MESH'}, mesh_smooth_type='FACE', use_mesh_modifiers=True,
        bake_anim=False, add_leaf_bones=False, path_mode='AUTO', embed_textures=False)
    dims_bl = [dims[0], dims[1], dims[2]]  # Blender X width, Y depth, Z height
    report.append({'mesh': vname, 'width_m': dims[0], 'depth_m': dims[1], 'height_m': dims[2], 'tris': tris, 'mats': mat_names, 'verts': len(nm.vertices)})
    print('P100 wrote', vname, report[-1])
json.dump(report, open(OUT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('P100 DONE', len(report))
