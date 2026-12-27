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
    """P34m/P34n 絮状积云烟团贴图（512×512 RGBA：A=絮状轮廓/透明度，RGB=内部花椰菜明暗细节）。

    P34h 旧版只是“19 个圆瓣并集”的实心剪影 → 球上像光滑面团；
    P34m 首版（env*(0.36+0.62b1+0.26b2)，阈值 0.30..0.60）内部会出现螺旋状孔洞 → 实拍每团读成“空壳/蜗牛卷”；
    P34n（本版）在保留絮状破边的同时保证内部基本实心：
      * 域扭曲后的半径包络 env = smoothstep(1.06 → 0.10)，云团能占满贴图约 0.85 半径；
      * 三层 billow 噪声（1-|2fbm-1|，4/8/14 格）→ raw = env*(0.48 + 0.48*b1 + 0.20*b2 + 0.06*b3)；
      * alpha = smoothstep(0.36, 0.60, raw)：内部 env=1 时 raw≥0.48 → 几乎全实心（仅极深沟壑略透），
        只有外圈 env<1 才被 billow 切成云瓣/丝絮/凹口；
      * RGB 细节 = 0.34 + 0.66*b1^1.3*(0.55+0.45*b2)（受光隆起亮、沟壑暗）；
      * 按 alpha 质心把云团挪到贴图正中（球体 UV 中心），方形边界 0.05 内归零。
    """
    # P34t：512→1024 提高贴图清晰度（广告牌放大到 3~4.6m 时不再糊成一片），并叠少量细高频 b3 增加花椰菜颗粒感
    n = 1024
    c = (np.arange(n, dtype=np.float32) + 0.5) / n
    X, Y = np.meshgrid(c, c)
    x = (X - 0.5) * 2.0
    y = (Y - 0.5) * 2.0

    def sm(e0, e1, v):
        t = np.clip((v - e0) / (e1 - e0), 0.0, 1.0)
        return t * t * (3 - 2 * t)

    wx = (fbm_tile(n, 3, 4, 501) - 0.5) * 0.72
    wy = (fbm_tile(n, 3, 4, 733) - 0.5) * 0.72
    xw = x + wx
    yw = y + wy
    r = np.sqrt(xw * xw + yw * yw)
    env = sm(1.06, 0.10, r)
    # P34v：花椰菜团块更细（4/8/14 格 → 5/11/18 格），单团缩小后贴图里能看到更细碎的翻卷颗粒
    b1 = 1.0 - np.abs(2.0 * fbm_tile(n, 5, 5, 911, gain=0.55) - 1.0)
    b2 = 1.0 - np.abs(2.0 * fbm_tile(n, 11, 4, 1213, gain=0.55) - 1.0)
    b3 = 1.0 - np.abs(2.0 * fbm_tile(n, 18, 3, 1717, gain=0.55) - 1.0)
    raw = env * (0.48 + 0.48 * b1 + 0.20 * b2 + 0.06 * b3)
    # P34u：alpha 过渡带 0.36..0.60 → 0.24..0.74（宽羽化 + 半透明毛边），相邻烟团重叠时互相融成一片，
    #   不再每团都有一圈“云朵贴纸”般的硬轮廓
    alpha = sm(0.24, 0.74, raw)
    edge = sm(0.0, 0.05, 1.0 - np.maximum(np.abs(x), np.abs(y)))
    alpha = np.clip(alpha * edge, 0.0, 1.0)
    ys, xs = np.nonzero(alpha > 0.05)
    w = alpha[ys, xs]
    sx = int(round(n / 2 - (w * xs).sum() / w.sum()))
    sy = int(round(n / 2 - (w * ys).sum() / w.sum()))
    alpha = np.roll(np.roll(alpha, sy, axis=0), sx, axis=1)
    det = np.clip(0.34 + 0.66 * (b1 ** 1.3) * (0.55 + 0.45 * b2), 0.0, 1.0)
    det = det * 0.70 + 0.30 * alpha
    # P34t：叠细高频 b3（±12%）→ 大烟团近景也有细碎的花椰菜颗粒，不发糊
    det = np.clip(det * (0.88 + 0.24 * b3), 0.0, 1.0)
    # P34q：改为相机朝向广告牌后，把“自上而下的受光衰减”烘进 RGB（顶部亮、底部暗 0.70→1.12），
    #   配合材质里的云内高度梯度，形成整朵云从上到下统一的体积受光
    y01 = (np.arange(n, dtype=np.float32) / (n - 1))[:, None]
    shade = 0.70 + 0.42 * (1.0 - y01) ** 1.1
    det = np.clip(det * shade, 0.0, 1.0)
    img = np.zeros((n, n, 4), dtype=np.float32)
    img[..., 0] = det
    img[..., 1] = det
    img[..., 2] = det
    img[..., 3] = alpha
    out = (np.clip(img, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    Image.fromarray(out, 'RGBA').save(os.path.join(OUT, 'T_PuffNoiseA.png'))
    print('%-20s alpha_mean=%.3f cover=%.3f det_mean=%.3f' % ('T_PuffNoiseA.png', float(alpha.mean()), float((alpha > 0.5).mean()), float(det[alpha > 0.5].mean())))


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
        ims = [Image.open(os.path.join(OUT, n)).convert('RGB') for n in ('T_PuffNoiseA.png', 'T_PuffNoiseB.png', 'T_PuffNoiseC.png', 'T_PuffNoiseD.png')]
        sheet = Image.new('RGB', (N * 4, N))
        for i, im in enumerate(ims):
            sheet.paste(im, (i * N, 0))
        pv = os.path.join(ROOT, '.tmp', 'pf', 'puff_noise_sheet.png')
        os.makedirs(os.path.dirname(pv), exist_ok=True)
        sheet.save(pv)
        print('preview', pv)
    except Exception as e:
        print('preview failed', e)