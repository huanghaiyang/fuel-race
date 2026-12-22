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
#  SHARM EL-SHEIKH CITY BUILDINGS  (metric scale, PBR slots 'Bld*' + world box UVs)
#  Real-world proportions: ground floor 4.2-4.4 m, upper floors 3.4-3.5 m, hotel
#  window bays 3.8-4.0 m, windows 1.7-2.2 m wide. Every textured slot is prefixed
#  'Bld' so AFuelWorld::GetPaletteMID routes it to M_BuildingPBR (Poly Haven CC0
#  plaster / white render / red clay plaster / sandstone ashlar / tiled concrete).
# ---------------------------------------------------------------------------
BLD_PL = 'BldPlaster'      # beige sand plaster walls      (beige_wall_001, 3.0 m tile)
BLD_TC = 'BldTerracotta'   # red-ochre clay plaster trims  (red_plaster_weathered, 2.0 m tile)
BLD_WH = 'BldWhite'        # white lime-render trim/domes  (plastered_wall_05, 2.0 m tile)
BLD_SS = 'BldSandstone'    # sandstone ashlar base        (large_sandstone_blocks, 3.0 m tile)
BLD_CC = 'BldConcrete'     # tiled concrete facade panels (concrete_tile_facade, 2.1 m tile)
BLD_GL = 'Glass'
BLD_MT = 'Metal'
BLD_YL = 'Yellow'
BLD_AW = 'Awn'
BLD_NE = 'Neon'


def _p_face(face, plane, d, u, z, th=0.0, w=0.0, h=0.0):
    """Face-local placement: face in ('X+','X-','Y+','Y-'), `plane` is the wall coordinate on that axis,
    `d` is distance proud of the wall, `u` the along-wall coordinate, `z` the height."""
    s = 1.0 if face[1] == '+' else -1.0
    if face[0] == 'X':
        return (plane + s * d, u, z), (th, w, h)
    return (u, plane + s * d, z), (w, th, h)


def _wb(B, face, plane, d, u, z, th, w, h, mat, bevel=0.0):
    c, s = _p_face(face, plane, d, u, z, th, w, h)
    B.box(center=c, size=s, mat=mat, bevel=bevel)


def _disc(B, face, plane, d, u, z, r, th, mat, segs=18):
    s = 1.0 if face[1] == '+' else -1.0
    if face[0] == 'X':
        B.cyl((plane + s * d, u, z), (plane + s * (d + th), u, z), r, mat, segs=segs, smooth=False)
    else:
        B.cyl((u, plane + s * d, z), (u, plane + s * (d + th), z), r, mat, segs=segs, smooth=False)


def _win(B, face, plane, u, zc, w=1.8, h=1.5, frame=BLD_WH, glass=BLD_GL, proud=0.10, fr=0.12, mull=True, sill=True):
    """Rectangular window: recessed-looking glass plate + proud lintel / sill / jambs (+ centre mullion)."""
    _wb(B, face, plane, proud * 0.42, u, zc, 0.05, w, h, glass)
    _wb(B, face, plane, proud * 0.92, u, zc + h * 0.5 + fr * 0.5, 0.12, w + 2 * fr, fr, frame)
    sb = fr * 1.25 if sill else fr
    _wb(B, face, plane, proud * (1.06 if sill else 0.92), u, zc - h * 0.5 - sb * 0.5, 0.14 if sill else 0.12, w + 2.4 * fr, sb, frame)
    for sg in (-1, 1):
        _wb(B, face, plane, proud * 0.92, u + sg * (w * 0.5 + fr * 0.5), zc, 0.12, fr, h, frame)
    if mull:
        _wb(B, face, plane, proud * 0.86, u, zc, 0.10, 0.055, h, frame)


def _arch_win(B, face, plane, u, z0, w, h_rect, frame=BLD_WH, glass=BLD_GL, proud=0.11, fr=0.12, sill=True):
    """Round-headed (horseshoe-free) arched window: glass plate + semicircle + arch ring + jambs + sill."""
    zc = z0 + h_rect * 0.5
    _wb(B, face, plane, proud * 0.40, u, zc, 0.05, w, h_rect, glass)
    _disc(B, face, plane, proud * 0.42, u, z0 + h_rect, w * 0.5, 0.05, glass, segs=16)
    _disc(B, face, plane, proud * 0.40 - 0.012, u, z0 + h_rect, w * 0.5 + fr, 0.045, frame, segs=18)
    sb = fr * 1.2 if sill else fr
    _wb(B, face, plane, proud * 0.92, u, z0 - sb * 0.5, 0.14, w + 2.4 * fr, sb, frame)
    for sg in (-1, 1):
        _wb(B, face, plane, proud * 0.92, u + sg * (w * 0.5 + fr * 0.5), zc, 0.12, fr, h_rect, frame)


def _dome(B, cx, cy, z0, profile, mat=BLD_WH, segs=28):
    B.lathe(profile, mat, axis='z', origin=(cx, cy, z0), segs=segs, closed=False, smooth=True)


def _merlons_x(B, x, y0, y1, z, n, mat=BLD_WH, w=0.55, d=0.34, h=0.58):
    """Crenellation row along Y at fixed X."""
    step = (y1 - y0) / n
    for i in range(n):
        B.box(center=(x, y0 + (i + 0.5) * step, z + h * 0.5), size=(d, w, h), mat=mat, bevel=0.03)


def _merlons_y(B, y, x0, x1, z, n, mat=BLD_WH, w=0.55, d=0.34, h=0.58):
    step = (x1 - x0) / n
    for i in range(n):
        B.box(center=(x0 + (i + 0.5) * step, y, z + h * 0.5), size=(w, d, h), mat=mat, bevel=0.03)


