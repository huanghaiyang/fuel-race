"""FUEL: AFTERBURN - vehicle PBR texture baker (box-projected orthographic views).

Runs inside Blender's Python (numpy + Pillow installed in <project>/.deps).

Every vehicle wheel/body mesh is UV-unwrapped deterministically by projecting each
face into one of several orthographic "views" (left/right/top/front/rear for the
body; 6 cube faces for the wheels).  The baker rasterises the mesh into those views
(depth buffer + material id + world position), paints all PBR channels procedurally
and writes BC / Normal / ORM / Emissive PNG atlases.

ALL text / numbers / livery graphics on the cars are painted here into the
BaseColor atlas - never modelled as geometry.
"""
import os
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

FONT_DIR = r'C:\Windows\Fonts'
FONT_DISPLAY = os.path.join(FONT_DIR, 'AGENCYB.TTF')
FONT_NUMBER = os.path.join(FONT_DIR, 'impact.ttf')
FONT_SMALL = os.path.join(FONT_DIR, 'bahnschrift.ttf')
FONT_TECH = os.path.join(FONT_DIR, 'consolab.ttf')
FONT_UI = os.path.join(FONT_DIR, 'arialbd.ttf')


# ============================================================================
#  Views (orthographic box-projection rectangles) - all right-handed so text
#  painted in view space reads correctly from outside the car.
# ============================================================================
class View:
    def __init__(self, name, rect, U, V, N, urange, vrange, atlas):
        self.name = name
        self.x0, self.y0, self.w, self.h = rect
        self.U = np.array(U, dtype=np.float32)
        self.V = np.array(V, dtype=np.float32)
        self.N = np.array(N, dtype=np.float32)
        self.u0, self.u1 = urange
        self.v0, self.v1 = vrange
        self.atlas = atlas
        self.ppux = self.w / float(self.u1 - self.u0)
        self.ppuy = self.h / float(self.v1 - self.v0)

    def uv(self, P):
        return P[..., 0] * self.U[0] + P[..., 1] * self.U[1] + P[..., 2] * self.U[2], \
               P[..., 0] * self.V[0] + P[..., 1] * self.V[1] + P[..., 2] * self.V[2]

    def to_px(self, P):
        """world point (3,) -> local pixel (col, row) inside this view."""
        u, v = self.uv(np.asarray(P, dtype=np.float32))
        return float((u - self.u0) * self.ppux), float((self.v1 - v) * self.ppuy)

    def depth(self, P):
        return P[..., 0] * self.N[0] + P[..., 1] * self.N[1] + P[..., 2] * self.N[2]

    def handed(self):
        return float(np.dot(np.cross(self.U, self.V), self.N))


def car_views(atlas=4096):
    s = atlas / 4096.0
    r = lambda x, y, w, h: (int(round(x * s)), int(round(y * s)), int(round(w * s)), int(round(h * s)))
    # Bounds cover the full HD models: X ±2.53, Y ±1.29, Z −0.51..2.52 (RidgeBreaker roof rack / whips).
# Square pixels: SIDE 2560/6.56 = 1280/3.28 = 390.2 px/m; TOP 2560/5.5 = 1536/3.3 = 465.5; FRONT/REAR 1536/3.3 = 465.5.
    u_side, v_side = (-3.28, 3.28), (-0.66, 2.62)
    return [
        View('SIDE_L', r(0, 0, 2560, 1280), (1, 0, 0), (0, 0, 1), (0, -1, 0), u_side, v_side, atlas),
        View('SIDE_R', r(0, 1280, 2560, 1280), (-1, 0, 0), (0, 0, 1), (0, 1, 0), u_side, v_side, atlas),
        View('TOP', r(0, 2560, 2560, 1536), (1, 0, 0), (0, 1, 0), (0, 0, 1), (-2.75, 2.75), (-1.65, 1.65), atlas),
        View('FRONT', r(2560, 0, 1536, 1536), (0, 1, 0), (0, 0, 1), (1, 0, 0), (-1.65, 1.65), (-0.70, 2.60), atlas),
        View('REAR', r(2560, 1536, 1536, 1536), (0, -1, 0), (0, 0, 1), (-1, 0, 0), (-1.65, 1.65), (-0.70, 2.60), atlas),
    ]


def wheel_views(atlas=1024):
    s = atlas / 1024.0
    r = lambda x, y, w, h: (int(round(x * s)), int(round(y * s)), int(round(w * s)), int(round(h * s)))
    return [
        View('PY', r(0, 0, 512, 512), (-1, 0, 0), (0, 0, 1), (0, 1, 0), (-0.556, 0.556), (-0.556, 0.556), atlas),
        View('NY', r(512, 0, 512, 512), (1, 0, 0), (0, 0, 1), (0, -1, 0), (-0.556, 0.556), (-0.556, 0.556), atlas),
        View('PZ', r(0, 512, 512, 256), (1, 0, 0), (0, 1, 0), (0, 0, 1), (-0.556, 0.556), (-0.278, 0.278), atlas),
        View('NZ', r(0, 768, 512, 256), (1, 0, 0), (0, -1, 0), (0, 0, -1), (-0.556, 0.556), (-0.278, 0.278), atlas),
        View('PX', r(512, 512, 256, 512), (0, 1, 0), (0, 0, 1), (1, 0, 0), (-0.278, 0.278), (-0.556, 0.556), atlas),
        View('NX', r(768, 512, 256, 512), (0, -1, 0), (0, 0, 1), (-1, 0, 0), (-0.278, 0.278), (-0.556, 0.556), atlas),
    ]


# ============================================================================
#  Box-projected UV assignment (writes the mesh UV layer used by UE)
# ============================================================================
def apply_box_uv(obj, views):
    me = obj.data
    atlas = float(views[0].atlas)
    if not me.uv_layers:
        me.uv_layers.new(name='UVMap')
    uvl = me.uv_layers[0]
    nmat = np.array([v.N for v in views], dtype=np.float32)          # (nv,3)
    xs0 = np.array([v.x0 for v in views]); ys0 = np.array([v.y0 for v in views])
    sxs = np.array([v.ppux for v in views]); sys = np.array([v.ppuy for v in views])
    u0s = np.array([v.u0 for v in views]); v1s = np.array([v.v1 for v in views])
    nv = len(me.vertices)
    co = np.empty(nv * 3, dtype=np.float32); me.vertices.foreach_get('co', co); co = co.reshape(nv, 3)
    verts = [tuple(c) for c in co.tolist()]

    uv_out = [None] * (len(me.loops) * 2)
    for poly in me.polygons:
        n = np.array(poly.normal, dtype=np.float32)
        vi = int((nmat @ n).argmax())  # signed: matches rasterize() so UVs hit the same view the face was baked into
        vw = views[vi]
        U, V = vw.U, vw.V
        for li, lv in zip(poly.loop_indices, poly.vertices):
            p = co[lv]
            u = float(p[0] * U[0] + p[1] * U[1] + p[2] * U[2])
            v = float(p[0] * V[0] + p[1] * V[1] + p[2] * V[2])
            col = xs0[vi] + (u - u0s[vi]) * sxs[vi]
            row = ys0[vi] + (v1s[vi] - v) * sys[vi]
            uv_out[li * 2] = col / atlas
            uv_out[li * 2 + 1] = 1.0 - row / atlas
    uvl.data.foreach_set('uv', uv_out)
    me.update()


