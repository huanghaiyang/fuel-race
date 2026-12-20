"""FUEL: AFTERBURN - Sinai desert rally prop builder (gantries, grandstands, boards, city...).
All props sit on z=0, +X forward. Sign panels use 'sign*' material slots which get
planar UVs in fr_lib.Builder.finalize() and are bound to real textures in UE (M_Sign).
Run: blender.exe --background --python build_sinai.py
"""
import bpy, bmesh, math, os, sys, random
from mathutils import Vector, Matrix, Euler, noise

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'ArtSource', 'Blender'))
from fr_lib import (Builder, get_mat, clear_scene, export_fbx, save_blend, studio_render, TAU)

MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
TEX_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
RENDER_DIR = os.path.join(ROOT, 'ArtSource', 'Renders')

SIGN_TEX = {
    'signbanner': 'T_Sinai_Banner_SS7.png',
    'signboard': 'T_Sinai_Board_SS7.png',
    'signsponsor0': 'T_Sinai_Sponsor_0.png',
    'signsponsor1': 'T_Sinai_Sponsor_1.png',
    'signsponsor2': 'T_Sinai_Sponsor_2.png',
    'signsponsor3': 'T_Sinai_Sponsor_3.png',
    'signsponsor4': 'T_Sinai_Sponsor_4.png',
    'signsponsor5': 'T_Sinai_Sponsor_5.png',
    'signcrowd': 'T_Sinai_Crowd.png',
    'signcheck': 'T_Sinai_CheckFlag.png',
    'signstripe': 'T_Sinai_Barrier.png',
    'signflag': 'T_Sinai_Flag.png',
}


def init_sign_mats():
    for slot, png in SIGN_TEX.items():
        if slot in bpy.data.materials:
            continue
        m = bpy.data.materials.new(slot)
        m.use_nodes = True
        nt = m.node_tree
        b = nt.nodes.get('Principled BSDF')
        path = os.path.join(TEX_DIR, png)
        tex = nt.nodes.new('ShaderNodeTexImage')
        try:
            tex.image = bpy.data.images.load(path)
            nt.links.new(tex.outputs['Color'], b.inputs['Base Color'])
            nt.links.new(tex.outputs['Color'], b.inputs['Emission Color'])
            b.inputs['Emission Strength'].default_value = 0.35
        except Exception as e:
            print('sign tex load failed', slot, e)
        b.inputs['Roughness'].default_value = 0.55
        m.diffuse_color = (0.9, 0.9, 0.9, 1)


def P(x, y, z):
    return Vector((x, y, z))


# ---------------------------------------------------------------------------
#  Lattice helpers
# ---------------------------------------------------------------------------
def lattice_tower(B, cx, cy, hw, z0, z1, chord_r=0.085, brace_r=0.045, step=1.05, mat='Metal'):
    corners = [(-hw, -hw), (hw, -hw), (hw, hw), (-hw, hw)]
    for (ox, oy) in corners:
        B.tube([(cx + ox, cy + oy, z0), (cx + ox, cy + oy, z1)], chord_r, mat, sides=8, smooth=True)
    n = max(1, int(round((z1 - z0) / step)))
    dz = (z1 - z0) / n
    for k in range(n + 1):
        z = z0 + k * dz
        for i in range(4):
            a = corners[i]; b = corners[(i + 1) % 4]
            B.tube([(cx + a[0], cy + a[1], z), (cx + b[0], cy + b[1], z)], brace_r, mat, sides=6)
        if k < n:
            z2 = z + dz
            for i in range(4):
                a = corners[i]; b = corners[(i + 1) % 4]
                if (i + k) % 2 == 0:
                    B.tube([(cx + a[0], cy + a[1], z), (cx + b[0], cy + b[1], z2)], brace_r, mat, sides=6)
                else:
                    B.tube([(cx + b[0], cy + b[1], z), (cx + a[0], cy + a[1], z2)], brace_r, mat, sides=6)


def box_truss(B, x0, x1, z0, z1, y0, y1, chord_r=0.08, brace_r=0.045, step=1.15, mat='Metal'):
    for x in (x0, x1):
        for z in (z0, z1):
            B.tube([(x, y0, z), (x, y1, z)], chord_r, mat, sides=8, smooth=True)
    n = max(1, int(round((y1 - y0) / step)))
    dy = (y1 - y0) / n
    for k in range(n + 1):
        y = y0 + k * dy
        for x in (x0, x1):
            B.tube([(x, y, z0), (x, y, z1)], brace_r, mat, sides=6)
        B.tube([(x0, y, z0), (x1, y, z0)], brace_r, mat, sides=6)
        B.tube([(x0, y, z1), (x1, y, z1)], brace_r, mat, sides=6)
        if k < n:
            y2 = y + dy
            for x, flip in ((x0, (k % 2) == 0), (x1, (k % 2) == 1)):
                if flip:
                    B.tube([(x, y, z0), (x, y2, z1)], brace_r, mat, sides=6)
                else:
                    B.tube([(x, y, z1), (x, y2, z0)], brace_r, mat, sides=6)


