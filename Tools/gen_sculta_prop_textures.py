"""Generate tileable PBR texture families for the Sculta ground props (SM_Prop_*).

Families (each -> _BC albedo, _N tangent normal, _R roughness in R channel):
  T_Prop_PaintWorn     spray-painted steel/plastic, subtle mottle + chips + scratches (neutral, tintable)
  T_Prop_MetalGalv     galvanised / brushed steel, spangle crystallites + streaks (tintable)
  T_Prop_RustWorn      heavy rust oxide patches with pits (coloured, tint ~ white)
  T_Prop_Rubber        vulcanised rubber micro grain (neutral, tintable)
  T_Prop_Concrete      cast concrete pores + aggregate speckle (tintable)
  T_Prop_Fabric        woven canvas / burlap / webbing threads (neutral, tintable)
  T_Prop_LightLens     ribbed warning-beacon lens (spiral ribs, neutral-red, used by PlasticRedLight)

Run:  D:\\ProgramData\\anaconda3\\python.exe Tools/gen_sculta_prop_textures.py
Outputs: RawAssets/Textures/Props/T_Prop_<Family>{,_N,_R}.png
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Props')
os.makedirs(OUT, exist_ok=True)
N = 1024
rng = np.random.default_rng(20261223)


def gblur(a, sigma):
    """Periodic gaussian blur through FFT."""
    f = np.fft.rfft2(a)
    fy = np.fft.fftfreq(a.shape[0])[:, None]
    fx = np.fft.rfftfreq(a.shape[1])[None, :]
    f *= np.exp(-2.0 * (np.pi ** 2) * (sigma ** 2) * (fx ** 2 + fy ** 2))
    return np.fft.irfft2(f, s=a.shape)


def noise(sigma, seed):
    r = np.random.default_rng(seed)
    a = gblur(r.standard_normal((N, N)), sigma)
    a -= a.min()
    a /= max(a.max(), 1e-9)
    return a


def fbm(seed, sigmas=(120, 48, 18, 6), weights=(1.0, 0.5, 0.25, 0.12)):
    out = np.zeros((N, N))
    wsum = 0.0
    for i, (s, w) in enumerate(zip(sigmas, weights)):
        out += w * noise(s, seed + i * 17)
        wsum += w
    out /= wsum
    out -= out.min()
    out /= out.max()
    return out


def normal_from_height(h, strength):
    dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5 * N / 64.0
    dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5 * N / 64.0
    nx = -dx * strength
    ny = dy * strength
    nz = np.ones_like(h)
    l = np.sqrt(nx * nx + ny * ny + nz * nz)
    n = np.stack([nx / l, ny / l, nz / l], -1)
    return ((n * 0.5 + 0.5) * 255.0).clip(0, 255).astype(np.uint8)


def save(name, bc, h, rough, nstrength):
    bc = np.clip(bc, 0, 1)
    if bc.ndim == 2:
        bc = np.stack([bc] * 3, -1)
    Image.fromarray((bc * 255.0).astype(np.uint8), 'RGB').save(os.path.join(OUT, name + '.png'))
    Image.fromarray(normal_from_height(h, nstrength), 'RGB').save(os.path.join(OUT, name + '_N.png'))
    r = np.clip(rough, 0, 1)
    rim = np.stack([r, r, r], -1)
    Image.fromarray((rim * 255.0).astype(np.uint8), 'RGB').save(os.path.join(OUT, name + '_R.png'))
    print('wrote', name, 'bc mean=%.2f rgh mean=%.2f' % (bc.mean(), r.mean()))


def scratches(seed, count=70, width=1.5):
    """Periodic thin scratch lines accumulated into a 0..1 mask."""
    r = np.random.default_rng(seed)
    m = np.zeros((N, N))
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
    for _ in range(count):
        x0, y0 = r.uniform(0, N, 2)
        ang = r.uniform(0, np.pi)
        ln = r.uniform(40, 260)
        dx, dy = np.cos(ang) * ln, np.sin(ang) * ln
        px, py = xx - x0, yy - y0
        # wrap deltas to nearest periodic image
        px = (px + N / 2) % N - N / 2
        py = (py + N / 2) % N - N / 2
        t = np.clip((px * dx + py * dy) / (ln * ln), 0, 1)
        d = np.sqrt((px - t * dx) ** 2 + (py - t * dy) ** 2)
        m = np.maximum(m, np.clip(1.0 - d / width, 0, 1))
    return m


# ----------------------------------------------------------------- PainWorn
def gen_paint():
    base = fbm(101, (140, 50, 16, 5), (1.0, 0.45, 0.22, 0.10))
    runs = np.clip((fbm(151, (90, 30, 8), (1.0, 0.5, 0.25)) - 0.55) * 6.0, 0, 1)   # vertical-ish drips / wear
    grain = noise(0.8, 171)
    scr = scratches(191, 90, 1.3)
    chips = np.clip((fbm(211, (14, 6, 2.5), (1.0, 0.6, 0.35)) - 0.63) * 14.0, 0, 1)  # paint chips outline
    dirt = fbm(231, (22, 9, 3), (1.0, 0.6, 0.3))
    v = 0.80 + 0.10 * (base - 0.5) - 0.14 * runs + 0.05 * (grain - 0.5) - 0.20 * chips - 0.08 * dirt * chips
    v = v + 0.26 * scr * (1 - chips)
    bc = np.stack([v * 1.00, v * 0.995, v * 0.985], -1)
    h = 0.55 - 0.45 * chips + 0.10 * (grain - 0.5) - 0.15 * scr + 0.06 * dirt
    rough = 0.40 + 0.16 * (base - 0.5) + 0.35 * chips + 0.15 * dirt * 0.4 - 0.10 * scr + 0.05 * grain
    save('T_Prop_PaintWorn', bc, h, rough, 2.4)


# ----------------------------------------------------------------- MetalGalv
def gen_metal():
    streak = gblur(np.random.default_rng(301).standard_normal((N, N)), 0.6)
    streak = gblur(streak, 0.6)
    # anisotropic streaks: blur along X strongly, along Y weakly (via spectral trick)
    f = np.fft.rfft2(np.random.default_rng(311).standard_normal((N, N)))
    fy = np.fft.fftfreq(N)[:, None]
    fx = np.fft.rfftfreq(N)[None, :]
    f *= np.exp(-2 * (np.pi ** 2) * ((fx * 90.0) ** 2 + (fy * 1.2) ** 2))
    brush = np.fft.irfft2(f, s=(N, N))
    brush = (brush - brush.min()) / (brush.max() - brush.min())
    # spangle: voronoi-ish cells via blurred thresholded noise
    sp_n = fbm(331, (26, 12, 6), (1.0, 0.55, 0.3))
    cells = np.floor(sp_n * 14.0) / 14.0
    spangle = gblur(cells, 2.0)
    patina = fbm(351, (70, 26, 9), (1.0, 0.5, 0.25))
    v = 0.78 + 0.12 * (spangle - 0.5) + 0.10 * (brush - 0.5) + 0.08 * (patina - 0.5)
    bc = np.stack([v, v * 1.005, v * 1.02], -1)
    h = 0.5 + 0.18 * (brush - 0.5) + 0.30 * (spangle - 0.5) + 0.08 * (patina - 0.5)
    rough = 0.36 + 0.14 * (patina - 0.5) + 0.12 * (spangle - 0.5) - 0.06 * (brush - 0.5)
    save('T_Prop_MetalGalv', bc, h, rough, 1.8)


# ----------------------------------------------------------------- RustWorn
def gen_rust():
    big = fbm(401, (110, 42, 15, 5), (1.0, 0.55, 0.3, 0.15))
    fine = fbm(431, (8, 3, 1.2), (1.0, 0.6, 0.4))
    pits = np.clip((fbm(451, (5, 2.2), (1.0, 0.6)) - 0.60) * 16.0, 0, 1)
    c1 = np.array([0.34, 0.16, 0.07])   # dark oxide
    c2 = np.array([0.62, 0.31, 0.12])   # orange rust
    c3 = np.array([0.46, 0.40, 0.34])   # bare metal showing through
    t = np.clip((big - 0.35) * 2.2, 0, 1)[..., None]
    col = c1 * (1 - t) + c2 * t
    m = np.clip((fbm(471, (60, 20, 7), (1.0, 0.5, 0.25)) - 0.60) * 5.0, 0, 1)[..., None]
    col = col * (1 - m) + c3 * m
    col = col * (0.72 + 0.42 * fine[..., None]) - 0.18 * pits[..., None]
    h = 0.55 + 0.25 * (big - 0.5) + 0.20 * (fine - 0.5) - 0.45 * pits
    rough = 0.72 + 0.16 * (fine - 0.5) + 0.10 * pits - 0.15 * m[..., 0]
    save('T_Prop_RustWorn', col, h, rough, 3.0)


# ----------------------------------------------------------------- Rubber
def gen_rubber():
    g1 = noise(1.1, 501)
    g2 = noise(3.0, 511)
    g3 = fbm(521, (40, 14, 5), (1.0, 0.5, 0.25))
    v = 0.76 + 0.12 * (g1 - 0.5) + 0.10 * (g2 - 0.5) + 0.08 * (g3 - 0.5)
    wear = np.clip((fbm(541, (30, 10, 4), (1.0, 0.5, 0.3)) - 0.6) * 4.0, 0, 1)
    v = v + 0.10 * wear
    bc = np.stack([v, v, v], -1)
    h = 0.5 + 0.32 * (g1 - 0.5) + 0.22 * (g2 - 0.5) + 0.18 * (g3 - 0.5)
    rough = 0.84 + 0.10 * (g2 - 0.5) - 0.14 * wear
    save('T_Prop_Rubber', bc, h, rough, 3.2)


# ----------------------------------------------------------------- Concrete
def gen_concrete():
    big = fbm(601, (150, 55, 20), (1.0, 0.5, 0.25))
    med = fbm(621, (14, 6, 2.5), (1.0, 0.6, 0.3))
    pores = np.clip((fbm(641, (3.2, 1.6), (1.0, 0.6)) - 0.66) * 20.0, 0, 1)
    agg = np.clip((fbm(661, (9, 4), (1.0, 0.5)) - 0.70) * 12.0, 0, 1)
    v = 0.74 + 0.14 * (big - 0.5) + 0.08 * (med - 0.5) - 0.24 * pores + 0.10 * agg
    bc = np.stack([v * 1.0, v * 0.985, v * 0.96], -1)
    h = 0.55 + 0.20 * (med - 0.5) - 0.50 * pores + 0.25 * agg + 0.08 * (big - 0.5)
    rough = 0.86 + 0.10 * (med - 0.5) + 0.08 * pores
    save('T_Prop_Concrete', bc, h, rough, 3.4)


# ----------------------------------------------------------------- Fabric
def gen_fabric():
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
    P = 16.0                                   # thread pitch in px (64 threads per tile)
    wob = (fbm(701, (60, 24), (1.0, 0.5)) - 0.5) * 5.0
    u = (xx + wob) * (2 * np.pi / P)
    w = (yy + (fbm(721, (60, 24), (1.0, 0.5)) - 0.5) * 5.0) * (2 * np.pi / P)
    warp = np.abs(np.sin(u)) ** 0.7           # vertical threads
    weft = np.abs(np.sin(w)) ** 0.7           # horizontal threads
    over = ((np.floor((xx + wob) / P) + np.floor((yy + wob) / P)) % 2).astype(np.float32)
    weave = np.maximum(warp * over, weft * (1 - over)) + 0.35 * np.minimum(warp, weft)
    fuzz = noise(0.8, 741)
    stain = fbm(761, (80, 30, 12), (1.0, 0.5, 0.25))
    v = 0.66 + 0.26 * weave + 0.08 * (fuzz - 0.5) + 0.10 * (stain - 0.5)
    bc = np.stack([v, v * 0.99, v * 0.97], -1)
    h = 0.35 + 0.50 * weave + 0.10 * (fuzz - 0.5) + 0.08 * (stain - 0.5)
    rough = 0.90 - 0.08 * weave + 0.06 * (stain - 0.5)
    save('T_Prop_Fabric', bc, h, rough, 3.0)


# ----------------------------------------------------------------- LightLens
def gen_lens():
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
    ang = np.arctan2(yy - N / 2, xx - N / 2) / (2 * np.pi)
    rad = np.sqrt((xx - N / 2) ** 2 + (yy - N / 2) ** 2) / (N / 2)
    ribs = 0.5 + 0.5 * np.sin((ang * 36.0 + rad * 14.0) * 2 * np.pi)
    ribs = ribs ** 0.8
    v = 0.78 + 0.18 * (ribs - 0.5) + 0.06 * (noise(2.0, 801) - 0.5)
    bc = np.stack([v, v, v], -1)
    h = ribs * 0.9 + 0.1 * noise(4.0, 811)
    rough = 0.16 + 0.12 * (1 - ribs)
    save('T_Prop_LightLens', bc, h, rough, 2.6)


if __name__ == '__main__':
    gen_paint(); gen_metal(); gen_rust(); gen_rubber(); gen_concrete(); gen_fabric(); gen_lens()
    print('DONE ->', OUT)