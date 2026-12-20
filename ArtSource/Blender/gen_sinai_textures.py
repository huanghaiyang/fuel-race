"""FUEL: AFTERBURN - Sinai desert rally sign / crowd / flag texture generator (numpy + Pillow).
Outputs into RawAssets/Textures/Sinai/:
  banners    T_Sinai_Banner_SS1..SS10 (4096x1024)
  boards     T_Sinai_Board_SS2..SS9 (4096x2048)
  sponsors   T_Sinai_Sponsor_0..5 (2048x1024)
  misc       T_Sinai_Crowd (2048x1024), T_Sinai_CheckFlag (1024^2), T_Sinai_Barrier (1024x512), T_Sinai_Flag (1024^2)
Road / ground / cliff textures are built at 4K from Poly Haven photo scans by Tools/build_ph_textures.py.
Run:  blender/5.2/python/bin/python.exe gen_sinai_textures.py
"""
import os, sys, math, random
sys.path.insert(0, r'D:\sgames\fuel-race\.deps')
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
os.makedirs(OUT, exist_ok=True)

FONT_BLACK = r'C:\Windows\Fonts\ariblk.ttf'
FONT_IMPACT = r'C:\Windows\Fonts\impact.ttf'
FONT_COND = r'C:\Windows\Fonts\bahnschrift.ttf'
FONT_BOLD = r'C:\Windows\Fonts\arialbd.ttf'


def font(path, size):
    try:
        return ImageFont.truetype(path, size)
    except Exception:
        return ImageFont.load_default()


