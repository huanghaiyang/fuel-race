"""FUEL: AFTERBURN - procedural modelling toolkit for Blender (headless).

All models are authored with +X forward, +Z up, units in metres.
Wheel assets are centred on the origin with the axle along Y.
World props sit on the ground plane (z = 0).
"""
import bpy
import bmesh
import math
import os
import random
from mathutils import Vector, Matrix, Euler, noise

TAU = math.pi * 2.0
UV_SIGN_PREFIX = ('signbanner', 'signboard', 'signsponsor', 'signcrowd', 'signcheck', 'signstripe', 'signflag')


def is_uv_sign_name(n):
    n = (n or '').lower()
    return any(n.startswith(p) for p in UV_SIGN_PREFIX)

# ----------------------------------------------------------------------------
#  Preview material palette (matches UE palette keys so renders preview reality)
# ----------------------------------------------------------------------------
PREVIEW_COLORS = {
    # world
    'rock': (0.46, 0.255, 0.13), 'rockcap': (0.80, 0.86, 0.95), 'snow': (0.80, 0.86, 0.95),
    'neon': (1.0, 0.24, 0.02), 'light': (1.0, 0.9, 0.72), 'glow': (1.0, 0.24, 0.02),
    'metal': (0.14, 0.15, 0.17), 'steel': (0.14, 0.15, 0.17), 'rust': (0.275, 0.068, 0.018),
    'concrete': (0.33, 0.31, 0.27), 'white': (0.82, 0.82, 0.78), 'glass': (0.04, 0.08, 0.14),
    'solar': (0.03, 0.06, 0.12), 'yellow': (0.86, 0.56, 0.02), 'fabric': (0.42, 0.16, 0.05),
    'tarp': (0.42, 0.16, 0.05), 'tire': (0.015, 0.015, 0.017), 'rubber': (0.02, 0.02, 0.022),
    'cable': (0.03, 0.03, 0.035), 'foliage': (0.04, 0.16, 0.05), 'pine': (0.04, 0.16, 0.05),
    'cactus': (0.075, 0.22, 0.065), 'scrub': (0.10, 0.19, 0.06), 'trunk': (0.115, 0.058, 0.025),
    'wood': (0.115, 0.058, 0.025),
    # sinai props
    'plaster': (0.78, 0.64, 0.44), 'terracotta': (0.56, 0.25, 0.12), 'palm': (0.12, 0.30, 0.09),
    'awn': (0.82, 0.78, 0.68),
    # vehicles
    'paint': (1.0, 0.25, 0.02), 'secondary': (0.065, 0.07, 0.075), 'accent': (0.12, 0.125, 0.13),
    'decal': (0.86, 0.86, 0.82), 'trim': (0.022, 0.024, 0.027), 'plastic': (0.03, 0.032, 0.035),
    'black': (0.015, 0.015, 0.017), 'carbon': (0.03, 0.032, 0.036), 'cage': (0.035, 0.037, 0.04),
    'chrome': (0.62, 0.63, 0.66), 'headlight': (1.0, 0.93, 0.78), 'tail': (1.0, 0.035, 0.015),
    'rim': (0.58, 0.58, 0.6), 'hub': (0.62, 0.63, 0.66), 'brake': (0.21, 0.20, 0.19),
    'under': (0.02, 0.02, 0.022), 'body': (1.0, 0.25, 0.02), 'window': (0.02, 0.04, 0.07),
}


def _set_in(node, name, value):
    if name in node.inputs:
        try:
            node.inputs[name].default_value = value
        except Exception:
            pass