# ============================================================================
#  Rasteriser: mesh -> per-view buffers (depth, matid, world position)
# ============================================================================
def rasterize(obj, views):
    me = obj.data
    me.calc_loop_triangles()
    nv = len(me.vertices)
    co = np.empty(nv * 3, dtype=np.float32); me.vertices.foreach_get('co', co); co = co.reshape(nv, 3)
    nl = len(me.loop_triangles)
    tri_v = np.empty(nl * 3, dtype=np.int32); me.loop_triangles.foreach_get('vertices', tri_v); tri_v = tri_v.reshape(nl, 3)
    tri_p = np.empty(nl, dtype=np.int32); me.loop_triangles.foreach_get('polygon_index', tri_p)
    npol = len(me.polygons)
    pmat = np.empty(npol, dtype=np.int32); me.polygons.foreach_get('material_index', pmat)
    pn = np.empty(npol * 3, dtype=np.float32); me.polygons.foreach_get('normal', pn); pn = pn.reshape(npol, 3)
    tri_mat = pmat[tri_p].astype(np.int16)
    tri_n = pn[tri_p]
    Nmat = np.stack([v.N for v in views], axis=0)
    # SIGNED dot: each triangle is projected into the view whose outward normal it actually faces
    # (abs() would send both +X/-X faces into FRONT and both sides into one view -> mirrored text).
    dots = tri_n @ Nmat.T
    view_idx = dots.argmax(axis=1)
    bad = int((dots.max(axis=1) < 0.0).sum())
    if bad:
        print('[FuelRace] %s: %d/%d tris with no front-facing view (inward normals?)' % (obj.name, bad, nl))
    P0 = co[tri_v[:, 0]]; P1 = co[tri_v[:, 1]]; P2 = co[tri_v[:, 2]]

    bufs = []
    for vi, view in enumerate(views):
        sel = np.nonzero(view_idx == vi)[0]
        h, w = view.h, view.w
        depth = np.full((h, w), -1e9, dtype=np.float32)
        matid = np.full((h, w), -1, dtype=np.int16)
        wpos = np.zeros((h, w, 3), dtype=np.float32)
        U, V, N = view.U, view.V, view.N
        for t in sel:
            p0 = P0[t]; p1 = P1[t]; p2 = P2[t]
            ux0 = (p0[0] * U[0] + p0[1] * U[1] + p0[2] * U[2] - view.u0) * view.ppux
            uy0 = (view.v1 - (p0[0] * V[0] + p0[1] * V[1] + p0[2] * V[2])) * view.ppuy
            ux1 = (p1[0] * U[0] + p1[1] * U[1] + p1[2] * U[2] - view.u0) * view.ppux
            uy1 = (view.v1 - (p1[0] * V[0] + p1[1] * V[1] + p1[2] * V[2])) * view.ppuy
            ux2 = (p2[0] * U[0] + p2[1] * U[1] + p2[2] * U[2] - view.u0) * view.ppux
            uy2 = (view.v1 - (p2[0] * V[0] + p2[1] * V[1] + p2[2] * V[2])) * view.ppuy
            x0 = int(math.floor(min(ux0, ux1, ux2))); x1 = int(math.ceil(max(ux0, ux1, ux2)))
            y0 = int(math.floor(min(uy0, uy1, uy2))); y1 = int(math.ceil(max(uy0, uy1, uy2)))
            x0 = max(x0, 0); y0 = max(y0, 0); x1 = min(x1, w - 1); y1 = min(y1, h - 1)
            if x1 < x0 or y1 < y0:
                continue
            den = (uy1 - uy2) * (ux0 - ux2) + (ux2 - ux1) * (uy0 - uy2)
            if abs(den) < 1e-7:
                continue
            xs = np.arange(x0, x1 + 1, dtype=np.float32)[None, :] + 0.5
            ys = np.arange(y0, y1 + 1, dtype=np.float32)[:, None] + 0.5
            w0 = ((uy1 - uy2) * (xs - ux2) + (ux2 - ux1) * (ys - uy2)) / den
            w1 = ((uy2 - uy0) * (xs - ux2) + (ux0 - ux2) * (ys - uy2)) / den
            w2 = 1.0 - w0 - w1
            inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
            if not inside.any():
                continue
            d0 = float(N[0] * p0[0] + N[1] * p0[1] + N[2] * p0[2])
            d1 = float(N[0] * p1[0] + N[1] * p1[1] + N[2] * p1[2])
            d2 = float(N[0] * p2[0] + N[1] * p2[1] + N[2] * p2[2])
            d = w0 * d0 + w1 * d1 + w2 * d2
            sub = depth[y0:y1 + 1, x0:x1 + 1]
            upd = inside & (d > sub)
            if not upd.any():
                continue
            depth[y0:y1 + 1, x0:x1 + 1] = np.where(upd, d, sub)
            matid[y0:y1 + 1, x0:x1 + 1] = np.where(upd, tri_mat[t], matid[y0:y1 + 1, x0:x1 + 1])
            wp = wpos[y0:y1 + 1, x0:x1 + 1]
            for c in range(3):
                val = p0[c] * w0 + p1[c] * w1 + p2[c] * w2
                wp[..., c] = np.where(upd, val, wp[..., c])
        bufs.append({'depth': depth, 'matid': matid, 'wpos': wpos})
    print('[FuelRace] rasterize %s: ' % obj.name + ', '.join(
        '%s=%d' % (v.name, int((b['depth'] > -1e8).sum())) for v, b in zip(views, bufs)))
    return bufs


# ============================================================================
#  Small procedural helpers
# ============================================================================
def _hash3(ix, iy, iz, seed):
    n = (ix * np.int64(73856093)) ^ (iy * np.int64(19349663)) ^ (iz * np.int64(83492791)) ^ np.int64(seed * 2654435761 & 0x7FFFFFFF)
    n = (n ^ (n >> np.int64(13))) * np.int64(1274126177)
    n = n ^ (n >> np.int64(16))
    return ((n & np.int64(0xFFFFFF)).astype(np.float32)) / 16777215.0