# ---------------------------------------------------------------------------
#  GANTRIES
# ---------------------------------------------------------------------------
def build_gantry(name, half=8.5, zb=8.0, truss_d=1.6, banner_w=14.4, banner_h=3.6, tower_hw=0.42,
                 plinth=1.9, big=False, flags=False, sponsor_base=0):
    B = Builder(name)
    zc = zb + truss_d * 0.5
    tower_top = zc + banner_h * 0.5 + 0.55
    chord_r, brace_r = (0.11, 0.058) if big else (0.085, 0.045)

    for s in (-1, 1):
        y = s * half
        # foundation
        B.box(center=(0, y, 0.45), size=(plinth, plinth, 0.90), mat='Concrete', bevel=0.10, segs=2)
        B.box(center=(0, y, 0.98), size=(tower_hw * 2 + 0.5, tower_hw * 2 + 0.5, 0.20), mat='Metal', bevel=0.04)
        lattice_tower(B, 0, y, tower_hw, 1.05, tower_top, chord_r, brace_r, 1.05 if not big else 1.25)
        B.box(center=(0, y, tower_top + 0.10), size=(tower_hw * 2 + 0.42, tower_hw * 2 + 0.42, 0.22), mat='Metal', bevel=0.04)
        # sponsor boards on the tower (front + back faces)
        for face in (-1, 1):
            idx = (sponsor_base + (0 if s < 0 else 2) + (0 if face < 0 else 1)) % 6
            B.box(center=(face * (tower_hw + 0.17), y, 3.15), size=(0.10, 2.45, 1.22), mat='signsponsor%d' % idx)
            B.box(center=(face * (tower_hw + 0.13), y, 3.15), size=(0.06, 2.6, 1.36), mat='Metal')
        # safety hazard wrap at tower foot
        B.box(center=(0, y, 1.55), size=(tower_hw * 2 + 0.28, tower_hw * 2 + 0.28, 0.5), mat='signstripe')
        # top flag pole + rally flag
        pole_h = 2.1 if big else 1.7
        B.tube([(0, y, tower_top + 0.2), (0, y, tower_top + 0.2 + pole_h)], 0.045, 'Metal', sides=8)
        B.sphere((0, y, tower_top + 0.2 + pole_h + 0.05), 0.09, 'Yellow', subdiv=1)
        fw = 1.7 if big else 1.5
        fh = 1.05 if big else 0.95
        B.box(center=(0, y + s * (fw * 0.5 + 0.06), tower_top + 0.2 + pole_h - fh * 0.5 - 0.05), size=(0.05, fw, fh), mat='signflag')

    # top box truss
    ty = half + tower_hw + 0.35
    box_truss(B, -truss_d * 0.5 + 0.12, truss_d * 0.5 - 0.12, zb, zb + truss_d, -ty, ty, chord_r, brace_r, 1.2 if not big else 1.35)

    # banner panel (double faced) + frame rails, hung on the FRONT face of the truss so the truss chords and
    # braces never cut across the lettering seen by the approaching cars
    bx = -(truss_d * 0.5 + 0.12)
    B.box(center=(bx, 0, zc), size=(0.14, banner_w, banner_h), mat='signbanner')
    for dz in (-1, 1):
        B.box(center=(bx, 0, zc + dz * (banner_h * 0.5 + 0.05)), size=(0.28, banner_w + 0.40, 0.20), mat='Metal', bevel=0.04)
        B.box(center=(bx - 0.09, 0, zc + dz * (banner_h * 0.5 - 0.16)), size=(0.06, banner_w - 0.3, 0.08), mat='Light')
    for sy in (-1, 1):
        B.box(center=(bx, sy * (banner_w * 0.5 + 0.10), zc), size=(0.28, 0.22, banner_h + 0.30), mat='Metal', bevel=0.04)
        # clamp brackets tying the banner frame back to the truss chords
        for dz in (-1, 1):
            B.box(center=(bx * 0.5, sy * (banner_w * 0.5 + 0.02), zc + dz * (banner_h * 0.5 + 0.05)), size=(abs(bx) + 0.2, 0.16, 0.16), mat='Metal', bevel=0.03)
    # hangers from banner to truss
    for hy in (-banner_w * 0.38, -banner_w * 0.12, banner_w * 0.12, banner_w * 0.38):
        for x in (bx - 0.32, bx + 0.32):
            B.tube([(x, hy, zc + banner_h * 0.5), (x * 0.55, hy, zb + truss_d)], 0.035, 'Cable', sides=6)
    # timing light bar under the banner
    lb_z = zc - banner_h * 0.5 - 0.30
    B.box(center=(bx, 0, lb_z), size=(0.50, 2.9, 0.42), mat='Metal', bevel=0.06)
    for ly in (-0.9, 0.0, 0.9):
        for x in (-0.27, 0.27):
            B.cyl(P(bx + x, ly, lb_z), P(bx + x * 1.12, ly, lb_z), 0.15, 'Neon', segs=12)
    # hanging spotlights
    for ly in (-4.2, -2.2, 2.2, 4.2):
        for x in (-0.5, 0.5):
            B.box(center=(x * 0.85, ly, zb - 0.18), size=(0.30, 0.36, 0.28), mat='Metal', bevel=0.05, rot=(0, 0.45 * (1 if x > 0 else -1), 0))
            B.cyl(P(x * 1.02, ly, zb - 0.27), P(x * 1.25, ly, zb - 0.36), 0.12, 'Light', segs=10)

    # checkered finish flags up high
    if flags:
        for s in (-1, 1):
            yp = s * (half - 0.15)
            B.tube([(0, yp, tower_top - 0.3), (0, yp, tower_top + 3.3)], 0.07, 'Metal', sides=10)
            B.sphere((0, yp, tower_top + 3.38), 0.12, 'Yellow', subdiv=2)
            B.box(center=(0, yp - s * 2.25, tower_top + 2.15), size=(0.07, 4.4, 3.1), mat='signcheck')
            B.box(center=(0, yp - s * 4.47, tower_top + 2.15), size=(0.10, 0.12, 3.16), mat='Metal')
        # banner-side light strips for the big gate
        for sy in (-1, 1):
            B.box(center=(0.0, sy * (banner_w * 0.5 + 0.42), zc), size=(0.16, 0.10, banner_h), mat='Neon')
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  ROADSIDE BOARD
# ---------------------------------------------------------------------------
def build_road_board():
    B = Builder('SM_Sinai_RoadBoard')
    zw = 2.05
    # footing + post
    B.box(center=(-0.16, 0, 0.16), size=(0.85, 0.85, 0.32), mat='Concrete', bevel=0.05)
    B.tube([(-0.16, 0, 0.25), (-0.16, 0, 2.72)], 0.085, 'Metal', sides=10, smooth=True)
    B.box(center=(-0.16, 0, 2.70), size=(0.24, 0.24, 0.14), mat='Metal', bevel=0.03)
    # panel (front face -X shows board texture; back covered with metal sheet)
    B.box(center=(0, 0, zw), size=(0.09, 2.44, 1.22), mat='signboard')
    # dark frame
    for dz in (-1, 1):
        B.box(center=(0, 0, zw + dz * 0.645), size=(0.15, 2.60, 0.085), mat='Metal', bevel=0.02)
    for sy in (-1, 1):
        B.box(center=(0, sy * 1.265, zw), size=(0.15, 0.085, 1.37), mat='Metal', bevel=0.02)
    # metal backing plate (hides mirrored texture from behind)
    B.box(center=(0.06, 0, zw), size=(0.04, 2.46, 1.24), mat='Metal', bevel=0.02)
    # rear braces
    for sy in (-1, 1):
        B.tube([(0.08, sy * 0.85, zw + 0.35), (0.95, sy * 1.05, 0.08)], 0.05, 'Metal', sides=8)
        B.box(center=(0.95, sy * 1.05, 0.07), size=(0.5, 0.5, 0.14), mat='Concrete', bevel=0.03)
    # corner bolts / brackets
    for sy in (-0.75, 0.75):
        B.box(center=(-0.06, sy, zw + 0.45), size=(0.05, 0.16, 0.10), mat='Yellow', bevel=0.02)
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  GRANDSTAND
# ---------------------------------------------------------------------------
def build_grandstand():
    B = Builder('SM_Sinai_Grandstand')
    W = 14.0           # width along Y
    # stepped concrete body (front at +X)
    steps = 7
    x_front, x_back = 1.75, -2.55
    z_front, z_back = 1.0, 4.55
    dx = (x_back - x_front) / steps
    dz = (z_back - z_front) / steps
    for k in range(steps):
        # each step: solid block from ground up to its top
        xc = x_front + dx * (k + 0.5)
        zt = z_front + dz * (k + 1)
        B.box(center=(xc, 0, zt * 0.5), size=(abs(dx) + 0.01, W - 0.06, zt), mat='Concrete', bevel=0.03)
    # crowd slope panel (single textured slab over the steps)
    lx = x_back - x_front
    lz = z_back - z_front
    L = math.hypot(lx, lz)
    ang = math.atan2(lz, lx)          # direction from front-bottom to back-top (in XZ)
    # rotation about Y that maps +X -> (cos a, 0, -sin a); we need (lx, lz)/L => -sin(th) = lz/L => th = -ang
    B.box(center=((x_front + x_back) * 0.5 - 0.06, 0, (z_front + z_back) * 0.5 + 0.50), size=(L + 0.15, W, 0.10),
          mat='signcrowd', rot=(0, -ang, 0))
    # front wall + sponsor fascia
    B.box(center=(x_front + 0.12, 0, z_front * 0.5), size=(0.24, W + 0.2, z_front), mat='Concrete', bevel=0.04)
    B.box(center=(x_front + 0.27, 0, z_front - 0.42), size=(0.07, W - 0.3, 0.78), mat='signsponsor2')
    B.box(center=(x_front + 0.25, 0, z_front + 0.02), size=(0.12, W + 0.2, 0.10), mat='Yellow')
    # side walls (stair ends)
    for sy in (-1, 1):
        B.box(center=(-0.4, sy * (W * 0.5 - 0.10), 1.65), size=(4.5, 0.20, 3.3), mat='Concrete', bevel=0.04)
    # rear columns + canopy
    for sy in (-1, 1):
        for sx in (-2.75, 0.4):
            B.tube([(sx, sy * (W * 0.5 - 0.35), 0), (sx, sy * (W * 0.5 - 0.35), 6.1)], 0.13, 'Metal', sides=10, smooth=True)
            B.box(center=(sx, sy * (W * 0.5 - 0.35), 0.15), size=(0.55, 0.55, 0.30), mat='Concrete', bevel=0.04)
    for sx in (-2.75, 0.4):
        B.tube([(sx, -(W * 0.5 - 0.35), 5.6), (sx, (W * 0.5 - 0.35), 5.6)], 0.09, 'Metal', sides=8)
    B.box(center=(-0.55, 0, 6.22), size=(5.6, W + 0.9, 0.14), mat='White', bevel=0.04)
    B.box(center=(-0.55, 0, 6.06), size=(5.7, W + 1.0, 0.20), mat='Metal', bevel=0.05)
    B.box(center=(2.18, 0, 6.02), size=(0.06, W + 0.8, 0.26), mat='Neon')
    for ly in (-4.6, -1.5, 1.5, 4.6):
        B.box(center=(-0.4, ly, 6.02), size=(3.6, 0.22, 0.07), mat='Light')
    # roof struts from rear columns to canopy front edge
    for sy in (-1, 1):
        for sx in (-2.75, 0.4):
            y = sy * (W * 0.5 - 0.35)
            B.tube([(sx, y, 5.55), (sx + (1.1 if sx < 0 else -0.6), y, 6.12)], 0.06, 'Metal', sides=6)
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  WATER BARRIER (red / white diagonal stripes)
# ---------------------------------------------------------------------------
def build_barrier():
    B = Builder('SM_Sinai_Barrier')
    L = 3.0
    prof = [(-0.33, 0.0), (0.33, 0.0), (0.33, 0.16), (0.26, 0.42), (0.15, 0.86), (0.13, 0.95),
            (-0.13, 0.95), (-0.15, 0.86), (-0.26, 0.42), (-0.33, 0.16)]
    rings = []
    for y, sc in ((-L * 0.5, 0.94), (-L * 0.5 + 0.06, 1.0), (L * 0.5 - 0.06, 1.0), (L * 0.5, 0.94)):
        rings.append([(x * sc, y, z) for (x, z) in prof])
    B.loft(rings, 'signstripe', smooth=False, caps=True)
    # top handle slot cap
    B.box(center=(0, 0, 0.955), size=(0.20, L * 0.5, 0.03), mat='Metal')
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  FLAG POLE + DUNE MARKER
# ---------------------------------------------------------------------------
def build_flagpole():
    B = Builder('SM_Sinai_FlagPole')
    B.cyl(P(0, 0, 0), P(0, 0, 0.42), 0.26, 'Concrete', r1=0.20, segs=14)
    B.tube([(0, 0, 0.3), (0, 0, 8.3)], 0.085, 'Metal', sides=10, smooth=True, radii=[0.085, 0.048])
    B.sphere((0, 0, 8.36), 0.10, 'Yellow', subdiv=2)
    B.box(center=(0, 0.90, 7.62), size=(0.05, 1.66, 1.04), mat='signflag')
    B.tube([(0, 0.02, 8.16), (0, 1.72, 8.16)], 0.03, 'Metal', sides=6)
    B.tube([(0, 0.02, 7.10), (0, 1.72, 7.10)], 0.03, 'Metal', sides=6)
    return B.finalize(weighted=True)


