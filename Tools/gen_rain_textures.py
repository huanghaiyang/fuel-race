"""P47: 生成雨滴系统程序化贴图（RawAssets/Textures/Rain/）：
  T_RainStreak.png   64x512 （RGB 白，A=柔边雨丝：尾部渐隐、头部略实、横向高斯截面）
  T_RainCurtain.png  512x1024（可平铺雨幕条纹，A=雨线密度）
  T_RainSplash.png   256x256（俯视溅水花：外圈水环 + 冠状水花 + 内涟漪）
Run: D:\\ProgramData\\anaconda3\\python.exe -I Tools/gen_rain_textures.py
"""
import os
import numpy as np
from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Rain')
os.makedirs(OUT, exist_ok=True)


def save_rgba(name, rgb, a):
    rgb = np.clip(rgb, 0, 255).astype(np.uint8)
    a = np.clip(a * 255.0, 0, 255).astype(np.uint8)
    img = np.dstack([rgb, a])
    Image.fromarray(img, 'RGBA').save(os.path.join(OUT, name))
    print('wrote', name, img.shape, 'alpha mean %.3f max %.3f' % (a.mean() / 255.0, a.max() / 255.0))


def make_streak():
    w, h = 64, 512
    u = (np.arange(w)[None, :] + 0.5) / w
    v = (np.arange(h)[:, None] + 0.5) / h  # 0 尾(上/后) .. 1 头(前/下)
    # 头部略实、尾部渐隐：截面宽度随 v 变宽
    half = 0.10 + 0.09 * v
    au = np.exp(-((u - 0.5) / half) ** 2)
    av = np.clip(v / 0.62, 0, 1) ** 0.9 * np.clip((1.0 - v) / 0.16, 0, 1) ** 0.7
    a = au * av
    # 沿长度加一点强弱起伏（雨丝不均匀）
    ripple = 0.88 + 0.12 * np.sin(v * 37.0 + 1.3)
    a = np.clip(a * ripple, 0, 1)
    rgb = np.ones((h, w, 3)) * 255.0
    save_rgba('T_RainStreak.png', rgb, a)


def make_curtain():
    rng = np.random.RandomState(47)
    w, h = 512, 1024
    acc = np.zeros((h, w), dtype=np.float32)
    n = 520
    xs = rng.uniform(0, w, n)
    y0 = rng.uniform(0, h, n)
    ln = rng.uniform(70, 420, n)
    wid = rng.uniform(0.8, 2.6, n)
    amp = rng.uniform(0.18, 0.85, n)
    yy = np.arange(h, dtype=np.float32)[:, None]
    xx = np.arange(w, dtype=np.float32)[None, :]
    for i in range(n):
        # 竖线：沿 y 从 y0 到 y0+ln，首尾线性衰减；x 高斯截面（平铺 wrap）
        dy = (yy - y0[i]) % h
        along = np.where(dy < ln[i], dy / ln[i], 0.0)
        prof = np.sin(np.pi * along) ** 0.8
        dx = np.minimum(np.abs(xx - xs[i]), w - np.abs(xx - xs[i]))
        cross = np.exp(-(dx / wid[i]) ** 2)
        acc += (prof * cross * amp[i]).astype(np.float32)
    # 轻微竖向拉伸柔化
    img_a = Image.fromarray(np.clip(acc * 255.0, 0, 255).astype(np.uint8), 'L')
    img_a = img_a.filter(ImageFilter.GaussianBlur(0.6))
    a = np.asarray(img_a).astype(np.float32) / 255.0
    # 归一化：保留稀疏弱线，避免大片实白
    a = np.clip(a * 0.95, 0, 1)
    rgb = np.ones((h, w, 3)) * 255.0
    save_rgba('T_RainCurtain.png', rgb, a)


def make_splash():
    w = h = 256
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    x = (x + 0.5) / w * 2.0 - 1.0
    y = (y + 0.5) / h * 2.0 - 1.0
    r = np.sqrt(x * x + y * y)
    th = np.arctan2(y, x)
    # 外圈水环
    ring = np.exp(-((r - 0.58) / 0.085) ** 2)
    ring2 = 0.45 * np.exp(-((r - 0.30) / 0.06) ** 2)
    # 冠状水花：12 根径向短刺（在环外一点点）
    spikes = np.zeros_like(r)
    rng = np.random.RandomState(7)
    for i in range(14):
        ang = i / 14.0 * 2.0 * np.pi + rng.uniform(-0.12, 0.12)
        leng = rng.uniform(0.16, 0.34)
        da = np.angle(np.exp(1j * (th - ang)))
        dth = np.exp(-(da / 0.055) ** 2)
        rr = np.clip((r - 0.55) / leng, 0, 1)
        seg = np.where((r >= 0.55) & (r <= 0.55 + leng), (1.0 - rr) ** 1.3, 0.0)
        spikes = np.maximum(spikes, dth * seg * 0.85)
    a = np.clip(ring + ring2 + spikes, 0, 1) * np.clip((1.0 - r) / 0.12, 0, 1)
    rgb = np.ones((h, w, 3)) * 255.0
    save_rgba('T_RainSplash.png', rgb, a)


if __name__ == '__main__':
    make_streak()
    make_curtain()
    make_splash()