def vnoise(x, y, z, seed=0):
    ix = np.floor(x); iy = np.floor(y); iz = np.floor(z)
    fx = (x - ix).astype(np.float32); fy = (y - iy).astype(np.float32); fz = (z - iz).astype(np.float32)
    ix = ix.astype(np.int64); iy = iy.astype(np.int64); iz = iz.astype(np.int64)
    ux = fx * fx * (3 - 2 * fx); uy = fy * fy * (3 - 2 * fy); uz = fz * fz * (3 - 2 * fz)
    c000 = _hash3(ix, iy, iz, seed); c100 = _hash3(ix + 1, iy, iz, seed)
    c010 = _hash3(ix, iy + 1, iz, seed); c110 = _hash3(ix + 1, iy + 1, iz, seed)
    c001 = _hash3(ix, iy, iz + 1, seed); c101 = _hash3(ix + 1, iy, iz + 1, seed)
    c011 = _hash3(ix, iy + 1, iz + 1, seed); c111 = _hash3(ix + 1, iy + 1, iz + 1, seed)
    x00 = c000 + (c100 - c000) * ux; x10 = c010 + (c110 - c010) * ux
    x01 = c001 + (c101 - c001) * ux; x11 = c011 + (c111 - c011) * ux
    y0 = x00 + (x10 - x00) * uy; y1 = x01 + (x11 - x01) * uy
    return y0 + (y1 - y0) * uz


def fbm(x, y, z, freq, seed=0, octaves=2):
    v = np.zeros_like(x, dtype=np.float32)
    amp = 0.5; f = freq; norm = 0.0
    for o in range(octaves):
        v += amp * vnoise(x * f, y * f, z * f, seed + o * 17)
        norm += amp; amp *= 0.5; f *= 2.07
    return v / norm


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def srgb(c):
    c = max(0.0, min(1.0, c))
    return 12.92 * c if c <= 0.0031308 else 1.055 * (c ** (1 / 2.4)) - 0.055


def lin2srgb255(c):
    return tuple(int(round(255.0 * srgb(v))) for v in c[:3])


def _box_blur_masked(val, mask, r):
    """Fast separable box blur ignoring invalid pixels (mask False)."""
    h, w = val.shape
    v = np.where(mask, val, 0.0).astype(np.float32)
    m = mask.astype(np.float32)
    # horizontal
    cv = np.cumsum(np.pad(v, ((0, 0), (r + 1, r)), mode='constant'), axis=1)
    cm = np.cumsum(np.pad(m, ((0, 0), (r + 1, r)), mode='constant'), axis=1)
    sv = cv[:, 2 * r + 1:] - cv[:, :-2 * r - 1]
    sm = cm[:, 2 * r + 1:] - cm[:, :-2 * r - 1]
    # vertical
    cv = np.cumsum(np.pad(sv, ((r + 1, r), (0, 0)), mode='constant'), axis=0)
    cm = np.cumsum(np.pad(sm, ((r + 1, r), (0, 0)), mode='constant'), axis=0)
    sv = cv[2 * r + 1:, :] - cv[:-2 * r - 1, :]
    sm = cm[2 * r + 1:, :] - cm[:-2 * r - 1, :]
    return sv / np.maximum(sm, 1e-5)


# ============================================================================
#  Graphics layer (PIL, supersampled 2x) - all car livery/text drawing
# ============================================================================
class GfxLayer:
    def __init__(self, view, ss=2):
        self.view = view
        self.ss = ss
        self.img = Image.new('RGBA', (view.w * ss, view.h * ss), (0, 0, 0, 0))
        self.draw = ImageDraw.Draw(self.img)

    def px(self, P):
        c, r = self.view.to_px(P)
        return c * self.ss, r * self.ss

    def m2px(self, m):
        return m * self.view.ppuy * self.ss

    def poly(self, pts, fill):
        self.draw.polygon([self.px(p) for p in pts], fill=fill)

    def rect(self, p0, p1, fill):
        a = self.px(p0); b = self.px(p1)
        self.draw.rectangle([min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])], fill=fill)

    def ellipse(self, P, rx, rz, fill=None, outline=None, width=0):
        cx, cy = self.px(P)
        rx_px = abs(rx) * self.view.ppux * self.ss
        rz_px = abs(rz) * self.view.ppuy * self.ss
        self.draw.ellipse([cx - rx_px, cy - rz_px, cx + rx_px, cy + rz_px], fill=fill, outline=outline, width=int(width))

    def text(self, P, s, height_m, fill, font=FONT_DISPLAY, anchor='mm', slant=0.0, stroke=0, stroke_fill=None, spacing=0):
        """Draw text centred (anchor 'mm') at world point P; height_m = cap height in metres."""
        px_size = max(8, int(round(height_m * self.view.ppuy * self.ss / 0.72)))
        try:
            f = ImageFont.truetype(font, px_size)
        except Exception:
            f = ImageFont.load_default()
        tmp_draw = ImageDraw.Draw(Image.new('RGBA', (4, 4)))
        try:
            bbox = tmp_draw.textbbox((0, 0), s, font=f, stroke_width=stroke)
        except Exception:
            bbox = (0, 0, px_size * len(s), px_size)
        tw, th = bbox[2] - bbox[0] + 8, bbox[3] - bbox[1] + 8
        timg = Image.new('RGBA', (tw, th), (0, 0, 0, 0))
        ImageDraw.Draw(timg).text((4 - bbox[0], 4 - bbox[1]), s, font=f, fill=fill, stroke_width=stroke, stroke_fill=stroke_fill)
        if abs(slant) > 1e-3:
            sh = int(abs(slant) * th) + 2
            if slant > 0:
                m = (1, slant, -slant * th, 0, 1, 0)
                timg = timg.transform((tw + sh, th), Image.AFFINE, m, resample=Image.BICUBIC)
            else:
                m = (1, slant, 0, 0, 1, 0)
                timg = timg.transform((tw + sh, th), Image.AFFINE, m, resample=Image.BICUBIC)
        cx, cy = self.px(P)
        if anchor == 'lm':
            ox = cx
        elif anchor == 'rm':
            ox = cx - timg.width
        else:
            ox = cx - timg.width * 0.5
        oy = cy - timg.height * 0.5
        self.img.alpha_composite(timg, (int(round(ox)), int(round(oy))))

    def layer_array(self):
        im = self.img.resize((self.view.w, self.view.h), Image.LANCZOS)
        a = np.asarray(im, dtype=np.float32) / 255.0
        return a[..., 0:3], a[..., 3]