def get_mat(name):
    key = name.lower()
    if key in bpy.data.materials:
        return bpy.data.materials[key]
    col = PREVIEW_COLORS.get(key, (0.3, 0.28, 0.24))
    m = bpy.data.materials.new(key)
    m.use_nodes = True
    b = m.node_tree.nodes.get('Principled BSDF')
    if b is None:
        b = m.node_tree.nodes.new('ShaderNodeBsdfPrincipled')
        out = m.node_tree.nodes.get('Material Output') or m.node_tree.nodes.new('ShaderNodeOutputMaterial')
        m.node_tree.links.new(b.outputs[0], out.inputs[0])
    rough, metal, emit = 0.55, 0.1, 0.0
    if key in ('glass', 'window', 'visor'):
        rough, metal = 0.06, 0.85
        col = (0.015, 0.03, 0.055)
    elif key in ('solar',):
        rough, metal = 0.1, 0.9
        col = (0.015, 0.035, 0.075)
    elif key in ('neon', 'glow', 'emissive'):
        emit = 14.0
        col = PREVIEW_COLORS['neon']
    elif key == 'light':
        emit = 9.0
    elif key == 'headlight':
        emit = 7.0
    elif key == 'tail':
        emit = 5.0
        col = (1.0, 0.035, 0.015)
    elif key in ('chrome', 'hub'):
        rough, metal = 0.14, 1.0
    elif key in ('metal', 'steel'):
        rough, metal = 0.36, 0.9
    elif key in ('paint', 'body'):
        rough, metal = 0.24, 0.55
        col = (1.0, 0.25, 0.02)
    elif key in ('rim',):
        rough, metal = 0.22, 0.92
        col = (0.62, 0.62, 0.64)
    elif key in ('brake',):
        rough, metal = 0.42, 0.86
    elif key in ('rubber', 'tire', 'black', 'under'):
        rough, metal = 0.9, 0.0
    elif key in ('trim', 'plastic', 'carbon', 'cage', 'secondary', 'accent'):
        rough, metal = 0.55, 0.25
    elif key in ('decal', 'white', 'yellow'):
        rough, metal = 0.4, 0.15
    elif key in ('rock', 'rockcap', 'snow'):
        rough, metal = 0.86, 0.0
    elif key in ('concrete',):
        rough, metal = 0.88, 0.0
    elif key in ('foliage', 'pine', 'cactus', 'scrub'):
        rough, metal = 0.78, 0.0
    elif key in ('trunk', 'wood', 'rust', 'fabric', 'tarp', 'cable'):
        rough, metal = 0.8, 0.0
    _set_in(b, 'Base Color', (*col, 1.0))
    _set_in(b, 'Metallic', metal)
    _set_in(b, 'Roughness', rough)
    _set_in(b, 'Emission Color', (*col, 1.0))
    _set_in(b, 'Emission Strength', emit)
    m.diffuse_color = (*col, 1.0)
    return m


# ----------------------------------------------------------------------------
#  Mesh builder
# ----------------------------------------------------------------------------
def _catmull_path(pts, closed, sub=3):
    """Catmull-Rom resample of a polyline (Vectors)."""
    n = len(pts)
    if n < 3:
        return pts
    def P(i):
        if closed:
            return pts[i % n]
        return pts[max(0, min(n - 1, i))]
    out = []
    segs = n if closed else n - 1
    for i in range(segs):
        p0, p1, p2, p3 = P(i - 1), P(i), P(i + 1), P(i + 2)
        for k in range(sub):
            t = k / float(sub); t2 = t * t; t3 = t2 * t
            out.append(0.5 * (2.0 * p1 + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3))
    if not closed:
        out.append(pts[-1])
    return out


