"""P27: dust / smoke puff noise atlas family (4 textures) for M_SoftPuffBall multi-layer blend.

Old T_SoftPuff was a single radial blob -> on the engine sphere it read as a flat 'half-disc / white smear'.
The new puff material blends four independent noise volumes:
  T_PuffNoiseA  billowing silhouette   (radial fade-to-zero envelope + warped multi-lobe fbm -> no disc edge)
  T_PuffNoiseB  cauliflower lumps      (tileable, medium frequency fbm, contrast stretched -> carves the silhouette)
  T_PuffNoiseC  wind wisps             (tileable ridged noise -> fibrous streaks torn off the lee side)
  T_PuffNoiseD  fine grain             (tileable high frequency fbm -> micro detail / value mottling)

Outputs RGB grayscale PNGs to RawAssets/Textures/Sandstorm/ (all wrapped seamlessly where used on the sphere UV).
Run: D:\\ProgramData\\anaconda3\\python.exe -I Tools/build_puff_noise_textures.py
"""
import os

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm')
os.makedirs(OUT, exist_ok=True)
N = 256


def periodic_value_noise(n, cells, seed):
    rng = np.random.default_rng(seed)
    g = rng.random((cells, cells)).astype(np.float32)
    xs = np.linspace(0, cells, n, endpoint=False, dtype=np.float32)
    xi = np.floor(xs).astype(np.int32)
    xf = xs - xi
    xf = xf * xf * (3 - 2 * xf)
    x0 = xi % cells
    x1 = (xi + 1) % cells
    g00 = g[np.ix_(x0, x0)]
    g10 = g[np.ix_(x0, x1)]
    g01 = g[np.ix_(x1, x0)]
    g11 = g[np.ix_(x1, x1)]
    a = g00 * (1 - xf)[None, :] + g10 * xf[None, :]
    b = g01 * (1 - xf)[None, :] + g11 * xf[None, :]
    return (a * (1 - xf)[:, None] + b * xf[:, None]).astype(np.float32)


