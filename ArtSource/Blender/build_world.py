"""Builds FUEL: AFTERBURN world props, rocks, vegetation and landmarks; exports FBX + previews."""
import bpy, bmesh, math, os, sys, random
from mathutils import Vector, Matrix, Euler, noise

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'ArtSource', 'Blender'))
from fr_lib import (Builder, get_mat, clear_scene, export_fbx, save_blend, studio_render, make_rock, _fbm, TAU)

MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
RENDER_DIR = os.path.join(ROOT, 'ArtSource', 'Renders')


def P(x, y, z):
    return Vector((x, y, z))


# ---------------------------------------------------------------------------
#  Blocky neon lettering (boxes in YZ plane, front facing +X or -X)
# ---------------------------------------------------------------------------
GW, GT, GADV = 0.62, 0.125, 0.23
GLYPHS = {
    'F': [(0, 0, GT, 1), (0, 1 - GT, GW, 1), (0, 0.435, 0.76 * GW, GT + 0.435)],
    'U': [(0, GT + 0.06, GT, 1), (GW - GT, GT + 0.06, GT, 1), (0, 0, GW, GT + 0.06)],
    'E': [(0, 0, GT, 1), (0, 1 - GT, GW, 1), (0, 0.435, 0.8 * GW, GT + 0.435), (0, 0, GW, GT)],
    'L': [(0, 0, GT, 1), (0, 0, GW, GT)],
    'A': [(0, 0, GT, 1), (GW - GT, 0, GT, 1), (0, 1 - GT, GW, 1), (0, 0.45, GW, GT + 0.45)],
    'T': [(0, 1 - GT, GW, 1), (GW / 2 - GT / 2, 0, GT, 1)],
    'R': [(0, 0, GT, 1), (0, 1 - GT, GW, 1), (GW - GT, 0.5, GT, 0.5 + GT), (0, 0.45, 0.8 * GW, GT + 0.45), (0.44 * GW, 0, GW - GT, 0.52)],
    'B': [(0, 0, GT, 1), (0, 1 - GT, GW, 1), (0, 0.45, GW, GT + 0.45), (0, 0, GW, GT), (GW - GT, GT, GT, 0.5), (GW - GT, 0.5 + GT, GT, 1 - GT)],
    'N': [(0, 0, GT, 1), (GW - GT, 0, GT, 1), (0, 1 - GT, GW, 1)],
    'S': [(0, 1 - GT, GW, 1), (0, 0.5, GT, 1 - GT), (0, 0.44, GW, 0.56), (GW - GT, 0, GT, 0.56), (0, 0, GW, GT)],
    'O': [(0, 0, GT, 1), (GW - GT, 0, GT, 1), (0, 1 - GT, GW, 1), (0, 0, GW, GT)],
    'Y': [(0, 0.5, GT, 1), (GW - GT, 0.5, GT, 1), (GW / 2 - GT / 2, 0, GT, 0.56)],
    'H': [(0, 0, GT, 1), (GW - GT, 0, GT, 1), (0, 0.44, GW, 0.56)],
    'C': [(0, 0, GT, 1), (0, 1 - GT, GW, 1), (0, 0, GW, GT)],
    'M': [(0, 0, GT, 1), (GW - GT, 0, GT, 1), (0.18 * GW, 0.12, 0.38 * GW, 0.95), (0.62 * GW, 0.12, 0.82 * GW, 0.95)],
    ' ': (0.34, []),
}


def text_width(text, height):
    tot = 0.0
    for i, ch in enumerate(text):
        g = GLYPHS.get(ch, GLYPHS[' '])
        w = g[0] if isinstance(g, tuple) else GW
        adv = (w + GADV) if ch != ' ' else 0.36
        tot += adv
    return tot * height - GADV * height


def draw_text(B, text, y_center, z_center, height, x_surface, depth, mat='Neon', face=1, align='c'):
    """Draw blocky extruded text on a wall facing +X (face=1) or -X (face=-1)."""
    chars = list(text)
    flip = (face < 0)
    if flip:
        chars = list(reversed(chars))
    tot_w = text_width(text, height)
    y0 = y_center - tot_w * 0.5 if align == 'c' else (y_center if align == 'l' else y_center - tot_w)
    cur = 0.0
    xc = x_surface + face * depth * 0.5
    for ch in chars:
        g = GLYPHS.get(ch, GLYPHS[' '])
        if isinstance(g, tuple):
            adv = 0.36 if ch != ' ' else 0.36
            cur += adv
            continue
        for (u0, v0, u1, v1) in g:
            if flip:
                u0, u1 = GW - u1, GW - u0
            yc = y0 + (cur + (u0 + u1) * 0.5) * height
            zc = z_center + ((v0 + v1) * 0.5 - 0.5) * height
            B.box(center=(xc, yc, zc), size=(depth, max((u1 - u0) * height, 0.02), max((v1 - v0) * height, 0.02)),
                  mat=mat, bevel=0.0)
        cur += GW + GADV


# ---------------------------------------------------------------------------
#  ROCKS & ARCH
# ---------------------------------------------------------------------------
def build_arch():
    """Natural sandstone arch spanning along local Y, standing on z=0."""
    B = Builder('SM_Arch_01')
    a, b = 9.5, 9.0  # half-span (m) and crown height (m)
    steps = 56
    sides = 16
    rnd = random.Random(77)
    off = Vector((13.1, 7.7, 3.3))
    rings = []
    for i in range(steps + 1):
        t = -0.11 + (math.pi + 0.22) * i / steps   # slightly below ground at both toes
        # centreline: legs curve inward as they rise
        cy = -a * math.cos(t) * (1.0 + 0.10 * (1.0 - math.sin(t)))
        sp = math.sin(min(max(t, 0.0), math.pi))
        cz = b * (sp ** 0.82) - (2.6 if t < 0 else 0.0) * (-t / 0.11)
        c = Vector((0.0, cy, cz))
        # tangent
        t2 = t + 0.02
        cy2 = -a * math.cos(t2) * (1.0 + 0.10 * (1.0 - math.sin(max(t2, 0))))
        sp2 = math.sin(min(max(t2, 0.0), math.pi))
        cz2 = b * (sp2 ** 0.82) - (2.6 if t2 < 0 else 0.0) * (-t2 / 0.11)
        c2 = Vector((0.0, cy2, max(cz2, -2.6)))
        tang = (c2 - c).normalized()
        nrm = Vector((0.0, -tang.z, tang.y)).normalized()  # in-plane normal
        # thickness: bulky legs, slimmer crown, asymmetric lumps
        prof = math.sin(min(max(t + 0.11, 0.0) / (math.pi + 0.22), 1.0) * math.pi)
        rad_in = 1.7 + 1.4 * (1.0 - sp ** 0.8) ** 1.3
        rad_y = 2.1 + 1.0 * (1.0 - sp ** 0.8)
        ring = []
        for s in range(sides):
            ang = TAU * s / sides
            dx = math.cos(ang) * rad_y
            dn = math.sin(ang) * rad_in
            p = c + Vector((dx, 0, 0)) + nrm * dn
            # noise displacement: layered erosion + strata
            n1 = _fbm(Vector((p.x * 0.25, p.y * 0.22, p.z * 0.28)) + off, 4)
            n2 = math.sin(p.z * 1.55 + 0.8 * _fbm(Vector((p.y * 0.15, p.x * 0.15, 1.0)) + off, 2))
            p += Vector((dx, 0, 0)).normalized() * (0.55 * n1 + 0.28 * n2) if abs(dx) > 1e-3 else Vector((0, 0, 0))
            p += nrm * (0.30 * n1 + 0.22 * n2)
            p.y += 0.4 * _fbm(Vector((p.x * 0.3, p.y * 0.3, p.z * 0.3)) + off * 2.0, 3)
            ring.append(tuple(p))
        rings.append(ring)
    B.loft(rings, 'Rock', smooth=True, caps=True)
    # secondary buttress fin on the rear/left leg to add silhouette mass
    for (yy, zz, sy, sz) in ((8.6, 2.2, 2.6, 2.8), (-9.2, 1.9, 2.9, 2.6), (0.6, 8.2, 2.2, 1.6)):
        bm = bmesh.new()
        try:
            bmesh.ops.create_icosphere(bm, subdivisions=3, radius=1.0)
        except TypeError:
            bmesh.ops.create_icosphere(bm, subdivisions=3, diameter=1.0)
        for v in bm.verts:
            d = v.co.normalized()
            f = 1.0 + 0.30 * _fbm(d * 1.9 + off + Vector((yy, 0, zz)), 3)
            v.co = Vector((d.x * f * 1.9, yy + d.y * f * sy, max(0.0, zz + d.z * f * sz)))
        B.add_bm(bm, 'Rock', smooth=True)
    return B.finalize(weighted=False)


# ---------------------------------------------------------------------------
#  VEGETATION
# ---------------------------------------------------------------------------
def build_cactus():
    B = Builder('SM_Cactus')
    # main lobed trunk
    lobes = 9
    stations = [(0.0, 0.36), (0.4, 0.35), (1.4, 0.34), (2.6, 0.335), (3.6, 0.33), (4.15, 0.30), (4.35, 0.22), (4.46, 0.10), (4.50, 0.02)]
    rings = []
    for (z, r) in stations:
        ring = []
        for k in range(lobes * 3):
            a = TAU * k / (lobes * 3)
            rr = r * (1.0 + 0.14 * math.cos(lobes * a) + 0.03 * math.sin(z * 2.0 + a * 3))
            ring.append((rr * math.cos(a) + 0.10 * math.sin(z * 0.9), rr * math.sin(a), z))
        rings.append(ring)
    B.loft(rings, 'Cactus', smooth=True, caps=True)
    # arms
    def arm(pts, r):
        B.tube(pts, r, 'Cactus', sides=12, smooth=True, caps=True)
        B.sphere(pts[-1], r * 1.02, 'Cactus', subdiv=2, scale=(1, 1, 1.15))
    arm([(0.05, 0.25, 1.65), (0.12, 0.68, 1.58), (0.14, 0.93, 1.80), (0.14, 0.97, 2.30), (0.14, 0.96, 2.95)], 0.235)
    arm([(-0.05, -0.25, 2.25), (-0.10, -0.66, 2.18), (-0.12, -0.90, 2.38), (-0.12, -0.94, 2.85), (-0.12, -0.93, 3.45)], 0.215)
    arm([(0.25, -0.10, 1.2), (0.55, -0.22, 1.12), (0.68, -0.26, 1.26), (0.69, -0.26, 1.62), (0.69, -0.26, 2.05)], 0.18)
    # desert flowers on the crown (small accent)
    for k in range(5):
        a = TAU * k / 5
        B.sphere((0.10 + 0.22 * math.cos(a), 0.22 * math.sin(a), 4.50), 0.065, 'Scrub', subdiv=1)
    return B.finalize(weighted=False)


