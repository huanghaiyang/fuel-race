"""P47: Blender headless — procedurally author three sparse desert animal-remains meshes.

  SM_FH_BoneSkull    horned beast skull (cranium + snout + two swept-back horns)
  SM_FH_BoneRibcage  half-buried ribcage (arched spine + 6 pairs of curved ribs + scapulae)
  SM_FH_BonePile     scattered long bones + vertebrae + jaw arc

All three are authored SMALL on purpose: FuelSinaiScatterStream's FHScaleRange() rolls every scatter asset at
2.6x..5.0x its authored size, so a 0.24 m authored skull ends up 0.6..1.2 m in the world (cattle / camel size).

Conventions match the other SM_FH_* meshes: metres, Z-up in Blender, bottom-centre pivot (min Z = 0, XY centred),
single material slot, smooth normals, Smart-UV-unwrapped 0..1 atlas (the runtime binds T_FH_<Name>_diff / _N / _arm
through M_SinaiGround).

Usage:  D:\\blender\\blender.exe -b -P ArtSource/Blender/build_bone_meshes.py
Writes  RawAssets/Meshes/SM_FH_BoneSkull.fbx / SM_FH_BoneRibcage.fbx / SM_FH_BonePile.fbx
        .tmp/pf/bone_report.json  and  .tmp/ref/p47_bones_preview.png
"""
import json
import math
import os
import random
import time

import bpy
import bmesh
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DST = os.path.join(ROOT, 'RawAssets', 'Meshes')
REPORT = os.path.join(ROOT, '.tmp', 'pf', 'bone_report.json')
PREVIEW = os.path.join(ROOT, '.tmp', 'ref', 'p47_bones_preview.png')
os.makedirs(os.path.dirname(REPORT), exist_ok=True)
os.makedirs(os.path.dirname(PREVIEW), exist_ok=True)


# ---------------------------------------------------------------------------------------------------------------
# low-level bmesh helpers
# ---------------------------------------------------------------------------------------------------------------
def ellipsoid(bm, center, radii, rot=None, seg=16, rings=10):
    m = Matrix.Translation(Vector(center))
    if rot is not None:
        rm = rot if isinstance(rot, Matrix) else rot.to_matrix().to_4x4()
        m = m @ rm
    m = m @ Matrix.Diagonal(Vector((radii[0], radii[1], radii[2], 1.0)))
    bmesh.ops.create_uvsphere(bm, u_segments=seg, v_segments=rings, radius=1.0, matrix=m)


def _frames(pts):
    """parallel-transport frames along a polyline (returns list of (tangent, n, b))."""
    n = len(pts)
    out = []
    prev_n = None
    for i in range(n):
        if i == 0:
            t = (pts[1] - pts[0]).normalized()
        elif i == n - 1:
            t = (pts[-1] - pts[-2]).normalized()
        else:
            t = (pts[i + 1] - pts[i - 1]).normalized()
        if prev_n is None:
            ref = Vector((0.0, 0.0, 1.0)) if abs(t.z) < 0.9 else Vector((1.0, 0.0, 0.0))
            nn = (ref - t * ref.dot(t)).normalized()
        else:
            nn = (prev_n - t * prev_n.dot(t))
            if nn.length < 1e-6:
                ref = Vector((0.0, 0.0, 1.0)) if abs(t.z) < 0.9 else Vector((1.0, 0.0, 0.0))
                nn = ref - t * ref.dot(t)
            nn.normalize()
        bb = t.cross(nn).normalized()
        out.append((t, nn, bb))
        prev_n = nn
    return out


def tube(bm, pts, radii, seg=10, cap=True):
    """tapered tube along pts with per-point radii."""
    pts = [Vector(p) for p in pts]
    fr = _frames(pts)
    rings = []
    for p, r, (t, n, b) in zip(pts, radii, fr):
        ring = []
        for k in range(seg):
            a = 2.0 * math.pi * k / seg
            ring.append(bm.verts.new(p + n * (math.cos(a) * r) + b * (math.sin(a) * r)))
        rings.append(ring)
    for i in range(len(rings) - 1):
        a, c = rings[i], rings[i + 1]
        for k in range(seg):
            k1 = (k + 1) % seg
            bm.faces.new((a[k], a[k1], c[k1], c[k]))
    if cap:
        bm.faces.new(tuple(reversed(rings[0])))
        bm.faces.new(tuple(rings[-1]))


