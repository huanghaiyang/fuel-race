"""Sinai 40 km x 40 km desert terrain composer (Gaea erosion data + Python baking).

v2 (40 km map)
--------------
World square: local metres (lx, ly) in [-20000, 20000]^2 -> Content/Data/SinaiHeight.bin 2049 x 2049
int16 centimetre height field (~19.53 m nodes). The 10-stage rally route keeps its original 4 km
footprint around the origin and all stage corridors / terrain features remain authored in those
metres, while the far field adds a true 40 km Sahara/Sinai landscape:
  * Red Sea shelf across the whole south-west half (coast line lx + ly = 0),
  * Gaea-eroded mountain ranges sampled over the full 40 km,
  * wind-blown far dune seas (900-1600 m wavelengths) across the north-east erg,
  * an enclosing dark-rock rim at 17-19.7 km,
  * the existing 10-stage rally identity (dunes, canyon, coast, wadi, salt, mountain, maze, gravel,
    city) preserved around the route, with a corridor flattened wide enough for 19.5 m terrain nodes.

Run: <python with numpy/PIL> Tools/gaea/compose_sinai_height.py
"""
import os
import struct
import sys
import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sinai_route import HALF_M, STAGE_HALF_W_M, STAGE_CLEAR_M, GATE_CONTROLS, route_samples

WORLD_HALF = 20000.0          # 40 km x 40 km
CELLS = 2048                  # 2049 x 2049 nodes, 19.53125 m spacing
N = CELLS + 1
STEP = (2.0 * WORLD_HALF) / CELLS
RAMP = 230.0                  # route mountain-clearance ramp (route-local metres)
GAEA_ERO = r'D:\GaeaWork\Builds\dbg1\001\dbg_ero_Out.png'
OUT_BIN = r'D:\sgames\fuel-race\Content\Data\SinaiHeight.bin'
OUT_PREVIEW = r'D:\sgames\fuel-race\.tmp\gaea_test\final_hillshade_40km.png'
# Erosion2 output value range measured from the Gaea export (PNG16 sample min/max).
ERO_LO, ERO_HI = 3513.0, 12391.0


def SS(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _hash01(ix, iy, seed):
    ix = np.asarray(ix).astype(np.int64)
    iy = np.asarray(iy).astype(np.int64)
    h = (ix * 374761393 + iy * 668265263 + np.int64(seed) * 2147483647) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    h = h ^ (h >> 16)
    return (h & 0xFFFFFF).astype(np.float32) / 16777215.0


def vnoise(x, y, seed):
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx = (x - ix).astype(np.float32)
    fy = (y - iy).astype(np.float32)
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    a = _hash01(ix, iy, seed)
    b = _hash01(ix + 1, iy, seed)
    c = _hash01(ix, iy + 1, seed)
    d = _hash01(ix + 1, iy + 1, seed)
    return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy


def fbm(x, y, octaves, seed):
    s = np.zeros_like(x, dtype=np.float32)
    amp, norm, freq = 0.5, 0.0, 1.0
    for i in range(octaves):
        s += amp * (vnoise(x * freq, y * freq, seed + i * 37) * 2.0 - 1.0)
        norm += amp
        amp *= 0.5
        freq *= 2.03
    return s / norm


def ridged(x, y, octaves, seed):
    s = np.zeros_like(x, dtype=np.float32)
    amp, norm, freq = 0.5, 0.0, 1.0
    for i in range(octaves):
        n = 1.0 - np.abs(vnoise(x * freq, y * freq, seed + i * 53) * 2.0 - 1.0)
        s += amp * n * n
        norm += amp
        amp *= 0.5
        freq *= 2.07
    return s / norm


def sample_world(field, lx, ly, half=WORLD_HALF):
    """field[row0=north, col0=west], pixel centres; sample at local metres (lx, ly)."""
    h, w = field.shape
    col = np.clip(((lx + half) / (2.0 * half)) * w - 0.5, 0.0, w - 1.001)
    row = np.clip(((half - ly) / (2.0 * half)) * h - 0.5, 0.0, h - 1.001)
    c0 = np.floor(col).astype(np.int32)
    r0 = np.floor(row).astype(np.int32)
    fc = (col - c0).astype(np.float32)
    fr = (row - r0).astype(np.float32)
    a = field[r0, c0]
    b = field[r0, c0 + 1]
    c = field[r0 + 1, c0]
    d = field[r0 + 1, c0 + 1]
    return ((a + (b - a) * fc) + ((c + (d - c) * fc) - (a + (b - a) * fc)) * fr).astype(np.float32)


def catmull(p0, p1, p2, p3, t):
    t2 = t * t
    t3 = t2 * t
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3)


