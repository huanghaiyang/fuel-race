"""Tornado billboard sprite texture: RGBA wispy puff with baked side-lit shading.
  RGB (sRGB)  = sun-lit warm dust on one side fading into shadowed umber on the other
  A   (linear) = soft wispy coverage used as opacity
Run: D:\\blender\\5.2\\python\\bin\\python.exe Tools/gen_twister_puff.py
Output: RawAssets/Textures/Sandstorm/T_TwisterPuff.png (512x512 RGBA)
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm', 'T_TwisterPuff.png')
os.makedirs(os.path.dirname(OUT), exist_ok=True)

N = 512
y, x = np.mgrid[0:N, 0:N].astype(np.float32)
cx = (x / (N - 1)) * 2.0 - 1.0
cy = (y / (N - 1)) * 2.0 - 1.0
rng = np.random.default_rng(20261221)


def value_noise(n, cells):
    g = rng.random((cells + 1, cells + 1)).astype(np.float32)
    gx = np.linspace(0, cells, n, endpoint=False).astype(np.int32)
    gy = gx.copy()
    fx = np.linspace(0, cells, n, endpoint=False) - gx
    fy = fx.copy()
    sx = fx * fx * (3 - 2 * fx)
    sy = fy * fy * (3 - 2 * fy)
    a = g[np.ix_(gy, gx)]
    b = g[np.ix_(gy, gx + 1)]
    c = g[np.ix_(gy + 1, gx)]
    d = g[np.ix_(gy + 1, gx + 1)]
    return (a * (1 - sx) + b * sx) * (1 - sy)[:, None] + (c * (1 - sx) + d * sx) * sy[:, None]


# Warp the radius with low-frequency noise so the silhouette is wispy, never a perfect disc.
wx = (value_noise(N, 4) - 0.5) * 0.24 + (value_noise(N, 9) - 0.5) * 0.11
wy = (value_noise(N, 4) - 0.5) * 0.24 + (value_noise(N, 9) - 0.5) * 0.11
r = np.sqrt((cx + wx) ** 2 + (cy + wy) ** 2)
core = np.exp(-(r / 0.44) ** 2)
rim = np.exp(-(r / 0.78) ** 2) * 0.34
detail = 0.74 + 0.26 * (value_noise(N, 10) * 0.55 + value_noise(N, 22) * 0.45)
v = np.clip((core + rim) * detail, 0.0, 1.0)
# Hard fade at the sprite border so no square edges ever show.
edge = np.clip((1.0 - np.maximum(np.abs(cx), np.abs(cy))) / 0.14, 0.0, 1.0)
v = np.clip(v * edge * edge * (3 - 2 * edge), 0.0, 1.0)

# Baked side lighting: sun from upper-right -> bright warm rim on +x/-y, cool umber core on -x/+y.
g = 0.50 + 0.40 * cx - 0.24 * cy + 0.22 * (value_noise(N, 5) - 0.5) + 0.10 * (value_noise(N, 13) - 0.5)
g = np.clip(g, 0.0, 1.0)
gs = g * g * (3 - 2 * g)
shadow = np.array([0.72, 0.66, 0.60], dtype=np.float32)
lit = np.array([1.00, 0.94, 0.84], dtype=np.float32)
rgb = shadow[None, None, :] + (lit - shadow)[None, None, :] * gs[:, :, None]
rgba = np.dstack([np.clip(rgb, 0.0, 1.0), v])
Image.fromarray((rgba * 255.0 + 0.5).astype(np.uint8), 'RGBA').save(OUT)
print('wrote', OUT, 'alpha mean=%.3f max=%.3f rgb mean=%s' % (float(v.mean()), float(v.max()), np.round(rgb.mean(axis=(0, 1)), 3).tolist()))