def long_bone(bm, p0, p1, r_shaft, knob=1.9, bow=0.0, seg=10, n=10):
    """a classic cartoon-readable long bone: bowed shaft + double-lobed knobs on both ends."""
    p0, p1 = Vector(p0), Vector(p1)
    d = p1 - p0
    L = d.length
    ax = d.normalized()
    side = ax.cross(Vector((0.0, 0.0, 1.0)))
    if side.length < 1e-4:
        side = Vector((0.0, 1.0, 0.0))
    side.normalize()
    up = side.cross(ax).normalized()
    pts = []
    for i in range(n):
        t = i / (n - 1)
        pts.append(p0 + d * t + up * (bow * math.sin(math.pi * t)))
    radii = [r_shaft * (0.78 + 0.22 * math.sin(math.pi * i / (n - 1))) for i in range(n)]
    tube(bm, pts, radii, seg=seg)
    # knobs: two lobes at each end, perpendicular to the shaft
    for e, p in ((0, pts[0]), (1, pts[-1])):
        dirn = -1.0 if e == 0 else 1.0
        for s in (-1.0, 1.0):
            c = p + side * (s * r_shaft * knob * 0.62) + ax * (dirn * r_shaft * 1.05)
            ellipsoid(bm, c, (r_shaft * knob * 0.95, r_shaft * knob * 0.72, r_shaft * knob * 0.72),
                      rot=ax.to_track_quat('X', 'Z'), seg=10, rings=7)


# ---------------------------------------------------------------------------------------------------------------
# specimens
# ---------------------------------------------------------------------------------------------------------------
def build_skull(target_max=0.24):
    bm = bmesh.new()
    # cranium + forehead
    ellipsoid(bm, (0.00, 0.0, 0.070), (0.062, 0.058, 0.052))
    ellipsoid(bm, (-0.020, 0.0, 0.086), (0.040, 0.044, 0.032))
    # snout (tapering forward-down)
    rot = Matrix.Rotation(math.radians(-10.0), 4, 'Y').to_quaternion()
    ellipsoid(bm, (0.078, 0.0, 0.050), (0.072, 0.032, 0.034), rot=rot)
    ellipsoid(bm, (0.130, 0.0, 0.034), (0.036, 0.022, 0.020), rot=rot, seg=12, rings=8)
    # premaxilla / upper incisor ridge
    ellipsoid(bm, (0.150, 0.0, 0.020), (0.020, 0.017, 0.011), seg=10, rings=6)
    # cheek arches (zygomatic) + brow ridges around the eye sockets
    for s in (-1.0, 1.0):
        ellipsoid(bm, (0.058, s * 0.047, 0.058), (0.044, 0.012, 0.015),
                  rot=Matrix.Rotation(math.radians(s * -14.0), 4, 'Z').to_quaternion())
        ellipsoid(bm, (0.086, s * 0.040, 0.086), (0.019, 0.013, 0.016), seg=10, rings=7)
        # horn: thick at the base behind the brow, sweeping out / up / back
        hp, hr = [], []
        for i in range(13):
            t = i / 12.0
            x = 0.020 - 0.115 * (t ** 1.9)
            y = s * (0.038 + 0.108 * math.sin(t * 1.45))
            z = 0.104 + 0.095 * math.sin(t * 1.72) - 0.020 * (t ** 2.0)
            hp.append((x, y, z))
            hr.append(0.0165 * ((1.0 - t) ** 0.85) + 0.0022)
        tube(bm, hp, hr, seg=12)
    # nasal ridge
    tube(bm, [(0.035, 0.0, 0.103), (0.080, 0.0, 0.088), (0.125, 0.0, 0.060)], [0.010, 0.009, 0.006], seg=8)
    return finalize(bm, target_max)


