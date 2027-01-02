"""P98: procedurally build desert oasis aquatic plant meshes and export FBX for UE import.

Outputs to .tmp/p98_assets:
  SM_FH_Reed01.fbx        cattail / reed clump (~1.4-1.9 m tall, rooted at z=0)
  SM_FH_LilyPad01.fbx     floating lily pad cluster + two small flowers
  SM_FH_DuckweedMat01.fbx floating algae / duckweed mat patch (~1.8 x 1.2 m)

Vertex colors (linear, exported as Color_0) carry the plant palette; UE material M_AquaticPlant
multiplies VertexColor directly, so no textures are needed for these low-poly meshes.

Run: D:\\Blender\\blender.exe -b -P Tools\\gen_pond_plants.py
"""
import math
import os
import random

import bpy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, '.tmp', 'p98_assets')


def srgb_hex(r, g, b):
    return (r, g, b, 1.0)


class MeshBuilder:
    def __init__(self):
        self.verts = []
        self.faces = []
        self.cols = []  # per-loop color (parallel to face loops)

    def add_face(self, idxs, cols):
        # idxs: list of vertex indices; cols: list of colors (same length) or single color
        self.faces.append(list(idxs))
        if len(cols) == 1 and len(idxs) > 1:
            cols = cols * len(idxs)
        self.cols.extend(cols[:len(idxs)])

    def add_quad(self, a, b, c, d, ca, cb, cc, cd):
        self.add_face([a, b, c, d], [ca, cb, cc, cd])

    def vertex(self, xyz):
        self.verts.append(xyz)
        return len(self.verts) - 1


def make_object(name, mb, mat):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(mb.verts, [], mb.faces)
    mesh.update()
    # color attribute per corner (FLOAT_COLOR, linear)
    attr = mesh.color_attributes.new(name='Col', type='FLOAT_COLOR', domain='CORNER')
    li = 0
    for poly in mesh.polygons:
        for k in range(poly.loop_total):
            c = mb.cols[li]
            attr.data[li].color = (c[0], c[1], c[2], 1.0)
            li += 1
    for poly in mesh.polygons:
        poly.use_smooth = True
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    return obj


def export_fbx(obj, name):
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    path = os.path.join(OUT, name + '.fbx')
    kwargs = dict(
        filepath=path,
        use_selection=True,
        apply_scale_options='FBX_SCALE_ALL',
        axis_forward='-Y',
        axis_up='Z',
        object_types={'MESH'},
        mesh_smooth_type='FACE',
        use_mesh_modifiers=True,
        add_leaf_bones=False,
        bake_anim=False,
        path_mode='AUTO',
    )
    try:
        bpy.ops.export_scene.fbx(colors_type='LINEAR', **kwargs)
    except TypeError:
        bpy.ops.export_scene.fbx(**kwargs)
    print('WROTE', path, len(obj.data.vertices), 'verts', len(obj.data.polygons), 'polys')