# ============================================================================
#  Material region table
# ============================================================================
# kind -> (roughness, metallic, bump style)
KIND_PBR = {
    'paint':      (0.24, 0.35, 'peel'),
    'secondary':  (0.38, 0.62, 'fine'),
    'accent':     (0.30, 0.30, 'peel'),
    'trim':       (0.56, 0.18, 'plastic'),
    'plastic':    (0.68, 0.02, 'plastic'),
    'black':      (0.76, 0.02, 'plastic'),
    'under':      (0.84, 0.08, 'plastic'),
    'cage':       (0.40, 0.55, 'fine'),
    'carbon':     (0.22, 0.35, 'carbon'),
    'chrome':     (0.12, 1.00, 'brushed'),
    'metal':      (0.22, 1.00, 'brushed'),
    'rim':        (0.26, 0.95, 'machined'),
    'glass':      (0.05, 0.90, 'none'),
    'rubber':     (0.86, 0.00, 'rubber'),
    'headlight':  (0.14, 0.05, 'lens'),
    'tail':       (0.18, 0.05, 'ribbed'),
    'brake':      (0.38, 0.90, 'disc'),
    'decal':      (0.26, 0.20, 'peel'),
}

SLOT_KIND = {
    'paint': 'paint', 'body': 'paint',
    'secondary': 'secondary', 'accent': 'accent',
    'trim': 'trim', 'plastic': 'plastic', 'black': 'black', 'under': 'under',
    'cage': 'cage', 'carbon': 'carbon',
    'chrome': 'chrome', 'hub': 'chrome', 'metal': 'metal', 'steel': 'metal',
    'rim': 'rim', 'glass': 'glass', 'window': 'glass', 'visor': 'glass',
    'rubber': 'rubber', 'tire': 'rubber', 'tyre': 'rubber',
    'headlight': 'headlight', 'lightwhite': 'headlight', 'lampwhite': 'headlight',
    'tail': 'tail', 'brakelight': 'tail', 'lightred': 'tail',
    'brake': 'brake', 'decal': 'decal',
}


def slot_kinds(mesh):
    out = []
    for m in mesh.materials:
        nm = (m.name if m is not None else 'trim').lower()
        k = SLOT_KIND.get(nm, 'trim')
        out.append(k)
    return out


# ============================================================================
#  View painting
# ============================================================================
def _kind_base_colors(livery):
    paint = tuple(livery['paint'])            # sRGB 0..1
    accent = tuple(livery['accent'])
    return {
        'paint': paint, 'secondary': (0.135, 0.145, 0.16), 'accent': accent,
        'trim': (0.085, 0.088, 0.094), 'plastic': (0.05, 0.052, 0.056), 'black': (0.032, 0.033, 0.036),
        'under': (0.03, 0.03, 0.032), 'cage': (0.10, 0.105, 0.112),
        'carbon': (0.058, 0.062, 0.07), 'chrome': (0.80, 0.81, 0.84), 'metal': (0.72, 0.73, 0.76),
        'rim': (0.36, 0.385, 0.42), 'glass': (0.028, 0.048, 0.08),
        'rubber': (0.052, 0.052, 0.056), 'headlight': (0.93, 0.91, 0.85), 'tail': (0.52, 0.04, 0.03),
        'brake': (0.34, 0.34, 0.35), 'decal': accent,
    }