def build_dune_marker():
    B = Builder('SM_Sinai_DuneMarker')
    B.tube([(0, 0, 0.0), (0.03, 0.0, 2.05)], 0.042, 'Metal', sides=8, smooth=True, radii=[0.05, 0.032])
    B.cyl(P(0, 0, 0.35), P(0.004, 0, 0.85), 0.055, 'Yellow', segs=10)
    B.cyl(P(0.006, 0, 0.95), P(0.01, 0, 1.45), 0.05, 'Neon', segs=10)
    B.cyl(P(0.012, 0, 1.55), P(0.016, 0, 2.0), 0.048, 'Yellow', segs=10)
    # pennant (triangle-ish slab)
    B.box(center=(0.03, 0.27, 1.86), size=(0.03, 0.50, 0.30), mat='signflag')
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  TENT / TIRE STACK / LAMP POST
# ---------------------------------------------------------------------------
def build_tent():
    B = Builder('SM_Sinai_Tent')
    hw_x, hw_y = 2.05, 3.0
    wall_h = 2.5
    # posts
    for sx in (-1, 1):
        for sy in (-1, 1):
            B.tube([(sx * (hw_x - 0.12), sy * (hw_y - 0.12), 0), (sx * (hw_x - 0.12), sy * (hw_y - 0.12), wall_h + 0.05)], 0.06, 'Metal', sides=8)
            B.box(center=(sx * (hw_x - 0.12), sy * (hw_y - 0.12), 0.06), size=(0.34, 0.34, 0.12), mat='Concrete', bevel=0.02)
    B.tube([(0.0, -(hw_y - 0.12), wall_h + 0.05), (0.0, (hw_y - 0.12), wall_h + 0.05)], 0.055, 'Metal', sides=8)
    # back and side walls (cream canvas)
    B.box(center=(-(hw_x - 0.05), 0, wall_h * 0.5 + 0.02), size=(0.05, hw_y * 2 - 0.1, wall_h), mat='Awn')
    for sy in (-1, 1):
        B.box(center=(0, sy * (hw_y - 0.03), wall_h * 0.5 + 0.02), size=(hw_x * 2 - 0.1, 0.05, wall_h), mat='Awn')
    # front flaps (partially open)
    for sy in (-1, 1):
        B.box(center=(hw_x - 0.04, sy * 1.85, wall_h * 0.5 + 0.02), size=(0.05, 2.3, wall_h), mat='Awn')
    # valance banner over entrance
    B.box(center=(hw_x - 0.02, 0, wall_h - 0.28), size=(0.05, hw_y * 2 - 0.2, 0.56), mat='signsponsor5')
    # pitched roof slabs: ridge along Y at z 4.15, eaves at z 2.55
    rise = 1.6
    slope = math.hypot(hw_x + 0.15, rise)
    th = math.atan2(rise, hw_x + 0.15)
    for sx in (-1, 1):
        B.box(center=(sx * (hw_x + 0.15) * 0.5, 0, wall_h + rise * 0.5 + 0.02), size=(slope + 0.1, hw_y * 2 + 0.5, 0.07),
              mat='White', rot=(0, sx * th, 0))
    B.tube([(0, -(hw_y + 0.22), wall_h + rise + 0.04), (0, hw_y + 0.22, wall_h + rise + 0.04)], 0.055, 'Metal', sides=8)
    B.box(center=(0, 0, wall_h + rise + 0.05), size=(0.22, hw_y * 2 + 0.5, 0.10), mat='Metal', bevel=0.02)
    # interior table + banner roll
    B.box(center=(-0.9, 0, 0.78), size=(0.8, 3.0, 0.08), mat='White', bevel=0.02)
    for sy in (-1.3, 1.3):
        B.box(center=(-0.9, sy, 0.39), size=(0.12, 0.12, 0.78), mat='Metal')
    return B.finalize(weighted=True)


def _tire_ring(B, cx, cy, z0, r_out=0.47, r_in=0.255, h=0.33, mat='Tire', segs=24):
    ri, ro = r_in, r_out
    prof = [(ri, 0.06), (ri + 0.06, 0.0), (ro - 0.07, 0.0), (ro, 0.07), (ro, h - 0.07), (ro - 0.07, h), (ri + 0.06, h), (ri, h - 0.06)]
    B.lathe(prof, mat, axis='z', origin=(cx, cy, z0), segs=segs, smooth=True, closed=True)


