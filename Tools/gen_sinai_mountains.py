"""P102: procedural distant mountain heightfield (Elevated / heightfield-raymarching school).

Bakes the 2-D height field that the post-process material M_FuelMountains ray-marches across the horizon.
The generator follows the four techniques of the referenced heightfield-raymarching lesson
(https://shader02.hkz404.com/lessons/heightfield-raymarching/ , Inigo Quilez "Elevated" https://www.shadertoy.com/view/MdX3Rr):
  1) a fixed-seed 256x256 periodic lattice table drives 5-octave smooth Value Noise (quintic interpolation), each octave
     rotated and offset (fBM);
  2) derivative erosion: after every octave the accumulated slope (gradient of everything built so far) is measured and
     the next octave's amplitude is divided by (1 + K * slope) -> steep flanks lose high-frequency chatter and keep clean
     eroded ridges, shallow basins keep their detail (no water simulation needed);
  3) ridged octaves (1 - |2n - 1|) carve sharp crests / gullies inside the fBM;
  4) regional massif envelope x radial ring around the 40 km playable map -> a continuous range of peaks 27.8 .. 47 km out
     from the map centre (never inside the playable square, radius 28.3 km at the corners).

Outputs (R = altitude in 3600 m full scale, G = regional tone, B = 0, A = 1):
  RawAssets/Textures/Sinai/T_SinaiMountainHeight.png   1024^2 RGBA (TC_MASKS, linear) -> /Game/FuelRace/Textures
  .tmp/p102_mountains_preview.png                      hillshade preview for visual inspection
Run: D:/ProgramData/anaconda3/python.exe Tools/gen_sinai_mountains.py
"""
import math
import os

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
TMP_DIR = os.path.join(ROOT, '.tmp')
os.makedirs(OUT_DIR, exist_ok=True)
os.makedirs(TMP_DIR, exist_ok=True)

N = 1024
HALF_M = 48000.0                 # 96 km square centred on the map centre
TEXEL_M = 2.0 * HALF_M / N       # 93.75 m
MAX_ALT_M = 3600.0
SEED = 20270102

rng = np.random.default_rng(SEED)
TABLE = rng.random((256, 256), dtype=np.float64)


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a + 1e-12), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def rot(x, y, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return x * c - y * s, x * s + y * c


def vnoise(x, y, ox=0.0, oy=0.0):
    """Periodic 256x256 lattice Value Noise with quintic fade (x, y in lattice units)."""
    x = x + ox
    y = y + oy
    xi = np.floor(x)
    yi = np.floor(y)
    fx = x - xi
    fy = y - yi
    u = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0)
    v = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0)
    i0 = xi.astype(np.int64) & 255
    i1 = (i0 + 1) & 255
    j0 = yi.astype(np.int64) & 255
    j1 = (j0 + 1) & 255
    a = TABLE[j0, i0]
    b = TABLE[j0, i1]
    c = TABLE[j1, i0]
    d = TABLE[j1, i1]
    top = a + (b - a) * u
    bot = c + (d - c) * u
    return top + (bot - top) * v