def build_ribcage(target_max=0.36):
    bm = bmesh.new()
    # arched spine
    sp, sr = [], []
    for i in range(17):
        t = i / 16.0
        x = -0.17 + 0.34 * t
        z = 0.152 - 0.016 * ((x / 0.17) ** 2)
        sp.append((x, 0.004 * math.sin(t * 6.0), z))
        sr.append(0.0125 * (1.0 - 0.30 * abs(2.0 * t - 1.0) ** 2))
    tube(bm, sp, sr, seg=12)
    # vertebrae crest bumps along the spine
    for i in range(1, 16, 2):
        p = sp[i]
        ellipsoid(bm, (p[0], p[1], p[2] + 0.011), (0.010, 0.008, 0.010), seg=8, rings=6)
    # 6 pairs of ribs: arc from spine out and down to the sand (z clamp at 0.005)
    rib_defs = [(-0.118, 0.055), (-0.078, 0.074), (-0.036, 0.088), (0.008, 0.092), (0.050, 0.084), (0.090, 0.068)]
    for ri, (xi, a) in enumerate(rib_defs):
        z_top = 0.152 - 0.016 * ((xi / 0.17) ** 2) - 0.004
        for s in (-1.0, 1.0):
            pts, radii = [], []
            steps = 11
            phimax = 2.12
            for k in range(steps):
                tt = k / (steps - 1)
                phi = 0.10 + (phimax - 0.10) * tt
                yy = s * a * math.sin(phi)
                zz = z_top - (z_top - 0.006) * ((1.0 - math.cos(phi)) / (1.0 - math.cos(phimax)))
                xx = xi - 0.016 * tt + 0.006 * math.sin(phi) * (1.0 if ri < 3 else -0.4)
                pts.append((xx, yy, max(zz, 0.0045)))
                radii.append(0.0078 * (1.0 - 0.42 * tt) + 0.0022)
            tube(bm, pts, radii, seg=9)
    # shoulder blades (scapulae) at the front, pelvis plates at the rear
    for s in (-1.0, 1.0):
        ellipsoid(bm, (-0.140, s * 0.052, 0.105), (0.030, 0.011, 0.050),
                  rot=Matrix.Rotation(math.radians(s * 24.0), 4, 'X').to_quaternion(), seg=12, rings=8)
        ellipsoid(bm, (0.146, s * 0.038, 0.090), (0.032, 0.013, 0.036),
                  rot=Matrix.Rotation(math.radians(s * -20.0), 4, 'X').to_quaternion(), seg=12, rings=8)
    return finalize(bm, target_max)


def build_pile(target_max=0.30):
    bm = bmesh.new()
    rng = random.Random(4701)
    # 5 long bones criss-crossing each other (two of them resting on top of the heap)
    bones = [
        # (x, y, z, yaw_deg, length, shaft_r, bow, tilt_deg)
        (-0.020, 0.020, 0.013, 24.0, 0.215, 0.0105, 0.010, 0.0),
        (0.030, -0.030, 0.012, -38.0, 0.190, 0.0095, -0.008, 0.0),
        (-0.035, -0.045, 0.012, 68.0, 0.165, 0.0085, 0.007, 0.0),
        (0.015, 0.004, 0.031, -8.0, 0.180, 0.0095, 0.006, 4.0),
        (-0.050, 0.038, 0.030, 104.0, 0.140, 0.0078, 0.005, -5.0),
    ]
    for (x, y, z, yaw, L, r, bow, tilt) in bones:
        a = math.radians(yaw)
        ax = Vector((math.cos(a), math.sin(a), math.radians(tilt) * 0.5))
        ax.normalize()
        c = Vector((x, y, z + r * 0.9))
        long_bone(bm, c - ax * (L * 0.5), c + ax * (L * 0.5), r, knob=1.75, bow=bow)
    # 4 vertebrae in a short curled chain (on the ground, right side)
    vy = -0.070
    vx = 0.070
    for i in range(4):
        ang = math.radians(-30.0 - i * 26.0)
        cx = vx + math.cos(ang) * (0.030 * i)
        cy = vy + math.sin(ang) * (0.030 * i)
        ellipsoid(bm, (cx, cy, 0.015), (0.016, 0.014, 0.013),
                  rot=Matrix.Rotation(ang, 4, 'Z').to_quaternion(), seg=12, rings=8)
        # transverse process
        ellipsoid(bm, (cx, cy, 0.028), (0.006, 0.005, 0.013), seg=8, rings=6)
    # partial lower jaw: tapered arc on the left
    jp, jr = [], []
    for i in range(11):
        t = i / 10.0
        ang = math.radians(20.0 + 95.0 * t)
        jp.append((-0.075 + 0.085 * math.cos(ang) - 0.030 * t, 0.085 * math.sin(ang) - 0.070, 0.013 + 0.006 * math.sin(t * 3.14)))
        jr.append(0.0068 * (1.0 - 0.45 * t) + 0.0028)
    tube(bm, jp, jr, seg=8)
    # small chip fragments
    for _ in range(5):
        cx = rng.uniform(-0.11, 0.11)
        cy = rng.uniform(-0.10, 0.10)
        ellipsoid(bm, (cx, cy, 0.006), (rng.uniform(0.009, 0.016), rng.uniform(0.006, 0.011), rng.uniform(0.004, 0.007)),
                  rot=Matrix.Rotation(rng.uniform(-0.9, 0.9), 4, 'Z').to_quaternion(), seg=8, rings=6)
    return finalize(bm, target_max)


