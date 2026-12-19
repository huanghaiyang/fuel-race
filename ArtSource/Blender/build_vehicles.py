"""Builds FUEL: AFTERBURN vehicle bodies and wheels in Blender, exports FBX + preview renders.

Run: blender.exe --background --python build_vehicles.py
"""
import bpy, bmesh, math, os, sys, random
from mathutils import Vector, Matrix, Euler

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'ArtSource', 'Blender'))
from fr_lib import (Builder, get_mat, clear_scene, export_fbx, save_blend, studio_render, _set_in, TAU)

MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
RENDER_DIR = os.path.join(ROOT, 'ArtSource', 'Renders')


def P(x, y, z):
    return Vector((x, y, z))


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
    B.cyl(bot, top, r, body_mat, segs=12)
    # spring seat rings
    B.cyl(bot + d * (L * 0.14), bot + d * (L * 0.20), r * 1.7, body_mat, segs=14)
    B.cyl(bot + d * (L * 0.78), bot + d * (L * 0.84), r * 1.7, body_mat, segs=14)
    pts = []
    n = turns * 8
    for i in range(n + 1):
        t = i / n
        h = L * (0.21 + 0.60 * t)
        ang = t * turns * TAU
        rr = spring_r * (1.0 if i > 0 and i < n else 0.72)
        pts.append(bot + d * h + (n1 * math.cos(ang) + n2 * math.sin(ang)) * rr)
    B.tube(pts, wire, spring_mat, sides=6, smooth=True, caps=True)


def spare_wheel(B, center, axis, r_out=0.40, r_in=0.235, width=0.25, mat_tire='Rubber', mat_rim='Rim', mat_hub='Chrome'):
    c = Vector(center)
    ax = Vector(axis).normalized()
    a = Vector((0, 0, 1)) if abs(ax.z) < 0.9 else Vector((1, 0, 0))
    u = (a - ax * a.dot(ax)).normalized()
    v = ax.cross(u).normalized()
    r_mid = (r_out + r_in) * 0.5
    r_tube = (r_out - r_in) * 0.5 * 1.02
    # torus tire
    n_major, n_minor = 28, 12
    pts_rings = []
    # swept torus as tube around a closed circle
    ring = []
    for k in range(n_major):
        ang = TAU * k / n_major
        cdir = u * math.cos(ang) + v * math.sin(ang)
        ring.append(c + cdir * r_mid)
    # build via custom tube-like rings (elliptical tube: wider axially)
    verts = []
    for k in range(n_major):
        ang = TAU * k / n_major
        cdir = u * math.cos(ang) + v * math.sin(ang)
        for j in range(n_minor):
            b = TAU * j / n_minor
            rr = r_tube * math.cos(b)
            ww = width * 0.5 * math.sin(b)
            verts.append(tuple(c + cdir * (r_mid + rr * 0.92) + ax * (ww * 0.96 + 0.0)))
    faces = []
    for k in range(n_major):
        k2 = (k + 1) % n_major
        for j in range(n_minor):
            j2 = (j + 1) % n_minor
            faces.append((k * n_minor + j, k * n_minor + j2, k2 * n_minor + j2, k2 * n_minor + j))
    B.add_raw(verts, faces, mat_tire, smooth=True)
    # dark inner well + rim dish both sides
    for s in (-1, 1):
        B.cyl(c + ax * (s * width * 0.02), c + ax * (s * width * 0.22), r_in * 1.03, 'Trim', segs=28)
        p0 = c + ax * (s * width * 0.16)
        p1 = c + ax * (s * width * 0.34)
        B.cyl(p0, p1, r_in * 0.80, mat_rim, r1=r_in * 0.68, segs=24)
        B.cyl(p1 - ax * (s * 0.02), p1 + ax * (s * 0.05), r_in * 0.40, mat_hub, r1=r_in * 0.32, segs=18)
    # spokes as 5 bars across the dish (decorative)
    for s in (-1, 1):
        for k in range(5):
            ang = TAU * k / 5 + (0.2 if s > 0 else 0.0)
            cdir = u * math.cos(ang) + v * math.sin(ang)
            p0 = c + cdir * (r_in * 0.34) + ax * (s * width * 0.37)
            p1 = c + cdir * (r_in * 0.98) + ax * (s * width * 0.33)
            B.tube([p0, p1], 0.028, mat_rim, sides=6, smooth=False)