def lerp3(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


def add_blade(mb, rng, base, yaw, height, width, lean, dry):
    """Tapered curved blade strip, 5 segments."""
    dx, dy = math.cos(yaw), math.sin(yaw)
    rx, ry = -dy, dx
    c0 = (0.030, 0.055, 0.016) if not dry else (0.085, 0.070, 0.030)
    c1 = (0.075, 0.115, 0.030) if not dry else (0.160, 0.125, 0.055)
    c2 = (0.150, 0.170, 0.055) if not dry else (0.230, 0.180, 0.085)
    c2 = (c2[0] * rng.uniform(0.85, 1.12), c2[1] * rng.uniform(0.88, 1.10), c2[2] * rng.uniform(0.85, 1.1))
    segs = 5
    prev_l = prev_r = None
    prev_cl = prev_cr = None
    for s in range(segs + 1):
        t = s / float(segs)
        # curve: bends more toward the tip
        off = lean * (t ** 1.75)
        cx = base[0] + dx * off
        cy = base[1] + dy * off
        cz = base[2] + height * t
        w = width * (1.0 - 0.92 * (t ** 0.85)) * 0.5
        if s == segs:
            w = 0.0025
        # slight twist toward tip
        tw = yaw + 0.4 * t * (1 if rng.random() < 0.5 else -1)
        srx, sry = -math.sin(tw), math.cos(tw)
        li = mb.vertex((cx + srx * w, cy + sry * w, cz))
        ri = mb.vertex((cx - srx * w, cy - sry * w, cz))
        col = lerp3(c0, c1, t / 0.55) if t < 0.55 else lerp3(c1, c2, (t - 0.55) / 0.45)
        if s == segs:
            col = c2
        if prev_l is not None:
            mb.add_quad(prev_l, li, ri, prev_r, prev_cl, col, col, prev_cr)
        prev_l, prev_r, prev_cl, prev_cr = li, ri, col, col


def add_cyl(mb, rng, bx, by, z0, z1, r0, r1, sides, col_bot, col_top, lean_x=0.0, lean_y=0.0, cap_top=True):
    rings = []
    for s in (0, 1):
        t = float(s)
        z = z0 + (z1 - z0) * t
        cx = bx + lean_x * t
        cy = by + lean_y * t
        r = r0 + (r1 - r0) * t
        ring = []
        for i in range(sides):
            a = 2.0 * math.pi * i / sides
            ring.append(mb.vertex((cx + math.cos(a) * r, cy + math.sin(a) * r, z)))
        rings.append(ring)
    for i in range(sides):
        j = (i + 1) % sides
        mb.add_quad(rings[0][i], rings[0][j], rings[1][j], rings[1][i], col_bot, col_bot, col_top, col_top)
    if cap_top:
        for i in range(1, sides - 1):
            mb.add_face([rings[1][0], rings[1][i], rings[1][i + 1]], [col_top] * 3)


def build_reed():
    rng = random.Random(9811)
    mb = MeshBuilder()
    # blades
    n_blades = rng.randint(11, 14)
    for i in range(n_blades):
        ang = rng.random() * math.tau
        rad = rng.uniform(0.01, 0.15)
        base = (math.cos(ang) * rad, math.sin(ang) * rad, -0.05)
        yaw = rng.random() * math.tau
        height = rng.uniform(0.95, 1.85)
        width = rng.uniform(0.030, 0.050)
        lean = rng.uniform(0.10, 0.42)
        dry = rng.random() < 0.22
        add_blade(mb, rng, base, yaw, height, width, lean, dry)
    # cattail stalks + seed heads
    n_stalks = rng.randint(4, 6)
    for i in range(n_stalks):
        ang = rng.random() * math.tau
        rad = rng.uniform(0.0, 0.10)
        bx, by = math.cos(ang) * rad, math.sin(ang) * rad
        h = rng.uniform(1.35, 1.95)
        lx = rng.uniform(-0.10, 0.10)
        ly = rng.uniform(-0.10, 0.10)
        stalk_col = (0.095, 0.125, 0.040)
        add_cyl(mb, rng, bx, by, -0.04, h, 0.007, 0.004, 5, (0.045, 0.065, 0.022), stalk_col, lx, ly, cap_top=False)
        # seed head (brown velvet sausage) at 0.72..0.86 of height
        hz0 = h * rng.uniform(0.70, 0.76)
        hz1 = hz0 + rng.uniform(0.15, 0.22)
        hx = bx + lx * (hz0 / h)
        hy = by + ly * (hz0 / h)
        head_r = rng.uniform(0.026, 0.036)
        add_cyl(mb, rng, hx, hy, hz0, hz1, head_r * 0.82, head_r, 7,
                (0.070, 0.032, 0.012), (0.135, 0.062, 0.022), lx * 0.10, ly * 0.10, cap_top=True)
        # thin spike above head
        sx, sy = bx + lx, by + ly
        add_cyl(mb, rng, sx, sy, hz1 - 0.005, h, 0.0045, 0.0015, 4,
                (0.145, 0.110, 0.050), (0.210, 0.170, 0.085), 0, 0, cap_top=True)
    return mb


def build_lily():
    rng = random.Random(9822)
    mb = MeshBuilder()
    pads = []
    for i in range(10):
        ang = rng.random() * math.tau
        rad = rng.uniform(0.0, 0.58) ** 0.9
        cx, cy = math.cos(ang) * rad, math.sin(ang) * rad
        pr = rng.uniform(0.085, 0.26)
        # avoid heavy overlap
        if any((cx - ox) ** 2 + (cy - oy) ** 2 < (0.55 * (pr + orr)) ** 2 for ox, oy, orr in pads):
            continue
        pads.append((cx, cy, pr))
        seg = 16
        notch = rng.uniform(0.16, 0.34)
        a0 = rng.random() * math.tau
        c_dark = (0.030, 0.090, 0.022)
        c_light = (0.085, 0.180, 0.045)
        c_edge = (0.130, 0.200, 0.055)
        if rng.random() < 0.22:
            c_light = (0.160, 0.190, 0.050)
            c_edge = (0.230, 0.215, 0.070)
        jit = [rng.uniform(0.84, 1.10) for _ in range(seg)]
        center = mb.vertex((cx, cy, 0.014))
        ring = []
        for k in range(seg):
            t = k / float(seg - 1)
            a = a0 + notch * 0.5 + t * (math.tau - notch)
            rr = pr * jit[k]
            z = 0.004 + 0.004 * math.sin(t * math.pi)
            ring.append(mb.vertex((cx + math.cos(a) * rr, cy + math.sin(a) * rr, z)))
        for k in range(seg - 1):
            mb.add_face([center, ring[k], ring[k + 1]], [c_dark, c_light, c_edge])
    # two small lotus-like flowers
    for f in range(2):
        if not pads:
            break
        cx, cy, pr = pads[f]
        fx, fy = cx + pr * 0.20, cy - pr * 0.10
        base_z = 0.020
        for pet in range(6):
            a = pet * math.tau / 6.0 + rng.uniform(-0.15, 0.15)
            c0 = (0.50, 0.40, 0.16)
            c1 = (0.68, 0.60, 0.32)
            r0, r1 = 0.015, 0.075
            w = 0.025
            px, py = math.cos(a), math.sin(a)
            qx, qy = -py, px
            v0 = mb.vertex((fx + px * r0 - qx * w * 0.4, fy + py * r0 - qy * w * 0.4, base_z))
            v1 = mb.vertex((fx + px * r0 + qx * w * 0.4, fy + py * r0 + qy * w * 0.4, base_z))
            v2 = mb.vertex((fx + px * r1 + qx * w * 0.7, fy + py * r1 + qy * w * 0.7, base_z + 0.045))
            v3 = mb.vertex((fx + px * r1 - qx * w * 0.7, fy + py * r1 - qy * w * 0.7, base_z + 0.045))
            mb.add_quad(v0, v1, v2, v3, c0, c0, c1, c1)
        # center pod
        add_cyl(mb, rng, fx, fy, base_z, base_z + 0.020, 0.018, 0.014, 6,
                (0.48, 0.34, 0.06), (0.62, 0.45, 0.10), cap_top=True)
    return mb


def build_duckweed():
    rng = random.Random(9833)
    mb = MeshBuilder()
    palette = [
        (0.024, 0.045, 0.012),
        (0.040, 0.075, 0.018),
        (0.065, 0.115, 0.028),
        (0.110, 0.165, 0.040),
        (0.165, 0.185, 0.050),
    ]
    # 8 overlapping organic blobs inside a 1.8 x 1.2 m ellipse
    for b in range(8):
        ang = rng.random() * math.tau
        rad = rng.uniform(0.0, 0.50)
        bx = math.cos(ang) * rad * 0.95
        by = math.sin(ang) * rad * 0.60
        rx = rng.uniform(0.24, 0.48)
        ry = rng.uniform(0.16, 0.32)
        yaw = rng.random() * math.tau
        cyaw, syaw = math.cos(yaw), math.sin(yaw)
        seg = 12
        c_base = palette[rng.randrange(0, 3)]
        c_hi = palette[rng.randrange(2, len(palette))]
        z = 0.008 + rng.uniform(0.0, 0.004)
        center = mb.vertex((bx, by, z + 0.004))
        ring = []
        for k in range(seg):
            a = k * math.tau / seg
            jr = rng.uniform(0.72, 1.12)
            lx, ly = math.cos(a) * rx * jr, math.sin(a) * ry * jr
            px = bx + lx * cyaw - ly * syaw
            py = by + lx * syaw + ly * cyaw
            ring.append(mb.vertex((px, py, z + rng.uniform(-0.002, 0.002))))
        c_center = lerp3(c_base, c_hi, rng.uniform(0.25, 0.65))
        for k in range(seg):
            j = (k + 1) % seg
            ck = lerp3(c_base, c_hi, rng.uniform(0.2, 0.9))
            cj = lerp3(c_base, c_hi, rng.uniform(0.2, 0.9))
            mb.add_face([center, ring[k], ring[j]], [c_center, ck, cj])
    return mb


def main():
    os.makedirs(OUT, exist_ok=True)
    for label, builder in (('SM_FH_Reed01', build_reed), ('SM_FH_LilyPad01', build_lily), ('SM_FH_DuckweedMat01', build_duckweed)):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        mat = bpy.data.materials.new('M_AquaticPlant')
        mat.use_nodes = True
        bsdf = mat.node_tree.nodes.get('Principled BSDF')
        if bsdf:
            bsdf.inputs['Base Color'].default_value = (0.09, 0.15, 0.04, 1.0)
            bsdf.inputs['Roughness'].default_value = 0.45
        mb = builder()
        obj = make_object(label, mb, mat)
        # apply object transform; mesh data is already in world-space metres
        export_fbx(obj, label)


if __name__ == '__main__':
    main()