def paint_view(view, buf, livery, kinds_list, cfg, gfx=None, wheel=None):
    """Returns dict(bc uint8 (h,w,3), height f32, rough f32, metal f32, ao f32, emis uint8 (h,w,3))."""
    h, w = view.h, view.w
    matid = buf['matid']
    valid = matid >= 0
    P = buf['wpos']
    x = P[..., 0]; y = P[..., 1]; z = P[..., 2]
    cols = _kind_base_colors(livery)
    bc = np.zeros((h, w, 3), np.float32)
    base_rough = np.full((h, w), 0.6, np.float32)
    metal = np.zeros((h, w), np.float32)
    height = np.zeros((h, w), np.float32)
    dust_w = np.zeros((h, w), np.float32)      # how much dust can stick
    carbon_m = np.zeros((h, w), bool)
    rib_m = np.zeros((h, w), bool)
    disc_m = np.zeros((h, w), bool)
    mach_m = np.zeros((h, w), bool)
    rubber_m = np.zeros((h, w), bool)

    # --- noise fields (world space) ---
    n_low = fbm(x, y, z, 2.6, 11, 2)
    n_mid = fbm(x, y, z, 17.0, 37, 2)
    n_hi = vnoise(x * 105.0, y * 105.0, z * 105.0, 71)
    n_micro = vnoise(x * 300.0, y * 300.0, z * 300.0, 97)

    # --- per material region fill ---
    km = np.array([0 if True else 0 for _ in kinds_list])
    kind_ids = {}
    for i, k in enumerate(kinds_list):
        kind_ids.setdefault(k, []).append(i)
    dust_kinds = {'paint', 'secondary', 'accent', 'trim', 'plastic', 'black', 'cage', 'carbon', 'under'}
    for kind, idxs in kind_ids.items():
        m = np.isin(matid, idxs)
        if not m.any():
            continue
        col = np.array(cols.get(kind, (0.2, 0.2, 0.2)), np.float32)
        r, mt, bump = KIND_PBR.get(kind, (0.6, 0.1, 'fine'))
        # subtle per-pixel albedo variation
        var = 0.94 + 0.12 * n_mid
        if kind in ('paint', 'accent'):
            var = 0.95 + 0.07 * n_mid + 0.03 * (n_low - 0.5)
        elif kind == 'carbon':
            carbon_m |= m
        elif kind == 'tail':
            rib_m |= m
        elif kind == 'brake':
            disc_m |= m
        elif kind == 'rim':
            mach_m |= m
        elif kind == 'rubber':
            rubber_m |= m
        for c in range(3):
            bc[..., c] = np.where(m, col[c] * var, bc[..., c])
        base_rough = np.where(m, r, base_rough)
        metal = np.where(m, mt, metal)
        if kind in dust_kinds:
            dust_w = np.where(m, 1.0, dust_w)

    # --- carbon weave ---
    if carbon_m.any():
        yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
        tow = 5.0 if view.atlas >= 4096 else 2.6
        uu = xx / tow; vv = yy / tow
        cell = (np.floor(uu).astype(np.int32) + np.floor(vv).astype(np.int32)) & 3
        horiz = cell < 2
        fu = uu - np.floor(uu); fv = vv - np.floor(vv)
        wv = np.where(horiz, np.sin(fu * math.pi), np.sin(fv * math.pi))
        wv = 0.55 + 0.45 * wv
        shade = np.where(horiz, 1.0, 0.72)
        cc = wv * shade
        for c, mulc in enumerate((0.86, 0.95, 1.12)):
            bc[..., c] = np.where(carbon_m, np.clip(0.028 * mulc + 0.10 * cc * mulc, 0, 1), bc[..., c])
        height = np.where(carbon_m, 0.00042 * cc, height)
        base_rough = np.where(carbon_m, 0.20 + 0.12 * (1 - cc), base_rough)

    # --- brushed / machined metal streaks ---
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    for kind, is_mach in (('chrome', False), ('metal', False), ('rim', True)):
        if kind in kind_ids:
            m = np.isin(matid, kind_ids[kind])
            if kind == 'rim':
                rr = np.sqrt(x * x + z * z)
                streak = 0.5 + 0.5 * np.sin(rr * (2 * math.pi / 0.011) + n_mid * 2.0)
                bc *= 1.0
                for c in range(3):
                    bc[..., c] = np.where(m, bc[..., c] * (0.86 + 0.22 * streak), bc[..., c])
                height = np.where(m, 0.00025 * np.sin(rr * (2 * math.pi / 0.011)), height)
            else:
                streak = vnoise(xx * 0.05 + 3.0, yy * 2.4, 0.0 * xx, 131)
                for c in range(3):
                    bc[..., c] = np.where(m, bc[..., c] * (0.92 + 0.14 * streak), bc[..., c])
                height = np.where(m, 0.00006 * (streak - 0.5), height)

    # --- brake discs: concentric grooves ---
    if disc_m.any():
        rr = np.sqrt(x * x + z * z)
        g = 0.5 + 0.5 * np.sin(rr * (2 * math.pi / 0.009))
        for c in range(3):
            bc[..., c] = np.where(disc_m, bc[..., c] * (0.80 + 0.34 * g), bc[..., c])
        height = np.where(disc_m, 0.00035 * g, height)

    # --- tear-drop tail-light lens ribs ---
    if rib_m.any():
        ribf = 0.5 + 0.5 * np.sin(yy * (2 * math.pi / (4.0 if view.atlas >= 4096 else 2.0)))
        for c, mulc in enumerate((1.0, 0.9, 0.9)):
            bc[..., c] = np.where(rib_m, bc[..., c] * (0.72 + 0.5 * ribf) * mulc, bc[..., c])
        height = np.where(rib_m, 0.00055 * ribf, height)

    # --- rubber grain ---
    if rubber_m.any():
        for c in range(3):
            bc[..., c] = np.where(rubber_m, bc[..., c] * (0.82 + 0.4 * n_micro), bc[..., c])
        height = np.where(rubber_m, 0.00045 * (n_micro - 0.5) + 0.00025 * (n_hi - 0.5), height)

    # --- micro bump for the other materials ---
    peel = (n_hi - 0.5) * 0.55 + (n_micro - 0.5) * 0.45
    if 'paint' in kind_ids:
        m = np.isin(matid, kind_ids['paint'] + kind_ids.get('accent', []) + kind_ids.get('decal', []))
        height = np.where(m, height + 0.00009 * peel, height)
    for k in ('trim', 'plastic', 'black', 'cage', 'under', 'secondary'):
        if k in kind_ids:
            m = np.isin(matid, kind_ids[k])
            height = np.where(m, height + 0.00016 * (n_hi - 0.5) + 0.00010 * (n_micro - 0.5), height)
    if 'glass' in kind_ids:
        m = np.isin(matid, kind_ids['glass'])
        base_rough = np.where(m, 0.045 + 0.02 * n_low, base_rough)

    # ================= livery graphics (textures only!) =================
    if gfx is not None:
        g_rgb, g_a = gfx
        allowed = np.isin(matid, [i for i, k in enumerate(kinds_list) if k in cfg.get('gfx_kinds', ('paint',))])
        ga = np.where(allowed, g_a, 0.0)
        ga3 = ga[..., None]
        bc = bc * (1 - ga3) + g_rgb * ga3
        base_rough = base_rough * (1 - ga * 0.9) + 0.23 * (ga * 0.9)
        metal = metal * (1 - ga * 0.8) + 0.25 * (ga * 0.8)
        height = height + ga * 0.00006

    # ================= dirt / dust weathering =================
    if wheel is not None:
        dust_base = 0.24 + 0.22 * n_mid
        dust = np.where(valid & (np.isin(matid, [i for i, k in enumerate(kinds_list) if k in dust_kinds])), dust_base, 0.0)
        # brake dust near centre of rim
        rr = np.sqrt(x * x + z * z)
        dust += np.where(valid & (matid == (kind_ids.get('rim', [-1])[0])), 0.0, 0.0)
    else:
        axles = cfg.get('axles', ())
        dz = smoothstep(0.34, -0.35, z)          # 0 high up -> 1 at/below the floor
        dust = 0.62 * dz
        for ax in axles:
            sx = np.exp(-((x - ax) ** 2) / (0.52 ** 2))
            sz = smoothstep(0.70, -0.10, z)
            dust = np.maximum(dust, 0.80 * sx * sz)
        # rear wake spray
        dust = np.maximum(dust, 0.45 * smoothstep(-1.2, -2.2, x) * smoothstep(0.9, 0.1, z))
        dust = np.clip(dust, 0.0, 1.0) * (0.45 + 0.55 * n_mid) * 0.78
        dust = np.where(dust_w > 0.5, dust, 0.0)
        # keep graphics crisp under moderate dust but still weathered
    dcol = np.array((0.60, 0.47, 0.34), np.float32)
    dust_c = np.clip(dust, 0.0, 0.85)[..., None]
    bc = bc * (1 - dust_c) + dcol * dust_c
    base_rough = base_rough * (1 - dust_c[..., 0]) + 0.9 * dust_c[..., 0]
    metal = metal * (1 - dust_c[..., 0] * 0.8)

    # ================= cavity AO from depth buffer =================
    depth = buf['depth']
    blur = _box_blur_masked(depth, valid, 5 if view.atlas >= 4096 else 3)
    cav = np.clip((blur - depth) * 55.0, 0.0, 0.55)
    cav = np.where(valid, cav, 0.0)
    ao = 1.0 - cav * 0.72
    bc = bc * (0.74 + 0.26 * ao)[..., None]

    # ================= emissive =================
    emis = np.zeros((h, w, 3), np.float32)
    if 'headlight' in kind_ids:
        m = np.isin(matid, kind_ids['headlight'])
        emis[..., 0] = np.where(m, 1.0, emis[..., 0])
        emis[..., 1] = np.where(m, 0.90, emis[..., 1])
        emis[..., 2] = np.where(m, 0.72, emis[..., 2])
    if 'tail' in kind_ids:
        m = np.isin(matid, kind_ids['tail'])
        emis[..., 0] = np.where(m, 1.0, emis[..., 0])
        emis[..., 1] = np.where(m, 0.045, emis[..., 1])
        emis[..., 2] = np.where(m, 0.02, emis[..., 2])
    # subtle glow pattern on lenses (concentric LED rings)
    if 'headlight' in kind_ids:
        m = np.isin(matid, kind_ids['headlight'])
        rr = np.sqrt(x * x + z * z)
        rings = 0.82 + 0.18 * (0.5 + 0.5 * np.sin(rr * 190.0))
        for c in range(3):
            bc[..., c] = np.where(m, bc[..., c] * rings, bc[..., c])
            emis[..., c] = np.where(m, emis[..., c] * rings, emis[..., c])

    # ================= normal map from height =================
    gx = np.zeros_like(height); gy = np.zeros_like(height)
    gx[:, 1:-1] = (height[:, 2:] - height[:, :-2]) * 0.5 * view.ppux
    gy[1:-1, :] = (height[2:, :] - height[:-2, :]) * 0.5 * view.ppuy
    flip = 1.0 if view.handed() > 0 else -1.0
    nx = -gx * 1.6
    ny = -gy * 1.6 * flip
    nz = np.ones_like(nx)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx /= ln; ny /= ln; nz /= ln
    nrm = np.empty((h, w, 3), np.float32)
    nrm[..., 0] = nx * 0.5 + 0.5; nrm[..., 1] = ny * 0.5 + 0.5; nrm[..., 2] = nz * 0.5 + 0.5
    nrm[~valid] = (0.5, 0.5, 1.0)

    out = {
        'bc': (np.clip(bc, 0, 1) * 255.0 + 0.5).astype(np.uint8),
        'nrm': (np.clip(nrm, 0, 1) * 255.0 + 0.5).astype(np.uint8),
        'rough': np.clip(base_rough, 0.02, 1.0).astype(np.float32),
        'metal': np.clip(metal, 0.0, 1.0).astype(np.float32),
        'ao': np.clip(ao, 0.0, 1.0).astype(np.float32),
        'emis': (np.clip(emis, 0, 1) * 255.0 + 0.5).astype(np.uint8),
        'valid': valid,
    }
    return out