def build_tire_stack():
    B = Builder('SM_Sinai_TireStack')
    _tire_ring(B, 0, 0, 0.0)
    _tire_ring(B, 0.03, -0.02, 0.33)
    _tire_ring(B, -0.02, 0.03, 0.66)
    _tire_ring(B, 1.02, 0.25, 0.0)
    _tire_ring(B, 1.00, 0.22, 0.33)
    # a couple of loose tyres leaning at the back
    _tire_ring(B, -1.0, -0.3, 0.0, h=0.33)
    return B.finalize(weighted=False)


def build_lamp_post():
    B = Builder('SM_Sinai_LampPost')
    B.cyl(P(0, 0, 0), P(0, 0, 0.65), 0.26, 'Concrete', r1=0.20, segs=14)
    B.box(center=(0, 0, 0.70), size=(0.55, 0.55, 0.12), mat='Metal', bevel=0.03)
    B.tube([(0, 0, 0.72), (0, 0, 5.2), (0.0, 0, 8.9)], 0.11, 'Metal', sides=10, smooth=True, radii=[0.115, 0.10, 0.07])
    # curved arm
    B.tube([(0, 0, 8.75), (0.55, 0, 9.55), (1.45, 0, 9.92), (2.35, 0, 9.86)], 0.075, 'Metal', sides=8, smooth=True, radii=[0.08, 0.07, 0.06, 0.05])
    # lamp head
    B.box(center=(2.55, 0, 9.80), size=(0.95, 0.34, 0.14), mat='Metal', bevel=0.05, rot=(0, 0.06, 0))
    B.box(center=(2.60, 0, 9.70), size=(0.62, 0.25, 0.05), mat='Light', rot=(0, 0.06, 0))
    # base access door + hazard band
    B.box(center=(0.115, 0, 1.05), size=(0.03, 0.16, 0.42), mat='Metal', bevel=0.01)
    B.cyl(P(0, 0, 1.35), P(0, 0, 1.65), 0.125, 'Yellow', segs=12)
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  PALM TREE
# ---------------------------------------------------------------------------
def build_palm():
    B = Builder('SM_Sinai_Palm')
    H = 7.0
    pts = [(0, 0, 0), (0.08, 0.0, 1.4), (0.30, 0.05, 3.2), (0.62, 0.10, 4.9), (0.92, 0.16, 6.3), (1.02, 0.18, H)]
    rad = [0.36, 0.27, 0.235, 0.215, 0.20, 0.23]
    B.tube(pts, 0.25, 'Trunk', sides=12, smooth=True, radii=rad)
    # trunk ring bumps (leaf-scar collars)
    for k in range(11):
        t = (k + 0.5) / 11.0
        z = H * t
        # sample centre along the spine
        seg = min(int(t * (len(pts) - 1)), len(pts) - 2)
        f = t * (len(pts) - 1) - seg
        cx = pts[seg][0] + (pts[seg + 1][0] - pts[seg][0]) * f
        cy = pts[seg][1] + (pts[seg + 1][1] - pts[seg][1]) * f
        rr = rad[seg] + (rad[seg + 1] - rad[seg]) * f + 0.035
        B.cyl(P(cx, cy, z - 0.07), P(cx, cy, z + 0.07), rr, 'Trunk', segs=12)
    crown = Vector((1.02, 0.18, H))
    # crown bulb + dates
    B.sphere(crown + Vector((0, 0, 0.12)), 0.42, 'Trunk', subdiv=2, scale=(1, 1, 0.95))
    for k in range(7):
        a = TAU * k / 7 + 0.3
        B.sphere(crown + Vector((0.30 * math.cos(a), 0.30 * math.sin(a), -0.26)), 0.075, 'Terracotta', subdiv=1)
    # fronds
    rnd = random.Random(42)
    nfr = 18
    for i in range(nfr):
        az = TAU * i / nfr + rnd.uniform(-0.10, 0.10)
        elev0 = math.radians(rnd.uniform(38, 72))
        L = rnd.uniform(3.3, 4.3)
        droop = rnd.uniform(1.1, 1.7)
        hdir = Vector((math.cos(az), math.sin(az), 0.0))
        lat = Vector((-math.sin(az), math.cos(az), 0.0))
        stations = 11
        rings = []
        for k in range(stations + 1):
            t = k / stations
            hd = L * t * (0.35 + 0.65 * math.cos(elev0 * 0.35))
            zz = L * t * math.sin(elev0) * (1.0 - 0.45 * t) - droop * t * t
            c = crown + hdir * hd + Vector((0, 0, zz + 0.10))
            w = 0.06 + 0.52 * math.sin(math.pi * min(1.0, t * 1.05) ** 0.75)
            vdown = Vector((0, 0, -0.16 * w / 0.55))
            # 4-point ring: left edge, centre, right edge, centre raised (folded V leaf)
            rings.append([tuple(c + lat * w + vdown), tuple(c), tuple(c - lat * w + vdown), tuple(c + Vector((0, 0, 0.045)))])
        # loft open ribbon (4-point closed ring -> thin diamond blade)
        B.loft(rings, 'Palm', smooth=True, caps=True)
    # a few hanging dead fronds
    for i in range(4):
        az = TAU * i / 4 + 0.9
        hdir = Vector((math.cos(az), math.sin(az), 0.0))
        lat = Vector((-math.sin(az), math.cos(az), 0.0))
        rings = []
        for k in range(7):
            t = k / 6.0
            c = crown + hdir * (0.5 + 0.5 * t) + Vector((0, 0, -0.25 - 2.1 * t * t - 0.7 * t))
            w = 0.24 * (1.0 - 0.8 * t)
            rings.append([tuple(c + lat * w), tuple(c), tuple(c - lat * w), tuple(c + Vector((0, 0, 0.03)))])
        B.loft(rings, 'Trunk', smooth=True, caps=True)
    return B.finalize(weighted=False)


# ---------------------------------------------------------------------------
#  SHARM EL-SHEIKH CITY BUILDINGS
# ---------------------------------------------------------------------------
def _window_grid(B, face_x, x, y0, y1, z0, z1, rows, cols, mat='Glass', sw=0.95, sh=1.45):
    for r in range(rows):
        zc = z0 + (z1 - z0) * (r + 0.5) / rows
        for cidx in range(cols):
            yc = y0 + (y1 - y0) * (cidx + 0.5) / cols
            B.box(center=(x, yc, zc), size=(0.10, sw, sh), mat=mat)
            B.box(center=(x, yc, zc - sh * 0.5 - 0.06), size=(0.16, sw + 0.22, 0.10), mat='White', bevel=0.02)


