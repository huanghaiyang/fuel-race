"""Tileable funnel-shell mask texture for the tornado shell mesh (linear data, sRGB OFF).
Channels: R = vertical wispy streaks, G = large blotches, B = fine grain, A = 1.
Run: D:\\blender\\5.2\\python\\bin\\python.exe Tools/gen_funnel_shell_tex.py
Output: RawAssets/Textures/Sandstorm/T_FunnelShell.png (512x512 RGBA, seamless in both axes)
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm', 'T_FunnelShell.png')
os.makedirs(os.path.dirname(OUT), exist_ok=True)

N = 512
rng = np.random.default_rng(20261221)


def pnoise(cx, cy, n=N, seed_rng=None):
    """Periodic (tileable) value noise with cx x cy cells."""
    r = seed_rng or rng
    g = r.random((cy, cx)).astype(np.float32)
    u = np.linspace(0, cx, n, endpoint=False)
    v = np.linspace(0, cy, n, endpoint=False)
    ui = np.floor(u).astype(np.int32)
    vi = np.floor(v).astype(np.int32)
    uf = u - ui
    vf = v - vi
    su = uf * uf * (3 - 2 * uf)
    sv = vf * vf * (3 - 2 * vf)
    u0 = ui % cx
    u1 = (ui + 1) % cx
    v0 = vi % cy
    v1 = (vi + 1) % cy
    a = g[np.ix_(v0, u0)]
    b = g[np.ix_(v0, u1)]
    c = g[np.ix_(v1, u0)]
    d = g[np.ix_(v1, u1)]
    return (a * (1 - su)[None, :] + b * su[None, :]) * (1 - sv)[:, None] + (c * (1 - su)[None, :] + d * su[None, :]) * sv[:, None]


def norm01(x, lo_pct=1.0, hi_pct=99.0):
    lo, hi = np.percentile(x, lo_pct), np.percentile(x, hi_pct)
    return np.clip((x - lo) / max(1e-5, hi - lo), 0.0, 1.0)


# R: vertically stretched wisps (few y cells, many x cells) at three scales
streak = 0.52 * pnoise(10, 2) + 0.30 * pnoise(22, 4) + 0.18 * pnoise(44, 9)
streak = norm01(streak, 2.0, 98.0)
# G: broad blotches that gate where wisps are dense
blot = 0.60 * pnoise(3, 3) + 0.40 * pnoise(6, 5)
blot = norm01(blot, 3.0, 97.0)
# B: fine grain
grain = norm01(pnoise(48, 48), 2.0, 98.0)

rgba = np.dstack([streak, blot, grain, np.ones_like(streak)])
Image.fromarray((np.clip(rgba, 0, 1) * 255.0 + 0.5).astype(np.uint8), 'RGBA').save(OUT)
print('wrote', OUT, 'R mean=%.3f G mean=%.3f B mean=%.3f' % (streak.mean(), blot.mean(), grain.mean()))