def route_arrays():
    """Fine route samples + per-sample stage, half width, clearance, arc length, T7 param."""
    pts, stages = route_samples(16)
    n = len(pts)
    hw = np.array([STAGE_HALF_W_M[s] for s in stages], np.float32)
    clr = np.array([STAGE_CLEAR_M[s] for s in stages], np.float32)
    arc = np.zeros(n, np.float64)
    for i in range(1, n):
        arc[i] = arc[i - 1] + np.hypot(*(pts[i] - pts[i - 1]))
    t7 = np.zeros(n, np.float32)
    idx7 = np.where(stages == 6)[0]
    a0, a1 = arc[idx7[0]], arc[idx7[-1]]
    t7[idx7] = ((arc[idx7] - a0) / max(a1 - a0, 1e-6)).astype(np.float32)
    return pts, stages, hw, clr, t7


def main():
    xs = (-WORLD_HALF + np.arange(N) * STEP).astype(np.float32)
    ys = (-WORLD_HALF + np.arange(N) * STEP).astype(np.float32)
    LX, LY = np.meshgrid(xs, ys)                 # [j (south->north), i (west->east)]
    print('grid %dx%d step %.4f m  extent %.0f km' % (N, N, STEP, 2.0 * WORLD_HALF / 1000.0), flush=True)

    # ------------------------------------------------------------------ route distance fields (route-local metres)
    pts, stages, hw_s, clr_s, t7_s = route_arrays()
    ns = len(pts)
    BIG = 50000.0
    D = [np.full((N, N), BIG, np.float32) for _ in range(10)]
    mask = np.ones((N, N), np.float32)
    dNear = np.full((N, N), BIG, np.float32)
    sNear = np.full((N, N), -1, np.int32)
    tNear = np.zeros((N, N), np.float32)
    sNear7 = np.full((N, N), -1, np.int32)
    # 19.5 m nodes need a wider flat shelf than the old 3.9 m grid; 46 m still keeps the route as the focus.
    corridor_r = float(np.max(hw_s) + 48.0)

    def bbox(x0, x1, y0, y1, r):
        i0 = max(int(np.floor((x0 - r + WORLD_HALF) / STEP)), 0)
        i1 = min(int(np.ceil((x1 + r + WORLD_HALF) / STEP)) + 1, N)
        j0 = max(int(np.floor((y0 - r + WORLD_HALF) / STEP)), 0)
        j1 = min(int(np.ceil((y1 + r + WORLD_HALF) / STEP)) + 1, N)
        return i0, i1, j0, j1

    for i in range(ns - 1):
        ax, ay = pts[i]
        bx, by = pts[i + 1]
        st = int(stages[i])
        reach = float(clr_s[i] + RAMP)
        i0, i1, j0, j1 = bbox(min(ax, bx), max(ax, bx), min(ay, by), max(ay, by), reach)
        if i1 <= i0 or j1 <= j0:
            continue
        gx = LX[j0:j1, i0:i1] - ax
        gy = LY[j0:j1, i0:i1] - ay
        dx, dy = bx - ax, by - ay
        l2 = dx * dx + dy * dy
        t = np.clip((gx * dx + gy * dy) / max(l2, 1e-9), 0.0, 1.0)
        d = np.sqrt((gx - dx * t) ** 2 + (gy - dy * t) ** 2).astype(np.float32)
        sub = D[st][j0:j1, i0:i1]
        np.minimum(sub, d, out=sub)
        if reach >= 200.0 or st == 6:
            tt = np.clip((d - clr_s[i]) / RAMP, 0.0, 1.0)
            s = tt * tt * (3.0 - 2.0 * tt)
            msub = mask[j0:j1, i0:i1]
            np.minimum(msub, s, out=msub)
        ci0, ci1, cj0, cj1 = bbox(min(ax, bx), max(ax, bx), min(ay, by), max(ay, by), corridor_r)
        if ci1 > ci0 and cj1 > cj0:
            cgx = LX[cj0:cj1, ci0:ci1] - ax
            cgy = LY[cj0:cj1, ci0:ci1] - ay
            ct = np.clip((cgx * dx + cgy * dy) / max(l2, 1e-9), 0.0, 1.0)
            cd = np.sqrt((cgx - dx * ct) ** 2 + (cgy - dy * ct) ** 2).astype(np.float32)
            csub = dNear[cj0:cj1, ci0:ci1]
            sel = cd < csub
            csub[sel] = cd[sel]
            ssub = sNear[cj0:cj1, ci0:ci1]
            ssub[sel] = i
            tsub = tNear[cj0:cj1, ci0:ci1]
            tsub[sel] = ct[sel]

    d7best = np.full((N, N), 1e9, np.float32)
    for i in np.where(stages == 6)[0]:
        px, py = pts[i]
        i0, i1, j0, j1 = bbox(px, px, py, py, 380.0)
        dd = np.sqrt((LX[j0:j1, i0:i1] - px) ** 2 + (LY[j0:j1, i0:i1] - py) ** 2).astype(np.float32)
        sub = d7best[j0:j1, i0:i1]
        upd = dd < sub
        sub[upd] = dd[upd]
        sNear7[j0:j1, i0:i1][upd] = i

    DRoute = D[0].copy()
    for k in range(1, 10):
        np.minimum(DRoute, D[k], out=DRoute)
    print('route D fields ready', flush=True)

    # ------------------------------------------------------------------ Gaea eroded mountain relief over 40 km
    ero = np.array(Image.open(GAEA_ERO)).astype(np.float32)
    gm = np.clip(sample_world(ero, LX, LY), ERO_LO, ERO_HI)
    gm = ((gm - ERO_LO) / (ERO_HI - ERO_LO)).astype(np.float32)

    coastD = ((LX + LY) * 0.70710678).astype(np.float32)

    # ------------------------------------------------------------------ base desert + wind corrugation + 40 km macro
    base = (5.0
            + 2.4 * fbm(LX * 0.0020 + 3.1, LY * 0.0020 - 1.7, 4, 111)
            + 3.2 * (0.5 + 0.5 * fbm(LX * 0.0036 + 9.2, LY * 0.0036 + 2.4, 3, 123))
            + 2.4 * ridged(LX * 0.0075 + 1.3, LY * 0.0075 + 5.1, 3, 131)
            + 9.0 * fbm(LX * 0.000115 + 4.2, LY * 0.000115 + 1.4, 3, 151)).astype(np.float32)
    H = base + (0.42 * np.sin((LX * 0.86 + LY * 0.38) * 0.185 + 2.6 * fbm(LX * 0.004 + 2.0, LY * 0.004 + 6.0, 2, 141))).astype(np.float32)

    # Red Sea shelf across the south-west half: deep floor -> wide turquoise shelf -> beach berm -> desert
    Hc = (-20.0) + (base + 20.0) * SS(-220.0, 360.0, coastD)
    Hc = Hc + 1.8 * SS(0.0, 160.0, coastD) * (1.0 - SS(160.0, 620.0, coastD)) * (0.7 + 0.3 * fbm(LX * 0.012, LY * 0.012, 2, 137))
    H = np.where(coastD < 360.0, Hc, H).astype(np.float32)
    seaLand = SS(-200.0, 120.0, coastD)

    # ------------------------------------------------------------------ near-route wind-blown dunes (stage identity)
    theta = np.radians(38.0)
    U = (LX * np.cos(theta) + LY * np.sin(theta)).astype(np.float32)

    def dune_field(lam, amp, seed, warp_scale=0.55, crest_pow=1.15, warp_freq=0.0042, small_freq=0.011):
        warp = fbm(LX * warp_freq + 2.0, LY * warp_freq + 7.0, 3, 401)
        hmod = 0.52 + 0.48 * ridged(LX * 0.0055 + 4.0, LY * 0.0055 + 2.0, 2, 409)
        ph = U / lam + warp_scale * warp + 0.16 * fbm(LX * small_freq + 1.0, LY * small_freq + 3.0, 2, seed)
        t = ph - np.floor(ph)
        a = 0.74
        tw = np.clip(t / a, 0.0, 1.0)
        wind = tw * tw * (3.0 - 2.0 * tw)
        ts = np.clip((t - a) / (1.0 - a), 0.0, 1.0)
        slip = 1.0 - (ts * ts * (3.0 - 2.0 * ts))
        prof = np.where(t < a, wind, slip)
        return (amp * hmod * np.power(np.clip(prof, 0.0, 1.0), crest_pow)).astype(np.float32)

    wSS2 = (1.0 - SS(120.0, 420.0, D[1])).astype(np.float32)
    wSS8 = (1.0 - SS(60.0, 200.0, D[7])).astype(np.float32)
    dune_ss2 = dune_field(186.0, 27.0, 421) * wSS2 * SS(10.0, 92.0, DRoute)
    dune_ss2 += dune_field(355.0, 16.0, 423, warp_scale=0.7) * wSS2 * SS(70.0, 240.0, DRoute)
    dune_ss2 *= seaLand
    openW = (1.0 - SS(20.0, 150.0, DRoute)) * (1.0 - 0.5 * wSS2) * (1.0 - SS(5.0, 40.0, D[4])) * (1.0 - SS(15.0, 70.0, D[8])) * seaLand
    dune_open = dune_field(238.0, 6.5, 431, warp_scale=0.6) * openW
    H = H + dune_ss2 + dune_open

    # ------------------------------------------------------------------ far-field ergs (900-1800 m dunes over the 40 km map)
    farMask = SS(850.0, 2500.0, DRoute) * seaLand * (1.0 - SS(0.10, 0.42, gm)).astype(np.float32)
    far_erg = (dune_field(980.0, 34.0, 461, warp_scale=0.62, warp_freq=0.00042, small_freq=0.0011)
               + dune_field(1720.0, 22.0, 463, warp_scale=0.72, warp_freq=0.00030, small_freq=0.0008)) * farMask
    H = H + far_erg.astype(np.float32)

    # ------------------------------------------------------------------ Gaea eroded mountain massifs (kept clear of every stage)
    saltW = (1.0 - SS(125.0, 195.0, D[5])).astype(np.float32)
    cityW = (1.0 - SS(100.0, 215.0, D[9])).astype(np.float32)
    mtnMask = (mask * (1.0 - saltW) * (1.0 - cityW) * seaLand).astype(np.float32)
    # 40 km mountain ranges: Gaea peaks span 3-6 km, up to ~240 m, with a crag layer for silhouette detail.
    Hm = (mtnMask * (10.0 + 190.0 * np.power(gm, 1.25))
          + mtnMask * 5.0 * ridged(LX * 0.0032 + 3.0, LY * 0.0032 + 8.0, 3, 443))
    H = H + Hm.astype(np.float32)

    # Enclosing dark-rock rim at the 40 km map edge (keeps the playable square finite and gives a horizon wall).
    edge = np.maximum(np.abs(LX), np.abs(LY))
    rim = SS(16800.0, 19700.0, edge)
    H = H + (rim * seaLand * (42.0 + 68.0 * gm + 36.0 * ridged(LX * 0.0019 + 6.0, LY * 0.0019 + 2.0, 3, 447))).astype(np.float32)

    # ------------------------------------------------------------------ SS3 rock canyon slot (red sandstone rim)
    DC3 = D[2]
    W3 = 1.0 - SS(95.0, 150.0, DC3)
    plateau3 = (base + 12.0 + 4.0 * (0.5 + 0.5 * fbm(LX * 0.004 + 7.7, LY * 0.004 + 3.3, 3, 223))
                + 3.0 * ridged(LX * 0.009 + 2.0, LY * 0.009 + 6.0, 2, 227))
    floor3 = base * 0.5 + 1.6
    edgeW3 = DC3 + 2.5 * fbm(LX * 0.03 + 1.0, LY * 0.03 + 4.0, 2, 229)
    cyn3 = SS(24.0, 62.0, edgeW3)
    HR3 = floor3 + (plateau3 - floor3) * cyn3
    HR3 = HR3 + 1.6 * np.sin(HR3 * 0.55 + 1.0) * cyn3 + 2.4 * ridged(LX * 0.022 + 5.0, LY * 0.022 + 2.0, 2, 231) * cyn3
    H = H + (HR3 - H) * W3

    # ------------------------------------------------------------------ SS4 coastal gravel shelf
    W4 = 1.0 - SS(70.0, 230.0, D[3])
    H = H + W4 * (1.4 + 3.0 * (0.5 + 0.5 * fbm(LX * 0.0075 + 3.0, LY * 0.0075 + 8.0, 3, 233)))

    # ------------------------------------------------------------------ SS5 dry braided wadi
    W5 = 1.0 - SS(45.0, 120.0, D[4])
    bed5 = base * 0.45 - 0.8
    bank5 = base + 2.6
    T5 = SS(13.0, 38.0, D[4] + 4.0 * fbm(LX * 0.025 + 2.0, LY * 0.025 + 7.0, 2, 237))
    H = H + ((bed5 + (bank5 - bed5) * T5) - H) * W5

    # ------------------------------------------------------------------ SS6 sabkha salt pan
    W6 = 1.0 - SS(125.0, 195.0, D[5])
    target6 = 2.0 + 0.35 * fbm(LX * 0.01 + 5.0, LY * 0.01 + 1.0, 2, 239)
    H = H + (target6 - H) * W6

    # ------------------------------------------------------------------ SS7 mountain climb: ridge along the stage
    W7 = 1.0 - SS(130.0, 380.0, D[6])
    T7 = np.where(sNear7 >= 0, t7_s[np.clip(sNear7, 0, ns - 1)], 0.0).astype(np.float32)
    Ridge7 = 46.0 * np.power(np.maximum(0.0, np.sin(np.pi * np.clip(T7, 0.0, 1.0))), 1.35)
    Main7 = Ridge7 * np.exp(-np.power(D[6] / 175.0, 1.7))
    Shoulder7 = 24.0 * np.exp(-np.square(D[6] / 300.0)) * (0.68 + 0.32 * fbm(LX * 0.006 + 2.2, LY * 0.006 + 7.1, 3, 241))
    Crags7 = 27.0 * ridged(LX * 0.016 + 8.0, LY * 0.016 + 1.0, 3, 243) * np.exp(-np.square(D[6] / 250.0)) * SS(18.0, 88.0, D[6])
    HM7 = base + 5.0 + Main7 + Shoulder7 + Crags7
    HM7 = HM7 + 2.8 * np.sin(HM7 * 0.46 + 1.3) * SS(22.0, 60.0, D[6])
    W7b = np.maximum(W7, 1.0 - SS(130.0, 300.0, D[6]))
    H = H + (np.maximum(H, HM7) - H) * W7b

    # ------------------------------------------------------------------ SS8 dune maze (tight golden dunes added after SS7)
    dune_ss8 = dune_field(104.0, 12.0, 451, warp_scale=0.62, crest_pow=1.08) * wSS8 * SS(8.0, 58.0, DRoute) * seaLand
    H = H + dune_ss8

    # ------------------------------------------------------------------ SS9 rough gravel shelf
    W9 = 1.0 - SS(70.0, 180.0, D[8])
    H = H + W9 * (1.2 + 1.8 * fbm(LX * 0.016 + 3.3, LY * 0.016 + 9.1, 3, 261) + 1.3 * np.abs(fbm(LX * 0.045 + 1.0, LY * 0.045 + 6.0, 2, 263)))

    # ------------------------------------------------------------------ SS10 Sharm El-Sheikh coastal shelf
    W10 = 1.0 - SS(100.0, 215.0, D[9])
    target10 = 4.0 + 0.5 * fbm(LX * 0.012 + 4.0, LY * 0.012 + 2.0, 2, 267)
    H = H + (target10 - H) * W10

    # ------------------------------------------------------------------ coastal land clamp: never let the inland
    # shelf / SS1 / SS4 corridor sink below the z=0 sea plane (it caused the sea to cover the beach road).
    landN = (0.62 + 0.38 * (0.5 + 0.5 * fbm(LX * 0.0038 + 2.0, LY * 0.0038 + 5.0, 3, 269))).astype(np.float32)
    landMin = (1.25 + 1.05 * SS(0.0, 260.0, coastD) * landN + 1.9 * SS(180.0, 900.0, coastD)).astype(np.float32)
    landT = SS(-8.0, 26.0, coastD)
    H = (H * (1.0 - landT) + np.maximum(H, landMin) * landT).astype(np.float32)

    # ------------------------------------------------------------------ corridor grading along the racing curve
    Hraw = H.copy()

    def sample_grid(field, qx, qy):
        fx = np.clip((qx + WORLD_HALF) / STEP, 0.0, N - 1.001)
        fy = np.clip((qy + WORLD_HALF) / STEP, 0.0, N - 1.001)
        ix = np.floor(fx).astype(np.int32)
        iy = np.floor(fy).astype(np.int32)
        u = (fx - ix).astype(np.float32)
        v = (fy - iy).astype(np.float32)
        za = field[iy, ix]; zb = field[iy, ix + 1]
        zc = field[iy + 1, ix]; zd = field[iy + 1, ix + 1]
        return np.where(u + v <= 1.0,
                        za + u * (zb - za) + v * (zc - za),
                        zd + (1.0 - u) * (zc - zd) + (1.0 - v) * (zb - zd)).astype(np.float32)

    Z0 = sample_grid(Hraw, pts[:, 0], pts[:, 1])
    Z = Z0.astype(np.float64).copy()
    for _ in range(3):
        Zp = np.pad(Z, 7, mode='edge')
        Z = np.convolve(Zp, np.ones(15) / 15.0, mode='valid')
    Zroute = Z.astype(np.float32)

    valid = sNear >= 0
    sIdx = np.clip(sNear, 0, ns - 1)
    hwNode = hw_s[sIdx]
    # Flat shelf >= route half-width + 18 m so every 19.5 m terrain node touching the road ribbon is graded to the
    # same smoothed centreline height; the blend then eases out to +58 m.
    Wc = np.where(valid, 1.0 - SS(hwNode + 18.0, hwNode + 58.0, dNear), 0.0).astype(np.float32)
    sNext = np.minimum(sIdx + 1, ns - 1)
    Ztarget = (Zroute[sIdx] * (1.0 - tNear) + Zroute[sNext] * tNear).astype(np.float32)
    H = Hraw + (Ztarget - Hraw) * Wc

    # ------------------------------------------------------------------ report
    Hs = H.astype(np.float32)
    print('height range m: %.2f .. %.2f  mean %.2f' % (Hs.min(), Hs.max(), Hs.mean()))
    seg_len = np.hypot(np.diff(pts[:, 0]), np.diff(pts[:, 1]))
    grade = np.abs(np.diff(Zroute)) / np.maximum(seg_len, 1e-3)
    for k in range(10):
        idx = np.where(stages == k)[0]
        if len(idx) > 1:
            g = grade[idx[:-1]]
            print('SS%-2d len %6.1f m  z %.1f..%.1f m  grade max %.1f%% mean %.1f%%  clearance %.0f m' % (
                k + 1, seg_len[idx[:-1]].sum(), Zroute[idx].min(), Zroute[idx].max(), g.max() * 100, g.mean() * 100, np.median(clr_s[idx])))
    off = sample_grid(H, pts[:, 0], pts[:, 1]) - Zroute
    print('route centre |baked - Zroute| max %.4f m' % np.abs(off).max())
    inroad = valid & (dNear < hwNode - 0.5)
    print('corridor nodes inside ribbon:', int(inroad.sum()), ' max |H-Ztarget| = %.4f m' % np.abs(H[inroad] - Ztarget[inroad]).max())
    sea_area = float((Hs < 0).mean()) * 100.0
    print('below sea level: %.1f%% of map; land > 60 m: %.1f%%; land > 120 m: %.1f%%' % (
        sea_area, float((Hs > 60).mean()) * 100.0, float((Hs > 120).mean()) * 100.0))

    # ------------------------------------------------------------------ bake binary
    os.makedirs(os.path.dirname(OUT_BIN), exist_ok=True)
    q = np.rint(np.clip(Hs * 100.0, -30000.0, 31600.0)).astype('<i2')
    with open(OUT_BIN, 'wb') as f:
        f.write(b'FSHR')
        f.write(struct.pack('<iif', 1, N, STEP * 100.0))
        f.write(q.tobytes())
    print('wrote', OUT_BIN, os.path.getsize(OUT_BIN), 'bytes')

    # ------------------------------------------------------------------ hillshade preview (north up)
    gy, gx = np.gradient(Hs, STEP)
    slope = 1.0 / np.sqrt(gx * gx + gy * gy + 1.0)
    nx, ny, nz = -gx * slope, -gy * slope, slope
    lx_, ly_, lz_ = -0.55, 0.45, 0.70
    ln = np.sqrt(lx_ * lx_ + ly_ * ly_ + lz_ * lz_)
    shade = np.clip((nx * lx_ + ny * ly_ + nz * lz_) / ln, 0.0, 1.0)
    img = (shade * 255.0).astype(np.uint8)[::-1]
    rgb = np.stack([img, img, img], axis=-1).copy()
    # tint sea + draw the rally route and the 40 km boundary
    sea_img = (q[::-1] < 0)
    rgb[sea_img] = (rgb[sea_img] * np.array([0.35, 0.65, 1.0])).astype(np.uint8)
    p = np.rint((pts + WORLD_HALF) / STEP).astype(np.int32)
    p[:, 0] = np.clip(p[:, 0], 0, N - 1); p[:, 1] = np.clip(p[:, 1], 0, N - 1)
    for i in range(ns - 1):
        x0, y0 = p[i]; x1, y1 = p[i + 1]
        for t in np.linspace(0, 1, 4):
            cx = int(x0 + (x1 - x0) * t); cy = int((N - 1 - (y0 + (y1 - y0) * t)))
            rgb[max(cy - 1, 0):cy + 2, max(cx - 1, 0):cx + 2] = (255, 60, 20)
    os.makedirs(os.path.dirname(OUT_PREVIEW), exist_ok=True)
    im = Image.fromarray(rgb).resize((1024, 1024), Image.LANCZOS)
    d = ImageDraw.Draw(im)
    d.rectangle([2, 2, 1021, 1021], outline=(255, 235, 90), width=3)
    im.save(OUT_PREVIEW)
    print('preview', OUT_PREVIEW)


if __name__ == '__main__':
    main()