def build_building_a():
    """Beach hotel block, 8 floors."""
    B = Builder('SM_Sinai_Building_A')
    W, D, H = 12.4, 16.4, 23.5       # Y, X, height
    F = 8
    fh = H / F
    B.box(center=(0, 0, H * 0.5), size=(D, W, H), mat='Plaster', bevel=0.12, segs=2)
    # terracotta end piers
    for sy in (-1, 1):
        B.box(center=(0, sy * (W * 0.5 + 0.12), H * 0.5), size=(D + 0.4, 0.55, H + 0.4), mat='Terracotta', bevel=0.06)
    # floor slabs (protruding on the front +X and sides)
    for f in range(F + 1):
        z = f * fh
        B.box(center=(0.25, 0, z), size=(D + 0.9, W + 0.5, 0.24), mat='White', bevel=0.04)
    # window / balcony strips on front + back
    for f in range(F):
        zc = (f + 0.5) * fh + 0.1
        for face in (1, -1):
            B.box(center=(face * (D * 0.5 + 0.02), 0, zc), size=(0.10, W - 2.6, fh * 0.52), mat='Glass')
            # balcony rail
            B.box(center=(face * (D * 0.5 + 0.42), 0, zc - fh * 0.20), size=(0.08, W - 2.0, 0.72), mat='Glass')
            B.box(center=(face * (D * 0.5 + 0.44), 0, zc - fh * 0.20 + 0.38), size=(0.10, W - 2.0, 0.08), mat='White')
    # side windows
    for face in (1, -1):
        for f in range(F):
            zc = (f + 0.5) * fh + 0.1
            B.box(center=(0, face * (W * 0.5 + 0.02), zc), size=(D - 4.0, 0.10, fh * 0.5), mat='Glass')
    # roof: parapet, tanks, AC units, canopy
    B.box(center=(0, 0, H + 0.35), size=(D + 0.5, W + 0.5, 0.70), mat='White', bevel=0.06)
    for tx in (-3.2, 0.0, 3.2):
        B.cyl(P(tx, -3.4, H + 0.7), P(tx, -3.4, H + 2.6), 1.05, 'White', segs=16)
        B.cyl(P(tx, -3.4, H + 2.6), P(tx, -3.4, H + 2.85), 1.10, 'Yellow', segs=16)
    for k in range(4):
        B.box(center=(-4.0 + k * 2.6, 3.6, H + 1.15), size=(1.9, 1.3, 0.95), mat='Metal', bevel=0.05)
        B.cyl(P(-4.0 + k * 2.6, 3.6, H + 1.63), P(-4.0 + k * 2.6, 3.6, H + 1.68), 0.42, 'Glass', segs=12)
    # entrance canopy + columns
    B.box(center=(D * 0.5 + 1.6, 0, 3.5), size=(3.4, 6.6, 0.30), mat='Terracotta', bevel=0.06)
    for sy in (-2.9, 2.9):
        B.tube([(D * 0.5 + 2.9, sy, 0), (D * 0.5 + 2.9, sy, 3.4)], 0.17, 'White', sides=10, smooth=True)
    B.box(center=(D * 0.5 + 0.05, 0, 1.55), size=(0.12, 3.1, 3.0), mat='Glass')
    B.box(center=(D * 0.5 + 0.1, 0, 3.25), size=(0.16, 3.5, 0.22), mat='Yellow')
    return B.finalize(weighted=True)


def build_building_b():
    """Warm plaster block with arched rhythm and a dome."""
    B = Builder('SM_Sinai_Building_B')
    W, D, H = 12.0, 12.0, 15.0
    F = 5
    fh = H / F
    B.box(center=(0, 0, H * 0.5), size=(D, W, H), mat='Awn', bevel=0.14, segs=2)
    B.box(center=(0, 0, 0.5), size=(D + 0.5, W + 0.5, 1.0), mat='Plaster', bevel=0.08)
    for f in range(1, F):
        B.box(center=(0, 0, f * fh), size=(D + 0.36, W + 0.36, 0.20), mat='Terracotta', bevel=0.04)
    for f in range(F):
        zc = (f + 0.5) * fh + 0.15
        for face in (1, -1):
            # window + arch
            for k in range(3):
                yc = -3.6 + k * 3.6
                B.box(center=(face * (D * 0.5 + 0.04), yc, zc), size=(0.12, 1.5, 2.1), mat='Glass')
                B.cyl(P(face * (D * 0.5 + 0.05), yc, zc + 1.05), P(face * (D * 0.5 + 0.06), yc, zc + 1.06), 0.76, 'Glass', segs=14)
                B.box(center=(face * (D * 0.5 + 0.08), yc, zc - 1.12), size=(0.20, 1.9, 0.12), mat='White', bevel=0.02)
            for k in range(2):
                yc = -2.7 + k * 5.4
                B.box(center=(face * (D * 0.5 + 0.04), yc, zc), size=(0.12, 1.4, 2.0), mat='Glass')
    B.box(center=(0, 0, H + 0.3), size=(D + 0.6, W + 0.6, 0.6), mat='White', bevel=0.06)
    # corner turrets
    for sx in (-1, 1):
        for sy in (-1, 1):
            B.cyl(P(sx * (D * 0.5 - 0.4), sy * (W * 0.5 - 0.4), H), P(sx * (D * 0.5 - 0.4), sy * (W * 0.5 - 0.4), H + 2.4), 1.0, 'White', segs=16)
            B.lathe([(1.02, 0.0), (1.02, 0.35), (0.55, 0.95), (0.1, 1.3), (0.001, 1.32)], 'Terracotta', axis='z', origin=(sx * (D * 0.5 - 0.4), sy * (W * 0.5 - 0.4), H + 2.4), segs=16, closed=False)
    # central dome
    B.cyl(P(0, 0, H + 0.6), P(0, 0, H + 3.0), 4.1, 'White', segs=28)
    dome = [(4.25, 0.0), (4.3, 0.25), (3.95, 1.3), (3.0, 2.45), (1.8, 3.25), (0.75, 3.7), (0.18, 3.86), (0.18, 4.5), (0.36, 4.62), (0.001, 4.66)]
    B.lathe(dome, 'White', axis='z', origin=(0, 0, H + 3.0), segs=28, closed=False, smooth=True)
    B.sphere((0, 0, H + 3.0 + 4.85), 0.24, 'Yellow', subdiv=2)
    # drum windows
    for k in range(10):
        a = TAU * k / 10
        B.box(center=(4.13 * math.cos(a), 4.13 * math.sin(a), H + 1.8), size=(0.10, 0.7, 1.4), mat='Glass', rot=(0, 0, a + math.pi / 2))
    return B.finalize(weighted=True)


def build_building_c():
    """Low resort wing with a row of domes + arcade."""
    B = Builder('SM_Sinai_Building_C')
    W, D, H = 10.0, 22.0, 7.2      # Y, X, height
    B.box(center=(0, 0, H * 0.5), size=(D, W, H), mat='Plaster', bevel=0.14, segs=2)
    B.box(center=(0, 0, 0.45), size=(D + 0.5, W + 0.5, 0.9), mat='Awn', bevel=0.06)
    # upper floor windows on the sides
    for face in (1, -1):
        for k in range(5):
            yc = -8.4 + k * 4.2
            B.box(center=(face * (D * 0.5 + 0.03), yc, 5.4), size=(0.12, 2.4, 1.7), mat='Glass')
            B.box(center=(face * (D * 0.5 + 0.20), yc, 4.35), size=(0.5, 2.6, 0.10), mat='White')
            B.box(center=(face * (D * 0.5 + 0.42), yc, 4.78), size=(0.06, 2.6, 0.72), mat='Glass')
    # arcade on the front (+Y) side: columns + arches + fascia
    for k in range(7):
        xc = -9.6 + k * 3.2
        B.box(center=(xc, W * 0.5 + 1.5, 1.9), size=(0.62, 0.62, 3.8), mat='White', bevel=0.06)
        if k < 6:
            B.box(center=(xc + 1.6, W * 0.5 + 1.5, 3.55), size=(2.9, 0.5, 0.5), mat='White', bevel=0.06)
    B.box(center=(0, W * 0.5 + 1.5, 3.98), size=(D + 0.6, 1.6, 0.42), mat='White', bevel=0.06)
    B.box(center=(0, W * 0.5 + 1.5, 4.38), size=(D + 0.9, 2.6, 0.40), mat='Terracotta', bevel=0.08)
    for k in range(5):
        xc = -9.6 + k * 4.8
        B.box(center=(xc, W * 0.5 + 0.04, 1.9), size=(2.6, 0.12, 2.9), mat='Glass')
    # roof: 4 domes + parapet
    B.box(center=(0, 0, H + 0.25), size=(D + 0.3, W + 0.3, 0.5), mat='White', bevel=0.05)
    for k in range(4):
        xc = -7.5 + k * 5.0
        B.cyl(P(xc, -1.2, H + 0.5), P(xc, -1.2, H + 1.7), 2.15, 'White', segs=22)
        dome = [(2.22, 0.0), (2.25, 0.15), (2.05, 0.72), (1.55, 1.35), (0.9, 1.80), (0.3, 2.02), (0.001, 2.06)]
        B.lathe(dome, 'White', axis='z', origin=(xc, -1.2, H + 1.7), segs=22, closed=False, smooth=True)
        B.sphere((xc, -1.2, H + 1.7 + 2.15), 0.13, 'Yellow', subdiv=2)
    return B.finalize(weighted=True)


