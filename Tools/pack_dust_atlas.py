"""P47 重新打包：把 Blender Cycles 体积渲染的 16 个尘团 tile 合成 4×4 图集 T_PuffNoiseA.png（2048² RGBA）。

P47 修复（用户反馈：尘团呈尖刺草丛/碎玻璃卡片，过于稀疏、无体积感）：
  旧版 cov = remap01(alpha, 0.03, 0.95)：Cycles 体积里的纤维状细丝被高对比拉伸成“尖刺/裂片”，
  再叠加材质里的世界空间噪声 → 破碎尖刺卡片。
  新版 cov：先把 alpha 做两次高斯模糊（去纤维、保留团块轮廓），再与柔和径向包络相乘，
  得到“花椰菜团块”式连续柔边轮廓：
      soft  = gaussian(alpha, σ=0.040·CELL)      # 去纤维、保留团块起伏
      lobes = gaussian(alpha, σ=0.022·CELL)      # 次级团块
      env   = smoothstep(1.02 → 0.40, r)         # 柔和径向包络（中心 1 → 边缘 0）
      cov   = smoothstep(0.06 → 0.46, 0.55·soft + 0.30·lobes + 0.15) × env × 窗口
      cov  /= p99.5（逐格归一化）
  R（受光/密度细节）= 高斯模糊后的局部密度 + 轻微上亮下暗梯度。
  G = cov 备份，B = 0。

输出：RawAssets/Textures/Sandstorm/T_PuffNoiseA.png
"""
import glob
import os

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TILES = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm', 'DustAtlasTiles')
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm', 'T_PuffNoiseA.png')
N = 4          # 4×4 图集
CELL = 512

try:
    from scipy.ndimage import gaussian_filter as _gf
except Exception:  # pragma: no cover - scipy 缺失时的纯 numpy 箱式模糊回退
    _gf = None


def remap01(a, lo, hi):
    return np.clip((a - lo) / max(hi - lo, 1e-5), 0.0, 1.0)


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def gauss(a, sigma):
    if _gf is not None:
        return _gf(a.astype(np.float32), sigma=sigma, mode='nearest')
    # 回退：三次分离箱式模糊近似高斯
    r = max(1, int(round(sigma * 1.5)))
    out = a.astype(np.float32)
    for _ in range(3):
        k = 2 * r + 1
        pad = np.pad(out, ((r, r), (r, r)), mode='edge')
        cs = np.cumsum(pad, axis=0)
        out = (cs[k - 1:] - np.vstack([np.zeros((1, out.shape[1]), np.float32), cs[:-k]])) / k
        pad = np.pad(out, ((0, 0), (r, r)), mode='edge')
        cs = np.cumsum(pad, axis=1)
        out = (cs[:, k - 1:] - np.hstack([np.zeros((out.shape[0], 1), np.float32), cs[:, :-k]])) / k
    return out


def edge_window(n, margin=0.055, soft=0.055):
    """四周径向（切比雪夫）窗：距边 < margin 时压到 0，保证图集格间无缝。"""
    x = np.linspace(0.0, 1.0, n, dtype=np.float32)
    d = np.minimum(np.minimum(x, 1.0 - x)[None, :], np.minimum(x, 1.0 - x)[:, None])
    return np.clip((d - margin) / soft, 0.0, 1.0)


def main():
    files = sorted(glob.glob(os.path.join(TILES, 'tile_*.png')))
    assert len(files) == N * N, 'need %d tiles, got %d' % (N * N, len(files))
    atlas = np.zeros((N * CELL, N * CELL, 4), dtype=np.float32)
    win = edge_window(CELL)
    yy, xx = np.mgrid[0:CELL, 0:CELL].astype(np.float32)
    u = (xx + 0.5) / CELL
    v = (yy + 0.5) / CELL
    rad = np.sqrt((u - 0.5) ** 2 + (v - 0.5) ** 2) / 0.5       # 0 中心 → 1 边界
    env = smoothstep(1.02, 0.40, rad)                           # 边缘柔和衰减，无圆盘硬边
    for i, f in enumerate(files):
        im = np.asarray(Image.open(f).convert('RGBA').resize((CELL, CELL), Image.LANCZOS)).astype(np.float32) / 255.0
        a = im[..., 3]
        # ── P47：去纤维 → 团块轮廓 ──
        soft = gauss(a, 0.040 * CELL)
        lobes = gauss(a, 0.022 * CELL)
        body = 0.55 * soft + 0.30 * lobes + 0.15
        cov = smoothstep(0.10, 0.50, body) * env * win
        p995 = float(np.percentile(cov, 99.5))
        if p995 > 1e-4:
            cov = np.clip(cov / p995, 0.0, 1.0)
        # 受光/密度细节：局部密度（去细丝）+ 上亮下暗微梯度
        det = gauss(a, 0.016 * CELL)
        m = cov > 0.12
        lo = float(np.percentile(det[m], 6)) if m.any() else 0.0
        hi = float(np.percentile(det[m], 94)) if m.any() else 1.0
        lit = remap01(det, lo, hi)
        grad = 0.55 + 0.45 * (1.0 - v)                          # 顶部(小 y)稍亮
        lit = np.clip(0.72 * lit + 0.28 * grad, 0.0, 1.0)
        r, c = i // N, i % N
        cell = atlas[r * CELL:(r + 1) * CELL, c * CELL:(c + 1) * CELL]
        cell[..., 0] = lit
        cell[..., 1] = cov
        cell[..., 2] = 0.0
        cell[..., 3] = cov
        print('tile %02d cov mean=%.3f max=%.3f cover(cov>0.3)=%.3f lit mean=%.3f' % (
            i, cov.mean(), cov.max(), float((cov > 0.3).mean()), float(lit[m].mean()) if m.any() else 0.0))
    out = (np.clip(atlas, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    Image.fromarray(out, 'RGBA').save(OUT)
    # 诊断预览（纯 alpha 拼图）：.tmp/ref/p47_puffA_fix_preview.jpg
    ref_dir = os.path.join(ROOT, '.tmp', 'ref')
    os.makedirs(ref_dir, exist_ok=True)
    prev = (out[..., 3].astype(np.float32) * 1.0).astype(np.uint8)
    Image.fromarray(prev, 'L').resize((768, 768), Image.LANCZOS).save(os.path.join(ref_dir, 'p47_puffA_fix_preview.jpg'), quality=88)
    print('saved', OUT, out.shape)


if __name__ == '__main__':
    main()