def build_pine():
    B = Builder('SM_Pine')
    H = 9.5
    # trunk
    B.tube([(0, 0, 0), (0.03, 0.02, 2.0), (-0.02, 0.0, 5.0), (0.0, 0.01, H)], 0.30, 'Trunk', sides=10, smooth=True,
           radii=[0.36, 0.28, 0.17, 0.04])
    # root flare
    for k in range(5):
        a = TAU * k / 5 + 0.3
        B.tube([(0, 0, 0.45), (0.42 * math.cos(a), 0.42 * math.sin(a), 0.10), (0.72 * math.cos(a), 0.72 * math.sin(a), -0.05)], 0.10, 'Trunk',
               sides=7, smooth=True, radii=[0.13, 0.09, 0.03])
    # needle tiers (top 3 tiers become Snow for alpine frost)
    tiers = [(2.1, 3.05, 2.75), (3.05, 4.05, 2.45), (4.0, 5.05, 2.12), (4.95, 6.05, 1.78), (5.9, 7.0, 1.45), (6.85, 7.95, 1.10), (7.8, 8.85, 0.74), (8.65, 9.55, 0.40)]
    rnd = random.Random(9)
    for ti, (zb, zt, Rt) in enumerate(tiers):
        lobes = 14
        mat = 'Snow' if ti >= 5 else 'Pine'
        rings = []
        # ring 0: near apex (top)
        for rr, zz, mod in ((0.025, zt, 0.0), (Rt * 0.52, zt - (zt - zb) * 0.30, 0.20), (Rt, zb, 0.34), (Rt * 0.80, zb - 0.25, 0.34), (0.02, zt - (zt - zb) * 0.72, 0.0)):
            ring = []
            for k in range(lobes):
                a = TAU * k / lobes + ti * 0.35
                # big alternating boughs + fine unevenness
                m = 1.0 + mod * (0.55 * math.cos(lobes * a * 0.5) + 0.28 * math.sin(a * 3 + ti * 1.3) + 0.12 * rnd.uniform(-1, 1))
                zoff = -0.55 * mod * max(0.0, math.cos(lobes * 0.5 * a)) * (Rt / 2.4) if rr >= Rt * 0.79 else 0.0
                ca, sa = math.cos(a), math.sin(a)
                ring.append((rr * m * ca, rr * m * sa, zz + zoff - 0.10 * rr / Rt))
            rings.append(ring)
        B.loft(rings, mat, smooth=True, caps=True)
    # top spire
    B.tube([(0, 0, 9.2), (0.0, 0, 10.1)], 0.08, 'Snow', sides=6, smooth=True, radii=[0.09, 0.01])
    return B.finalize(weighted=False)


def build_dead_tree():
    B = Builder('SM_DeadTree')
    rnd = random.Random(5)

    def branch(p0, d, length, r0, depth):
        pts = [Vector(p0)]
        r = rnd.uniform(0.12, 0.24)
        cur = Vector(p0)
        dirv = Vector(d).normalized()
        n = 4
        radii = [r0]
        for i in range(1, n + 1):
            dirv = (dirv + Vector((rnd.uniform(-1, 1), rnd.uniform(-1, 1), rnd.uniform(-0.35, 0.5))) * 0.22).normalized()
            cur = cur + dirv * (length / n)
            pts.append(cur.copy())
            radii.append(r0 * (1.0 - 0.78 * i / n))
        B.tube(pts, r0, 'Wood', sides=8 if depth == 0 else 6, smooth=True, radii=radii)
        if depth < 3:
            for k in range(rnd.choice((2, 2, 3))):
                idx = rnd.randint(1, n)
                nd = (dirv + Vector((rnd.uniform(-1.1, 1.1), rnd.uniform(-1.1, 1.1), rnd.uniform(0.0, 0.9)))).normalized()
                branch(pts[idx], nd, length * rnd.uniform(0.50, 0.72), radii[idx] * rnd.uniform(0.60, 0.78), depth + 1)

    branch((0, 0, 0), (0.10, 0.05, 1.0), 3.2, 0.34, 0)
    branch((0.12, 0.02, 1.3), (0.55, 0.5, 0.55), 2.1, 0.15, 1)
    branch((0.05, 0.0, 1.1), (-0.65, -0.25, 0.7), 2.0, 0.14, 1)
    # roots
    for k in range(5):
        a = TAU * k / 5 + 0.4
        B.tube([(0, 0, 0.5), (0.38 * math.cos(a), 0.38 * math.sin(a), 0.12), (0.80 * math.cos(a), 0.80 * math.sin(a), -0.04)], 0.11, 'Wood',
               sides=7, smooth=True, radii=[0.16, 0.10, 0.03])
    return B.finalize(weighted=False)


def build_scrub():
    B = Builder('SM_Scrub')
    rnd = random.Random(21)
    for k in range(22):
        a = TAU * k / 22 + rnd.uniform(-0.2, 0.2)
        reach = rnd.uniform(0.45, 0.95)
        h = rnd.uniform(0.55, 1.15)
        p0 = Vector((0.06 * math.cos(a), 0.06 * math.sin(a), 0.0))
        p1 = Vector((reach * 0.45 * math.cos(a), reach * 0.45 * math.sin(a), h * 0.65))
        p2 = Vector((reach * math.cos(a), reach * math.sin(a), h))
        B.tube([p0, p1, p2], 0.022, 'Trunk', sides=5, smooth=True, radii=[0.045, 0.032, 0.014])
        # leaf tuft
        B.sphere((p2.x, p2.y, p2.z - 0.02), rnd.uniform(0.14, 0.24), 'Scrub', subdiv=1, smooth=True,
                 scale=(1.25, 1.25, 0.75), rot=(0, 0, rnd.uniform(0, 3)))
        if k % 2 == 0:
            pm = p1 + Vector((rnd.uniform(-0.2, 0.2), rnd.uniform(-0.2, 0.2), 0.05))
            B.sphere(pm, rnd.uniform(0.11, 0.18), 'Scrub', subdiv=1, smooth=True, scale=(1.2, 1.2, 0.7))
    return B.finalize(weighted=False)