def build_building_d():
    """Glass-front tower."""
    B = Builder('SM_Sinai_Building_D')
    W, D, H = 11.0, 11.0, 34.0
    B.box(center=(0, 0, H * 0.5), size=(D, W, H), mat='Plaster', bevel=0.16, segs=2)
    # full-height glazing on front/back + corners
    for face in (1, -1):
        B.box(center=(face * (D * 0.5 + 0.03), 0, H * 0.5), size=(0.12, W - 2.6, H - 2.4), mat='Glass')
        for k in range(11):
            z = 1.4 + k * 2.95
            B.box(center=(face * (D * 0.5 + 0.10), 0, z), size=(0.20, W - 2.2, 0.16), mat='White')
        B.box(center=(face * (D * 0.5 + 0.02), 0, H * 0.5), size=(0.14, 0.5, H - 2.4), mat='White')
        for sy in (-2.6, 2.6):
            B.box(center=(face * (D * 0.5 + 0.02), sy, H * 0.5), size=(0.14, 0.36, H - 2.4), mat='White')
    for face in (1, -1):
        B.box(center=(0, face * (W * 0.5 + 0.03), H * 0.5), size=(D - 2.4, 0.12, H - 2.6), mat='Glass')
        for k in range(11):
            z = 1.4 + k * 2.95
            B.box(center=(0, face * (W * 0.5 + 0.08), z), size=(D - 1.8, 0.20, 0.16), mat='White')
    # crown
    B.box(center=(0, 0, H + 0.5), size=(D * 0.72, W * 0.72, 1.0), mat='White', bevel=0.08)
    B.box(center=(0, 0, H + 1.05), size=(D * 0.5, W * 0.5, 0.6), mat='Terracotta', bevel=0.06)
    B.tube([(0, 0, H + 1.3), (0, 0, H + 7.5)], 0.13, 'Metal', sides=8, radii=[0.15, 0.05])
    B.sphere((0, 0, H + 7.6), 0.24, 'Neon', subdiv=2)
    # base podium
    B.box(center=(0, 0, 0.7), size=(D + 1.6, W + 1.6, 1.4), mat='Awn', bevel=0.10)
    return B.finalize(weighted=True)


def build_mosque():
    B = Builder('SM_Sinai_Mosque')
    W, D, H = 13.0, 13.0, 9.5
    B.box(center=(0, 0, H * 0.5), size=(D, W, H), mat='Plaster', bevel=0.16, segs=2)
    B.box(center=(0, 0, 0.6), size=(D + 0.8, W + 0.8, 1.2), mat='Awn', bevel=0.08)
    B.box(center=(0, 0, H - 0.35), size=(D + 0.5, W + 0.5, 0.7), mat='White', bevel=0.08)
    # tall arched windows on all four sides
    for face in range(4):
        ang = face * math.pi * 0.5
        ca, sa = math.cos(ang), math.sin(ang)
        for k in (-3.4, 0.0, 3.4):
            px, py = ca * (D * 0.5 + 0.05) - sa * k, sa * (D * 0.5 + 0.05) + ca * k
            B.box(center=(px, py, 4.6), size=(0.14 if face % 2 == 0 else 1.5, 0.14 if face % 2 == 1 else 1.5, 3.6), mat='Glass')
            B.cyl(P(px, py, 6.42), P(px, py, 6.44), 0.78 if face % 2 == 0 else 0.78, 'Glass', segs=14, caps=False) if False else None
    # entrance portal on +X
    B.box(center=(D * 0.5 + 0.25, 0, 4.2), size=(0.7, 5.2, 6.6), mat='White', bevel=0.08)
    B.box(center=(D * 0.5 + 0.62, 0, 3.4), size=(0.10, 3.0, 5.2), mat='Glass')
    B.box(center=(D * 0.5 + 0.60, 0, 6.75), size=(0.14, 5.4, 0.32), mat='Yellow')
    # central drum + dome
    B.cyl(P(0, 0, H), P(0, 0, H + 3.2), 4.9, 'White', segs=30)
    dome = [(5.05, 0.0), (5.10, 0.30), (4.70, 1.6), (3.55, 3.0), (2.1, 4.05), (0.85, 4.62), (0.20, 4.82), (0.20, 5.7), (0.42, 5.86), (0.001, 5.92)]
    B.lathe(dome, 'White', axis='z', origin=(0, 0, H + 3.2), segs=30, closed=False, smooth=True)
    B.sphere((0, 0, H + 3.2 + 6.2), 0.30, 'Yellow', subdiv=2)
    for k in range(12):
        a = TAU * k / 12
        B.box(center=(4.93 * math.cos(a), 4.93 * math.sin(a), H + 1.9), size=(0.10, 1.1, 1.9), mat='Glass', rot=(0, 0, a + math.pi / 2))
    # 4 corner minarets
    for sx in (-1, 1):
        for sy in (-1, 1):
            mx, my = sx * (D * 0.5 - 0.3), sy * (W * 0.5 - 0.3)
            B.box(center=(mx, my, 1.6), size=(2.2, 2.2, 3.2), mat='Plaster', bevel=0.10)
            B.tube([(mx, my, 3.2), (mx, my, 19.5)], 0.85, 'White', sides=14, smooth=True, radii=[0.80, 0.62])
            B.cyl(P(mx, my, 13.6), P(mx, my, 14.1), 0.86, 'Terracotta', segs=14)
            # balcony
            B.lathe([(0.62, 0), (1.45, -0.15), (1.45, 0.45), (1.35, 0.45), (1.35, 0.05), (0.62, 0.12)], 'White', axis='z', origin=(mx, my, 16.4), segs=18, closed=True)
            B.cyl(P(mx, my, 16.6), P(mx, my, 18.9), 0.66, 'White', segs=14)
            B.lathe([(0.72, 0.0), (0.78, 0.3), (0.55, 0.95), (0.2, 1.38), (0.001, 1.5)], 'Terracotta', axis='z', origin=(mx, my, 19.5), segs=16, closed=False)
            B.sphere((mx, my, 21.15), 0.16, 'Yellow', subdiv=2)
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  HIGH-POLY SANDSTONE CLIFFS / MESAS / SPIRES (tiled PBR via T_Sinai_Cliff)
# ---------------------------------------------------------------------------
def _box_uv(obj, tile=14.0):
    """World-scale box-projection UVs (1 UV unit = `tile` metres) for tiled rock textures."""
    me = obj.data
    while me.uv_layers:
        me.uv_layers.remove(me.uv_layers[0])
    uv = me.uv_layers.new(name='UVMap')
    for poly in me.polygons:
        n = poly.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index].co
            # strata run along V on vertical faces (X/Y projections use v.z as V)
            if az >= ax and az >= ay:
                u, w = v.x / tile, v.y / tile
            elif ax >= ay:
                u, w = v.y / tile, -v.z / tile
            else:
                u, w = v.x / tile, -v.z / tile
            uv.data[li].uv = (u, w)
    return obj