def _ac_unit(B, cx, cy, z, mat=BLD_CC):
    B.box(center=(cx, cy, z + 0.47), size=(1.9, 1.25, 0.94), mat=mat, bevel=0.05)
    B.cyl(P(cx - 0.45, cy, z + 0.96), P(cx - 0.45, cy, z + 1.0), 0.40, BLD_GL, segs=14)
    B.cyl(P(cx + 0.45, cy, z + 0.96), P(cx + 0.45, cy, z + 1.0), 0.40, BLD_GL, segs=14)


def _water_tank(B, cx, cy, z, r=1.15, h=1.9):
    B.cyl(P(cx, cy, z), P(cx, cy, z + 0.25), r * 0.95, BLD_CC, segs=16)
    B.cyl(P(cx, cy, z + 0.25), P(cx, cy, z + 0.25 + h), r, BLD_WH, segs=18)
    B.cyl(P(cx, cy, z + 0.25 + h), P(cx, cy, z + 0.25 + h + 0.42), r, BLD_YL, segs=18, r1=r * 0.22)


def build_building_a():
    """Beach hotel: ground lobby + 6 room floors (H=24.8 m, parapet 25.8 m), 16 m deep x 24 m wide, balconies on +X."""
    B = Builder('SM_Sinai_Building_A')
    HX, HY = 8.0, 12.0
    HGF, FH, NF = 4.4, 3.4, 6
    H = HGF + NF * FH                     # 24.8
    B.box(center=(0, 0, H * 0.5), size=(2 * HX, 2 * HY, H), mat=BLD_PL, bevel=0.10, segs=2)
    B.box(center=(0, 0, 0.36), size=(2 * HX + 0.5, 2 * HY + 0.5, 0.72), mat=BLD_SS, bevel=0.04)
    # terracotta end piers on the street front
    for sy in (-1, 1):
        B.box(center=(HX + 0.08, sy * (HY - 0.52), H * 0.5), size=(0.55, 1.2, H), mat=BLD_TC, bevel=0.05)
    # painted slab bands at every upper floor line
    for f in range(NF):
        z = HGF + f * FH
        B.box(center=(HX + 0.07, 0, z), size=(0.22, 2 * HY + 0.36, 0.26), mat=BLD_WH, bevel=0.03)
        B.box(center=(-HX - 0.07, 0, z), size=(0.22, 2 * HY + 0.36, 0.26), mat=BLD_WH, bevel=0.03)
        for sy in (-1, 1):
            B.box(center=(0, sy * (HY + 0.07), z), size=(2 * HX, 0.22, 0.26), mat=BLD_WH, bevel=0.03)
    # roof cornice + parapet with terracotta coping
    B.box(center=(0, 0, H + 0.18), size=(2 * HX + 0.66, 2 * HY + 0.66, 0.36), mat=BLD_WH, bevel=0.05)
    PH = 1.0
    for sx in (-1, 1):
        B.box(center=(sx * (HX - 0.14), 0, H + 0.36 + PH * 0.5), size=(0.30, 2 * HY + 0.4, PH), mat=BLD_CC, bevel=0.03)
        B.box(center=(sx * (HX - 0.14), 0, H + 0.36 + PH + 0.05), size=(0.44, 2 * HY + 0.5, 0.10), mat=BLD_TC, bevel=0.02)
    for sy in (-1, 1):
        B.box(center=(0, sy * (HY - 0.14), H + 0.36 + PH * 0.5), size=(2 * HX - 0.5, 0.30, PH), mat=BLD_CC, bevel=0.03)
        B.box(center=(0, sy * (HY - 0.14), H + 0.36 + PH + 0.05), size=(2 * HX - 0.5, 0.44, 0.10), mat=BLD_TC, bevel=0.02)
    # front bays: 6 balconied room bays, 3.8 m centres
    bays = [-9.5 + i * 3.8 for i in range(6)]
    for f in range(NF):
        fl = HGF + f * FH
        for yb in bays:
            # recessed sliding-door + side light behind the balcony
            _win(B, 'X+', HX, yb, fl + 1.88, w=2.35, h=2.15, frame=BLD_WH, fr=0.11)
            # balcony slab
            B.box(center=(HX + 0.70, yb, fl + 0.10), size=(1.40, 3.05, 0.20), mat=BLD_WH, bevel=0.03)
            # glass balustrade + posts + top rail
            B.box(center=(HX + 1.34, yb, fl + 0.20 + 0.46), size=(0.05, 2.86, 0.86), mat=BLD_GL)
            B.box(center=(HX + 1.34, yb, fl + 1.10), size=(0.09, 3.05, 0.07), mat=BLD_WH, bevel=0.02)
            for sy in (-1, 1):
                B.box(center=(HX + 1.34, yb + sy * 1.46, fl + 0.62), size=(0.08, 0.08, 0.98), mat=BLD_WH)
            B.box(center=(HX + 0.06, yb, fl + 0.88), size=(0.10, 2.9, 0.06), mat=BLD_WH)  # side rail tie
    # back facade: plain punched windows (6 bays x 6 floors)
    for f in range(NF):
        fl = HGF + f * FH
        for yb in bays:
            _win(B, 'X-', -HX, yb, fl + 1.82, w=1.7, h=1.5, fr=0.11)
    # side facades: 3 window columns x 6 floors
    for face, plane in (('Y+', HY), ('Y-', -HY)):
        for f in range(NF):
            fl = HGF + f * FH
            for ux in (-4.6, 0.0, 4.6):
                _win(B, face, plane, ux, fl + 1.82, w=1.8, h=1.5, fr=0.11)
    # ground floor: lobby glazing, entrance portal, canopy, steps
    for yg in (-9.0, -5.4, 5.4, 9.0):
        _win(B, 'X+', HX, yg, 2.45, w=2.55, h=3.0, frame=BLD_WH, fr=0.14, mull=True)
    _wb(B, 'X+', HX, 0.07, 0.0, 1.95, 0.08, 3.3, 3.5, BLD_GL)
    for yg in (-1.68, 0.0, 1.68):
        _wb(B, 'X+', HX, 0.13, yg, 1.95, 0.10, 0.12, 3.5, BLD_WH)
    _wb(B, 'X+', HX, 0.13, 0.0, 3.76, 0.12, 3.7, 0.15, BLD_WH)
    B.box(center=(HX + 1.65, 0, 4.06), size=(3.30, 7.4, 0.30), mat=BLD_TC, bevel=0.05)
    B.box(center=(HX + 3.22, 0, 3.86), size=(0.10, 7.4, 0.12), mat=BLD_YL)
    for sy in (-3.2, 3.2):
        B.cyl(P(HX + 2.95, sy, 0.0), P(HX + 2.95, sy, 3.92), 0.24, BLD_WH, segs=14)
        B.cyl(P(HX + 2.95, sy, 0.0), P(HX + 2.95, sy, 0.22), 0.34, BLD_WH, segs=14)
    B.box(center=(HX + 0.95, 0, 0.16), size=(1.1, 6.6, 0.32), mat=BLD_SS, bevel=0.03)
    B.box(center=(HX + 1.55, 0, 0.08), size=(1.3, 7.2, 0.16), mat=BLD_SS, bevel=0.03)
    # ground floor side + back shopfronts
    for face, plane in (('Y+', HY), ('Y-', -HY)):
        for ux in (-3.2, 3.2):
            _win(B, face, plane, ux, 2.35, w=2.6, h=2.6, fr=0.13)
    for yg in (-6.4, 0.0, 6.4):
        _win(B, 'X-', -HX, yg, 2.35, w=2.6, h=2.6, fr=0.13)
    # roof: floor slab, stair bulkhead, tanks, AC banks, antenna
    ZR = H + 0.36
    B.box(center=(0, 0, ZR + 0.04), size=(2 * HX - 0.7, 2 * HY - 0.7, 0.08), mat=BLD_CC)
    B.box(center=(-3.6, 3.6, ZR + 1.45), size=(3.4, 4.4, 2.9), mat=BLD_PL, bevel=0.06)
    B.box(center=(-3.6, 3.6, ZR + 2.98), size=(3.8, 4.8, 0.20), mat=BLD_WH, bevel=0.03)
    B.box(center=(-1.84, 3.6, ZR + 1.05), size=(0.08, 0.95, 2.05), mat=BLD_GL)
    for ty in (-8.2, -4.8, -1.4):
        _water_tank(B, -2.2, ty, ZR + 0.08)
    for k in range(3):
        _ac_unit(B, 1.4 + k * 2.4, -6.0, ZR + 0.08)
    B.tube([(5.8, -10.2, ZR), (5.8, -10.2, ZR + 4.2)], 0.07, BLD_MT, sides=8, radii=[0.11, 0.035])
    B.box(center=(5.8, -9.55, ZR + 3.85), size=(0.06, 1.25, 0.06), mat=BLD_MT)
    return _box_uv(B.finalize(weighted=True), 3.0)