# ---------------------------------------------------------------------------
#  PROPS
# ---------------------------------------------------------------------------
def build_start_gate():
    B = Builder('SM_StartGate')
    span = 15.2
    # concrete plinths & pylon trusses
    for s in (-1, 1):
        y = s * span
        B.box(center=(0, y, 0.55), size=(3.0, 3.0, 1.1), mat='Concrete', bevel=0.12, segs=3)
        B.box(center=(0, y, 1.35), size=(2.2, 2.2, 0.55), mat='Metal', bevel=0.08)
        # twin columns
        for x in (-0.52, 0.52):
            B.tube([(x, y, 1.4), (x, y, 10.8)], 0.20, 'Metal', sides=8, smooth=True)
        # lattice bracing
        for k in range(7):
            z0 = 1.7 + k * 1.28
            z1 = z0 + 1.28
            B.tube([(-0.52, y, z0), (0.52, y, z1)], 0.075, 'Metal', sides=6)
            B.tube([(0.52, y, z0), (-0.52, y, z1)], 0.075, 'Metal', sides=6)
            B.tube([(-0.52, y, z1), (0.52, y, z1)], 0.075, 'Metal', sides=6)
        # neon strips down inner pylon face
        B.box(center=(0.0, y - s * 0.46, 6.2), size=(0.16, 0.14, 8.2), mat='Neon', bevel=0.02)
        B.box(center=(-0.85, y - s * 1.2, 0.7), size=(0.55, 0.10, 0.42), mat='Yellow', bevel=0.02)
        # ground floodlights
        B.box(center=(0.9, y - s * 1.55, 0.16), size=(0.55, 0.34, 0.32), mat='Metal', bevel=0.06, rot=(0, 0.5, 0))
        B.cyl(P(0.98, y - s * 1.55, 0.26), P(1.4, y - s * 1.55, 0.42), 0.19, 'Light', segs=14)

    # top box truss across the track (along Y)
    z_bot, z_top = 10.6, 13.75
    for x in (-0.78, 0.78):
        for z in (z_bot, z_top):
            B.tube([(x, -span - 0.8, z), (x, span + 0.8, z)], 0.145, 'Metal', sides=8, smooth=True)
    nseg = 16
    for k in range(nseg + 1):
        y = -span - 0.8 + (2 * span + 1.6) * k / nseg
        for x in (-0.78, 0.78):
            B.tube([(x, y, z_bot), (x, y, z_top)], 0.085, 'Metal', sides=6)
        B.tube([(-0.78, y, z_bot), (0.78, y, z_bot)], 0.075, 'Metal', sides=6)
        B.tube([(-0.78, y, z_top), (0.78, y, z_top)], 0.075, 'Metal', sides=6)
        if k < nseg:
            y2 = -span - 0.8 + (2 * span + 1.6) * (k + 1) / nseg
            B.tube([(-0.78, y, z_bot), (-0.78, y2, z_top)], 0.065, 'Metal', sides=6)
            B.tube([(0.78, y, z_top), (0.78, y2, z_bot)], 0.065, 'Metal', sides=6)
    # hanging sign panel (double sided) on truss
    for face in (1, -1):
        # dark backing slabs split so the truss remains partly visible above/below
        B.box(center=(face * 0.44, 0, 12.2), size=(0.16, 15.2, 3.15), mat='Glass', bevel=0.05)
        # frame
        for z in (10.62, 13.78):
            B.box(center=(face * 0.47, 0, z), size=(0.26, 15.5, 0.22), mat='Metal', bevel=0.05)
        for y in (-7.7, 7.7):
            B.box(center=(face * 0.47, y, 12.2), size=(0.26, 0.22, 3.4), mat='Metal', bevel=0.05)
        # neon border lines
        for z in (10.95, 13.45):
            B.box(center=(face * 0.55, 0, z), size=(0.05, 14.6, 0.07), mat='Neon')
        # big FUEL letters
        draw_text(B, 'FUEL', 0, 12.55, 1.92, face * 0.52, 0.085, 'Neon', face, 'c')
        # subtitle AFTERBURN
        draw_text(B, 'AFTERBURN', 0, 11.10, 0.56, face * 0.52, 0.07, 'White', face, 'c')
        # side chevrons
        for s in (-1, 1):
            for k in range(4):
                yy = s * (5.1 + k * 0.62)
                B.box(center=(face * 0.54, yy, 12.25), size=(0.06, 0.20, 1.75), mat='Neon', rot=(0, 0, 0), bevel=0.02)
                B.box(center=(face * 0.54, yy + s * 0.2, 12.25), size=(0.06, 0.16, 1.35), mat='Yellow', rot=(0.0, 0.0, 0.0), bevel=0.0)
    # truss crown neon + flags
    B.box(center=(0, 0, 13.92), size=(0.08, 30.6, 0.07), mat='Neon')
    for s in (-1, 1):
        B.tube([(0, s * (span + 0.4), 14.0), (0, s * (span + 0.4), 16.8)], 0.05, 'Metal', sides=6)
        B.box(center=(0, s * (span + 1.35), 16.1), size=(0.04, 1.7, 0.95), mat='Fabric', bevel=0.0)
        # hanging pennant triangles simplified as angled fabric plates
        B.box(center=(0, s * (span + 0.9), 15.2), size=(0.04, 0.95, 0.55), mat='Yellow')
    # spotlights hanging under beam facing the start line (-X) and showcase (+X)
    for y in (-10.5, -6.5, -2.2, 2.2, 6.5, 10.5):
        B.box(center=(-0.35, y, 10.38), size=(0.34, 0.42, 0.30), mat='Metal', bevel=0.06, rot=(0, -0.5, 0))
        B.cyl(P(-0.50, y, 10.30), P(-0.62, y, 10.20), 0.145, 'Light', segs=14)
        B.box(center=(0.35, y, 10.38), size=(0.34, 0.42, 0.30), mat='Metal', bevel=0.06, rot=(0, 0.5, 0))
        B.cyl(P(0.50, y, 10.30), P(0.62, y, 10.20), 0.145, 'Light', segs=14)
    # cables
    for s in (-1, 1):
        B.tube([(0.6, s * span, 13.7), (0.6, s * 6.5, 11.0), (0.6, s * 2.0, 11.0)], 0.035, 'Cable', sides=6)
        B.tube([(-0.6, s * span, 13.7), (-0.6, s * 6.5, 11.0), (-0.6, s * 2.0, 11.0)], 0.035, 'Cable', sides=6)
    return B.finalize(weighted=True)


def build_refuel():
    B = Builder('SM_Refuel')
    # canopy columns
    cols = [(-4.3, -5.8), (-4.3, 5.8), (4.3, -5.8), (4.3, 5.8)]
    for (cx, cy) in cols:
        B.box(center=(cx, cy, 0.45), size=(1.1, 1.1, 0.9), mat='Concrete', bevel=0.1)
        B.box(center=(cx, cy, 3.3), size=(0.52, 0.52, 5.3), mat='Metal', bevel=0.10)
        B.box(center=(cx, cy, 5.85), size=(1.0, 1.0, 0.30), mat='Metal', bevel=0.08)
        # angled knee braces
        B.tube([(cx, cy, 4.9), (cx, cy - (1 if cy > 0 else -1) * 1.4, 5.95)], 0.11, 'Metal', sides=6)
        B.tube([(cx, cy, 4.9), (cx - (1 if cx > 0 else -1) * 1.4, cy, 5.95)], 0.11, 'Metal', sides=6)
    # canopy slab
    B.box(center=(0, 0, 6.38), size=(12.4, 14.2, 0.62), mat='Metal', bevel=0.12, segs=3)
    B.box(center=(0.2, 0, 6.78), size=(11.2, 13.2, 0.16), mat='Concrete', bevel=0.04)
    # solar array on canopy top (tilted panels)
    for ry in range(3):
        for rx in range(2):
            cxp = -2.7 + rx * 5.4
            cyp = -4.3 + ry * 4.3
            B.box(center=(cxp, cyp, 7.10), size=(4.7, 3.7, 0.10), mat='Solar', bevel=0.03, rot=(0, 0.09 if rx == 0 else -0.09, 0))
            B.box(center=(cxp, cyp, 7.03), size=(4.9, 3.9, 0.08), mat='Metal', bevel=0.03, rot=(0, 0.09 if rx == 0 else -0.09, 0))
    # fascia band + neon strips
    B.box(center=(0, 0, 6.38), size=(12.7, 14.5, 0.42), mat='Yellow', bevel=0.06)
    for x in (6.37, -6.37):
        B.box(center=(x, 0, 6.38), size=(0.05, 13.8, 0.12), mat='Neon')
    for y in (7.27, -7.27):
        B.box(center=(0, y, 6.38), size=(12.0, 0.05, 0.12), mat='Neon')
    # canopy front sign "FUEL" (faces +X)
    B.box(center=(6.48, 0, 7.25), size=(0.16, 8.6, 1.45), mat='Glass', bevel=0.05)
    draw_text(B, 'FUEL', 0, 7.25, 1.02, 6.58, 0.08, 'Neon', 1, 'c')
    # under-canopy light strips
    for y in (-4.0, -1.4, 1.4, 4.0):
        B.box(center=(0.0, y, 6.045), size=(9.6, 0.22, 0.06), mat='Light')
    # pump islands (two rows along X at y = ±3.0)
    for s in (-1, 1):
        yi = s * 3.1
        B.box(center=(0.5, yi, 0.12), size=(6.4, 1.15, 0.24), mat='Concrete', bevel=0.07)
        B.box(center=(0.5, yi, 0.26), size=(6.1, 0.95, 0.05), mat='Yellow', bevel=0.02)
        for px in (-0.8, 1.8):
            # dispenser body
            B.box(center=(px, yi, 1.20), size=(0.78, 0.56, 1.82), mat='White', bevel=0.10, segs=2)
            B.box(center=(px, yi, 2.16), size=(0.92, 0.68, 0.18), mat='Yellow', bevel=0.06)
            B.box(center=(px, yi + s * 0.0, 1.52), size=(0.60, 0.585, 0.44), mat='Glass', bevel=0.03)
            B.box(center=(px, yi + s * 0.29, 1.52), size=(0.44, 0.03, 0.26), mat='Neon', bevel=0.0)
            B.box(center=(px + 0.0, yi + s * 0.30, 0.86), size=(0.52, 0.045, 0.30), mat='Metal', bevel=0.02)
            # hoses + nozzles
            B.tube([(px + 0.34, yi + s * 0.28, 1.78), (px + 0.62, yi + s * 0.50, 1.35), (px + 0.56, yi + s * 0.54, 0.75),
                    (px + 0.40, yi + s * 0.40, 0.92)], 0.042, 'Cable', sides=8)
            B.box(center=(px + 0.38, yi + s * 0.38, 1.0), size=(0.11, 0.09, 0.28), mat='Yellow', bevel=0.03, rot=(0.35, 0.25, 0))
            # bollards
            for bx in (-1.45, -0.15, 1.15, 2.45):
                B.cyl(P(bx, yi - 0.50, 0.24), P(bx, yi - 0.50, 0.98), 0.085, 'Yellow', segs=12)
                B.cyl(P(bx, yi + 0.50, 0.24), P(bx, yi + 0.50, 0.98), 0.085, 'Yellow', segs=12)
    # shop building behind (x around -4.6)
    B.box(center=(-5.1, 0, 1.9), size=(4.2, 10.8, 3.8), mat='Concrete', bevel=0.12, segs=2)
    B.box(center=(-2.95, 0, 2.05), size=(0.16, 10.2, 3.1), mat='Metal', bevel=0.05)
    B.box(center=(-2.86, 0, 2.25), size=(0.08, 7.6, 1.55), mat='Glass', bevel=0.04)
    for y in (-3.8, -1.9, 0.0, 1.9, 3.8):
        B.box(center=(-2.80, y, 2.25), size=(0.10, 0.09, 1.62), mat='Metal')
    B.box(center=(-2.80, 0, 1.42), size=(0.12, 7.9, 0.12), mat='Metal')
    # door + lighting
    B.box(center=(-2.80, 4.45, 1.45), size=(0.14, 1.25, 2.25), mat='Glass', bevel=0.03)
    B.box(center=(-2.72, 4.45, 2.72), size=(0.12, 1.55, 0.14), mat='Neon')
    B.box(center=(-2.72, 2.9, 3.42), size=(0.12, 2.5, 0.42), mat='Glass', bevel=0.03)
    B.box(center=(-2.67, 2.9, 3.42), size=(0.05, 2.1, 0.16), mat='Neon')
    # roof AC units + parapet
    B.box(center=(-5.1, 0, 3.95), size=(4.5, 11.1, 0.25), mat='Metal', bevel=0.06)
    for y in (-3.2, 0.6, 3.6):
        B.box(center=(-5.0, y, 4.35), size=(2.2, 1.9, 0.62), mat='Metal', bevel=0.08)
        B.cyl(P(-5.0, y, 4.66), P(-5.0, y, 4.72), 0.55, 'Glass', segs=18)
    # storage tanks behind the building (along Y), visible at left/back
    for ty in (-4.6, 4.6):
        B.lathe([(1.05, -2.6), (1.28, -2.3), (1.28, 2.3), (1.05, 2.6), (0.001, 2.6), (0.001, -2.6)], 'Metal', axis='y', origin=(-8.2, ty, 1.55), segs=24)
        for yy in (-1.4, 0.0, 1.4):
            B.lathe([(1.30, -0.16), (1.30, 0.16), (1.22, 0.16), (1.22, -0.16)], 'Yellow', axis='y', origin=(-8.2, ty + yy, 1.55), segs=24)
        B.box(center=(-8.2, ty, 0.35), size=(2.2, 4.2, 0.7), mat='Concrete', bevel=0.08)
        B.box(center=(-8.2, ty, 2.86), size=(0.28, 4.0, 0.10), mat='Neon')
    # big pole sign at front right corner (x=5.8, y=7.9)
    B.box(center=(5.7, 8.0, 0.40), size=(1.3, 1.3, 0.8), mat='Concrete', bevel=0.08)
    B.tube([(5.7, 8.0, 0.8), (5.7, 8.0, 7.4)], 0.24, 'Metal', sides=10, smooth=True)
    B.box(center=(5.7, 8.0, 8.05), size=(0.42, 3.0, 1.75), mat='Glass', bevel=0.07)
    B.box(center=(5.7, 8.0, 8.05), size=(0.50, 3.2, 0.14), mat='Neon')
    B.box(center=(5.7, 8.0, 7.17), size=(0.50, 3.2, 0.12), mat='Neon')
    draw_text(B, 'FUEL', 8.0, 8.06, 0.95, 5.93, 0.08, 'Neon', 1, 'c')
    # perimeter neon tube along canopy corners
    for (cx, cy) in cols:
        B.box(center=(cx + (0.30 if cx > 0 else -0.30), cy + (0.30 if cy > 0 else -0.30), 3.3), size=(0.08, 0.08, 4.2), mat='Neon')
    return B.finalize(weighted=True)