def _cliff_mesh_obj(name, verts, quads):
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], quads)
    me.update()
    me.materials.append(get_mat('rock'))
    for p in me.polygons:
        p.use_smooth = True
    obj = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def make_cliff_wall(name, seed, L=58.0, T=24.0, H=36.0, nu=240, nv=88, strata=6, jag=1.0):
    """Dense heightfield sandstone cliff wall (length along local Y, thickness along local X, crest +Z).
    Flat-topped ridge with strata benches, fluted walls and a talus skirt, grounded at z=0 on every side."""
    rnd = random.Random(seed)
    ox, oy, oz = rnd.uniform(-30, 30), rnd.uniform(-30, 30), rnd.uniform(-30, 30)
    prof = [(0.0, 1.0), (0.20, 0.975), (0.28, 0.93), (0.40, 0.82), (0.50, 0.68), (0.60, 0.48), (0.68, 0.34), (0.82, 0.14), (1.0, 0.0)]

    def prof_at(q):
        for k in range(len(prof) - 1):
            a, b = prof[k], prof[k + 1]
            if q <= b[0]:
                t = (q - a[0]) / max(1e-5, b[0] - a[0])
                t = t * t * (3.0 - 2.0 * t)
                return a[1] + (b[1] - a[1]) * t
        return 0.0

    verts = []
    for i in range(nu + 1):
        u = i / nu
        yy = (u - 0.5) * L
        hl = H * (0.68 + 0.17 * noise.noise(Vector((u * 3.0 + ox, 0.3 + oy, 0.7))) + 0.15 * noise.noise(Vector((u * 6.3 + oy, 1.1, ox))))
        hl *= 0.74 + 0.26 * (math.sin(math.pi * u) ** 0.45)
        yc = 0.14 * T * noise.noise(Vector((u * 2.2 + oz, 0.5, 1.9)))
        tscale = 1.0 + 0.10 * noise.noise(Vector((u * 1.6 + 3.1, 0.2, oz)))
        for j in range(nv + 1):
            v = j / nv
            xv = (v - 0.5) * T * tscale
            q = abs(xv - yc) / (0.5 * T)
            q += 0.05 * jag * noise.noise(Vector((yy * 0.05 + ox, 2.2, oz)))
            q = min(1.0, max(0.0, q))
            z = hl * prof_at(q)
            if strata > 0 and z > 0.0:
                step = H / float(strata)
                z = z * 0.46 + (round(z / step) * step) * 0.54
            n1 = noise.noise(Vector((yy * 0.09 + ox, z * 0.06 + 0.3, 0.7)))
            n2 = noise.noise(Vector((yy * 0.23 + oy, z * 0.13, 1.9)))
            n3 = noise.noise(Vector((yy * 0.55 + oz, z * 0.32, 4.4)))
            z += jag * (1.0 - q) * (1.7 * n1 + 0.8 * n2 + 0.32 * n3)
            # rubble mounds along the talus foot
            z += (q ** 2) * max(0.0, 1.0 - q) * 4.5 * jag * (0.6 + 0.8 * noise.noise(Vector((yy * 0.16 + oy, 0.5 * xv, oz))))
            verts.append((xv, yy, max(0.0, z)))
    quads = []
    for i in range(nu):
        for j in range(nv):
            a = i * (nv + 1) + j
            quads.append((a, a + 1, a + nv + 2, a + nv + 1))
    obj = _cliff_mesh_obj(name, verts, quads)
    print('[FuelRace] built cliff %s: %d verts, %d tris, %.1f m long x %.1f m thick x %.1f m tall' % (name, len(verts), len(quads) * 2, L, T, H))
    return obj


def make_sandstone_butte(name, seed, R=27.0, RY=20.0, H=27.0, n=120, kind='mesa', strata=6, jag=1.0, lobe=0.10):
    """Dense heightfield flat-topped mesa / eroded hoodoo spire: radial strata benches, fluted lobed walls, talus apron."""
    rnd = random.Random(seed)
    ox, oy, oz = rnd.uniform(-30, 30), rnd.uniform(-30, 30), rnd.uniform(-30, 30)
    if kind == 'mesa':
        prof = [(0.0, 1.0), (0.36, 0.985), (0.46, 0.93), (0.54, 0.76), (0.63, 0.55), (0.73, 0.33), (0.86, 0.13), (1.0, 0.0)]
    elif kind == 'boulder':
        # rounded stratified boulder with a broad foot
        prof = [(0.0, 1.0), (0.28, 0.97), (0.50, 0.86), (0.68, 0.66), (0.84, 0.38), (0.94, 0.16), (1.0, 0.0)]
    else:
        # hoodoo: cap rock -> narrow neck -> flared eroded skirt
        prof = [(0.0, 1.0), (0.10, 0.97), (0.20, 0.88), (0.30, 0.74), (0.40, 0.66), (0.52, 0.52), (0.66, 0.36), (0.80, 0.17), (1.0, 0.0)]

    def prof_at(q):
        for k in range(len(prof) - 1):
            a, b = prof[k], prof[k + 1]
            if q <= b[0]:
                t = (q - a[0]) / max(1e-5, b[0] - a[0])
                t = t * t * (3.0 - 2.0 * t)
                return a[1] + (b[1] - a[1]) * t
        return 0.0

    verts = []
    for gi in range(n + 1):
        for gj in range(n + 1):
            x = (gi / n * 2.0 - 1.0) * R * 1.12
            y = (gj / n * 2.0 - 1.0) * RY * 1.12
            r = math.sqrt(x * x + y * y)
            ang = math.atan2(y, x)
            q = r / R
            # lobed wall outline: low-frequency bays + finer buttress ribs
            q += lobe * jag * (0.65 * noise.noise(Vector((math.cos(ang) * 1.8 + ox, math.sin(ang) * 1.8 + oy, 0.4)))
                               + 0.50 * noise.noise(Vector((math.cos(ang) * 4.5 + oy, math.sin(ang) * 4.5 + oz, 1.3))))
            q = min(1.0, max(0.0, q))
            z = H * prof_at(q)
            if strata > 0 and z > 0.0:
                step = H / float(strata)
                z = z * 0.46 + (round(z / step) * step) * 0.54
            z += jag * (1.0 - q) * (1.5 * noise.noise(Vector((x * 0.09 + ox, y * 0.09 + oy, z * 0.06 + 0.3)))
                                    + 0.7 * noise.noise(Vector((x * 0.24 + oy, y * 0.24 + oz, z * 0.13 + 1.9)))
                                    + 0.3 * noise.noise(Vector((x * 0.55 + oz, y * 0.55 + ox, z * 0.30 + 4.4))))
            verts.append((x, y, max(0.0, z)))
    quads = []
    for gi in range(n):
        for gj in range(n):
            a = gi * (n + 1) + gj
            quads.append((a, a + n + 1, a + n + 2, a + 1))
    obj = _cliff_mesh_obj(name, verts, quads)
    print('[FuelRace] built %s %s: %d verts, %d tris, %.1f m tall' % (kind, name, len(verts), len(quads) * 2, H))
    return obj