def build_building_b():
    """Domed resort block: ground + 4 floors (H=18.0 m), 16 x 16 m, corner turrets, drum + dome to 28.5 m."""
    B = Builder('SM_Sinai_Building_B')
    HX = HY = 8.0
    HGF, FH, NF = 4.4, 3.4, 4
    H = HGF + NF * FH                     # 18.0
    B.box(center=(0, 0, H * 0.5), size=(2 * HX, 2 * HY, H), mat=BLD_PL, bevel=0.12, segs=2)
    B.box(center=(0, 0, 0.45), size=(2 * HX + 0.5, 2 * HY + 0.5, 0.90), mat=BLD_SS, bevel=0.05)
    # terracotta string courses
    for f in range(NF):
        z = HGF + f * FH
        B.box(center=(0, 0, z), size=(2 * HX + 0.30, 2 * HY + 0.30, 0.22), mat=BLD_TC, bevel=0.03)
    # corner turrets with conical clay caps
    for sx in (-1, 1):
        for sy in (-1, 1):
            tx, ty = sx * (HX - 0.85), sy * (HY - 0.85)
            B.cyl(P(tx, ty, H - 0.4), P(tx, ty, H + 2.5), 1.08, BLD_WH, segs=18)
            B.cyl(P(tx, ty, H + 2.5), P(tx, ty, H + 2.75), 1.30, BLD_TC, segs=18)
            B.lathe([(1.16, 0.0), (1.02, 0.45), (0.62, 1.25), (0.24, 1.72), (0.001, 1.86)], BLD_TC, axis='z',
                    origin=(tx, ty, H + 2.75), segs=18, closed=False, smooth=True)
    # roof cornice + parapet
    B.box(center=(0, 0, H + 0.22), size=(2 * HX + 0.66, 2 * HY + 0.66, 0.44), mat=BLD_WH, bevel=0.05)
    PH = 0.72
    for sx in (-1, 1):
        B.box(center=(sx * (HX - 0.14), 0, H + 0.44 + PH * 0.5), size=(0.28, 2 * HY + 0.3, PH), mat=BLD_CC, bevel=0.03)
    for sy in (-1, 1):
        B.box(center=(0, sy * (HY - 0.14), H + 0.44 + PH * 0.5), size=(2 * HX - 0.4, 0.28, PH), mat=BLD_CC, bevel=0.03)
    # upper floors: arched windows, 3 bays on each face
    for face, plane in (('X+', HX), ('X-', -HX), ('Y+', HY), ('Y-', -HY)):
        for f in range(NF):
            fl = HGF + f * FH
            for ub in (-4.6, 0.0, 4.6):
                _arch_win(B, face, plane, ub, fl + 0.92, w=1.55, h_rect=1.72, fr=0.12)
    # ground floor: shop arches on front + sides, plain arch on back
    for face, plane in (('X+', HX), ('Y+', HY), ('Y-', -HY), ('X-', -HX)):
        for ub in (-5.0, 5.0):
            _arch_win(B, face, plane, ub, 1.05, w=2.35, h_rect=1.95, fr=0.14)
    # entrance portal on +X
    _arch_win(B, 'X+', HX, 0.0, 0.35, w=2.45, h_rect=2.55, fr=0.16)
    _wb(B, 'X+', HX, 0.16, 0.0, 1.62, 0.12, 0.08, 3.05, BLD_WH)
    for sy in (-1, 1):
        B.box(center=(HX + 0.20, sy * 1.72, 2.05), size=(0.42, 0.46, 4.1), mat=BLD_SS, bevel=0.04)
    B.box(center=(HX + 0.22, 0, 4.22), size=(0.48, 4.1, 0.36), mat=BLD_TC, bevel=0.04)
    B.box(center=(HX + 1.18, 0, 3.72), size=(1.9, 4.4, 0.22), mat=BLD_AW, bevel=0.03)
    B.box(center=(HX + 0.92, 0, 0.11), size=(1.0, 4.6, 0.22), mat=BLD_SS, bevel=0.03)
    # central balcony on floor 2 front
    fl2 = HGF + 2 * FH
    B.box(center=(HX + 0.62, 0, fl2 + 0.10), size=(1.24, 4.3, 0.20), mat=BLD_WH, bevel=0.03)
    B.box(center=(HX + 1.18, 0, fl2 + 1.12), size=(0.09, 4.3, 0.07), mat=BLD_MT, bevel=0.02)
    for k in range(6):
        B.box(center=(HX + 1.18, -1.85 + k * 0.74, fl2 + 0.64), size=(0.05, 0.05, 0.92), mat=BLD_MT)
    # drum + dome
    B.cyl(P(0, 0, H + 0.44), P(0, 0, H + 3.70), 4.55, BLD_WH, segs=32)
    for k in range(10):
        a = TAU * k / 10
        cx, cy = 4.55 * math.cos(a), 4.55 * math.sin(a)
        B.box(center=(cx, cy, H + 2.05), size=(0.12, 0.95, 1.85), mat=BLD_GL, rot=(0, 0, a + math.pi / 2))
        B.box(center=(cx * 1.02, cy * 1.02, H + 1.08), size=(0.18, 1.25, 0.14), mat=BLD_WH, rot=(0, 0, a + math.pi / 2))
        B.box(center=(4.635 * math.cos(a + 0.314), 4.635 * math.sin(a + 0.314), H + 2.07),
              size=(0.22, 0.30, 2.55), mat=BLD_WH, rot=(0, 0, a + 0.314 + math.pi / 2))
    dome_prof = [(4.72, 0.0), (4.80, 0.30), (4.42, 1.55), (3.42, 2.95), (2.10, 3.88), (0.86, 4.34), (0.22, 4.52),
                 (0.22, 5.25), (0.42, 5.38), (0.001, 5.44)]
    _dome(B, 0, 0, H + 3.70, dome_prof, BLD_WH, segs=32)
    B.sphere((0, 0, H + 3.70 + 5.72), 0.30, BLD_MT, subdiv=2)
    B.sphere((0, 0, H + 3.70 + 5.98), 0.20, BLD_YL, subdiv=2)
    # roof ancillaries (back half clear of the drum)
    ZR = H + 0.44
    _water_tank(B, -5.6, 3.6, ZR, r=0.92, h=1.65)
    _water_tank(B, -5.6, -3.6, ZR, r=0.92, h=1.65)
    _ac_unit(B, 5.2, 4.2, ZR)
    _ac_unit(B, 5.2, -4.2, ZR)
    return _box_uv(B.finalize(weighted=True), 3.0)