def build_radio_tower():
    B = Builder('SM_RadioTower')
    H = 46.0
    base_r, top_r = 3.4, 0.95
    legs = 3
    def corner(k, z):
        a = TAU * k / legs + math.pi / 2
        r = base_r + (top_r - base_r) * (z / H)
        return Vector((r * math.cos(a), r * math.sin(a), z))
    # legs
    for k in range(legs):
        B.tube([corner(k, 0), corner(k, H)], 0.17, 'Metal', sides=8, smooth=True, radii=[0.20, 0.11])
    # lattice
    lv = 14
    for i in range(lv + 1):
        z = H * i / lv
        for k in range(legs):
            a = corner(k, z)
            b = corner((k + 1) % legs, z)
            B.tube([a, b], 0.075, 'Metal', sides=6)
        if i < lv:
            z2 = H * (i + 1) / lv
            for k in range(legs):
                a = corner(k, z)
                b = corner((k + 1) % legs, z2)
                c = corner((k + 1) % legs, z)
                d = corner(k, z2)
                B.tube([a, b] if (i + k) % 2 == 0 else [c, d], 0.058, 'Metal', sides=5)
    # service platforms
    for z in (26.0, 38.0):
        r = base_r + (top_r - base_r) * (z / H)
        B.lathe([(r + 1.25, -0.10), (r + 1.25, 0.10), (r - 0.3, 0.10), (r - 0.3, -0.10)], 'Metal', axis='z', origin=(0, 0, z), segs=18, smooth=False)
        for k in range(12):
            a = TAU * k / 12
            B.tube([((r + 1.18) * math.cos(a), (r + 1.18) * math.sin(a), z + 0.1), ((r + 1.18) * math.cos(a), (r + 1.18) * math.sin(a), z + 1.15)], 0.035, 'Metal', sides=5)
        B.lathe([(r + 1.20, -0.04), (r + 1.20, 0.04), (r + 1.14, 0.04), (r + 1.14, -0.04)], 'Metal', axis='z', origin=(0, 0, z + 1.15), segs=18, closed=True, smooth=True)
    # dishes (white parabolic) at various heights & azimuths
    def dish(center, r, az, elev, mat='White'):
        c = Vector(center)
        dirv = Vector((math.cos(elev) * math.cos(az), math.cos(elev) * math.sin(az), math.sin(elev))).normalized()
        # approximate dish as flattened sphere cap + ring + feed horn
        rot = dirv.to_track_quat('Z', 'Y').to_euler()
        B.sphere(c, r, mat, subdiv=2, smooth=True, scale=(1, 1, 0.30), rot=rot)
        B.sphere(c, r * 0.92, 'Metal', subdiv=2, smooth=True, scale=(1, 1, 0.16), rot=rot)
        B.tube([c + dirv * 0.1, c + dirv * (r * 0.55 + 0.35)], 0.07, 'Metal', sides=6)
        B.cyl(c + dirv * (r * 0.55 + 0.25), c + dirv * (r * 0.7 + 0.40), 0.24, 'Metal', r1=0.30, segs=12)
        # mounting arm back into tower
        B.tube([c - dirv * r * 0.2, c - dirv * (r * 0.6 + 1.6) + Vector((0, 0, -1.2)), Vector((0, 0, c.z - 1.5))], 0.11, 'Metal', sides=6)
    dish((3.6, -1.6, 24.0), 1.9, -0.3, 0.2)
    dish((-3.2, 2.2, 32.5), 1.5, 2.4, 0.35)
    dish((1.9, 2.4, 20.0), 1.15, 1.0, -0.05)
    # top mast + antennas
    B.tube([(0, 0, H), (0, 0, H + 13.0)], 0.11, 'Metal', sides=8, smooth=True, radii=[0.14, 0.05])
    for z, ln in ((H + 2.0, 2.2), (H + 4.0, 1.7), (H + 6.5, 1.4)):
        for k in range(3):
            a = TAU * k / 3 + z
            B.tube([(0, 0, z), (ln * math.cos(a), ln * math.sin(a), z + 0.4)], 0.04, 'Metal', sides=5)
            B.sphere((ln * math.cos(a), ln * math.sin(a), z + 0.4), 0.12, 'Yellow', subdiv=1)
    # beacons (emissive neon -> tuned to red by world palette)
    for z in (H + 1.0, H + 8.5, H + 13.1, 40.0, 20.0):
        B.sphere((0, 0, z), 0.34 if z > H else 0.24, 'Neon', subdiv=2)
    # guy cables
    for k in range(4):
        a = TAU * k / 4 + 0.5
        anchor = Vector((16.0 * math.cos(a), 16.0 * math.sin(a), 0.0))
        B.box(center=(anchor.x, anchor.y, 0.4), size=(1.4, 1.4, 0.8), mat='Concrete', bevel=0.08)
        for zc in (34.0, 42.0):
            r = base_r + (top_r - base_r) * (zc / H)
            B.tube([(r * math.cos(a), r * math.sin(a), zc), anchor + Vector((0, 0, 0.55))], 0.035, 'Cable', sides=6)
    # equipment shelter at base
    B.box(center=(4.8, -3.6, 1.5), size=(3.6, 2.8, 3.0), mat='Concrete', bevel=0.10)
    B.box(center=(4.8, -2.18, 1.45), size=(1.05, 0.10, 2.05), mat='Metal', bevel=0.03)
    B.box(center=(4.8, -2.12, 2.75), size=(1.35, 0.10, 0.16), mat='Neon')
    B.box(center=(4.8, -3.6, 3.15), size=(3.9, 3.1, 0.22), mat='Metal', bevel=0.05)
    B.tube([(4.2, -3.0, 3.2), (4.2, -3.0, 6.2)], 0.06, 'Metal', sides=6)
    return B.finalize(weighted=True)