def save_rgb(name, arr):
    a = np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8) if arr.dtype != np.uint8 else arr
    im = Image.fromarray(a, 'RGB')
    p = os.path.join(OUT, name + '.png')
    im.save(p, optimize=False)
    print('[sinai-tex] wrote %-24s %s %d KB' % (name, im.size, os.path.getsize(p) // 1024))
    return im


def save_img(name, im):
    p = os.path.join(OUT, name + '.png')
    im.convert('RGB').save(p)
    print('[sinai-tex] wrote %-24s %s %d KB' % (name, im.size, os.path.getsize(p) // 1024))


# ----------------------------------------------------------------------------- normal maps
def sobel_normal(height, strength=2.0):
    """Tileable DirectX-convention tangent-space normal map from a height field in ~[0,1]."""
    h = height.astype(np.float32)
    dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5
    dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5
    nx = -dx * strength
    ny = -dy * strength
    nz = np.ones_like(h)
    l = np.sqrt(nx * nx + ny * ny + nz * nz)
    return np.stack([nx / l * 0.5 + 0.5, ny / l * 0.5 + 0.5, nz / l * 0.5 + 0.5], axis=2)


def save_normal(name, height, strength):
    save_rgb(name, np.clip(sobel_normal(height, strength), 0, 1))


def normal_from_image(src_name, dst_name, strength, blur=1.2):
    im = Image.open(os.path.join(OUT, src_name + '.png')).convert('L')
    if blur > 0:
        im = im.filter(ImageFilter.GaussianBlur(blur))
    h = np.asarray(im, np.float32) / 255.0
    save_normal(dst_name, h, strength)


# ----------------------------------------------------------------------------- noise helpers
def fft_noise(n, beta, seed, aniso=(1.0, 1.0), fmin=1.0, fmax=1e9, w=None, h=None):
    h = h or n; w = w or n
    rng = np.random.default_rng(seed)
    wn = rng.standard_normal((h, w))
    F = np.fft.fft2(wn)
    fy = np.fft.fftfreq(h)[:, None] * h * aniso[1]
    fx = np.fft.fftfreq(w)[None, :] * w * aniso[0]
    f = np.sqrt(fx * fx + fy * fy)
    f[0, 0] = 1.0
    amp = 1.0 / np.power(f, beta)
    amp[f < fmin] = 0.0
    amp[f > fmax] = 0.0
    out = np.real(np.fft.ifft2(F * amp))
    out -= out.mean()
    out /= (out.std() + 1e-9)
    return out


def norm01(x, lo=-2.2, hi=2.2):
    return np.clip((x - lo) / (hi - lo), 0.0, 1.0)


def voronoi_edge(n, cells, seed, warp=10.0, width=0.045):
    """Tileable Voronoi crack mask (1 at cell edges)."""
    rng = np.random.default_rng(seed)
    pts = rng.random((cells, cells, 2))
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / n
    if warp > 0:
        xx = xx + warp * 0.002 * fft_noise(n, 1.8, seed + 5, fmin=1, fmax=12) + warp * 0.0012 * fft_noise(n, 1.2, seed + 6, fmin=10, fmax=60)
        yy = yy + warp * 0.002 * fft_noise(n, 1.8, seed + 7, fmin=1, fmax=12) + warp * 0.0012 * fft_noise(n, 1.2, seed + 8, fmin=10, fmax=60)
    gx = xx * cells; gy = yy * cells
    ix = np.floor(gx).astype(np.int32); iy = np.floor(gy).astype(np.int32)
    fx = gx - ix; fy = gy - iy
    f1 = np.full((n, n), 9.0, np.float32); f2 = np.full((n, n), 9.0, np.float32)
    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            cx = (ix + ox) % cells; cy = (iy + oy) % cells
            px = pts[cy, cx, 0] + ox - fx
            py = pts[cy, cx, 1] + oy - fy
            d = np.sqrt(px * px + py * py)
            # edge distance approximation (F2-F1)
            m1 = d < f1
            f2 = np.where(m1, f1, np.minimum(f2, d))
            f1 = np.where(m1, d, f1)
    edge = f2 - f1
    return np.exp(-(edge / width) ** 2).astype(np.float32)


def mix(a, b, t):
    t = t[..., None] if t.ndim == 2 else t
    return a * (1.0 - t) + b * t


def rgb(r, g, b):
    return np.array([r, g, b], np.float32) / 255.0


def scatter_pebbles(img, seed, count, rmin, rmax, colors, shadow=True, light=0.35):
    """Draw pebbles onto float RGB image (n,n,3) using PIL per-pebble sprites -> blended mask."""
    n = img.shape[0]
    rng = random.Random(seed)
    layer = Image.new('RGB', (n, n), (0, 0, 0))
    mask = Image.new('L', (n, n), 0)
    d = ImageDraw.Draw(layer); dm = ImageDraw.Draw(mask)
    for k in range(count):
        cx = rng.uniform(0, n); cy = rng.uniform(0, n)
        rx = rng.uniform(rmin, rmax); ry = rx * rng.uniform(0.55, 0.95)
        col = rng.choice(colors)
        j = rng.uniform(0.82, 1.12)
        c = tuple(int(min(255, max(0, v * j))) for v in col)
        # wrap around edges for tileability
        for ox in (-n, 0, n):
            for oy in (-n, 0, n):
                if -rx <= cx + ox <= n + rx and -ry <= cy + oy <= n + ry:
                    if shadow:
                        d.ellipse([cx + ox - rx + 1.5, cy + oy - ry + 1.5, cx + ox + rx + 1.5, cy + oy + ry + 1.5], fill=(0, 0, 0))
                    d.ellipse([cx + ox - rx, cy + oy - ry, cx + ox + rx, cy + oy + ry], fill=c)
                    dm.ellipse([cx + ox - rx, cy + oy - ry, cx + ox + rx, cy + oy + ry], fill=255)
    lay = np.asarray(layer, np.float32) / 255.0
    msk = np.asarray(mask, np.float32) / 255.0
    # shadow part (where mask==0 but layer>0) darkens
    sh = (1.0 - msk) * (np.asarray(layer, np.float32).mean(axis=2) > 0)
    img *= (1.0 - 0.25 * sh[..., None])
    out = img * (1.0 - msk[..., None]) + lay * msk[..., None]
    return out


# ----------------------------------------------------------------------------- road textures
def ruts(v, centers=(0.31, 0.69), w=0.055):
    v = v[:, None]
    m = np.zeros_like(v + 0.0)
    for c in centers:
        d = (v - c) / w
        m += np.exp(-d * d)
    return np.clip(m[:, 0], 0, 1)


def make_roads():
    n = 1024
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / n

    # ---------------- SS1 highway asphalt (12 m)
    big = fft_noise(n, 1.9, 3101, fmin=1, fmax=30)
    agg = fft_noise(n, 0.3, 3102, fmin=70, fmax=500)
    agg2 = fft_noise(n, 0.9, 3103, fmin=18, fmax=160)
    v = 0.36 + 0.035 * big + 0.03 * agg2 + 0.035 * agg
    col = np.dstack([v, v * 1.0, v * 1.02])
    wear = ruts(yy[:, 0], (0.30, 0.70), 0.075)
    col *= (1.0 - 0.16 * wear * (0.75 + 0.25 * norm01(big)))[..., None]
    # faint longitudinal tarmac seams
    col *= (0.94 + 0.06 * np.cos(yy * 2 * np.pi * 3 + 0.4 * big))[..., None]
    # cracks
    cr = np.exp(-(np.abs(fft_noise(n, 1.9, 3104, fmin=2, fmax=70)) / 0.05) ** 2)
    col *= (1.0 - 0.45 * cr * norm01(agg2, 0.0, 1.8))[..., None]
    # edge dust (sand blown in)
    edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.055) ** 2) * (0.6 + 0.4 * norm01(fft_noise(n, 1.7, 3105, aniso=(1.0, 0.3), fmin=1, fmax=40)))
    col = mix(col, rgb(186, 150, 105), 0.55 * edge)
    im = Image.fromarray(np.clip(col * 255 + 0.5, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(im)
    paint = (232, 230, 222)
    ew = int(n * 0.013)
    d.rectangle([0, int(n * 0.050), n, int(n * 0.050) + ew], fill=paint)
    d.rectangle([0, int(n * 0.950) - ew, n, int(n * 0.950)], fill=paint)
    # dashed centre line: 3 dashes per tile (tile = 24 m -> 8 m period, 3.6 m dash)
    cw = int(n * 0.012)
    for k in range(3):
        x0 = int((k / 3.0 + 0.01) * n); x1 = x0 + int(0.15 * n)
        d.rectangle([x0, n // 2 - cw // 2, x1, n // 2 + cw // 2], fill=paint)
    arr = np.asarray(im, np.float32) / 255.0
    # roughen the paint so it reads as worn road marking
    w = norm01(fft_noise(n, 1.4, 3106, fmin=2, fmax=220), -1.6, 2.2)
    arr = np.clip(arr * (0.93 + 0.07 * w[..., None]), 0, 1)
    save_rgb('T_Sinai_RoadSS1', arr)

    # ---------------- SS10 city boulevard asphalt (17 m, 4 lanes)
    big = fft_noise(n, 1.9, 5011, fmin=1, fmax=30)
    agg = fft_noise(n, 0.3, 5012, fmin=70, fmax=500)
    agg2 = fft_noise(n, 0.9, 5013, fmin=18, fmax=160)
    v = 0.30 + 0.03 * big + 0.03 * agg2 + 0.035 * agg
    col = np.dstack([v, v * 1.0, v * 1.025])
    wear = ruts(yy[:, 0], (0.13, 0.38, 0.62, 0.87), 0.055)
    col *= (1.0 - 0.13 * wear[..., None])
    cr = np.exp(-(np.abs(fft_noise(n, 1.9, 5014, fmin=2, fmax=70)) / 0.045) ** 2)
    col *= (1.0 - 0.4 * cr * norm01(agg2, 0.0, 1.8))[..., None]
    edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.035) ** 2)
    col = mix(col, rgb(196, 170, 130), 0.5 * edge)
    im = Image.fromarray(np.clip(col * 255 + 0.5, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(im)
    paint = (236, 234, 226)
    ew = int(n * 0.010)
    d.rectangle([0, int(n * 0.038), n, int(n * 0.038) + ew], fill=paint)
    d.rectangle([0, int(n * 0.962) - ew, n, int(n * 0.962)], fill=paint)
    cw = int(n * 0.010)
    for c in (0.26, 0.50, 0.74):
        for k in range(3):
            x0 = int((k / 3.0 + 0.02) * n); x1 = x0 + int(0.13 * n)
            d.rectangle([x0, int(c * n) - cw // 2, x1, int(c * n) + cw // 2], fill=paint)
    arr = np.asarray(im, np.float32) / 255.0
    w = norm01(fft_noise(n, 1.4, 5015, fmin=2, fmax=220), -1.6, 2.2)
    arr = np.clip(arr * (0.93 + 0.07 * w[..., None]), 0, 1)
    save_rgb('T_Sinai_RoadSS10', arr)

    # ---------------- SS2 dune sand track (10 m)
    base = fft_noise(n, 1.7, 2001, fmin=1, fmax=40)
    fine = fft_noise(n, 0.5, 2002, fmin=50, fmax=500)
    rip = np.sin(2 * np.pi * (xx * 34 + 0.4 * fft_noise(n, 2.0, 2003, fmin=1, fmax=10)))
    col = rgb(222, 146, 74) * (1.0 + 0.075 * base + 0.04 * fine + 0.055 * rip * (0.5 + 0.5 * norm01(fine)))[..., None]
    col = mix(col, rgb(196, 118, 52), 0.25 * norm01(fft_noise(n, 1.6, 2004, fmin=1, fmax=20)))
    rt = ruts(yy[:, 0], (0.30, 0.70), 0.06)
    col *= (1.0 - 0.17 * rt)[..., None]
    # compacted darker twin tracks with longitudinal streaks
    streak = 0.75 + 0.25 * norm01(fft_noise(n, 1.3, 2005, aniso=(0.25, 1.0), fmin=2, fmax=90))
    col *= (1.0 - 0.14 * rt * streak)[..., None]
    edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.08) ** 2)
    col = mix(col, rgb(236, 164, 88), 0.5 * edge)
    col = scatter_pebbles(col, 2006, 180, 1.0, 3.2, [(150, 110, 80), (120, 95, 80), (170, 130, 90)], shadow=False)
    save_rgb('T_Sinai_RoadSS2', np.clip(col, 0, 1))

    # ---------------- SS8 maze dunes sand track (10 m) - golden
    base = fft_noise(n, 1.7, 8001, fmin=1, fmax=40)
    fine = fft_noise(n, 0.5, 8002, fmin=50, fmax=500)
    rip = np.sin(2 * np.pi * (xx * 30 - 0.35 * fft_noise(n, 2.0, 8003, fmin=1, fmax=10)))
    col = rgb(228, 176, 86) * (1.0 + 0.07 * base + 0.04 * fine + 0.05 * rip)[..., None]
    rt = ruts(yy[:, 0], (0.30, 0.70), 0.06)
    col *= (1.0 - 0.15 * rt)[..., None]
    # crossing tyre arcs (racing lines crossing the track)
    arcs = np.exp(-((yy - 0.5 - 0.28 * np.sin(xx * 2 * np.pi * 2)) / 0.035) ** 2)
    col *= (1.0 - 0.20 * arcs * (0.5 + 0.5 * norm01(base)))[..., None]
    edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.08) ** 2)
    col = mix(col, rgb(238, 196, 110), 0.45 * edge)
    col = scatter_pebbles(col, 8004, 140, 1.0, 3.0, [(160, 120, 80), (140, 110, 80)], shadow=False)
    save_rgb('T_Sinai_RoadSS8', np.clip(col, 0, 1))

    # ---------------- gravel generator (used for SS3 canyon / SS7 mountain / SS9 gravel / SS4 coast)
    def gravel_road(name, base_rgb, s1, dark, light, peb_cols, peb_count, peb_r=(1.2, 4.2), rut_strength=0.20, pebble_amt=1.0):
        big = fft_noise(n, 1.8, s1, fmin=1, fmax=40)
        g1 = fft_noise(n, 0.55, s1 + 1, fmin=30, fmax=260)
        g2 = fft_noise(n, 0.15, s1 + 2, fmin=120, fmax=510)
        k = 1.0 + 0.10 * big + 0.10 * g1 * pebble_amt + 0.075 * g2 * pebble_amt
        col = rgb(*base_rgb) * k[..., None]
        c = mix(col, rgb(*dark), 0.35 * norm01(fft_noise(n, 1.5, s1 + 3, aniso=(0.5, 1.0), fmin=2, fmax=60)))
        col = c
        rt = ruts(yy[:, 0], (0.30, 0.70), 0.055)
        col *= (1.0 - rut_strength * rt)[..., None]
        edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.07) ** 2) * (0.55 + 0.45 * norm01(fft_noise(n, 1.6, s1 + 4, aniso=(1.0, 0.35), fmin=1, fmax=40)))
        col = mix(col, rgb(*light), 0.42 * edge)
        col = scatter_pebbles(col, s1 + 5, int(peb_count * pebble_amt), peb_r[0], peb_r[1], peb_cols)
        save_rgb(name, np.clip(col, 0, 1))

    gravel_road('T_Sinai_RoadSS3', (168, 96, 62), 3001, (120, 62, 40), (196, 132, 92),
                [(205, 150, 110), (110, 62, 42), (230, 180, 140), (90, 55, 42)], 620)
    gravel_road('T_Sinai_RoadSS4', (196, 172, 136), 4001, (150, 116, 86), (220, 205, 175),
                [(230, 220, 200), (150, 120, 95), (205, 180, 140), (120, 95, 80)], 520, (1.0, 3.6), 0.18, 0.85)
    gravel_road('T_Sinai_RoadSS7', (150, 138, 120), 7001, (105, 98, 92), (192, 180, 160),
                [(200, 190, 172), (96, 88, 80), (220, 210, 196), (130, 120, 104)], 760, (1.4, 5.0), 0.22, 1.0)
    gravel_road('T_Sinai_RoadSS9', (104, 100, 96), 9001, (66, 64, 62), (150, 146, 140),
                [(190, 186, 178), (70, 68, 66), (225, 222, 214), (130, 124, 116), (96, 80, 68)], 1100, (1.5, 5.6), 0.26, 1.15)

    # ---------------- SS5 wadi cracked mud track (11 m)
    crack = voronoi_edge(n, 9, 5001, warp=8.0, width=0.075)
    crack2 = voronoi_edge(n, 22, 5002, warp=6.0, width=0.05)
    big = fft_noise(n, 1.7, 5003, fmin=1, fmax=40)
    fine = fft_noise(n, 0.6, 5004, fmin=40, fmax=400)
    col = rgb(176, 140, 102) * (1.0 + 0.09 * big + 0.05 * fine)[..., None]
    col = mix(col, rgb(198, 166, 124), 0.35 * norm01(fft_noise(n, 1.5, 5005, fmin=1, fmax=22)))
    col *= (1.0 - 0.55 * crack)[..., None]
    col *= (1.0 - 0.30 * crack2 * norm01(big, 0.0, 2.0))[..., None]
    # wet braided channel in the middle
    ch = np.exp(-((yy - 0.5 - 0.08 * np.sin(xx * 2 * np.pi * 2 + 0.6) - 0.05 * np.sin(xx * 2 * np.pi * 5)) / 0.11) ** 2)
    col = mix(col, rgb(104, 92, 84), 0.55 * ch * (0.6 + 0.4 * norm01(fft_noise(n, 1.4, 5006, aniso=(0.3, 1.0), fmin=2, fmax=60))))
    rt = ruts(yy[:, 0], (0.26, 0.74), 0.055)
    col *= (1.0 - 0.16 * rt)[..., None]
    edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.07) ** 2)
    col = mix(col, rgb(206, 178, 138), 0.4 * edge)
    save_rgb('T_Sinai_RoadSS5', np.clip(col, 0, 1))

    # ---------------- SS6 salt flat road (10 m)
    crack = voronoi_edge(n, 11, 6001, warp=18.0, width=0.035)
    big = fft_noise(n, 1.8, 6002, fmin=1, fmax=30)
    fine = fft_noise(n, 0.6, 6003, fmin=40, fmax=400)
    col = rgb(236, 236, 230) * (1.0 + 0.035 * big + 0.025 * fine)[..., None]
    col = mix(col, rgb(214, 210, 196), 0.45 * norm01(fft_noise(n, 1.6, 6004, fmin=1, fmax=24)))
    col *= (1.0 - 0.20 * crack)[..., None]
    # tyre rubber streaks along the road
    rng = np.random.default_rng(6005)
    streak_noise = 0.55 + 0.45 * norm01(fft_noise(n, 1.4, 6006, aniso=(0.12, 1.0), fmin=1, fmax=70))
    rub = np.zeros((n, n), np.float32)
    for c, wd, st in ((0.285, 0.020, 0.60), (0.325, 0.016, 0.45), (0.675, 0.016, 0.45), (0.715, 0.020, 0.60), (0.50, 0.010, 0.25)):
        rub += st * np.exp(-((yy - c) / wd) ** 2)
    # break the streaks up along U so they look like stretched rubber smears
    smear = norm01(fft_noise(n, 2.0, 6007, aniso=(0.06, 1.0), fmin=1, fmax=30), -0.6, 1.6)
    col = mix(col, rgb(52, 50, 52), np.clip(rub * (0.35 + 0.65 * streak_noise) * (0.5 + 0.5 * smear), 0, 0.82))
    edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.05) ** 2)
    col = mix(col, rgb(206, 180, 140), 0.35 * edge)
    save_rgb('T_Sinai_RoadSS6', np.clip(col, 0, 1))

    # relief for the unpaved stages (ruts, stones, crust): tangent normals from the albedo luminance
    for ss in range(2, 10):
        normal_from_image('T_Sinai_RoadSS%d' % ss, 'T_Sinai_RoadSS%d_N' % ss, 4.5, blur=1.6)


