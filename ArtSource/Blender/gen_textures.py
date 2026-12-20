"""FUEL: AFTERBURN - procedural tiling detail textures (numpy + zlib PNG writer).
Run:  blender\5.2\python\bin\python.exe gen_textures.py
Outputs: RawAssets/Textures/T_TerrainDetail.png (4096^2), T_TrackDetail.png (4096^2), T_Noise.png (1024^2)
(v6 2026-12-20: 4K detail textures; frequency bands scaled with resolution so micro-detail is real, not upscaled)
"""
import os, struct, zlib
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures')
os.makedirs(OUT, exist_ok=True)


def write_png(path, rgb):
    """rgb: HxWx3 float [0,1]."""
    a = np.clip(rgb * 255.0 + 0.5, 0, 255).astype(np.uint8)
    h, w, _ = a.shape
    raw = b''.join(b'\x00' + a[y].tobytes() for y in range(h))

    def chunk(tag, data):
        c = struct.pack('>I', len(data)) + tag + data
        return c + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)

    png = b'\x89PNG\r\n\x1a\n'
    png += chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(raw, 6))
    png += chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(png)
    print('[tex] wrote', path, a.shape, os.path.getsize(path) // 1024, 'KB')


def fft_noise(n, beta, seed, aniso=(1.0, 1.0), fmin=1.0, fmax=1e9):
    """Tileable spectral noise. aniso scales frequency axes (x, y) for stretching."""
    rng = np.random.default_rng(seed)
    w = rng.standard_normal((n, n))
    F = np.fft.fft2(w)
    fy = np.fft.fftfreq(n)[:, None] * n * aniso[1]
    fx = np.fft.fftfreq(n)[None, :] * n * aniso[0]
    f = np.sqrt(fx * fx + fy * fy)
    f[0, 0] = 1.0
    amp = 1.0 / np.power(f, beta)
    amp[f < fmin] = 0.0
    amp[f > fmax] = 0.0
    out = np.real(np.fft.ifft2(F * amp))
    out -= out.mean()
    out /= (out.std() + 1e-9)
    return out


def norm01(x, lo=-2.5, hi=2.5):
    return np.clip((x - lo) / (hi - lo), 0.0, 1.0)


def make_terrain():
    n = 4096
    R = n / 1024.0
    big = fft_noise(n, 2.1, 11, fmin=1, fmax=24 * R)
    mid = fft_noise(n, 1.7, 23, fmin=6 * R, fmax=120 * R)
    fine = fft_noise(n, 1.1, 37, fmin=40 * R, fmax=400 * R)
    grit = fft_noise(n, 0.2, 51, fmin=120 * R, fmax=2040)
    v = 0.50 + 0.16 * big + 0.10 * mid + 0.055 * fine + 0.035 * grit
    # wind ripples: slightly wavy diagonal bands, tileable (integer wave numbers)
    yy, xx = np.mgrid[0:n, 0:n] / float(n)
    warp = 0.018 * fft_noise(n, 2.2, 77, fmin=1, fmax=8 * R)
    phase = 2 * np.pi * (xx * 26 + yy * 9) + warp * 2 * np.pi * 2.0
    rip = 0.5 + 0.5 * np.sin(phase)
    rip = rip * rip
    v += (rip - 0.5) * 0.085 * (0.6 + 0.4 * norm01(mid))
    v = np.clip(v, 0.0, 1.0)
    # subtle warm/cool hue drift so tinted vertex colors keep life
    warm = fft_noise(n, 2.0, 91, fmin=1, fmax=16 * R) * 0.035
    r = np.clip(v * 1.02 + warm, 0, 1)
    g = np.clip(v * 1.00, 0, 1)
    b = np.clip(v * 0.96 - warm, 0, 1)
    write_png(os.path.join(OUT, 'T_TerrainDetail.png'), np.dstack([r, g, b]))


def make_track():
    n = 4096
    R = n / 1024.0
    # Track ribbon UV: U = along the road, V (image Y) = across the road.
    # Tarmac/gravel base with aggregate speckle.
    base = fft_noise(n, 1.9, 101, aniso=(1.0, 2.2), fmin=1, fmax=40 * R)   # stretched along U
    agg = fft_noise(n, 0.35, 113, fmin=60 * R, fmax=500 * R)
    agg2 = fft_noise(n, 0.9, 127, fmin=20 * R, fmax=180 * R)
    v = 0.72 + 0.075 * base + 0.085 * agg2 + 0.06 * agg
    yy, xx = np.mgrid[0:n, 0:n] / float(n)       # xx: along road, yy: across
    # two compacted tyre lines across the road width
    for c in (0.315, 0.685):
        d = (yy - c) / 0.062
        v -= 0.135 * np.exp(-d * d)
        v += 0.035 * np.exp(-((yy - c - 0.075) / 0.03) ** 2)
        v += 0.035 * np.exp(-((yy - c + 0.075) / 0.03) ** 2)
    # centre strip slightly lighter (blown dust), edges ragged dirt
    v += 0.06 * np.exp(-((yy - 0.5) / 0.05) ** 2)
    edge = np.exp(-((np.minimum(yy, 1.0 - yy)) / 0.055) ** 2)
    ragged = 0.5 + 0.5 * fft_noise(n, 1.8, 131, aniso=(1.0, 0.35), fmin=1, fmax=60 * R)
    v = v * (1.0 - 0.22 * edge * ragged) + 0.03 * edge * ragged
    # cracks: sparse dark thin ridges from ridge-noise
    cr = np.abs(fft_noise(n, 2.0, 149, fmin=2 * R, fmax=90 * R))
    crack = np.exp(-(cr / 0.05) ** 2)
    v -= 0.16 * crack
    # faint repairs / patch bands
    patch = 0.5 + 0.5 * fft_noise(n, 2.4, 157, aniso=(0.3, 1.0), fmin=1, fmax=20 * R)
    v += 0.05 * (patch - 0.5)
    v = np.clip(v, 0.0, 1.0)
    r = np.clip(v * 1.01, 0, 1)
    g = np.clip(v * 0.995, 0, 1)
    b = np.clip(v * 0.975, 0, 1)
    write_png(os.path.join(OUT, 'T_TrackDetail.png'), np.dstack([r, g, b]))


def make_noise():
    n = 1024
    r = norm01(fft_noise(n, 1.6, 201, fmin=1, fmax=320))
    g = norm01(fft_noise(n, 1.3, 211, fmin=1, fmax=440))
    b = norm01(fft_noise(n, 1.0, 223, fmin=1, fmax=500))
    write_png(os.path.join(OUT, 'T_Noise.png'), np.dstack([r, g, b]))


if __name__ == '__main__':
    make_terrain()
    make_track()
    make_noise()
    print('[tex] done')