def build_building_c():
    """Low resort wing: ground + 1 floor (H=7.4 m), 12 m deep x 24 m wide, front arcade of 9 columns, 4 domes."""
    B = Builder('SM_Sinai_Building_C')
    HX, HY = 6.0, 12.0
    HGF, FH, NF = 4.0, 3.4, 1
    H = HGF + NF * FH                     # 7.4
    B.box(center=(0, 0, H * 0.5), size=(2 * HX, 2 * HY, H), mat=BLD_PL, bevel=0.10, segs=2)
    B.box(center=(0, 0, 0.36), size=(2 * HX + 0.5, 2 * HY + 0.5, 0.72), mat=BLD_SS, bevel=0.04)
    # arcade roof slab + terracotta coping + arcade beam
    AD = 2.0
    B.box(center=(HX + AD * 0.5, 0, 4.06), size=(AD + 0.35, 2 * HY + 0.5, 0.34), mat=BLD_WH, bevel=0.04)
    B.box(center=(HX + AD + 0.02, 0, 4.30), size=(0.46, 2 * HY + 0.6, 0.14), mat=BLD_TC, bevel=0.03)
    B.box(center=(HX + AD - 0.10, 0, 3.62), size=(0.34, 2 * HY + 0.3, 0.52), mat=BLD_WH, bevel=0.03)
    # colonnade: 9 square columns
    for k in range(9):
        yc = -11.2 + k * 2.8
        B.box(center=(HX + AD - 0.10, yc, 0.19), size=(0.66, 0.66, 0.38), mat=BLD_SS, bevel=0.04)
        B.box(center=(HX + AD - 0.10, yc, 2.02), size=(0.46, 0.46, 3.28), mat=BLD_WH, bevel=0.04)
        B.box(center=(HX + AD - 0.10, yc, 3.74), size=(0.66, 0.66, 0.24), mat=BLD_WH, bevel=0.04)
    # under-arcade shopfronts
    for yg in (-9.4, -4.7, 0.0, 4.7, 9.4):
        _win(B, 'X+', HX, yg, 1.85, w=3.45, h=3.0, fr=0.14, mull=True)
    # upper terrace: glass balustrade segments + top rail, 6 bays
    bays = [-10.0 + i * 4.0 for i in range(6)]
    for yb in bays:
        _win(B, 'X+', HX, yb, 5.55, w=1.85, h=2.15, fr=0.11)
        B.box(center=(HX + AD - 0.05, yb, 4.56), size=(0.05, 3.1, 0.84), mat=BLD_GL)
        B.box(center=(HX + AD - 0.05, yb, 5.02), size=(0.09, 3.16, 0.07), mat=BLD_WH, bevel=0.02)
        for sy in (-1, 1):
            B.box(center=(HX + AD - 0.05, yb + sy * 1.56, 4.55), size=(0.08, 0.08, 0.98), mat=BLD_WH)
    # string course + roof cornice + parapet
    B.box(center=(0, 0, HGF), size=(2 * HX + 0.28, 2 * HY + 0.28, 0.22), mat=BLD_TC, bevel=0.03)
    B.box(center=(0, 0, H + 0.16), size=(2 * HX + 0.6, 2 * HY + 0.6, 0.32), mat=BLD_WH, bevel=0.04)
    PH = 0.62
    for sx in (-1, 1):
        B.box(center=(sx * (HX - 0.14), 0, H + 0.32 + PH * 0.5), size=(0.28, 2 * HY + 0.3, PH), mat=BLD_CC, bevel=0.03)
    for sy in (-1, 1):
        B.box(center=(0, sy * (HY - 0.14), H + 0.32 + PH * 0.5), size=(2 * HX - 0.4, 0.28, PH), mat=BLD_CC, bevel=0.03)
        B.box(center=(0, sy * (HY - 0.14), H + 0.32 + PH + 0.04), size=(2 * HX - 0.2, 0.42, 0.09), mat=BLD_TC, bevel=0.02)
    # side + back windows
    for face, plane in (('Y+', HY), ('Y-', -HY)):
        for ux in (-2.6, 2.6):
            _win(B, face, plane, ux, 5.5, w=1.7, h=1.6, fr=0.11)
        for ux in (-2.6, 2.6):
            _win(B, face, plane, ux, 2.0, w=2.2, h=2.4, fr=0.13)
    for yg in (-7.0, -2.4, 2.4, 7.0):
        _win(B, 'X-', -HX, yg, 5.5, w=1.7, h=1.6, fr=0.11)
    for yg in (-6.0, 0.0, 6.0):
        _win(B, 'X-', -HX, yg, 2.0, w=2.4, h=2.4, fr=0.13)
    # four white domes on drums
    ZR = H + 0.32
    for yd in (-8.1, -2.7, 2.7, 8.1):
        B.cyl(P(-1.2, yd, ZR), P(-1.2, yd, ZR + 1.25), 1.95, BLD_WH, segs=24)
        B.cyl(P(-1.2, yd, ZR + 1.25), P(-1.2, yd, ZR + 1.40), 2.12, BLD_TC, segs=24)
        prof = [(2.02, 0.0), (2.08, 0.14), (1.90, 0.68), (1.44, 1.26), (0.84, 1.68), (0.28, 1.88), (0.001, 1.92)]
        _dome(B, -1.2, yd, ZR + 1.40, prof, BLD_WH, segs=24)
        B.sphere((-1.2, yd, ZR + 1.40 + 2.08), 0.15, BLD_YL, subdiv=2)
    _water_tank(B, 3.6, 0.0, ZR, r=0.85, h=1.5)
    _ac_unit(B, 3.4, 6.0, ZR)
    _ac_unit(B, 3.4, -6.0, ZR)
    return _box_uv(B.finalize(weighted=True), 3.0)


