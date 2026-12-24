"""Builds FUEL: AFTERBURN vehicle bodies and wheels in Blender (HD, PBR-textured).

- High-detail geometry (Builder hd=True): dense lofted shells, bevelled panels, bolts,
  louvers, LED pods, coilovers with proper coils, rod ends, U-joints, etc.
- NO text / numbers / badges / livery stripes as geometry - all of that is painted
  into the PBR BaseColor atlases by vehicle_textures.bake_car()/bake_wheel().
- Exports FBX meshes + PBR texture sets + Cycles verification renders.

Run: blender.exe --background --python build_vehicles.py
Env: FR_BAKE=0 skip texture baking, FR_RENDER=0 skip preview renders (for quick iteration)
"""
import bpy, bmesh, math, os, sys, random, time
from mathutils import Vector, Matrix, Euler

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'ArtSource', 'Blender'))
DEPS_DIR = os.path.join(ROOT, '.deps')
if os.path.isdir(DEPS_DIR) and DEPS_DIR not in sys.path:
    sys.path.insert(0, DEPS_DIR)          # Pillow/numpy for texture baking (Blender ignores PYTHONPATH)
from fr_lib import (Builder, get_mat, clear_scene, export_fbx, save_blend, studio_render, _set_in, TAU)
import vehicle_textures as vt

MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
TEX_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Vehicles')
WHEEL_TEX_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Wheels')
RENDER_DIR = os.path.join(ROOT, 'ArtSource', 'Renders')


def P(x, y, z):
    return Vector((x, y, z))


# ============================================================================
#  Shared HD detail helpers
# ============================================================================
def bolt(B, p, n, r=0.010, h=0.010, mat='Chrome', washer=True, head='hex'):
    """Hex-head bolt (optionally with washer) pointing along n from p."""
    n = Vector(n).normalized(); p = Vector(p)
    if washer:
        B.cyl(p - n * 0.003, p + n * 0.0025, r * 1.55, mat, segs=14, smooth=False)
    if head == 'hex':
        B.cyl(p, p + n * h, r, mat, segs=6, smooth=False)
    else:
        B.cyl(p, p + n * h, r, mat, r1=r * 0.55, segs=14, smooth=False)


def bolt_line(B, a, b, count, n, r=0.009, h=0.009, mat='Chrome', washer=True):
    a = Vector(a); b = Vector(b)
    for i in range(count):
        t = i / float(count - 1) if count > 1 else 0.5
        bolt(B, a.lerp(b, t), n, r, h, mat, washer)


def rivets(B, a, b, count, n, r=0.0075, mat='Chrome'):
    """Dome rivet row."""
    a = Vector(a); b = Vector(b)
    for i in range(count):
        t = i / float(count - 1) if count > 1 else 0.5
        B.sphere(a.lerp(b, t), r, mat, subdiv=1, smooth=True)


def ring_bolts(B, c, n, radius, count, r=0.009, h=0.009, mat='Chrome', washer=False, phase=0.0):
    """Circular pattern of bolts around axis n at radius."""
    n = Vector(n).normalized(); c = Vector(c)
    a = Vector((0, 0, 1)) if abs(n.z) < 0.9 else Vector((1, 0, 0))
    u = (a - n * a.dot(n)).normalized(); v = n.cross(u)
    for k in range(count):
        ang = TAU * k / count + phase
        p = c + (u * math.cos(ang) + v * math.sin(ang)) * radius
        bolt(B, p, n, r, h, mat, washer)


def arc_bolts(B, cx, cz, radius, y, a0, a1, count, n_dir=(0, 1, 0), r=0.010, h=0.010, mat='Trim'):
    """Bolt row following an arc in the XZ plane (fender flare bead bolts)."""
    for k in range(count):
        ang = math.radians(a0 + (a1 - a0) * k / float(max(1, count - 1)))
        x = cx + math.cos(ang) * radius
        z = cz + math.sin(ang) * radius
        bolt(B, (x, y, z), n_dir, r, h, mat, washer=False)


def clamp(B, p, axis, r, w=0.03, mat='Trim', bolt_mat='Chrome', bolts=True):
    """Tube collar clamp with pinch bolt."""
    ax = Vector(axis).normalized(); p = Vector(p)
    B.cyl(p - ax * w * 0.5, p + ax * w * 0.5, r * 1.12, mat, segs=20, smooth=True)
    if bolts:
        a = Vector((0, 0, 1)) if abs(ax.z) < 0.9 else Vector((1, 0, 0))
        u = (a - ax * a.dot(ax)).normalized()
        bolt(B, p + u * (r * 1.02), u, r * 0.26, r * 0.32, bolt_mat, washer=False)


def led_pod(B, c, f, r, depth=0.10, cells=7, housing='Trim', bezel='Chrome', lens='Headlight'):
    """Round LED light pod: housing + chrome bezel + lens + 1+6 LED cells."""
    c = Vector(c); f = Vector(f).normalized()
    a = Vector((0, 0, 1)) if abs(f.z) < 0.9 else Vector((1, 0, 0))
    u = (a - f * a.dot(f)).normalized(); v = f.cross(u)
    B.cyl(c - f * depth, c, r, housing, r1=r * 0.92, segs=24, smooth=True)
    B.cyl(c - f * 0.012, c + f * 0.014, r * 1.09, bezel, segs=28, smooth=True)
    B.cyl(c + f * 0.002, c + f * 0.020, r * 0.90, lens, segs=28, smooth=True)
    pts = [(0.0, 0.0)]
    for k in range(cells - 1):
        ang = TAU * k / (cells - 1) + 0.3
        pts.append((math.cos(ang) * 0.56 * r, math.sin(ang) * 0.56 * r))
    for (du, dv) in pts:
        pc = c + f * 0.020 + u * du + v * dv
        B.cyl(pc - f * 0.004, pc + f * 0.007, r * 0.25, bezel, r1=r * 0.21, segs=16, smooth=True)
        B.cyl(pc + f * 0.005, pc + f * 0.012, r * 0.155, lens, segs=16, smooth=True)


def bar_between(B, a, b, width, thick, mat, bevel=0.006, up=(0, 0, 1), segs=2):
    """Bevelled flat bar between two points (straps, brackets, plates)."""
    a = Vector(a); b = Vector(b)
    d = b - a; L = d.length
    if L < 1e-5:
        return
    xd = d / L
    upd = Vector(up)
    if abs(xd.dot(upd)) > 0.95:
        upd = Vector((0, 1, 0))
    zd = (upd - xd * upd.dot(xd)).normalized()
    yd = zd.cross(xd)
    mid = (a + b) * 0.5
    M = Matrix(((xd.x, yd.x, zd.x, mid.x), (xd.y, yd.y, zd.y, mid.y), (xd.z, yd.z, zd.z, mid.z), (0, 0, 0, 1)))
    bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1.0)
    for vv in bm.verts:
        vv.co.x *= L; vv.co.y *= width; vv.co.z *= thick
    if bevel > 0:
        bb = min(bevel, min(width, thick) * 0.40)
        try:
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bb, segments=(segs + 1 if B.hd else segs), profile=0.5,
                            affect='EDGES', clamp_overlap=True)
        except Exception:
            pass
    B.add_bm(bm, mat, smooth=False, M=M)


def louver(B, center, size, count, rot=(0, 0, 0), slat_mat='Black', frame_mat='Trim', tilt=0.55, depth=0.022):
    """Recessed louver panel: frame plate + N tilted slats. Slats run along local Y."""
    cx, cy, cz = center
    sx, sy, sz = size
    M = Euler(rot, 'XYZ').to_matrix().to_4x4()
    c = Vector((cx, cy, cz))
    # frame: 4 thin border bars
    for dy in (-sy * 0.5, sy * 0.5):
        w = Vector((0, dy, 0))
        bar_between(B, c + M @ Vector((-sx * 0.5, dy, 0)), c + M @ Vector((sx * 0.5, dy, 0)), 0.026, depth, frame_mat, bevel=0.006)
    for dx in (-sx * 0.5, sx * 0.5):
        bar_between(B, c + M @ Vector((dx, -sy * 0.5, 0)), c + M @ Vector((dx, sy * 0.5, 0)), 0.024, depth, frame_mat, bevel=0.006, up=tuple(M @ Vector((1, 0, 0))))
    # slats
    for k in range(count):
        t = (k + 0.5) / count
        lx = -sx * 0.5 + sx * t
        R = Matrix.Rotation(tilt, 4, 'Y')
        MM = M @ Matrix.Translation((lx, 0, 0)) @ R
        bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1.0)
        for vv in bm.verts:
            vv.co.x *= sx / count * 0.62; vv.co.y *= sy * 0.94; vv.co.z *= 0.014
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=0.004, segments=2, profile=0.5, affect='EDGES', clamp_overlap=True)
        B.add_bm(bm, slat_mat, smooth=False, M=MM)


def mesh_grid(B, center, size, nx, ny, rot=(0, 0, 0), mat='Trim', bar=0.012):
    """Mesh screen: nx vertical + ny horizontal thin bars inside rect (local XY plane)."""
    c = Vector(center); M = Euler(rot, 'XYZ').to_matrix().to_4x4()
    sx, sy = size
    for k in range(nx):
        x = (-0.5 + (k + 0.5) / nx) * sx
        bar_between(B, c + M @ Vector((x, -sy * 0.5, 0)), c + M @ Vector((x, sy * 0.5, 0)), bar, bar, mat, bevel=0.003, up=tuple(M @ Vector((1, 0, 0))))
    for k in range(ny):
        y = (-0.5 + (k + 0.5) / ny) * sy
        bar_between(B, c + M @ Vector((-sx * 0.5, y, 0)), c + M @ Vector((sx * 0.5, y, 0)), bar, bar, mat, bevel=0.003)


# ============================================================================
#  Component builders
# ============================================================================
def coilover(B, top, bot, spring_mat='Accent', body_mat='Chrome', r=0.032, spring_r=0.07, turns=7, wire=0.013):
    top, bot = Vector(top), Vector(bot)
    axis = top - bot
    L = axis.length
    if L < 1e-4:
        return
    d = axis.normalized()
    a = Vector((0, 0, 1)) if abs(d.z) < 0.9 else Vector((1, 0, 0))
    n1 = (a - d * a.dot(d)).normalized()
    n2 = d.cross(n1).normalized()
    # shock body + shaft
    B.cyl(bot, bot + d * L * 0.52, r, body_mat, segs=14)
    B.cyl(bot + d * L * 0.52, top, r * 0.62, body_mat, segs=12)
    # spring seats / perches
    B.cyl(bot + d * (L * 0.13), bot + d * (L * 0.19), r * 1.85, body_mat, segs=16)
    B.cyl(bot + d * (L * 0.79), bot + d * (L * 0.85), r * 1.85, body_mat, segs=16)
    # top eyelet
    B.cyl(top - n2 * 0.055, top + n2 * 0.055, r * 1.35, body_mat, segs=16)
    B.cyl(top - n2 * 0.065, top + n2 * 0.065, r * 0.72, 'Trim', segs=12)
    # reservoir piggyback
    B.cyl(bot + d * (L * 0.10) + n1 * (r * 2.5), bot + d * (L * 0.50) + n1 * (r * 2.5), r * 0.62, 'Accent', segs=12)
    B.tube([bot + d * (L * 0.47), bot + d * (L * 0.47) + n1 * (r * 2.2)], r * 0.34, body_mat, sides=8)
    # spring coil
    pts = []
    n = turns * 10
    for i in range(n + 1):
        t = i / n
        h = L * (0.20 + 0.62 * t)
        ang = t * turns * TAU
        rr = spring_r * (1.0 if 0 < i < n else 0.74)
        pts.append(bot + d * h + (n1 * math.cos(ang) + n2 * math.sin(ang)) * rr)
    B.tube(pts, wire, spring_mat, sides=8, smooth=True, caps=True)
    # helper: bottom eyelet
    B.cyl(bot - n2 * 0.05, bot + n2 * 0.05, r * 1.25, body_mat, segs=14)


def spare_wheel(B, center, axis, r_out=0.40, r_in=0.235, width=0.25, mat_tire='Rubber', mat_rim='Rim', mat_hub='Chrome',
                hd=True):
    c = Vector(center)
    ax = Vector(axis).normalized()
    a = Vector((0, 0, 1)) if abs(ax.z) < 0.9 else Vector((1, 0, 0))
    u = (a - ax * a.dot(ax)).normalized()
    v = ax.cross(u).normalized()
    r_mid = (r_out + r_in) * 0.5
    r_tube = (r_out - r_in) * 0.5 * 1.02
    n_major, n_minor = (72, 20) if hd else (28, 12)
    verts = []
    for k in range(n_major):
        ang = TAU * k / n_major
        cdir = u * math.cos(ang) + v * math.sin(ang)
        for j in range(n_minor):
            b = TAU * j / n_minor
            rr = r_tube * math.cos(b)
            ww = width * 0.5 * math.sin(b)
            verts.append(tuple(c + cdir * (r_mid + rr * 0.92) + ax * (ww * 0.96)))
    faces = []
    for k in range(n_major):
        k2 = (k + 1) % n_major
        for j in range(n_minor):
            j2 = (j + 1) % n_minor
            faces.append((k * n_minor + j, k * n_minor + j2, k2 * n_minor + j2, k2 * n_minor + j))
    B.add_raw(verts, faces, mat_tire, smooth=True)
    # tread blocks around circumference
    nb = 36 if hd else 12
    for k in range(nb):
        ang = TAU * k / nb
        cdir = u * math.cos(ang) + v * math.sin(ang)
        tang = -u * math.sin(ang) + v * math.cos(ang)
        for sgn in (-1, 1):
            p = c + cdir * (r_out - 0.006) + ax * (sgn * width * 0.20) + tang * ((k % 2) * 0.012 - 0.006)
            M = Matrix(((tang.x, ax.x, cdir.x, p.x), (tang.y, ax.y, cdir.y, p.y), (tang.z, ax.z, cdir.z, p.z), (0, 0, 0, 1)))
            bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1.0)
            for vv in bm.verts:
                vv.co.x *= TAU * r_out / nb * 0.62; vv.co.y *= width * 0.26; vv.co.z *= 0.026
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=0.006, segments=2, profile=0.5, affect='EDGES', clamp_overlap=True)
            B.add_bm(bm, mat_tire, smooth=False, M=M)
    # rims both sides
    for s in (-1, 1):
        B.cyl(c + ax * (s * width * 0.02), c + ax * (s * width * 0.22), r_in * 1.03, 'Trim', segs=32)
        p0 = c + ax * (s * width * 0.16)
        p1 = c + ax * (s * width * 0.34)
        B.cyl(p0, p1, r_in * 0.80, mat_rim, r1=r_in * 0.68, segs=32)
        B.cyl(p1 - ax * (s * 0.02), p1 + ax * (s * 0.05), r_in * 0.40, mat_hub, r1=r_in * 0.32, segs=24)
        for k in range(6):
            ang = TAU * k / 6 + (0.2 if s > 0 else 0.0)
            cdir = u * math.cos(ang) + v * math.sin(ang)
            p0 = c + cdir * (r_in * 0.34) + ax * (s * width * 0.37)
            p1 = c + cdir * (r_in * 0.98) + ax * (s * width * 0.33)
            B.tube([p0, p1], 0.028, mat_rim, sides=8, smooth=True)
    # beadlock bolts
    ring_n = (ax * 1.0, u, v)
    for s in (-1, 1):
        yb = c + ax * (s * width * 0.385)
        for k in range(18):
            ang = TAU * k / 18
            p = yb + (u * math.cos(ang) + v * math.sin(ang)) * (r_in * 0.985)
            B.cyl(p - ax * s * 0.004, p + ax * s * 0.014, 0.011, mat_hub, segs=6, smooth=False)


