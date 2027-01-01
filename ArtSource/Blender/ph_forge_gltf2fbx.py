"""Blender headless: convert PolyForge-downloaded Poly Haven desert glTF models to UE-ready FBX.

Usage:  D:\\blender\\blender.exe -b -P ArtSource/Blender/ph_forge_gltf2fbx.py
Env:    PH_ONLY=<id,id,...>   convert only these manifest ids (report is merged with existing entries)
        PH_NO_SPLIT=1         never split multi-object models
        PH_NO_DECIMATE=1      P48: export the ORIGINAL full-detail mesh (no collapse-decimation at all).  Used to
                              rebuild the 45 FH models that P22 had permanently decimated into low-poly meshes; the
                              runtime LOD reduction is done by Nanite virtual geometry instead of low-poly meshes.
Reads  Tools/ph_forge_models.json  (gltf paths, mesh names)
Writes RawAssets/Meshes/SM_FH_<Name>.fbx  (joined, transforms applied, pivot moved to bottom-centre of the bbox so
       every instance sits flush on the terrain when placed at ground height)
       RawAssets/Meshes/SM_FH_<Name>V<k>.fbx  (P27: multi-specimen glb split into one FBX per variant object)
       .tmp/pf/convert_report.json        (per-model Blender-space dims / tris / material slots / splits)

P27 fixes:
  * trunk-guarded decimation: the old single collapse-decimate over the whole joined tree collapsed the thin
    trunk to ~0 (TreeSmall02 trunk 28k -> 56 tris, i.e. "trees with leaves but no trunk").  Multi-material
    models are now decimated per material class: trunk gets its own protected budget (>= 8k tris, 28% cap),
    branches 22%, leaves the rest.
  * multi-object glb split: models whose glTF carries several independent specimens (e.g. grass_medium_01 has
    17 tufts, namaqualand_rocks_01 has 4 rocks) are no longer welded into one mega-clump; each mesh node is
    exported as its own SM_FH_<Name>V<k> FBX with a per-variant triangle budget.
"""
import json
import os
import time

import bmesh
import bpy
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')
DST = os.path.join(ROOT, 'RawAssets', 'Meshes')
REPORT = os.path.join(ROOT, '.tmp', 'pf', 'convert_report.json')
os.makedirs(DST, exist_ok=True)
os.makedirs(os.path.dirname(REPORT), exist_ok=True)
# P48：默认不再减面（0 = 禁止减面）。用户明确要求"切勿使用低模"，LOD 减免改由 Nanite 虚拟几何在运行时完成；
# 只有显式设置 PH_DECIMATE_MAX_TRIS=<n> 且 PH_NO_DECIMATE=0 时才走旧的减面路径。
DECIMATE_MAX_TRIS = int(os.environ.get('PH_DECIMATE_MAX_TRIS', '0'))
# P92: optional per-model budgets "id:max_tris,id:max_tris" (coast rock formations / deadwood roots ship 0.2-1.3M tris
# in the 2k glTF; one budget would either over-decimate the small 6k ferns or leave the 1.3M formations unusable in HISM).
DECIMATE_MAP = {}
for _kv in os.environ.get('PH_DECIMATE_MAP', '').split(','):
    if ':' in _kv:
        _k, _v = _kv.split(':', 1)
        try:
            DECIMATE_MAP[_k.strip()] = int(_v)
        except ValueError:
            pass
# P48: 全精度导出开关——跳过一切减面（含 split 变体预算），用于恢复被 P22 减面成低模的模型
NO_DECIMATE = bool(os.environ.get('PH_NO_DECIMATE')) or (DECIMATE_MAX_TRIS <= 0 and not DECIMATE_MAP)


def budget_for(rec):
    return DECIMATE_MAP.get(rec.get('id'), DECIMATE_MAX_TRIS)
TRUNK_SHARE = 0.28
BRANCH_SHARE = 0.22
MIN_TRUNK_TRIS = 8000
MIN_BRANCH_TRIS = 4000
VARIANT_MIN_TRIS = 6000
VARIANT_MAX_TRIS = 60000


