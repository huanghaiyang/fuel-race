# -*- coding: utf-8 -*-
"""P68-4: 用 Poly Haven（PolyForge CC0）的 Sandy Gravel 02 / Aerial Beach 01 / Damp Sand 重做沙地贴图。

做两件事：
 1) 导入三张新素材（2K，各自独立资产，供后续按赛段/地表情况选用）：
      RawAssets/Textures/Sinai/T_PH_SandyGravel02.{png,_N.png,_R.png,_NR.png}
      RawAssets/Textures/Sinai/T_PH_AerialBeach01.{...}
      RawAssets/Textures/Sinai/T_PH_DampSand.{...}
 2) 替换 T_PH_DuneSand 四个贴图（保持 4K 与资产名不变，M_SinaiTerrain 沙丘层 / FuelSandboxFluid / Overlay 引用零改动）：
      内容改为三张素材按“地表情况”程序化混合（无缝低频噪声掩码，全部按 4K 逐带处理）：
        - 风蚀粗砂砾平地  sandy_gravel_02  （mask_gravel 大尺度起伏 55% 左右）
        - 平缓细沙/海滩沙  aerial_beach_01 （底色，沙脊迎风面）
        - 低洼潮润压实沙  damp_sand         （mask_damp 局部斑块，最暗最光滑，约 0~55% 权重）
      法线按同一掩码混合并归一化；粗糙度/AO 取三者 ARM 按同一掩码插值；
      整体颜色最后按“旧 T_PH_DuneSand 的均值”做逐通道增益，保证接进 M_SinaiTerrain 后明暗/色温不跑偏。

Run:  D:/ProgramData/anaconda3/python.exe Tools/build_sand_blend_p68.py
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PH = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')

SETS = [
    ('T_PH_SandyGravel02', 'sandy_gravel_02', 2048),
    ('T_PH_AerialBeach01', 'aerial_beach_01', 2048),
    ('T_PH_DampSand', 'damp_sand', 2048),
]


def load_rgb(stem, res, size):
    p = os.path.join(PH, '%s_%s_%s.jpg' % (stem, res, 'diff'))
    if not os.path.exists(p):
        p = os.path.join(PH, '%s_%s_%s.jpg' % (stem, res, 'nor_dx')) if 'nor' in stem else None
    raise RuntimeError('unexpected')


def img(tid, kind, ext='jpg'):
    p = os.path.join(PH, '%s_%s_4k.%s' % (tid, kind, ext))
    if not os.path.exists(p):
        raise FileNotFoundError(p)
    return Image.open(p).convert('RGB')


def save_rgb(path, a):
    Image.fromarray(np.clip(a * 255.0 + 0.5, 0, 255).astype(np.uint8)).save(path, optimize=False)


def build_new_assets():
    """三张独立 2K 素材：albedo(RGBA)+N+_R+_NR（_R: R=rough G=AO B=metal A=255；_NR: RG=normalXY B=rough A=AO）。"""
    for name, tid, size in SETS:
        diff = img(tid, 'diff').resize((size, size), Image.LANCZOS)
        nor = img(tid, 'nor_dx').resize((size, size), Image.LANCZOS)
        arm = img(tid, 'arm').resize((size, size), Image.LANCZOS)
        a = np.asarray(diff, np.float32) / 255.0
        n = np.asarray(nor, np.float32) / 255.0
        m = np.asarray(arm, np.float32) / 255.0
        # Poly Haven ARM：R=AO, G=Roughness, B=Metal
        ao, rough, metal = m[..., 0], m[..., 1], np.zeros_like(m[..., 2])
        rgba = np.concatenate([a, np.ones((size, size, 1), np.float32)], axis=2)
        save_rgb(os.path.join(OUT, name + '.png'), rgba)
        save_rgb(os.path.join(OUT, name + '_N.png'), n)
        rmap = np.stack([rough, ao, metal, np.ones_like(rough)], axis=2)
        save_rgb(os.path.join(OUT, name + '_R.png'), rmap)
        nrmap = np.stack([n[..., 0], n[..., 1], rough, ao], axis=2)
        save_rgb(os.path.join(OUT, name + '_NR.png'), nrmap)
        print('NEW %-22s %dx%d mean=(%.0f,%.0f,%.0f) rough=%.2f' % (
            name, size, size, a[..., 0].mean() * 255, a[..., 1].mean() * 255, a[..., 2].mean() * 255, rough.mean()), flush=True)


def lowfreq_masks(h, w, y0):
    """无缝低频掩码：返回 (mask_gravel, mask_damp) 两段。只用整周期 sin/cos，保证 4K 纹理四边可平铺。"""
    yy = (np.arange(y0, y0 + h, dtype=np.float32) / h_total)[:, None] * (2 * np.pi)
    xx = (np.arange(0, w, dtype=np.float32) / w)[None, :] * (2 * np.pi)
    def fbm(ph):
        v = (0.42 * np.sin(2 * xx + ph) * np.cos(3 * yy - ph)
             + 0.28 * np.sin(5 * xx + 2 * yy + 1.3 * ph)
             + 0.18 * np.sin(3 * xx - 7 * yy + 0.6 * ph)
             + 0.12 * np.sin(11 * xx + 5 * yy + 2.1 * ph))
        return np.clip(v * 0.5 + 0.5, 0.0, 1.0)
    g = fbm(0.7)
    d = fbm(2.9)
    def ss(a, b, x):
        t = np.clip((x - a) / (b - a), 0.0, 1.0)
        return t * t * (3 - 2 * t)
    mg = ss(0.38, 0.66, g) * 0.80          # 粗砂砾斑块（风蚀平地）
    md = ss(0.56, 0.78, d) * 0.55          # 低洼潮润压实沙（局部）
    return mg, md


h_total = 4096


def build_dune_replacement():
    global h_total
    size = 4096
    h_total = size
    # 旧贴图均值（保持沙丘层整体明暗/色温）
    old = Image.open(os.path.join(OUT, 'T_PH_DuneSand.png')).convert('RGB').resize((512, 512), Image.LANCZOS)
    old_mean = np.asarray(old, np.float32).mean(axis=(0, 1)) / 255.0
    print('old T_PH_DuneSand mean =', old_mean, flush=True)

    imgs = {}
    for key, tid in (('beach', 'aerial_beach_01'), ('gravel', 'sandy_gravel_02'), ('damp', 'damp_sand')):
        imgs[key] = {
            'd': img(tid, 'diff').resize((size, size), Image.LANCZOS),
            'n': img(tid, 'nor_dx').resize((size, size), Image.LANCZOS),
            'a': img(tid, 'arm').resize((size, size), Image.LANCZOS),
        }

    out_d = np.zeros((size, size, 3), np.uint8)
    out_n = np.zeros((size, size, 3), np.uint8)
    out_r = np.zeros((size, size, 4), np.uint8)
    out_nr = np.zeros((size, size, 4), np.uint8)
    band = 256
    for y0 in range(0, size, band):
        h = min(band, size - y0)
        box = (0, y0, size, y0 + h)
        mg, md = lowfreq_masks(h, size, y0)  # (h, w)
        mg3 = mg[..., None]
        md3 = md[..., None]
        bd = np.asarray(imgs['beach']['d'].crop(box), np.float32) / 255.0
        gd = np.asarray(imgs['gravel']['d'].crop(box), np.float32) / 255.0
        dd = np.asarray(imgs['damp']['d'].crop(box), np.float32) / 255.0
        alb = bd * (1 - mg3) + gd * mg3
        alb = alb * (1 - md3) + dd * md3
        out_d[y0:y0 + h] = np.clip(alb * 255.0 + 0.5, 0, 255).astype(np.uint8)

        bn = np.asarray(imgs['beach']['n'].crop(box), np.float32) / 255.0 * 2 - 1
        gn = np.asarray(imgs['gravel']['n'].crop(box), np.float32) / 255.0 * 2 - 1
        dn = np.asarray(imgs['damp']['n'].crop(box), np.float32) / 255.0 * 2 - 1
        nn = bn * (1 - mg3) + gn * mg3
        nn = nn * (1 - md3) + dn * md3
        # 强度略提（沙面凹凸经 M_SinaiTerrain 的强度缩放后仍能读出砂砾细节）
        nn[..., :2] *= 1.25
        nn[..., 0] = np.clip(nn[..., 0], -1, 1)
        nn[..., 1] = np.clip(nn[..., 1], -1, 1)
        nn[..., 2] = np.sqrt(np.clip(1.0 - nn[..., 0] ** 2 - nn[..., 1] ** 2, 0.0, 1.0))
        nenc = nn * 0.5 + 0.5
        out_n[y0:y0 + h] = np.clip(nenc * 255.0 + 0.5, 0, 255).astype(np.uint8)

        ba = np.asarray(imgs['beach']['a'].crop(box), np.float32) / 255.0
        ga = np.asarray(imgs['gravel']['a'].crop(box), np.float32) / 255.0
        da = np.asarray(imgs['damp']['a'].crop(box), np.float32) / 255.0
        arm = ba * (1 - mg3) + ga * mg3
        arm = arm * (1 - md3) + da * md3
        ao, rough = arm[..., 0], arm[..., 1]
        # arm 通道顺序 R=AO G=Roughness B=Metal -> _R 需要 R=Rough G=AO B=Metal
        out_r[y0:y0 + h, :, 0] = np.clip(rough * 255 + 0.5, 0, 255).astype(np.uint8)
        out_r[y0:y0 + h, :, 1] = np.clip(ao * 255 + 0.5, 0, 255).astype(np.uint8)
        out_r[y0:y0 + h, :, 2] = 0
        out_r[y0:y0 + h, :, 3] = 255
        out_nr[y0:y0 + h, :, 0:2] = out_n[y0:y0 + h, :, 0:2]
        out_nr[y0:y0 + h, :, 2] = out_r[y0:y0 + h, :, 0]
        out_nr[y0:y0 + h, :, 3] = out_r[y0:y0 + h, :, 1]
        if y0 % 1024 == 0:
            print('  band y=%d ok' % y0, flush=True)

    # 颜色对齐旧贴图均值（逐通道增益，夹在 [0.72, 1.45] 内避免过曝/死黑）
    sub = out_d[::4, ::4].astype(np.float32) / 255.0
    new_mean = sub.mean(axis=(0, 1))
    gain = np.clip(old_mean / np.maximum(new_mean, 1e-3), 0.72, 1.45)
    print('new mean =', new_mean, ' gain =', gain, flush=True)
    out_d = np.clip(out_d.astype(np.float32) * gain[None, None, :] + 0.5, 0, 255).astype(np.uint8)
    rgba = np.concatenate([out_d, np.full((size, size, 1), 255, np.uint8)], axis=2)
    Image.fromarray(rgba).save(os.path.join(OUT, 'T_PH_DuneSand.png'), optimize=False)
    Image.fromarray(out_n).save(os.path.join(OUT, 'T_PH_DuneSand_N.png'), optimize=False)
    Image.fromarray(out_r).save(os.path.join(OUT, 'T_PH_DuneSand_R.png'), optimize=False)
    Image.fromarray(out_nr).save(os.path.join(OUT, 'T_PH_DuneSand_NR.png'), optimize=False)
    print('REPLACED T_PH_DuneSand (4K, blend of aerial_beach_01 + sandy_gravel_02 + damp_sand), final mean=(%.0f,%.0f,%.0f)' % tuple(
        out_d[::8, ::8].reshape(-1, 3).mean(axis=0)), flush=True)


if __name__ == '__main__':
    build_new_assets()
    build_dune_replacement()
    print('DONE P68-4 sand textures', flush=True)