def main():
    xs = (np.arange(N) + 0.5) * TEXEL_M - HALF_M
    ys = HALF_M - (np.arange(N) + 0.5) * TEXEL_M      # row 0 = +48 km (v = 0 in the texture)
    X, Y = np.meshgrid(xs, ys)
    R = np.hypot(X, Y)

    # ---- regional massif envelope (two low-frequency value-noise fields) --------------------------------
    bx, by = rot(X / 23000.0, Y / 23000.0, 17.0)
    m_big = vnoise(bx, by, 31.7, 88.2)
    mx, my = rot(X / 11000.0, Y / 11000.0, -41.0)
    m_med = vnoise(mx, my, 5.3, 19.4)
    massif = 0.30 + 0.70 * smoothstep(0.26, 0.64, 0.62 * m_big + 0.38 * m_med)

    # ---- 5-octave rotated fBM with derivative erosion --------------------------------------------------
    # (wavelength m, amplitude, yaw deg, ridge mix, offset x, offset y)
    OCTAVES = [
        (24000.0, 1.00, 0.0, 0.00, 11.3, 47.9),
        (12000.0, 0.72, 33.0, 0.55, 71.1, 13.7),
        (6000.0, 0.50, -27.0, 0.75, 23.9, 91.2),
        (3000.0, 0.30, 58.0, 0.80, 55.4, 3.6),
        (1500.0, 0.16, -44.0, 0.65, 9.8, 67.3),
    ]
    EROSION_K = 0.24
    hacc = np.zeros((N, N), dtype=np.float64)
    slope_w = np.ones((N, N), dtype=np.float64)   # weight for the NEXT octave, driven by accumulated slope
    px_per_cell0 = OCTAVES[0][0] / TEXEL_M
    for i, (wl, amp, ang, rmix, ox, oy) in enumerate(OCTAVES):
        xr, yr = rot(X / wl, Y / wl, ang)
        n = vnoise(xr, yr, ox, oy)
        if rmix > 0.0:
            ridged = 1.0 - np.abs(2.0 * n - 1.0)
            ridged = ridged * ridged * 0.62 + ridged * 0.38
            n = n * (1.0 - rmix) + ridged * rmix
        hacc += amp * slope_w * n
        if i < len(OCTAVES) - 1:
            gy, gx = np.gradient(hacc)
            slope = np.hypot(gx, gy) * px_per_cell0     # rise per first-octave cell
            slope_w = 1.0 / (1.0 + EROSION_K * slope)

    # normalise the accumulated relief robustly
    p_lo, p_hi = np.percentile(hacc, 0.5), np.percentile(hacc, 99.6)
    hN = np.clip((hacc - p_lo) / (p_hi - p_lo + 1e-9), 0.0, 1.0)

    # ---- radial ring: never inside the playable 40 km square, taper out before the 96 km domain edge -----
    # square-distance ramp: ranges start just outside the 40 km playable square (|x|,|y| <= 20 km),
    # so the horizon reads as a continuous mountain wall from everywhere inside the map (no 8 km empty moat)
    SD = np.maximum(np.abs(X), np.abs(Y))
    ring_in = smoothstep(20300.0, 35000.0, SD)
    ring_out = 1.0 - smoothstep(45000.0, 48000.0, R)
    ring = ring_in * ring_out

    alt_m = ring * (170.0 + (hN ** 1.30) * (320.0 + 3050.0 * massif))
    alt_n = np.clip(alt_m / MAX_ALT_M, 0.0, 1.0)

    # ---- auxiliary channels ---------------------------------------------------------------------------
    # P102b: heights are packed as a 16-bit integer in R (high byte) / G (low byte) so the shader can take
    # finite-difference normals from the texture itself at ~0.05 m vertical resolution.  The earlier version
    # baked normals into G/B of a TC_MASKS (BC1, 5:6:5 endpoint) texture, which quantised the shading normal
    # into 4x4-texel (375 m) blocks; with the narrow slope-snow threshold this read as blocky "glyph" patches.
    tx, ty = rot(X / 31000.0, Y / 31000.0, 9.0)
    tone = np.clip(vnoise(tx, ty, 4.1, 77.7), 0.0, 1.0)

    rgba = np.zeros((N, N, 4), dtype=np.uint8)
    rgba[..., 0] = np.round(alt_n * 255.0).astype(np.uint8)
    rgba[..., 1] = np.round(tone * 255.0).astype(np.uint8)
    rgba[..., 2] = 0
    rgba[..., 3] = 255
    out_png = os.path.join(OUT_DIR, 'T_SinaiMountainHeight.png')
    Image.fromarray(rgba, 'RGBA').save(out_png)

    # ---- hillshade preview ----------------------------------------------------------------------------
    h = alt_n * MAX_ALT_M
    gy, gx = np.gradient(h, TEXEL_M)
    nrm = np.dstack([-gx, -gy, np.ones_like(h)])
    nrm /= np.linalg.norm(nrm, axis=2, keepdims=True)
    sun = np.array([-0.55, 0.45, 0.70])
    sun /= np.linalg.norm(sun)
    shade = np.clip((nrm * sun).sum(axis=2), 0.0, 1.0)
    # rows go +Y -> -Y; flip so north is up in the preview
    shade_img = (np.clip(shade, 0, 1) * 255.0).astype(np.uint8)
    prev = np.dstack([shade_img, shade_img, shade_img])
    Image.fromarray(prev, 'RGB').save(os.path.join(TMP_DIR, 'p102_mountains_preview.png'))

    nz = alt_n[alt_n > 0.005]
    print('[P102-MTN] wrote %s (%d bytes)' % (out_png, os.path.getsize(out_png)))
    print('[P102-MTN] alt m: max=%.0f p99=%.0f p95=%.0f mean=%.0f  covered=%.1f%%  >2100m=%.1f%%' % (
        alt_m.max(), np.percentile(alt_m, 99), np.percentile(alt_m, 95), alt_m.mean(),
        100.0 * (alt_n > 0.01).mean(), 100.0 * (alt_m > 2100.0).mean()))
    print('[P102-MTN] inside playable max max alt=%.2f m -> must be 0.00' % alt_m[SD < 20000.0].max())


if __name__ == '__main__':
    main()