def build_building_d():
    """Glass curtain-wall tower: 2-storey sandstone podium + 10 floors (parapet 42.8 m), antenna mast to 50.4 m."""
    B = Builder('SM_Sinai_Building_D')
    HX = HY = 7.5
    HFG, FH = 4.2, 3.5
    HP = 7.8                             # podium: 4.2 ground + 3.6 mezzanine
    NF = 10
    HT = HP + NF * FH                    # 42.8 tower top
    TH = 6.7                             # tower half size
    # podium
    B.box(center=(0, 0, HP * 0.5), size=(2 * HX, 2 * HY, HP), mat=BLD_SS, bevel=0.12, segs=2)
    B.box(center=(0, 0, HP + 0.16), size=(2 * HX + 0.7, 2 * HY + 0.7, 0.32), mat=BLD_WH, bevel=0.04)
    # podium parapet
    for sx in (-1, 1):
        B.box(center=(sx * (HX - 0.14), 0, HP + 0.32 + 0.35), size=(0.28, 2 * HY + 0.3, 0.70), mat=BLD_CC, bevel=0.03)
    for sy in (-1, 1):
        B.box(center=(0, sy * (HY - 0.14), HP + 0.32 + 0.35), size=(2 * HX - 0.4, 0.28, 0.70), mat=BLD_CC, bevel=0.03)
    # podium lobby glazing (+X) and side/back shopfront bays
    _wb(B, 'X+', HX, 0.08, 0.0, 2.45, 0.10, 9.0, 4.3, BLD_GL)
    for yg in (-4.5, -1.5, 1.5, 4.5):
        _wb(B, 'X+', HX, 0.16, yg, 2.45, 0.12, 0.16, 4.3, BLD_WH)
    _wb(B, 'X+', HX, 0.16, 0.0, 4.68, 0.14, 9.3, 0.18, BLD_WH)
    _wb(B, 'X+', HX, 0.16, 0.0, 0.22, 0.14, 9.3, 0.20, BLD_WH)
    for face, plane in (('Y+', HY), ('Y-', -HY), ('X-', -HX)):
        for ub in (-4.0, 0.0, 4.0):
            _win(B, face, plane, ub, 2.4, w=2.7, h=3.0, fr=0.14, frame=BLD_WH)
    # entrance canopy + neon strip + columns
    B.box(center=(HX + 1.7, 0, 4.92), size=(3.4, 5.6, 0.24), mat=BLD_MT, bevel=0.04)
    B.box(center=(HX + 1.7, 0, 4.78), size=(3.2, 5.2, 0.07), mat=BLD_NE)
    for sy in (-2.2, 2.2):
        B.cyl(P(HX + 3.0, sy, 0.0), P(HX + 3.0, sy, 4.82), 0.19, BLD_WH, segs=14)
    B.box(center=(HX + 1.2, 0, 0.10), size=(2.2, 6.4, 0.20), mat=BLD_SS, bevel=0.03)
    # tower shaft: concrete spandrel core + full-height glazing skin + white mullion fins
    B.box(center=(0, 0, HP + (HT - HP) * 0.5), size=(2 * TH, 2 * TH, HT - HP), mat=BLD_CC, bevel=0.08)
    GZ0, GZ1 = HP + 0.95, HT - 0.75
    GZC, GZH = (GZ0 + GZ1) * 0.5, (GZ1 - GZ0)
    for sx in (-1, 1):
        B.box(center=(sx * (TH + 0.05), 0, GZC), size=(0.10, 2 * TH - 2.4, GZH), mat=BLD_GL)
        B.box(center=(sx * (TH - 0.66), 0, HP + 0.48), size=(0.08, 2 * TH - 2.5, 0.85), mat=BLD_GL)
    for sy in (-1, 1):
        B.box(center=(0, sy * (TH + 0.05), GZC), size=(2 * TH - 2.4, 0.10, GZH), mat=BLD_GL)
        B.box(center=(0, sy * (TH - 0.66), HP + 0.48), size=(2 * TH - 2.5, 0.08, 0.85), mat=BLD_GL)
    # vertical mullion fins on all four faces
    for u in (-5.25, -2.6, 0.0, 2.6, 5.25):
        for sx in (-1, 1):
            B.box(center=(sx * (TH + 0.11), u, GZC), size=(0.18, 0.22, GZH), mat=BLD_WH, bevel=0.02)
        for sy in (-1, 1):
            B.box(center=(u, sy * (TH + 0.11), GZC), size=(0.22, 0.18, GZH), mat=BLD_WH, bevel=0.02)
    # corner sandstone piers
    for sx in (-1, 1):
        for sy in (-1, 1):
            B.box(center=(sx * (TH + 0.18), sy * (TH + 0.18), HP + (HT - HP) * 0.5), size=(1.15, 1.15, HT - HP + 0.2),
                  mat=BLD_SS, bevel=0.06)
    # horizontal spandrel bands at every floor + terracotta accent band at the top
    for k in range(1, NF):
        z = HP + k * FH - 0.30
        B.box(center=(0, 0, z), size=(2 * TH + 0.34, 2 * TH + 0.34, 0.42), mat=BLD_CC, bevel=0.03)
    B.box(center=(0, 0, HT - 0.28), size=(2 * TH + 0.42, 2 * TH + 0.42, 0.56), mat=BLD_TC, bevel=0.04)
    # crown
    B.box(center=(0, 0, HT + 0.10), size=(2 * TH + 0.5, 2 * TH + 0.5, 0.22), mat=BLD_WH, bevel=0.03)
    B.box(center=(0, 0, HT + 0.90), size=(2 * TH - 3.2, 2 * TH - 3.2, 1.40), mat=BLD_PL, bevel=0.06)
    B.box(center=(0, 0, HT + 2.05), size=(2 * TH - 6.2, 2 * TH - 6.2, 1.00), mat=BLD_TC, bevel=0.05)
    _ac_unit(B, -3.6, 4.4, HT + 0.22)
    _ac_unit(B, 1.8, 4.6, HT + 0.22)
    B.tube([(0, 0, HT + 2.4), (0, 0, HT + 7.6)], 0.10, BLD_MT, sides=10, radii=[0.17, 0.05])
    B.sphere((0, 0, HT + 7.78), 0.30, BLD_NE, subdiv=2)
    B.box(center=(0, 0.95, HT + 5.9), size=(0.07, 1.85, 0.07), mat=BLD_MT)
    return _box_uv(B.finalize(weighted=True), 3.0)