# ---------------------------------------------------------------------------------------------------------------
# finalize: normals -> UV -> size -> bottom-centre pivot -> mesh object
# ---------------------------------------------------------------------------------------------------------------
def finalize(bm, target_max):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new('tmp')
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new('tmp', me)
    bpy.context.scene.collection.objects.link(ob)

    # uniform scale so the largest horizontal dimension == target_max, then bottom-centre pivot
    xs = [v.co.x for v in me.vertices]
    ys = [v.co.y for v in me.vertices]
    zs = [v.co.z for v in me.vertices]
    dims = (max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs))
    s = target_max / max(dims[0], dims[1])
    me.transform(Matrix.Scale(s, 4))

    # Smart UV project (needs object active in EDIT mode)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    uv_ok = False
    try:
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        try:
            bpy.ops.uv.smart_project(angle_limit=1.15, island_margin=0.018, area_weight=0.0, correct_aspect=True)
        except TypeError:
            bpy.ops.uv.smart_project(island_margin=0.018)
        bpy.ops.object.mode_set(mode='OBJECT')
        uv_ok = bool(me.uv_layers)
    except Exception as ex:
        print('BONE smart_project failed (%s), falling back to box UV' % ex)
        try:
            bpy.ops.object.mode_set(mode='OBJECT')
        except Exception:
            pass

    if not uv_ok:
        # fallback: box projection by dominant face-normal axis into a 0.02..0.98 atlas cell per axis
        uvl = me.uv_layers.new(name='UVMap')
        mn = Vector((min(v.co.x for v in me.vertices), min(v.co.y for v in me.vertices), min(v.co.z for v in me.vertices)))
        mx = Vector((max(v.co.x for v in me.vertices), max(v.co.y for v in me.vertices), max(v.co.z for v in me.vertices)))
        for poly in me.polygons:
            n = poly.normal
            ax = max(range(3), key=lambda i: abs(n[i]))
            i0, i1 = [(1, 2), (0, 2), (0, 1)][ax]
            for li in poly.loop_indices:
                co = me.vertices[me.loops[li].vertex_index].co
                u = (co[i0] - mn[i0]) / max(1e-6, mx[i0] - mn[i0])
                v = (co[i1] - mn[i1]) / max(1e-6, mx[i1] - mn[i1])
                uvl.data[li].uv = (0.02 + 0.48 * u if ax < 2 else 0.52 + 0.46 * u, 0.02 + 0.48 * v if ax != 1 else 0.52 + 0.46 * v)

    # bottom-centre pivot after UV
    xs = [v.co.x for v in me.vertices]
    ys = [v.co.y for v in me.vertices]
    zs = [v.co.z for v in me.vertices]
    cx = 0.5 * (min(xs) + max(xs))
    cy = 0.5 * (min(ys) + max(ys))
    me.transform(Matrix.Translation((-cx, -cy, -min(zs))))
    me.update()
    for p in me.polygons:
        p.use_smooth = True
    return ob