def build_observatory():
    B = Builder('SM_Observatory')
    R = 5.6
    # base foundation
    B.lathe([(R + 1.2, 0.0), (R + 1.2, 0.75), (R + 0.4, 1.05), (R, 1.05)], 'Concrete', axis='z', segs=36, smooth=True, closed=False)
    B.cyl(P(0, 0, 0.7), P(0, 0, 1.1), R + 0.5, 'Concrete', r1=R + 0.1, segs=36)
    # drum wall
    B.cyl(P(0, 0, 1.0), P(0, 0, 6.3), R, 'Concrete', segs=36)
    # vertical pilaster ribs and dark metal panels
    for k in range(12):
        a = TAU * k / 12
        ca, sa = math.cos(a), math.sin(a)
        B.box(center=((R + 0.12) * ca, (R + 0.12) * sa, 3.6), size=(0.34, 0.55, 5.0), mat='Metal', bevel=0.06, rot=(0, 0, a))
    # gallery window ring
    B.lathe([(R + 0.05, 4.55), (R + 0.16, 4.55), (R + 0.16, 5.45), (R + 0.05, 5.45)], 'Glass', axis='z', segs=36, closed=True, smooth=True)
    B.lathe([(R + 0.25, 4.36), (R + 0.25, 4.50), (R, 4.50), (R, 4.36)], 'Metal', axis='z', segs=36, closed=True, smooth=False)
    B.lathe([(R + 0.25, 5.50), (R + 0.25, 5.66), (R, 5.66), (R, 5.50)], 'Metal', axis='z', segs=36, closed=True, smooth=False)
    # entrance porch on +X side with steps
    B.box(center=(R + 0.55, 0, 1.6), size=(1.6, 3.0, 2.6), mat='Metal', bevel=0.08)
    B.box(center=(R + 1.36, 0, 1.42), size=(0.10, 1.5, 2.15), mat='Glass', bevel=0.04)
    B.box(center=(R + 1.38, 0, 2.72), size=(0.14, 3.2, 0.16), mat='Neon')
    for s in (-1, 1):
        B.box(center=(R + 1.34, s * 0.85, 2.72), size=(0.14, 0.12, 0.2), mat='Light')
        # porch side pillars
        B.box(center=(R + 1.35, s * 1.55, 1.6), size=(0.22, 0.22, 2.7), mat='Metal', bevel=0.04)
    for k in range(3):
        B.box(center=(R + 1.55 + k * 0.34, 0, 0.65 - k * 0.21), size=(0.38, 3.0, 0.42), mat='Concrete', bevel=0.03)
    # dome
    dome_prof = [(R + 0.35, 0.0), (R + 0.35, 0.55), (R + 0.28, 1.25)]
    for k in range(1, 13):
        t = (k / 12) * (math.pi * 0.5)
        dome_prof.append((max(R * math.cos(t), 0.06), 1.25 + R * 0.92 * math.sin(t)))
    # revolve shell around Z by building custom rings via lathe closed loop with inner return? Use solid dome lathe (outer + inner)
    outer = [(max(R * math.cos(t * math.pi * 0.5), 0.05), 1.25 + R * 0.92 * math.sin(t * math.pi * 0.5)) for t in [i / 14 for i in range(15)]]
    prof_closed = [(R, 0.85), (R + 0.25, 0.85), (R + 0.25, 1.25)] + outer[1:] + [(0.05, 1.25 - 0.12)]
    B.lathe(prof_closed, 'White', axis='z', origin=(0, 0, 5.25), segs=40, smooth=True, closed=True)
    # dome ribs (meridians) + base ring
    for k in range(12):
        a = TAU * k / 12 + 0.13
        pts = [( (R + 0.29) * math.cos(t) * math.cos(a), (R + 0.29) * math.cos(t) * math.sin(a), 5.25 + 1.25 + (R * 0.92 + 0.03) * math.sin(t) ) for t in [i / 10 * math.pi * 0.5 for i in range(11)]]
        pts[-1] = (0.0, 0.0, 5.25 + 1.25 + R * 0.92 + 0.05)
        B.tube(pts, 0.075, 'Metal', sides=6)
    B.lathe([(R + 0.42, 5.95), (R + 0.42, 6.42), (R + 0.15, 6.42), (R + 0.15, 5.95)], 'Metal', axis='z', segs=40, closed=True, smooth=False)
    # telescope slit: dark channel + open shutter door + telescope tube
    slit_ang = math.radians(35)
    # slit as a dark wedge/box laid over the dome from z 6.5 to apex, oriented radially at azimuth slit_ang
    for i in range(7):
        t = 0.20 + i * 0.115
        rr = (R + 0.34) * math.cos(t * math.pi * 0.5)
        zz = 5.25 + 1.25 + (R * 0.92 + 0.10) * math.sin(t * math.pi * 0.5)
        wdt = 1.15 - i * 0.10
        B.box(center=(rr * math.cos(slit_ang), rr * math.sin(slit_ang), zz), size=(1.05, wdt, 0.16), mat='Glass', bevel=0.03,
              rot=(0, -(t * math.pi * 0.5) * 0.85, slit_ang))
    # telescope tube emerging from slit
    dirv = Vector((math.cos(slit_ang) * 0.62, math.sin(slit_ang) * 0.62, 0.78)).normalized()
    base = Vector((R * 0.42 * math.cos(slit_ang), R * 0.42 * math.sin(slit_ang), 5.25 + 1.25 + R * 0.72))
    B.cyl(base, base + dirv * 5.4, 0.92, 'Metal', r1=0.82, segs=24)
    B.cyl(base + dirv * 5.4, base + dirv * 5.9, 1.02, 'Metal', r1=0.95, segs=24)
    B.cyl(base + dirv * 5.9, base + dirv * 5.98, 0.86, 'Glass', segs=24)
    for k in range(3):
        B.cyl(base + dirv * (1.6 + k * 1.3), base + dirv * (1.85 + k * 1.3), 1.0, 'White', segs=24)
    # secondary dish + comms mast on the side
    B.tube([(-R - 0.3, 2.2, 1.0), (-R - 1.2, 2.2, 9.0)], 0.14, 'Metal', sides=8)
    B.sphere((-R - 1.55, 2.2, 9.8), 1.15, 'White', subdiv=2, smooth=True, scale=(1, 1, 0.32), rot=(0, -0.9, 0.25))
    B.tube([(-R - 1.55, 2.2, 9.8), (-R - 2.4, 2.2, 10.05)], 0.06, 'Metal', sides=6)
    B.sphere((-R - 1.2, 2.2, 9.02), 0.16, 'Neon', subdiv=2)
    # cyan neon accent strips at base
    for k in range(6):
        a = TAU * k / 6 + 0.25
        B.box(center=((R + 1.22) * math.cos(a), (R + 1.22) * math.sin(a), 0.52), size=(0.16, 1.9, 0.12), mat='Neon', rot=(0, 0, a + math.pi / 2))
    return B.finalize(weighted=True)


def build_wind_turbine():
    B = Builder('SM_WindTurbine')
    H = 52.0
    # foundation
    B.lathe([(2.9, 0.0), (2.9, 0.5), (2.3, 0.95), (1.5, 1.15), (1.35, 3.4), (1.05, 3.6)], 'Concrete', axis='z', segs=28, smooth=True, closed=False)
    B.cyl(P(0, 0, 0.7), P(0, 0, 3.6), 1.36, 'Concrete', segs=28)
    # tower (hollow-looking tapered shell)
    B.tube([(0, 0, 3.2), (0.0, 0, H - 0.6)], 1.18, 'White', sides=28, smooth=True, radii=[1.20, 0.62])
    # neon accent ring bands
    for z, rr in ((4.1, 1.24), (H - 4.0, 0.74)):
        B.lathe([(rr - 0.02, -0.15), (rr + 0.05, -0.15), (rr + 0.05, 0.15), (rr - 0.02, 0.15)], 'Neon', axis='z', origin=(0, 0, z), segs=28, closed=True, smooth=True)
    # service door
    B.box(center=(1.14, 0, 4.9), size=(0.12, 0.9, 1.9), mat='Metal', bevel=0.03, rot=(0, 0.0, 0.0))
    # nacelle
    B.ring_loft([
        (-2.3, 0.55, 0.45, H - 0.15, H + 1.25, 0.12, 0.12),
        (-1.6, 0.86, 0.74, H - 0.55, H + 1.62, 0.18, 0.20),
        (0.6, 0.92, 0.82, H - 0.55, H + 1.72, 0.20, 0.22),
        (2.1, 0.86, 0.70, H - 0.35, H + 1.50, 0.18, 0.20),
        (2.55, 0.72, 0.50, H - 0.05, H + 1.15, 0.14, 0.14),
    ], 'White')
    # nacelle cooling grille & stripe
    for k in range(4):
        B.box(center=(-1.4 - k * 0.22, 0.84, H + 0.55), size=(0.10, 0.06, 0.85), mat='Metal', bevel=0.02, rot=(0, 0.55, 0))
    B.box(center=(0.5, 0, H + 1.72), size=(2.6, 0.34, 0.06), mat='Neon', bevel=0.02)
    # hub + spinner
    hub = Vector((2.75, 0.0, H + 0.62))
    B.sphere(hub, 1.02, 'White', subdiv=3, smooth=True, scale=(1.55, 1.0, 1.0))
    B.cyl(hub + Vector((0.85, 0, 0)), hub + Vector((1.75, 0, 0)), 0.56, 'White', r1=0.16, segs=20)
    # blades: airfoil-ish lofted shapes along radial direction in XZ plane
    def blade(angle_deg):
        ang = math.radians(90 + angle_deg)
        radial = Vector((math.cos(ang), 0, math.sin(ang)))
        tangential = Vector((-math.sin(ang), 0, math.cos(ang)))
        # blade dimensions: r from 0.7..26.5, chord wide near root third, narrow tip
        stations = [(0.65, 1.0, 0.42, 26), (2.0, 1.55, 0.50, 22), (5.0, 1.85, 0.46, 17), (10.0, 1.65, 0.34, 10), (16.0, 1.28, 0.24, 5), (21.5, 0.92, 0.15, 2), (25.2, 0.55, 0.08, 0), (26.4, 0.16, 0.03, 0)]
        rings = []
        for (r, chord, thick, pitch) in stations:
            pr = math.radians(pitch)
            cdir = radial * math.cos(pr) + tangential * math.sin(pr)
            ndir = -radial * math.sin(pr) + tangential * math.cos(pr)
            ring = []
            for k in range(12):
                a = TAU * k / 12
                u = math.cos(a) * chord * 0.5
                v = math.sin(a) * thick * (0.5 + 0.15 * math.cos(a))  # cambered thickness
                pt = hub + radial * r + cdir * u + ndir * v
                ring.append(tuple(pt))
            rings.append(ring)
        B.loft(rings, 'White', smooth=True, caps=True)
        # tip neon band
        r0, r1 = 24.4, 25.2
        B.box(center=hub + radial * ((r0 + r1) * 0.5), size=(r1 - r0, 0.95, 0.10), mat='Neon', bevel=0.03,
              rot=(0, -ang + math.pi / 2, 0))
    blade(0)
    blade(120)
    blade(240)
    # rear anemometer & lightning rods
    B.tube([(-1.2, 0, H + 1.7), (-1.2, 0, H + 3.4)], 0.045, 'Metal', sides=6)
    B.sphere((-1.2, 0, H + 3.45), 0.12, 'Neon', subdiv=2)
    for s in (-1, 1):
        B.tube([(-1.9, 0, H + 1.3), (-2.6, s * 0.9, H + 2.1)], 0.045, 'Metal', sides=6)
        B.sphere((-2.6, s * 0.9, H + 2.15), 0.16, 'Neon', subdiv=2)
    return B.finalize(weighted=True)