class Builder:
    def __init__(self, name, hd=False):
        self.name = name
        self.hd = hd          # high-detail (hero vehicle) tessellation mode
        self.verts = []
        self.faces = []
        self.fmat = []
        self.fsmooth = []

    # -- low level ----------------------------------------------------------
    def add_raw(self, verts, faces, mat, smooth=False, M=None):
        off = len(self.verts)
        if M is not None:
            self.verts.extend(tuple(M @ Vector(v)) for v in verts)
        else:
            self.verts.extend(tuple(v) for v in verts)
        for f in faces:
            self.faces.append(tuple(off + i for i in f))
            self.fmat.append(mat)
            self.fsmooth.append(smooth)

    def add_bm(self, bm, mat, smooth=False, M=None):
        bm.verts.ensure_lookup_table()
        bm.verts.index_update()
        off = len(self.verts)
        if M is not None:
            self.verts.extend(tuple(M @ v.co) for v in bm.verts)
        else:
            self.verts.extend(tuple(v.co) for v in bm.verts)
        for f in bm.faces:
            self.faces.append(tuple(off + v.index for v in f.verts))
            self.fmat.append(mat)
            self.fsmooth.append(smooth)
        bm.free()

    @staticmethod
    def _mat(center=(0, 0, 0), rot=None, scale=None):
        M = Matrix.Translation(Vector(center))
        if rot is not None:
            M = M @ Euler(rot, 'XYZ').to_matrix().to_4x4()
        if scale is not None:
            M = M @ Matrix.Diagonal((*scale, 1.0))
        return M

    # -- primitives ---------------------------------------------------------
    def box(self, center, size, mat, bevel=0.0, segs=2, rot=None, smooth=False):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co.x *= size[0]
            v.co.y *= size[1]
            v.co.z *= size[2]
        if bevel > 0.0:
            if self.hd:
                segs = max(segs, 4 if bevel >= 0.020 else 3)
                bevel = min(max(bevel, 0.0032), min(size) * 0.42)
            b = min(bevel, min(size) * 0.42)
            try:
                bmesh.ops.bevel(bm, geom=list(bm.edges), offset=b, offset_type='OFFSET', segments=segs,
                                profile=0.5, affect='EDGES', clamp_overlap=True, loop_slide=True)
            except Exception:
                pass
        self.add_bm(bm, mat, smooth=smooth, M=self._mat(center, rot))

    def quad(self, p0, p1, p2, p3, mat, smooth=False):
        n = len(self.verts)
        self.verts += [tuple(p0), tuple(p1), tuple(p2), tuple(p3)]
        self.faces.append((n, n + 3, n + 2, n + 1))
        self.fmat.append(mat)
        self.fsmooth.append(smooth)

    def tube(self, pts, r, mat, sides=10, smooth=True, closed=False, caps=True, radii=None):
        pts = [Vector(p) for p in pts]
        n = len(pts)
        if n < 2:
            return
        if self.hd:
            if smooth:
                sides = max(sides, 16)
            if smooth and radii is None and (len(pts) >= 3 or closed):
                pts = _catmull_path(pts, closed, 3)
                n = len(pts)
        tangents = []
        for i in range(n):
            if closed:
                t = pts[(i + 1) % n] - pts[(i - 1) % n]
            elif i == 0:
                t = pts[1] - pts[0]
            elif i == n - 1:
                t = pts[-1] - pts[-2]
            else:
                t = pts[i + 1] - pts[i - 1]
            if t.length < 1e-9:
                t = Vector((1, 0, 0))
            tangents.append(t.normalized())
        t0 = tangents[0]
        a = Vector((0, 0, 1)) if abs(t0.z) < 0.9 else Vector((1, 0, 0))
        nrm = (a - t0 * a.dot(t0)).normalized()
        frames = []
        for i in range(n):
            t = tangents[i]
            if i > 0:
                nrm = nrm - t * nrm.dot(t)
                if nrm.length < 1e-6:
                    a = Vector((0, 0, 1)) if abs(t.z) < 0.9 else Vector((1, 0, 0))
                    nrm = a - t * a.dot(t)
                nrm.normalize()
            b = t.cross(nrm).normalized()
            frames.append((nrm.copy(), b))
        verts = []
        faces = []
        for i, p in enumerate(pts):
            rad = radii[i] if radii is not None else r
            nn, bb = frames[i]
            for s in range(sides):
                ang = TAU * s / sides
                verts.append(tuple(p + (nn * math.cos(ang) + bb * math.sin(ang)) * rad))
        rings = n if closed else n - 1
        for i in range(rings):
            i2 = (i + 1) % n
            for s in range(sides):
                s2 = (s + 1) % sides
                faces.append((i * sides + s, i * sides + s2, i2 * sides + s2, i2 * sides + s))
        if caps and not closed:
            c0 = len(verts)
            verts.append(tuple(pts[0]))
            c1 = len(verts)
            verts.append(tuple(pts[-1]))
            for s in range(sides):
                s2 = (s + 1) % sides
                faces.append((c0, s2, s))
                faces.append((c1, (n - 1) * sides + s, (n - 1) * sides + s2))
        self.add_raw(verts, faces, mat, smooth=smooth)

    def cyl(self, p0, p1, r0, mat, r1=None, segs=20, smooth=True, caps=True):
        if self.hd and smooth:
            segs = max(segs, 32)
        self.tube([p0, p1], r0, mat, sides=segs, smooth=smooth, caps=caps,
                  radii=[r0, r0 if r1 is None else r1])

    def lathe(self, profile, mat, axis='y', origin=(0, 0, 0), segs=36, smooth=True, closed=True,
              arc0=0.0, arc1=TAU):
        if self.hd:
            segs = max(segs, 84)
        ox, oy, oz = origin
        verts = []
        faces = []
        m = len(profile)
        full = abs((arc1 - arc0) - TAU) < 1e-6
        nseg = segs if full else segs + 1
        for k in range(nseg):
            ang = arc0 + (arc1 - arc0) * k / segs
            c, s = math.cos(ang), math.sin(ang)
            for r, h in profile:
                if axis == 'y':
                    verts.append((ox + r * c, oy + h, oz + r * s))
                elif axis == 'z':
                    verts.append((ox + r * c, oy + r * s, oz + h))
                else:
                    verts.append((ox + h, oy + r * c, oz + r * s))
        lim = m if closed else m - 1
        ring_count = segs if full else segs
        for k in range(ring_count):
            k2 = (k + 1) % nseg if full else k + 1
            for j in range(lim):
                j2 = (j + 1) % m
                faces.append((k * m + j, k * m + j2, k2 * m + j2, k2 * m + j))
        self.add_raw(verts, faces, mat, smooth=smooth)

    def loft(self, rings, mat, smooth=False, caps=True):
        """rings: list of rings, each a list of 3D points (same length)."""
        m = len(rings[0])
        verts = []
        for ring in rings:
            verts.extend(tuple(p) for p in ring)
        faces = []
        for i in range(len(rings) - 1):
            for j in range(m):
                j2 = (j + 1) % m
                faces.append((i * m + j, i * m + j2, (i + 1) * m + j2, (i + 1) * m + j))
        if caps:
            faces.append(tuple(reversed(range(m))))
            faces.append(tuple((len(rings) - 1) * m + j for j in range(m)))
        self.add_raw(verts, faces, mat, smooth=smooth)

    @staticmethod
    def ring_yz(x, hwb, hwt, zb, zt, cb=0.04, ct=0.04, yb=0.0, yt=0.0):
        """Chamfered 8-point cross-section ring in the YZ plane at station x."""
        return [
            (x, -hwb + cb + yb, zb), (x, hwb - cb + yb, zb),
            (x, hwb + yb, zb + cb), (x, hwt + yt, zt - ct),
            (x, hwt - ct + yt, zt), (x, -hwt + ct + yt, zt),
            (x, -hwt + yt, zt - ct), (x, -hwb + yb, zb + cb),
        ]

    def ring_loft(self, sections, mat, smooth=False, caps=True):
        """sections: list of tuples (x, hwb, hwt, zb, zt, cb, ct[, yb, yt])."""
        rings = []
        for s in sections:
            x, hwb, hwt, zb, zt, cb, ct = s[:7]
            yb = s[7] if len(s) > 7 else 0.0
            yt = s[8] if len(s) > 8 else 0.0
            rings.append(self.ring_yz(x, hwb, hwt, zb, zt, cb, ct, yb, yt))
        self.loft(rings, mat, smooth=smooth, caps=caps)

    def ring_loft_hd(self, sections, mat, ring_pts=32, sub=3, smooth=True, caps=True):
        """High-resolution variant of ring_loft: Catmull-Rom resamples the stations and the
        8-point cross section is smoothed into a closed ring of `ring_pts` points."""
        secs = []
        for s in sections:
            v = list(s[:9])
            while len(v) < 9:
                v.append(0.0)
            secs.append(v)
        if self.hd and sub < 3:
            sub = 3
        if self.hd and ring_pts < 32:
            ring_pts = 32
        # station interpolation (component-wise Catmull-Rom)
        ns = len(secs)
        stations = []
        for i in range(ns - 1):
            p0 = secs[max(0, i - 1)]; p1 = secs[i]; p2 = secs[i + 1]; p3 = secs[min(ns - 1, i + 2)]
            for k in range(sub):
                t = k / float(sub); t2 = t * t; t3 = t2 * t
                stations.append([0.5 * (2 * p1[c] + (-p0[c] + p2[c]) * t + (2 * p0[c] - 5 * p1[c] + 4 * p2[c] - p3[c]) * t2 + (-p0[c] + 3 * p1[c] - 3 * p2[c] + p3[c]) * t3) for c in range(9)])
        stations.append(secs[-1])
        rings = []
        for st in stations:
            x, hwb, hwt, zb, zt, cb, ct, yb, yt = st
            hwb = max(hwb, 0.002); hwt = max(hwt, 0.002)
            raw = self.ring_yz(0.0, hwb, hwt, zb, zt, cb, ct, yb, yt)
            # smooth the closed 8-point (y,z) loop
            out = []
            for k in range(ring_pts):
                f = k / float(ring_pts) * 8.0
                i1 = int(math.floor(f)) % 8
                t = f - math.floor(f)
                p0 = raw[(i1 - 1) % 8]; p1 = raw[i1]; p2 = raw[(i1 + 1) % 8]; p3 = raw[(i1 + 2) % 8]
                t2 = t * t; t3 = t2 * t
                y = 0.5 * (2 * p1[1] + (-p0[1] + p2[1]) * t + (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t2 + (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t3)
                z = 0.5 * (2 * p1[2] + (-p0[2] + p2[2]) * t + (2 * p0[2] - 5 * p1[2] + 4 * p2[2] - p3[2]) * t2 + (-p0[2] + 3 * p1[2] - 3 * p2[2] + p3[2]) * t3)
                out.append((x, y, z))
            rings.append(out)
        self.loft(rings, mat, smooth=smooth, caps=caps)

    def arch(self, cx, cz, r_in, r_out, y0, y1, a0, a1, mat, steps=24, smooth=True, taper=0.35, tilt=0.0):
        """Curved fender/arch band in XZ plane extruded across Y (y0..y1). Angles in degrees, 0=+X, 90=+Z."""
        if self.hd:
            steps = max(steps, 60)
        ring = []
        rings = []
        a0r, a1r = math.radians(a0), math.radians(a1)
        for i in range(steps + 1):
            t = i / steps
            ang = a0r + (a1r - a0r) * t
            tp = (math.sin(math.pi * t) ** 0.55) if taper > 0 else 1.0
            w = (y1 - y0) * (1.0 - taper + taper * tp)
            th = (r_out - r_in) * (1.0 - taper * 0.55 + taper * 0.55 * tp)
            yc = (y0 + y1) * 0.5
            c, s = math.cos(ang), math.sin(ang)
            # cross-section: 6-point rounded band (inner low, inner mid, outer mid, outer top, inner top ...)
            pts = []
            for rr, yy in ((r_in, yc - w * 0.5), (r_in, yc - w * 0.38), (r_in + th * 0.55, yc - w * 0.5),
                           (r_out, yc - w * 0.38), (r_out, yc + w * 0.38), (r_in + th * 0.55, yc + w * 0.5),
                           (r_in, yc + w * 0.38), (r_in, yc + w * 0.5)):
                zz = rr * s + (tilt * (rr - r_in) * math.cos(ang) if tilt else 0.0)
                pts.append((cx + rr * c, yy, cz + zz))
            rings.append(pts)
        self.loft(rings, mat, smooth=smooth, caps=True)

    def sphere(self, center, radius, mat, subdiv=2, smooth=True, scale=(1, 1, 1), rot=None, segs=None):
        if self.hd and subdiv >= 2:
            subdiv = max(subdiv, 3)
        bm = bmesh.new()
        try:
            bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=radius)
        except TypeError:
            bmesh.ops.create_icosphere(bm, subdivisions=subdiv, diameter=radius)
        M = self._mat(center, rot, scale)
        self.add_bm(bm, mat, smooth=smooth, M=M)

    # -- finalisation -------------------------------------------------------
    def finalize(self, weighted=True, sharp_angle=None):
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata(self.verts, [], self.faces)
        # material slots in first-use order
        order = []
        for m in self.fmat:
            if m not in order:
                order.append(m)
        mats = [get_mat(m) for m in order]
        for m in mats:
            mesh.materials.append(m)
        idx = {m: i for i, m in enumerate(order)}
        for i, p in enumerate(mesh.polygons):
            p.material_index = idx[self.fmat[i]]
            p.use_smooth = self.fsmooth[i]
        mesh.update()
        mesh.validate(verbose=False)
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        # consistent outward normals
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        # Triangulate n-gons (lathe/loft ring caps) and purge zero-area triangles so the UE
        # FBX/Interchange importer never rejects the mesh ("Bad MeshDescription / edges without triangles").
        ng = [f for f in bm.faces if len(f.verts) > 4]
        if ng:
            bmesh.ops.triangulate(bm, faces=ng, quad_method='BEAUTY', ngon_method='EAR_CLIP')
        # collinear runs on the ring caps make EAR_CLIP emit zero-area triangles -> drop them
        # (note: dissolve_degenerate must NOT be used here, it re-creates n-gons)
        zf = [f for f in bm.faces if f.calc_area() < 1e-8]
        if zf:
            bmesh.ops.delete(bm, geom=zf, context='FACES_ONLY')
        le = [e for e in bm.edges if not e.link_faces]
        if le:
            bmesh.ops.delete(bm, geom=le, context='EDGES')
        lv = [v for v in bm.verts if not v.link_edges]
        if lv:
            bmesh.ops.delete(bm, geom=lv, context='VERTS')
        bm.to_mesh(mesh)
        bm.free()
        mesh.update()
        # planar UVs for textured sign panels (slots named Sign*) so M_Sign samples read correctly in UE
        slot_names = [m.name.lower() if m else '' for m in mesh.materials]
        if any(is_uv_sign_name(n) for n in slot_names):
            uvl = mesh.uv_layers.new(name='UVMap')
            zaxis = Vector((0, 0, 1))
            for p in mesh.polygons:
                if not is_uv_sign_name(slot_names[p.material_index]):
                    continue
                n = p.normal
                c = p.center
                u = Vector((-n).cross(zaxis))
                if u.length < 1e-4:
                    u = Vector((1, 0, 0))
                u.normalize()
                # V axis is the steepest tangent of the face itself (equals world Z for vertical panels, but
                # stays on the panel for slanted ones such as grandstand crowd slabs, so art is never sheared).
                vax = n.cross(u)
                if vax.length < 1e-4:
                    vax = zaxis.copy()
                vax.normalize()
                if vax.z < 0.0:
                    vax = -vax
                us = []; vs = []
                for li in p.loop_indices:
                    co = mesh.vertices[mesh.loops[li].vertex_index].co
                    us.append((co - c).dot(u)); vs.append((co - c).dot(vax))
                umin, umax = min(us), max(us); vmin, vmax = min(vs), max(vs)
                du = max(umax - umin, 1e-5); dv = max(vmax - vmin, 1e-5)
                for k, li in enumerate(p.loop_indices):
                    # V up (Blender / FBX convention); UE's FBX importer flips V so the image top lands on the panel top
                    uvl.data[li].uv = ((us[k] - umin) / du, (vs[k] - vmin) / dv)
            mesh.update()
        if weighted:
            try:
                mod = obj.modifiers.new('WN', 'WEIGHTED_NORMAL')
                mod.keep_sharp = True
                mod.weight = 50
                mod.thresh = 0.01
            except Exception as e:
                print('weighted normal unavailable', e)
        if sharp_angle is not None:
            try:
                mesh.set_sharp_from_angle(angle=math.radians(sharp_angle))
            except Exception:
                pass
        print('[FuelRace] built %s: %d verts, %d faces, slots=%s' % (self.name, len(mesh.vertices), len(mesh.polygons), order))
        return obj


# ----------------------------------------------------------------------------
#  Scene helpers
# ----------------------------------------------------------------------------
def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)