def build_mosque():
    """Sharm el-Sheikh grand mosque: 18 x 18 m hall (H=12.2 m), sandstone plinth, pishtaq portal, drum + dome
    (top 23 m) and four 27.6 m minarets with twin balconies."""
    B = Builder('SM_Sinai_Mosque')
    HX = HY = 9.0
    H = 12.2
    B.box(center=(0, 0, 0.75), size=(2 * HX + 1.0, 2 * HY + 1.0, 1.50), mat=BLD_SS, bevel=0.08)
    B.box(center=(0, 0, H * 0.5 + 0.4), size=(2 * HX, 2 * HY, H), mat=BLD_PL, bevel=0.14, segs=2)
    # corner pilasters
    for sx in (-1, 1):
        for sy in (-1, 1):
            B.box(center=(sx * (HX - 0.10), sy * (HY - 0.10), H * 0.5 + 0.4), size=(1.15, 1.15, H), mat=BLD_WH, bevel=0.05)
    # cornice + parapet with crenellations
    B.box(center=(0, 0, H + 0.42), size=(2 * HX + 0.62, 2 * HY + 0.62, 0.66), mat=BLD_WH, bevel=0.06)
    ZP = H + 0.75
    for sx in (-1, 1):
        B.box(center=(sx * (HX - 0.12), 0, ZP + 0.30), size=(0.32, 2 * HY - 0.5, 0.60), mat=BLD_WH, bevel=0.03)
        _merlons_x(B, sx * (HX - 0.12), -HY + 1.2, HY - 1.2, ZP + 0.60, 15)
    for sy in (-1, 1):
        B.box(center=(0, sy * (HY - 0.12), ZP + 0.30), size=(2 * HX - 0.5, 0.32, 0.60), mat=BLD_WH, bevel=0.03)
        _merlons_y(B, sy * (HY - 0.12), -HX + 1.2, HX - 1.2, ZP + 0.60, 15)
    # tall arched windows: 3 bays on -X and +-Y, 2 bays flanking the portal on +X
    for face, plane, us in (('X-', -HX, (-4.9, 0.0, 4.9)), ('Y+', HY, (-4.9, 0.0, 4.9)), ('Y-', -HY, (-4.9, 0.0, 4.9)),
                            ('X+', HX, (-5.2, 5.2))):
        for ub in us:
            _arch_win(B, face, plane, ub, 3.9, w=1.55, h_rect=4.0, fr=0.15)
    # pishtaq entrance portal on +X
    PX0, PX1 = HX, HX + 1.35
    PXC = (PX0 + PX1) * 0.5
    B.box(center=(PXC, 0, 7.5), size=(1.35, 6.6, 15.0), mat=BLD_PL, bevel=0.08)
    B.box(center=(PXC, 0, 1.05), size=(1.55, 6.9, 2.1), mat=BLD_SS, bevel=0.06)
    B.box(center=(PXC, 0, 15.16), size=(1.75, 7.0, 0.32), mat=BLD_WH, bevel=0.04)
    for sy in (-1, 1):
        B.box(center=(PXC + 0.02, sy * 3.32, 8.0), size=(0.42, 0.52, 14.4), mat=BLD_WH, bevel=0.04)
    _arch_win(B, 'X+', PX1, 0.0, 1.1, w=3.15, h_rect=6.4, fr=0.26, proud=0.12)
    _wb(B, 'X+', PX1, 0.16, 0.0, 9.92, 0.14, 4.5, 0.26, BLD_YL)
    _merlons_x(B, PXC, -2.6, 2.6, 15.32, 5, w=0.5)
    for sy in (-3.1, 3.1):
        B.cyl(P(PXC, sy, 15.32), P(PXC, sy, 18.4), 0.34, BLD_WH, segs=12)
        B.lathe([(0.42, 0.0), (0.36, 0.35), (0.22, 0.9), (0.001, 1.18)], BLD_TC, axis='z', origin=(PXC, sy, 18.4), segs=12, closed=False)
        B.sphere((PXC, sy, 19.62), 0.12, BLD_YL, subdiv=1)
    # steps
    B.box(center=(HX + 1.85, 0, 0.15), size=(1.1, 7.6, 0.30), mat=BLD_SS, bevel=0.03)
    B.box(center=(HX + 2.45, 0, 0.075), size=(1.1, 8.4, 0.15), mat=BLD_SS, bevel=0.03)
    # drum with 12 arched windows + dome
    ZD = H + 0.75
    B.cyl(P(0, 0, ZD), P(0, 0, ZD + 4.0), 5.30, BLD_WH, segs=36)
    for k in range(12):
        a = TAU * k / 12
        cx, cy = 5.30 * math.cos(a), 5.30 * math.sin(a)
        B.box(center=(cx, cy, ZD + 2.0), size=(0.12, 1.0, 2.45), mat=BLD_GL, rot=(0, 0, a + math.pi / 2))
        B.cyl(P(cx, cy, ZD + 3.22), P(cx, cy, ZD + 3.26), 0.52, BLD_GL, segs=14) if False else None
        B.box(center=(cx * 1.02, cy * 1.02, ZD + 0.72), size=(0.2, 1.3, 0.14), mat=BLD_WH, rot=(0, 0, a + math.pi / 2))
    B.cyl(P(0, 0, ZD + 4.0), P(0, 0, ZD + 4.22), 5.52, BLD_WH, segs=36)
    dome_prof = [(5.38, 0.0), (5.50, 0.35), (5.15, 1.70), (4.10, 3.40), (2.62, 4.70), (1.12, 5.40), (0.28, 5.65),
                 (0.28, 6.50), (0.50, 6.66), (0.001, 6.72)]
    _dome(B, 0, 0, ZD + 4.22, dome_prof, BLD_WH, segs=36)
    ZT = ZD + 4.22 + 6.72
    B.cyl(P(0, 0, ZT - 0.1), P(0, 0, ZT + 1.7), 0.10, BLD_MT, segs=8, r1=0.06)
    B.sphere((0, 0, ZT + 0.45), 0.34, BLD_YL, subdiv=2)
    B.sphere((0, 0, ZT + 1.05), 0.26, BLD_YL, subdiv=2)
    B.sphere((0, 0, ZT + 1.60), 0.20, BLD_YL, subdiv=2)
    # small corner cupolas
    for sx in (-1, 1):
        for sy in (-1, 1):
            ux, uy = sx * 6.5, sy * 6.5
            B.cyl(P(ux, uy, ZP), P(ux, uy, ZP + 1.0), 1.20, BLD_WH, segs=16)
            prof = [(1.26, 0.0), (1.30, 0.10), (1.16, 0.50), (0.84, 0.92), (0.46, 1.20), (0.14, 1.33), (0.001, 1.36)]
            _dome(B, ux, uy, ZP + 1.0, prof, BLD_WH, segs=16)
            B.sphere((ux, uy, ZP + 1.0 + 1.46), 0.11, BLD_YL, subdiv=1)
    # four minarets (~27.6 m)
    for sx in (-1, 1):
        for sy in (-1, 1):
            mx, my = sx * 8.55, sy * 8.55
            B.box(center=(mx, my, 2.65), size=(2.55, 2.55, 5.30), mat=BLD_SS, bevel=0.08)
            B.box(center=(mx, my, 5.42), size=(2.80, 2.80, 0.26), mat=BLD_WH, bevel=0.04)
            B.cyl(P(mx, my, 5.55), P(mx, my, 17.5), 1.04, BLD_WH, segs=18, r1=0.92)
            B.cyl(P(mx, my, 17.5), P(mx, my, 17.85), 1.06, BLD_TC, segs=18)
            # lower balcony
            B.lathe([(0.90, 0.0), (1.70, -0.40), (1.70, 0.26), (1.50, 0.26), (1.50, -0.06), (0.90, 0.04)], BLD_WH, axis='z',
                    origin=(mx, my, 17.85), segs=20, closed=True)
            B.cyl(P(mx, my, 18.10), P(mx, my, 21.9), 0.82, BLD_WH, segs=18, r1=0.74)
            B.cyl(P(mx, my, 21.9), P(mx, my, 22.18), 0.86, BLD_TC, segs=18)
            # upper balcony
            B.lathe([(0.72, 0.0), (1.42, -0.34), (1.42, 0.22), (1.24, 0.22), (1.24, -0.05), (0.72, 0.03)], BLD_WH, axis='z',
                    origin=(mx, my, 22.18), segs=20, closed=True)
            B.cyl(P(mx, my, 22.40), P(mx, my, 25.30), 0.66, BLD_WH, segs=16, r1=0.58)
            for a in (0.0, math.pi * 0.5, math.pi, math.pi * 1.5):
                B.box(center=(mx + 0.61 * math.cos(a), my + 0.61 * math.sin(a), 24.05), size=(0.10, 0.42, 1.25),
                      mat=BLD_GL, rot=(0, 0, a + math.pi / 2))
            B.cyl(P(mx, my, 25.30), P(mx, my, 25.52), 0.76, BLD_WH, segs=16)
            B.lathe([(0.74, 0.0), (0.80, 0.26), (0.58, 0.92), (0.22, 1.40), (0.001, 1.55)], BLD_TC, axis='z',
                    origin=(mx, my, 25.52), segs=18, closed=False, smooth=True)
            B.cyl(P(mx, my, 27.02), P(mx, my, 27.48), 0.045, BLD_MT, segs=8)
            B.sphere((mx, my, 27.52), 0.17, BLD_YL, subdiv=2)
    return _box_uv(B.finalize(weighted=True), 3.0)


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
    only_bld = '--only-buildings' in sys.argv
    if only_bld:
        objs['SM_Sinai_Building_A'] = build_building_a()
        objs['SM_Sinai_Building_B'] = build_building_b()
        objs['SM_Sinai_Building_C'] = build_building_c()
        objs['SM_Sinai_Building_D'] = build_building_d()
        objs['SM_Sinai_Mosque'] = build_mosque()
        if '--render' in sys.argv:
            city = [('SM_Sinai_Building_A', 0.0, -2.0), ('SM_Sinai_Building_B', 0.0, 20.0), ('SM_Sinai_Building_C', 0.0, 36.0),
                    ('SM_Sinai_Building_D', 0.0, 54.0), ('SM_Sinai_Mosque', 0.0, 74.0)]
            for nme, x, y in city:
                objs[nme].location = (x, y, 0.0)
            bpy.context.view_layer.update()
            studio_render(os.path.join(RENDER_DIR, 'Preview_Sinai_City.png'), [objs[c[0]] for c in city], direction=(0.72, 0.60, 0.20),
                          res=(1500, 720), samples=18, ground_z=0.0, focal=46, distance=112.0, target=(0.0, 40.0, 22.0), key_color=(1.0, 0.80, 0.62))
        for name, obj in objs.items():
            export_fbx(obj, os.path.join(MESH_DIR, name + '.fbx'))
        print('[FuelRace] buildings rebuilt: %d objects' % len(objs))
        return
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