def _fill_view_defaults(view, matid_pad=-1):
    """Empty areas of the atlas get a neutral dark surface (never sampled anyway)."""
    h, w = view.h, view.w
    return {
        'bc': np.full((h, w, 3), (24, 24, 26), np.uint8),
        'nrm': np.zeros((h, w, 3), np.uint8),
        'rough': np.full((h, w), 0.6, np.float32),
        'metal': np.zeros((h, w), np.float32),
        'ao': np.ones((h, w), np.float32),
        'emis': np.zeros((h, w, 3), np.uint8),
    }


class AtlasAccum:
    def __init__(self, atlas):
        self.S = atlas
        self.bc = np.zeros((atlas, atlas, 3), np.uint8)
        self.bc[...] = (22, 22, 24)
        self.nrm = np.zeros((atlas, atlas, 3), np.uint8); self.nrm[...] = (128, 128, 255)
        self.orm = np.zeros((atlas, atlas, 3), np.uint8); self.orm[...] = (255, 150, 0)
        self.emis = np.zeros((atlas, atlas, 3), np.uint8)

    def put(self, view, res, with_shared=True):
        sl = (slice(view.y0, view.y0 + view.h), slice(view.x0, view.x0 + view.w))
        self.bc[sl] = res['bc']
        if with_shared:
            self.nrm[sl] = res['nrm']
            self.orm[sl + (0,)] = (res['ao'] * 255 + 0.5).astype(np.uint8)
            self.orm[sl + (1,)] = (res['rough'] * 255 + 0.5).astype(np.uint8)
            self.orm[sl + (2,)] = (res['metal'] * 255 + 0.5).astype(np.uint8)
            self.emis[sl] = res['emis']


def _save_rgb(arr, path, size=None):
    im = Image.fromarray(arr, 'RGB')
    if size is not None and (im.width != size or im.height != size):
        im = im.resize((size, size), Image.LANCZOS)
    im.save(path, optimize=False, compress_level=6)


# ============================================================================
#  Livery graphics - authored per car (drawn into the 2D views)
# ============================================================================
def _ink(lv):
    return lv['ink']