def _billboard_supports(B, span_y_half, panel_bottom, panel_top, style=1, thick=0.8):
    """Steel support frame behind a billboard panel; front faces +X, rear at x<0."""
    zc = (panel_bottom + panel_top) * 0.5
    H = panel_top - panel_bottom
    if style == 1:
        # twin heavy A-frame towers
        for s in (-1, 1):
            y = s * span_y_half * 0.58
            B.box(center=(-0.4, y, 0.5), size=(3.6, 2.4, 1.0), mat='Concrete', bevel=0.12)
            B.box(center=(-0.25, y, zc * 0.5 + 0.3), size=(1.35, 1.05, panel_bottom + 0.6), mat='Metal', bevel=0.10, segs=2)
            for k in range(6):
                zz = 1.2 + k * (panel_bottom - 1.0) / 6
                B.box(center=(-0.92, y, zz + 0.45), size=(0.16, 1.25, 0.16), mat='Metal', bevel=0.04)
            # rear raking struts
            for sy in (-0.38, 0.38):
                B.tube([(-0.7, y + sy, panel_top - 1.2), (-5.6, y + sy * 2.2, 0.25)], 0.20, 'Metal', sides=8, smooth=True)
                B.box(center=(-5.75, y + sy * 2.2, 0.35), size=(1.5, 1.25, 0.70), mat='Concrete', bevel=0.08)
            B.tube([(-0.7, y, panel_top - 0.4), (-0.7, y, panel_bottom + 0.5)], 0.14, 'Metal', sides=8)
    elif style == 2:
        # central tapered monopole + two raking struts
        B.box(center=(-0.55, 0, 0.55), size=(3.2, 3.2, 1.1), mat='Concrete', bevel=0.12)
        B.tube([(-0.45, 0, 1.0), (-0.45, 0, panel_bottom + 0.5)], 0.62, 'Metal', sides=12, smooth=True, radii=[0.72, 0.50])
        for s in (-1, 1):
            B.tube([(-0.55, 0, panel_bottom - 0.3), (-0.55, s * span_y_half * 0.55, panel_bottom - 0.2), (-0.55, s * span_y_half * 0.62, panel_top + 0.2)], 0.16, 'Metal', sides=8)
            B.tube([(-0.55, s * 1.4, panel_bottom - 1.5), (-4.2, s * 2.4, 0.25)], 0.16, 'Metal', sides=8)
            B.box(center=(-4.35, s * 2.4, 0.35), size=(1.3, 1.1, 0.65), mat='Concrete', bevel=0.08)
    else:
        # low wide frame with inclined front legs + rear braces
        for s in (-1, 0, 1):
            y = s * span_y_half * 0.72
            B.box(center=(-0.3, y, 0.5), size=(2.6, 1.8, 0.95), mat='Concrete', bevel=0.10)
            B.box(center=(-0.3, y, zc * 0.5 + 0.35), size=(1.1, 0.85, panel_bottom + 0.5), mat='Metal', bevel=0.08)
            B.tube([(-0.62, y, panel_top - 0.8), (-4.6, y, 0.30)], 0.17, 'Metal', sides=8, smooth=True)
    # back ribs + catwalk behind the panel
    for y in range(-int(span_y_half) + 1, int(span_y_half), 2):
        B.box(center=(-thick * 0.5 - 0.22, y, zc), size=(0.28, 0.20, H + 0.5), mat='Metal', bevel=0.04)
    B.box(center=(-thick * 0.5 - 0.9, 0, panel_bottom + 0.5), size=(1.5, span_y_half * 2.0 + 0.8, 0.14), mat='Metal', bevel=0.04)
    B.tube([(-thick * 0.5 - 1.55, -span_y_half, panel_bottom + 1.5), (-thick * 0.5 - 1.55, span_y_half, panel_bottom + 1.5)], 0.055, 'Metal', sides=6)
    for y in range(-int(span_y_half), int(span_y_half) + 1, 2):
        B.tube([(-thick * 0.5 - 1.55, y, panel_bottom + 0.55), (-thick * 0.5 - 1.55, y, panel_bottom + 1.5)], 0.045, 'Metal', sides=5)


