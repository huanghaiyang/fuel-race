"""P38: 把 Blender Cycles 体积渲染的 16 个尘团 tile 合成 4×4 图集 T_PuffNoiseA.png（2048² RGBA）。

通道约定（与 Tools/build_puffball_material.py 的 M_SoftPuffBall 对应）：
  A = 覆盖率（体积光学厚度 alpha，做对比拉伸 + 四周 6% 径向窗归零，保证格边界不接缝）
  R = 受光亮度（Cycles 渲染的直通 RGB 亮度，逐 tile 归一化：真实顶光/自阴影形成的明暗脊线）
  G = 覆盖率（备份）
  B = 0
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


def remap01(a, lo, hi):
    return np.clip((a - lo) / max(hi - lo, 1e-5), 0.0, 1.0)


def edge_window(n, margin=0.06, soft=0.05):
    """四周径向（切比雪夫）窗：距边 < margin 时压到 0，保证图集格间无缝。"""
    x = np.linspace(0.0, 1.0, n, dtype=np.float32)
    d = np.minimum(np.minimum(x, 1.0 - x)[None, :], np.minimum(x, 1.0 - x)[:, None])
    return np.clip((d - margin) / soft, 0.0, 1.0)


def main():
    files = sorted(glob.glob(os.path.join(TILES, 'tile_*.png')))
    assert len(files) == N * N, 'need %d tiles, got %d' % (N * N, len(files))
    atlas = np.zeros((N * CELL, N * CELL, 4), dtype=np.float32)
    win = edge_window(CELL)
    for i, f in enumerate(files):
        im = np.asarray(Image.open(f).convert('RGBA').resize((CELL, CELL), Image.LANCZOS)).astype(np.float32) / 255.0
        rgb = im[..., :3]
        a = im[..., 3]
        # 覆盖率：压掉极低密度雾、拉高高密度核，避免糊成“圆盘”
        cov = remap01(a, 0.03, 0.95) * win
        # 受光亮度（直通 RGB 的加权亮度），用高覆盖区像素做分位归一化
        lum = 0.30 * rgb[..., 0] + 0.59 * rgb[..., 1] + 0.11 * rgb[..., 2]
        m = cov > 0.15
        lo = float(np.percentile(lum[m], 3)) if m.any() else 0.0
        hi = float(np.percentile(lum[m], 97)) if m.any() else 1.0
        lit = remap01(lum, lo, hi)
        r, c = i // N, i % N
        cell = atlas[r * CELL:(r + 1) * CELL, c * CELL:(c + 1) * CELL]
        cell[..., 0] = lit
        cell[..., 1] = cov
        cell[..., 2] = 0.0
        cell[..., 3] = cov
        print('tile %02d cov mean=%.3f max=%.3f lit mean=%.3f' % (i, cov.mean(), cov.max(), lit[m].mean() if m.any() else 0))
    out = (np.clip(atlas, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    Image.fromarray(out, 'RGBA').save(OUT)
    print('saved', OUT, out.shape)


if __name__ == '__main__':
    main()