def draw_livery(car_key, view, gfx, lv):
    """Draw livery stripes / numbers / names for this car on the given view."""
    ink = lv['ink']            # (r,g,b,255)
    ink2 = lv['ink2']          # secondary graphic color
    dark = (16, 17, 20, 255)
    num = lv['number']
    name = lv['name_upper']
    sub = lv['sub_upper']

    if car_key == 'DuneReaper':
        if view.name in ('SIDE_L', 'SIDE_R'):
            # slanted twin slash stripes along the lower body
            gfx.poly([(-1.32, 0, 0.205), (1.18, 0, 0.345), (1.18, 0, 0.545), (-1.32, 0, 0.405)], ink)
            gfx.poly([(-1.10, 0, 0.105), (1.02, 0, 0.225), (1.02, 0, 0.285), (-1.10, 0, 0.165)], ink2)
            gfx.poly([(-1.40, 0, 0.575), (-0.70, 0, 0.615), (-0.70, 0, 0.645), (-1.40, 0, 0.605)], dark)
            # door roundel + number
            gfx.ellipse((-0.18, 0, 0.66), 0.205, 0.205, fill=ink)
            gfx.ellipse((-0.18, 0, 0.66), 0.162, 0.162, fill=dark)
            gfx.text((-0.18, 0, 0.66), num, 0.215, ink, font=FONT_NUMBER)
            # names
            gfx.text((-1.56, 0, 0.655), name, 0.098, ink, font=FONT_DISPLAY, slant=0.16)
            gfx.text((-1.52, 0, 0.555), sub, 0.042, ink2, font=FONT_SMALL, slant=0.16)
            gfx.text((1.16, 0, 0.655), 'AFTERBURN', 0.050, ink2, font=FONT_DISPLAY, slant=0.16)
            gfx.text((0.92, 0, 0.455), 'V8  //  4X4', 0.036, ink, font=FONT_TECH, slant=0.16)
        elif view.name == 'TOP':
            # twin hood + roof racing stripes
            for a, b in ((0.075, 0.205), (-0.205, -0.075)):
                gfx.poly([(0.56, a, 0), (1.93, a, 0), (1.93, b, 0), (0.56, b, 0)], ink)
                gfx.poly([(-0.86, a, 0), (0.12, a, 0), (0.12, b, 0), (-0.86, b, 0)], ink)
            # thin pinstripes outside the main ones on the hood
            for a, b in ((0.235, 0.265), (-0.265, -0.235)):
                gfx.poly([(0.62, a, 0), (1.90, a, 0), (1.90, b, 0), (0.62, b, 0)], ink2)
            # roof number
            gfx.text((-0.38, 0.0, 1.55), num, 0.30, ink2, font=FONT_NUMBER)
        elif view.name == 'REAR':
            gfx.text((0, 0, 0.675), name, 0.074, ink, font=FONT_DISPLAY, slant=0.14)
            gfx.text((0, 0, 0.435), 'AFTERBURN  //  ' + sub, 0.038, ink2, font=FONT_SMALL)
            gfx.rect((-0.44, 0, 0.495), (0.44, 0, 0.520), ink)
        elif view.name == 'FRONT':
            gfx.text((0, 0, 0.672), 'AFTERBURN', 0.052, ink2, font=FONT_DISPLAY, slant=0.10)

    elif car_key == 'RidgeBreaker':
        if view.name in ('SIDE_L', 'SIDE_R'):
            # sweeping rally bands rising to the rear
            gfx.poly([(-2.02, 0, 0.430), (1.22, 0, 0.205), (1.22, 0, 0.380), (-2.02, 0, 0.640)], ink)
            gfx.poly([(-2.02, 0, 0.675), (1.22, 0, 0.425), (1.22, 0, 0.480), (-2.02, 0, 0.745)], ink2)
            gfx.poly([(-2.05, 0, 0.185), (-1.15, 0, 0.205), (-1.15, 0, 0.235), (-2.05, 0, 0.215)], dark)
            # door roundel + number
            gfx.ellipse((-0.10, 0, 0.56), 0.225, 0.225, fill=ink)
            gfx.ellipse((-0.10, 0, 0.56), 0.180, 0.180, fill=dark)
            gfx.text((-0.10, 0, 0.56), num, 0.235, ink, font=FONT_NUMBER)
            # names
            gfx.text((-1.58, 0, 0.70), name, 0.088, ink, font=FONT_DISPLAY, slant=0.15)
            gfx.text((-1.55, 0, 0.615), sub, 0.040, ink2, font=FONT_SMALL, slant=0.15)
            gfx.text((1.28, 0, 0.745), 'AFTERBURN', 0.046, ink2, font=FONT_DISPLAY, slant=0.15)
            gfx.text((0.86, 0, 0.425), 'Dakar spec  //  4X4', 0.032, ink, font=FONT_TECH, slant=0.15)
        elif view.name == 'TOP':
            for a, b in ((0.300, 0.395), (-0.395, -0.300)):
                gfx.poly([(0.82, a, 0), (1.84, a, 0), (1.84, b, 0), (0.82, b, 0)], ink)
            for a, b in ((0.47, 0.50), (-0.50, -0.47)):
                gfx.poly([(0.86, a, 0), (1.80, a, 0), (1.80, b, 0), (0.86, b, 0)], ink2)
            # roof panel accent stripe pair (rack sits above it)
            for a, b in ((0.30, 0.36), (-0.36, -0.30)):
                gfx.poly([(-1.62, a, 0), (0.30, a, 0), (0.30, b, 0), (-1.62, b, 0)], ink)
        elif view.name == 'REAR':
            gfx.text((-0.52, 0, 0.50), num, 0.20, ink, font=FONT_NUMBER, slant=0.12)
            gfx.text((0.55, 0, 0.52), 'RIDGE', 0.070, ink, font=FONT_DISPLAY, slant=0.12)
            gfx.text((0.55, 0, 0.445), 'BREAKER', 0.052, ink2, font=FONT_DISPLAY, slant=0.12)
            gfx.text((0, 0, 0.985), 'AFTERBURN', 0.040, ink2, font=FONT_DISPLAY)
        elif view.name == 'FRONT':
            gfx.text((0, 0, 0.975), 'AFTERBURN', 0.050, ink2, font=FONT_DISPLAY, slant=0.08)

    elif car_key == 'SandViper':
        if view.name in ('SIDE_L', 'SIDE_R'):
            # pod stripe + pod roundel + names
            gfx.poly([(-0.86, 0, 0.352), (0.60, 0, 0.352), (0.60, 0, 0.418), (-0.86, 0, 0.418)], ink)
            gfx.ellipse((-0.30, 0, 0.525), 0.158, 0.158, fill=ink)
            gfx.ellipse((-0.30, 0, 0.525), 0.122, 0.122, fill=dark)
            gfx.text((-0.30, 0, 0.525), num, 0.155, ink, font=FONT_NUMBER)
            gfx.text((-0.08, 0, 0.293), name, 0.050, ink, font=FONT_DISPLAY, slant=0.18)
            gfx.text((1.40, 0, 0.275), 'AFTERBURN', 0.044, ink2, font=FONT_DISPLAY, slant=0.22)
            # wing endplate
            gfx.text((-1.82, 0, 1.135), 'AFTERBURN', 0.070, ink, font=FONT_DISPLAY, slant=0.12)
            gfx.text((-1.82, 0, 1.045), num, 0.085, ink2, font=FONT_NUMBER)
        elif view.name == 'TOP':
            # nose triple stripe
            gfx.poly([(0.64, -0.046, 0), (1.97, -0.03, 0), (1.97, 0.03, 0), (0.64, 0.046, 0)], ink)
            for a, b in ((0.135, 0.172), (-0.172, -0.135)):
                gfx.poly([(0.68, a, 0), (1.86, a * 0.78, 0), (1.86, b * 0.78, 0), (0.68, b, 0)], ink2)
            # nose number
            gfx.text((1.42, 0, 0.40), num, 0.10, ink2, font=FONT_NUMBER, slant=0.15)
            # rear wing top text
            gfx.text((-1.80, 0, 1.20), 'AFTERBURN', 0.11, ink, font=FONT_DISPLAY, slant=0.0)
        elif view.name == 'REAR':
            gfx.text((0, 0, 0.62), name, 0.075, ink, font=FONT_DISPLAY, slant=0.12)
            gfx.text((0, 0, 0.545), 'AFTERBURN', 0.038, ink2, font=FONT_SMALL)
        elif view.name == 'FRONT':
            gfx.text((0, 0, 0.085), num, 0.075, ink2, font=FONT_NUMBER, slant=0.15)