def _billboard_body(B, half_w, panel_bottom, panel_top, thick=0.8, frame='Neon', back_slots=True):
    zc = (panel_bottom + panel_top) * 0.5
    H = panel_top - panel_bottom
    # main housing
    B.box(center=(0, 0, zc), size=(thick, half_w * 2 + 0.5, H + 0.5), mat='Metal', bevel=0.10, segs=2)
    # front screen face
    B.box(center=(thick * 0.5 + 0.04, 0, zc), size=(0.10, half_w * 2, H), mat='Glass', bevel=0.05)
    # neon frame
    for z in (panel_bottom - 0.13, panel_top + 0.13):
        B.box(center=(thick * 0.5 + 0.10, 0, z), size=(0.10, half_w * 2 + 0.14, 0.16), mat=frame)
    for y in (-half_w - 0.07, half_w + 0.07):
        B.box(center=(thick * 0.5 + 0.10, y, zc), size=(0.10, 0.16, H + 0.38), mat=frame)
    # top luminaires
    n = max(3, int(half_w // 3))
    for k in range(n):
        y = -half_w * 0.8 + (1.6 * half_w) * k / max(1, n - 1)
        B.box(center=(thick * 0.5 + 0.35, y, panel_top + 0.55), size=(0.5, 0.42, 0.28), mat='Metal', bevel=0.06)
        B.box(center=(thick * 0.5 + 0.35, y, panel_bottom + H * 0.0 + panel_top + 0.38), size=(0.42, 0.34, 0.06), mat='Light')


def build_billboard_01():
    B = Builder('SM_Billboard_01')
    half_w, pb, pt, thick = 12.0, 7.4, 18.6, 0.85
    zc = (pb + pt) * 0.5
    _billboard_body(B, half_w, pb, pt, thick, 'Neon')
    _billboard_supports(B, half_w, pb, pt, style=1, thick=thick)
    fx = thick * 0.5 + 0.10
    # front graphics: FUEL huge, AFTERBURN subtitle, speed bars, emblem
    draw_text(B, 'FUEL', -1.0, zc + 1.45, 4.9, fx, 0.12, 'Neon', 1, 'c')
    draw_text(B, 'AFTERBURN', -1.0, zc - 2.35, 1.25, fx, 0.10, 'White', 1, 'c')
    # diagonal speed stripes right side
    for k in range(4):
        y = 6.4 + k * 0.62
        B.box(center=(fx + 0.04, y, zc + 1.6), size=(0.08, 0.26, 5.4), mat='Neon', rot=(0.32, 0, 0), bevel=0.02)
    for k in range(2):
        B.box(center=(fx + 0.04, 6.4 + k * 0.62, zc - 2.3), size=(0.08, 0.24, 2.4), mat='Yellow', rot=(0.32, 0, 0), bevel=0.02)
    # left side big double-chevron emblem
    for k in range(2):
        yy = -6.3 - k * 1.05
        for s in (-1, 1):
            B.box(center=(fx + 0.04, yy, zc + s * 1.25), size=(0.08, 0.42, 4.1), mat='Neon' if k == 0 else 'White', rot=(s * 0.62, 0, 0), bevel=0.02)
    # small logo strip + "RUSH THE HORIZON"
    B.box(center=(fx + 0.02, 0, zc - 3.6), size=(0.06, 21.0, 0.07), mat='Neon')
    draw_text(B, 'STORM', -1.0, zc - 4.42, 0.62, fx, 0.08, 'Yellow', 1, 'c')
    # rear side: dark back panel + neon logo for viewers behind
    bx = -thick * 0.5 - 0.06
    B.box(center=(bx, 0, zc), size=(0.10, half_w * 2 - 0.6, pt - pb - 0.6), mat='Metal', bevel=0.05)
    draw_text(B, 'FUEL', 0, zc + 0.6, 3.3, bx - 0.05, 0.10, 'Neon', -1, 'c')
    draw_text(B, 'AFTERBURN', 0, zc - 2.5, 0.95, bx - 0.05, 0.08, 'White', -1, 'c')
    return B.finalize(weighted=True)


def build_billboard_02():
    B = Builder('SM_Billboard_02')
    half_w, pb, pt, thick = 9.2, 6.6, 15.6, 0.75
    zc = (pb + pt) * 0.5
    _billboard_body(B, half_w, pb, pt, thick, 'Neon')
    _billboard_supports(B, half_w, pb, pt, style=2, thick=thick)
    fx = thick * 0.5 + 0.10
    # graphics: "CANYON RUSH" theme - diagonal canyon strata lines + bold FUEL
    draw_text(B, 'RUSH', -0.6, zc + 1.6, 2.9, fx, 0.11, 'Neon', 1, 'c')
    draw_text(B, 'CANYON', -0.6, zc - 1.05, 1.05, fx, 0.09, 'White', 1, 'c')
    draw_text(B, 'FUEL', -0.6, zc - 2.75, 0.85, fx, 0.08, 'Yellow', 1, 'c')
    # angular mountain/canyon chevrons
    for s in (-1, 1):
        for k in range(2):
            B.box(center=(fx + 0.04, s * (5.6 + k * 0.75), zc + 0.5), size=(0.08, 0.34, 6.2), mat='Neon' if k == 0 else 'White', rot=(s * 0.36, 0, 0), bevel=0.02)
    B.box(center=(fx + 0.02, 0, zc - 3.65), size=(0.06, 16.4, 0.07), mat='Neon')
    # rear
    bx = -thick * 0.5 - 0.06
    B.box(center=(bx, 0, zc), size=(0.10, half_w * 2 - 0.5, pt - pb - 0.5), mat='Metal', bevel=0.05)
    draw_text(B, 'FUEL', 0, zc, 2.5, bx - 0.05, 0.10, 'Neon', -1, 'c')
    return B.finalize(weighted=True)


def build_billboard_03():
    B = Builder('SM_Billboard_03')
    half_w, pb, pt, thick = 10.5, 4.6, 12.2, 0.8
    zc = (pb + pt) * 0.5
    _billboard_body(B, half_w, pb, pt, thick, 'Neon')
    _billboard_supports(B, half_w, pb, pt, style=3, thick=thick)
    fx = thick * 0.5 + 0.10
    # hazard stripe frame + AFTERBURN headline
    for k in range(9):
        y = -half_w + 1.0 + k * 2.3
        B.box(center=(fx + 0.03, y, pb + 0.55), size=(0.07, 0.42, 1.25), mat='Yellow', rot=(0.62, 0, 0))
        B.box(center=(fx + 0.03, y + 1.15, pb + 0.55), size=(0.07, 0.42, 1.25), mat='Neon', rot=(0.62, 0, 0))
        B.box(center=(fx + 0.03, y, pt - 0.55), size=(0.07, 0.42, 1.25), mat='Yellow', rot=(-0.62, 0, 0))
    draw_text(B, 'AFTERBURN', 0, zc + 0.95, 2.05, fx, 0.11, 'Neon', 1, 'c')
    draw_text(B, 'FUEL', 0, zc - 1.55, 1.15, fx, 0.09, 'White', 1, 'c')
    # big diagonal slash across
    B.box(center=(fx + 0.03, 0, zc - 3.05), size=(0.07, 19.6, 0.12), mat='Neon')
    B.box(center=(fx + 0.03, 0, zc - 3.35), size=(0.07, 19.6, 0.06), mat='White')
    bx = -thick * 0.5 - 0.06
    B.box(center=(bx, 0, zc), size=(0.10, half_w * 2 - 0.5, pt - pb - 0.5), mat='Metal', bevel=0.05)
    draw_text(B, 'FUEL', 0, zc, 2.3, bx - 0.05, 0.10, 'Neon', -1, 'c')
    return B.finalize(weighted=True)


def build_container():
    B = Builder('SM_Container')
    L, W, H = 6.2, 2.5, 2.7
    z0 = 0.16
    # main shell
    B.box(center=(0, 0, z0 + H * 0.5), size=(L - 0.16, W - 0.10, H - 0.12), mat='Metal', bevel=0.10, segs=2)
    # frame corner posts & rails
    for sx in (-1, 1):
        for sy in (-1, 1):
            B.box(center=(sx * (L * 0.5 - 0.09), sy * (W * 0.5 - 0.09), z0 + H * 0.5), size=(0.22, 0.22, H), mat='Yellow', bevel=0.035)
            for sz in (0, 1):
                B.box(center=(sx * (L * 0.5 - 0.09), sy * (W * 0.5 - 0.09), z0 + sz * H + (0.09 if sz else -0.09) + (0.0 if sz else 0.0)),
                      size=(0.32, 0.30, 0.22), mat='Yellow', bevel=0.04)
    for sy in (-1, 1):
        for zz in (z0 + 0.08, z0 + H - 0.08):
            B.box(center=(0, sy * (W * 0.5 - 0.05), zz), size=(L, 0.16, 0.18), mat='Metal', bevel=0.035)
    for sx in (-1, 1):
        for zz in (z0 + 0.08, z0 + H - 0.08):
            B.box(center=(sx * (L * 0.5 - 0.05), 0, zz), size=(0.16, W, 0.18), mat='Metal', bevel=0.035)
    # corrugated side walls
    for sy in (-1, 1):
        for k in range(13):
            x = -L * 0.5 + 0.52 + k * (L - 1.04) / 12
            B.box(center=(x, sy * (W * 0.5 + 0.015), z0 + H * 0.5), size=(0.26, 0.09, H - 0.44), mat='Metal', bevel=0.035)
        # lower skid rail
        B.box(center=(0, sy * (W * 0.5 - 0.02), z0 + 0.16), size=(L - 0.6, 0.16, 0.16), mat='Metal', bevel=0.03)
        # livery stripe & number panels
        B.box(center=(-0.3, sy * (W * 0.5 + 0.075), z0 + H * 0.60), size=(2.5, 0.03, 0.62), mat='Glass', bevel=0.02)
        B.box(center=(-0.3, sy * (W * 0.5 + 0.092), z0 + H * 0.60 - 0.20), size=(2.1, 0.02, 0.12), mat='Yellow')
        B.box(center=(-0.3, sy * (W * 0.5 + 0.092), z0 + H * 0.60 + 0.06), size=(1.5, 0.02, 0.10), mat='Neon')
        B.box(center=(1.9, sy * (W * 0.5 + 0.085), z0 + H * 0.46), size=(0.9, 0.025, 0.5), mat='Glass', bevel=0.02)
        draw_text(B, 'FUEL', 1.9, z0 + H * 0.46, 0.34, sy * (W * 0.5 + 0.10), 0.03, 'Neon', sy, 'c')
        # hazard chevrons near ends
        for k in range(3):
            for sxx in (-1, 1):
                B.box(center=(sxx * (L * 0.5 - 0.55), sy * (W * 0.5 + 0.08), z0 + 0.42 + k * 0.22), size=(0.46, 0.025, 0.10), mat='Yellow',
                      rot=(0, sxx * 0.6, 0))
    # roof corrugation
    for k in range(10):
        x = -L * 0.5 + 0.6 + k * (L - 1.2) / 9
        B.box(center=(x, 0, z0 + H + 0.01), size=(0.22, W - 0.34, 0.075), mat='Metal', bevel=0.03)
    # door end (x = +L/2, facing +X)
    dx = L * 0.5 + 0.02
    B.box(center=(dx + 0.02, 0, z0 + H * 0.5), size=(0.08, W - 0.36, H - 0.42), mat='Metal', bevel=0.03)
    B.box(center=(dx + 0.07, 0, z0 + H * 0.5), size=(0.03, 0.035, H - 0.42), mat='Glass')
    for y in (-0.72, -0.28, 0.28, 0.72):
        B.box(center=(dx + 0.09, y, z0 + H * 0.5), size=(0.045, 0.045, H - 0.34), mat='Yellow', bevel=0.012)
        B.box(center=(dx + 0.13, y + (0.11 if y < 0 else -0.11), z0 + H * 0.36), size=(0.045, 0.24, 0.06), mat='Yellow', bevel=0.015)
    # rear end closed panel + vents
    rx = -L * 0.5 - 0.02
    B.box(center=(rx, 0, z0 + H * 0.5), size=(0.07, W - 0.36, H - 0.42), mat='Metal', bevel=0.04)
    for k in range(4):
        B.box(center=(rx - 0.05, 0, z0 + 0.6 + k * 0.28), size=(0.03, W - 0.8, 0.07), mat='Glass', bevel=0.01)
    # bottom skids
    for sy in (-0.7, 0.7):
        B.box(center=(0, sy, 0.09), size=(L - 0.8, 0.22, 0.18), mat='Metal', bevel=0.03)
    return B.finalize(weighted=True)


def build_fuel_cache():
    B = Builder('SM_FuelCache')
    # ground skid legs
    for k in range(3):
        a = TAU * k / 3 + math.pi / 6
        B.box(center=(0.52 * math.cos(a), 0.52 * math.sin(a), 0.10), size=(0.62, 0.22, 0.20), mat='Metal', bevel=0.04, rot=(0, 0, a))
        B.tube([(0.50 * math.cos(a), 0.50 * math.sin(a), 0.16), (0.34 * math.cos(a), 0.34 * math.sin(a), 0.46)], 0.07, 'Metal', sides=8)
        B.sphere((0.34 * math.cos(a), 0.34 * math.sin(a), 0.46), 0.09, 'Yellow', subdiv=2)
    # base ring
    B.lathe([(0.42, 0.40), (0.56, 0.40), (0.56, 0.56), (0.42, 0.56)], 'Metal', axis='z', segs=12, smooth=False, closed=True)
    # glowing fuel core (hex prism)
    B.cyl(P(0, 0, 0.52), P(0, 0, 1.46), 0.25, 'Neon', segs=6, smooth=False)
    # glass containment sleeve
    B.lathe([(0.33, 0.56), (0.33, 1.40), (0.29, 1.46), (0.27, 1.46), (0.27, 0.56)], 'Glass', axis='z', segs=20, smooth=True, closed=True)
    # metal ring collars
    for z in (0.58, 0.94, 1.36):
        B.lathe([(0.26, z - 0.055), (0.39, z - 0.07), (0.39, z + 0.07), (0.26, z + 0.055)], 'Metal', axis='z', segs=20, smooth=True, closed=True)
        for k in range(6):
            a = TAU * k / 6
            B.cyl(P(0.41 * math.cos(a), 0.41 * math.sin(a), z - 0.04), P(0.41 * math.cos(a), 0.41 * math.sin(a), z + 0.04), 0.045, 'Yellow', segs=8)
    # outer protective cage struts
    for k in range(6):
        a = TAU * k / 6 + math.pi / 6
        ca, sa = math.cos(a), math.sin(a)
        B.tube([(0.50 * ca, 0.50 * sa, 0.52), (0.56 * ca, 0.56 * sa, 0.95), (0.50 * ca, 0.50 * sa, 1.50), (0.34 * ca, 0.34 * sa, 1.72)], 0.055, 'Metal', sides=8)
    # top cap & emitter
    B.lathe([(0.34, 1.60), (0.48, 1.66), (0.48, 1.76), (0.30, 1.86), (0.12, 1.86)], 'Yellow', axis='z', segs=20, smooth=True, closed=False)
    B.cyl(P(0, 0, 1.84), P(0, 0, 1.98), 0.20, 'Metal', segs=16)
    B.sphere((0, 0, 2.04), 0.12, 'Neon', subdiv=2)
    for k in range(3):
        a = TAU * k / 3
        B.tube([(0.16 * math.cos(a), 0.16 * math.sin(a), 1.92), (0.28 * math.cos(a), 0.28 * math.sin(a), 2.22)], 0.03, 'Metal', sides=6)
        B.sphere((0.28 * math.cos(a), 0.28 * math.sin(a), 2.24), 0.055, 'Neon', subdiv=1)
    B.tube([(0.14, 0.1, 1.90), (0.18, 0.14, 2.55)], 0.022, 'Cable', sides=5, radii=[0.03, 0.012])
    # side canisters (white with yellow bands + hose)
    for s in (-1, 1):
        cxx, cyy = 0.18 * s, -0.44
        B.cyl(P(cxx, cyy, 0.62), P(cxx, cyy, 1.28), 0.13, 'White', r1=0.13, segs=14)
        B.cyl(P(cxx, cyy, 0.90), P(cxx, cyy, 0.99), 0.145, 'Yellow', segs=14)
        B.sphere((cxx, cyy, 1.30), 0.13, 'White', subdiv=2, scale=(1, 1, 0.55))
        B.sphere((cxx, cyy, 1.40), 0.045, 'Metal', subdiv=1)
        B.tube([(cxx, cyy, 1.36), (cxx + 0.10 * s, -0.34, 1.55), (0.12 * s, -0.2, 1.58)], 0.028, 'Cable', sides=6)
        B.box(center=(cxx, cyy - 0.16, 0.86), size=(0.20, 0.045, 0.10), mat='Neon', bevel=0.02)
    # hazard stripes on base platform
    for k in range(3):
        a = TAU * k / 3 + 0.2
        B.box(center=(0.60 * math.cos(a), 0.60 * math.sin(a), 0.22), size=(0.34, 0.03, 0.10), mat='Yellow', rot=(0, 0, a + math.pi / 2))
    return B.finalize(weighted=True)


def build_flare_pylon():
    B = Builder('SM_FlarePylon')
    # base
    B.box(center=(0, 0, 0.20), size=(1.45, 1.45, 0.40), mat='Concrete', bevel=0.08, segs=2)
    B.box(center=(0, 0, 0.52), size=(1.05, 1.05, 0.26), mat='Metal', bevel=0.06)
    # tapered hexagonal obelisk
    B.lathe([(0.60, 0.62), (0.44, 2.0), (0.30, 3.55), (0.42, 3.72), (0.42, 3.90), (0.25, 3.95)], 'Metal', axis='z', segs=6, smooth=False, closed=False)
    # neon energy bands
    for z, r in ((1.05, 0.56), (1.95, 0.46), (2.85, 0.36)):
        B.lathe([(r, z - 0.08), (r + 0.045, z - 0.08), (r + 0.045, z + 0.08), (r, z + 0.08)], 'Neon', axis='z', segs=6, smooth=False, closed=True)
    # hazard yellow panels on the faces
    for k in range(3):
        a = TAU * k / 3 + 0.0
        B.box(center=(0.49 * math.cos(a), 0.49 * math.sin(a), 1.50), size=(0.05, 0.28, 0.62), mat='Yellow', bevel=0.02, rot=(0.10 * math.sin(a), 0, a + math.pi / 2))
    # brazier bowl + flame prongs
    B.lathe([(0.16, 3.92), (0.52, 4.10), (0.60, 4.38), (0.52, 4.45), (0.40, 4.18), (0.14, 4.05)], 'Metal', axis='z', segs=14, smooth=True, closed=True)
    for k in range(4):
        a = TAU * k / 4 + 0.4
        B.tube([(0.44 * math.cos(a), 0.44 * math.sin(a), 4.28), (0.36 * math.cos(a), 0.36 * math.sin(a), 4.86),
                (0.18 * math.cos(a), 0.18 * math.sin(a), 5.05)], 0.045, 'Metal', sides=6, radii=[0.06, 0.045, 0.02])
    # flame core
    B.sphere((0, 0, 4.46), 0.30, 'Neon', subdiv=2, scale=(0.85, 0.85, 1.35))
    B.sphere((0, 0, 4.72), 0.18, 'Neon', subdiv=2, scale=(0.8, 0.8, 1.5))
    # cable entry + diagonal braces
    for k in range(3):
        a = TAU * k / 3 + 0.5
        B.tube([(0.70 * math.cos(a), 0.70 * math.sin(a), 0.40), (0.36 * math.cos(a), 0.36 * math.sin(a), 1.15)], 0.05, 'Metal', sides=6)
    B.tube([(0.62, 0.30, 0.28), (0.95, 0.62, 0.06), (1.30, 0.82, 0.06)], 0.04, 'Cable', sides=6)
    return B.finalize(weighted=True)


# ---------------------------------------------------------------------------
#  MAIN
# ---------------------------------------------------------------------------
def main():
    clear_scene()
    os.makedirs(MESH_DIR, exist_ok=True)
    os.makedirs(RENDER_DIR, exist_ok=True)
    objs = {}

    # Rocks
    objs['SM_Rock_01'] = make_rock('SM_Rock_01', seed=11, size=(1.55, 1.30, 1.45), subdiv=5, amp=0.28, shape='boulder', strata=0.9)
    objs['SM_Rock_02'] = make_rock('SM_Rock_02', seed=27, size=(2.05, 1.35, 1.15), subdiv=5, amp=0.26, shape='slab', strata=1.0)
    objs['SM_Rock_03'] = make_rock('SM_Rock_03', seed=43, size=(1.15, 1.05, 1.95), subdiv=5, amp=0.24, shape='spire', strata=0.75, fluting=0.15)
    objs['SM_Rock_04'] = make_rock('SM_Rock_04', seed=61, size=(3.4, 2.9, 2.25), subdiv=6, amp=0.22, shape='butte', strata=0.8, fluting=0.36, noise_scale=1.5)
    objs['SM_Rock_05'] = make_rock('SM_Rock_05', seed=88, size=(2.7, 2.4, 3.05), subdiv=6, amp=0.22, shape='mesa', strata=0.85, fluting=0.46, noise_scale=1.6)
    objs['SM_Arch_01'] = build_arch()

    # Vegetation
    objs['SM_Cactus'] = build_cactus()
    objs['SM_Pine'] = build_pine()
    objs['SM_DeadTree'] = build_dead_tree()
    objs['SM_Scrub'] = build_scrub()

    # Props
    objs['SM_StartGate'] = build_start_gate()
    objs['SM_Refuel'] = build_refuel()
    objs['SM_RadioTower'] = build_radio_tower()
    objs['SM_Observatory'] = build_observatory()
    objs['SM_WindTurbine'] = build_wind_turbine()
    objs['SM_Billboard_01'] = build_billboard_01()
    objs['SM_Billboard_02'] = build_billboard_02()
    objs['SM_Billboard_03'] = build_billboard_03()
    objs['SM_Container'] = build_container()
    objs['SM_FuelCache'] = build_fuel_cache()
    objs['SM_FlarePylon'] = build_flare_pylon()

    # ---------------- previews ----------------
    W = 1100
    Hpx = 620
    studio_render(os.path.join(RENDER_DIR, 'Preview_StartGate.png'), [objs['SM_StartGate']], direction=(0.86, 0.50, 0.16), res=(W, Hpx), samples=20,
                  ground_z=0.0, focal=58, distance=44.0, target=(0, 0, 7.2))
    studio_render(os.path.join(RENDER_DIR, 'Preview_Refuel.png'), [objs['SM_Refuel']], direction=(0.84, 0.55, 0.24), res=(W, Hpx), samples=20,
                  ground_z=0.0, focal=56, distance=27.0, target=(0.5, 0, 3.6))
    studio_render(os.path.join(RENDER_DIR, 'Preview_Billboard01.png'), [objs['SM_Billboard_01']], direction=(0.82, 0.55, 0.17), res=(W, Hpx), samples=20,
                  ground_z=0.0, focal=56, distance=42.0, target=(0.0, 0.0, 10.5))
    studio_render(os.path.join(RENDER_DIR, 'Preview_TowerTurbine.png'), [objs['SM_WindTurbine']], direction=(0.85, 0.50, 0.12), res=(820, 760), samples=20,
                  ground_z=0.0, focal=50, distance=165.0, target=(0.0, 0.0, 44.0))
    studio_render(os.path.join(RENDER_DIR, 'Preview_Observatory.png'), [objs['SM_Observatory']], direction=(0.82, 0.52, 0.26), res=(W, Hpx), samples=20,
                  ground_z=0.0, focal=56, distance=34.0, target=(0.0, 0.0, 6.8))
    studio_render(os.path.join(RENDER_DIR, 'Preview_ArchRocks.png'), [objs['SM_Arch_01']], direction=(0.55, 0.80, 0.20), res=(W, Hpx), samples=20,
                  ground_z=0.0, focal=52, distance=42.0, target=(0.0, 0.0, 6.0))
    # small props lineup
    small = [objs['SM_FuelCache'], objs['SM_FlarePylon'], objs['SM_Container'], objs['SM_Cactus'], objs['SM_Pine'], objs['SM_DeadTree'], objs['SM_Scrub']]
    # preview small props in a row by offsetting location temporarily
    xs = [0, 3.0, 8.5, 16.0, 20.0, 25.0, 29.0]
    for o, x in zip(small, xs):
        o.location.x = x
    bpy.context.view_layer.update()
    studio_render(os.path.join(RENDER_DIR, 'Preview_PropsLineup.png'), small, direction=(0.30, 0.90, 0.22), res=(1400, 520), samples=20,
                  ground_z=0.0, focal=60, distance=34.0, target=(13.0, 0.0, 3.0))
    for o in small:
        o.location.x = 0.0
    # rocks preview row
    rocks = [objs['SM_Rock_01'], objs['SM_Rock_02'], objs['SM_Rock_03'], objs['SM_Rock_04'], objs['SM_Rock_05']]
    for o, x in zip(rocks, [0, 4.5, 9.0, 15.5, 23.5]):
        o.location.x = x
    bpy.context.view_layer.update()
    studio_render(os.path.join(RENDER_DIR, 'Preview_Rocks.png'), rocks, direction=(0.25, 0.90, 0.20), res=(1400, 520), samples=20,
                  ground_z=0.0, focal=60, distance=24.0, target=(11.5, 0.0, 1.6), key_color=(1.0, 0.82, 0.66))
    for o in rocks:
        o.location.x = 0.0
    bpy.context.view_layer.update()

    save_blend(os.path.join(ROOT, 'ArtSource', 'Blender', 'World.blend'))
    for name, obj in objs.items():
        export_fbx(obj, os.path.join(MESH_DIR, name + '.fbx'))
    print('[FuelRace] world assets done: %d objects' % len(objs))


if __name__ == '__main__':
    main()