def fbm_tile(n, base_cells, octaves, seed, gain=0.5):
    acc = np.zeros((n, n), dtype=np.float32)
    amp = 1.0
    tot = 0.0
    c = base_cells
    for o in range(octaves):
        acc += amp * periodic_value_noise(n, c, seed + o * 97)
        tot += amp
        amp *= gain
        c = min(c * 2, n // 2)
    return acc / tot


def norm01(a, lo_pct=2.0, hi_pct=98.0):
    lo = np.percentile(a, lo_pct)
    hi = np.percentile(a, hi_pct)
    return np.clip((a - lo) / max(hi - lo, 1e-5), 0.0, 1.0)


def save_gray(name, arr):
    a = (np.clip(arr, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    rgb = np.stack([a, a, a], axis=-1)
    Image.fromarray(rgb, 'RGB').save(os.path.join(OUT, name))
    print('%-20s mean=%.3f max=%.3f' % (name, float(a.mean()) / 255.0, float(a.max()) / 255.0))


def build_a():
    """P34h 花椰菜轮廓贴图：由 19 个“带软边的实心圆瓣”取并集拼成积云/花椰菜外形。

    旧版是 11 个高斯瓣取 max，叠出来仍是一个大而圆的软球（实测径向亮度 r<0.2 为 1.0、r=0.6 为 0.54、r=0.8 为 0.21），
    映射到引擎球体上每团烟都读成标准圆球/饼干。新版：
      * 4 个大圆瓣（半径 0.34..0.44，偏心 ≤0.16）搭出饱满主体；
      * 15 个中/小圆瓣（半径 0.13..0.25，圆心落在半径 0.24..0.48 的外圈）形成凹凸花椰菜边缘；
      * 每个圆瓣内部近似平顶（0.92）只在边缘 0.055 软过渡 → 并集轮廓有清晰的瓣与瓣凹口，而非高斯圆晕；
      * 轻微域扭曲 + 内部亮度起伏（不产生孔洞）；方形边界 0.07 内淡出到 0，避免 UV 接缝/球极硬边。
    """
    c = (np.arange(N, dtype=np.float32) + 0.5) / N
    X, Y = np.meshgrid(c, c)
    dx = (X - 0.5) * 2.0
    dy = (Y - 0.5) * 2.0
    rng = np.random.default_rng(4101)
    # 轻微域扭曲，让圆瓣边缘不是标准圆
    wx = (fbm_tile(N, 5, 3, 501) - 0.5) * 0.10
    wy = (fbm_tile(N, 5, 3, 733) - 0.5) * 0.10
    xw = dx + wx
    yw = dy + wy
    lobes = []
    # 4 个主体大圆瓣
    for k in range(4):
        ang = rng.uniform(0, 2 * np.pi)
        rad = rng.uniform(0.02, 0.16)
        lobes.append((np.cos(ang) * rad, np.sin(ang) * rad, rng.uniform(0.34, 0.44)))
    # 15 个外围花椰菜瓣
    for k in range(15):
        ang = rng.uniform(0, 2 * np.pi)
        rad = rng.uniform(0.24, 0.48)
        lobes.append((np.cos(ang) * rad, np.sin(ang) * rad, rng.uniform(0.13, 0.25)))
    field = np.zeros((N, N), dtype=np.float32)
    for (cx, cy, s) in lobes:
        d = np.sqrt((xw - cx) ** 2 + (yw - cy) ** 2)
        disc = np.clip((s - d) / 0.055, 0.0, 1.0)
        field = np.maximum(field, disc * 0.92)
    # 内部蓬松起伏（只调亮度，不挖孔）
    f1 = fbm_tile(N, 6, 4, 911, gain=0.55)
    bill = 1.0 - np.abs(f1 * 2.0 - 1.0)
    field = np.clip(field * (0.86 + 0.22 * bill), 0.0, 1.0)
    # 方形边界淡出（0.07 内），保证 UV 边框为 0
    edge = np.clip((1.0 - np.maximum(np.abs(dx), np.abs(dy))) / 0.07, 0.0, 1.0)
    edge = edge * edge * (3 - 2 * edge)
    field = np.clip(field * edge, 0.0, 1.0)
    save_gray('T_PuffNoiseA.png', field)


def build_b():
    """Cauliflower lumps (tileable): billow-shaped abs fbm, contrast stretched."""
    f = fbm_tile(N, 5, 5, 1607, gain=0.56)
    bill = 1.0 - np.abs(norm01(f) * 2.0 - 1.0)
    f2 = fbm_tile(N, 11, 4, 2213, gain=0.5)
    v = bill * (0.66 + 0.55 * norm01(f2))
    v = norm01(v, 4.0, 96.0)
    save_gray('T_PuffNoiseB.png', v)


def build_c():
    """Wind wisps (tileable): ridged multifractal stretched along +X."""
    a = fbm_tile(N, 4, 4, 3301, gain=0.55)
    # shear rows to stretch horizontally (tileable shear: shift u by k*v integer cells)
    idx = np.arange(N)
    sh = np.take_along_axis(a, ((idx[:, None] * 0 + (idx[None, :] + idx[:, None])) % N), axis=1)
    a = 0.55 * a + 0.45 * sh
    ridge = 1.0 - np.abs(a * 2.0 - 1.0)
    ridge = ridge ** 2.0
    b = fbm_tile(N, 9, 3, 4127, gain=0.5)
    v = ridge * (0.62 + 0.55 * norm01(b))
    save_gray('T_PuffNoiseC.png', norm01(v, 3.0, 97.0))


def build_d():
    """Fine grain (tileable): high frequency fbm for micro detail / emissive mottling."""
    a = fbm_tile(N, 16, 4, 5501, gain=0.58)
    b = fbm_tile(N, 32, 2, 6101, gain=0.5)
    v = norm01(0.68 * norm01(a) + 0.32 * norm01(b))
    save_gray('T_PuffNoiseD.png', v)


if __name__ == '__main__':
    build_a()
    build_b()
    build_c()
    build_d()
    # quick preview contact sheet for visual review
    try:
        ims = [Image.open(os.path.join(OUT, n)) for n in ('T_PuffNoiseA.png', 'T_PuffNoiseB.png', 'T_PuffNoiseC.png', 'T_PuffNoiseD.png')]
        sheet = Image.new('RGB', (N * 4, N))
        for i, im in enumerate(ims):
            sheet.paste(im, (i * N, 0))
        pv = os.path.join(ROOT, '.tmp', 'pf', 'puff_noise_sheet.png')
        os.makedirs(os.path.dirname(pv), exist_ok=True)
        sheet.save(pv)
        print('preview', pv)
    except Exception as e:
        print('preview failed', e)