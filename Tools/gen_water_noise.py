r"""P98: generate tileable desert water noise/normal textures for M_OasisWater / M_Sea.

Outputs (RGBA PNG, 512x512, tileable):
  .tmp/p98_tex/T_WaterNoise.png    R=algae scum mats, G=duckweed clumps, B=foam/streak breakup, A=macro variation
  .tmp/p98_tex/T_WaterNoise_N.png  tangent-space normal map (DX) from puffy mats + fine capillary ripples

Run with Blender's bundled Python (has numpy):
  D:\Blender\5.2\python\bin\python.exe Tools\gen_water_noise.py
"""
import os
import struct
import zlib

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, '.tmp', 'p98_tex')
N = 512


def write_png(path, arr):
    """arr: HxWx4 uint8"""
    h, w, c = arr.shape
    raw = b''.join(b'\x00' + arr[y].tobytes() for y in range(h))

    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)

    png = b'\x89PNG\r\n\x1a\n'
    png += chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(raw, 9))
    png += chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(png)


def band_noise(seed, freq, bw=0.45, sx=1.0, sy=1.0):
    """Tileable band-limited Gaussian noise via FFT; sx/sy >1 stretch features along that axis."""
    rng = np.random.default_rng(seed)
    white = rng.standard_normal((N, N))
    F = np.fft.fft2(white)
    fy = np.fft.fftfreq(N) * N
    fx = np.fft.fftfreq(N) * N
    FX, FY = np.meshgrid(fx, fy)
    r = np.sqrt((FX * sx) ** 2 + (FY * sy) ** 2)
    filt = np.exp(-((r - freq) / max(freq * bw, 0.5)) ** 2)
    out = np.real(np.fft.ifft2(F * filt))
    lo, hi = np.percentile(out, [0.5, 99.5])
    return np.clip((out - lo) / (hi - lo + 1e-9), 0.0, 1.0)


def fbm(seed, f0, octs=4, gain=0.55, sx=1.0, sy=1.0):
    out = np.zeros((N, N))
    amp = 1.0
    tot = 0.0
    for i in range(octs):
        out += amp * band_noise(seed + i * 131, f0 * (2 ** i), 0.55, sx, sy)
        tot += amp
        amp *= gain
    out /= tot
    lo, hi = np.percentile(out, [1, 99])
    return np.clip((out - lo) / (hi - lo + 1e-9), 0.0, 1.0)


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def main():
    os.makedirs(OUT, exist_ok=True)

    # R: algae scum mats (large clumpy sheets with holes)
    sc_low = fbm(101, 4.0, 4, 0.55)
    sc_mid = fbm(211, 11.0, 3, 0.55)
    sc_warp = fbm(307, 2.5, 2, 0.5)
    scum = smoothstep(0.46, 0.78, sc_low * 0.62 + sc_mid * 0.38 + 0.10 * (sc_warp - 0.5))
    scum *= smoothstep(0.06, 0.34, sc_mid * 0.6 + sc_warp * 0.4)
    # G: duckweed / tiny floating clumps (speckle clusters)
    dv_fine = band_noise(401, 42.0, 0.65)
    dv_fine2 = band_noise(457, 24.0, 0.55)
    dv_clump = fbm(503, 6.5, 3, 0.55)
    duck = smoothstep(0.55, 0.72, dv_fine * 0.58 + dv_fine2 * 0.42) * smoothstep(0.34, 0.64, dv_clump)
    # B: breaking foam / streak breakup (anisotropic along x)
    foam = fbm(601, 5.5, 4, 0.58, sx=0.55, sy=1.9)
    foam = np.clip(foam * 0.82 + 0.18 * band_noise(661, 22.0, 0.6, sx=0.6, sy=1.6), 0, 1)
    # A: macro variation
    macro = fbm(701, 3.0, 3, 0.55)

    rgba = np.zeros((N, N, 4), dtype=np.uint8)
    for c, ch in enumerate((scum, duck, foam, macro)):
        rgba[:, :, c] = np.clip(ch * 255.0 + 0.5, 0, 255).astype(np.uint8)
    write_png(os.path.join(OUT, 'T_WaterNoise.png'), rgba)

    # Normal map: puffy scum cover + capillary ripples, tileable derivatives
    puff = fbm(811, 9.0, 4, 0.6)
    puff2 = fbm(907, 17.0, 3, 0.55)
    rip_a = band_noise(953, 26.0, 0.5, sx=0.75, sy=1.35)
    rip_b = band_noise(997, 34.0, 0.5, sx=1.45, sy=0.65)
    height = 0.42 * puff + 0.18 * puff2 + 0.20 * rip_a + 0.20 * rip_b
    # periodic central differences
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * N
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * N
    strength = 0.0105
    nx = -dx * strength
    ny = -dy * strength
    nz = np.ones_like(nx)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / ln, ny / ln, nz / ln
    nrm = np.zeros((N, N, 4), dtype=np.uint8)
    nrm[:, :, 0] = np.clip((nx * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)
    nrm[:, :, 1] = np.clip((-ny * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)  # DX-style green
    nrm[:, :, 2] = np.clip((nz * 128.0 + 127.5), 0, 255).astype(np.uint8)
    nrm[:, :, 3] = 255
    write_png(os.path.join(OUT, 'T_WaterNoise_N.png'), nrm)

    for nm, arr in (('scum', scum), ('duck', duck), ('foam', foam)):
        print('%-8s mean=%.3f p50=%.3f p90=%.3f' % (nm, arr.mean(), np.median(arr), np.percentile(arr, 90)))
    print('WROTE', OUT)


if __name__ == '__main__':
    main()