def build_sandstone():
    """High-poly stratified sandstone modules (18k-85k tris each): long cliff slabs for the SS3 canyon walls plus
    flat-topped mesas and eroded spires for the mountain flanks and far horizons. UVs are box-projected at world
    scale and UE binds them to M_SinaiGround with the tiled PBR pair T_Sinai_Cliff / T_Sinai_Cliff_N."""
    out = {}
    out['SM_Sinai_Cliff_A'] = _box_uv(make_cliff_wall('SM_Sinai_Cliff_A', 41, L=58.0, T=24.0, H=36.0, nu=240, nv=88, strata=6, jag=1.00), 13.0)
    out['SM_Sinai_Cliff_B'] = _box_uv(make_cliff_wall('SM_Sinai_Cliff_B', 47, L=48.0, T=20.0, H=29.0, nu=220, nv=80, strata=5, jag=1.12), 13.0)
    out['SM_Sinai_Mesa'] = _box_uv(make_sandstone_butte('SM_Sinai_Mesa', 53, R=27.0, RY=21.0, H=27.0, n=120, kind='mesa', strata=6, jag=1.0, lobe=0.10), 18.0)
    out['SM_Sinai_Spire'] = _box_uv(make_sandstone_butte('SM_Sinai_Spire', 59, R=7.5, RY=6.5, H=30.0, n=96, kind='spire', strata=5, jag=1.25, lobe=0.17), 12.0)
    out['SM_Sinai_Boulder_A'] = _box_uv(make_sandstone_butte('SM_Sinai_Boulder_A', 67, R=1.35, RY=1.05, H=1.15, n=64, kind='boulder', strata=3, jag=1.20, lobe=0.14), 3.0)
    out['SM_Sinai_Boulder_B'] = _box_uv(make_sandstone_butte('SM_Sinai_Boulder_B', 71, R=1.05, RY=0.88, H=1.50, n=64, kind='boulder', strata=3, jag=1.35, lobe=0.16), 3.0)
    return out


# ---------------------------------------------------------------------------
#  MAIN
# ---------------------------------------------------------------------------
def main():
    clear_scene()
    os.makedirs(MESH_DIR, exist_ok=True)
    init_sign_mats()
    objs = {}
    objs['SM_Sinai_Gantry'] = build_gantry('SM_Sinai_Gantry')
    objs['SM_Sinai_FinishGate'] = build_gantry('SM_Sinai_FinishGate', half=11.0, zb=8.8, truss_d=2.0, banner_w=18.0, banner_h=4.6,
                                               tower_hw=0.62, plinth=2.5, big=True, flags=True, sponsor_base=3)
    objs['SM_Sinai_RoadBoard'] = build_road_board()
    objs['SM_Sinai_Grandstand'] = build_grandstand()
    objs['SM_Sinai_Barrier'] = build_barrier()
    objs['SM_Sinai_FlagPole'] = build_flagpole()
    objs['SM_Sinai_DuneMarker'] = build_dune_marker()
    objs['SM_Sinai_Tent'] = build_tent()
    objs['SM_Sinai_TireStack'] = build_tire_stack()
    objs['SM_Sinai_LampPost'] = build_lamp_post()
    objs['SM_Sinai_Palm'] = build_palm()
    objs['SM_Sinai_Building_A'] = build_building_a()
    objs['SM_Sinai_Building_B'] = build_building_b()
    objs['SM_Sinai_Building_C'] = build_building_c()
    objs['SM_Sinai_Building_D'] = build_building_d()
    objs['SM_Sinai_Mosque'] = build_mosque()
    objs.update(build_sandstone())

    # ---------------- previews ----------------
    R = RENDER_DIR
    studio_render(os.path.join(R, 'Preview_Sinai_Gantry.png'), [objs['SM_Sinai_Gantry']], direction=(0.78, 0.50, 0.14), res=(1280, 720), samples=18,
                  ground_z=0.0, focal=50, distance=36.0, target=(0, 0, 6.2))
    studio_render(os.path.join(R, 'Preview_Sinai_FinishGate.png'), [objs['SM_Sinai_FinishGate']], direction=(0.76, 0.52, 0.14), res=(1280, 720), samples=18,
                  ground_z=0.0, focal=48, distance=46.0, target=(0, 0, 7.5))
    studio_render(os.path.join(R, 'Preview_Sinai_Grandstand.png'), [objs['SM_Sinai_Grandstand']], direction=(0.86, 0.42, 0.22), res=(1200, 680), samples=18,
                  ground_z=0.0, focal=50, distance=26.0, target=(-0.3, 0, 2.7))
    # small props lineup along X
    lineup = ['SM_Sinai_RoadBoard', 'SM_Sinai_Barrier', 'SM_Sinai_FlagPole', 'SM_Sinai_DuneMarker', 'SM_Sinai_TireStack', 'SM_Sinai_Tent', 'SM_Sinai_LampPost']
    xs = [0.0, 2.2, 4.6, 7.0, 8.6, 13.0, 18.6]
    for nme, x in zip(lineup, xs):
        objs[nme].location.x = x
    bpy.context.view_layer.update()
    studio_render(os.path.join(R, 'Preview_Sinai_SmallProps.png'), [objs[n] for n in lineup], direction=(0.26, 0.92, 0.16), res=(1500, 560), samples=18,
                  ground_z=0.0, focal=56, distance=32.0, target=(10.0, 0.0, 4.0))
    for nme in lineup:
        objs[nme].location.x = 0.0
    studio_render(os.path.join(R, 'Preview_Sinai_Palm.png'), [objs['SM_Sinai_Palm']], direction=(0.62, 0.72, 0.16), res=(820, 900), samples=18,
                  ground_z=0.0, focal=56, distance=21.0, target=(0.9, 0.2, 4.4))
    # city lineup along Y
    city = [('SM_Sinai_Building_A', 0.0, 0.0), ('SM_Sinai_Building_B', 0.0, 19.0), ('SM_Sinai_Building_C', 0.0, 43.0),
            ('SM_Sinai_Building_D', 0.0, 61.0), ('SM_Sinai_Mosque', 0.0, 76.0)]
    for nme, x, y in city:
        objs[nme].location = (x, y, 0.0)
    bpy.context.view_layer.update()
    studio_render(os.path.join(R, 'Preview_Sinai_City.png'), [objs[c[0]] for c in city], direction=(0.72, 0.60, 0.20), res=(1500, 720), samples=18,
                  ground_z=0.0, focal=46, distance=92.0, target=(0.0, 38.0, 11.5), key_color=(1.0, 0.80, 0.62))
    for nme, x, y in city:
        objs[nme].location = (0.0, 0.0, 0.0)
    bpy.context.view_layer.update()
    # sandstone cliff modules lineup along Y
    cliffs = [('SM_Sinai_Cliff_A', 0.0), ('SM_Sinai_Cliff_B', 48.0), ('SM_Sinai_Mesa', 96.0), ('SM_Sinai_Spire', 128.0)]
    for nme, y in cliffs:
        objs[nme].location = (0.0, y, 0.0)
    bpy.context.view_layer.update()
    studio_render(os.path.join(R, 'Preview_Sinai_Sandstone.png'), [objs[c[0]] for c in cliffs], direction=(0.66, 0.66, 0.30), res=(1600, 720), samples=16,
                  ground_z=0.0, focal=46, distance=152.0, target=(0.0, 62.0, 12.0), key_color=(1.0, 0.84, 0.66))
    for nme, y in cliffs:
        objs[nme].location = (0.0, 0.0, 0.0)
    bpy.context.view_layer.update()

    save_blend(os.path.join(ROOT, 'ArtSource', 'Blender', 'Sinai.blend'))
    for name, obj in objs.items():
        export_fbx(obj, os.path.join(MESH_DIR, name + '.fbx'))
    print('[FuelRace] sinai props done: %d objects' % len(objs))


if __name__ == '__main__':
    main()