def export_fbx(obj, path, rotate_z_deg=0.0, apply_scale=None):
    """Export obj to FBX. UE 5.9 Interchange imports Blender (X,Y,Z) 1:1 to UE (X,Y,Z) cm, so authored +X forward stays +X."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    me = obj.data.copy()
    if rotate_z_deg:
        me.transform(Matrix.Rotation(math.radians(rotate_z_deg), 4, 'Z'))
    if apply_scale:
        me.transform(Matrix.Diagonal((apply_scale[0], apply_scale[1], apply_scale[2], 1.0)))
    tmp = bpy.data.objects.new(obj.name + '_export', me)
    bpy.context.scene.collection.objects.link(tmp)
    for o in bpy.context.scene.objects:
        o.select_set(False)
    tmp.select_set(True)
    bpy.context.view_layer.objects.active = tmp
    bpy.ops.export_scene.fbx(
        filepath=path, use_selection=True, global_scale=1.0, apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_NONE', axis_forward='-Z', axis_up='Y',
        object_types={'MESH'}, mesh_smooth_type='FACE', use_mesh_modifiers=True,
        bake_anim=False, add_leaf_bones=False, path_mode='AUTO', embed_textures=False,
    )
    bpy.data.objects.remove(tmp, do_unlink=True)
    bpy.data.meshes.remove(me)
    print('[FuelRace] exported %s -> %s (%d bytes)' % (obj.name, path, os.path.getsize(path)))


def save_blend(path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=path)
    print('[FuelRace] saved blend', path)


def _look_at(obj, target):
    d = Vector(target) - obj.location
    obj.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()


def studio_render(path, objs, direction=(0.78, 0.62, 0.36), distance=None, target=None, res=(1280, 720),
                  samples=32, ground_z=0.0, focal=58, ground=True, bg=(0.035, 0.042, 0.055), key_color=(1.0, 0.86, 0.72),
                  rim_color=(0.45, 0.72, 1.0), exposure=0.0):
    """Quick Cycles studio render of a set of objects (uses existing scene, cleans helpers afterwards)."""
    scn = bpy.context.scene
    # only render the requested objects
    target_set = set(objs)
    prev_hidden = {}
    for o in scn.objects:
        if o.type == 'MESH' and o not in target_set:
            prev_hidden[o] = o.hide_render
            o.hide_render = True
    # bounding box
    mn = Vector((1e9, 1e9, 1e9))
    mx = Vector((-1e9, -1e9, -1e9))
    for o in objs:
        for c in o.bound_box:
            w = o.matrix_world @ Vector(c)
            mn = Vector((min(mn.x, w.x), min(mn.y, w.y), min(mn.z, w.z)))
            mx = Vector((max(mx.x, w.x), max(mx.y, w.y), max(mx.z, w.z)))
    center = (mn + mx) * 0.5
    size = (mx - mn).length
    if target is not None:
        center = Vector(target)
    if distance is None:
        distance = size * 1.55
    d = Vector(direction).normalized()
    helpers = []

    cam_data = bpy.data.cameras.new('PreviewCam')
    cam_data.lens = focal
    cam = bpy.data.objects.new('PreviewCam', cam_data)
    scn.collection.objects.link(cam)
    cam.location = center + d * distance
    _look_at(cam, center)
    helpers.append(cam)
    scn.camera = cam

    def add_area(name, loc, energy, col, sz):
        ld = bpy.data.lights.new(name, 'AREA')
        ld.energy = energy
        ld.color = col
        ld.size = sz
        lo = bpy.data.objects.new(name, ld)
        scn.collection.objects.link(lo)
        lo.location = loc
        _look_at(lo, center)
        helpers.append(lo)
        return lo

    s = max(size, 2.0)
    add_area('Key', center + Vector((s * 0.85, s * 0.5, s * 1.05)), 190.0 * s * s * 0.55, key_color, s * 1.1)
    add_area('Fill', center + Vector((-s * 0.4, s * 1.0, s * 0.5)), 60.0 * s * s * 0.55, (0.72, 0.82, 1.0), s * 1.4)
    add_area('Rim', center + Vector((-s * 0.9, -s * 0.8, s * 0.75)), 300.0 * s * s * 0.55, rim_color, s * 0.9)

    if ground:
        gm = bpy.data.meshes.new('PreviewGround')
        gs = s * 14
        gm.from_pydata([(-gs, -gs, ground_z), (gs, -gs, ground_z), (gs, gs, ground_z), (-gs, gs, ground_z)], [], [(0, 1, 2, 3)])
        go = bpy.data.objects.new('PreviewGround', gm)
        scn.collection.objects.link(go)
        gmat = bpy.data.materials.get('preview_ground') or bpy.data.materials.new('preview_ground')
        gmat.use_nodes = True
        b = gmat.node_tree.nodes.get('Principled BSDF')
        _set_in(b, 'Base Color', (0.045, 0.048, 0.055, 1.0))
        _set_in(b, 'Roughness', 0.42)
        _set_in(b, 'Metallic', 0.1)
        gm.materials.append(gmat)
        helpers.append(go)

    # world
    world = bpy.data.worlds.get('PreviewWorld') or bpy.data.worlds.new('PreviewWorld')
    world.use_nodes = True
    scn.world = world
    nt = world.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputWorld')
    bgn = nt.nodes.new('ShaderNodeBackground')
    bgn.inputs[0].default_value = (*bg, 1.0)
    bgn.inputs[1].default_value = 0.8
    nt.links.new(bgn.outputs[0], out.inputs[0])

    scn.render.engine = 'CYCLES'
    scn.cycles.device = 'CPU'
    scn.cycles.samples = samples
    scn.cycles.use_denoising = True
    try:
        scn.cycles.denoiser = 'OPENIMAGEDENOISE'
    except Exception:
        pass
    scn.cycles.max_bounces = 5
    scn.render.resolution_x = res[0]
    scn.render.resolution_y = res[1]
    scn.render.resolution_percentage = 100
    scn.render.image_settings.file_format = 'PNG'
    scn.render.film_transparent = False
    try:
        scn.view_settings.view_transform = 'AgX'
        scn.view_settings.look = 'AgX - Medium High Contrast'
    except Exception:
        pass
    scn.view_settings.exposure = exposure
    os.makedirs(os.path.dirname(path), exist_ok=True)
    scn.render.filepath = path
    bpy.ops.render.render(write_still=True)
    print('[FuelRace] rendered', path)
    scn.camera = None
    for o, hid in prev_hidden.items():
        try:
            o.hide_render = hid
        except Exception:
            pass
    for h in helpers:
        data = h.data
        bpy.data.objects.remove(h, do_unlink=True)
        try:
            if isinstance(data, bpy.types.Mesh):
                bpy.data.meshes.remove(data)
            elif isinstance(data, bpy.types.Camera):
                bpy.data.cameras.remove(data)
            elif isinstance(data, bpy.types.Light):
                bpy.data.lights.remove(data)
        except Exception:
            pass


# ----------------------------------------------------------------------------
#  Procedural rock generator (icosphere + ridged noise + strata)
# ----------------------------------------------------------------------------
def _fbm(p, octaves=4, lac=2.0, gain=0.5):
    amp, freq, tot = 1.0, 1.0, 0.0
    for _ in range(octaves):
        tot += amp * noise.noise(p * freq)
        freq *= lac
        amp *= gain
    return tot


def make_rock(name, seed=1, size=(2.0, 1.7, 1.6), subdiv=4, amp=0.24, shape='boulder', strata=0.5,
              flat_bottom=True, top_cap=True, fluting=0.0, noise_scale=1.2):
    bm = bmesh.new()
    try:
        bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=1.0)
    except TypeError:
        bmesh.ops.create_icosphere(bm, subdivisions=subdiv, diameter=1.0)
    rnd = random.Random(seed)
    off = Vector((rnd.uniform(-40, 40), rnd.uniform(-40, 40), rnd.uniform(-40, 40)))
    sx, sy, sz = size
    for v in bm.verts:
        d = v.co.normalized()
        # base radial displacement: large lumps + ridged detail
        n1 = _fbm(d * noise_scale + off, 4)
        n2 = 1.0 - abs(_fbm(d * noise_scale * 2.7 + off * 1.7, 3))
        f = 1.0 + amp * (0.7 * n1 + 0.55 * (n2 - 0.55))
        x, y, z = d.x * f, d.y * f, d.z * f
        if shape == 'boulder':
            # slightly flatten top & base
            x *= sx * (1.0 - 0.12 * max(0.0, d.z) ** 2)
            y *= sy * (1.0 - 0.10 * max(0.0, d.z) ** 2)
            z *= sz
            if strata > 0:
                layer = math.sin(z * 2.7 * math.pi + _fbm(Vector((d.x * 2, d.y * 2, 0)) + off, 2) * 2.4)
                z += sz * 0.055 * strata * layer
                x *= 1.0 + 0.07 * strata * layer
                y *= 1.0 + 0.07 * strata * layer
        elif shape == 'slab':
            # angled sedimentary slab / boulder
            x *= sx
            y *= sy
            z *= sz
            z += 0.16 * sy * (x / max(sx, 1e-3)) * 0.5
            if strata > 0:
                layer = math.sin(z * 3.2 * math.pi + 0.8 * _fbm(Vector((d.x * 2.2, d.z * 1.5, 0)) + off, 2))
                z += sz * 0.05 * strata * layer
                x *= 1.0 + 0.06 * strata * layer
        elif shape == 'spire':
            # tall eroded sandstone spire / hoodoo
            h = (d.z + 1.0) * 0.5  # 0 bottom .. 1 top
            taper = 1.0 - 0.62 * (h ** 1.25) + 0.16 * math.sin(h * math.pi)
            ca, sa = math.cos(rnd.uniform(0, 6.28)), math.sin(rnd.uniform(0, 6.28))
            xr, yr = d.x * f, d.y * f
            x = (xr * ca - yr * sa) * sx * taper
            y = (xr * sa + yr * ca) * sy * taper
            z = (h - 0.06) * sz * 2.0 + 0.05 * sz * math.sin(h * 9.0 + n1 * 2.0)
            if strata > 0:
                xy_t = math.sin(z * 6.0 + n1 * 2.5)
                x *= 1.0 + 0.09 * strata * xy_t
                y *= 1.0 + 0.09 * strata * xy_t
        elif shape == 'butte' or shape == 'mesa':
            # huge flat-topped desert butte with vertical fluted cliffs and talus apron
            zn = d.z  # -1..1
            theta = math.atan2(d.y, d.x)
            flute = 1.0 + fluting * (math.sin(theta * 9.0 + off.x) * 0.5 + math.sin(theta * 15.0 + off.y) * 0.3
                                     + (abs(_fbm(Vector((math.cos(theta) * 2.1, math.sin(theta) * 2.1, off.z)), 3)) - 0.3))
            # cliff profile: broad talus at foot, near-vertical wall, slightly rounded rim
            h = (zn + 1.0) * 0.5
            if shape == 'butte':
                wall = 0.52 + 0.48 * (1.0 - min(1.0, h / 0.78) ** 2.6) if h < 0.78 else 0.52 + 0.1 * math.cos((h - 0.78) / 0.22 * math.pi * 0.5)
                zz = math.tanh((zn - 0.22) * 1.35) * 0.92
            else:
                wall = 0.42 + 0.58 * (1.0 - min(1.0, h / 0.70) ** 3.2) if h < 0.70 else 0.42 + 0.12 * (1.0 - (h - 0.70) / 0.30)
                zz = math.tanh((zn - 0.2) * 1.5) * 0.62
            x = d.x * f * sx * wall * flute
            y = d.y * f * sy * wall * flute
            z = sz * zz
            # terraced strata ledges
            if strata > 0:
                led = math.sin(z / max(sz, 1e-3) * 11.0 + n1 * 2.0)
                x *= 1.0 + 0.06 * strata * led
                y *= 1.0 + 0.06 * strata * led
        elif shape == 'arch':
            x, y, z = d.x * f * sx, d.y * f * sy, d.z * f * sz
        else:
            x, y, z = d.x * f * sx, d.y * f * sy, d.z * f * sz
        v.co = Vector((x, y, z))
    # ground the object
    minz = min(v.co.z for v in bm.verts)
    maxz = max(v.co.z for v in bm.verts)
    for v in bm.verts:
        v.co.z -= minz
    # material per face: upper surfaces become RockCap (snow / caprock)
    bm.faces.ensure_lookup_table()
    bm.normal_update()
    faces_cap = []
    if top_cap:
        for f in bm.faces:
            c = f.calc_center_median()
            n = f.normal
            if n.z > 0.48 and c.z > (maxz - minz) * 0.58:
                faces_cap.append(f)
    obj_mesh = bpy.data.meshes.new(name)
    for f in faces_cap:
        f.material_index = 1
    bm.to_mesh(obj_mesh)
    bm.free()
    obj_mesh.materials.append(get_mat('rock'))
    if top_cap:
        obj_mesh.materials.append(get_mat('rockcap'))
    for p in obj_mesh.polygons:
        p.use_smooth = True
    obj = bpy.data.objects.new(name, obj_mesh)
    bpy.context.scene.collection.objects.link(obj)
    # gentle smoothing (subdivision surface would explode face count; keep as is, ico subdiv 4/5 is dense enough)
    print('[FuelRace] built rock %s: %d verts, %d faces, height %.1fm' % (name, len(obj_mesh.vertices), len(obj_mesh.polygons), maxz - minz))
    return obj