# ----------------------------------------------------------------------------- ground overlay textures
def make_grounds():
    n = 1024
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / n
    # ---- salt pan
    crack = voronoi_edge(n, 13, 6111, warp=22.0, width=0.045)
    crack2 = voronoi_edge(n, 30, 6112, warp=16.0, width=0.03)
    big = fft_noise(n, 1.8, 6113, fmin=1, fmax=30)
    fine = fft_noise(n, 0.6, 6114, fmin=40, fmax=420)
    col = rgb(236, 232, 218) * (1.0 + 0.04 * big + 0.03 * fine)[..., None]
    col = mix(col, rgb(212, 196, 168), 0.5 * norm01(fft_noise(n, 1.7, 6115, fmin=1, fmax=20)))
    col *= (1.0 - 0.34 * crack)[..., None]
    col *= (1.0 - 0.18 * crack2)[..., None]
    col = mix(col, rgb(176, 138, 96), 0.22 * np.exp(-(np.abs(fft_noise(n, 2.0, 6116, fmin=2, fmax=40)) / 0.07) ** 2))
    save_rgb('T_Sinai_SaltPan', np.clip(col, 0, 1))
    h_salt = 1.0 - 0.85 * crack - 0.42 * crack2 + 0.035 * big + 0.02 * fine
    save_normal('T_Sinai_SaltPan_N', h_salt, 16.0)

    # ---- wadi cracked mud
    crack = voronoi_edge(n, 10, 5111, warp=8.0, width=0.075)
    crack2 = voronoi_edge(n, 24, 5112, warp=6.0, width=0.05)
    big = fft_noise(n, 1.7, 5113, fmin=1, fmax=30)
    fine = fft_noise(n, 0.6, 5114, fmin=40, fmax=420)
    col = rgb(172, 138, 100) * (1.0 + 0.10 * big + 0.05 * fine)[..., None]
    col = mix(col, rgb(204, 172, 132), 0.42 * norm01(fft_noise(n, 1.5, 5115, fmin=1, fmax=22)))
    col *= (1.0 - 0.62 * crack)[..., None]
    col *= (1.0 - 0.32 * crack2 * norm01(big, 0.0, 2.0))[..., None]
    save_rgb('T_Sinai_WadiMud', np.clip(col, 0, 1))
    # curled mud plates: high centres, deep cracks
    plate = 1.0 - 0.95 * crack - 0.5 * crack2 * norm01(big, 0.0, 2.0) + 0.10 * big + 0.05 * fine
    save_normal('T_Sinai_WadiMud_N', plate, 20.0)

    # ---- gravel field
    big = fft_noise(n, 1.8, 9111, fmin=1, fmax=40)
    g1 = fft_noise(n, 0.55, 9112, fmin=30, fmax=260)
    g2 = fft_noise(n, 0.15, 9113, fmin=120, fmax=510)
    col = rgb(128, 121, 112) * (1.0 + 0.12 * big + 0.14 * g1 + 0.10 * g2)[..., None]
    col = mix(col, rgb(84, 78, 72), 0.4 * norm01(fft_noise(n, 1.6, 9114, fmin=1, fmax=24)))
    col *= (1.0 - 0.4 * np.exp(-(np.abs(fft_noise(n, 2.0, 9115, fmin=2, fmax=40)) / 0.05) ** 2))[..., None]
    col = scatter_pebbles(col, 9116, 3800, 1.5, 6.5, [(188, 182, 170), (74, 72, 68), (202, 195, 182), (148, 138, 124), (120, 98, 84), (166, 152, 130)])
    save_rgb('T_Sinai_GravelField', np.clip(col, 0, 1))
    normal_from_image('T_Sinai_GravelField', 'T_Sinai_GravelField_N', 14.0, blur=0.8)

    # ---- city paving
    big = fft_noise(n, 1.8, 1211, fmin=1, fmax=30)
    fine = fft_noise(n, 0.6, 1212, fmin=40, fmax=420)
    col = rgb(198, 176, 142) * (1.0 + 0.06 * big + 0.04 * fine)[..., None]
    tiles = 8
    gx = xx * tiles; gy = yy * tiles
    jx = np.minimum(gx - np.floor(gx), 1 - (gx - np.floor(gx)))
    jy = np.minimum(gy - np.floor(gy), 1 - (gy - np.floor(gy)))
    joint = np.exp(-(np.minimum(jx, jy) / 0.035) ** 2)
    col *= (1.0 - 0.35 * joint)[..., None]
    # per tile tint variation
    rng = np.random.default_rng(1213)
    tv = rng.uniform(0.88, 1.08, (tiles, tiles)).astype(np.float32)
    tvr = np.repeat(np.repeat(tv, n // tiles, axis=0), n // tiles, axis=1)
    col *= tvr[..., None]
    save_rgb('T_Sinai_CityPaving', np.clip(col, 0, 1))
    h_pave = (1.0 - 0.9 * joint) * tvr + 0.04 * big + 0.025 * fine
    save_normal('T_Sinai_CityPaving_N', h_pave, 9.0)

    # ---- neutral desert grain (multiplied with vertex colours by M_SinaiTerrain; mean ~0.80)
    big = fft_noise(n, 1.9, 7111, fmin=1, fmax=14)
    med = fft_noise(n, 1.3, 7112, fmin=8, fmax=90)
    fine = fft_noise(n, 0.55, 7113, fmin=70, fmax=500)
    # wind-blown sand ripples: warped parallel crests, tileable because integer cycles over the texture
    warp = fft_noise(n, 1.9, 7114, fmin=1, fmax=10)
    phase = (xx * 18.0 + yy * 7.0 + 0.55 * warp) * 2.0 * math.pi
    ripple = np.sin(phase) * (0.6 + 0.4 * norm01(fft_noise(n, 1.7, 7115, fmin=1, fmax=16), -1.5, 1.5))
    v = 0.80 * (1.0 + 0.085 * big + 0.055 * med + 0.105 * fine + 0.062 * ripple)
    v = np.clip(v, 0.30, 1.0)
    grain = np.stack([v * 1.0, v * 0.985, v * 0.95], axis=2).astype(np.float32)
    save_rgb('T_Sinai_Grain', grain)
    # sand grain + ripples relief
    h_grain = 0.5 * fine + 0.35 * med + 0.36 * ripple + 0.30 * big
    save_normal('T_Sinai_Grain_N', h_grain, 5.4)
    # flat neutral normal for materials that do not need relief
    save_normal('T_Sinai_Flat_N', np.zeros((16, 16), np.float32), 0.0)


# ----------------------------------------------------------------------------- text signs
def fit_font(d, text, path, max_w, max_size, min_size=20):
    size = max_size
    while size > min_size:
        f = font(path, size)
        bb = d.textbbox((0, 0), text, font=f)
        if bb[2] - bb[0] <= max_w:
            return f, bb
        size -= 4
    f = font(path, min_size)
    return f, d.textbbox((0, 0), text, font=f)


def txt_center(d, cx, cy, text, f, fill, stroke=0, stroke_fill=(0, 0, 0)):
    bb = d.textbbox((0, 0), text, font=f, stroke_width=stroke)
    w = bb[2] - bb[0]; h = bb[3] - bb[1]
    d.text((cx - w / 2 - bb[0], cy - h / 2 - bb[1]), text, font=f, fill=fill, stroke_width=stroke, stroke_fill=stroke_fill)


def hazard(d, x0, y0, x1, y1, step, col_a, col_b, direction=1):
    """Diagonal hazard stripes inside a rectangle."""
    w = x1 - x0; h = y1 - y0
    d.rectangle([x0, y0, x1, y1], fill=col_a)
    k = -h - step
    while k < w + h:
        pts = []
        if direction > 0:
            # stripes leaning "/" (bottom-left to top-right)
            pts = [(x0 + k, y1), (x0 + k + step, y1), (x0 + k + step + h, y0), (x0 + k + h, y0)]
        else:
            pts = [(x0 + k, y0), (x0 + k + step, y0), (x0 + k + step + h, y1), (x0 + k + h, y1)]
        # clip polygon to rect via drawing on temp layer
        tmp = Image.new('RGB', (w, h), col_a)
        td = ImageDraw.Draw(tmp)
        td.polygon([(p[0] - x0, p[1] - y0) for p in pts], fill=col_b)
        # paste only inside rect using mask -> simply use rectangle crop drawing
        d._image.paste(tmp, (x0, y0)) if hasattr(d, '_image') else None
        k += step * 2


def hazard_rect(im, rect, step, col_a, col_b, direction=1):
    x0, y0, x1, y1 = rect
    w = x1 - x0; h = y1 - y0
    tmp = Image.new('RGB', (w, h), col_a)
    td = ImageDraw.Draw(tmp)
    k = -h - step
    while k < w + h:
        if direction > 0:
            pts = [(k, h), (k + step, h), (k + step + h, 0), (k + h, 0)]
        else:
            pts = [(k, 0), (k + step, 0), (k + step + h, h), (k + h, h)]
        td.polygon(pts, fill=col_b)
        k += step * 2
    im.paste(tmp, (x0, y0))


STAGES = [
    ('SS1', 'START', 'GULF OF SUEZ DESERT HIGHWAY', (255, 150, 30)),
    ('SS2', 'HIGH DUNES', 'DUNE HIGH-SPEED SECTION', (255, 205, 60)),
    ('SS3', 'ROCK CANYON', 'NARROW GRAVEL CANYON', (235, 85, 60)),
    ('SS4', 'COASTAL GRAVEL', 'RED SEA COAST ROAD', (70, 200, 210)),
    ('SS5', 'DRY RIVERBED', 'WADI CROSSING', (215, 178, 132)),
    ('SS6', 'SALT FLAT', 'SABKHA SPEED STRAIGHT', (235, 240, 250)),
    ('SS7', 'MOUNTAIN CLIMB', 'RIDGE CLIMB', (170, 140, 255)),
    ('SS8', 'MAZE DUNES', 'DUNE MAZE', (255, 150, 195)),
    ('SS9', 'FINAL ATTACK', 'GRAVEL ATTACK', (140, 225, 140)),
    ('SS10', 'FINAL SHARM EL-SHEIKH', 'CITY FINISH', (90, 170, 255)),
]


def make_banners():
    W, H = 4096, 1024
    S = W / 1024.0

    def P(v):
        return int(round(v * S))
    for i, (ss, title, sub, acc) in enumerate(STAGES):
        im = Image.new('RGB', (W, H), (14, 20, 40))
        d = ImageDraw.Draw(im)
        # subtle vertical gradient
        for y in range(H):
            t = y / float(H)
            d.line([(0, y), (W, y)], fill=(int(14 + 10 * t), int(20 + 12 * t), int(40 + 18 * t)))
        # hazard ends
        hazard_rect(im, (0, 0, P(104), H), P(26), (244, 190, 24), (205, 38, 28), 1 if i % 2 == 0 else -1)
        hazard_rect(im, (W - P(104), 0, W, H), P(26), (240, 240, 236), (20, 26, 46), -1 if i % 2 == 0 else 1)
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, W - 1, H - 1], outline=acc, width=P(5))
        d.rectangle([P(104), 0, W - P(104), P(5)], fill=acc)
        # accent chevrons
        for k in range(3):
            x = P(112) + k * P(13)
            d.polygon([(x, P(16)), (x + P(7), P(16)), (x + P(17), P(28)), (x + P(7), P(40)), (x, P(40)), (x + P(10), P(28))], fill=acc)
        label = '%s  %s' % (ss, title)
        f, bb = fit_font(d, label, FONT_IMPACT, W - P(104) * 2 - P(80), P(108), P(20))
        txt_center(d, W // 2, P(104), label, f, (248, 246, 240), stroke=P(2), stroke_fill=(0, 0, 0))
        f2, _ = fit_font(d, sub, FONT_COND, W - P(104) * 2 - P(120), P(34), P(16))
        txt_center(d, W // 2, P(196), sub, f2, acc)
        txt_center(d, W // 2, P(230), 'SINAI DESERT RALLY RAID', font(FONT_COND, P(22)), (150, 158, 178))
        save_img('T_Sinai_Banner_%s' % ss, im)


def make_boards():
    W, H = 4096, 2048
    S = W / 768.0

    def P(v):
        return int(round(v * S))
    for i, (ss, title, sub, acc) in enumerate(STAGES):
        if ss in ('SS1', 'SS10'):
            continue
        im = Image.new('RGB', (W, H), (238, 232, 216))
        d = ImageDraw.Draw(im)
        # frame
        d.rectangle([0, 0, W - 1, H - 1], outline=(24, 26, 32), width=P(12))
        d.rectangle([P(12), P(12), W - P(13), P(52)], fill=(24, 26, 32))
        txt_center(d, W // 2, P(32), 'SINAI DESERT RALLY RAID', font(FONT_COND, P(26)), (236, 232, 216))
        # big SS number left
        fss = font(FONT_IMPACT, P(124))
        txt_center(d, P(150), P(150), ss, fss, acc if sum(acc) < 420 else (24, 26, 32), stroke=P(4), stroke_fill=(20, 22, 28))
        # title right
        ft, _ = fit_font(d, title, FONT_IMPACT, P(430), P(74), P(30))
        txt_center(d, P(492), P(128), title, ft, (20, 22, 28))
        d.line([P(296), P(186), W - P(40), P(186)], fill=(20, 22, 28), width=P(5))
        ft2, _ = fit_font(d, sub, FONT_COND, P(430), P(34), P(16))
        txt_center(d, P(492), P(222), sub, ft2, (70, 72, 80))
        # chevrons pointing right
        for k in range(4):
            x = P(296) + k * P(104)
            c = acc if k < 3 else (20, 22, 28)
            d.polygon([(x, P(270)), (x + P(44), P(270)), (x + P(80), P(312)), (x + P(44), P(354)), (x, P(354)), (x + P(36), P(312))], fill=c)
        save_img('T_Sinai_Board_%s' % ss, im)


def make_sponsors():
    W, H = 2048, 1024
    S = W / 512.0

    def P(v):
        return int(round(v * S))
    specs = [
        ('AFTERBURN', 'FUEL', (228, 74, 20), (255, 150, 30), (255, 246, 232)),
        ('SINAI RALLY', 'OFFICIAL PARTNER', (244, 196, 30), (20, 22, 28), (20, 22, 28)),
        ('RED SEA OIL', 'ENERGY', (10, 92, 104), (40, 190, 200), (240, 250, 250)),
        ('GRIP-X TYRES', 'MOTORSPORT', (22, 22, 26), (215, 40, 30), (240, 240, 236)),
        ('TURBINE', 'ENERGY', (14, 28, 70), (70, 190, 255), (236, 244, 255)),
        ('NITRO COLA', 'ICE COLD', (190, 24, 28), (250, 246, 240), (250, 246, 240)),
    ]
    for i, (big, small, bg, acc, fg) in enumerate(specs):
        im = Image.new('RGB', (W, H), bg)
        d = ImageDraw.Draw(im)
        if i == 1:
            hazard_rect(im, (0, 0, W, P(34)), P(24), acc, bg, 1)
            hazard_rect(im, (0, H - P(34), W, H), P(24), acc, bg, -1)
            d = ImageDraw.Draw(im)
        if i == 2:
            for k in range(5):
                pts = [(x, H - P(10) - int(P(18) * math.sin((x + k * P(40)) / (70.0 * S) + k))) for x in range(0, W + 1, P(16))]
                d.line(pts, fill=acc, width=P(6))
        if i == 3:
            d.rectangle([0, 0, P(26), H], fill=acc)
            d.rectangle([W - P(26), 0, W, H], fill=acc)
        d.rectangle([P(8), P(8), W - P(9), H - P(9)], outline=acc, width=P(4))
        f, _ = fit_font(d, big, FONT_IMPACT, W - P(70), P(118), P(20))
        txt_center(d, W // 2, H // 2 - P(22), big, f, fg, stroke=P(2), stroke_fill=(0, 0, 0) if sum(fg) > 500 else fg)
        fs, _ = fit_font(d, small, FONT_COND, W - P(120), P(34), P(14))
        txt_center(d, W // 2, H // 2 + P(66), small, fs, acc if sum(acc) < 560 else fg)
        save_img('T_Sinai_Sponsor_%d' % i, im)


def make_misc():
    # ---- crowd strip (tileable horizontally), 2048x1024
    W, H = 2048, 1024
    S = W / 1024.0

    def P(v):
        return int(round(v * S))
    rng = random.Random(777)
    im = Image.new('RGB', (W, H), (34, 32, 36))
    d = ImageDraw.Draw(im)
    rows = 7
    rh = H / rows
    clothes = [(210, 60, 50), (240, 190, 50), (60, 120, 200), (235, 235, 230), (40, 150, 110), (230, 120, 40), (150, 80, 180), (200, 200, 210), (30, 40, 80), (220, 90, 130), (90, 160, 220), (250, 240, 210)]
    skins = [(236, 190, 150), (205, 150, 110), (150, 100, 70), (242, 205, 170), (110, 70, 48)]
    for r in range(rows):
        y0 = r * rh
        # seat back / shadow band
        d.rectangle([0, y0, W, y0 + rh * 0.96], fill=(44 + r * 3, 40 + r * 2, 46 + r * 2))
        x = -rng.uniform(0, P(18))
        while x < W + P(20):
            bw = rng.uniform(P(20), P(27))
            bh = rng.uniform(0.50, 0.62) * rh
            cx = x + bw / 2
            col = rng.choice(clothes)
            j = rng.uniform(0.75, 1.05)
            col = tuple(int(min(255, c * j)) for c in col)
            # torso
            for ox in (-W, 0, W):
                d.rounded_rectangle([cx - bw * 0.52 + ox, y0 + rh * 0.46, cx + bw * 0.52 + ox, y0 + rh * 1.02], radius=P(6), fill=col)
            # head
            sk = rng.choice(skins)
            jj = rng.uniform(0.78, 1.02)
            sk = tuple(int(min(255, c * jj)) for c in sk)
            hr = rng.uniform(P(7.5), P(9.5))
            hy = y0 + rh * 0.30
            for ox in (-W, 0, W):
                d.ellipse([cx - hr + ox, hy - hr, cx + hr + ox, hy + hr], fill=sk)
                # hair / cap
                if rng.random() < 0.75:
                    hc = rng.choice([(30, 24, 20), (60, 40, 24), (20, 20, 24), col])
                    d.pieslice([cx - hr - P(1) + ox, hy - hr - P(2), cx + hr + P(1) + ox, hy + hr], 180, 360, fill=hc)
            # occasional raised arms / phone / flag
            if rng.random() < 0.18:
                ax = cx + rng.choice([-1, 1]) * bw * 0.45
                ay = y0 + rh * 0.12
                for ox in (-W, 0, W):
                    d.line([(ax + ox, y0 + rh * 0.52), (ax + ox + rng.uniform(-P(4), P(4)), ay)], fill=col, width=P(6))
                    d.ellipse([ax - P(4) + ox, ay - P(5), ax + P(4) + ox, ay + P(3)], fill=sk)
            x += bw + rng.uniform(P(3), P(7))
        # dark gap line between rows
        d.rectangle([0, y0 - P(2), W, y0 + P(2)], fill=(22, 20, 24))
    im = im.filter(ImageFilter.GaussianBlur(1.2))
    save_img('T_Sinai_Crowd', im)

    # ---- checkered flag (1024^2)
    n = 1024
    a = np.zeros((n, n, 3), np.uint8)
    cells = 8
    cs = n // cells
    for iy in range(cells):
        for ix in range(cells):
            c = 240 if (ix + iy) % 2 == 0 else 16
            a[iy * cs:(iy + 1) * cs, ix * cs:(ix + 1) * cs] = (c, c, c + (6 if c > 100 else 0))
    # cloth shading wave
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / n
    sh = 0.86 + 0.14 * np.sin(xx * 2 * np.pi * 2.5 + 0.8 * np.sin(yy * 6.0))
    a = np.clip(a.astype(np.float32) * sh[..., None], 0, 255).astype(np.uint8)
    save_rgb('T_Sinai_CheckFlag', a)

    # ---- barrier stripes (red / white diagonal, tiles horizontally), 1024x512
    W2, H2 = 1024, 512
    bm = Image.new('RGB', (W2, H2), (236, 232, 224))
    bd = ImageDraw.Draw(bm)
    step = 128
    for k in range(-H2, W2 + step, step * 2):
        bd.polygon([(k, H2), (k + step, H2), (k + step + H2, 0), (k + H2, 0)], fill=(204, 44, 32))
    # subtle grime
    arr = np.asarray(bm, np.float32) / 255.0
    arr *= (0.92 + 0.08 * norm01(fft_noise(W2, 1.6, 4242, w=W2, h=H2)))[..., None]
    save_rgb('T_Sinai_Barrier', np.clip(arr, 0, 1))

    # ---- rally flag (1024^2)
    fm = Image.new('RGB', (1024, 1024), (238, 92, 24))
    fd = ImageDraw.Draw(fm)
    fd.polygon([(0, 600), (1024, 360), (1024, 600), (0, 840)], fill=(246, 240, 228))
    fd.polygon([(0, 0), (1024, 0), (1024, 136), (0, 136)], fill=(20, 22, 28))
    txt_center(fd, 512, 760, 'SINAI', font(FONT_IMPACT, 248), (20, 22, 28))
    txt_center(fd, 512, 240, 'RALLY', font(FONT_IMPACT, 176), (246, 240, 228))
    save_img('T_Sinai_Flag', fm)


def make_cliff():
    """Tiled PBR sandstone cliff wall: warped horizontal strata with ledges, desert varnish streaks, block joints."""
    n = 1024
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / n
    warp = fft_noise(n, 2.0, 8111, fmin=1, fmax=6)
    warp2 = fft_noise(n, 1.6, 8112, fmin=1, fmax=16)
    # 7 strata bands per tile; integer band count keeps the texture tileable along V
    bandf = yy * 7.0 + 0.060 * warp + 0.022 * warp2
    bi = np.floor(bandf).astype(np.int32)
    bf = bandf - bi
    # band profile: proud face with a recessed bedding seam at both edges
    ledge = 1.0 - np.exp(-(bf / 0.11) ** 2) - np.exp(-((1.0 - bf) / 0.11) ** 2)
    ledge = np.clip(ledge, 0.0, 1.0)
    rng = np.random.default_rng(8113)
    tone = rng.uniform(-1.0, 1.0, 7).astype(np.float32)[(bi % 7)].astype(np.float32)
    grain_big = fft_noise(n, 1.7, 8114, fmin=2, fmax=40)
    grain_med = fft_noise(n, 1.2, 8115, fmin=12, fmax=140)
    grain_fine = fft_noise(n, 0.5, 8116, fmin=60, fmax=480)
    # vertical desert-varnish / water runoff streaks (stretched along V)
    streak = norm01(fft_noise(n, 1.3, 8117, aniso=(1.0, 0.085), fmin=3, fmax=60), -1.4, 1.8)
    # vertical fracture lines (stretched along V) + fine secondary cracks within the beds
    vf = fft_noise(n, 1.5, 8118, aniso=(1.0, 0.055), fmin=2, fmax=48)
    vcrack = np.exp(-(np.abs(vf) / 0.045) ** 2).astype(np.float32) * norm01(fft_noise(n, 1.9, 8119, fmin=1, fmax=14), -1.0, 1.2)
    joints = voronoi_edge(n, 14, 8120, warp=5.0, width=0.016) * (0.35 + 0.65 * norm01(grain_med, -1.0, 1.4))
    # palette: deep red-brown shadow bands, ochre body, pale sun-bleached sandstone
    t_pale = np.clip(0.52 + 0.42 * tone + 0.20 * grain_big, 0.0, 1.0).astype(np.float32)
    col = mix(rgb(128, 62, 42), rgb(228, 164, 112), t_pale)
    col = col * 0.58 + rgb(190, 102, 60).astype(np.float32) * 0.42
    col *= (1.0 + 0.10 * grain_big + 0.06 * grain_med + 0.05 * grain_fine)[..., None]
    # recessed bedding seams darker; proud faces sun-bleached
    col *= (0.62 + 0.44 * ledge)[..., None]
    # dark varnish running down the wall face
    col = mix(col, rgb(88, 48, 38), (0.42 * streak * (0.5 + 0.5 * norm01(warp2, -1.5, 1.5))).astype(np.float32))
    # pale talus dust / sand settling on the ledge tops
    dust = ((1.0 - ledge) * norm01(grain_med, -0.8, 1.4) * 0.34).astype(np.float32)
    col = mix(col, rgb(232, 190, 138), dust)
    col *= (1.0 - 0.60 * vcrack)[..., None]
    col *= (1.0 - 0.45 * joints)[..., None]
    save_rgb('T_Sinai_Cliff', np.clip(col, 0, 1))
    h = 0.55 * ledge + 0.14 * warp2 + 0.10 * grain_big + 0.08 * grain_med + 0.05 * grain_fine - 0.55 * vcrack - 0.25 * joints - 0.10 * streak
    save_normal('T_Sinai_Cliff_N', h.astype(np.float32), 16.0)


if __name__ == '__main__':
    # NOTE (v6, 2026-12-20): the road / ground / cliff textures were superseded by the 4K Poly Haven photo pipeline
    # (Tools/build_ph_textures.py). Do NOT run make_roads()/make_grounds()/make_cliff() here any more - they would
    # overwrite the 4K T_Sinai_* textures with 1K procedural stand-ins. Only the vector-style sign artwork is
    # generated from this script, now at 2K-4K (banners 4096x1024, boards 4096x2048, sponsors 2048x1024,
    # crowd 2048x1024, flags 1024^2, barrier 1024x512).
    make_banners()
    make_boards()
    make_sponsors()
    make_misc()
    print('[sinai-tex] done (signs) ->', OUT)