def bounds_world(obj):
    mw = obj.matrix_world
    xs = []; ys = []; zs = []
    for v in obj.data.vertices:
        p = mw @ v.co
        xs.append(p.x); ys.append(p.y); zs.append(p.z)
    return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))


def tris_of(obj):
    return sum(len(p.vertices) - 2 for p in obj.data.polygons)


def mat_class(name):
    n = (name or '').lower()
    if 'leaf' in n or 'leaves' in n:
        return 'leaf'
    if 'branch' in n:
        return 'branch'
    return 'trunk'


def select_only(objs):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]


def decimate_to(obj, target):
    t = tris_of(obj)
    if t <= target or target <= 0:
        return
    mod = obj.modifiers.new('Decimate', 'DECIMATE')
    mod.decimate_type = 'COLLAPSE'
    mod.ratio = max(0.0005, float(target) / float(t))
    mod.use_collapse_triangulate = True
    with bpy.context.temp_override(object=obj, active_object=obj, selected_objects=[obj]):
        bpy.ops.object.modifier_apply(modifier=mod.name)


def decimate_model(obj, budget):
    """Budgeted decimation.  Single-material meshes: plain collapse.  Multi-material: per material slot with a
    protected trunk budget, then re-joined with the original slot order preserved."""
    t0 = tris_of(obj)
    if budget <= 0 or t0 <= budget:   # P48：budget<=0 表示禁止减面，原样返回全精度网格
        return obj
    names = [m.name if m else '' for m in obj.data.materials]
    if len(names) <= 1:
        decimate_to(obj, budget)
        return obj
    per = [0] * len(names)
    for p in obj.data.polygons:
        per[p.material_index] += len(p.vertices) - 2
    classes = [mat_class(n) for n in names]
    ct = {'trunk': 0, 'branch': 0, 'leaf': 0}
    for i, c in enumerate(classes):
        ct[c] += per[i]
    caps = {}
    if ct['trunk']:
        caps['trunk'] = max(MIN_TRUNK_TRIS, int(budget * TRUNK_SHARE))
    if ct['branch']:
        caps['branch'] = max(MIN_BRANCH_TRIS, int(budget * BRANCH_SHARE))
    used = sum(min(ct[k], caps[k]) for k in ('trunk', 'branch') if k in caps)
    if ct['leaf']:
        caps['leaf'] = max(int(budget * 0.30), budget - used)
    else:
        s = sum(caps.values())
        if s > budget and s > 0:
            for k in caps:
                caps[k] = max(2000, int(caps[k] * budget / s))
    targets = []
    for i, c in enumerate(classes):
        cap = caps.get(c, per[i])
        tot = ct[c]
        targets.append(per[i] if tot <= cap else max(64, int(per[i] * cap / tot)))
    # split by material -> decimate each -> re-join in original slot order
    select_only([obj])
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.mesh.separate(type='MATERIAL')
    bpy.ops.object.mode_set(mode='OBJECT')
    parts = [o for o in bpy.context.selected_objects if o.type == 'MESH']

    def slot_of(part):
        mn = part.data.materials[0].name if len(part.data.materials) else ''
        return names.index(mn) if mn in names else 0

    for part in parts:
        decimate_to(part, targets[slot_of(part)])
    parts.sort(key=slot_of)
    active = obj if obj in parts else parts[0]
    bpy.ops.object.select_all(action='DESELECT')
    for o in parts:
        o.select_set(True)
    bpy.context.view_layer.objects.active = active
    bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    # restore the original material slot order (join order is not guaranteed).  Snapshot polygon indices BEFORE
    # rebuilding the slot list: materials.clear() resets every polygon's material_index to 0.
    cur = [m.name if m else '' for m in obj.data.materials]
    order = {}
    for i, n in enumerate(names):
        if n and n not in order:
            order[n] = i
    old_idx = [p.material_index for p in obj.data.polygons]
    old_to_new = {i: order.get(nm, i) for i, nm in enumerate(cur)}
    new_mats = sorted(list(obj.data.materials), key=lambda m: order.get(m.name if m else '', 999))
    obj.data.materials.clear()
    for m in new_mats:
        obj.data.materials.append(m)
    for p, oi in zip(obj.data.polygons, old_idx):
        p.material_index = old_to_new.get(oi, 0)
    return obj


