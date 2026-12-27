"""P51: 植被地面湿度遮罩（Vegetation-soil dampness mask）生成器。

背景 / 用户需求：「有植物的地面，会更湿润些，可以使用 shader 进行效果实现」。
散布系统（FuelSinaiScatterStream.cpp）把植物（草簇 / 灌木 / 多肉）集中在：
  - 洼地底（HollowDepthCm ≥ 200cm，580cm 饱和；洼地底生物群：密植物 + 碎石）
  - 路肩带（距路面中线 < 45m 的草簇带）
  - 谷地（ValleyDepthCm ≥ 75cm 的棕榈林 / 树丛）
  - 开阔平原 / 沙坡只有极稀的草；盐碱地（SS6 盐盘 125..195m 衰减带）禁植物。
本脚本用与 C++ 完全相同的规则（同一份 SinaiHeight.bin、同一套 Hash01/ValueNoise、同一组 10 条赛道路线）
在 2049² 栅格上算出 0..1 的「植被地面遮罩」，直接写进 RawAssets/Textures/Sinai/SinaiSplatB.png 的 A 通道
（该通道原来是常数 1.0，未被地形材质使用 → 零新增贴图/采样器）。地形材质 M_SinaiTerrain 的 PBR 节点在
采样 SplatBTex 时顺手读 .a 作为植被湿润权重（见 Tools/upgrade_terrain_material.py P51 段）。

输出：
  RawAssets/Textures/Sinai/SinaiSplatB.png（只改 A 通道，R=Salt G=Gravel B=Rubble 原样保留）
  .tmp/ref/p51_veg_mask_preview.jpg（预览：植被遮罩蓝绿热图）
然后运行 Tools/import_veg_mask.py（只重导入 SinaiSplatB，TC_MASKS 线性）并用 upgrade_terrain_material.py 重建材质。

Run: python Tools/build_veg_mask.py   (需要 numpy / scipy / PIL)
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'Tools'))
import numpy as np
from PIL import Image
from scipy.ndimage import map_coordinates, gaussian_filter, zoom
from scipy.spatial import cKDTree
from sinai_events import route_samples_for

BIN = os.path.join(ROOT, 'Content', 'Data', 'SinaiHeight.bin')
SPLAT_B = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai', 'SinaiSplatB.png')
PREVIEW = os.path.join(ROOT, '.tmp', 'ref', 'p51_veg_mask_preview.jpg')
N_OUT = 2049


def log(m):
    print('[FR-VEGMASK] ' + str(m), flush=True)


def ss(a, b, x):
    t = np.clip((x - a) / (b - a + 1e-9), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def load_height():
    """读 FSHR v2：char[4]='FSHR', int32 ver, int32 N, float stepCm, int32[N*N] cm（row0=南, col0=西）→ (N,N) float32 米。"""
    raw = open(BIN, 'rb').read()
    assert raw[:4] == b'FSHR', 'bad header'
    ver, n = np.frombuffer(raw, np.int32, 2, 4)
    step_cm = np.frombuffer(raw, np.float32, 1, 12)[0]
    assert ver == 2, 'expect v2 int32 height field'
    h = np.frombuffer(raw, np.int32, n * n, 16).reshape(n, n).astype(np.float32) * 0.01
    return h, step_cm * 0.01


# ---- C++ 端 Hash01 / ValueNoise（FuelTypesInternal.h）的逐位复刻（uint32 回绕）----
def hash01(ix, iy, seed):
    x = (ix.astype(np.int64) + 32768) & 0xFFFFFFFF
    y = (iy.astype(np.int64) + 32768) & 0xFFFFFFFF
    s = (int(seed) + 4096) & 0xFFFFFFFF
    h = (x * 374761393 + y * 668265263 + s * 2147483647) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    h = (h ^ (h >> 16)) & 0xFFFFFFFF
    return ((h & 0xFFFFFF).astype(np.float32)) / 16777215.0


def value_noise(x, y, seed):
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx = (x - ix).astype(np.float32)
    fy = (y - iy).astype(np.float32)
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    a = hash01(ix, iy, seed)
    b = hash01(ix + 1, iy, seed)
    c = hash01(ix, iy + 1, seed)
    d = hash01(ix + 1, iy + 1, seed)
    return (a + (b - a) * ux) * (1.0 - uy) + (c + (d - c) * ux) * uy


def main():
    h_fine, step_fine = load_height()
    log('height %dx%d step %.3f m' % (h_fine.shape[0], h_fine.shape[1], step_fine))
    # 渲染/材质用的 2049 节点（4097 的偶数节点）→ 格距 = 2×fine
    H = np.ascontiguousarray(h_fine[::2, ::2])          # (2049, 2049) 米
    S = step_fine * 2.0                                 # 19.53125 m
    n = H.shape[0]
    assert n == N_OUT
    log('coarse %dx%d step %.5f m' % (n, n, S))

    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)

    def ring_mean(radius_m):
        acc = np.zeros((n, n), np.float32)
        for k in range(8):
            a = k * 0.7853982
            dy = np.sin(a) * radius_m / S
            dx = np.cos(a) * radius_m / S
            acc += map_coordinates(H, [yy + dy, xx + dx], order=1, mode='nearest').astype(np.float32)
        return acc / 8.0

    # ---- 1) 洼地深度（HollowDepthCm）与谷深（ValleyDepthCm），同 FuelSinaiScatterStream.cpp ----
    r28 = ring_mean(28.0)
    r72 = ring_mean(72.0)
    hollow = 0.55 * (r28 - H) * 100.0 + 0.45 * (r72 - H) * 100.0   # cm
    hollow = np.where(H < 0.6, 0.0, np.maximum(hollow, 0.0)).astype(np.float32)
    del r28, r72
    r450 = ring_mean(450.0)
    valley = (r450 - H) * 100.0                                     # cm
    del r450

    # ---- 2) 坡度 |∇h| ----
    gy, gx = np.gradient(H, S)
    slope = np.sqrt(gx * gx + gy * gy).astype(np.float32)

    # ---- 3) 赛道路线距离：盐碱权重（SS6 盐盘 D[5]）与路肩带净空 ----
    pts, st = route_samples_for(0, 16)
    all_tree = cKDTree(pts)
    salt_tree = cKDTree(pts[st == 5])
    lx = (-20000.0 + xx * S).astype(np.float32).ravel()
    ly = (-20000.0 + yy * S).astype(np.float32).ravel()
    q = np.stack([lx, ly], 1)
    D_all = np.empty(n * n, np.float32)
    D_salt = np.empty(n * n, np.float32)
    for k in range(0, len(q), 1 << 20):
        D_all[k:k + (1 << 20)] = all_tree.query(q[k:k + (1 << 20)], workers=-1)[0]
        D_salt[k:k + (1 << 20)] = salt_tree.query(q[k:k + (1 << 20)], workers=-1)[0]
    D_all = D_all.reshape(n, n)
    D_salt = D_salt.reshape(n, n)
    del q, lx, ly
    saltW = np.clip(1.0 - ss(125.0, 195.0, D_salt), 0.0, 1.0)
    clr = np.maximum(D_all - 6.0, 0.0)   # 距路缘净空（路面半宽约 6m）
    del D_all, D_salt

    # ---- 4) 成簇噪声（同散布）：220m/55m 斑块 Gate 与 150m/40m 沙坡 PatchS ----
    xm = xx * S - 20000.0
    ym = yy * S - 20000.0
    patch = value_noise(xm / 220.0, ym / 220.0, 7101) * 0.65 + value_noise(xm / 55.0, ym / 55.0, 7102) * 0.35
    gate = np.clip((patch - 0.30) / 0.70, 0.0, 1.0)
    patch_s = value_noise(xm / 150.0, ym / 150.0, 7201) * 0.6 + value_noise(xm / 40.0, ym / 40.0, 7202) * 0.4
    del patch

    # ---- 5) 植被地面遮罩 ----
    hf = np.clip((hollow - 200.0) / 380.0, 0.0, 1.0)                # 洼地底强度 0..1
    valley_k = ss(75.0, 260.0, valley)                              # 谷地棕榈林 / 树丛
    shoulder = ss(45.0, 6.0, clr)                                   # 路肩草带 0..1
    plain = ss(0.55, 0.20, slope) * (0.45 + 0.55 * np.clip((patch_s - 0.42) / 0.58, 0.0, 1.0))

    # 洼地底植物带（主，散布洼地底生物群：密植物+草）；谷地只是零星树丛/灌木（权重压低，别把整片山谷都涂湿）；
    # 路肩草带（路廊两侧 <45m）；平原/缓坡只有很稀的草 → 低权重底色
    veg_hollow = hf * (0.55 + 0.70 * gate)
    veg_valley = valley_k * 0.36
    veg_shoulder = shoulder * (0.42 + 0.50 * gate)
    veg_plain = 0.13 * plain
    veg = np.maximum.reduce([veg_hollow, veg_valley, veg_shoulder, veg_plain])

    # 盐碱地禁植物（P28）：10%..45% 盐度淡出；陡坡 / 海滩与海面排除
    veg *= (1.0 - ss(0.10, 0.45, saltW))
    veg *= ss(0.60, 0.28, slope) * ss(0.6, 2.5, H)
    veg = np.clip(veg, 0.0, 1.0).astype(np.float32)
    veg = gaussian_filter(veg, 0.9).astype(np.float32)
    veg = np.clip(veg, 0.0, 1.0)

    log('hollow>200cm %.1f%%; ridge valley %.1f%%; shoulder %.1f%%; salt %.1f%%' % (
        float((hollow > 200).mean()) * 100, float((valley > 75).mean()) * 100,
        float((clr < 45).mean()) * 100, float((saltW > 0.2).mean()) * 100))
    log('veg mask mean %.4f, >0.15 %.2f%%, >0.4 %.2f%%, >0.7 %.2f%%, max %.3f' % (
        float(veg.mean()), float((veg > 0.15).mean()) * 100, float((veg > 0.4).mean()) * 100,
        float((veg > 0.7).mean()) * 100, float(veg.max())))

    # ---- 6) 写入 SinaiSplatB.png 的 A 通道 ----
    im = Image.open(SPLAT_B)
    arr = np.asarray(im.convert('RGBA')).copy()
    assert arr.shape[0] == n and arr.shape[1] == n, 'splat size mismatch %s' % (arr.shape,)
    old_a = arr[..., 3]
    log('old alpha min %d max %d (expect 255)' % (int(old_a.min()), int(old_a.max())))
    arr[..., 3] = (veg * 255.0 + 0.5).astype(np.uint8)
    Image.fromarray(arr, 'RGBA').save(SPLAT_B)
    log('wrote %s alpha=veg' % os.path.relpath(SPLAT_B, ROOT))

    # ---- 7) 预览图（下采样 1024 蓝绿热图：黑=无植被，青→绿→黄=植被渐密）----
    os.makedirs(os.path.dirname(PREVIEW), exist_ok=True)
    v = np.asarray(Image.fromarray((veg * 255).astype(np.uint8)).resize((1024, 1024), Image.BILINEAR), np.float32) / 255.0
    rgb = np.stack([np.clip(v * 1.9 - 0.55, 0, 1) * 0.95,
                    np.clip(v * 1.7, 0, 1) * 0.92,
                    np.clip(0.28 + v * 0.55, 0, 1) * (1.0 - np.clip(v * 1.3 - 0.35, 0, 0.75)), ], -1)
    Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8)).save(PREVIEW, quality=88)
    log('preview %s' % os.path.relpath(PREVIEW, ROOT))
    log('DONE')


if __name__ == '__main__':
    main()