def export(name, ob):
    ob.name = name
    ob.data.name = name
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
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
    xs = [v.co.x for v in ob.data.vertices]
    ys = [v.co.y for v in ob.data.vertices]
    zs = [v.co.z for v in ob.data.vertices]
    dims = [round(max(xs) - min(xs), 4), round(max(ys) - min(ys), 4), round(max(zs) - min(zs), 4)]
    tris = sum(len(p.vertices) - 2 for p in ob.data.polygons)
    uv = bool(ob.data.uv_layers)
    print('BONE %-16s tris=%5d dims_m=(%.3f,%.3f,%.3f) uv=%s fbx_kb=%d' % (
        name, tris, dims[0], dims[1], dims[2], uv, os.path.getsize(fp) // 1024))
    return {'mesh': name, 'tris': tris, 'dims_m': dims, 'uv': uv, 'fbx': fp}


# ---------------------------------------------------------------------------------------------------------------
# preview montage (Cycles CPU, clay ivory) — sanity check before the UE import
# ---------------------------------------------------------------------------------------------------------------
def render_preview(paths):
    try:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        for i, fp in enumerate(paths):
            bpy.ops.import_scene.fbx(filepath=fp)
            ob = bpy.context.selected_objects[0]
            # display at ~3.6x authored (mid of the in-game 2.6..5x scale range)
            ob.scale = (3.6, 3.6, 3.6)
            ob.location = ((i - 1) * 1.05, 0.0, 0.0)
        # sand plane
        bpy.ops.mesh.primitive_plane_add(size=12.0, location=(0.0, 0.0, 0.0))
        sand = bpy.context.object
        m = bpy.data.materials.new('sand')
        m.use_nodes = True
        bsdf = m.node_tree.nodes.get('Principled BSDF')
        bsdf.inputs['Base Color'].default_value = (0.63, 0.47, 0.29, 1.0)
        bsdf.inputs['Roughness'].default_value = 0.92
        sand.data.materials.append(m)
        # sun
        bpy.ops.object.light_add(type='SUN', location=(2.0, -2.0, 4.0), rotation=(math.radians(52.0), 0.0, math.radians(35.0)))
        sun = bpy.context.object
        sun.data.energy = 4.2
        sun.data.angle = math.radians(2.0)
        # camera
        bpy.ops.object.camera_add(location=(0.0, -3.55, 1.55), rotation=(math.radians(66.0), 0.0, 0.0))
        cam = bpy.context.object
        cam.data.lens = 32.0
        sc = bpy.context.scene
        sc.camera = cam
        sc.render.engine = 'CYCLES'
        sc.cycles.device = 'CPU'
        sc.cycles.samples = 40
        sc.render.resolution_x = 960
        sc.render.resolution_y = 540
        sc.render.resolution_percentage = 100
        sc.world = bpy.data.worlds.new('w')
        sc.world.use_nodes = True
        sc.world.node_tree.nodes['Background'].inputs[0].default_value = (0.55, 0.68, 0.88, 1.0)
        sc.world.node_tree.nodes['Background'].inputs[1].default_value = 0.55
        sc.render.filepath = PREVIEW
        sc.render.image_settings.file_format = 'PNG'
        bpy.ops.render.render(write_still=True)
        print('BONE preview written', PREVIEW)
    except Exception as ex:
        import traceback
        print('BONE preview failed: %s\n%s' % (ex, traceback.format_exc()))


def main():
    t0 = time.time()
    out = []
    builders = [('SM_FH_BoneSkull', build_skull), ('SM_FH_BoneRibcage', build_ribcage), ('SM_FH_BonePile', build_pile)]
    for name, fn in builders:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        try:
            ob = fn()
            out.append(export(name, ob))
        except Exception as ex:
            import traceback
            print('BONE FAIL %s: %s\n%s' % (name, ex, traceback.format_exc()))
    json.dump(out, open(REPORT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    render_preview([r['fbx'] for r in out])
    print('BONE DONE %d meshes in %.1fs' % (len(out), time.time() - t0))


if __name__ == '__main__':
    main()