# ============================================================================
#  High level bake entry points
# ============================================================================
def bake_car(obj, car_key, liveries, out_dir, cfg):
    """Bake 4 livery BaseColor atlases + shared Normal / ORM / Emissive for a car body."""
    os.makedirs(out_dir, exist_ok=True)
    views = car_views(cfg.get('atlas', 4096))
    apply_box_uv(obj, views)
    bufs = rasterize(obj, views)
    kinds = slot_kinds(obj.data)
    # pack shared channels at 2048 for atlas 4096 (keeps runtime memory sane)
    shared_sz = cfg.get('shared_size', 2048)
    for li, lv in enumerate(liveries):
        acc = AtlasAccum(views[0].atlas)
        first = (li == 0)
        for vi, view in enumerate(views):
            gfx = None
            if lv.get('has_gfx', True):
                gl = GfxLayer(view, ss=2)
                draw_livery(car_key, view, gl, lv)
                gfx = gl.layer_array()
            res = paint_view(view, bufs[vi], lv, kinds, cfg, gfx=gfx)
            acc.put(view, res, with_shared=first)
            del res
        bc_path = os.path.join(out_dir, 'T_Car%s_BC_%d.png' % (car_key, li))
        _save_rgb(acc.bc, bc_path)
        if first:
            _save_rgb(acc.nrm, os.path.join(out_dir, 'T_Car%s_N.png' % car_key), shared_sz)
            _save_rgb(acc.orm, os.path.join(out_dir, 'T_Car%s_ORM.png' % car_key), shared_sz)
            _save_rgb(acc.emis, os.path.join(out_dir, 'T_Car%s_E.png' % car_key), cfg.get('emis_size', 2048))
        print('[FuelRace] baked %s livery %d -> %s' % (car_key, li, bc_path))
        del acc


def draw_wheel_graphics(view, gfx, wcfg, lv):
    """Sidewall lettering is texture-only (never geometry)."""
    if view.name not in ('PY', 'NY'):
        return
    R = wcfg['R']; Rr = wcfg['Rr']
    r_mid = (R + Rr) * 0.5 + 0.008
    brand = wcfg.get('brand', 'AFTERBURN')
    model = wcfg.get('model', 'GRIP-X  M/T')
    size_txt = wcfg.get('size_txt', '35X12.50 R15')
    white = (206, 202, 188, 235)
    grey = (168, 166, 158, 215)
    # top arc brand
    gfx.text((0.0, 0, r_mid + 0.010), brand, R * 0.125, white, font=FONT_DISPLAY)
    # bottom model + size
    gfx.text((0.0, 0, -r_mid - 0.002), model, R * 0.085, grey, font=FONT_DISPLAY)
    gfx.text((0.0, 0, -r_mid + R * 0.10), size_txt, R * 0.058, grey, font=FONT_SMALL)
    # side shoulders small ticks
    gfx.text((-r_mid * 0.86, 0, 0.0), '4X4', R * 0.07, grey, font=FONT_DISPLAY)


def bake_wheel(obj, wheel_key, wcfg, out_dir, cfg):
    os.makedirs(out_dir, exist_ok=True)
    atlas = cfg.get('atlas', 1024)
    views = wheel_views(atlas)
    apply_box_uv(obj, views)
    bufs = rasterize(obj, views)
    kinds = slot_kinds(obj.data)
    acc = AtlasAccum(atlas)
    lv = {'paint': (0.5, 0.5, 0.5), 'accent': (0.8, 0.8, 0.8), 'ink': (255, 255, 255, 255), 'ink2': (220, 220, 220, 255)}
    w_cfg = dict(cfg)
    w_cfg.setdefault('gfx_kinds', ('rubber', 'trim', 'black'))
    for vi, view in enumerate(views):
        gl = GfxLayer(view, ss=2)
        draw_wheel_graphics(view, gl, wcfg, lv)
        gfx = gl.layer_array()
        res = paint_view(view, bufs[vi], lv, kinds, w_cfg, gfx=gfx, wheel=wcfg)
        acc.put(view, res, with_shared=True)
        del res
    _save_rgb(acc.bc, os.path.join(out_dir, 'T_Wheel%s_BC.png' % wheel_key))
    _save_rgb(acc.nrm, os.path.join(out_dir, 'T_Wheel%s_N.png' % wheel_key))
    _save_rgb(acc.orm, os.path.join(out_dir, 'T_Wheel%s_ORM.png' % wheel_key))
    print('[FuelRace] baked wheel %s' % wheel_key)


# ---------------------------------------------------------------------------
#  Preview material for Blender Cycles verification renders
# ---------------------------------------------------------------------------
def make_preview_material(name, bc_path, n_path, orm_path, e_path=None):
    import bpy
    m = bpy.data.materials.get(name)
    if m is None:
        m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    for nd in list(nt.nodes):
        nt.nodes.remove(nd)
    out = nt.nodes.new('ShaderNodeOutputMaterial'); out.location = (500, 0)
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled'); bsdf.location = (200, 0)
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    tex = nt.nodes.new('ShaderNodeTexImage'); tex.location = (-500, 200)
    tex.image = bpy.data.images.load(bc_path, check_existing=True)
    nt.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])
    # ORM
    if orm_path and os.path.exists(orm_path):
        to = nt.nodes.new('ShaderNodeTexImage'); to.location = (-500, -100)
        to.image = bpy.data.images.load(orm_path, check_existing=True)
        to.image.colorspace_settings.name = 'Non-Color'
        sep = nt.nodes.new('ShaderNodeSeparateColor'); sep.location = (-200, -100)
        nt.links.new(to.outputs['Color'], sep.inputs['Color'])
        nt.links.new(sep.outputs['Green'], bsdf.inputs['Roughness'])
        nt.links.new(sep.outputs['Blue'], bsdf.inputs['Metallic'])
    if n_path and os.path.exists(n_path):
        tn = nt.nodes.new('ShaderNodeTexImage'); tn.location = (-500, -400)
        tn.image = bpy.data.images.load(n_path, check_existing=True)
        tn.image.colorspace_settings.name = 'Non-Color'
        nm = nt.nodes.new('ShaderNodeNormalMap'); nm.location = (-200, -400)
        nt.links.new(tn.outputs['Color'], nm.inputs['Color'])
        nt.links.new(nm.outputs['Normal'], bsdf.inputs['Normal'])
    if e_path and os.path.exists(e_path):
        te = nt.nodes.new('ShaderNodeTexImage'); te.location = (-500, 500)
        te.image = bpy.data.images.load(e_path, check_existing=True)
        nt.links.new(te.outputs['Color'], bsdf.inputs['Emission Color'])
        bsdf.inputs['Emission Strength'].default_value = 4.0
    return m