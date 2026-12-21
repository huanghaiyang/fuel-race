"""Make the Sinai terrain grain (T_Sinai_Grain + T_Sinai_Grain_N) seamless.

The original grain was cut from a Poly Haven 'aerial_sand' aerial photo that is not
periodic; tiling its UVs over the 1 km terrain produced visible 16 m grid seams on
dunes (checkerboard artefact in the screenshots).  This script:
  1. reads RawAssets/Textures/Sinai/T_Sinai_Grain.png (4096^2 luminance albedo)
  2. half-shifts + cosine cross-fades a 15% border band on both axes (wrap-blend)
  3. re-derives a tangent-space DirectX normal map (T_Sinai_Grain_N.png) from the
     seamless height so albedo and relief stay aligned and are both tileable
Run:  <blender python> Tools/fix_grain_seamless.py
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, '.deps'))
import numpy as np            # noqa: E402
from PIL import Image         # noqa: E402

OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
BAK = os.path.join(ROOT, '.tmp', 'gaea_test', 'grain_backup')
os.makedirs(BAK, exist_ok=True)


def wrap_blend_axis(img, band, axis):
    n = img.shape[axis]
    half = n // 2
    rolled = np.roll(img, half, axis=axis)
    x = np.arange(n, dtype=np.float32)
    w = np.ones(n, dtype=np.float32)
    t = x[:band] / float(band)
    w[:band] = 0.5 - 0.5 * np.cos(np.pi * t)
    w[n - band:] = 0.5 + 0.5 * np.cos(np.pi * np.arange(band, dtype=np.float32) / float(band))
    shape = [1, 1]
    shape[axis] = n
    w = w.reshape(shape)
    return img * w + rolled * (1.0 - w)


def make_seamless(lum, band=640):
    out = wrap_blend_axis(lum, band, 1)
    out = wrap_blend_axis(out, band, 0)
    return out.astype(np.float32)


def normal_from_height(h, strength=1.8):
    dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5
    dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5
    nx = -dx * 4096.0 * strength
    ny = dy * 4096.0 * strength          # DirectX: +V down
    nz = np.ones_like(h)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
    n = np.dstack([nx * inv, ny * inv, nz * inv])
    return np.clip((n * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)


def main():
    p_alb = os.path.join(OUT, 'T_Sinai_Grain.png')
    p_nor = os.path.join(OUT, 'T_Sinai_Grain_N.png')
    for p in (p_alb, p_nor):
        if os.path.exists(p):
            bak = os.path.join(BAK, os.path.basename(p))
            if not os.path.exists(bak):
                Image.open(p).save(bak)
    im = Image.open(p_alb).convert('RGB')
    a = np.asarray(im, dtype=np.float32) / 255.0
    lum = a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114
    seam_before = float(np.abs(lum[:, 0] - lum[:, -1]).mean() + np.abs(lum[0, :] - lum[-1, :]).mean())
    out = make_seamless(lum)
    seam_after = float(np.abs(out[:, 0] - out[:, -1]).mean() + np.abs(out[0, :] - out[-1, :]).mean())
    g = np.dstack([out, out, out])
    save_u8 = np.clip(g * 255.0 + 0.5, 0, 255).astype(np.uint8)
    Image.fromarray(save_u8, 'RGB').save(p_alb)
    nm = normal_from_height(out, 1.8)
    Image.fromarray(nm, 'RGB').save(p_nor)
    print('grain seamless: seam_before=%.4f seam_after=%.4f mean=%.3f std=%.3f nstdev=%.3f' % (
        seam_before, seam_after, float(out.mean()), float(out.std()),
        float(nm[..., :2].std())))


if __name__ == '__main__':
    main()