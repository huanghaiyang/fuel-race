"""Generate tileable soft particle / funnel textures for the sandstorm engine.
Outputs grayscale (RGB) PNGs to RawAssets/Textures/Sandstorm/.
Run:  D:\\blender\\5.2\\python\\bin\\python.exe Tools/build_sandstorm_textures.py
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm')
os.makedirs(OUT, exist_ok=True)


def periodic_value_noise(shape, rx, ry, seed):
    """Tileable smooth value noise with rx x ry random lattice cells."""
    rng = np.random.default_rng(seed)
    grid = rng.random((ry, rx)).astype(np.float32)
    h, w = shape
    xs = np.linspace(0, rx, w, endpoint=False, dtype=np.float32)
    ys = np.linspace(0, ry, h, endpoint=False, dtype=np.float32)
    xi = np.floor(xs).astype(np.int32)
    yi = np.floor(ys).astype(np.int32)
    xf = xs - xi
    yf = ys - yi
    xf = xf * xf * (3 - 2 * xf)
    yf = yf * yf * (3 - 2 * yf)
    x0 = xi % rx
    x1 = (xi + 1) % rx
    y0 = yi % ry
    y1 = (yi + 1) % ry
    g00 = grid[np.ix_(y0, x0)]
    g10 = grid[np.ix_(y0, x1)]
    g01 = grid[np.ix_(y1, x0)]
    g11 = grid[np.ix_(y1, x1)]
    fx = xf[None, :]
    fy = yf[:, None]
    a = g00 * (1 - fx) + g10 * fx
    b = g01 * (1 - fx) + g11 * fx
    return (a * (1 - fy) + b * fy).astype(np.float32)


def fbm(shape, base_rx, base_ry, octaves, seed, gain=0.5):
    acc = np.zeros(shape, dtype=np.float32)
    amp = 1.0
    tot = 0.0
    rx, ry = base_rx, base_ry
    for o in range(octaves):
        acc += amp * periodic_value_noise(shape, rx, ry, seed + o * 131)
        tot += amp
        amp *= gain
        rx *= 2
        ry *= 2
    return acc / tot


def save_gray(name, arr):
    a = np.clip(arr, 0.0, 1.0)
    a = (a * 255.0 + 0.5).astype(np.uint8)
    rgb = np.stack([a, a, a], axis=-1)
    Image.fromarray(rgb, 'RGB').save(os.path.join(OUT, name))
    print('%-22s mean=%.3f max=%.3f' % (name, float(a.mean()) / 255.0, float(a.max()) / 255.0))


def build_soft_streak():
    w, h = 512, 128
    u = (np.arange(w, dtype=np.float32) + 0.5) / w
    v = (np.arange(h, dtype=np.float32) + 0.5) / h
    U, V = np.meshgrid(u, v)
    # tapered ends + soft cross-section
    along = np.sin(np.pi * U) ** 1.15
    across = np.exp(-((V - 0.5) / 0.17) ** 2)
    env = along * across
    # break the streak into soft blowing wisps
    n = fbm((h, w), 4, 2, 4, 11)
    n2 = fbm((h, w), 8, 3, 3, 57)
    wisp = 0.38 + 0.78 * n + 0.28 * (n2 - 0.5)
    out = env * np.clip(wisp, 0.05, 1.35) * 1.15
    # hard guarantee transparent border
    edge = (np.sin(np.pi * V) ** 0.6) * (np.sin(np.pi * U) ** 0.4)
    out *= edge
    save_gray('T_SoftStreak.png', out)


def build_soft_veil():
    w, h = 512, 256
    u = (np.arange(w, dtype=np.float32) + 0.5) / w
    v = (np.arange(h, dtype=np.float32) + 0.5) / h
    U, V = np.meshgrid(u, v)
    env = (np.sin(np.pi * U) ** 0.85) * (np.sin(np.pi * V) ** 0.85)
    # long stretched streaks along U (wind direction)
    n = fbm((h, w), 3, 6, 5, 201, gain=0.56)
    n = np.clip((n - 0.30) * 1.75, 0.0, 1.0)
    n2 = fbm((h, w), 6, 12, 3, 333, gain=0.5)
    out = env * (0.30 + 0.95 * n) * (0.72 + 0.45 * n2)
    out *= np.sin(np.pi * V) ** 0.5
    save_gray('T_SoftVeil.png', out * 0.92)


def build_soft_puff():
    n_px = 256
    c = (np.arange(n_px, dtype=np.float32) + 0.5) / n_px
    X, Y = np.meshgrid(c, c)
    dx = X - 0.5
    dy = Y - 0.5
    r = np.sqrt(dx * dx + dy * dy) * 2.0
    th = np.arctan2(dy, dx)
    # lumpy silhouette
    rmod = r * (1.0 + 0.11 * np.sin(3 * th + 1.1) + 0.07 * np.sin(5 * th + 2.3) + 0.05 * np.sin(8 * th + 0.4))
    fall = np.clip(1.0 - rmod, 0.0, 1.0) ** 1.65
    n = fbm((n_px, n_px), 3, 3, 5, 77, gain=0.55)
    n = 0.42 + 0.85 * n
    out = fall * n
    # fade to zero at texture boundary
    b = np.clip((1.0 - r) / 0.10, 0.0, 1.0)
    out *= b
    save_gray('T_SoftPuff.png', out * 1.05)


def build_funnel_noise():
    n_px = 512
    # vertical elongation: low vertical frequency, higher horizontal frequency
    a = fbm((n_px, n_px), 10, 4, 4, 901, gain=0.55)
    b = fbm((n_px, n_px), 22, 9, 3, 1207, gain=0.5)
    n = a * 0.68 + b * 0.32
    n = np.clip((n - 0.5) * 1.75 + 0.5, 0.0, 1.0)
    # fine vertical filaments
    fil = periodic_value_noise((n_px, n_px), 48, 8, 555)
    n = np.clip(n * (0.78 + 0.44 * fil), 0.0, 1.0)
    save_gray('T_FunnelNoise.png', n)


if __name__ == '__main__':
    build_soft_streak()
    build_soft_veil()
    build_soft_puff()
    build_funnel_noise()
    print('sandstorm textures written to', OUT)