def radial_box(B, theta, y, rad, size, mat, skew=0.0, bevel=0.012, tilt_x=0.0, tilt_z=0.0):
    """Box centred at radius rad around the Y axis (wheel axis). Local X=cirumferential, Y=axial, Z=radial."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co.x *= size[0]
        v.co.y *= size[1]
        v.co.z *= size[2]
    if bevel > 0:
        b = min(bevel, min(size) * 0.38)
        try:
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=b, segments=1, profile=0.5, affect='EDGES', clamp_overlap=True)
        except Exception:
            pass
    M = Matrix.Rotation(theta, 4, 'Y') @ Matrix.Translation((0, y, rad)) @ Matrix.Rotation(skew, 4, 'Z') @ Matrix.Rotation(tilt_x, 4, 'X')
    B.add_bm(bm, mat, smooth=False, M=M)


def build_wheel(name, R, W, Rr, lugs, lug_h, lug_w_frac, lug_len, spokes, spoke_w, dish_frac=0.29,
                skew=0.12, shoulder=True, pre_rot=0.0, bolt_count=16, rim_style='sport'):
    B = Builder(name)
    Rc = R - lug_h * 0.86
    tprof = R - Rr
    # --- tire carcass (closed revolved profile) ---
    prof = [
        (Rr * 1.005, -W * 0.40), (Rr + 0.40 * tprof, -W * 0.492), (Rc - 0.075 * tprof, -W * 0.487),
        (Rc - 0.012 * tprof, -W * 0.438), (Rc, -W * 0.33), (Rc + 0.004, 0.0), (Rc, W * 0.33),
        (Rc - 0.012 * tprof, W * 0.438), (Rc - 0.075 * tprof, W * 0.487), (Rr + 0.40 * tprof, W * 0.492),
        (Rr * 1.005, W * 0.40), (Rr * 0.94, W * 0.30), (Rr * 0.94, -W * 0.30),
    ]
    B.lathe(prof, 'Rubber', axis='y', segs=48, smooth=True, closed=True)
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
    # centre rib blocks for a chunky off-road crown
    for i in range(lugs // 2):
        th = pre_rot + TAU * i / (lugs // 2) + 0.05
        radial_box(B, th, 0.0, Rc + lug_h * 0.34, (clen * 1.1, W * 0.14, lug_h * 0.85), 'Rubber', skew=skew * 0.5, bevel=0.014)

    # --- rim barrel ---
    yb0, yb1 = W * 0.375, W * 0.365
    barrel = [(Rr * 0.955, -yb0), (Rr * 1.005, -yb0 + 0.012), (Rr * 1.005, -yb0 + 0.05), (Rr * 0.945, -yb0 + 0.075),
              (Rr * 0.945, yb1 - 0.075), (Rr * 1.005, yb1 - 0.05), (Rr * 1.005, yb1 - 0.012), (Rr * 0.955, yb1),
              (Rr * 0.90, yb1), (Rr * 0.90, -yb0)]
    B.lathe(barrel, 'Rim', axis='y', segs=44, smooth=True, closed=True)
    # inner barrel visible between spokes (dark recessed lip)
    B.lathe([(Rr * 0.955, -W * 0.05), (Rr * 0.955, W * 0.05), (Rr * 0.90, W * 0.05), (Rr * 0.90, -W * 0.05)],
            'Brake', axis='y', segs=36, smooth=True, closed=True)
    # brake disc
    B.cyl(P(0, -0.035, 0), P(0, 0.035, 0), Rr * 0.74, 'Brake', segs=36)
    B.lathe([(Rr * 0.74, -0.04), (Rr * 0.74, 0.04), (Rr * 0.70, 0.04), (Rr * 0.70, -0.04)], 'Brake', axis='y', segs=36, closed=True, smooth=False)
    # caliper (top-rear side)
    ca = math.radians(140)
    B.box(center=(math.cos(ca) * Rr * 0.62, 0.0, math.sin(ca) * Rr * 0.62), size=(Rr * 0.28, W * 0.16, Rr * 0.34),
          mat='Chrome', bevel=0.02, rot=(0, -ca, 0))
    # --- spokes + hub (both sides) ---
    for s in (-1, 1):
        y_hub = s * W * 0.10
        y_face = s * W * dish_frac
        y_lip = s * W * 0.355
        for k in range(spokes):
            a = TAU * k / spokes + (0.0 if s > 0 else TAU / spokes * 0.5) + pre_rot
            r0 = 0.085
            r1 = Rr * 0.945
            # spoke follows the dish: inner end near hub plane, outer end at lip plane
            p0 = Vector((math.cos(a) * r0, y_hub + s * W * 0.06, math.sin(a) * r0))
            p1 = Vector((math.cos(a) * r1, y_lip - s * W * 0.02, math.sin(a) * r1))
            # flat bar oriented radially with slight taper look (two segments)
            mid = (p0 + p1) * 0.5
            length = (p1 - p0).length
            # orientation: local X radial, local Y axial, local Z tangential
            xdir = Vector((math.cos(a), 0, math.sin(a)))
            zdir = Vector((-math.sin(a), 0, math.cos(a)))
            ydir = xdir.cross(zdir) * -1.0
            # ydir should be +Y or -Y; build orthonormal basis directly
            ydir = Vector((0, 1, 0))
            M = Matrix(((xdir.x, ydir.x, zdir.x, mid.x), (xdir.y, ydir.y, zdir.y, mid.y), (xdir.z, ydir.z, zdir.z, mid.z), (0, 0, 0, 1)))
            bm = bmesh.new()
            bmesh.ops.create_cube(bm, size=1.0)
            for v in bm.verts:
                v.co.x *= length
                v.co.y *= W * 0.115
                v.co.z *= spoke_w * (1.25 if k % 2 == 0 and rim_style == 'split' else 1.0)
            try:
                bmesh.ops.bevel(bm, geom=list(bm.edges), offset=min(0.014, spoke_w * 0.3), segments=1, profile=0.5, affect='EDGES', clamp_overlap=True)
            except Exception:
                pass
            B.add_bm(bm, 'Rim', smooth=False, M=M)
        # outer accent ring / lip
        B.lathe([(Rr * 0.945, y_lip - 0.015), (Rr * 1.008, y_lip - 0.015), (Rr * 1.008, y_lip + 0.025), (Rr * 0.945, y_lip + 0.025)],
                'Rim', axis='y', segs=44, smooth=True, closed=True)
        # beadlock ring
        bring_y = s * W * 0.383
        B.lathe([(Rr * 0.935, bring_y - 0.028), (Rr * 0.99, bring_y - 0.034), (Rr * 1.045, bring_y - 0.02),
                 (Rr * 1.05, bring_y + 0.012), (Rr * 0.985, bring_y + 0.028), (Rr * 0.93, bring_y + 0.022)],
                'Chrome', axis='y', segs=44, smooth=True, closed=True)
        for k in range(bolt_count):
            ba = TAU * k / bolt_count + pre_rot
            bx, bz = math.cos(ba) * Rr * 0.975, math.sin(ba) * Rr * 0.975
            B.cyl(P(bx, bring_y + s * 0.005, bz), P(bx, bring_y + s * 0.045, bz), 0.0145, 'Chrome', segs=8)
        # hub + centre cap + lug nuts
        B.cyl(P(0, y_hub - s * W * 0.04, 0), P(0, y_face + s * W * 0.10, 0), 0.098, 'Chrome', r1=0.078, segs=20)
        B.cyl(P(0, y_face + s * W * 0.08, 0), P(0, y_face + s * W * 0.155, 0), 0.058, 'Chrome', r1=0.044, segs=16)
        for k in range(5):
            ba = TAU * k / 5 + 0.3
            bx, bz = math.cos(ba) * 0.088, math.sin(ba) * 0.088
            B.cyl(P(bx, y_face + s * W * 0.02, bz), P(bx, y_face + s * W * 0.085, bz), 0.018, 'Chrome', segs=6)
    return B.finalize(weighted=False)


# ============================================================================
#  DUNE REAPER - Baja Trophy Truck
# ============================================================================
def build_dune_reaper():
    B = Builder('SM_DuneReaper')
    FA, RA, TH, R = 1.55, -1.50, 0.92, 0.46

    # --- ladder frame & skid plates ---
    for s in (-1, 1):
        B.box(center=(-0.02, s * 0.44, -0.20), size=(4.25, 0.085, 0.12), mat='Trim', bevel=0.015)
        B.box(center=(0.0, s * 0.44, 0.02), size=(3.2, 0.06, 0.30), mat='Trim', bevel=0.01)
    for x in (-1.95, -1.0, -0.15, 0.75, 1.55, 2.05):
        B.box(center=(x, 0, -0.20), size=(0.09, 0.86, 0.09), mat='Trim', bevel=0.012)
    B.box(center=(1.32, 0, -0.305), size=(1.55, 1.02, 0.045), mat='Chrome', bevel=0.02, rot=(0, 0.10, 0))
    B.box(center=(-1.42, 0, -0.29), size=(1.15, 0.95, 0.045), mat='Trim', bevel=0.02)

    # --- main bodywork: nose + hood + cab lower ---
    B.ring_loft([
        (2.14, 0.58, 0.52, 0.115, 0.42, 0.05, 0.06),
        (1.98, 0.84, 0.78, 0.02, 0.55, 0.06, 0.08),
        (1.55, 0.94, 0.90, -0.03, 0.72, 0.06, 0.10),
        (1.00, 0.98, 0.93, -0.05, 0.85, 0.06, 0.10),
        (0.56, 0.99, 0.94, -0.05, 0.91, 0.06, 0.10),
        (0.30, 1.00, 0.96, -0.05, 0.93, 0.06, 0.10),
        (-0.92, 1.00, 0.96, -0.05, 0.95, 0.06, 0.10),
        (-1.06, 0.96, 0.92, -0.04, 0.92, 0.06, 0.10),
    ], 'Paint')
    # dark lower sill / underbody strip
    for s in (-1, 1):
        B.box(center=(-0.15, s * 0.985, 0.05), size=(1.35, 0.06, 0.16), mat='Trim', bevel=0.02)
        B.box(center=(-0.15, s * 1.0, 0.78), size=(1.45, 0.02, 0.035), mat='Trim', bevel=0.006)

    # --- front fascia ---
    B.box(center=(2.125, 0, 0.255), size=(0.075, 1.02, 0.25), mat='Black', bevel=0.02, rot=(0, 0.06, 0))
    for z in (0.19, 0.245, 0.30):
        B.box(center=(2.165, 0, z), size=(0.025, 0.92, 0.025), mat='Chrome', bevel=0.008, rot=(0, 0.06, 0))
    # center badge bar
    B.box(center=(2.17, 0, 0.345), size=(0.03, 0.34, 0.055), mat='Decal', bevel=0.01)
    # LED headlight pods with chrome bezels
    for y in (-0.43, -0.145, 0.145, 0.43):
        B.cyl(P(2.10, y, 0.36), P(2.155, y, 0.36), 0.098, 'Chrome', segs=20)
        B.cyl(P(2.15, y, 0.36), P(2.205, y, 0.36), 0.072, 'Headlight', segs=20)
    # amber corner markers
    for s in (-1, 1):
        B.box(center=(2.05, s * 0.66, 0.36), size=(0.07, 0.13, 0.05), mat='Tail', bevel=0.012, rot=(0, 0, s * 0.35))
    # hood scoop + intake mouth
    B.ring_loft([
        (1.78, 0.20, 0.14, 0.515, 0.585, 0.03, 0.03),
        (1.52, 0.30, 0.24, 0.665, 0.80, 0.04, 0.045),
        (1.15, 0.34, 0.28, 0.745, 0.90, 0.04, 0.05),
        (0.78, 0.32, 0.26, 0.815, 0.955, 0.04, 0.05),
    ], 'Secondary')
    B.box(center=(1.755, 0, 0.548), size=(0.05, 0.27, 0.065), mat='Black', bevel=0.012, rot=(0, 0.24, 0))
    B.box(center=(1.75, 0, 0.552), size=(0.06, 0.20, 0.015), mat='Chrome', bevel=0.004, rot=(0, 0.24, 0))
    # hood vents
    for s in (-1, 1):
        for k in range(3):
            B.box(center=(1.02 + k * 0.10, s * 0.55, 0.865 - k * 0.018), size=(0.045, 0.30, 0.022), mat='Black',
                  bevel=0.008, rot=(0, 0.19, 0))
        # hood pins
        B.cyl(P(1.82, s * 0.64, 0.585), P(1.835, s * 0.64, 0.61), 0.026, 'Chrome', segs=10)
    # hood centre racing stripes (Decal)
    for y in (-0.13, 0.13):
        B.box(center=(1.28, y, 0.795), size=(1.25, 0.075, 0.012), mat='Decal', bevel=0.0, rot=(0, 0.19, 0))
    # subtle hood ridge lines
    for s in (-1, 1):
        B.box(center=(1.30, s * 0.70, 0.70), size=(1.15, 0.035, 0.028), mat='Paint', bevel=0.012, rot=(0, 0.19, 0))

    # --- front fenders ---
    for s in (-1, 1):
        y0, y1 = (0.64, 1.17) if s > 0 else (-1.17, -0.64)
        B.arch(cx=FA, cz=0.0, r_in=0.545, r_out=0.56, y0=y0 * 0.86, y1=y1 * 0.93, a0=-12, a1=192, mat='Black', steps=22, taper=0.05)
        B.arch(cx=FA, cz=0.0, r_in=0.555, r_out=0.69, y0=y0, y1=y1, a0=-12, a1=192, mat='Paint', steps=26, taper=0.30)
        # fender side vent slats behind front wheel
        for k in range(3):
            B.box(center=(0.84 - k * 0.06, s * 1.00, 0.50), size=(0.045, 0.035, 0.22), mat='Black', bevel=0.01, rot=(0.35, 0, 0))
        # fender bolt strip (decal accent)
        B.box(center=(1.55, s * 1.155, 0.30), size=(0.85, 0.02, 0.05), mat='Decal', bevel=0.008, rot=(0, 0, 0))

    # --- rear fenders ---
    for s in (-1, 1):
        y0, y1 = (0.60, 1.22) if s > 0 else (-1.22, -0.60)
        B.arch(cx=RA, cz=0.0, r_in=0.585, r_out=0.60, y0=y0 * 0.86, y1=y1 * 0.93, a0=-4, a1=185, mat='Black', steps=22, taper=0.05)
        B.arch(cx=RA, cz=0.0, r_in=0.595, r_out=0.745, y0=y0, y1=y1, a0=-4, a1=185, mat='Paint', steps=26, taper=0.28)
        B.box(center=(RA, s * 1.205, 0.20), size=(0.95, 0.02, 0.05), mat='Decal', bevel=0.008)

    # --- greenhouse (glass block + painted structure) ---
    B.ring_loft([
        (0.56, 0.90, 0.82, 0.90, 0.955, 0.03, 0.02),
        (0.10, 0.90, 0.70, 0.90, 1.47, 0.05, 0.09),
        (-0.80, 0.90, 0.71, 0.90, 1.50, 0.05, 0.09),
        (-1.02, 0.86, 0.73, 0.90, 1.40, 0.05, 0.08),
    ], 'Glass')
    # inner dark cabin core so glass looks deep (not needed, glass is dark) - roof panel
    B.ring_loft([
        (0.115, 0.70, 0.60, 1.455, 1.495, 0.03, 0.03),
        (0.06, 0.71, 0.64, 1.455, 1.535, 0.035, 0.035),
        (-0.80, 0.72, 0.65, 1.455, 1.54, 0.035, 0.035),
        (-0.86, 0.70, 0.62, 1.455, 1.50, 0.03, 0.03),
    ], 'Paint')
    # A / B / C pillars & roof rails
    for s in (-1, 1):
        B.tube([(0.545, s * 0.895, 0.915), (0.115, s * 0.705, 1.495)], 0.042, 'Paint', sides=8)
        B.tube([(0.56, s * 0.90, 0.93), (0.10, s * 0.69, 1.52)], 0.028, 'Trim', sides=6)
        B.tube([(0.10, s * 0.715, 1.485), (-0.82, s * 0.73, 1.52)], 0.038, 'Paint', sides=8)
        B.box(center=(-0.28, s * 0.855, 1.20), size=(0.11, 0.07, 0.56), mat='Paint', bevel=0.025, rot=(0, 0.0, -s * 0.06))
        B.tube([(-0.83, s * 0.725, 1.49), (-1.01, s * 0.865, 0.925)], 0.062, 'Paint', sides=8)
        # C pillar sail fill panel
        B.box(center=(-0.93, s * 0.875, 1.22), size=(0.13, 0.07, 0.42), mat='Paint', bevel=0.03, rot=(0, -0.42, s * 0.05))
        # beltline trim
        B.box(center=(-0.2, s * 0.905, 0.925), size=(1.5, 0.045, 0.05), mat='Trim', bevel=0.015)
        # mirrors
        B.tube([(0.40, s * 0.93, 1.02), (0.44, s * 1.07, 1.03)], 0.022, 'Trim', sides=6)
        B.box(center=(0.46, s * 1.12, 1.05), size=(0.10, 0.16, 0.13), mat='Paint', bevel=0.035)
        B.box(center=(0.405, s * 1.12, 1.05), size=(0.015, 0.13, 0.10), mat='Chrome', bevel=0.006)
    # windshield header bar + cowl
    B.tube([(0.10, -0.70, 1.475), (0.10, 0.70, 1.475)], 0.04, 'Paint', sides=8)
    B.box(center=(0.565, 0, 0.93), size=(0.09, 1.62, 0.045), mat='Trim', bevel=0.015)
    # wipers
    for y in (-0.35, 0.2):
        B.tube([(0.565, y, 0.965), (0.36, y + 0.25, 1.16)], 0.012, 'Trim', sides=5)

    # --- roof light bar ---
    B.tube([(0.20, -0.66, 1.585), (0.20, 0.66, 1.585)], 0.032, 'Chrome', sides=8)
    for y in (-0.52, 0.52):
        B.tube([(0.20, y, 1.585), (0.24, y, 1.50)], 0.025, 'Trim', sides=6)
    for y in (-0.50, -0.30, -0.10, 0.10, 0.30, 0.50):
        B.box(center=(0.27, y, 1.61), size=(0.15, 0.16, 0.105), mat='Trim', bevel=0.03)
        B.cyl(P(0.34, y, 1.61), P(0.365, y, 1.61), 0.062, 'Headlight', segs=18)
        B.cyl(P(0.32, y, 1.61), P(0.35, y, 1.61), 0.074, 'Chrome', segs=18)
    B.box(center=(0.27, 0, 1.662), size=(0.10, 1.18, 0.02), mat='Paint', bevel=0.01)

    # --- roof accessories ---
    B.box(center=(-0.26, 0, 1.555), size=(0.48, 0.52, 0.075), mat='Secondary', bevel=0.03)
    for s in (-1, 1):
        B.box(center=(-0.55, s * 0.50, 1.55), size=(0.22, 0.07, 0.04), mat='Trim', bevel=0.012)
    B.tube([(-0.68, 0.55, 1.52), (-0.80, 0.62, 2.25)], 0.011, 'Trim', sides=5, radii=[0.016, 0.007])
    B.tube([(-0.52, -0.60, 1.52), (-0.64, -0.68, 2.05)], 0.011, 'Trim', sides=5, radii=[0.015, 0.007])

    # --- doors: racing stripes, number roundel, handles ---
    for s in (-1, 1):
        # white lower stripe
        B.box(center=(-0.12, s * 1.005, 0.47), size=(1.15, 0.014, 0.11), mat='Decal', rot=(0, 0.10, 0))
        B.box(center=(-0.12, s * 1.007, 0.33), size=(1.15, 0.014, 0.045), mat='Decal', rot=(0, 0.10, 0))
        # number roundel
        B.cyl(P(-0.18, s * 0.995, 0.66), P(-0.18, s * 1.012, 0.66), 0.185, 'Decal', segs=28)
        B.cyl(P(-0.18, s * 1.008, 0.66), P(-0.18, s * 1.018, 0.66), 0.155, 'Paint', segs=28)
        # "07" bars on the roundel
        B.box(center=(-0.225, s * 1.022, 0.66), size=(0.05, 0.008, 0.17), mat='Decal', bevel=0.006)
        B.box(center=(-0.135, s * 1.022, 0.66), size=(0.05, 0.008, 0.17), mat='Decal', bevel=0.006, rot=(0, 0.25, 0))
        # door handle + grab bar
        B.box(center=(-0.62, s * 1.005, 0.82), size=(0.16, 0.035, 0.045), mat='Chrome', bevel=0.015)
        B.tube([(-0.05, s * 1.0, 0.86), (-0.95, s * 1.0, 0.86)], 0.014, 'Trim', sides=6)
        # rock slider side steps
        B.tube([(0.62, s * 1.02, -0.22), (-0.88, s * 1.02, -0.22)], 0.055, 'Cage', sides=8)
        for x in (0.35, -0.25, -0.80):
            B.tube([(x, s * 1.02, -0.22), (x, s * 0.90, -0.10)], 0.035, 'Cage', sides=6)

    # --- rear bed cage & cargo ---
    B.box(center=(-1.56, 0, 0.32), size=(1.06, 1.48, 0.06), mat='Trim', bevel=0.02)
    for s in (-1, 1):
        # bed side panels
        B.box(center=(-1.58, s * 0.90, 0.60), size=(1.04, 0.085, 0.50), mat='Paint', bevel=0.035, rot=(0, 0.03, 0))
        B.tube([(-1.06, s * 0.915, 0.86), (-2.08, s * 0.93, 0.83)], 0.048, 'Paint', sides=8)
        # roll cage tubes
        B.tube([(-0.96, s * 0.80, 1.42), (-1.28, s * 0.84, 1.02), (-1.95, s * 0.88, 0.95)], 0.048, 'Cage', sides=8)
        B.tube([(-0.96, s * 0.86, 0.93), (-1.28, s * 0.86, 1.04)], 0.04, 'Cage', sides=8)
        B.tube([(-1.28, s * 0.86, 1.04), (-2.02, s * 0.90, 0.84)], 0.04, 'Cage', sides=8)
        B.tube([(-1.95, s * 0.88, 0.95), (-1.95, s * 0.90, 0.84)], 0.04, 'Cage', sides=8)
        # vertical bed supports from cage down to bumper
        B.tube([(-2.02, s * 0.83, 0.84), (-2.12, s * 0.82, 0.20)], 0.04, 'Cage', sides=8)
    # cage cross braces
    B.tube([(-1.28, -0.84, 1.03), (-1.28, 0.84, 1.03)], 0.042, 'Cage', sides=8)
    B.tube([(-1.95, -0.88, 0.95), (-1.95, 0.88, 0.95)], 0.042, 'Cage', sides=8)
    B.tube([(-1.28, -0.84, 1.03), (-1.95, 0.88, 0.95)], 0.034, 'Cage', sides=6)
    B.tube([(-1.28, 0.84, 1.03), (-1.95, -0.88, 0.95)], 0.034, 'Cage', sides=6)
    B.tube([(-0.96, 0.80, 1.42), (-0.96, -0.80, 1.42)], 0.042, 'Cage', sides=8)

    # fuel cell behind cab
    B.box(center=(-1.13, 0, 0.62), size=(0.24, 1.42, 0.52), mat='Chrome', bevel=0.05)
    for y in (-0.50, -0.17, 0.17, 0.50):
        B.box(center=(-1.13, y, 0.62), size=(0.265, 0.06, 0.56), mat='Trim', bevel=0.015)
    for y in (-0.3, 0.3):
        B.cyl(P(-1.13, y, 0.88), P(-1.13, y, 0.93), 0.055, 'Chrome', segs=14)

    # spare wheels in bed (mounted at an angle, facing rearward)
    spare_wheel(B, (-1.47, -0.40, 0.66), (-0.98, 0.0, 0.18), r_out=0.41, r_in=0.235, width=0.28)
    spare_wheel(B, (-1.47, 0.40, 0.66), (-0.98, 0.0, 0.18), r_out=0.41, r_in=0.235, width=0.28)
    # ratchet straps over spares
    for y in (-0.40, 0.40):
        B.box(center=(-1.35, y, 1.075), size=(0.05, 0.10, 0.025), mat='Secondary', bevel=0.008, rot=(0, 0.18, 0))

    # tailgate
    B.box(center=(-2.105, 0, 0.57), size=(0.075, 1.72, 0.44), mat='Paint', bevel=0.035)
    for s in (-1, 1):
        B.box(center=(-2.15, s * 0.60, 0.68), size=(0.035, 0.38, 0.075), mat='Tail', bevel=0.02)
        B.box(center=(-2.15, s * 0.86, 0.62), size=(0.04, 0.07, 0.28), mat='Tail', bevel=0.02)
    B.box(center=(-2.155, 0, 0.44), size=(0.035, 1.05, 0.18), mat='Secondary', bevel=0.02)
    B.box(center=(-2.18, 0, 0.44), size=(0.02, 0.42, 0.07), mat='Decal', bevel=0.006)

    # --- bumpers, bull bar, exhausts ---
    B.box(center=(2.235, 0, 0.09), size=(0.13, 1.66, 0.15), mat='Trim', bevel=0.035)
    B.tube([(2.23, -0.55, 0.14), (2.19, -0.49, 0.50), (2.19, 0.49, 0.50), (2.23, 0.55, 0.14)], 0.036, 'Cage', sides=8)
    B.tube([(2.19, -0.49, 0.50), (2.19, 0.0, 0.31), (2.19, 0.49, 0.50)], 0.028, 'Cage', sides=6)
    for s in (-1, 1):
        B.box(center=(2.22, s * 0.72, 0.10), size=(0.09, 0.09, 0.18), mat='Chrome', bevel=0.025)
        B.tube([(2.16, s * 0.30, -0.06), (2.25, s * 0.30, -0.11), (2.27, s * 0.30, -0.02)], 0.028, 'Chrome', sides=8)
    B.box(center=(-2.18, 0, 0.08), size=(0.13, 1.86, 0.17), mat='Trim', bevel=0.035)
    for s in (-1, 1):
        B.cyl(P(-2.17, s * 0.46, 0.02), P(-2.27, s * 0.46, 0.0), 0.062, 'Chrome', segs=12)
        B.box(center=(-2.26, s * 0.72, 0.08), size=(0.08, 0.10, 0.16), mat='Chrome', bevel=0.02)
        # side exit exhausts behind cab
        B.tube([(0.30, s * 0.50, -0.22), (-0.84, s * 0.54, -0.22), (-1.00, s * 0.78, -0.12), (-1.10, s * 1.03, 0.0)],
               0.052, 'Chrome', sides=10)
        B.tube([(-0.78, s * 0.545, -0.16), (-0.90, s * 0.56, 0.02)], 0.036, 'Chrome', sides=8)

    # --- suspension & drivetrain (visible underneath) ---
    for (ax, front) in ((FA, True), (RA, False)):
        for s in (-1, 1):
            hub = P(ax, s * 0.80, -0.02)
            # lower & upper A-arms
            B.tube([P(ax + 0.30, s * 0.40, -0.24), hub + P(0, 0, -0.08), P(ax - 0.30, s * 0.40, -0.24)], 0.038, 'Trim', sides=8)
            B.tube([P(ax + 0.22, s * 0.44, 0.10), hub + P(0, 0, 0.13), P(ax - 0.22, s * 0.44, 0.10)], 0.03, 'Trim', sides=8)
            # hub carrier
            B.box(center=(ax, s * 0.79, -0.02), size=(0.11, 0.10, 0.30), mat='Accent', bevel=0.03)
            # steering/suspension tie rod
            B.tube([P(ax - 0.26, s * 0.36, -0.16), P(ax, s * 0.76, -0.06)], 0.022, 'Chrome', sides=6)
            # coilover spring shock
            coilover(B, P(ax + (0.22 if front else -0.20), s * 0.52, 0.50), P(ax, s * 0.77, -0.15), 'Accent', 'Chrome',
                     r=0.036, spring_r=0.072, turns=7, wire=0.014)
            # limit strap
            B.tube([P(ax + 0.05, s * 0.50, 0.24), P(ax + 0.10, s * 0.76, -0.20)], 0.014, 'Secondary', sides=5)
    # axles / half shafts
    B.tube([P(RA, -0.76, -0.04), P(RA + 0.02, 0.0, -0.08), P(RA, 0.76, -0.04)], 0.05, 'Trim', sides=8)
    B.sphere(P(RA + 0.02, 0, -0.08), 0.155, 'Accent', subdiv=2, scale=(1.0, 1.1, 0.9))
    for s in (-1, 1):
        B.tube([P(RA + 0.02, s * 0.14, -0.08), P(RA, s * 0.76, -0.04)], 0.034, 'Chrome', sides=8)
        B.tube([P(0.30, s * 0.22, -0.20), P(FA - 0.05, s * 0.76, -0.05)], 0.028, 'Trim', sides=6)
    # front diff + steering rack
    B.sphere(P(1.22, 0, -0.20), 0.11, 'Accent', subdiv=2, scale=(1.0, 1.2, 0.85))
    B.box(center=(FA - 0.16, 0, -0.18), size=(0.10, 0.86, 0.06), mat='Chrome', bevel=0.015)

    obj = B.finalize(weighted=True)
    return obj


# ============================================================================
#  RIDGE BREAKER - Rally Raid 4x4
# ============================================================================
def build_ridge_breaker():
    B = Builder('SM_RidgeBreaker')
    FA, RA, TH, R = 1.62, -1.58, 0.98, 0.50

    # --- chassis rails & skid plates ---
    for s in (-1, 1):
        B.box(center=(0.0, s * 0.46, -0.24), size=(4.45, 0.09, 0.13), mat='Trim', bevel=0.015)
    for x in (-2.05, -1.1, -0.1, 0.9, 1.7, 2.1):
        B.box(center=(x, 0, -0.24), size=(0.09, 0.90, 0.09), mat='Trim', bevel=0.012)
    B.box(center=(1.32, 0, -0.37), size=(1.65, 1.12, 0.05), mat='Chrome', bevel=0.025, rot=(0, 0.12, 0))
    B.box(center=(-1.50, 0, -0.35), size=(1.1, 1.05, 0.05), mat='Chrome', bevel=0.02, rot=(0, -0.10, 0))

    # --- main body shell: boxy rally-raid wagon ---
    B.ring_loft([
        (2.24, 0.80, 0.72, 0.02, 0.62, 0.07, 0.08),     # front bumper lip
        (2.16, 0.95, 0.88, -0.06, 0.80, 0.07, 0.10),    # nose
        (1.90, 1.00, 0.94, -0.10, 0.98, 0.07, 0.12),    # front of hood
        (1.15, 1.02, 0.96, -0.12, 1.05, 0.07, 0.12),    # hood mid
        (0.72, 1.03, 0.98, -0.12, 1.08, 0.07, 0.12),    # cowl
        (0.20, 1.04, 1.00, -0.12, 1.10, 0.07, 0.12),    # front doors
        (-0.86, 1.05, 1.00, -0.12, 1.12, 0.07, 0.12),   # rear doors
        (-1.86, 1.03, 0.97, -0.12, 1.10, 0.07, 0.12),   # rear quarter
        (-2.16, 0.96, 0.90, -0.08, 1.02, 0.07, 0.12),   # tailgate
        (-2.26, 0.84, 0.78, 0.02, 0.94, 0.06, 0.10),    # rear bumper lip
    ], 'Paint')

    # greenhouse glass block
    B.ring_loft([
        (0.74, 0.96, 0.90, 1.06, 1.115, 0.04, 0.03),
        (0.42, 0.96, 0.82, 1.06, 1.76, 0.05, 0.10),
        (-1.72, 0.96, 0.82, 1.06, 1.78, 0.05, 0.10),
        (-2.09, 0.93, 0.84, 1.06, 1.70, 0.05, 0.09),
    ], 'Glass')
    # roof panel
    B.ring_loft([
        (0.44, 0.83, 0.72, 1.75, 1.80, 0.03, 0.035),
        (0.37, 0.84, 0.78, 1.75, 1.845, 0.035, 0.04),
        (-1.68, 0.84, 0.79, 1.75, 1.855, 0.035, 0.04),
        (-1.76, 0.82, 0.76, 1.75, 1.80, 0.03, 0.035),
        (-2.02, 0.82, 0.78, 1.62, 1.69, 0.03, 0.03),
    ], 'Paint')

    # pillars / roof rails
    for s in (-1, 1):
        B.tube([(0.73, s * 0.965, 1.085), (0.42, s * 0.825, 1.79)], 0.05, 'Paint', sides=8)         # A pillar
        B.tube([(0.43, s * 0.835, 1.79), (-1.72, s * 0.835, 1.805)], 0.045, 'Paint', sides=8)       # roof rail
        B.box(center=(-0.22, s * 0.955, 1.42), size=(0.12, 0.075, 0.66), mat='Paint', bevel=0.03)   # B pillar
        B.box(center=(-0.94, s * 0.955, 1.42), size=(0.12, 0.075, 0.66), mat='Paint', bevel=0.03)   # C pillar
        B.box(center=(-1.68, s * 0.955, 1.42), size=(0.14, 0.08, 0.66), mat='Paint', bevel=0.035)  # D pillar
        B.tube([(-1.72, s * 0.84, 1.80), (-2.08, s * 0.89, 1.67)], 0.05, 'Paint', sides=8)
        # beltline trim
        B.box(center=(-0.65, s * 1.005, 1.085), size=(2.55, 0.045, 0.055), mat='Trim', bevel=0.015)
        # side stripe livery (Decal), two-tone dynamic slashes
        B.box(center=(-0.32, s * 1.043, 0.82), size=(2.0, 0.012, 0.20), mat='Decal', rot=(0, -0.035, 0))
        B.box(center=(-0.52, s * 1.045, 0.62), size=(1.55, 0.012, 0.075), mat='Decal', rot=(0, -0.035, 0))
        B.box(center=(-1.55, s * 1.03, 0.80), size=(0.62, 0.012, 0.26), mat='Secondary', rot=(0, 0.04, 0))
        # door seams
        for x in (0.10, -0.60, -1.28):
            B.box(center=(x, s * 1.04, 0.48), size=(0.022, 0.012, 0.98), mat='Trim')
        # door handles
        for x in (-0.38, -1.06):
            B.box(center=(x, s * 1.05, 0.95), size=(0.16, 0.035, 0.05), mat='Chrome', bevel=0.015)
        # number roundel on front door
        B.cyl(P(-0.10, s * 1.04, 0.55), P(-0.10, s * 1.056, 0.55), 0.205, 'Decal', segs=28)
        B.cyl(P(-0.10, s * 1.05, 0.55), P(-0.10, s * 1.064, 0.55), 0.168, 'Paint', segs=28)
        B.box(center=(-0.145, s * 1.068, 0.55), size=(0.05, 0.008, 0.19), mat='Decal', bevel=0.006)
        B.box(center=(-0.05, s * 1.068, 0.55), size=(0.05, 0.008, 0.19), mat='Decal', bevel=0.006, rot=(0, 0.22, 0))
        # mirrors
        B.tube([(0.56, s * 0.98, 1.20), (0.60, s * 1.14, 1.22)], 0.024, 'Trim', sides=6)
        B.box(center=(0.62, s * 1.20, 1.24), size=(0.11, 0.18, 0.15), mat='Secondary', bevel=0.035)
        B.box(center=(0.56, s * 1.20, 1.24), size=(0.015, 0.15, 0.115), mat='Chrome', bevel=0.006)
        # rock slider / side step
        B.tube([(0.85, s * 1.06, -0.24), (-1.05, s * 1.06, -0.24)], 0.06, 'Cage', sides=10)
        B.box(center=(-0.10, s * 1.075, -0.20), size=(1.75, 0.20, 0.035), mat='Trim', bevel=0.012)
        for x in (0.65, 0.1, -0.45, -0.92):
            B.tube([(x, s * 1.04, -0.18), (x, s * 0.88, -0.12)], 0.036, 'Cage', sides=6)

    # --- front fenders ---
    for s in (-1, 1):
        y0, y1 = (0.64, 1.20) if s > 0 else (-1.20, -0.64)
        B.arch(cx=FA, cz=0.0, r_in=0.585, r_out=0.60, y0=y0 * 0.88, y1=y1 * 0.94, a0=-14, a1=194, mat='Black', steps=22, taper=0.04)
        B.arch(cx=FA, cz=0.0, r_in=0.595, r_out=0.75, y0=y0, y1=y1, a0=-14, a1=194, mat='Paint', steps=26, taper=0.26)
        # fender vent grille behind front arch
        B.box(center=(0.86, s * 1.035, 0.58), size=(0.24, 0.035, 0.28), mat='Trim', bevel=0.025)
        for k in range(4):
            B.box(center=(0.86, s * 1.058, 0.47 + k * 0.07), size=(0.20, 0.012, 0.028), mat='Chrome', bevel=0.008)
        B.box(center=(FA, s * 1.195, 0.42), size=(0.84, 0.02, 0.055), mat='Decal', bevel=0.008)

    # --- rear fenders ---
    for s in (-1, 1):
        y0, y1 = (0.62, 1.26) if s > 0 else (-1.26, -0.62)
        B.arch(cx=RA, cz=0.0, r_in=0.635, r_out=0.65, y0=y0 * 0.88, y1=y1 * 0.94, a0=-10, a1=190, mat='Black', steps=22, taper=0.04)
        B.arch(cx=RA, cz=0.0, r_in=0.645, r_out=0.805, y0=y0, y1=y1, a0=-10, a1=190, mat='Paint', steps=26, taper=0.25)
        B.box(center=(RA, s * 1.25, 0.34), size=(0.90, 0.02, 0.055), mat='Decal', bevel=0.008)
        # mud flaps
        B.box(center=(RA - 0.72, s * 1.05, -0.16), size=(0.035, 0.34, 0.42), mat='Rubber', bevel=0.015)

    # --- front end: grille, headlights, bumper, winch ---
    B.box(center=(2.17, 0, 0.44), size=(0.08, 1.10, 0.40), mat='Black', bevel=0.03, rot=(0, 0.05, 0))
    for k in range(4):
        B.box(center=(2.215, 0, 0.295 + k * 0.095), size=(0.035, 1.02, 0.038), mat='Chrome', bevel=0.012, rot=(0, 0.05, 0))
    # round headlights in squared bezels
    for s in (-1, 1):
        B.box(center=(2.175, s * 0.72, 0.50), size=(0.09, 0.30, 0.24), mat='Secondary', bevel=0.035)
        B.cyl(P(2.20, s * 0.72, 0.50), P(2.245, s * 0.72, 0.50), 0.088, 'Chrome', segs=22)
        B.cyl(P(2.24, s * 0.72, 0.50), P(2.275, s * 0.72, 0.50), 0.068, 'Headlight', segs=22)
        B.box(center=(2.215, s * 0.70, 0.245), size=(0.07, 0.22, 0.055), mat='Tail', bevel=0.018)
        # amber corner lights
        B.box(center=(2.09, s * 0.945, 0.47), size=(0.06, 0.07, 0.18), mat='Tail', bevel=0.018, rot=(0, 0, s * 0.15))
    # front bumper + bull bar
    B.box(center=(2.33, 0, 0.30), size=(0.20, 1.86, 0.22), mat='Trim', bevel=0.05)
    B.box(center=(2.34, 0, 0.10), size=(0.26, 1.30, 0.06), mat='Chrome', bevel=0.02)
    B.tube([(2.43, -0.60, 0.38), (2.40, -0.44, 0.86), (2.40, 0.44, 0.86), (2.43, 0.60, 0.38)], 0.045, 'Cage', sides=8)
    B.tube([(2.40, -0.44, 0.86), (2.44, 0, 0.62), (2.40, 0.44, 0.86)], 0.036, 'Cage', sides=6)
    for s in (-1, 1):
        B.tube([(2.42, s * 0.33, 0.38), (2.41, s * 0.33, 0.80)], 0.036, 'Cage', sides=6)
        B.box(center=(2.43, s * 0.76, 0.30), size=(0.07, 0.14, 0.22), mat='Tail', bevel=0.02)
        B.tube([(2.37, s * 0.42, 0.05), (2.47, s * 0.42, -0.02), (2.49, s * 0.42, 0.10)], 0.03, 'Chrome', sides=8)
    # winch
    B.cyl(P(2.30, -0.22, 0.42), P(2.30, 0.22, 0.42), 0.085, 'Chrome', segs=18)
    for y in (-0.24, 0.24):
        B.box(center=(2.30, y, 0.42), size=(0.22, 0.05, 0.24), mat='Secondary', bevel=0.025)

    # --- hood details ---
    B.ring_loft([
        (1.86, 0.46, 0.36, 0.985, 1.04, 0.03, 0.04),
        (1.60, 0.56, 0.46, 1.02, 1.12, 0.04, 0.045),
        (1.10, 0.58, 0.48, 1.055, 1.155, 0.04, 0.045),
        (0.82, 0.54, 0.44, 1.075, 1.14, 0.04, 0.04),
    ], 'Paint')
    # hood vents
    for s in (-1, 1):
        B.box(center=(1.35, s * 0.68, 1.08), size=(0.48, 0.20, 0.035), mat='Trim', bevel=0.02, rot=(s * 0.12, 0.05, 0))
        for k in range(4):
            B.box(center=(1.13 + k * 0.115, s * 0.68, 1.092), size=(0.035, 0.16, 0.02), mat='Chrome', bevel=0.008, rot=(s * 0.12, 0.05, 0))
        B.box(center=(1.35, s * 0.36, 1.108), size=(0.95, 0.045, 0.014), mat='Decal', rot=(0, 0.045, 0))
    # wipers
    for y in (-0.42, 0.22):
        B.tube([(0.79, y, 1.10), (0.58, y + 0.28, 1.42)], 0.014, 'Trim', sides=5)

    # --- roof rack with light bar, spare, recovery boards ---
    for s in (-1, 1):
        B.tube([(0.26, s * 0.70, 1.90), (-1.45, s * 0.70, 1.90)], 0.038, 'Cage', sides=8)
        B.tube([(0.26, s * 0.70, 1.90), (0.20, s * 0.74, 1.84)], 0.032, 'Cage', sides=6)
        for x in (-1.45, 0.26):
            B.tube([(x, s * 0.70, 1.90), (x, s * 0.78, 1.84)], 0.032, 'Cage', sides=6)
        B.tube([(0.26, s * 0.62, 1.99), (-1.45, s * 0.62, 1.99)], 0.035, 'Cage', sides=8)
        for x in (-1.45, -0.85, -0.25, 0.26):
            B.tube([(x, s * 0.70, 1.90), (x, s * 0.62, 1.99)], 0.03, 'Cage', sides=6)
    for x in (-1.45, -0.85, -0.25, 0.26):
        B.tube([(x, -0.63, 1.985), (x, 0.63, 1.985)], 0.032, 'Cage', sides=8)
    # light bar at rack front
    B.box(center=(0.32, 0, 2.07), size=(0.12, 1.36, 0.13), mat='Trim', bevel=0.035)
    for y in (-0.48, -0.24, 0.0, 0.24, 0.48):
        B.cyl(P(0.38, y, 2.07), P(0.405, y, 2.07), 0.075, 'Headlight', segs=18)
        B.cyl(P(0.365, y, 2.07), P(0.39, y, 2.07), 0.09, 'Chrome', segs=18)
    for s in (-1, 1):
        B.tube([(0.30, s * 0.58, 1.93), (0.32, s * 0.58, 2.03)], 0.03, 'Cage', sides=6)
    # roof cargo: recovery boards (Decal) + spare wheel lying flat + box
    B.box(center=(-0.55, 0.40, 1.92), size=(0.95, 0.34, 0.05), mat='Decal', bevel=0.02, rot=(0, 0.02, 0.10))
    for k in range(5):
        B.box(center=(-0.92 + k * 0.18, 0.40, 1.95), size=(0.045, 0.36, 0.03), mat='Secondary', bevel=0.01, rot=(0, 0.02, 0.10))
    spare_wheel(B, (-0.65, -0.28, 1.95), (0, 0, 1), r_out=0.40, r_in=0.235, width=0.28)
    B.box(center=(-1.22, -0.30, 1.94), size=(0.34, 0.42, 0.16), mat='Secondary', bevel=0.035)
    B.tube([(-1.42, -0.62, 1.92), (-1.52, -0.66, 2.50)], 0.013, 'Trim', sides=5, radii=[0.018, 0.008])

    # --- A-pillar snorkel (right side = +Y) ---
    B.tube([(0.78, 1.04, 0.95), (0.78, 1.07, 1.35), (0.62, 1.03, 1.78), (0.56, 1.01, 1.93)], 0.055, 'Trim', sides=10)
    B.box(center=(0.57, 1.01, 1.99), size=(0.20, 0.12, 0.13), mat='Secondary', bevel=0.035)
    B.box(center=(0.665, 1.01, 1.99), size=(0.03, 0.09, 0.09), mat='Black', bevel=0.01)

    # --- rear end: tail lights, spare wheel, roof spoiler, bumper ---
    for s in (-1, 1):
        B.box(center=(-2.20, s * 0.80, 0.66), size=(0.055, 0.20, 0.42), mat='Tail', bevel=0.025)
        B.box(center=(-2.20, s * 0.80, 0.42), size=(0.055, 0.20, 0.09), mat='Secondary', bevel=0.02)
        B.box(center=(-2.24, s * 0.66, 0.20), size=(0.13, 0.09, 0.16), mat='Chrome', bevel=0.025)
    B.box(center=(-2.31, 0, 0.22), size=(0.18, 1.90, 0.22), mat='Trim', bevel=0.05)
    B.box(center=(-2.33, 0, 0.05), size=(0.22, 1.20, 0.06), mat='Chrome', bevel=0.02)
    # tailgate spare wheel (upright, facing rear)
    spare_wheel(B, (-2.31, 0.05, 0.74), (-1, 0, 0), r_out=0.42, r_in=0.24, width=0.29)
    B.tube([(-2.20, 0.05, 0.40), (-2.47, 0.05, 0.78)], 0.04, 'Trim', sides=8)
    # rear roof spoiler
    B.box(center=(-1.88, 0, 1.88), size=(0.42, 1.72, 0.075), mat='Secondary', bevel=0.03, rot=(0, 0.22, 0))
    for s in (-1, 1):
        B.box(center=(-1.86, s * 0.86, 1.81), size=(0.34, 0.05, 0.16), mat='Secondary', bevel=0.02, rot=(0, 0.22, s * 0.12))
    # roof scoop
    B.box(center=(-0.30, 0, 1.88), size=(0.46, 0.48, 0.075), mat='Secondary', bevel=0.03)

    # rear side ladder (left = -Y)
    for x in (-1.50, -1.24):
        B.tube([(x, -1.035, 1.02), (x, -1.0, 1.86)], 0.025, 'Cage', sides=6)
    for k in range(5):
        z = 1.14 + k * 0.16
        B.tube([(-1.50, -1.03 + k * 0.008, z), (-1.24, -1.03 + k * 0.008, z)], 0.02, 'Cage', sides=6)

    # side exhaust (left side, ahead of rear wheel)
    B.cyl(P(-0.72, -1.04, -0.14), P(-0.72, -1.24, -0.14), 0.07, 'Chrome', segs=14)

    # --- suspension & axles ---
    for (ax, front) in ((FA, True), (RA, False)):
        for s in (-1, 1):
            hub = P(ax, s * 0.84, -0.02)
            B.tube([P(ax + 0.32, s * 0.42, -0.27), hub + P(0, 0, -0.09), P(ax - 0.32, s * 0.42, -0.27)], 0.042, 'Trim', sides=8)
            B.tube([P(ax + 0.22, s * 0.48, 0.14), hub + P(0, 0, 0.15), P(ax - 0.22, s * 0.48, 0.14)], 0.034, 'Trim', sides=8)
            B.box(center=(ax, s * 0.83, -0.02), size=(0.12, 0.11, 0.34), mat='Accent', bevel=0.03)
            B.tube([P(ax - 0.25, s * 0.38, -0.18), P(ax, s * 0.80, -0.05)], 0.024, 'Chrome', sides=6)
            coilover(B, P(ax + (0.20 if front else -0.22), s * 0.56, 0.60), P(ax, s * 0.80, -0.17), 'Decal', 'Chrome',
                     r=0.042, spring_r=0.080, turns=8, wire=0.016)
    B.tube([P(FA, -0.80, -0.04), P(FA + 0.02, 0, -0.08), P(FA, 0.80, -0.04)], 0.055, 'Trim', sides=8)
    B.sphere(P(FA + 0.02, 0, -0.08), 0.16, 'Accent', subdiv=2, scale=(1.0, 1.05, 0.9))
    B.tube([P(RA, -0.80, -0.04), P(RA - 0.02, 0, -0.08), P(RA, 0.80, -0.04)], 0.055, 'Trim', sides=8)
    B.sphere(P(RA - 0.02, 0, -0.08), 0.17, 'Accent', subdiv=2, scale=(1.0, 1.05, 0.9))
    for s in (-1, 1):
        B.tube([P(FA + 0.02, s * 0.15, -0.08), P(FA, s * 0.80, -0.04)], 0.036, 'Chrome', sides=8)
        B.tube([P(RA - 0.02, s * 0.15, -0.08), P(RA, s * 0.80, -0.04)], 0.036, 'Chrome', sides=8)
        B.cyl(P(0.45, s * 0.36, -0.30), P(-1.0, s * 0.36, -0.30), 0.055, 'Chrome', segs=12)
    B.box(center=(FA - 0.18, 0, -0.20), size=(0.11, 0.92, 0.065), mat='Chrome', bevel=0.018)
    # fuel filler on rear quarter
    B.cyl(P(-1.55, 1.05, 0.92), P(-1.55, 1.085, 0.92), 0.085, 'Chrome', segs=18)

    obj = B.finalize(weighted=True)
    return obj


# ============================================================================
#  SAND VIPER - Mid-engine Dune Buggy
# ============================================================================
def build_sand_viper():
    B = Builder('SM_SandViper')
    FA, RA, TH, R = 1.35, -1.30, 0.86, 0.44

    # --- tubular space frame ---
    # lower rails
    for s in (-1, 1):
        B.tube([(1.95, s * 0.24, -0.05), (1.42, s * 0.42, -0.20), (0.4, s * 0.46, -0.24), (-0.8, s * 0.46, -0.24),
                (-1.55, s * 0.42, -0.18)], 0.052, 'Cage', sides=10)
        B.tube([(1.42, s * 0.42, -0.20), (1.35, s * 0.78, -0.10)], 0.04, 'Cage', sides=8)
        B.tube([(0.4, s * 0.46, -0.24), (0.75, s * 0.82, -0.12)], 0.04, 'Cage', sides=8)
        # upper side rails around cockpit opening / side pods
        B.tube([(0.86, s * 0.62, 0.34), (0.45, s * 0.68, 0.42), (-0.20, s * 0.70, 0.46), (-0.78, s * 0.66, 0.40)], 0.045, 'Paint', sides=10)
        # roll hoop
        B.tube([(0.34, s * 0.56, 0.44), (0.13, s * 0.48, 1.18), (-0.05, s * 0.44, 1.20)], 0.05, 'Paint', sides=10)
        B.tube([(-0.60, s * 0.46, 1.06), (-0.74, s * 0.50, 0.58)], 0.042, 'Paint', sides=8)
        # rear subframe / engine cradle tubes
        B.tube([(-0.74, s * 0.50, 0.58), (-1.08, s * 0.52, 0.36), (-1.55, s * 0.44, 0.26)], 0.045, 'Cage', sides=8)
        B.tube([(-0.95, s * 0.50, 0.06), (-1.30, s * 0.80, -0.08)], 0.042, 'Cage', sides=8)
        B.tube([(-1.30, s * 0.42, 0.28), (-1.56, s * 0.60, 0.58), (-1.72, s * 0.66, 0.92)], 0.04, 'Cage', sides=8)
        # diagonal braces in side pods
        B.tube([(0.50, s * 0.67, 0.42), (0.12, s * 0.47, 1.14)], 0.035, 'Paint', sides=8)
        # front shock tower braces
        B.tube([(1.38, s * 0.44, 0.0), (1.20, s * 0.47, 0.33), (1.08, s * 0.34, 0.30)], 0.04, 'Cage', sides=8)
        B.tube([(1.38, s * 0.44, 0.0), (1.08, s * 0.34, 0.30)], 0.032, 'Cage', sides=6)
    # cross members
    for x, z, r, y in ((1.78, -0.08, 0.04, 0.42), (1.42, -0.20, 0.042, 0.42), (0.4, -0.24, 0.045, 0.42), (-0.8, -0.24, 0.045, 0.42),
                       (-1.55, -0.18, 0.042, 0.42), (1.20, 0.33, 0.036, 0.44), (0.24, 1.13, 0.032, 0.50), (-0.68, 1.04, 0.04, 0.50)):
        B.tube([(x, -y, z), (x, y, z)], r, 'Cage' if x < 0.9 else 'Paint', sides=8)
    B.tube([(1.42, -0.42, -0.20), (1.42, 0.0, -0.20), (1.42, 0.42, -0.20)], 0.04, 'Cage', sides=8)

    # --- nose cone / front bodywork ---
    B.ring_loft([
        (2.00, 0.16, 0.10, -0.02, 0.09, 0.03, 0.02),
        (1.86, 0.34, 0.24, -0.07, 0.19, 0.05, 0.045),
        (1.58, 0.55, 0.44, -0.13, 0.34, 0.06, 0.07),
        (1.22, 0.68, 0.56, -0.16, 0.48, 0.06, 0.09),
        (0.88, 0.72, 0.62, -0.16, 0.58, 0.06, 0.10),
        (0.66, 0.74, 0.66, -0.16, 0.64, 0.06, 0.10),
    ], 'Paint')
    # front splitter / canards
    B.box(center=(1.90, 0, -0.085), size=(0.72, 1.36, 0.04), mat='Carbon', bevel=0.02, rot=(0, 0.08, 0))
    B.box(center=(2.16, 0, -0.055), size=(0.18, 1.28, 0.035), mat='Carbon', bevel=0.015, rot=(0, 0.10, 0))
    for s in (-1, 1):
        B.tube([(2.22, s * 0.55, -0.06), (2.30, s * 0.72, -0.045), (2.16, s * 0.86, -0.04)], 0.014, 'Carbon', sides=5)
        # canards (dive planes)
        B.box(center=(1.99, s * 0.72, 0.02), size=(0.22, 0.26, 0.025), mat='Carbon', bevel=0.012, rot=(s * 0.25, 0.18, s * 0.35))
        B.box(center=(1.93, s * 0.80, 0.095), size=(0.15, 0.19, 0.022), mat='Carbon', bevel=0.01, rot=(s * 0.25, 0.22, s * 0.35))
    # front nostrils / cooling ducts (black, flush on hood slope)
    for s in (-1, 1):
        B.box(center=(1.67, s * 0.255, 0.328), size=(0.28, 0.21, 0.035), mat='Black', bevel=0.025, rot=(0, 0.325, 0))
        for k in range(3):
            B.box(center=(1.59 + k * 0.075, s * 0.255, 0.352 - k * 0.025), size=(0.022, 0.17, 0.02), mat='Chrome', bevel=0.006, rot=(0, 0.325, 0))
    # slim LED headlight strips set into the nose flanks
    for s in (-1, 1):
        B.box(center=(1.845, s * 0.415, 0.215), size=(0.12, 0.25, 0.05), mat='Black', bevel=0.02, rot=(s * 0.24, 0.40, s * 0.42))
        B.box(center=(1.852, s * 0.418, 0.228), size=(0.11, 0.21, 0.022), mat='Headlight', bevel=0.008, rot=(s * 0.24, 0.40, s * 0.42))
    # center stripe + logo bar
    B.box(center=(1.40, 0, 0.43), size=(1.15, 0.09, 0.016), mat='Decal', rot=(0, 0.24, 0))
    B.box(center=(1.40, 0.17, 0.425), size=(1.15, 0.03, 0.016), mat='Decal', rot=(0, 0.24, 0))
    B.box(center=(1.40, -0.17, 0.425), size=(1.15, 0.03, 0.016), mat='Decal', rot=(0, 0.24, 0))
    B.box(center=(1.94, 0, 0.115), size=(0.03, 0.20, 0.06), mat='Decal', bevel=0.01, rot=(0, 0.34, 0))

    # --- front fenders ---
    for s in (-1, 1):
        y0, y1 = (0.58, 1.02) if s > 0 else (-1.02, -0.58)
        B.arch(cx=FA, cz=0.0, r_in=0.505, r_out=0.52, y0=y0 * 0.88, y1=y1 * 0.93, a0=-10, a1=190, mat='Black', steps=22, taper=0.05)
        B.arch(cx=FA, cz=0.0, r_in=0.515, r_out=0.615, y0=y0, y1=y1, a0=-10, a1=190, mat='Paint', steps=26, taper=0.36)

    # --- cockpit canopy ---
    B.ring_loft([
        (0.76, 0.56, 0.52, 0.42, 0.50, 0.03, 0.03),
        (0.52, 0.58, 0.40, 0.42, 0.92, 0.04, 0.09),
        (0.05, 0.60, 0.37, 0.42, 1.09, 0.04, 0.10),
        (-0.42, 0.60, 0.38, 0.42, 1.06, 0.04, 0.10),
        (-0.68, 0.56, 0.40, 0.42, 0.84, 0.04, 0.08),
        (-0.80, 0.50, 0.40, 0.42, 0.56, 0.03, 0.04),
    ], 'Glass')
    # canopy frame / roof spine
    for s in (-1, 1):
        B.tube([(0.76, s * 0.55, 0.44), (0.52, s * 0.40, 0.93), (0.05, s * 0.375, 1.085), (-0.42, s * 0.385, 1.055),
                (-0.68, s * 0.40, 0.84), (-0.80, s * 0.42, 0.55)], 0.032, 'Carbon', sides=8)
    B.tube([(0.05, 0, 1.10), (-0.42, 0, 1.075)], 0.028, 'Carbon', sides=6)
    # roof scoop
    B.ring_loft([
        (0.34, 0.14, 0.10, 0.955, 1.00, 0.025, 0.025),
        (0.05, 0.20, 0.17, 1.085, 1.20, 0.03, 0.035),
        (-0.42, 0.19, 0.16, 1.065, 1.17, 0.03, 0.035),
        (-0.58, 0.15, 0.13, 0.96, 1.06, 0.025, 0.03),
    ], 'Paint')
    B.box(center=(0.335, 0, 0.985), size=(0.035, 0.19, 0.06), mat='Black', bevel=0.012, rot=(0, 0.16, 0))
    # canopy door cut line + hinge details
    for s in (-1, 1):
        B.box(center=(0.10, s * 0.575, 0.72), size=(0.38, 0.03, 0.035), mat='Chrome', bevel=0.012, rot=(0, 0.0, 0))
        # A pillar mirrors / cameras
        B.tube([(0.64, s * 0.58, 0.76), (0.68, s * 0.80, 0.78)], 0.02, 'Carbon', sides=6)
        B.box(center=(0.70, s * 0.84, 0.79), size=(0.09, 0.11, 0.085), mat='Paint', bevel=0.03)

    # --- side pods with intakes ---
    for s in (-1, 1):
        yc = s * 0.69
        # main pod slab: rotated to follow body taper
        B.box(center=(-0.05, yc, 0.40), size=(1.42, 0.30, 0.34), mat='Paint', bevel=0.09, rot=(s * 0.12, 0, 0))
        B.box(center=(-0.72, yc - s * 0.015, 0.42), size=(0.30, 0.27, 0.26), mat='Paint', bevel=0.08, rot=(s * 0.12, 0, 0))
        # big side air intake (black mouth facing forward) with chrome splitter
        B.box(center=(0.52, yc + s * 0.012, 0.43), size=(0.24, 0.27, 0.24), mat='Black', bevel=0.05, rot=(s * 0.10, -0.20, 0))
        B.box(center=(0.64, yc + s * 0.012, 0.43), size=(0.035, 0.25, 0.035), mat='Chrome', bevel=0.012, rot=(s * 0.10, -0.20, 0))
        B.box(center=(0.52, yc + s * 0.012, 0.50), size=(0.035, 0.25, 0.035), mat='Chrome', bevel=0.012, rot=(s * 0.10, -0.20, 0))
        # decal stripe + number on side pod
        B.box(center=(-0.10, yc + s * 0.157, 0.42), size=(0.88, 0.012, 0.10), mat='Decal', rot=(0, 0, 0))
        B.box(center=(-0.10, yc + s * 0.162, 0.30), size=(0.72, 0.012, 0.035), mat='Decal')
        B.cyl(P(-0.28, yc + s * 0.150, 0.52), P(-0.28, yc + s * 0.172, 0.52), 0.145, 'Decal', segs=24)
        B.cyl(P(-0.28, yc + s * 0.160, 0.52), P(-0.28, yc + s * 0.180, 0.52), 0.118, 'Paint', segs=24)
        B.box(center=(-0.31, yc + s * 0.184, 0.52), size=(0.035, 0.008, 0.13), mat='Decal', bevel=0.004)
        B.box(center=(-0.25, yc + s * 0.184, 0.52), size=(0.035, 0.008, 0.13), mat='Decal', bevel=0.004, rot=(0, 0.25, 0))
        # cooling gill slats on pod top/rear
        for k in range(4):
            B.box(center=(-0.50 - k * 0.07, yc - s * 0.02, 0.565), size=(0.035, 0.20, 0.03), mat='Black', bevel=0.012, rot=(s * 0.14, 0.25, 0))
        # pod lower skirt in carbon
        B.box(center=(-0.05, yc + s * 0.02, 0.245), size=(1.44, 0.26, 0.07), mat='Carbon', bevel=0.03, rot=(s * 0.12, 0, 0))

    # --- rear fenders ---
    for s in (-1, 1):
        y0, y1 = (0.55, 1.06) if s > 0 else (-1.06, -0.55)
        B.arch(cx=RA, cz=0.0, r_in=0.49, r_out=0.505, y0=y0 * 0.88, y1=y1 * 0.93, a0=0, a1=180, mat='Black', steps=22, taper=0.05)
        B.arch(cx=RA, cz=0.0, r_in=0.50, r_out=0.62, y0=y0, y1=y1, a0=0, a1=180, mat='Paint', steps=26, taper=0.32)

    # --- engine bay & exhaust ---
    # deck lid (sloping louvered panel behind canopy)
    B.ring_loft([
        (-0.72, 0.48, 0.44, 0.52, 0.72, 0.03, 0.04),
        (-1.00, 0.50, 0.42, 0.40, 0.64, 0.035, 0.05),
        (-1.48, 0.50, 0.40, 0.32, 0.56, 0.035, 0.05),
        (-1.64, 0.44, 0.36, 0.34, 0.48, 0.03, 0.04),
    ], 'Carbon')
    for k in range(6):
        B.box(center=(-0.96 - k * 0.105, 0, 0.60 - k * 0.042), size=(0.035, 0.62, 0.022), mat='Black', bevel=0.008, rot=(0, 0.20, 0))
    # engine block + intake trumpets + coil packs visible through open rear
    B.box(center=(-1.36, 0, 0.27), size=(0.62, 0.56, 0.34), mat='Chrome', bevel=0.05)
    B.box(center=(-1.36, 0, 0.46), size=(0.42, 0.40, 0.10), mat='Secondary', bevel=0.03)
    for s in (-1, 1):
        for k in range(3):
            x = -1.20 - k * 0.16
            B.cyl(P(x, s * 0.16, 0.48), P(x, s * 0.20, 0.66), 0.042, 'Chrome', r1=0.058, segs=14)
            B.cyl(P(x, s * 0.20, 0.66), P(x, s * 0.215, 0.705), 0.075, 'Chrome', r1=0.08, segs=16)
            B.cyl(P(x, s * 0.20, 0.665), P(x, s * 0.205, 0.675), 0.045, 'Black', segs=12)
    # twin exhaust headers curving up & out the back
    for s in (-1, 1):
        B.tube([(-1.10, s * 0.30, 0.16), (-1.50, s * 0.36, 0.12), (-1.74, s * 0.42, 0.22), (-1.86, s * 0.46, 0.46),
                (-1.88, s * 0.48, 0.62)], 0.055, 'Chrome', sides=12)
        B.cyl(P(-1.86, s * 0.475, 0.56), P(-1.89, s * 0.485, 0.68), 0.032, 'Black', segs=10)

    # --- rear wing ---
    B.box(center=(-1.76, 0, 1.17), size=(0.46, 1.70, 0.055), mat='Carbon', bevel=0.025, rot=(0, 0.16, 0))
    B.box(center=(-1.93, 0, 1.22), size=(0.10, 1.70, 0.035), mat='Paint', bevel=0.015, rot=(0, 0.42, 0))
    for s in (-1, 1):
        # wing endplates
        B.box(center=(-1.82, s * 0.87, 1.13), size=(0.62, 0.035, 0.36), mat='Paint', bevel=0.035, rot=(0, 0.10, 0))
        B.box(center=(-1.90, s * 0.875, 1.25), size=(0.28, 0.045, 0.07), mat='Decal', bevel=0.02, rot=(0, 0.14, 0))
        # wing pylons (swan neck)
        B.tube([(-1.68, s * 0.42, 0.92), (-1.74, s * 0.42, 1.18), (-1.72, s * 0.42, 1.26), (-1.60, s * 0.42, 1.22)], 0.04, 'Cage', sides=8)
        B.tube([(-1.35, s * 0.40, 0.74), (-1.70, s * 0.42, 0.96)], 0.036, 'Cage', sides=8)
    # wing decal strip
    B.box(center=(-1.755, 0, 1.205), size=(0.40, 0.28, 0.012), mat='Decal', bevel=0.004, rot=(0, 0.16, 0))

    # --- rear diffuser + bumper ---
    B.box(center=(-1.72, 0, 0.11), size=(0.42, 1.28, 0.045), mat='Carbon', bevel=0.02, rot=(0, -0.30, 0))
    for y in (-0.52, -0.26, 0.0, 0.26, 0.52):
        B.box(center=(-1.78, y, 0.15), size=(0.34, 0.028, 0.17), mat='Carbon', bevel=0.012, rot=(0, -0.30, 0))
    # rear tail lights + rain light
    for s in (-1, 1):
        B.box(center=(-1.70, s * 0.56, 0.42), size=(0.05, 0.24, 0.055), mat='Tail', bevel=0.02)
    B.box(center=(-1.72, 0, 0.34), size=(0.04, 0.10, 0.10), mat='Tail', bevel=0.02)
    # rear bumper bar
    B.tube([(-1.78, -0.62, 0.20), (-1.80, -0.30, 0.17), (-1.80, 0.30, 0.17), (-1.78, 0.62, 0.20)], 0.042, 'Cage', sides=8)

    # --- suspension (long-travel double wishbones, coilovers) ---
    for (ax, front) in ((FA, True), (RA, False)):
        for s in (-1, 1):
            hub = P(ax, s * 0.77, -0.02)
            B.tube([P(ax + 0.30, s * 0.36, -0.18), hub + P(0, 0, -0.07), P(ax - 0.30, s * 0.36, -0.18)], 0.032, 'Cage', sides=8)
            B.tube([P(ax + 0.23, s * 0.38, 0.13), hub + P(0, 0, 0.14), P(ax - 0.23, s * 0.38, 0.13)], 0.028, 'Cage', sides=8)
            B.box(center=(ax, s * 0.76, -0.02), size=(0.10, 0.09, 0.28), mat='Accent', bevel=0.028)
            coilover(B, P(ax + (0.02 if front else -0.10), s * 0.47, 0.36 if front else 0.46), P(ax, s * 0.72, -0.14), 'Decal', 'Chrome',
                     r=0.03, spring_r=0.060, turns=7, wire=0.012)
            B.tube([P(ax - 0.22, s * 0.34, -0.12), P(ax, s * 0.70, -0.03)], 0.02, 'Chrome', sides=6)
    # front steering rack + rear half shafts
    B.box(center=(FA - 0.14, 0, -0.17), size=(0.08, 0.80, 0.055), mat='Chrome', bevel=0.015)
    B.tube([P(FA, -0.72, -0.04), P(FA - 0.06, 0, -0.11), P(FA, 0.72, -0.04)], 0.03, 'Chrome', sides=8)
    B.tube([P(RA, -0.72, -0.04), P(RA, 0, -0.05), P(RA, 0.72, -0.04)], 0.036, 'Trim', sides=8)
    B.box(center=(RA, 0, 0.04), size=(0.30, 0.24, 0.22), mat='Trim', bevel=0.04)
    # front and rear crash structures
    B.tube([(2.02, -0.20, -0.06), (2.28, 0, -0.04), (2.02, 0.20, -0.06)], 0.03, 'Carbon', sides=6)

    obj = B.finalize(weighted=True)
    return obj


def main():
    clear_scene()
    os.makedirs(MESH_DIR, exist_ok=True)
    os.makedirs(RENDER_DIR, exist_ok=True)

    # --- wheels ---
    wheels = [
        build_wheel('SM_Wheel_Dune', R=0.46, W=0.36, Rr=0.27, lugs=30, lug_h=0.052, lug_w_frac=0.235, lug_len=0.80,
                    spokes=6, spoke_w=0.085, dish_frac=0.29, skew=0.16, shoulder=True, bolt_count=18, rim_style='split'),
        build_wheel('SM_Wheel_Ridge', R=0.50, W=0.385, Rr=0.295, lugs=32, lug_h=0.056, lug_w_frac=0.24, lug_len=0.80,
                    spokes=8, spoke_w=0.072, dish_frac=0.25, skew=0.10, shoulder=True, bolt_count=20, rim_style='sport'),
        build_wheel('SM_Wheel_Viper', R=0.44, W=0.40, Rr=0.255, lugs=26, lug_h=0.048, lug_w_frac=0.255, lug_len=0.84,
                    spokes=10, spoke_w=0.052, dish_frac=0.34, skew=0.24, shoulder=True, bolt_count=16, rim_style='sport', pre_rot=0.1),
    ]

    # --- bodies ---
    dune = build_dune_reaper()
    ridge = build_ridge_breaker()
    viper = build_sand_viper()

    # previews first (paint with default colours)
    studio_render(os.path.join(RENDER_DIR, 'Preview_DuneReaper.png'), [dune], direction=(0.80, 0.55, 0.28), res=(1280, 720), samples=28,
                  ground_z=-0.46, focal=58, distance=11.2, target=(0.0, 0.0, 0.10))
    studio_render(os.path.join(RENDER_DIR, 'Preview_RidgeBreaker.png'), [ridge], direction=(0.80, 0.55, 0.28), res=(1280, 720), samples=28,
                  ground_z=-0.50, focal=58, distance=12.2, target=(0.0, 0.0, 0.20))
    studio_render(os.path.join(RENDER_DIR, 'Preview_SandViper.png'), [viper], direction=(0.80, 0.55, 0.26), res=(1280, 720), samples=28,
                  ground_z=-0.44, focal=58, distance=10.8, target=(0.0, 0.0, 0.12))
    # space wheels out for the preview render only
    for w, xoff in zip(wheels, (-1.05, 0.0, 1.05)):
        w.location.x = xoff
    bpy.context.view_layer.update()
    studio_render(os.path.join(RENDER_DIR, 'Preview_Wheels.png'), wheels, direction=(0.35, 0.90, 0.20), res=(1440, 480), samples=24,
                  ground_z=-0.52, focal=64, distance=11.0, target=(-0.05, 0.0, -0.04))
    for w in wheels:
        w.location.x = 0.0
    bpy.context.view_layer.update()

    save_blend(os.path.join(ROOT, 'ArtSource', 'Blender', 'Vehicles.blend'))

    for obj in [dune, ridge, viper] + wheels:
        export_fbx(obj, os.path.join(MESH_DIR, obj.name + '.fbx'))
    print('[FuelRace] vehicles done')


if __name__ == '__main__':
    main()