def bake_world(obj):
    """Flatten hierarchy/transforms into mesh data, unparent, identity matrix."""
    if obj.data.users > 1:
        obj.data = obj.data.copy()
    mw = obj.matrix_world.copy()
    obj.data.transform(mw)
    if mw.determinant() < 0:
        obj.data.flip_normals()
    obj.parent = None
    obj.matrix_world = Matrix.Identity(4)
    obj.data.update()


def close_holes_fan(obj):
    """P88: turn a one-sided scan shell into a fully closed (watertight) solid for mountain cliffs.
    Welds coincident vertices, walks every clean boundary loop, and caps it with a triangle fan to a centre
    point pushed 0.5 m behind the front face (the cap sits inside the mountain, so it is never the visible face).
    Returns (boundary_before, boundary_after, nonmanifold_after, added_tris) and raises if not fully closed."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
    bnd = [e for e in bm.edges if len(e.link_faces) == 1]
    before = len(bnd)
    if bnd:
        bset = set(bnd)
        seen = set()
        loops = []
        for e in bnd:
            if e in seen:
                continue
            start = e.verts[0]
            cur = e.verts[1]
            loop = [start, cur]
            seen.add(e)
            bad = False
            while cur != start:
                nxt = None
                for e2 in cur.link_edges:
                    if e2 in bset and e2 not in seen:
                        nxt = e2
                        break
                if nxt is None:
                    bad = True
                    break
                seen.add(nxt)
                cur = nxt.other_vert(cur)
                loop.append(cur)
                if len(loop) > len(bnd) + 4:
                    bad = True
                    break
            if bad:
                raise RuntimeError('non-loop boundary on %s (cannot close watertight)' % obj.name)
            if loop[-1] == start:
                loop = loop[:-1]
            loops.append(loop)
        front = Vector((0.0, 0.0, 0.0))
        for f in bm.faces:
            front += f.normal * f.calc_area()
        if front.length > 1e-9:
            front.normalize()
        added = 0
        rings_n = int(os.environ.get('PH_CLOSE_RINGS', '6'))
        rings_n = max(1, min(10, rings_n))
        cap_depth = float(os.environ.get('PH_CLOSE_DEPTH', '1.2'))
        cap_depth = max(0.0, min(4.0, cap_depth))
        bm.normal_update()
        for loop in loops:
            n = len(loop)
            if n < 3:
                continue
            c = Vector((0.0, 0.0, 0.0))
            for v in loop:
                c += v.co
            c = c / float(n) - front * 0.5
            # P88 close cap: shrink the boundary loop toward the back-centre in several rings, then close the tiny
            # inner ring with a fan.  Avoids giant 40 m fan triangles which make UE's static-mesh/Nanite build stall;
            # the result is still a watertight 2-manifold (every edge has exactly 2 faces) with sane triangle sizes.
            prev_ring = list(loop)
            # P88: recess every cap ring uniformly behind the rock surface along the mesh's front axis.  A purely
            # planar fan (no recess) left flat "flange" wedges bridging concave crevices on the visible face; the
            # uniform push-back keeps the same clean topology as the fast planar cap but hides it inside the cliff.
            for r in range(1, rings_n + 1):
                t = float(r) / float(rings_n + 1)
                dip = cap_depth * (t ** 0.55)
                ring = [bm.verts.new(v.co.lerp(c, t) - front * dip) for v in loop]
                for i in range(n):
                    v0 = prev_ring[i]; v1 = prev_ring[(i + 1) % n]
                    w0 = ring[i]; w1 = ring[(i + 1) % n]
                    bm.faces.new((v0, v1, w1))
                    bm.faces.new((v0, w1, w0))
                    added += 2
                prev_ring = ring
            cv = bm.verts.new(c - front * (cap_depth * 1.35))
            for i in range(n):
                bm.faces.new((cv, prev_ring[i], prev_ring[(i + 1) % n]))
                added += 1
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.normal_update()
        bm.to_mesh(obj.data)
        obj.data.update()
    after = sum(1 for e in bm.edges if len(e.link_faces) == 1)
    nonm = sum(1 for e in bm.edges if len(e.link_faces) > 2)
    bm.free()
    return before, after, nonm, (added if bnd else 0)


def export_fbx(obj, name, rec):
    mn, mx = bounds_world(obj)
    cx = (mn[0] + mx[0]) * 0.5
    cy = (mn[1] + mx[1]) * 0.5
    obj.data.transform(Matrix.Translation(Vector((-cx, -cy, -mn[2]))))
    obj.location = (0.0, 0.0, 0.0)
    obj.data.update()
    mn2, mx2 = bounds_world(obj)
    dims = [round(mx2[i] - mn2[i], 3) for i in range(3)]
    tris = tris_of(obj)
    mats = [m.name for m in obj.data.materials if m]
    fp = os.path.join(DST, name + '.fbx')
    select_only([obj])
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
    return {'id': rec['id'], 'mesh': name, 'dims_blender_xyz_m': dims, 'min': [round(v, 3) for v in mn2],
            'max': [round(v, 3) for v in mx2], 'tris': tris, 'materials': mats, 'fbx': fp,
            'fbx_mb': round(os.path.getsize(fp) / 1048576.0, 2)}


def convert(rec):
    name = rec['mesh']
    src = os.path.join(ROOT, rec['gltf'])
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=src)
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    if not meshes:
        print('PHFBX SKIP (no mesh): ' + rec['id'])
        return None
    for o in meshes:
        bake_world(o)
    meshes.sort(key=lambda o: o.name)
    # P27: multi-specimen glb -> one FBX per variant object (items like crates/barrels are assembled props -> keep joined)
    want_split = (rec.get('kind') != 'item') and len(meshes) > 1 and not os.environ.get('PH_NO_SPLIT')
    if want_split:
        n = len(meshes)
        b_all = budget_for(rec)
        budget = int(max(VARIANT_MIN_TRIS, min(VARIANT_MAX_TRIS, b_all / float(n))))
        splits = []
        for i, o in enumerate(meshes):
            vname = '%sV%d' % (name, i + 1)
            # P48：PH_NO_DECIMATE=1 时保留原始全精度网格（silhouette / 细枝 / 叶片全部保留），不再生成低模变体
            if not NO_DECIMATE:
                o = decimate_model(o, budget)
            o.name = vname
            o.data.name = vname
            r = export_fbx(o, vname, rec)
            r['src_node'] = meshes[i].name
            splits.append(r)
            print('PHFBX SPLIT %-30s <- %-36s dims=(%.2f,%.2f,%.2f) tris=%d' % (
                vname, r['src_node'], r['dims_blender_xyz_m'][0], r['dims_blender_xyz_m'][1], r['dims_blender_xyz_m'][2], r['tris']))
        return {'id': rec['id'], 'mesh': None, 'split': True, 'n': len(meshes), 'splits': splits}
    # join everything into one mesh
    select_only(meshes)
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = name
    obj.data.name = name
    # P88：山体崖壁要求完整闭合——按需把扫描单面壳封成水密实体（边界边=0、非流形边=0）
    close_ids = [s for s in os.environ.get('PH_CLOSE_HOLES', '').split(',') if s]
    if rec['id'] in close_ids:
        b0, b1, nm, added = close_holes_fan(obj)
        print('PHFBX CLOSED %-28s boundary %d -> %d nonmanifold=%d added_tris=%d' % (name, b0, b1, nm, added), flush=True)
        if b1 != 0 or nm != 0:
            raise RuntimeError('mesh %s is not watertight after closing (boundary=%d nonmanifold=%d)' % (name, b1, nm))
    # P48：PH_NO_DECIMATE=1 时不做减面，直接导出原始全精度网格
    if not NO_DECIMATE:
        b_one = budget_for(rec)
        if b_one > 0:
            obj = decimate_model(obj, b_one)
    obj.name = name
    obj.data.name = name
    rep = export_fbx(obj, name, rec)
    dims = rep['dims_blender_xyz_m']
    print('PHFBX %-28s dims=(%.2f,%.2f,%.2f) tris=%d mats=%s' % (name, dims[0], dims[1], dims[2], rep['tris'], ','.join(rep['materials'])))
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