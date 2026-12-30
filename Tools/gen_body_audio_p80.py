# -*- coding: utf-8 -*-
"""P80: synthesize two seamless vehicle-body impact loops (48 kHz stereo 16-bit WAV):
  SFX_BodySand — wind-driven sand/grit blasting the paint & glass (hiss + granular ticks + low buffeting)
  SFX_BodyRain — raindrops pattering on roof / hood / glass (dense tick texture + soft body patter)
All noise shaping is done in the frequency domain over the exact loop length, and all bursts are added
circularly, so the files loop with zero seam without any runtime fade.
"""
import os
import wave
import numpy as np

SR = 48000
T = 4.0
N = int(SR * T)
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'RawAssets', 'Audio')
rng = np.random.default_rng(20261230)


def periodic_noise(n):
    """white noise whose FFT bins are circular by construction (exact N-periodic)."""
    return rng.standard_normal(n)


def fft_band(x, lo, hi, tilt_db_oct=0.0, order=2.0):
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1.0 / SR)
    f[0] = 1e-3
    g = np.ones_like(f)
    # gentle band shape: order-th Butterworth-like high-pass and low-pass magnitudes
    if lo > 0:
        g *= 1.0 / np.sqrt(1.0 + (lo / f) ** (2.0 * order))
    if hi > 0:
        g *= 1.0 / np.sqrt(1.0 + (f / hi) ** (2.0 * order))
    if tilt_db_oct != 0.0:
        g *= (f / 1000.0) ** (tilt_db_oct / 6.0206)
    return np.fft.irfft(X * g, len(x))


def norm_profile(x, target_rms, peak=0.92):
    x = x - x.mean()
    r = np.sqrt(np.mean(x * x)) + 1e-9
    x *= target_rms / r
    p = np.max(np.abs(x))
    if p > peak:
        x *= peak / p
    return x


def write_wav(name, stereo):
    stereo = np.clip(stereo, -1.0, 1.0)
    data = (stereo * 32767.0).astype(np.int16)
    path = os.path.join(OUT, name + '.wav')
    with wave.open(path, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data.reshape(-1).tobytes())
    print('WROTE %s %.2fs rms=%.3f peak=%.3f' % (name, N / SR, np.sqrt(np.mean(stereo ** 2)), np.max(np.abs(stereo))))


def circular_add(dst, idx, vals):
    np.add.at(dst, idx % len(dst), vals)


def make_sand():
    chans = []
    for c in range(2):
        # broadband wind-driven sand hiss: bright band ~ 900..6500 Hz
        hiss = fft_band(periodic_noise(N), 900.0, 6500.0, tilt_db_oct=-2.0, order=2.0)
        # granular sand grains hitting the body: circular Poisson impulses, band-passed into crisp tick band
        imp = np.zeros(N)
        rate = 520.0  # hits per second
        count = rng.poisson(rate * T)
        idx = rng.integers(0, N, count)
        vals = rng.standard_normal(count) * rng.uniform(0.3, 1.0, count)
        circular_add(imp, idx, vals)
        grit = fft_band(imp, 1800.0, 9000.0, tilt_db_oct=2.0, order=1.5)
        # low buffeting pressure on panels (60..220 Hz)
        buff = fft_band(periodic_noise(N), 55.0, 230.0, tilt_db_oct=-3.0, order=2.0)
        t = np.arange(N) / SR
        # periodic gust modulation (integer cycles over T -> seamless)
        gust = 0.78 + 0.22 * np.sin(2 * np.pi * (2 * t / T) + (0.7 if c else 0.0)) \
               + 0.10 * np.sin(2 * np.pi * (5 * t / T) + 1.3)
        grain_env = 0.55 + 0.45 * np.sin(2 * np.pi * (3 * t / T) + (1.1 if c else 0.2)) ** 2
        mix = hiss * 0.66 * gust + grit * 0.30 * grain_env + buff * 0.75 * (0.8 + 0.2 * gust)
        chans.append(norm_profile(mix, target_rms=0.20))
    st = np.stack(chans, axis=1)
    st = norm_profile(st.reshape(-1), target_rms=0.20, peak=0.90).reshape(N, 2)
    write_wav('SFX_BodySand', st)


def make_rain():
    chans = []
    for c in range(2):
        # dense rain sheet: broad mid/high noise 600..8000 Hz, soft top roll-off
        sheet = fft_band(periodic_noise(N), 650.0, 7500.0, tilt_db_oct=-1.5, order=1.6)
        # individual drops on roof/hood/glass: decaying micro-impulses at 1.3..5.5 kHz
        drops = np.zeros(N)
        count = rng.poisson(190.0 * T)  # ~190 visible droplets per second per channel
        idx = rng.integers(0, N, count)
        amp = rng.uniform(0.15, 1.0, count) ** 1.6
        # each drop is a short 3-8 ms decaying sinusoid, frequencies 1.3..5.5 kHz
        for k in range(count):
            i0 = idx[k]
            f = rng.uniform(1300.0, 5500.0)
            dur = int(rng.uniform(0.003, 0.009) * SR)
            tt = np.arange(dur) / SR
            env = np.exp(-tt * rng.uniform(280.0, 620.0))
            seg = np.sin(2 * np.pi * f * tt + rng.uniform(0, 2 * np.pi)) * env * amp[k]
            circular_add(drops, i0 + np.arange(dur), seg * 0.45)
        # low patter thump on roof/body (140..520 Hz)
        patter = np.zeros(N)
        pcount = rng.poisson(70.0 * T)
        pidx = rng.integers(0, N, pcount)
        for k in range(pcount):
            i0 = pidx[k]
            f = rng.uniform(140.0, 420.0)
            dur = int(rng.uniform(0.012, 0.028) * SR)
            tt = np.arange(dur) / SR
            env = np.exp(-tt * rng.uniform(110.0, 220.0))
            seg = np.sin(2 * np.pi * f * tt + rng.uniform(0, 2 * np.pi)) * env * rng.uniform(0.25, 0.75)
            circular_add(patter, i0 + np.arange(dur), seg * 0.5)
        t = np.arange(N) / SR
        shower = 0.85 + 0.15 * np.sin(2 * np.pi * (2 * t / T) + (0.5 if c else 0.0))
        mix = sheet * 0.40 * shower + drops * 0.75 + patter * 0.55
        chans.append(norm_profile(mix, target_rms=0.19))
    st = np.stack(chans, axis=1)
    st = norm_profile(st.reshape(-1), target_rms=0.19, peak=0.90).reshape(N, 2)
    write_wav('SFX_BodyRain', st)


def main():
    os.makedirs(OUT, exist_ok=True)
    make_sand()
    make_rain()


if __name__ == '__main__':
    main()