def radial_box(B, theta, y, rad, size, mat, skew=0.0, bevel=0.012, tilt_x=0.0, tilt_z=0.0, segs=None):
    """Box centred at radius rad around the Y axis (wheel axis). Local X=cirumferential, Y=axial, Z=radial."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co.x *= size[0]
        v.co.y *= size[1]
        v.co.z *= size[2]
    if bevel > 0:
        b = min(bevel, min(size) * 0.38)
        sg = segs if segs is not None else (1 + (1 if B.hd else 0))
        try:
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=b, segments=sg, profile=0.5, affect='EDGES', clamp_overlap=True)
        except Exception:
            pass
    M = Matrix.Rotation(theta, 4, 'Y') @ Matrix.Translation((0, y, rad)) @ Matrix.Rotation(skew, 4, 'Z') @ Matrix.Rotation(tilt_x, 4, 'X')
    B.add_bm(bm, mat, smooth=False, M=M)


def build_wheel(name, R, W, Rr, lugs, lug_h, lug_w_frac, lug_len, spokes, spoke_w, dish_frac=0.29,
                skew=0.12, shoulder=True, pre_rot=0.0, bolt_count=16, rim_style='sport'):
    B = Builder(name, hd=True)
    Rc = R - lug_h * 0.86
    tprof = R - Rr
    # --- tire carcass (closed revolved profile) ---
    prof = [
        (Rr * 1.005, -W * 0.40), (Rr + 0.40 * tprof, -W * 0.492), (Rc - 0.075 * tprof, -W * 0.487),
        (Rc - 0.012 * tprof, -W * 0.438), (Rc, -W * 0.33), (Rc + 0.004, 0.0), (Rc, W * 0.33),
        (Rc - 0.012 * tprof, W * 0.438), (Rc - 0.075 * tprof, W * 0.487), (Rr + 0.40 * tprof, W * 0.492),
        (Rr * 1.005, W * 0.40), (Rr * 0.94, W * 0.30), (Rr * 0.94, -W * 0.30),
    ]
    B.lathe(prof, 'Rubber', axis='y', segs=64, smooth=True, closed=True)
    # --- tread lugs ---
    lw = W * lug_w_frac
    clen = TAU * Rc / lugs * lug_len
    for i in range(lugs):
        th = pre_rot + TAU * i / lugs
        # row A (left of centre)
        radial_box(B, th, -W * 0.165, Rc + lug_h * 0.42, (clen, lw, lug_h), 'Rubber', skew=skew, bevel=0.014)
        # row B staggered
        radial_box(B, th + TAU / lugs * 0.5, W * 0.165, Rc + lug_h * 0.42, (clen, lw, lug_h), 'Rubber', skew=-skew, bevel=0.014)
        if shoulder:
            radial_box(B, th + TAU / lugs * 0.25, -W * 0.405, Rc - lug_h * 0.25, (clen * 0.9, W * 0.19, lug_h * 1.45), 'Rubber',
                       skew=skew * 0.4, bevel=0.014)
            radial_box(B, th + TAU / lugs * 0.75, W * 0.405, Rc - lug_h * 0.25, (clen * 0.9, W * 0.19, lug_h * 1.45), 'Rubber',
                       skew=-skew * 0.4, bevel=0.014)
            # inner shoulder biting blocks (extra row, HD)
            radial_box(B, th + TAU / lugs * 0.10, -W * 0.455, Rc - lug_h * 0.62, (clen * 0.52, W * 0.10, lug_h * 0.95), 'Rubber',
                       skew=skew * 0.2, bevel=0.010)
            radial_box(B, th + TAU / lugs * 0.60, W * 0.455, Rc - lug_h * 0.62, (clen * 0.52, W * 0.10, lug_h * 0.95), 'Rubber',
                       skew=-skew * 0.2, bevel=0.010)
    # centre rib blocks for a chunky off-road crown
    for i in range(lugs // 2):
        th = pre_rot + TAU * i / (lugs // 2) + 0.05
        radial_box(B, th, 0.0, Rc + lug_h * 0.34, (clen * 1.1, W * 0.14, lug_h * 0.85), 'Rubber', skew=skew * 0.5, bevel=0.014)

    # --- rim barrel ---
    yb0, yb1 = W * 0.375, W * 0.365
    barrel = [(Rr * 0.955, -yb0), (Rr * 1.005, -yb0 + 0.012), (Rr * 1.005, -yb0 + 0.05), (Rr * 0.945, -yb0 + 0.075),
              (Rr * 0.945, yb1 - 0.075), (Rr * 1.005, yb1 - 0.05), (Rr * 1.005, yb1 - 0.012), (Rr * 0.955, yb1),
              (Rr * 0.90, yb1), (Rr * 0.90, -yb0)]
    B.lathe(barrel, 'Rim', axis='y', segs=56, smooth=True, closed=True)
    # inner barrel visible between spokes (dark recessed lip)
    B.lathe([(Rr * 0.955, -W * 0.05), (Rr * 0.955, W * 0.05), (Rr * 0.90, W * 0.05), (Rr * 0.90, -W * 0.05)],
            'Brake', axis='y', segs=48, smooth=True, closed=True)
    # brake disc (vented look) + hat
    B.cyl(P(0, -0.035, 0), P(0, 0.035, 0), Rr * 0.74, 'Brake', segs=48)
    B.lathe([(Rr * 0.74, -0.04), (Rr * 0.74, 0.04), (Rr * 0.70, 0.04), (Rr * 0.70, -0.04)], 'Brake', axis='y', segs=48, closed=True, smooth=True)
    B.cyl(P(0, -0.052, 0), P(0, 0.052, 0), Rr * 0.40, 'Chrome', segs=32)
    # drilled holes in the disc
    for s in (-1, 1):
        for k in range(22):
            ang = TAU * k / 22
            for rr in (Rr * 0.56, Rr * 0.64):
                bx, bz = math.cos(ang + (0.14 if rr > Rr * 0.6 else 0.0)) * rr, math.sin(ang + (0.14 if rr > Rr * 0.6 else 0.0)) * rr
                B.cyl(P(bx, s * 0.039, bz), P(bx, s * 0.042, bz), 0.010, 'Black', segs=8, smooth=False)
    # caliper (top-rear side) with pistons/bolts
    ca = math.radians(140)
    B.box(center=(math.cos(ca) * Rr * 0.62, 0.0, math.sin(ca) * Rr * 0.62), size=(Rr * 0.28, W * 0.16, Rr * 0.34),
          mat='Chrome', bevel=0.02, rot=(0, -ca, 0))
    for off in (-0.42, 0.42):
        bx = math.cos(ca) * Rr * 0.62 - math.sin(ca) * off * Rr * 0.28
        bz = math.sin(ca) * Rr * 0.62 + math.cos(ca) * off * Rr * 0.28
        B.cyl(P(bx, -W * 0.085, bz), P(bx, W * 0.085, bz), Rr * 0.048, 'Trim', segs=12, smooth=True)
    # --- spokes + hub (both sides) ---
    for s in (-1, 1):
        y_hub = s * W * 0.10
        y_face = s * W * dish_frac
        y_lip = s * W * 0.355
        for k in range(spokes):
            a = TAU * k / spokes + (0.0 if s > 0 else TAU / spokes * 0.5) + pre_rot
            r0 = 0.085
            r1 = Rr * 0.945
            p0 = Vector((math.cos(a) * r0, y_hub + s * W * 0.06, math.sin(a) * r0))
            p1 = Vector((math.cos(a) * r1, y_lip - s * W * 0.02, math.sin(a) * r1))
            mid = (p0 + p1) * 0.5
            length = (p1 - p0).length
            xdir = Vector((math.cos(a), 0, math.sin(a)))
            zdir = Vector((-math.sin(a), 0, math.cos(a)))
            ydir = Vector((0, 1, 0))
            M = Matrix(((xdir.x, ydir.x, zdir.x, mid.x), (xdir.y, ydir.y, zdir.y, mid.y), (xdir.z, ydir.z, zdir.z, mid.z), (0, 0, 0, 1)))
            bm = bmesh.new()
            bmesh.ops.create_cube(bm, size=1.0)
            for v in bm.verts:
                v.co.x *= length
                v.co.y *= W * 0.115
                v.co.z *= spoke_w * (1.25 if k % 2 == 0 and rim_style == 'split' else 1.0)
            try:
                bmesh.ops.bevel(bm, geom=list(bm.edges), offset=min(0.014, spoke_w * 0.3), segments=3, profile=0.5, affect='EDGES', clamp_overlap=True)
            except Exception:
                pass
            B.add_bm(bm, 'Rim', smooth=False, M=M)
            # spoke window edge bolts (machined look) on outer face
            pb = mid + Vector((0, s * W * 0.062, 0))
            bolt(B, pb + xdir * (length * 0.36), (0, s, 0), 0.010, 0.008, 'Chrome', washer=False)
        # outer accent ring / lip
        B.lathe([(Rr * 0.945, y_lip - 0.015), (Rr * 1.008, y_lip - 0.015), (Rr * 1.008, y_lip + 0.025), (Rr * 0.945, y_lip + 0.025)],
                'Rim', axis='y', segs=56, smooth=True, closed=True)
        # beadlock ring (HD bolts: hex + washer)
        bring_y = s * W * 0.383
        B.lathe([(Rr * 0.935, bring_y - 0.028), (Rr * 0.99, bring_y - 0.034), (Rr * 1.045, bring_y - 0.02),
                 (Rr * 1.05, bring_y + 0.012), (Rr * 0.985, bring_y + 0.028), (Rr * 0.93, bring_y + 0.022)],
                'Chrome', axis='y', segs=56, smooth=True, closed=True)
        for k in range(bolt_count):
            ba = TAU * k / bolt_count + pre_rot
            bx, bz = math.cos(ba) * Rr * 0.975, math.sin(ba) * Rr * 0.975
            bolt(B, P(bx, bring_y + s * 0.006, bz), (0, s, 0), 0.0155, 0.022, 'Chrome', washer=True)
        # hub + centre cap + lug nuts
        B.cyl(P(0, y_hub - s * W * 0.04, 0), P(0, y_face + s * W * 0.10, 0), 0.098, 'Chrome', r1=0.078, segs=28)
        B.cyl(P(0, y_face + s * W * 0.08, 0), P(0, y_face + s * W * 0.155, 0), 0.058, 'Chrome', r1=0.044, segs=24)
        for k in range(5):
            ba = TAU * k / 5 + 0.3
            bx, bz = math.cos(ba) * 0.088, math.sin(ba) * 0.088
            bolt(B, P(bx, y_face + s * W * 0.012, bz), (0, s, 0), 0.019, 0.042, 'Chrome', washer=True)
        ring_bolts(B, P(0, y_face + s * W * 0.155, 0), (0, s, 0), 0.030, 6, r=0.008, h=0.008, mat='Trim', washer=False)
    return B.finalize(weighted=False)


class PartProxy:
    """P16: routes Builder calls into named part builders so each vehicle is authored as separate,
    swappable parts (exported as SM_<Car>_<Slot>.fbx) while the combined mesh is still produced for
    the shared world-space box-UV PBR atlas bake + preview renders."""

    def __init__(self, name, hd=True):
        self.name = name
        self.hd = hd
        self.parts = []
        self.by_slot = {}
        self.cur = None

    def part(self, slot):
        if slot not in self.by_slot:
            b = Builder('%s_%s' % (self.name, slot), hd=self.hd)
            self.by_slot[slot] = b
            self.parts.append((slot, b))
        self.cur = self.by_slot[slot]
        return self.cur

    def __getattr__(self, item):
        return getattr(self.cur, item)

    def finalize(self, weighted=True):
        cb = Builder(self.name, hd=self.hd)
        for slot, b in self.parts:
            off = len(cb.verts)
            cb.verts.extend(b.verts)
            cb.faces.extend([tuple(off + i for i in f) for f in b.faces])
            cb.fmat.extend(b.fmat)
            cb.fsmooth.extend(b.fsmooth)
        return cb.finalize(weighted=weighted)

    def finalize_parts(self, weighted=True):
        out = []
        for slot, b in self.parts:
            if not b.faces:
                continue
            out.append((slot, b.finalize(weighted=weighted)))
        return out


# ============================================================================
#  DUNE REAPER - Baja Trophy Truck
# ============================================================================
def build_dune_reaper():
    B = PartProxy('SM_DuneReaper', hd=True)
    B.part('Chassis')
    FA, RA, TH, R = 1.55, -1.50, 0.92, 0.46

    # --- ladder frame & skid plates ---
    for s in (-1, 1):
        B.box(center=(-0.02, s * 0.44, -0.20), size=(4.25, 0.085, 0.12), mat='Trim', bevel=0.015)
        B.box(center=(0.0, s * 0.44, 0.02), size=(3.2, 0.06, 0.30), mat='Trim', bevel=0.01)
    for x in (-1.95, -1.0, -0.15, 0.75, 1.55, 2.05):
        B.box(center=(x, 0, -0.20), size=(0.09, 0.86, 0.09), mat='Trim', bevel=0.012)
    B.box(center=(1.32, 0, -0.305), size=(1.55, 1.02, 0.045), mat='Chrome', bevel=0.02, rot=(0, 0.10, 0))
    B.box(center=(-1.42, 0, -0.29), size=(1.15, 0.95, 0.045), mat='Trim', bevel=0.02)
    # skid plate vents + bolts
    for k in range(6):
        B.box(center=(0.80 + k * 0.17, 0, -0.322 - k * 0.017), size=(0.075, 0.55, 0.016), mat='Black', bevel=0.006, rot=(0, 0.10, 0))
    for s in (-1, 1):
        for k in range(5):
            bolt(B, (0.62 + k * 0.33, s * 0.46, -0.300 - (0.62 + k * 0.33 - 1.32) * 0.10), (0, 0, -1), 0.014, 0.012, 'Chrome')

    B.part('Body')
    # --- main bodywork: nose + hood + cab lower ---
    B.ring_loft_hd([
        (2.14, 0.58, 0.52, 0.115, 0.42, 0.05, 0.06),
        (1.98, 0.84, 0.78, 0.02, 0.55, 0.06, 0.08),
        (1.55, 0.94, 0.90, -0.03, 0.72, 0.06, 0.10),
        (1.00, 0.98, 0.93, -0.05, 0.85, 0.06, 0.10),
        (0.56, 0.99, 0.94, -0.05, 0.91, 0.06, 0.10),
        (0.30, 1.00, 0.96, -0.05, 0.93, 0.06, 0.10),
        (-0.92, 1.00, 0.96, -0.05, 0.95, 0.06, 0.10),
        (-1.06, 0.96, 0.92, -0.04, 0.92, 0.06, 0.10),
    ], 'Paint', ring_pts=56, sub=4)
    # dark lower sill / underbody strip + rivets
    for s in (-1, 1):
        B.box(center=(-0.15, s * 0.985, 0.05), size=(1.35, 0.06, 0.16), mat='Trim', bevel=0.02)
        B.box(center=(-0.15, s * 1.0, 0.78), size=(1.45, 0.02, 0.035), mat='Trim', bevel=0.006)
        rivets(B, (0.48, s * 0.995, 0.08), (-0.80, s * 0.995, 0.08), 11, (0, s, 0), r=0.009)

    # --- front fascia (P16: reworked - grille, round lamps and markers no longer intersect) ---
    B.part('FrontEnd')
    B.box(center=(2.128, 0, 0.232), size=(0.075, 0.74, 0.215), mat='Black', bevel=0.02, rot=(0, 0.05, 0))
    # HD grille: 6 horizontal slats + 7 vertical dividers + surround bolts
    for z in (0.150, 0.180, 0.210, 0.240, 0.270, 0.300):
        B.box(center=(2.170, 0, z), size=(0.024, 0.70, 0.020), mat='Chrome', bevel=0.007, rot=(0, 0.05, 0))
    for y in (-0.27, -0.18, -0.09, 0.0, 0.09, 0.18, 0.27):
        B.box(center=(2.172, y, 0.226), size=(0.02, 0.02, 0.175), mat='Trim', bevel=0.006, rot=(0, 0.05, 0))
    for y in (-0.35, 0.35):
        bolt(B, (2.176, y, 0.318), (1, 0, 0), 0.012, 0.010, 'Chrome')
        bolt(B, (2.176, y, 0.140), (1, 0, 0), 0.012, 0.010, 'Chrome')
    # round LED headlights in chrome bezels set into the fascia flanks (clear of the grille)
    for y in (-0.485, 0.485):
        B.cyl(P(2.055, y, 0.268), P(2.125, y, 0.268), 0.106, 'Trim', segs=28)
        B.cyl(P(2.085, y, 0.268), P(2.150, y, 0.268), 0.093, 'Chrome', segs=28)
        B.cyl(P(2.147, y, 0.268), P(2.174, y, 0.268), 0.077, 'Chrome', r1=0.058, segs=28)
        B.cyl(P(2.168, y, 0.268), P(2.200, y, 0.268), 0.069, 'Headlight', segs=28)
        ring_bolts(B, (2.151, y, 0.268), (1, 0, 0), 0.085, 8, r=0.0065, h=0.006, mat='Chrome', washer=False)
    # amber corner markers flush on the nose corners
    for s in (-1, 1):
        B.box(center=(2.10, s * 0.545, 0.278), size=(0.07, 0.06, 0.13), mat='Tail', bevel=0.012, rot=(0, 0, s * 0.32))
    B.part('Body')
    # hood scoop + intake mouth (HD shell)
    B.ring_loft_hd([
        (1.78, 0.20, 0.14, 0.515, 0.585, 0.03, 0.03),
        (1.52, 0.30, 0.24, 0.665, 0.80, 0.04, 0.045),
        (1.15, 0.34, 0.28, 0.745, 0.90, 0.04, 0.05),
        (0.78, 0.32, 0.26, 0.815, 0.955, 0.04, 0.05),
    ], 'Secondary', ring_pts=48, sub=4)
    B.box(center=(1.755, 0, 0.548), size=(0.05, 0.27, 0.065), mat='Black', bevel=0.012, rot=(0, 0.24, 0))
    B.box(center=(1.75, 0, 0.552), size=(0.06, 0.20, 0.015), mat='Chrome', bevel=0.004, rot=(0, 0.24, 0))
    for k in range(5):
        B.box(center=(1.752, -0.085 + k * 0.0425, 0.552), size=(0.024, 0.013, 0.055), mat='Trim', bevel=0.004, rot=(0, 0.24, 0))
    # scoop rivet rows + scoop side vents
    for s in (-1, 1):
        rivets(B, (1.74, s * 0.150, 0.60), (0.80, s * 0.262, 0.962), 10, (0, s * 0.8, 0.6), r=0.0085, mat='Trim')
        for k in range(4):
            B.box(center=(1.36 - k * 0.10, s * 0.292, 0.848 - k * 0.022), size=(0.055, 0.02, 0.075), mat='Black', bevel=0.006, rot=(0, 0.19, 0))
    # hood vents (louvered) + hood pins with lanyards
    for s in (-1, 1):
        louver(B, (1.07, s * 0.55, 0.852), (0.40, 0.33, 0.03), 7, rot=(0, 0.19, 0), tilt=0.55)
        for dx, dy in ((-0.165, -0.135), (0.165, -0.135), (-0.165, 0.135), (0.165, 0.135)):
            bolt(B, (1.07 + dx, s * 0.55 + dy, 0.852 - dx * 0.19 + 0.012), (0, 0, 1), 0.009, 0.008, 'Chrome')
        B.cyl(P(1.82, s * 0.64, 0.585), P(1.835, s * 0.64, 0.61), 0.026, 'Chrome', segs=14)
        B.tube([(1.822, s * 0.64, 0.60), (1.76, s * 0.60, 0.652), (1.70, s * 0.578, 0.675)], 0.006, 'Chrome', sides=8)
    # subtle hood ridge lines
    for s in (-1, 1):
        B.box(center=(1.30, s * 0.70, 0.70), size=(1.15, 0.035, 0.028), mat='Paint', bevel=0.012, rot=(0, 0.19, 0))

    # --- front fenders (HD flare + bead bolts + support struts) ---
    for s in (-1, 1):
        y0, y1 = (0.64, 1.17) if s > 0 else (-1.17, -0.64)
        B.arch(cx=FA, cz=0.0, r_in=0.545, r_out=0.56, y0=y0 * 0.86, y1=y1 * 0.93, a0=-12, a1=192, mat='Black', steps=22, taper=0.05)
        B.arch(cx=FA, cz=0.0, r_in=0.555, r_out=0.69, y0=y0, y1=y1, a0=-12, a1=192, mat='Paint', steps=26, taper=0.30)
        arc_bolts(B, FA, 0.0, 0.635, s * 1.095, -6, 186, 17, n_dir=(0, s, 0), r=0.011, h=0.010, mat='Trim')
        # fender side vent slats behind front wheel
        for k in range(4):
            B.box(center=(0.86 - k * 0.055, s * 1.00, 0.50), size=(0.042, 0.035, 0.235), mat='Black', bevel=0.01, rot=(0.35, 0, 0))
        # flare support struts
        for (sx, sz) in ((FA + 0.34, 0.50), (FA - 0.34, 0.50), (FA, 0.64)):
            B.tube([(sx, s * 0.93, sz), (sx + (0.0 if abs(sx - FA) < 0.1 else (-0.05 if sx > FA else 0.05)), s * 1.07, sz + 0.02)], 0.016, 'Trim', sides=8)
            bolt(B, (sx, s * 0.935, sz), (0, s, 0), 0.012, 0.010, 'Chrome')

    # --- rear fenders ---
    for s in (-1, 1):
        y0, y1 = (0.60, 1.22) if s > 0 else (-1.22, -0.60)
        B.arch(cx=RA, cz=0.0, r_in=0.585, r_out=0.60, y0=y0 * 0.86, y1=y1 * 0.93, a0=-4, a1=185, mat='Black', steps=22, taper=0.05)
        B.arch(cx=RA, cz=0.0, r_in=0.595, r_out=0.745, y0=y0, y1=y1, a0=-4, a1=185, mat='Paint', steps=26, taper=0.28)
        arc_bolts(B, RA, 0.0, 0.69, s * 1.15, 0, 180, 17, n_dir=(0, s, 0), r=0.011, h=0.010, mat='Trim')
        for (sx, sz) in ((RA + 0.36, 0.56), (RA - 0.36, 0.56), (RA, 0.70)):
            B.tube([(sx, s * 0.95, sz), (sx, s * 1.12, sz + 0.03)], 0.016, 'Trim', sides=8)

    B.part('Cabin')
    # --- greenhouse (glass block + painted structure) ---
    B.ring_loft_hd([
        (0.56, 0.90, 0.82, 0.90, 0.955, 0.03, 0.02),
        (0.10, 0.90, 0.70, 0.90, 1.47, 0.05, 0.09),
        (-0.80, 0.90, 0.71, 0.90, 1.50, 0.05, 0.09),
        (-1.02, 0.86, 0.73, 0.90, 1.40, 0.05, 0.08),
    ], 'Glass', ring_pts=48, sub=4)
    B.ring_loft_hd([
        (0.115, 0.70, 0.60, 1.455, 1.495, 0.03, 0.03),
        (0.06, 0.71, 0.64, 1.455, 1.535, 0.035, 0.035),
        (-0.80, 0.72, 0.65, 1.455, 1.54, 0.035, 0.035),
        (-0.86, 0.70, 0.62, 1.455, 1.50, 0.03, 0.03),
    ], 'Paint', ring_pts=48, sub=4)
    # A / B / C pillars & roof rails (with node gussets, clamps, rivets)
    for s in (-1, 1):
        B.tube([(0.545, s * 0.895, 0.915), (0.115, s * 0.705, 1.495)], 0.042, 'Paint', sides=10)
        B.tube([(0.56, s * 0.90, 0.93), (0.10, s * 0.69, 1.52)], 0.028, 'Trim', sides=8)
        B.tube([(0.10, s * 0.715, 1.485), (-0.82, s * 0.73, 1.52)], 0.038, 'Paint', sides=10)
        B.sphere((0.115, s * 0.705, 1.495), 0.058, 'Paint', subdiv=2)
        clamp(B, (0.34, s * 0.80, 1.205), (-0.43, s * -0.19, 0.58), 0.044, 0.045, 'Trim')
        clamp(B, (-0.36, s * 0.722, 1.50), (1, 0, 0.035), 0.04, 0.04, 'Trim')
        B.box(center=(-0.28, s * 0.855, 1.20), size=(0.11, 0.07, 0.56), mat='Paint', bevel=0.025, rot=(0, 0.0, -s * 0.06))
        B.tube([(-0.83, s * 0.725, 1.49), (-1.01, s * 0.865, 0.925)], 0.062, 'Paint', sides=10)
        B.box(center=(-0.93, s * 0.875, 1.22), size=(0.13, 0.07, 0.42), mat='Paint', bevel=0.03, rot=(0, -0.42, s * 0.05))
        B.box(center=(-0.2, s * 0.905, 0.925), size=(1.5, 0.045, 0.05), mat='Trim', bevel=0.015)
        # mirrors
        B.tube([(0.40, s * 0.93, 1.02), (0.44, s * 1.07, 1.03)], 0.022, 'Trim', sides=8)
        B.box(center=(0.46, s * 1.12, 1.05), size=(0.10, 0.16, 0.13), mat='Paint', bevel=0.035)
        B.box(center=(0.405, s * 1.12, 1.05), size=(0.015, 0.13, 0.10), mat='Chrome', bevel=0.006)
        bolt(B, (0.46, s * 1.06, 1.10), (0, 0, 1), 0.008, 0.007, 'Chrome')
    # windshield header bar + cowl + wipers
    B.tube([(0.10, -0.70, 1.475), (0.10, 0.70, 1.475)], 0.04, 'Paint', sides=10)
    B.box(center=(0.565, 0, 0.93), size=(0.09, 1.62, 0.045), mat='Trim', bevel=0.015)
    for y in (-0.42, -0.25, 0.12, 0.30):
        B.cyl(P(0.61, y - 0.10, 0.955), P(0.61, y, 0.955), 0.014, 'Trim', segs=10, smooth=False)
    for y in (-0.35, 0.2):
        B.tube([(0.575, y, 0.965), (0.36, y + 0.25, 1.16)], 0.012, 'Trim', sides=8)
        B.tube([(0.37, y + 0.23, 1.155), (0.33, y + 0.34, 1.235)], 0.008, 'Black', sides=8)

    B.part('Accessory')
    # --- roof light bar (HD LED pods) ---
    B.tube([(0.20, -0.66, 1.585), (0.20, 0.66, 1.585)], 0.032, 'Chrome', sides=10)
    for y in (-0.60, -0.40, -0.20, 0.0, 0.20, 0.40, 0.60):
        clamp(B, (0.20, y, 1.585), (0, 1, 0), 0.032, 0.028, 'Trim')
    for y in (-0.52, 0.52):
        B.tube([(0.20, y, 1.585), (0.24, y, 1.50)], 0.025, 'Trim', sides=8)
        bolt(B, (0.24, y, 1.50), (0, 0, 1), 0.012, 0.010, 'Chrome')
    for y in (-0.50, -0.30, -0.10, 0.10, 0.30, 0.50):
        B.box(center=(0.27, y, 1.61), size=(0.15, 0.16, 0.105), mat='Trim', bevel=0.03)
        led_pod(B, (0.345, y, 1.61), (1, 0, 0), 0.064, depth=0.055, cells=7)
        for dz in (-0.062, 0.062):
            bolt(B, (0.27, y, 1.61 + dz), (0, 0, 1 if dz > 0 else -1), 0.008, 0.007, 'Chrome')
    B.box(center=(0.27, 0, 1.662), size=(0.10, 1.18, 0.02), mat='Paint', bevel=0.01)

    # --- roof accessories ---
    B.box(center=(-0.26, 0, 1.555), size=(0.48, 0.52, 0.075), mat='Secondary', bevel=0.03)
    B.box(center=(-0.26, 0, 1.598), size=(0.40, 0.42, 0.012), mat='Trim', bevel=0.004)
    for s in (-1, 1):
        B.box(center=(-0.55, s * 0.50, 1.55), size=(0.22, 0.07, 0.04), mat='Trim', bevel=0.012)
        bolt(B, (-0.55, s * 0.50, 1.57), (0, 0, 1), 0.010, 0.009, 'Chrome')
    B.tube([(-0.68, 0.55, 1.52), (-0.80, 0.62, 2.25)], 0.011, 'Trim', sides=8, radii=[0.016, 0.007])
    B.tube([(-0.52, -0.60, 1.52), (-0.64, -0.68, 2.05)], 0.011, 'Trim', sides=8, radii=[0.015, 0.007])
    for s, xx, yy in ((1, -0.80, 0.62), (-1, -0.64, -0.68)):
        B.cyl(P(xx, yy, 1.50), P(xx, yy, 1.53), 0.022, 'Chrome', segs=14)
    for s in (-1, 1):
        B.sphere((-0.80, s * 0.62, 2.25), 0.011, 'Chrome', subdiv=1)
        B.sphere((-0.64, s * 0.68, 2.05), 0.011, 'Chrome', subdiv=1)

    B.part('Body')
    # --- doors: handles, hinges, grab bars, rock sliders (no graphics geometry) ---
    for s in (-1, 1):
        B.box(center=(-0.62, s * 1.005, 0.82), size=(0.16, 0.035, 0.045), mat='Chrome', bevel=0.015)
        B.box(center=(-0.62, s * 1.018, 0.82), size=(0.12, 0.02, 0.022), mat='Trim', bevel=0.006)
        for hx in (0.30, -0.74):
            B.box(center=(hx, s * 1.008, 0.80), size=(0.075, 0.03, 0.045), mat='Trim', bevel=0.012)
            bolt(B, (hx, s * 1.026, 0.80), (0, s, 0), 0.009, 0.009, 'Chrome')
            B.box(center=(hx, s * 1.008, 0.42), size=(0.075, 0.03, 0.045), mat='Trim', bevel=0.012)
            bolt(B, (hx, s * 1.026, 0.42), (0, s, 0), 0.009, 0.009, 'Chrome')
        B.tube([(-0.05, s * 1.0, 0.86), (-0.95, s * 1.0, 0.86)], 0.014, 'Trim', sides=8)
        clamp(B, (-0.05, s * 1.0, 0.86), (1, 0, 0), 0.016, 0.022, 'Trim')
        clamp(B, (-0.95, s * 1.0, 0.86), (1, 0, 0), 0.016, 0.022, 'Trim')
        B.part('Chassis')
        # rock slider side steps
        B.tube([(0.62, s * 1.02, -0.22), (-0.88, s * 1.02, -0.22)], 0.055, 'Cage', sides=10)
        for x in (0.35, -0.25, -0.80):
            B.tube([(x, s * 1.02, -0.22), (x, s * 0.90, -0.10)], 0.035, 'Cage', sides=8)
        for x in (0.5, 0.0, -0.5):
            clamp(B, (x, s * 1.02, -0.22), (1, 0, 0), 0.056, 0.03, 'Trim')
        for x in (0.5, 0.1, -0.3, -0.7):
            B.box(center=(x, s * 1.02, -0.166), size=(0.16, 0.11, 0.012), mat='Trim', bevel=0.005)
        for x in (0.27, 0.43, -0.23, -0.07, -0.63, -0.47):
            bolt(B, (x, s * 1.02, -0.16), (0, 0, 1), 0.010, 0.010, 'Chrome')

    B.part('Deck')
    # --- rear bed cage & cargo ---
    B.box(center=(-1.56, 0, 0.32), size=(1.06, 1.48, 0.06), mat='Trim', bevel=0.02)
    for y in (-0.25, 0.0, 0.25):
        B.box(center=(-1.56, y, 0.352), size=(0.98, 0.035, 0.016), mat='Trim', bevel=0.005)
    for s in (-1, 1):
        B.box(center=(-1.58, s * 0.90, 0.60), size=(1.04, 0.085, 0.50), mat='Paint', bevel=0.035, rot=(0, 0.03, 0))
        rivets(B, (-1.12, s * 0.945, 0.82), (-2.02, s * 0.945, 0.80), 9, (0, s, 0), r=0.009, mat='Chrome')
        B.tube([(-1.06, s * 0.915, 0.86), (-2.08, s * 0.93, 0.83)], 0.048, 'Paint', sides=10)
        # roll cage tubes
        B.tube([(-0.96, s * 0.80, 1.42), (-1.28, s * 0.84, 1.02), (-1.95, s * 0.88, 0.95)], 0.048, 'Cage', sides=10)
        B.tube([(-0.96, s * 0.86, 0.93), (-1.28, s * 0.86, 1.04)], 0.04, 'Cage', sides=10)
        B.tube([(-1.28, s * 0.86, 1.04), (-2.02, s * 0.90, 0.84)], 0.04, 'Cage', sides=10)
        B.tube([(-1.95, s * 0.88, 0.95), (-1.95, s * 0.90, 0.84)], 0.04, 'Cage', sides=10)
        B.tube([(-2.02, s * 0.83, 0.84), (-2.12, s * 0.82, 0.20)], 0.04, 'Cage', sides=10)
        # node gussets + tube clamps
        B.sphere((-1.28, s * 0.86, 1.035), 0.062, 'Cage', subdiv=2)
        B.sphere((-1.95, s * 0.89, 0.95), 0.058, 'Cage', subdiv=2)
        B.sphere((-0.96, s * 0.80, 1.42), 0.062, 'Cage', subdiv=2)
        clamp(B, (-1.62, s * 0.862, 0.986), (-0.7, s * 0.04, -0.19), 0.046, 0.045, 'Trim')
        clamp(B, (-2.07, s * 0.825, 0.52), (-0.1, 0.0, 1), 0.042, 0.04, 'Trim')
        clamp(B, (-1.12, s * 0.828, 1.165), (-0.43, 0, -1.24), 0.05, 0.045, 'Trim')
    # cage cross braces
    B.tube([(-1.28, -0.84, 1.03), (-1.28, 0.84, 1.03)], 0.042, 'Cage', sides=10)
    B.tube([(-1.95, -0.88, 0.95), (-1.95, 0.88, 0.95)], 0.042, 'Cage', sides=10)
    B.tube([(-1.28, -0.84, 1.03), (-1.95, 0.88, 0.95)], 0.034, 'Cage', sides=8)
    B.tube([(-1.28, 0.84, 1.03), (-1.95, -0.88, 0.95)], 0.034, 'Cage', sides=8)
    B.tube([(-0.96, 0.80, 1.42), (-0.96, -0.80, 1.42)], 0.042, 'Cage', sides=10)
    for y in (-0.42, 0.42):
        clamp(B, (-0.96, y, 1.42), (0, 1, 0), 0.043, 0.04, 'Trim')
        clamp(B, (-1.95, y, 0.95), (0, 1, 0), 0.043, 0.04, 'Trim')
        clamp(B, (-1.28, y, 1.03), (0, 1, 0), 0.043, 0.04, 'Trim')
    B.sphere((-1.28, 0, 1.03), 0.05, 'Cage', subdiv=2)
    # diagonal brace joints (small spheres)
    for (yc, yc2) in ((-0.84, 0.88), (0.84, -0.88)):
        m = Vector((-1.615, 0.0, 0.99))
        B.sphere(m, 0.042, 'Cage', subdiv=2)

    # fuel cell behind cab
    B.box(center=(-1.13, 0, 0.62), size=(0.24, 1.42, 0.52), mat='Chrome', bevel=0.05)
    for y in (-0.50, -0.17, 0.17, 0.50):
        B.box(center=(-1.13, y, 0.62), size=(0.265, 0.06, 0.56), mat='Trim', bevel=0.015)
        bolt(B, (-0.994, y, 0.78), (1, 0, 0), 0.011, 0.010, 'Chrome')
        bolt(B, (-0.994, y, 0.46), (1, 0, 0), 0.011, 0.010, 'Chrome')
    for y in (-0.3, 0.3):
        B.cyl(P(-1.13, y, 0.88), P(-1.13, y, 0.93), 0.055, 'Chrome', segs=18)
        B.cyl(P(-1.13, y, 0.93), P(-1.13, y, 0.945), 0.068, 'Trim', segs=18)
        B.box(center=(-1.13, y, 0.962), size=(0.10, 0.022, 0.018), mat='Chrome', bevel=0.005)

    # spare wheels in bed + HD ratchet straps
    for ys in (-0.40, 0.40):
        spare_wheel(B, (-1.47, ys, 0.66), (-0.98, 0.0, 0.18), r_out=0.41, r_in=0.235, width=0.28)
        # strap over spare: two bands + buckle + bolts
        bar_between(B, (-1.20, ys, 0.915), (-1.47, ys, 1.075), 0.09, 0.022, 'Secondary', bevel=0.006)
        bar_between(B, (-1.47, ys, 1.075), (-1.74, ys, 0.905), 0.09, 0.022, 'Secondary', bevel=0.006)
        B.box(center=(-1.47, ys, 1.082), size=(0.075, 0.085, 0.035), mat='Chrome', bevel=0.01)
        bolt(B, (-1.47, ys, 1.10), (0, 0, 1), 0.010, 0.009, 'Chrome')
        bar_between(B, (-1.31, ys, 0.945), (-1.31, ys + 0.52, 0.945), 0.06, 0.018, 'Secondary', bevel=0.005) if False else None

    B.part('Body')
    # tailgate
    B.box(center=(-2.105, 0, 0.57), size=(0.075, 1.72, 0.44), mat='Paint', bevel=0.035)
    for s in (-1, 1):
        B.box(center=(-2.15, s * 0.60, 0.68), size=(0.035, 0.38, 0.075), mat='Tail', bevel=0.02)
        B.box(center=(-2.15, s * 0.86, 0.62), size=(0.04, 0.07, 0.28), mat='Tail', bevel=0.02)
        B.cyl(P(-2.112, s * 0.55, 0.36), P(-2.145, s * 0.55, 0.36), 0.03, 'Chrome', segs=16)
    B.box(center=(-2.155, 0, 0.44), size=(0.035, 1.05, 0.18), mat='Secondary', bevel=0.02)
    B.box(center=(-2.186, 0, 0.615), size=(0.03, 0.28, 0.06), mat='Chrome', bevel=0.015)
    B.box(center=(-2.203, 0, 0.615), size=(0.012, 0.24, 0.035), mat='Trim', bevel=0.008)
    # tie-down loops on bed sides
    for s in (-1, 1):
        for x in (-1.14, -2.0):
            B.tube([(x, s * 0.86, 0.365), (x, s * 0.835, 0.405), (x, s * 0.845, 0.35)], 0.011, 'Trim', sides=8, closed=True)

    B.part('FrontEnd')
    # --- bumpers, bull bar, exhausts ---
    B.box(center=(2.235, 0, 0.09), size=(0.13, 1.66, 0.15), mat='Trim', bevel=0.035)
    # wide bull-bar hoop framing the fascia (P16: moved outboard, dropped the cross bar that cut through the grille)
    B.tube([(2.245, -0.68, 0.10), (2.215, -0.64, 0.54), (2.215, 0.64, 0.54), (2.245, 0.68, 0.10)], 0.036, 'Cage', sides=10)
    for y in (-0.64, 0.64):
        clamp(B, (2.215, y, 0.54), (0, 1, 0), 0.036, 0.04, 'Trim')
        clamp(B, (2.228, y * 1.027, 0.35), (0, 0, 1), 0.036, 0.04, 'Trim')
    for s in (-1, 1):
        B.box(center=(2.22, s * 0.72, 0.10), size=(0.09, 0.09, 0.18), mat='Chrome', bevel=0.025)
        # bumper fog lamps
        B.cyl(P(2.27, s * 0.26, 0.09), P(2.305, s * 0.26, 0.09), 0.052, 'Trim', segs=22)
        B.cyl(P(2.30, s * 0.26, 0.09), P(2.318, s * 0.26, 0.09), 0.040, 'Headlight', segs=22)
        B.tube([(2.16, s * 0.30, -0.06), (2.25, s * 0.30, -0.11), (2.27, s * 0.30, -0.02)], 0.028, 'Chrome', sides=10)
        bolt(B, (2.30, s * 0.72, 0.10), (1, 0, 0), 0.014, 0.012, 'Chrome')
        # shackles
        B.tube([(2.275, s * 0.52, 0.115), (2.325, s * 0.52, 0.085), (2.35, s * 0.52, 0.0), (2.31, s * 0.52, -0.045), (2.265, s * 0.52, -0.005)],
               0.016, 'Chrome', sides=10, closed=True)
        B.cyl(P(2.255, s * 0.52, 0.085), P(2.285, s * 0.52, 0.085), 0.022, 'Trim', segs=14)
    B.part('RearEnd')
    B.box(center=(-2.18, 0, 0.08), size=(0.13, 1.86, 0.17), mat='Trim', bevel=0.035)
    for s in (-1, 1):
        B.cyl(P(-2.17, s * 0.46, 0.02), P(-2.27, s * 0.46, 0.0), 0.062, 'Chrome', segs=16)
        B.cyl(P(-2.265, s * 0.46, 0.0), P(-2.275, s * 0.46, -0.002), 0.046, 'Black', segs=16)
        B.box(center=(-2.26, s * 0.72, 0.08), size=(0.08, 0.10, 0.16), mat='Chrome', bevel=0.02)
        bolt(B, (-2.302, s * 0.72, 0.08), (-1, 0, 0), 0.013, 0.011, 'Chrome')
    # rear step plate + tread + hitch receiver + tow ball
    B.box(center=(-2.245, 0, 0.172), size=(0.10, 0.62, 0.02), mat='Chrome', bevel=0.006)
    for k in range(8):
        B.box(center=(-2.245, -0.245 + k * 0.07, 0.186), size=(0.085, 0.022, 0.012), mat='Trim', bevel=0.004)
    B.box(center=(-2.26, 0, -0.03), size=(0.16, 0.09, 0.08), mat='Trim', bevel=0.015)
    B.tube([(-2.27, 0, -0.03), (-2.35, 0, -0.03)], 0.026, 'Chrome', sides=10)
    B.sphere((-2.38, 0, -0.02), 0.044, 'Chrome', subdiv=2)
    B.part('Chassis')
    # side exit exhausts behind cab + heat shield clamps
    for s in (-1, 1):
        B.tube([(0.30, s * 0.50, -0.22), (-0.84, s * 0.54, -0.22), (-1.00, s * 0.78, -0.12), (-1.10, s * 1.03, 0.0)],
               0.052, 'Chrome', sides=12)
        B.tube([(-0.78, s * 0.545, -0.16), (-0.90, s * 0.56, 0.02)], 0.036, 'Chrome', sides=10)
        for px in (0.08, -0.30, -0.68):
            clamp(B, (px, s * 0.512 + (px + 0.3) * s * 0.008, -0.22), (1, 0, 0), 0.053, 0.032, 'Trim')
        B.cyl(P(-1.10, s * 1.035, 0.005), P(-1.115, s * 1.055, 0.012), 0.044, 'Black', segs=16)

    B.part('Suspension')
    # --- suspension & drivetrain (HD: rod ends, twin shocks, brake lines) ---
    for (ax, front) in ((FA, True), (RA, False)):
        for s in (-1, 1):
            hub = P(ax, s * 0.80, -0.02)
            # lower & upper A-arms
            B.tube([P(ax + 0.30, s * 0.40, -0.24), hub + P(0, 0, -0.08), P(ax - 0.30, s * 0.40, -0.24)], 0.038, 'Trim', sides=10)
            B.tube([P(ax + 0.22, s * 0.44, 0.10), hub + P(0, 0, 0.13), P(ax - 0.22, s * 0.44, 0.10)], 0.030, 'Trim', sides=10)
            for pz in (-0.24, 0.10):
                for dx in (0.30 if pz < 0 else 0.22, -(0.30 if pz < 0 else 0.22)):
                    B.sphere((ax + dx, s * 0.415, pz), 0.044, 'Chrome', subdiv=1)
                B.sphere((ax, s * 0.76, pz * 0.42 - 0.02), 0.040, 'Chrome', subdiv=1)
            # hub carrier + bolts
            B.box(center=(ax, s * 0.79, -0.02), size=(0.11, 0.10, 0.30), mat='Accent', bevel=0.03)
            bolt(B, (ax + 0.056, s * 0.79, 0.08), (1, 0, 0), 0.011, 0.010, 'Chrome')
            bolt(B, (ax + 0.056, s * 0.79, -0.10), (1, 0, 0), 0.011, 0.010, 'Chrome')
            bolt(B, (ax - 0.056, s * 0.79, 0.08), (-1, 0, 0), 0.011, 0.010, 'Chrome')
            bolt(B, (ax - 0.056, s * 0.79, -0.10), (-1, 0, 0), 0.011, 0.010, 'Chrome')
            # steering/suspension tie rod + rod ends
            B.tube([P(ax - 0.26, s * 0.36, -0.16), P(ax, s * 0.76, -0.06)], 0.022, 'Chrome', sides=10)
            B.sphere((ax - 0.26, s * 0.36, -0.16), 0.032, 'Chrome', subdiv=1)
            # main coilover + bypass shock
            coilover(B, P(ax + (0.22 if front else -0.20), s * 0.52, 0.50), P(ax, s * 0.77, -0.15), 'Accent', 'Chrome',
                     r=0.036, spring_r=0.072, turns=8, wire=0.014)
            coilover(B, P(ax + (0.31 if front else -0.29), s * 0.54, 0.45), P(ax + 0.03, s * 0.78, -0.12), 'Secondary', 'Chrome',
                     r=0.024, spring_r=0.046, turns=8, wire=0.010)
            # limit strap
            B.tube([P(ax + 0.05, s * 0.50, 0.24), P(ax + 0.10, s * 0.76, -0.20)], 0.014, 'Secondary', sides=8)
            # brake line along the lower arm
            B.tube([P(ax - 0.12, s * 0.50, -0.04), P(ax - 0.04, s * 0.62, -0.11), P(ax + 0.03, s * 0.74, -0.15)], 0.008, 'Chrome', sides=8)
    B.part('Chassis')
    # axles / half shafts / diffs
    B.tube([P(RA, -0.76, -0.04), P(RA + 0.02, 0.0, -0.08), P(RA, 0.76, -0.04)], 0.05, 'Trim', sides=10)
    B.sphere(P(RA + 0.02, 0, -0.08), 0.155, 'Accent', subdiv=3, scale=(1.0, 1.1, 0.9))
    ring_bolts(B, (RA + 0.175, 0, -0.08), (1, 0, 0), 0.068, 12, r=0.010, h=0.009, mat='Chrome', phase=0.26)
    for s in (-1, 1):
        B.tube([P(RA + 0.02, s * 0.14, -0.08), P(RA, s * 0.76, -0.04)], 0.034, 'Chrome', sides=10)
        B.tube([P(0.30, s * 0.22, -0.20), P(FA - 0.05, s * 0.76, -0.05)], 0.028, 'Trim', sides=10)
    # front diff + steering rack
    B.sphere(P(1.22, 0, -0.20), 0.11, 'Accent', subdiv=3, scale=(1.0, 1.2, 0.85))
    ring_bolts(B, (1.332, 0, -0.20), (1, 0, 0), 0.052, 10, r=0.009, h=0.008, mat='Chrome', phase=0.1)
    B.box(center=(FA - 0.16, 0, -0.18), size=(0.10, 0.86, 0.06), mat='Chrome', bevel=0.015)
    # prop shafts with U-joints
    B.tube([P(0.30, 0, -0.18), P(1.08, 0, -0.20)], 0.040, 'Trim', sides=12)
    for ux in (0.34, 1.04):
        B.box(center=(ux, 0, -0.19), size=(0.07, 0.105, 0.105), mat='Chrome', bevel=0.018)
        bolt(B, (ux, 0.055, -0.19), (0, 1, 0), 0.011, 0.009, 'Trim')
        bolt(B, (ux, -0.055, -0.19), (0, -1, 0), 0.011, 0.009, 'Trim')
    B.tube([P(-0.95, 0, -0.16), P(RA + 0.16, 0, -0.09)], 0.040, 'Trim', sides=12)
    for ux in (-0.93, RA + 0.15):
        B.box(center=(ux, 0, -0.13), size=(0.07, 0.105, 0.105), mat='Chrome', bevel=0.018)
        bolt(B, (ux, 0.055, -0.13), (0, 1, 0), 0.011, 0.009, 'Trim')
        bolt(B, (ux, -0.055, -0.13), (0, -1, 0), 0.011, 0.009, 'Trim')
    # chassis rail bolts along the frame
    for s in (-1, 1):
        for k in range(9):
            bolt(B, (-1.9 + k * 0.48, s * 0.44, -0.14), (0, 0, 1), 0.012, 0.010, 'Chrome')

    return B


# ============================================================================
#  RIDGE BREAKER - Rally Raid 4x4
# ============================================================================
def build_ridge_breaker():
    B = PartProxy('SM_RidgeBreaker', hd=True)
    B.part('Chassis')
    FA, RA, TH, R = 1.62, -1.58, 0.98, 0.50

    # --- chassis rails & skid plates ---
    for s in (-1, 1):
        B.box(center=(0.0, s * 0.46, -0.24), size=(4.45, 0.09, 0.13), mat='Trim', bevel=0.015)
    for x in (-2.05, -1.1, -0.1, 0.9, 1.7, 2.1):
        B.box(center=(x, 0, -0.24), size=(0.09, 0.90, 0.09), mat='Trim', bevel=0.012)
    B.box(center=(1.32, 0, -0.37), size=(1.65, 1.12, 0.05), mat='Chrome', bevel=0.025, rot=(0, 0.12, 0))
    B.box(center=(-1.50, 0, -0.35), size=(1.1, 1.05, 0.05), mat='Chrome', bevel=0.02, rot=(0, -0.10, 0))
    for k in range(6):
        B.box(center=(0.78 + k * 0.18, 0, -0.392 - k * 0.020), size=(0.08, 0.60, 0.016), mat='Black', bevel=0.006, rot=(0, 0.12, 0))
    for s in (-1, 1):
        for k in range(5):
            bolt(B, (0.60 + k * 0.35, s * 0.50, -0.370 - (0.60 + k * 0.35 - 1.32) * 0.12), (0, 0, -1), 0.014, 0.012, 'Chrome')
        for k in range(9):
            bolt(B, (-1.9 + k * 0.48, s * 0.46, -0.175), (0, 0, 1), 0.012, 0.010, 'Chrome')

    B.part('Body')
    # --- main body shell: boxy rally-raid wagon ---
    B.ring_loft_hd([
        (2.24, 0.80, 0.72, 0.02, 0.62, 0.07, 0.08),
        (2.16, 0.95, 0.88, -0.06, 0.80, 0.07, 0.10),
        (1.90, 1.00, 0.94, -0.10, 0.98, 0.07, 0.12),
        (1.15, 1.02, 0.96, -0.12, 1.05, 0.07, 0.12),
        (0.72, 1.03, 0.98, -0.12, 1.08, 0.07, 0.12),
        (0.20, 1.04, 1.00, -0.12, 1.10, 0.07, 0.12),
        (-0.86, 1.05, 1.00, -0.12, 1.12, 0.07, 0.12),
        (-1.86, 1.03, 0.97, -0.12, 1.10, 0.07, 0.12),
        (-2.16, 0.96, 0.90, -0.08, 1.02, 0.07, 0.12),
        (-2.26, 0.84, 0.78, 0.02, 0.94, 0.06, 0.10),
    ], 'Paint', ring_pts=56, sub=4)

    B.part('Cabin')
    # greenhouse glass block + roof panel
    B.ring_loft_hd([
        (0.74, 0.96, 0.90, 1.06, 1.115, 0.04, 0.03),
        (0.42, 0.96, 0.82, 1.06, 1.76, 0.05, 0.10),
        (-1.72, 0.96, 0.82, 1.06, 1.78, 0.05, 0.10),
        (-2.09, 0.93, 0.84, 1.06, 1.70, 0.05, 0.09),
    ], 'Glass', ring_pts=48, sub=4)
    B.ring_loft_hd([
        (0.44, 0.83, 0.72, 1.75, 1.80, 0.03, 0.035),
        (0.37, 0.84, 0.78, 1.75, 1.845, 0.035, 0.04),
        (-1.68, 0.84, 0.79, 1.75, 1.855, 0.035, 0.04),
        (-1.76, 0.82, 0.76, 1.75, 1.80, 0.03, 0.035),
        (-2.02, 0.82, 0.78, 1.62, 1.69, 0.03, 0.03),
    ], 'Paint', ring_pts=48, sub=4)

    # pillars / roof rails / side trim
    for s in (-1, 1):
        B.tube([(0.73, s * 0.965, 1.085), (0.42, s * 0.825, 1.79)], 0.05, 'Paint', sides=10)
        B.tube([(0.43, s * 0.835, 1.79), (-1.72, s * 0.835, 1.805)], 0.045, 'Paint', sides=10)
        B.sphere((0.42, s * 0.825, 1.79), 0.062, 'Paint', subdiv=2)
        B.sphere((-1.72, s * 0.835, 1.80), 0.058, 'Paint', subdiv=2)
        clamp(B, (0.575, s * 0.895, 1.44), (-0.31, s * -0.14, 0.70), 0.052, 0.05, 'Trim')
        clamp(B, (-0.65, s * 0.835, 1.795), (1, 0, 0), 0.048, 0.045, 'Trim')
        B.box(center=(-0.22, s * 0.955, 1.42), size=(0.12, 0.075, 0.66), mat='Paint', bevel=0.03)
        B.box(center=(-0.94, s * 0.955, 1.42), size=(0.12, 0.075, 0.66), mat='Paint', bevel=0.03)
        B.box(center=(-1.68, s * 0.955, 1.42), size=(0.14, 0.08, 0.66), mat='Paint', bevel=0.035)
        B.tube([(-1.72, s * 0.84, 1.80), (-2.08, s * 0.89, 1.67)], 0.05, 'Paint', sides=10)
        B.box(center=(-0.65, s * 1.005, 1.085), size=(2.55, 0.045, 0.055), mat='Trim', bevel=0.015)
        # window trim / rain gutter rivets
        rivets(B, (0.30, s * 0.845, 1.75), (-1.66, s * 0.845, 1.765), 16, (0, 0, 1), r=0.008, mat='Chrome')
        # door seams (physical shut lines)
        for x in (0.10, -0.60, -1.28):
            B.box(center=(x, s * 1.04, 0.48), size=(0.022, 0.012, 0.98), mat='Trim')
        # door handles
        for x in (-0.38, -1.06):
            B.box(center=(x, s * 1.05, 0.95), size=(0.16, 0.035, 0.05), mat='Chrome', bevel=0.015)
            B.box(center=(x, s * 1.066, 0.95), size=(0.12, 0.02, 0.026), mat='Trim', bevel=0.006)
            for dx in (-0.09, 0.09):
                B.box(center=(x + dx, s * 1.042, 0.95), size=(0.03, 0.02, 0.035), mat='Trim', bevel=0.008)
        # hinges on doors
        for hx in (0.06, -0.64, -1.32):
            for hz in (0.56, 0.92):
                B.box(center=(hx, s * 1.046, hz), size=(0.06, 0.026, 0.04), mat='Trim', bevel=0.01)
                bolt(B, (hx, s * 1.06, hz), (0, s, 0), 0.008, 0.008, 'Chrome')
        # mirrors
        B.tube([(0.56, s * 0.98, 1.20), (0.60, s * 1.14, 1.22)], 0.024, 'Trim', sides=8)
        B.box(center=(0.62, s * 1.20, 1.24), size=(0.11, 0.18, 0.15), mat='Secondary', bevel=0.035)
        B.box(center=(0.56, s * 1.20, 1.24), size=(0.015, 0.15, 0.115), mat='Chrome', bevel=0.006)
        bolt(B, (0.62, s * 1.20, 1.32), (0, 0, 1), 0.008, 0.007, 'Chrome')
        B.part('Chassis')
        # rock slider / side step
        B.tube([(0.85, s * 1.06, -0.24), (-1.05, s * 1.06, -0.24)], 0.06, 'Cage', sides=10)
        B.box(center=(-0.10, s * 1.075, -0.20), size=(1.75, 0.20, 0.035), mat='Trim', bevel=0.012)
        for x in (0.65, 0.1, -0.45, -0.92):
            B.tube([(x, s * 1.04, -0.18), (x, s * 0.88, -0.12)], 0.036, 'Cage', sides=8)
        for x in (0.72, 0.18, -0.38, -0.85):
            clamp(B, (x, s * 1.06, -0.24), (1, 0, 0), 0.061, 0.035, 'Trim')
        for x in (-0.9, -0.5, -0.1, 0.3, 0.7):
            B.box(center=(x, s * 1.075, -0.178), size=(0.20, 0.14, 0.012), mat='Trim', bevel=0.005)
        for x in (-0.8, -0.6, -0.4, -0.2, 0.0, 0.2, 0.4, 0.6):
            bolt(B, (x, s * 1.075, -0.171), (0, 0, 1), 0.008, 0.007, 'Chrome')

    B.part('Body')
    # --- front fenders ---
    for s in (-1, 1):
        y0, y1 = (0.64, 1.20) if s > 0 else (-1.20, -0.64)
        B.arch(cx=FA, cz=0.0, r_in=0.585, r_out=0.60, y0=y0 * 0.88, y1=y1 * 0.94, a0=-14, a1=194, mat='Black', steps=22, taper=0.04)
        B.arch(cx=FA, cz=0.0, r_in=0.595, r_out=0.75, y0=y0, y1=y1, a0=-14, a1=194, mat='Paint', steps=26, taper=0.26)
        arc_bolts(B, FA, 0.0, 0.695, s * 1.115, -8, 188, 18, n_dir=(0, s, 0), r=0.011, h=0.010, mat='Trim')
        # fender vent grille behind front arch (louvered)
        B.box(center=(0.84, s * 1.03, 0.58), size=(0.30, 0.04, 0.32), mat='Trim', bevel=0.025)
        louver(B, (0.84, s * 1.058, 0.58), (0.26, 0.24, 0.02), 6, rot=(0, math.pi / 2, 0), tilt=0.5) if False else None
        for k in range(6):
            B.box(center=(0.84, s * 1.060, 0.455 + k * 0.05), size=(0.235, 0.014, 0.028), mat='Chrome', bevel=0.007, rot=(0.35, 0, 0))
        for dx, dz in ((-0.135, -0.145), (0.135, -0.145), (-0.135, 0.145), (0.135, 0.145)):
            bolt(B, (0.84 + dx, s * 1.052, 0.58 + dz), (0, s, 0), 0.009, 0.008, 'Chrome')

    # --- rear fenders + mud flaps ---
    for s in (-1, 1):
        y0, y1 = (0.62, 1.26) if s > 0 else (-1.26, -0.62)
        B.arch(cx=RA, cz=0.0, r_in=0.635, r_out=0.65, y0=y0 * 0.88, y1=y1 * 0.94, a0=-10, a1=190, mat='Black', steps=22, taper=0.04)
        B.arch(cx=RA, cz=0.0, r_in=0.645, r_out=0.805, y0=y0, y1=y1, a0=-10, a1=190, mat='Paint', steps=26, taper=0.25)
        arc_bolts(B, RA, 0.0, 0.75, s * 1.17, -4, 184, 18, n_dir=(0, s, 0), r=0.011, h=0.010, mat='Trim')
        for (sx, sz) in ((RA + 0.38, 0.62), (RA - 0.38, 0.62), (RA, 0.76)):
            B.tube([(sx, s * 0.98, sz), (sx, s * 1.16, sz + 0.03)], 0.018, 'Trim', sides=8)
        # mud flaps with bracket + bolts
        B.box(center=(RA - 0.72, s * 1.05, -0.16), size=(0.035, 0.34, 0.42), mat='Rubber', bevel=0.015)
        B.box(center=(RA - 0.70, s * 1.05, 0.065), size=(0.03, 0.34, 0.035), mat='Trim', bevel=0.008)
        for dy in (-0.12, -0.04, 0.04, 0.12):
            bolt(B, (RA - 0.722, s * 1.05 + dy, 0.065), (-1, 0, 0), 0.010, 0.009, 'Chrome')
        for dy in (-0.13, 0.13):
            bolt(B, (RA - 0.74, s * 1.05 + dy, -0.02), (-1, 0, 0), 0.009, 0.008, 'Trim')

    B.part('FrontEnd')
    # --- front end: grille, headlights, bumper, winch, bull bar (P16: layered clear of each other) ---
    B.box(center=(2.17, 0, 0.44), size=(0.08, 1.10, 0.40), mat='Black', bevel=0.03, rot=(0, 0.05, 0))
    for k in range(6):
        B.box(center=(2.215, 0, 0.285 + k * 0.062), size=(0.035, 1.02, 0.032), mat='Chrome', bevel=0.012, rot=(0, 0.05, 0))
    for y in (-0.42, -0.21, 0.0, 0.21, 0.42):
        B.box(center=(2.22, y, 0.44), size=(0.028, 0.024, 0.33), mat='Trim', bevel=0.008, rot=(0, 0.05, 0))
    for y in (-0.52, 0.52):
        bolt(B, (2.222, y, 0.615), (1, 0, 0), 0.012, 0.010, 'Chrome')
        bolt(B, (2.222, y, 0.265), (1, 0, 0), 0.012, 0.010, 'Chrome')
    # round headlights in squared bezels with guard mesh
    for s in (-1, 1):
        B.box(center=(2.175, s * 0.72, 0.50), size=(0.09, 0.30, 0.24), mat='Secondary', bevel=0.035)
        B.cyl(P(2.20, s * 0.72, 0.50), P(2.245, s * 0.72, 0.50), 0.088, 'Chrome', segs=28)
        B.cyl(P(2.242, s * 0.72, 0.50), P(2.262, s * 0.72, 0.50), 0.075, 'Chrome', r1=0.056, segs=28)
        B.cyl(P(2.260, s * 0.72, 0.50), P(2.275, s * 0.72, 0.50), 0.068, 'Headlight', segs=28)
        ring_bolts(B, (2.247, s * 0.72, 0.50), (1, 0, 0), 0.080, 8, r=0.0065, h=0.006, mat='Chrome', washer=False)
        for gz in (-0.045, 0.045):
            B.tube([(2.288, s * 0.72 - 0.085, 0.50 + gz), (2.288, s * 0.72 + 0.085, 0.50 + gz)], 0.008, 'Trim', sides=8)
        for gy in (-0.05, 0.05):
            B.tube([(2.288, s * 0.72 + gy, 0.50 - 0.088), (2.288, s * 0.72 + gy, 0.50 + 0.088)], 0.008, 'Trim', sides=8)
        B.box(center=(2.215, s * 0.70, 0.245), size=(0.07, 0.22, 0.055), mat='Tail', bevel=0.018)
        B.box(center=(2.09, s * 0.945, 0.47), size=(0.06, 0.07, 0.18), mat='Tail', bevel=0.018, rot=(0, 0, s * 0.15))
    # heavy front bumper beam sitting below the grille line
    B.box(center=(2.35, 0, 0.215), size=(0.18, 1.86, 0.19), mat='Trim', bevel=0.05)
    B.box(center=(2.355, 0, 0.085), size=(0.24, 1.30, 0.06), mat='Chrome', bevel=0.02)
    # winch cradle on top of the bumper beam, drum clear of the grille
    B.box(center=(2.345, 0, 0.325), size=(0.20, 0.58, 0.03), mat='Chrome', bevel=0.012)
    B.cyl(P(2.335, -0.22, 0.42), P(2.335, 0.22, 0.42), 0.085, 'Chrome', segs=22)
    for k in range(9):
        yy = -0.19 + k * 0.0475
        B.cyl(P(2.335, yy - 0.015, 0.42), P(2.335, yy + 0.015, 0.42), 0.094, 'Trim', segs=24)
    for y in (-0.24, 0.24):
        B.box(center=(2.335, y, 0.42), size=(0.22, 0.05, 0.24), mat='Secondary', bevel=0.025)
        for dz in (-0.085, 0.085):
            bolt(B, (2.335, y + (0.026 if y > 0 else -0.026), 0.42 + dz), (0, 1 if y > 0 else -1, 0), 0.012, 0.010, 'Chrome')
    # fairlead rollers + frame at the front edge of the cradle
    B.box(center=(2.432, 0, 0.42), size=(0.03, 0.16, 0.03), mat='Trim', bevel=0.008)
    B.box(center=(2.432, 0, 0.52), size=(0.03, 0.16, 0.03), mat='Trim', bevel=0.008)
    B.box(center=(2.432, 0, 0.32), size=(0.03, 0.16, 0.03), mat='Trim', bevel=0.008)
    for gy in (-0.062, 0.062):
        B.cyl(P(2.438, gy, 0.32), P(2.438, gy, 0.52), 0.022, 'Chrome', segs=16)
    for gz in (0.325, 0.515):
        B.cyl(P(2.438, -0.075, gz), P(2.438, 0.075, gz), 0.022, 'Chrome', segs=16)
    B.tube([(2.395, 0, 0.42), (2.455, 0, 0.42), (2.475, 0, 0.36), (2.47, 0.01, 0.31), (2.44, 0.02, 0.30), (2.43, 0.02, 0.335)],
           0.011, 'Chrome', sides=10)
    for dy in (-0.075, 0.075):
        for dz in (-0.10, 0.10):
            bolt(B, (2.432, dy, 0.42 + dz), (1, 0, 0), 0.010, 0.009, 'Chrome')
    # bull bar hoop ahead of the winch, braced back onto the bumper beam
    B.tube([(2.40, -0.66, 0.20), (2.50, -0.62, 0.86), (2.50, 0.62, 0.86), (2.40, 0.66, 0.20)], 0.045, 'Cage', sides=10)
    for y in (-0.62, 0.62):
        B.sphere((2.50, y, 0.86), 0.052, 'Cage', subdiv=2)
        clamp(B, (2.50, y, 0.86), (0, 1, 0), 0.045, 0.045, 'Trim')
        B.tube([(2.49, y * 0.99, 0.56), (2.41, y * 1.02, 0.32)], 0.032, 'Cage', sides=8)
    for s in (-1, 1):
        B.box(center=(2.425, s * 0.80, 0.245), size=(0.045, 0.14, 0.065), mat='Tail', bevel=0.018)
        B.tube([(2.39, s * 0.42, 0.06), (2.47, s * 0.42, -0.02), (2.49, s * 0.42, 0.10)], 0.03, 'Chrome', sides=10)
        # D-ring shackles on bumper
        B.tube([(2.445, s * 0.86, 0.26), (2.50, s * 0.86, 0.22), (2.52, s * 0.86, 0.14), (2.48, s * 0.86, 0.09), (2.43, s * 0.86, 0.13)],
               0.018, 'Chrome', sides=10, closed=True)
        for dz in (-0.07, 0.07):
            bolt(B, (2.44, s * 0.86, 0.22 + dz), (1, 0, 0), 0.014, 0.012, 'Chrome')

    B.part('Body')
    # --- hood details ---
    B.ring_loft_hd([
        (1.86, 0.46, 0.36, 0.985, 1.04, 0.03, 0.04),
        (1.60, 0.56, 0.46, 1.02, 1.12, 0.04, 0.045),
        (1.10, 0.58, 0.48, 1.055, 1.155, 0.04, 0.045),
        (0.82, 0.54, 0.44, 1.075, 1.14, 0.04, 0.04),
    ], 'Paint', ring_pts=48, sub=4)
    # hood scoop intake mesh
    for k in range(5):
        B.box(center=(1.845, -0.075 + k * 0.0375, 1.038), size=(0.02, 0.012, 0.045), mat='Trim', bevel=0.004, rot=(0, 0.21, 0))
    # hood vents (louvered)
    for s in (-1, 1):
        louver(B, (1.35, s * 0.68, 1.095), (0.46, 0.21, 0.03), 8, rot=(s * 0.12, 0.05, 0), tilt=0.55)
        for dx, dy in ((-0.19, -0.085), (0.19, -0.085), (-0.19, 0.085), (0.19, 0.085)):
            bolt(B, (1.35 + dx, s * 0.68 + dy, 1.108 + dx * 0.05), (0, 0, 1), 0.008, 0.007, 'Chrome')
        # hood latches (over-centre catches)
        B.box(center=(1.80, s * 0.74, 0.995), size=(0.09, 0.05, 0.03), mat='Trim', bevel=0.01)
        B.tube([(1.80, s * 0.74, 1.005), (1.82, s * 0.74, 1.035), (1.85, s * 0.74, 1.02)], 0.008, 'Chrome', sides=8)
        B.sphere((0.42, s * 0.825, 1.79), 0.0, 'Paint', subdiv=1) if False else None
    # wipers with pivots
    for y in (-0.42, 0.22):
        B.tube([(0.79, y, 1.10), (0.58, y + 0.28, 1.42)], 0.014, 'Trim', sides=8)
        B.tube([(0.59, y + 0.26, 1.41), (0.54, y + 0.37, 1.51)], 0.009, 'Black', sides=8)
        B.cyl(P(0.795, y - 0.09, 1.095), P(0.795, y, 1.095), 0.016, 'Trim', segs=12, smooth=False)

    B.part('Accessory')
    # --- roof rack (HD: clamps, gussets, eyelets) ---
    for s in (-1, 1):
        B.tube([(0.26, s * 0.70, 1.90), (-1.45, s * 0.70, 1.90)], 0.038, 'Cage', sides=10)
        B.tube([(0.26, s * 0.70, 1.90), (0.20, s * 0.74, 1.84)], 0.032, 'Cage', sides=8)
        for x in (-1.45, 0.26):
            B.tube([(x, s * 0.70, 1.90), (x, s * 0.78, 1.84)], 0.032, 'Cage', sides=8)
        B.tube([(0.26, s * 0.62, 1.99), (-1.45, s * 0.62, 1.99)], 0.035, 'Cage', sides=10)
        for x in (-1.45, -0.85, -0.25, 0.26):
            B.tube([(x, s * 0.70, 1.90), (x, s * 0.62, 1.99)], 0.03, 'Cage', sides=8)
            clamp(B, (x, s * 0.70, 1.90), (1, 0, 0), 0.039, 0.045, 'Trim')
            clamp(B, (x, s * 0.62, 1.99), (1, 0, 0), 0.036, 0.04, 'Trim')
            B.sphere((x, s * 0.62, 1.99), 0.042, 'Cage', subdiv=2)
            B.sphere((x, s * 0.70, 1.90), 0.042, 'Cage', subdiv=2)
        for x in (-1.45, -0.85, -0.25, 0.26):
            clamp(B, (x, s * 0.665, 1.945), (0, s, 1), 0.032, 0.035, 'Trim')
        # rack mounting feet
        for x in (-1.36, -0.2, 0.18):
            B.box(center=(x, s * 0.78, 1.845), size=(0.10, 0.08, 0.03), mat='Trim', bevel=0.01)
            bolt(B, (x, s * 0.78, 1.862), (0, 0, 1), 0.011, 0.010, 'Chrome')
    for x in (-1.45, -0.85, -0.25, 0.26):
        B.tube([(x, -0.63, 1.985), (x, 0.63, 1.985)], 0.032, 'Cage', sides=10)
    # light bar at rack front with LED pods
    B.box(center=(0.32, 0, 2.07), size=(0.12, 1.36, 0.13), mat='Trim', bevel=0.035)
    for y in (-0.48, -0.24, 0.0, 0.24, 0.48):
        led_pod(B, (0.42, y, 2.07), (1, 0, 0), 0.072, depth=0.10, cells=7)
        for dz in (-0.078, 0.078):
            bolt(B, (0.38, y, 2.07 + dz), (0, 0, 1 if dz > 0 else -1), 0.009, 0.008, 'Chrome')
    for s in (-1, 1):
        B.tube([(0.30, s * 0.58, 1.93), (0.32, s * 0.58, 2.03)], 0.03, 'Cage', sides=8)
        clamp(B, (0.31, s * 0.58, 1.98), (0, 0, 1), 0.031, 0.035, 'Trim')
    # roof cargo: recovery boards (traction boards, no text geometry) + spare + box
    for k in range(2):
        B.box(center=(-0.55, 0.34 + k * 0.40, 1.92), size=(0.95, 0.32, 0.045), mat='Secondary', bevel=0.02, rot=(0, 0.02, 0.10))
        for j in range(7):
            B.box(center=(-0.92 + j * 0.123, 0.34 + k * 0.40 + (j - 3) * 0.012, 1.948 + (j - 3) * 0.0), size=(0.045, 0.30, 0.022), mat='Trim', bevel=0.01, rot=(0, 0.02, 0.10))
        for j in (0, 6):
            bolt(B, (-0.92 + j * 0.123, 0.34 + k * 0.40 + (j - 3) * 0.012, 1.962), (0, 0, 1), 0.012, 0.010, 'Chrome')
    spare_wheel(B, (-0.65, -0.28, 1.95), (0, 0, 1), r_out=0.40, r_in=0.235, width=0.28)
    # spare strap + ratchet
    bar_between(B, (-0.65, -0.28, 1.95 + 0.245), (-0.65, -0.28, 2.20), 0.0, 0.0, 'Secondary') if False else None
    bar_between(B, (-0.30, -0.28, 2.13), (-1.00, -0.28, 2.13), 0.06, 0.02, 'Secondary', bevel=0.005)
    B.box(center=(-0.65, -0.28, 2.145), size=(0.075, 0.085, 0.032), mat='Chrome', bevel=0.01)
    # cargo box + latches + bolts
    B.box(center=(-1.22, -0.30, 1.94), size=(0.34, 0.42, 0.16), mat='Secondary', bevel=0.035)
    for dx in (-0.11, 0.11):
        B.box(center=(-1.22 + dx, -0.515, 1.98), size=(0.05, 0.02, 0.07), mat='Chrome', bevel=0.008)
        bolt(B, (-1.22 + dx, -0.525, 1.98), (0, -1, 0), 0.008, 0.007, 'Chrome')
    B.tube([(-1.42, -0.62, 1.92), (-1.52, -0.66, 2.50)], 0.013, 'Trim', sides=8, radii=[0.018, 0.008])
    B.cyl(P(-1.42, -0.62, 1.90), P(-1.42, -0.62, 1.93), 0.026, 'Chrome', segs=14)
    B.sphere((-1.52, -0.66, 2.50), 0.013, 'Chrome', subdiv=1)

    B.part('Cabin')
    # --- A-pillar snorkel (right side = +Y) ---
    B.tube([(0.78, 1.04, 0.95), (0.78, 1.07, 1.35), (0.62, 1.03, 1.78), (0.56, 1.01, 1.93)], 0.055, 'Trim', sides=12)
    B.box(center=(0.57, 1.01, 1.99), size=(0.20, 0.12, 0.13), mat='Secondary', bevel=0.035)
    B.box(center=(0.665, 1.01, 1.99), size=(0.03, 0.09, 0.09), mat='Black', bevel=0.01)
    for k in range(4):
        B.box(center=(0.667, 1.01, 1.956 + k * 0.023), size=(0.012, 0.086, 0.008), mat='Trim', bevel=0.002)
    for (px, py, pz, ax) in ((0.78, 1.06, 1.22, (0, 0, 1)), (0.70, 1.05, 1.55, (-0.16, -0.04, 0.43)), (0.60, 1.03, 1.74, (-0.13, -0.04, 0.43))):
        clamp(B, (px, py, pz), ax, 0.056, 0.04, 'Chrome')
    B.box(center=(0.78, 1.04, 1.03), size=(0.16, 0.06, 0.10), mat='Trim', bevel=0.015)
    bolt(B, (0.78, 1.072, 1.03), (0, 1, 0), 0.012, 0.010, 'Chrome')

    B.part('RearEnd')
    # --- rear end: tail lights, spare wheel, roof spoiler, bumper ---
    for s in (-1, 1):
        B.box(center=(-2.20, s * 0.80, 0.66), size=(0.055, 0.20, 0.42), mat='Tail', bevel=0.025)
        B.box(center=(-2.20, s * 0.80, 0.42), size=(0.055, 0.20, 0.09), mat='Secondary', bevel=0.02)
        B.box(center=(-2.24, s * 0.66, 0.20), size=(0.13, 0.09, 0.16), mat='Chrome', bevel=0.025)
        bolt(B, (-2.31, s * 0.66, 0.20), (-1, 0, 0), 0.014, 0.012, 'Chrome')
        # tail-light guard bars
        for gz in (-0.10, 0.0, 0.10):
            B.tube([(-2.235, s * 0.80 - 0.105, 0.66 + gz), (-2.235, s * 0.80 + 0.105, 0.66 + gz)], 0.009, 'Trim', sides=8)
        # rear bumper shackles
        B.tube([(-2.36, s * 0.60, 0.24), (-2.41, s * 0.60, 0.20), (-2.43, s * 0.60, 0.12), (-2.39, s * 0.60, 0.07), (-2.34, s * 0.60, 0.11)],
               0.018, 'Chrome', sides=10, closed=True)
    B.box(center=(-2.31, 0, 0.22), size=(0.18, 1.90, 0.22), mat='Trim', bevel=0.05)
    B.box(center=(-2.33, 0, 0.05), size=(0.22, 1.20, 0.06), mat='Chrome', bevel=0.02)
    # rear step plate + tread + hitch
    B.box(center=(-2.405, 0, 0.27), size=(0.02, 0.62, 0.16), mat='Chrome', bevel=0.006)
    for k in range(7):
        B.box(center=(-2.418, -0.24 + k * 0.08, 0.27), size=(0.012, 0.022, 0.14), mat='Trim', bevel=0.004)
    B.box(center=(-2.33, 0, -0.02), size=(0.16, 0.09, 0.08), mat='Trim', bevel=0.015)
    B.tube([(-2.34, 0, -0.02), (-2.42, 0, -0.02)], 0.026, 'Chrome', sides=10)
    B.sphere((-2.45, 0, -0.01), 0.044, 'Chrome', subdiv=2)
    # tailgate spare wheel + bracket bolts
    spare_wheel(B, (-2.31, 0.05, 0.74), (-1, 0, 0), r_out=0.42, r_in=0.24, width=0.29)
    B.tube([(-2.20, 0.05, 0.40), (-2.47, 0.05, 0.78)], 0.04, 'Trim', sides=10)
    B.box(center=(-2.225, 0.05, 0.40), size=(0.05, 0.16, 0.10), mat='Chrome', bevel=0.015)
    for dy in (-0.055, 0.055):
        bolt(B, (-2.25, 0.05 + dy, 0.40), (-1, 0, 0), 0.011, 0.010, 'Chrome')
    B.part('Body')
    # tailgate hinges + handle
    for y in (-0.5, 0.9):
        B.cyl(P(-2.17, y, 0.86), P(-2.19, y, 0.86), 0.03, 'Chrome', segs=16)
    B.part('Cabin')
    # rear roof spoiler + bolts + high-stop light
    B.box(center=(-1.88, 0, 1.88), size=(0.42, 1.72, 0.075), mat='Secondary', bevel=0.03, rot=(0, 0.22, 0))
    for s in (-1, 1):
        B.box(center=(-1.86, s * 0.86, 1.81), size=(0.34, 0.05, 0.16), mat='Secondary', bevel=0.02, rot=(0, 0.22, s * 0.12))
        for dx in (-0.11, 0.11):
            bolt(B, (-1.86 + dx + 0.07, s * 0.887, 1.81 + dx * 0.06), (0, s, 0), 0.009, 0.008, 'Chrome')
    B.box(center=(-2.083, 0, 1.845), size=(0.02, 0.30, 0.03), mat='Tail', bevel=0.008, rot=(0, 0.22, 0))
    # roof scoop + intake mesh
    B.box(center=(-0.30, 0, 1.88), size=(0.46, 0.48, 0.075), mat='Secondary', bevel=0.03)
    for k in range(6):
        B.box(center=(-0.075 - k * 0.012, -0.18 + k * 0.072, 1.884), size=(0.012, 0.045, 0.05), mat='Trim', bevel=0.003, rot=(0, 0.3, 0))
    for dx, dy in ((-0.18, -0.19), (0.18, -0.19), (-0.18, 0.19), (0.18, 0.19)):
        bolt(B, (-0.30 + dx, dy, 1.915), (0, 0, 1), 0.009, 0.008, 'Chrome')

    B.part('Body')
    # rear side ladder (left = -Y) leaning with the greenhouse tumblehome (P16: top meets the roof rail instead of floating)
    for x in (-1.50, -1.24):
        B.tube([(x, -1.075, 0.94), (x, -0.855, 1.79)], 0.025, 'Cage', sides=8)
    for k in range(5):
        t = (k + 0.5) / 5.0
        z = 0.98 + t * 0.76
        y = -1.075 + t * 0.22
        B.tube([(-1.50, y, z), (-1.24, y, z)], 0.02, 'Cage', sides=8)
    for (px, pz) in ((-1.50, 0.98), (-1.24, 0.98)):
        clamp(B, (px, -1.07, pz), (0, 0, 1), 0.026, 0.03, 'Trim')
    B.part('Chassis')
    # side exhaust (left side) with perforated heat shield + clamp
    B.cyl(P(-0.72, -1.04, -0.14), P(-0.72, -1.24, -0.14), 0.07, 'Chrome', segs=18)
    B.cyl(P(-0.72, -1.24, -0.14), P(-0.72, -1.265, -0.14), 0.055, 'Black', segs=16)
    B.box(center=(-0.72, -1.13, -0.062), size=(0.30, 0.22, 0.012), mat='Chrome', bevel=0.005)
    for k in range(4):
        B.box(center=(-0.84 + k * 0.08, -1.13, -0.052), size=(0.05, 0.16, 0.008), mat='Trim', bevel=0.002)
    clamp(B, (-0.72, -1.065, -0.14), (0, 1, 0), 0.072, 0.03, 'Trim')

    B.part('Suspension')
    # --- suspension & axles (HD) ---
    for (ax, front) in ((FA, True), (RA, False)):
        for s in (-1, 1):
            hub = P(ax, s * 0.84, -0.02)
            B.tube([P(ax + 0.32, s * 0.42, -0.27), hub + P(0, 0, -0.09), P(ax - 0.32, s * 0.42, -0.27)], 0.042, 'Trim', sides=10)
            B.tube([P(ax + 0.22, s * 0.48, 0.14), hub + P(0, 0, 0.15), P(ax - 0.22, s * 0.48, 0.14)], 0.034, 'Trim', sides=10)
            for pz in (-0.27, 0.14):
                for dx in ((0.32, -0.32) if pz < 0 else (0.22, -0.22)):
                    B.sphere((ax + dx, s * 0.44, pz), 0.046, 'Chrome', subdiv=1)
                B.sphere((ax, s * 0.80, pz * 0.5 - 0.02), 0.042, 'Chrome', subdiv=1)
            B.box(center=(ax, s * 0.83, -0.02), size=(0.12, 0.11, 0.34), mat='Accent', bevel=0.03)
            bolt(B, (ax + 0.06, s * 0.83, 0.09), (1, 0, 0), 0.012, 0.010, 'Chrome')
            bolt(B, (ax + 0.06, s * 0.83, -0.11), (1, 0, 0), 0.012, 0.010, 'Chrome')
            bolt(B, (ax - 0.06, s * 0.83, 0.09), (-1, 0, 0), 0.012, 0.010, 'Chrome')
            bolt(B, (ax - 0.06, s * 0.83, -0.11), (-1, 0, 0), 0.012, 0.010, 'Chrome')
            B.tube([P(ax - 0.25, s * 0.38, -0.18), P(ax, s * 0.80, -0.05)], 0.024, 'Chrome', sides=10)
            B.sphere((ax - 0.25, s * 0.38, -0.18), 0.034, 'Chrome', subdiv=1)
            coilover(B, P(ax + (0.20 if front else -0.22), s * 0.56, 0.60), P(ax, s * 0.80, -0.17), 'Accent', 'Chrome',
                     r=0.042, spring_r=0.080, turns=9, wire=0.016)
            coilover(B, P(ax + (0.30 if front else -0.31), s * 0.58, 0.55), P(ax + 0.04, s * 0.81, -0.14), 'Secondary', 'Chrome',
                     r=0.028, spring_r=0.052, turns=9, wire=0.011)
            B.tube([P(ax - 0.14, s * 0.52, -0.06), P(ax - 0.05, s * 0.66, -0.12), P(ax + 0.03, s * 0.79, -0.16)], 0.009, 'Chrome', sides=8)
    B.part('Chassis')
    B.tube([P(FA, -0.80, -0.04), P(FA + 0.02, 0, -0.08), P(FA, 0.80, -0.04)], 0.055, 'Trim', sides=10)
    B.sphere(P(FA + 0.02, 0, -0.08), 0.16, 'Accent', subdiv=3, scale=(1.0, 1.05, 0.9))
    ring_bolts(B, (FA + 0.18, 0, -0.08), (1, 0, 0), 0.07, 12, r=0.010, h=0.009, mat='Chrome', phase=0.2)
    B.tube([P(RA, -0.80, -0.04), P(RA - 0.02, 0, -0.08), P(RA, 0.80, -0.04)], 0.055, 'Trim', sides=10)
    B.sphere(P(RA - 0.02, 0, -0.08), 0.17, 'Accent', subdiv=3, scale=(1.0, 1.05, 0.9))
    ring_bolts(B, (RA - 0.19, 0, -0.08), (-1, 0, 0), 0.075, 12, r=0.010, h=0.009, mat='Chrome', phase=0.2)
    for s in (-1, 1):
        B.tube([P(FA + 0.02, s * 0.15, -0.08), P(FA, s * 0.80, -0.04)], 0.036, 'Chrome', sides=10)
        B.tube([P(RA - 0.02, s * 0.15, -0.08), P(RA, s * 0.80, -0.04)], 0.036, 'Chrome', sides=10)
        B.cyl(P(0.45, s * 0.36, -0.30), P(-1.0, s * 0.36, -0.30), 0.055, 'Chrome', segs=14)
        for ux in (0.38, -0.92):
            B.sphere((ux, s * 0.36, -0.30), 0.075, 'Trim', subdiv=2)
    B.box(center=(FA - 0.18, 0, -0.20), size=(0.11, 0.92, 0.065), mat='Chrome', bevel=0.018)
    B.part('Body')
    # fuel filler on rear quarter (HD cap)
    B.cyl(P(-1.55, 1.05, 0.92), P(-1.55, 1.085, 0.92), 0.085, 'Chrome', segs=24)
    B.cyl(P(-1.55, 1.085, 0.92), P(-1.55, 1.095, 0.92), 0.058, 'Secondary', segs=24)
    ring_bolts(B, (-1.55, 1.087, 0.92), (0, 1, 0), 0.071, 8, r=0.007, h=0.006, mat='Trim', washer=False)
    B.box(center=(-1.55, 1.100, 0.92), size=(0.09, 0.015, 0.02), mat='Chrome', bevel=0.005)

    return B


# ============================================================================
#  SAND VIPER - Mid-engine Dune Buggy
# ============================================================================
def build_sand_viper():
    B = PartProxy('SM_SandViper', hd=True)
    B.part('Chassis')
    FA, RA, TH, R = 1.35, -1.30, 0.86, 0.44

    # --- tubular space frame ---
    for s in (-1, 1):
        B.tube([(1.95, s * 0.24, -0.05), (1.42, s * 0.42, -0.20), (0.4, s * 0.46, -0.24), (-0.8, s * 0.46, -0.24),
                (-1.55, s * 0.42, -0.18)], 0.052, 'Cage', sides=12)
        B.tube([(1.42, s * 0.42, -0.20), (1.35, s * 0.78, -0.10)], 0.04, 'Cage', sides=10)
        B.tube([(0.4, s * 0.46, -0.24), (0.75, s * 0.82, -0.12)], 0.04, 'Cage', sides=10)
        B.tube([(0.86, s * 0.62, 0.34), (0.45, s * 0.68, 0.42), (-0.20, s * 0.70, 0.46), (-0.78, s * 0.66, 0.40)], 0.045, 'Paint', sides=12)
        B.tube([(0.34, s * 0.56, 0.44), (0.13, s * 0.48, 1.18), (-0.05, s * 0.44, 1.20)], 0.05, 'Paint', sides=12)
        B.tube([(-0.60, s * 0.46, 1.06), (-0.74, s * 0.50, 0.58)], 0.042, 'Paint', sides=10)
        B.tube([(-0.74, s * 0.50, 0.58), (-1.08, s * 0.52, 0.36), (-1.55, s * 0.44, 0.26)], 0.045, 'Cage', sides=10)
        B.tube([(-0.95, s * 0.50, 0.06), (-1.30, s * 0.80, -0.08)], 0.042, 'Cage', sides=10)
        B.tube([(-1.30, s * 0.42, 0.28), (-1.56, s * 0.60, 0.58), (-1.72, s * 0.66, 0.92)], 0.04, 'Cage', sides=10)
        B.tube([(0.50, s * 0.67, 0.42), (0.12, s * 0.47, 1.14)], 0.035, 'Paint', sides=10)
        B.tube([(1.38, s * 0.44, 0.0), (1.20, s * 0.47, 0.33), (1.08, s * 0.34, 0.30)], 0.04, 'Cage', sides=10)
        B.tube([(1.38, s * 0.44, 0.0), (1.08, s * 0.34, 0.30)], 0.032, 'Cage', sides=8)
        # node gussets (welded spheres) + collars at key joints
        for (gx, gz) in ((1.42, -0.20), (0.4, -0.24), (-0.8, -0.24), (-1.55, -0.18), (0.86, 0.34), (0.13, 1.18), (-0.74, 0.58), (-1.08, 0.36), (1.08, 0.30)):
            B.sphere((gx, s * (0.46 if abs(gx) < 1.3 or gx > 1.3 else 0.44), gz), 0.058 if abs(gx) > 0.2 else 0.056, 'Cage', subdiv=2)
        for px in (0.92, 0.10, -0.35):
            clamp(B, (px, s * 0.46, -0.24), (1, 0, 0.02), 0.053, 0.045, 'Trim')
            bolt(B, (px, s * 0.515, -0.24), (0, s, 0), 0.012, 0.010, 'Chrome')
        clamp(B, (0.22, s * 0.49, 0.82), (-0.13, -0.06, 0.74), 0.052, 0.04, 'Trim')
        clamp(B, (-0.40, s * 0.52, 0.62), (0.34, 0.04, -0.62), 0.044, 0.04, 'Trim')
    # cross members
    for x, z, r, y in ((1.78, -0.08, 0.04, 0.42), (1.42, -0.20, 0.042, 0.42), (0.4, -0.24, 0.045, 0.42), (-0.8, -0.24, 0.045, 0.42),
                       (-1.55, -0.18, 0.042, 0.42), (1.20, 0.33, 0.036, 0.44), (0.24, 1.13, 0.032, 0.50), (-0.68, 1.04, 0.04, 0.50)):
        B.tube([(x, -y, z), (x, y, z)], r, 'Cage' if x < 0.9 else 'Paint', sides=10)
    B.tube([(1.42, -0.42, -0.20), (1.42, 0.0, -0.20), (1.42, 0.42, -0.20)], 0.04, 'Cage', sides=10)
    # additional frame triangulation (HD): cockpit floor cross tubes + rear braces
    B.tube([(0.2, -0.46, -0.24), (0.2, 0.46, -0.24)], 0.035, 'Cage', sides=10)
    B.tube([(-0.4, -0.46, -0.24), (-0.4, 0.46, -0.24)], 0.035, 'Cage', sides=10)
    B.tube([(-1.55, -0.42, -0.18), (-1.55, 0.42, -0.18)], 0.036, 'Cage', sides=10)
    B.tube([(-1.30, 0, 1.02), (-1.55, 0, 0.26)], 0.03, 'Cage', sides=10)
    B.sphere((0.2, 0, -0.24), 0.045, 'Cage', subdiv=2)
    B.sphere((-0.4, 0, -0.24), 0.045, 'Cage', subdiv=2)
    B.sphere((-1.55, 0, -0.18), 0.048, 'Cage', subdiv=2)
    # weld tab plates with bolts at gussets
    for s in (-1, 1):
        for (gx, gz) in ((0.4, -0.24), (-0.8, -0.24), (1.42, -0.20)):
            B.box(center=(gx + 0.07, s * 0.46, gz + 0.05), size=(0.08, 0.02, 0.07), mat='Trim', bevel=0.008)
            bolt(B, (gx + 0.07, s * 0.472, gz + 0.05), (0, s, 0), 0.010, 0.009, 'Chrome')

    B.part('Body')
    # --- nose cone / front bodywork (HD shell) ---
    B.ring_loft_hd([
        (2.00, 0.16, 0.10, -0.02, 0.09, 0.03, 0.02),
        (1.86, 0.34, 0.24, -0.07, 0.19, 0.05, 0.045),
        (1.58, 0.55, 0.44, -0.13, 0.34, 0.06, 0.07),
        (1.22, 0.68, 0.56, -0.16, 0.48, 0.06, 0.09),
        (0.88, 0.72, 0.62, -0.16, 0.58, 0.06, 0.10),
        (0.66, 0.74, 0.66, -0.16, 0.64, 0.06, 0.10),
    ], 'Paint', ring_pts=56, sub=4)
    B.part('FrontEnd')
    # front splitter / canards + bolts
    B.box(center=(1.90, 0, -0.085), size=(0.72, 1.36, 0.04), mat='Carbon', bevel=0.02, rot=(0, 0.08, 0))
    B.box(center=(2.16, 0, -0.055), size=(0.18, 1.28, 0.035), mat='Carbon', bevel=0.015, rot=(0, 0.10, 0))
    for s in (-1, 1):
        B.tube([(2.22, s * 0.55, -0.06), (2.30, s * 0.72, -0.045), (2.16, s * 0.86, -0.04)], 0.014, 'Carbon', sides=8)
        B.tube([(2.28, s * 0.66, -0.048), (2.04, s * 0.62, -0.062)], 0.012, 'Carbon', sides=8)
        for k in range(4):
            bolt(B, (2.11 - k * 0.14, s * 0.56, -0.052 - (2.11 - k * 0.14 - 2.16) * 0.10), (0, 0, 1), 0.010, 0.009, 'Chrome')
        bolt(B, (2.24, s * 0.55, -0.04), (0, 0, 1), 0.011, 0.010, 'Chrome')
        bolt(B, (2.15, s * 0.86, -0.025), (0, 0, 1), 0.010, 0.009, 'Chrome')
        # canards (dive planes) with end fences & bolts
        B.box(center=(1.99, s * 0.72, 0.02), size=(0.22, 0.26, 0.025), mat='Carbon', bevel=0.012, rot=(s * 0.25, 0.18, s * 0.35))
        B.box(center=(1.93, s * 0.80, 0.095), size=(0.15, 0.19, 0.022), mat='Carbon', bevel=0.01, rot=(s * 0.25, 0.22, s * 0.35))
        for dx in (-0.05, 0.05):
            bolt(B, (1.99 + dx, s * 0.72, 0.036), (0, 0, 1), 0.008, 0.007, 'Chrome')
    B.part('Body')
    # front nostrils / cooling ducts (louvered)
    for s in (-1, 1):
        louver(B, (1.67, s * 0.255, 0.345), (0.30, 0.22, 0.03), 5, rot=(0, 0.325, 0), tilt=0.5)
        for dx, dy in ((-0.13, -0.10), (0.13, -0.10), (-0.13, 0.10), (0.13, 0.10)):
            bolt(B, (1.67 + dx, s * 0.255 + dy, 0.345 - dx * 0.325 + 0.014), (0, 0, 1), 0.008, 0.007, 'Chrome')
    # slim LED headlight strips set into the nose flanks (bezel frame + LED cells)
    for s in (-1, 1):
        RHL = (s * 0.24, 0.40, s * 0.42)
        B.box(center=(1.845, s * 0.415, 0.215), size=(0.12, 0.25, 0.05), mat='Black', bevel=0.02, rot=RHL)
        B.box(center=(1.852, s * 0.418, 0.228), size=(0.11, 0.21, 0.022), mat='Headlight', bevel=0.008, rot=RHL)
        Mh = Euler(RHL, 'XYZ').to_matrix().to_4x4()
        for k in range(5):
            p = Vector((1.852, s * 0.418, 0.24)) + Mh @ Vector((0, -0.084 + k * 0.042, 0.0))
            B.cyl(p - Vector((0, 0, 0.004)), p + Vector((0.004, 0, 0.004)), 0.017, 'Chrome', segs=14, smooth=True)
        for dy in (-0.125, 0.125):
            bolt(B, Vector((1.845, s * 0.415, 0.215)) + Mh @ Vector((0, dy, 0.0)) + Vector((0.025, 0, 0.02)), (0, 0, 1), 0.008, 0.007, 'Chrome')
    # nose crest vent + panel fasteners (Dzus)
    for s in (-1, 1):
        for k in range(4):
            px = 1.86 - k * 0.18
            pz = 0.19 + k * 0.058
            bolt(B, (px, s * (0.34 + k * 0.085), pz + 0.028), (0, s * 0.4, 1), 0.011, 0.008, 'Chrome', washer=False)

    # --- front fenders ---
    for s in (-1, 1):
        y0, y1 = (0.58, 1.02) if s > 0 else (-1.02, -0.58)
        B.arch(cx=FA, cz=0.0, r_in=0.505, r_out=0.52, y0=y0 * 0.88, y1=y1 * 0.93, a0=-10, a1=190, mat='Black', steps=22, taper=0.05)
        B.arch(cx=FA, cz=0.0, r_in=0.515, r_out=0.615, y0=y0, y1=y1, a0=-10, a1=190, mat='Paint', steps=26, taper=0.36)
        arc_bolts(B, FA, 0.0, 0.565, s * 0.885, -4, 184, 14, n_dir=(0, s, 0), r=0.009, h=0.008, mat='Trim')
        # fender stays root into the nose shell and meet the arch crown (P16: no floating ends)
        for (sx, sz) in ((FA + 0.26, 0.497), (FA - 0.26, 0.497)):
            B.tube([(sx, s * 0.40, sz - 0.06), (sx, s * 0.875, sz + 0.01)], 0.014, 'Carbon', sides=8)

    B.part('Cabin')
    # --- cockpit canopy (HD glass + frame) ---
    B.ring_loft_hd([
        (0.76, 0.56, 0.52, 0.42, 0.50, 0.03, 0.03),
        (0.52, 0.58, 0.40, 0.42, 0.92, 0.04, 0.09),
        (0.05, 0.60, 0.37, 0.42, 1.09, 0.04, 0.10),
        (-0.42, 0.60, 0.38, 0.42, 1.06, 0.04, 0.10),
        (-0.68, 0.56, 0.40, 0.42, 0.84, 0.04, 0.08),
        (-0.80, 0.50, 0.40, 0.42, 0.56, 0.03, 0.04),
    ], 'Glass', ring_pts=56, sub=4)
    for s in (-1, 1):
        B.tube([(0.76, s * 0.55, 0.44), (0.52, s * 0.40, 0.93), (0.05, s * 0.375, 1.085), (-0.42, s * 0.385, 1.055),
                (-0.68, s * 0.40, 0.84), (-0.80, s * 0.42, 0.55)], 0.032, 'Carbon', sides=10)
        for (gx, gz, gy) in ((0.52, 0.93, 0.40), (0.05, 1.085, 0.375), (-0.42, 1.055, 0.385), (-0.68, 0.84, 0.40)):
            B.sphere((gx, s * gy, gz), 0.04, 'Carbon', subdiv=2)
        clamp(B, (0.29, s * 0.388, 1.01), (-0.47, s * -0.025, 0.155), 0.034, 0.035, 'Trim')
        # canopy hinge + latch handle + gas strut ball (P16: seated on the canopy skin)
        B.box(center=(0.10, s * 0.515, 0.70), size=(0.38, 0.03, 0.035), mat='Chrome', bevel=0.012)
        B.box(center=(0.32, s * 0.565, 0.50), size=(0.075, 0.035, 0.06), mat='Trim', bevel=0.015)
        bolt(B, (0.32, s * 0.583, 0.50), (0, s, 0), 0.010, 0.009, 'Chrome')
        bolt(B, (0.20, s * 0.533, 0.70), (0, s, 0), 0.009, 0.008, 'Chrome')
        bolt(B, (0.0, s * 0.533, 0.70), (0, s, 0), 0.009, 0.008, 'Chrome')
        B.sphere((0.46, s * 0.565, 0.80), 0.022, 'Chrome', subdiv=1)
        # A pillar mirrors / cameras (P16: arm starts on the canopy frame)
        B.tube([(0.62, s * 0.46, 0.74), (0.68, s * 0.80, 0.78)], 0.02, 'Carbon', sides=8)
        B.box(center=(0.70, s * 0.84, 0.79), size=(0.09, 0.11, 0.085), mat='Paint', bevel=0.03)
        B.box(center=(0.648, s * 0.84, 0.79), size=(0.012, 0.085, 0.065), mat='Chrome', bevel=0.005)
    B.tube([(0.05, 0, 1.10), (-0.42, 0, 1.075)], 0.028, 'Carbon', sides=8)
    # single central wiper + pivot
    B.cyl(P(0.765, 0, 0.505), P(0.80, 0, 0.505), 0.018, 'Trim', segs=12, smooth=False)
    B.tube([(0.785, 0.0, 0.515), (0.655, 0.095, 0.72), (0.565, 0.15, 0.86)], 0.011, 'Trim', sides=8)
    B.tube([(0.565, 0.155, 0.865), (0.455, 0.235, 0.985)], 0.008, 'Black', sides=8)
    # roof scoop (HD shell) + intake mesh + rivets
    B.ring_loft_hd([
        (0.34, 0.14, 0.10, 0.955, 1.00, 0.025, 0.025),
        (0.05, 0.20, 0.17, 1.085, 1.20, 0.03, 0.035),
        (-0.42, 0.19, 0.16, 1.065, 1.17, 0.03, 0.035),
        (-0.58, 0.15, 0.13, 0.96, 1.06, 0.025, 0.03),
    ], 'Paint', ring_pts=40, sub=4)
    B.box(center=(0.335, 0, 0.985), size=(0.035, 0.19, 0.06), mat='Black', bevel=0.012, rot=(0, 0.16, 0))
    for k in range(4):
        B.box(center=(0.332, -0.067 + k * 0.0445, 0.985), size=(0.018, 0.012, 0.05), mat='Trim', bevel=0.003, rot=(0, 0.16, 0))
    for s in (-1, 1):
        rivets(B, (0.26, s * 0.155, 1.07), (-0.50, s * 0.152, 1.06), 7, (0, s * 0.6, 0.8), r=0.008, mat='Trim')

    B.part('Body')
    # --- side pods with intakes (no graphics geometry) ---
    for s in (-1, 1):
        yc = s * 0.69
        B.box(center=(-0.05, yc, 0.40), size=(1.42, 0.30, 0.34), mat='Paint', bevel=0.09, rot=(s * 0.12, 0, 0))
        B.box(center=(-0.72, yc - s * 0.015, 0.42), size=(0.30, 0.27, 0.26), mat='Paint', bevel=0.08, rot=(s * 0.12, 0, 0))
        # big side air intake (black mouth facing forward) with chrome splitter + mesh
        B.box(center=(0.52, yc + s * 0.012, 0.43), size=(0.24, 0.27, 0.24), mat='Black', bevel=0.05, rot=(s * 0.10, -0.20, 0))
        B.box(center=(0.64, yc + s * 0.012, 0.43), size=(0.035, 0.25, 0.035), mat='Chrome', bevel=0.012, rot=(s * 0.10, -0.20, 0))
        B.box(center=(0.52, yc + s * 0.012, 0.50), size=(0.035, 0.25, 0.035), mat='Chrome', bevel=0.012, rot=(s * 0.10, -0.20, 0))
        B.box(center=(0.52, yc + s * 0.012, 0.36), size=(0.035, 0.25, 0.035), mat='Chrome', bevel=0.012, rot=(s * 0.10, -0.20, 0))
        for k in range(4):
            B.box(center=(0.635, yc + s * 0.012, 0.375 + k * 0.036), size=(0.014, 0.22, 0.014), mat='Trim', bevel=0.004, rot=(s * 0.10, -0.20, 0))
        for k in range(3):
            B.box(center=(0.622, yc + s * 0.012 - 0.075 + k * 0.075, 0.43), size=(0.014, 0.014, 0.18), mat='Trim', bevel=0.004, rot=(s * 0.10, -0.20, 0))
        # cooling gill slats on pod top/rear (more, framed)
        for k in range(6):
            B.box(center=(-0.46 - k * 0.052, yc - s * 0.02, 0.567), size=(0.03, 0.205, 0.026), mat='Black', bevel=0.011, rot=(s * 0.14, 0.25, 0))
        # Dzus quick-release fasteners around the pod panel & skirt bolts
        for k in range(5):
            px = 0.40 - k * 0.22
            pz = 0.535 - abs(px + 0.05) * 0.02
            bolt(B, (px, s * 0.845, pz), (0, s, 0), 0.012, 0.008, 'Chrome', washer=False)
            bolt(B, (px, s * 0.848, 0.285), (0, s, 0), 0.012, 0.008, 'Chrome', washer=False)
        # pod lower skirt in carbon
        B.box(center=(-0.05, yc + s * 0.02, 0.245), size=(1.44, 0.26, 0.07), mat='Carbon', bevel=0.03, rot=(s * 0.12, 0, 0))
        for k in range(4):
            bolt(B, (-0.5 + k * 0.30, s * 0.845, 0.248), (0, s, 0), 0.010, 0.008, 'Chrome')

    # --- rear fenders (P16: inner lip tucked onto the engine cover) ---
    for s in (-1, 1):
        y0, y1 = (0.46, 1.06) if s > 0 else (-1.06, -0.46)
        B.arch(cx=RA, cz=0.0, r_in=0.49, r_out=0.505, y0=y0 * 0.88, y1=y1 * 0.93, a0=0, a1=180, mat='Black', steps=22, taper=0.05)
        B.arch(cx=RA, cz=0.0, r_in=0.50, r_out=0.62, y0=y0, y1=y1, a0=0, a1=180, mat='Paint', steps=26, taper=0.32)
        arc_bolts(B, RA, 0.0, 0.57, s * 0.915, 4, 176, 14, n_dir=(0, s, 0), r=0.009, h=0.008, mat='Trim')

    B.part('Deck')
    # --- engine bay & exhaust ---
    B.ring_loft_hd([
        (-0.72, 0.48, 0.44, 0.52, 0.72, 0.03, 0.04),
        (-1.00, 0.50, 0.42, 0.40, 0.64, 0.035, 0.05),
        (-1.48, 0.50, 0.40, 0.32, 0.56, 0.035, 0.05),
        (-1.64, 0.44, 0.36, 0.34, 0.48, 0.03, 0.04),
    ], 'Carbon', ring_pts=48, sub=4)
    for k in range(8):
        B.box(center=(-0.94 - k * 0.095, 0, 0.665 - k * 0.040), size=(0.032, 0.66, 0.022), mat='Black', bevel=0.008, rot=(0, 0.20, 0))
        for s in (-1, 1):
            bolt(B, (-0.94 - k * 0.095, s * 0.345, 0.662 - k * 0.040 - 0.0), (0, 0, 1), 0.007, 0.006, 'Chrome')
    # engine block + heads with cooling fins + coil packs + intake trumpets
    B.box(center=(-1.36, 0, 0.27), size=(0.62, 0.56, 0.34), mat='Chrome', bevel=0.05)
    B.box(center=(-1.36, 0, 0.46), size=(0.42, 0.40, 0.10), mat='Secondary', bevel=0.03)
    for s in (-1, 1):
        for k in range(7):
            B.box(center=(-1.60 + k * 0.08, s * 0.285, 0.415), size=(0.022, 0.05, 0.11), mat='Chrome', bevel=0.006)
        B.box(center=(-1.36, s * 0.225, 0.395), size=(0.56, 0.07, 0.16), mat='Trim', bevel=0.02)
        for k in range(5):
            bolt(B, (-1.60 + k * 0.12, s * 0.265, 0.44), (0, 0, 1), 0.011, 0.009, 'Chrome')
        for k in range(3):
            x = -1.20 - k * 0.16
            B.cyl(P(x, s * 0.16, 0.48), P(x, s * 0.20, 0.66), 0.042, 'Chrome', r1=0.058, segs=18)
            B.cyl(P(x, s * 0.20, 0.66), P(x, s * 0.215, 0.705), 0.075, 'Chrome', r1=0.08, segs=20)
            B.cyl(P(x, s * 0.20, 0.665), P(x, s * 0.205, 0.675), 0.045, 'Black', segs=16)
            ring_bolts(B, (x, s * 0.214, 0.705), (0, s * 0.12, 1), 0.058, 6, r=0.006, h=0.005, mat='Trim', washer=False)
            # injector boss on the head
            B.cyl(P(x, s * 0.30, 0.52), P(x, s * 0.36, 0.56), 0.018, 'Trim', segs=12, smooth=False)
        # fuel rail
        B.cyl(P(-1.12, s * 0.385, 0.575), P(-1.66, s * 0.385, 0.56), 0.022, 'Chrome', segs=14)
        for x in (-1.14, -1.66):
            bolt(B, (x, s * 0.385, 0.57), (1, 0, 0), 0.016, 0.014, 'Chrome', washer=False)
    # twin exhaust headers with heat-wrap collars & tips
    for s in (-1, 1):
        B.tube([(-1.10, s * 0.30, 0.16), (-1.50, s * 0.36, 0.12), (-1.74, s * 0.42, 0.22), (-1.86, s * 0.46, 0.46),
                (-1.88, s * 0.48, 0.62)], 0.055, 'Chrome', sides=14)
        B.cyl(P(-1.86, s * 0.475, 0.56), P(-1.89, s * 0.485, 0.68), 0.032, 'Black', segs=14)
        B.cyl(P(-1.88, s * 0.48, 0.62), P(-1.885, s * 0.482, 0.64), 0.066, 'Chrome', segs=22)
        for (px, py, pz, ax) in ((-1.30, s * 0.318, 0.148, (0.4, 0.06, -0.04)), (-1.62, s * 0.386, 0.152, (0.24, 0.06, 0.10))):
            clamp(B, (px, py, pz), ax, 0.056, 0.03, 'Trim')
        # header flange bolts
        for k in range(3):
            bolt(B, (-1.11, s * (0.25 + k * 0.055), 0.17), (1, 0, 0), 0.010, 0.009, 'Chrome')
    # turbochargers (two, rear sides)
    for s in (-1, 1):
        B.sphere((-1.60, s * 0.47, 0.36), 0.085, 'Chrome', subdiv=2, scale=(1.0, 0.9, 1.0))
        B.cyl(P(-1.60, s * 0.47, 0.36), P(-1.60, s * 0.56, 0.36), 0.052, 'Trim', segs=20, smooth=True)
        B.tube([(-1.60, s * 0.56, 0.40), (-1.50, s * 0.50, 0.56), (-1.36, s * 0.40, 0.62)], 0.036, 'Chrome', sides=12)
        B.cyl(P(-1.60, s * 0.56, 0.36), P(-1.63, s * 0.565, 0.36), 0.032, 'Black', segs=16)
        ring_bolts(B, (-1.60, s * 0.545, 0.36), (0, s, 0), 0.040, 6, r=0.007, h=0.006, mat='Trim', washer=False)

    B.part('Accessory')
    # --- rear wing (multi-element, endplate fasteners) ---
    B.box(center=(-1.76, 0, 1.17), size=(0.46, 1.70, 0.055), mat='Carbon', bevel=0.025, rot=(0, 0.16, 0))
    B.box(center=(-1.93, 0, 1.22), size=(0.10, 1.70, 0.035), mat='Paint', bevel=0.015, rot=(0, 0.42, 0))
    B.box(center=(-1.958, 0, 1.275), size=(0.14, 1.70, 0.028), mat='Carbon', bevel=0.012, rot=(0, 0.52, 0))
    for s in (-1, 1):
        B.box(center=(-1.82, s * 0.87, 1.13), size=(0.62, 0.035, 0.36), mat='Paint', bevel=0.035, rot=(0, 0.10, 0))
        # endplate bolts (two rows) + wing / endplate junction brackets
        for k in range(5):
            bx = -2.04 + k * 0.11
            bolt(B, (bx, s * 0.894, 1.24 + (bx + 1.82) * 0.1), (0, s, 0), 0.011, 0.009, 'Chrome')
            bolt(B, (bx, s * 0.894, 1.04 + (bx + 1.82) * 0.1), (0, s, 0), 0.011, 0.009, 'Chrome')
        for bx in (-1.62, -1.95):
            B.box(center=(bx, s * 0.858, 1.175 + (bx + 1.82) * 0.1), size=(0.06, 0.03, 0.10), mat='Chrome', bevel=0.01)
        # wing pylons (swan neck) rooted on the engine cover top (P16: no longer floating in mid-air)
        B.tube([(-1.42, s * 0.30, 0.58), (-1.62, s * 0.40, 0.92), (-1.74, s * 0.42, 1.18), (-1.72, s * 0.42, 1.26), (-1.60, s * 0.42, 1.22)], 0.04, 'Cage', sides=10)
        B.sphere((-1.42, s * 0.30, 0.58), 0.056, 'Cage', subdiv=2)
        B.sphere((-1.62, s * 0.40, 0.92), 0.048, 'Cage', subdiv=2)
        B.box(center=(-1.74, s * 0.42, 1.245), size=(0.10, 0.03, 0.08), mat='Chrome', bevel=0.01)
        bolt(B, (-1.74, s * 0.438, 1.26), (0, s, 0), 0.010, 0.009, 'Chrome')
        # gurney flap ribs
        for gx in (-1.86, -1.76, -1.66):
            B.box(center=(gx, s * 0.45, 1.295), size=(0.012, 0.12, 0.035), mat='Carbon', bevel=0.004, rot=(0, 0.52, 0))
    # end fences on main plane
    for gy in (-0.60, 0.60, 0.0):
        B.box(center=(-1.78, gy, 1.20), size=(0.34, 0.014, 0.07), mat='Carbon', bevel=0.005, rot=(0, 0.16, 0))

    B.part('RearEnd')
    # --- rear diffuser + bumper ---
    B.box(center=(-1.72, 0, 0.11), size=(0.42, 1.28, 0.045), mat='Carbon', bevel=0.02, rot=(0, -0.30, 0))
    for y in (-0.52, -0.26, 0.0, 0.26, 0.52):
        B.box(center=(-1.78, y, 0.15), size=(0.34, 0.028, 0.17), mat='Carbon', bevel=0.012, rot=(0, -0.30, 0))
        for dy in (-0.05, 0.05) if y in (-0.52, 0.52) else (0.0,):
            bolt(B, (-1.60, y + dy, 0.155), (0, 0, 1), 0.010, 0.009, 'Chrome')
    # rear tail lights + rain light
    for s in (-1, 1):
        B.box(center=(-1.70, s * 0.56, 0.42), size=(0.05, 0.24, 0.055), mat='Tail', bevel=0.02)
        B.box(center=(-1.675, s * 0.56, 0.42), size=(0.012, 0.25, 0.065), mat='Trim', bevel=0.006)
    B.box(center=(-1.72, 0, 0.34), size=(0.04, 0.10, 0.10), mat='Tail', bevel=0.02)
    # rear bumper bar + crash structure bolts
    B.tube([(-1.78, -0.62, 0.20), (-1.80, -0.30, 0.17), (-1.80, 0.30, 0.17), (-1.78, 0.62, 0.20)], 0.042, 'Cage', sides=10)
    for y in (-0.45, 0.0, 0.45):
        clamp(B, (-1.80, y, 0.175), (0, 1, 0), 0.043, 0.04, 'Trim')
    # rear tow hook
    B.tube([(-1.74, 0.0, 0.30), (-1.84, 0.0, 0.30), (-1.86, 0.0, 0.26), (-1.82, 0.0, 0.23), (-1.78, 0.0, 0.26)],
           0.014, 'Accent', sides=10, closed=True)

    B.part('Suspension')
    # --- suspension (HD: rod ends, twin shocks, brake lines) ---
    for (ax, front) in ((FA, True), (RA, False)):
        for s in (-1, 1):
            hub = P(ax, s * 0.77, -0.02)
            B.tube([P(ax + 0.30, s * 0.36, -0.18), hub + P(0, 0, -0.07), P(ax - 0.30, s * 0.36, -0.18)], 0.032, 'Cage', sides=10)
            B.tube([P(ax + 0.23, s * 0.38, 0.13), hub + P(0, 0, 0.14), P(ax - 0.23, s * 0.38, 0.13)], 0.028, 'Cage', sides=10)
            for pz in (-0.18, 0.13):
                for dx in ((0.30, -0.30) if pz < 0 else (0.23, -0.23)):
                    B.sphere((ax + dx, s * 0.37, pz), 0.038, 'Chrome', subdiv=1)
            B.box(center=(ax, s * 0.76, -0.02), size=(0.10, 0.09, 0.28), mat='Accent', bevel=0.028)
            bolt(B, (ax, s * 0.81, 0.07), (0, s, 0), 0.011, 0.010, 'Chrome')
            bolt(B, (ax, s * 0.81, -0.11), (0, s, 0), 0.011, 0.010, 'Chrome')
            bolt(B, (ax + 0.052, s * 0.76, 0.0), (1, 0, 0), 0.011, 0.010, 'Chrome')
            bolt(B, (ax - 0.052, s * 0.76, 0.0), (-1, 0, 0), 0.011, 0.010, 'Chrome')
            coilover(B, P(ax + (0.02 if front else -0.10), s * 0.47, 0.36 if front else 0.46), P(ax, s * 0.72, -0.14), 'Accent', 'Chrome',
                     r=0.03, spring_r=0.060, turns=8, wire=0.012)
            coilover(B, P(ax + (0.12 if front else -0.20), s * 0.50, 0.32 if front else 0.42), P(ax + 0.03, s * 0.73, -0.11), 'Secondary', 'Chrome',
                     r=0.022, spring_r=0.042, turns=8, wire=0.009)
            B.tube([P(ax - 0.22, s * 0.34, -0.12), P(ax, s * 0.70, -0.03)], 0.02, 'Chrome', sides=8)
            B.sphere((ax - 0.22, s * 0.34, -0.12), 0.028, 'Chrome', subdiv=1)
            B.tube([P(ax - 0.10, s * 0.42, -0.08), P(ax - 0.03, s * 0.56, -0.10), P(ax + 0.02, s * 0.70, -0.13)], 0.007, 'Chrome', sides=8)
            # pushrod
            B.tube([P(ax, s * 0.72, -0.12), P(ax + (0.30 if front else -0.26), s * 0.42, 0.16)], 0.018, 'Chrome', sides=8)
    B.part('Chassis')
    # front steering rack + rear half shafts
    B.box(center=(FA - 0.14, 0, -0.17), size=(0.08, 0.80, 0.055), mat='Chrome', bevel=0.015)
    B.tube([P(FA, -0.72, -0.04), P(FA - 0.06, 0, -0.11), P(FA, 0.72, -0.04)], 0.03, 'Chrome', sides=10)
    B.tube([P(RA, -0.72, -0.04), P(RA, 0, -0.05), P(RA, 0.72, -0.04)], 0.036, 'Trim', sides=10)
    B.box(center=(RA, 0, 0.04), size=(0.30, 0.24, 0.22), mat='Trim', bevel=0.04)
    for s in (-1, 1):
        bolt(B, (RA + 0.152, s * 0.06, 0.04), (1, 0, 0), 0.014, 0.012, 'Chrome')
        bolt(B, (RA - 0.152, s * 0.06, 0.04), (-1, 0, 0), 0.014, 0.012, 'Chrome')
    B.part('FrontEnd')
    # front crash structure + tow loop
    B.tube([(2.02, -0.20, -0.06), (2.28, 0, -0.04), (2.02, 0.20, -0.06)], 0.03, 'Carbon', sides=10)
    B.tube([(2.20, 0.0, -0.01), (2.27, 0.0, 0.01), (2.28, 0.0, 0.05), (2.23, 0.0, 0.065), (2.20, 0.0, 0.03)],
           0.013, 'Accent', sides=10, closed=True)
    B.box(center=(2.19, 0, -0.045), size=(0.08, 0.10, 0.03), mat='Trim', bevel=0.01)

    return B


# ============================================================================
#  Livery definitions (must mirror FuelTypes.cpp colours) + wheel configs
# ============================================================================
def _mk_liv(name, paint_lin, accent_lin, ink, ink2, number, car_name, sub):
    return dict(name=name,
                paint=tuple(v / 255.0 for v in vt.lin2srgb255(paint_lin)),
                accent=tuple(v / 255.0 for v in vt.lin2srgb255(accent_lin)),
                ink=(*ink, 255), ink2=(*ink2, 255),
                number=number, name_upper=car_name, sub_upper=sub.upper(), has_gfx=True)


LIVERIES = {
    'DuneReaper': [
        _mk_liv('SOLAR ORANGE', (1.0, 0.19, 0.018), (0.93, 0.92, 0.88), (252, 250, 244), (24, 26, 30), '07', 'DUNE REAPER', 'BAJA TROPHY TRUCK'),
        _mk_liv('ION CYAN', (0.015, 0.48, 0.72), (0.93, 0.92, 0.88), (252, 250, 244), (12, 24, 40), '07', 'DUNE REAPER', 'BAJA TROPHY TRUCK'),
        _mk_liv('ACID LIME', (0.42, 0.86, 0.045), (0.93, 0.92, 0.88), (255, 255, 255), (18, 24, 16), '07', 'DUNE REAPER', 'BAJA TROPHY TRUCK'),
        _mk_liv('GHOST WHITE', (0.76, 0.79, 0.84), (1.0, 0.25, 0.02), (255, 112, 16), (22, 24, 28), '07', 'DUNE REAPER', 'BAJA TROPHY TRUCK'),
    ],
    'RidgeBreaker': [
        _mk_liv('HEMATITE RED', (0.55, 0.025, 0.018), (0.92, 0.91, 0.87), (252, 250, 244), (18, 18, 22), '24', 'RIDGE BREAKER', 'RALLY RAID 4X4'),
        _mk_liv('COBALT STRIKE', (0.02, 0.13, 0.62), (0.92, 0.91, 0.87), (252, 250, 244), (10, 14, 30), '24', 'RIDGE BREAKER', 'RALLY RAID 4X4'),
        _mk_liv('OBSIDIAN', (0.045, 0.05, 0.06), (1.0, 0.30, 0.03), (250, 250, 246), (255, 118, 22), '24', 'RIDGE BREAKER', 'RALLY RAID 4X4'),
        _mk_liv('SANDSTORM', (0.62, 0.37, 0.14), (0.92, 0.91, 0.87), (26, 20, 14), (250, 248, 240), '24', 'RIDGE BREAKER', 'RALLY RAID 4X4'),
    ],
    'SandViper': [
        _mk_liv('SIGNAL YELLOW', (0.95, 0.62, 0.015), (0.92, 0.92, 0.90), (20, 21, 24), (252, 252, 248), '31', 'SAND VIPER', 'MID-ENGINE DUNE BUGGY'),
        _mk_liv('PLASMA MAGENTA', (0.66, 0.035, 0.36), (0.93, 0.92, 0.90), (252, 250, 246), (18, 12, 22), '31', 'SAND VIPER', 'MID-ENGINE DUNE BUGGY'),
        _mk_liv('TOXIC TEAL', (0.025, 0.46, 0.34), (0.93, 0.92, 0.90), (252, 250, 246), (10, 24, 22), '31', 'SAND VIPER', 'MID-ENGINE DUNE BUGGY'),
        _mk_liv('WHITEOUT', (0.72, 0.75, 0.80), (1.0, 0.25, 0.02), (226, 58, 18), (20, 22, 26), '31', 'SAND VIPER', 'MID-ENGINE DUNE BUGGY'),
    ],
}

CAR_CFG = {
    'DuneReaper': dict(axles=(1.55, -1.50), gfx_kinds=('paint', 'secondary', 'decal'), atlas=4096, shared_size=4096, emis_size=2048),
    'RidgeBreaker': dict(axles=(1.62, -1.58), gfx_kinds=('paint', 'secondary', 'decal'), atlas=4096, shared_size=4096, emis_size=2048),
    'SandViper': dict(axles=(1.35, -1.30), gfx_kinds=('paint', 'secondary', 'carbon', 'decal'), atlas=4096, shared_size=4096, emis_size=2048),
}

WHEEL_CFG = {
    'Dune': dict(R=0.46, Rr=0.27, brand='AFTERBURN', model='GRIP-X  M/T', size_txt='35X12.50 R15', atlas=2048),
    'Ridge': dict(R=0.50, Rr=0.295, brand='AFTERBURN', model='GRIP-X  A/T', size_txt='37X12.50 R17', atlas=2048),
    'Viper': dict(R=0.44, Rr=0.255, brand='AFTERBURN', model='GRIP-X  SAND', size_txt='33X11.50 R15', atlas=2048),
}


def _apply_preview(obj, tex_paths):
    """Swap all material slots to a PBR preview material (for Cycles check renders)."""
    bc, n, orm, e = tex_paths
    mat = vt.make_preview_material('PV_' + obj.name, bc, n, orm, e)
    prev = [s.material for s in obj.material_slots]
    for s in obj.material_slots:
        s.material = mat
    return prev


def _restore_preview(obj, prev):
    for s, m in zip(obj.material_slots, prev):
        s.material = m


def main():
    t0 = time.time()
    do_bake = os.environ.get('FR_BAKE', '1') == '1'
    do_render = os.environ.get('FR_RENDER', '1') == '1'
    clear_scene()
    os.makedirs(MESH_DIR, exist_ok=True)
    os.makedirs(RENDER_DIR, exist_ok=True)

    # --- wheels ---
    wheel_specs = [
        ('Dune', build_wheel('SM_Wheel_Dune', R=0.46, W=0.36, Rr=0.27, lugs=30, lug_h=0.052, lug_w_frac=0.235, lug_len=0.80,
                             spokes=6, spoke_w=0.085, dish_frac=0.29, skew=0.16, shoulder=True, bolt_count=18, rim_style='split')),
        ('Ridge', build_wheel('SM_Wheel_Ridge', R=0.50, W=0.385, Rr=0.295, lugs=32, lug_h=0.056, lug_w_frac=0.24, lug_len=0.80,
                              spokes=8, spoke_w=0.072, dish_frac=0.25, skew=0.10, shoulder=True, bolt_count=20, rim_style='sport')),
        ('Viper', build_wheel('SM_Wheel_Viper', R=0.44, W=0.40, Rr=0.255, lugs=26, lug_h=0.048, lug_w_frac=0.255, lug_len=0.84,
                              spokes=10, spoke_w=0.052, dish_frac=0.34, skew=0.24, shoulder=True, bolt_count=16, rim_style='sport', pre_rot=0.1)),
    ]
    wheels = [w for _, w in wheel_specs]

    # --- bodies: built part-by-part (PartProxy); combined mesh is used for the atlas bake + previews ---
    proxies = [
        ('DuneReaper', build_dune_reaper(), dict(ground_z=-0.46, focal=58, distance=11.2, target=(0.0, 0.0, 0.10))),
        ('RidgeBreaker', build_ridge_breaker(), dict(ground_z=-0.50, focal=58, distance=12.2, target=(0.0, 0.0, 0.20))),
        ('SandViper', build_sand_viper(), dict(ground_z=-0.44, focal=58, distance=10.8, target=(0.0, 0.0, 0.12))),
    ]
    cars = []
    for ckey, proxy, rinfo in proxies:
        parts = proxy.finalize_parts(weighted=True)
        combined = proxy.finalize(weighted=True)
        cars.append((ckey, combined, rinfo, parts))
    print('[FuelRace] geometry built in %.1fs' % (time.time() - t0))
    for ckey, _obj, _ri, parts in cars:
        print('[FuelRace] %s parts: %s' % (ckey, ', '.join('%s(%d faces)' % (s, len(p.data.polygons)) for s, p in parts)))

    # --- box-projected UVs must exist BEFORE FBX export (bake re-applies them idempotently) ---
    wviews = vt.wheel_views(2048)
    for _wkey, w in wheel_specs:
        vt.apply_box_uv(w, wviews)
    for _ckey, obj, _rinfo, _parts in cars:
        vt.apply_box_uv(obj, vt.car_views(4096))

    # --- export FBX (before any preview material swapping) ---
    for wkey, w in wheel_specs:
        export_fbx(w, os.path.join(MESH_DIR, w.name + '.fbx'))
    cviews = vt.car_views(4096)
    for ckey, obj, rinfo, parts in cars:
        export_fbx(obj, os.path.join(MESH_DIR, obj.name + '.fbx'))
        for slot, pobj in parts:
            vt.apply_box_uv(pobj, cviews)   # world-space box UVs -> identical atlas mapping as the combined bake
            export_fbx(pobj, os.path.join(MESH_DIR, pobj.name + '.fbx'))

    # --- bake PBR textures ---
    if do_bake:
        t1 = time.time()
        for wkey, w in wheel_specs:
            vt.bake_wheel(w, wkey, WHEEL_CFG[wkey], WHEEL_TEX_DIR, dict(atlas=2048))
        for ckey, obj, rinfo, _parts in cars:
            vt.bake_car(obj, ckey, LIVERIES[ckey], TEX_DIR, CAR_CFG[ckey])
        print('[FuelRace] textures baked in %.1fs' % (time.time() - t1))

    # --- preview renders (with baked PBR livery 0) ---
    if do_render:
        for ckey, obj, rinfo, _parts in cars:
            bcp = os.path.join(TEX_DIR, 'T_Car%s_BC_0.png' % ckey)
            if os.path.exists(bcp):
                prev = _apply_preview(obj, (bcp, os.path.join(TEX_DIR, 'T_Car%s_N.png' % ckey),
                                            os.path.join(TEX_DIR, 'T_Car%s_ORM.png' % ckey),
                                            os.path.join(TEX_DIR, 'T_Car%s_E.png' % ckey)))
            else:
                prev = None
            studio_render(os.path.join(RENDER_DIR, 'Preview_%s.png' % ckey), [obj], direction=(0.80, 0.55, 0.28), res=(1280, 720), samples=32,
                          ground_z=rinfo['ground_z'], focal=rinfo['focal'], distance=rinfo['distance'], target=rinfo['target'])
            if prev is not None:
                _restore_preview(obj, prev)
        # second angle: rear 3/4 of Dune Reaper (shows tailgate text / bed)
        obj = cars[0][1]
        bcp = os.path.join(TEX_DIR, 'T_CarDuneReaper_BC_0.png')
        if os.path.exists(bcp):
            prev = _apply_preview(obj, (bcp, os.path.join(TEX_DIR, 'T_CarDuneReaper_N.png'),
                                        os.path.join(TEX_DIR, 'T_CarDuneReaper_ORM.png'), os.path.join(TEX_DIR, 'T_CarDuneReaper_E.png')))
            studio_render(os.path.join(RENDER_DIR, 'Preview_DuneReaper_Rear.png'), [obj], direction=(-0.82, 0.50, 0.30), res=(1280, 720), samples=32,
                          ground_z=-0.46, focal=58, distance=11.4, target=(0.0, 0.0, 0.30))
            _restore_preview(obj, prev)
        # wheels spaced out for the preview render only
        for w, xoff in zip(wheels, (-1.05, 0.0, 1.05)):
            w.location.x = xoff
        bpy.context.view_layer.update()
        wprev = []
        for wkey, w in wheel_specs:
            bcp = os.path.join(WHEEL_TEX_DIR, 'T_Wheel%s_BC.png' % wkey)
            if os.path.exists(bcp):
                wprev.append((w, _apply_preview(w, (bcp, os.path.join(WHEEL_TEX_DIR, 'T_Wheel%s_N.png' % wkey),
                                                    os.path.join(WHEEL_TEX_DIR, 'T_Wheel%s_ORM.png' % wkey), None))))
        studio_render(os.path.join(RENDER_DIR, 'Preview_Wheels.png'), wheels, direction=(0.35, 0.90, 0.20), res=(1440, 480), samples=28,
                      ground_z=-0.52, focal=64, distance=11.0, target=(-0.05, 0.0, -0.04))
        for w, pv in wprev:
            _restore_preview(w, pv)
        for w in wheels:
            w.location.x = 0.0
        bpy.context.view_layer.update()

    save_blend(os.path.join(ROOT, 'ArtSource', 'Blender', 'Vehicles.blend'))
    print('[FuelRace] vehicles done in %.1fs' % (time.time() - t0))


if __name__ == '__main__':
    main()