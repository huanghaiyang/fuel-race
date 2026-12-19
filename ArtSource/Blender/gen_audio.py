"""FUEL: AFTERBURN - procedural sound effects (numpy + wave).
Run:  blender\5.2\python\bin\python.exe gen_audio.py
Outputs: RawAssets/Audio/SFX_*.wav (44.1 kHz, 16-bit mono)
"""
import os, wave
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'RawAssets', 'Audio')
os.makedirs(OUT, exist_ok=True)
SR = 44100


def write_wav(name, x, peak=0.85):
    x = np.asarray(x, dtype=np.float64)
    m = np.max(np.abs(x)) + 1e-9
    x = x / m * peak
    pcm = np.clip(x * 32767.0, -32768, 32767).astype('<i2')
    path = os.path.join(OUT, name)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())
    print('[sfx] wrote', name, round(len(x) / SR, 2), 's', os.path.getsize(path) // 1024, 'KB')


def t_axis(dur):
    return np.arange(int(SR * dur)) / SR


def periodic_noise(dur, band_lo, band_hi, seed, tilt=0.0):
    """Seamless looping band-limited noise of exactly dur seconds."""
    n = int(SR * dur)
    rng = np.random.default_rng(seed)
    F = np.fft.rfft(rng.standard_normal(n))
    f = np.fft.rfftfreq(n, 1.0 / SR)
    amp = np.ones_like(f)
    amp[f < band_lo] = 0.0
    amp[f > band_hi] = 0.0
    if tilt != 0.0:
        with np.errstate(divide='ignore'):
            amp *= np.power(np.maximum(f, 20.0) / 1000.0, tilt)
        amp[f < band_lo] = 0.0
    y = np.fft.irfft(F * amp, n)
    return y / (y.std() + 1e-9)


# ---------------------------------------------------------------- loops
def sfx_engine():
    dur = 2.0
    t = t_axis(dur)
    loop_f = 0.5  # every component is an integer multiple of 0.5 Hz -> seamless in 2.0 s
    y = np.zeros_like(t)
    # V8 firing order: strong 55 Hz half-order lope + 110 Hz fundamental + harmonics
    for base, amp, spread in ((55.0, 0.55, 0.0), (110.0, 1.0, 0.0), (220.0, 0.55, 0.0),
                              (330.0, 0.34, 0.0), (440.0, 0.30, 0.0), (660.0, 0.20, 0.0),
                              (990.0, 0.13, 0.0), (1320.0, 0.09, 0.0), (1980.0, 0.05, 0.0)):
        for det in (-1.5, 0.0, 1.5):
            fr = round((base + det) / loop_f) * loop_f
            ph = (base * 0.37 + det) % 6.28
            y += (amp / 3.0) * np.sin(2 * np.pi * fr * t + ph)
    # half-order lumpiness (uneven lope)
    y *= 1.0 + 0.30 * np.sin(2 * np.pi * 27.5 * t)
    # soft clipping -> exhaust growl
    y = np.tanh(y * 1.6)
    # combustion noise gated by cylinder pulses
    nz = periodic_noise(dur, 180, 3200, 5, tilt=-0.35)
    gate = np.maximum(0.0, np.sin(2 * np.pi * 55.0 * t)) ** 3
    y += 0.42 * nz * (0.35 + 0.65 * gate)
    # slight intake whistle
    y += 0.05 * np.sin(2 * np.pi * 1650.0 * t) * (0.6 + 0.4 * np.sin(2 * np.pi * 55.0 * t))
    write_wav('SFX_Engine.wav', y, 0.82)


def sfx_wind():
    dur = 4.0
    t = t_axis(dur)
    nz = periodic_noise(dur, 70, 2600, 17, tilt=-0.75)
    # slow periodic gusts (multiples of 0.25 Hz)
    env = 0.62 + 0.22 * np.sin(2 * np.pi * 0.25 * t) + 0.12 * np.sin(2 * np.pi * 0.75 * t + 1.1) + 0.06 * np.sin(2 * np.pi * 1.5 * t + 2.3)
    y = nz * env
    # airy hiss layer
    hi = periodic_noise(dur, 1400, 5200, 29, tilt=-0.6)
    y += 0.22 * hi * (0.55 + 0.45 * np.sin(2 * np.pi * 0.5 * t + 0.4))
    write_wav('SFX_Wind.wav', y, 0.7)


def sfx_boost():
    dur = 2.0
    t = t_axis(dur)
    nz = periodic_noise(dur, 120, 5200, 41, tilt=-0.45)
    rumble = periodic_noise(dur, 28, 160, 43, tilt=-0.2)
    tone = 0.20 * np.sin(2 * np.pi * 92.0 * t) + 0.13 * np.sin(2 * np.pi * 184.0 * t + 0.7) + 0.07 * np.sin(2 * np.pi * 367.0 * t)
    env = 0.75 + 0.15 * np.sin(2 * np.pi * 0.5 * t) + 0.10 * np.sin(2 * np.pi * 1.5 * t + 0.9)
    y = (nz * 0.75 + rumble * 0.9 + tone) * env
    y = np.tanh(y * 1.3)
    write_wav('SFX_Boost.wav', y, 0.85)


# ---------------------------------------------------------------- one-shots
def decay_env(dur, tau, attack=0.002):
    t = t_axis(dur)
    e = np.exp(-t / tau)
    a = np.clip(t / max(attack, 1e-5), 0.0, 1.0)
    return t, e * a


def sfx_thunder():
    dur = 4.2
    t = t_axis(dur)
    rng = np.random.default_rng(71)
    n = len(t)
    F = np.fft.rfft(rng.standard_normal(n))
    f = np.fft.rfftfreq(n, 1.0 / SR)
    lo = np.fft.irfft(F * np.exp(-((f - 90.0) / 110.0) ** 2), n)
    lo /= lo.std() + 1e-9
    mid = np.fft.irfft(F * np.exp(-((f - 480.0) / 500.0) ** 2), n)
    mid /= mid.std() + 1e-9
    hi = np.fft.irfft(F * (f > 2200.0) * np.exp(-f / 7000.0), n)
    hi /= hi.std() + 1e-9
    # crack: broadband burst that dies in ~0.25 s
    crack = (hi * 0.9 + mid * 0.6) * np.exp(-t / 0.16) * (1 - np.exp(-t / 0.003))
    # rolling rumble: several decaying bursts
    roll = np.zeros(n)
    for i, (t0, amp, tau) in enumerate(((0.02, 1.0, 0.55), (0.33, 0.62, 0.7), (0.85, 0.55, 0.9), (1.45, 0.4, 1.0), (2.2, 0.3, 1.2))):
        dt = t - t0
        w = np.where(dt > 0, (1 - np.exp(-np.maximum(dt, 0) / 0.04)) * np.exp(-np.maximum(dt, 0) / tau), 0.0)
        wob = 0.75 + 0.25 * np.sin(2 * np.pi * (3.1 + i * 1.3) * t + i)
        roll += amp * w * wob
    y = 0.9 * crack + roll * (lo * 1.0 + mid * 0.33 + hi * 0.06)
    y += 0.25 * lo * np.exp(-t / 0.6)
    # fade the tail out completely to avoid clicks
    y *= np.clip((dur - t) / 0.25, 0.0, 1.0)
    write_wav('SFX_Thunder.wav', y, 0.95)


def sfx_ui_move():
    dur = 0.09
    t, e = decay_env(dur, 0.028)
    y = (np.sin(2 * np.pi * 1320.0 * t) + 0.35 * np.sin(2 * np.pi * 2640.0 * t)) * e
    write_wav('SFX_UIMove.wav', y, 0.45)


def sfx_ui_confirm():
    dur = 0.30
    t = t_axis(dur)
    y = np.zeros_like(t)
    for t0, f0, f1 in ((0.0, 660.0, 990.0), (0.075, 880.0, 1320.0)):
        dt = np.maximum(t - t0, 0.0)
        w = np.where(t >= t0, (1 - np.exp(-dt / 0.004)) * np.exp(-dt / 0.075), 0.0)
        fr = f0 + (f1 - f0) * np.clip(dt / 0.06, 0, 1)
        ph = 2 * np.pi * np.cumsum(fr) / SR
        y += (np.sin(ph) + 0.3 * np.sin(2 * ph) + 0.15 * np.sin(3 * ph)) * w
    write_wav('SFX_UIConfirm.wav', y, 0.6)


def sfx_ui_back():
    dur = 0.22
    t = t_axis(dur)
    fr = 620.0 - 300.0 * np.clip(t / 0.14, 0, 1) ** 0.8
    ph = 2 * np.pi * np.cumsum(fr) / SR
    e = (1 - np.exp(-t / 0.004)) * np.exp(-t / 0.065)
    y = (np.sin(ph) + 0.25 * np.sin(2 * ph)) * e
    write_wav('SFX_UIBack.wav', y, 0.5)


def sfx_ui_bump():
    dur = 0.22
    t, e = decay_env(dur, 0.055, 0.0015)
    rng = np.random.default_rng(97)
    nz = rng.standard_normal(len(t))
    # cheap low-pass
    k = np.exp(-np.arange(400) / 30.0); k /= k.sum()
    nz = np.convolve(nz, k, mode='same')
    nz /= np.max(np.abs(nz)) + 1e-9
    fr = 150.0 * np.exp(-t * 6.0) + 55.0
    ph = 2 * np.pi * np.cumsum(fr) / SR
    y = np.sin(ph) * e + 0.35 * nz * np.exp(-t / 0.018)
    write_wav('SFX_UIBump.wav', y, 0.75)


def bell(freq, dur, tau, bright=1.0):
    t = t_axis(dur)
    e = (1 - np.exp(-t / 0.002)) * np.exp(-t / tau)
    y = np.sin(2 * np.pi * freq * t)
    y += 0.42 * bright * np.sin(2 * np.pi * freq * 2.0 * t) * np.exp(-t / (tau * 0.55))
    y += 0.20 * bright * np.sin(2 * np.pi * freq * 3.01 * t) * np.exp(-t / (tau * 0.35))
    y += 0.10 * bright * np.sin(2 * np.pi * freq * 4.2 * t) * np.exp(-t / (tau * 0.22))
    return y * e


def sfx_checkpoint():
    dur = 0.62
    y = np.zeros(int(SR * dur))
    for t0, f, a in ((0.0, 1174.66, 0.9), (0.11, 1567.98, 1.0), (0.22, 2349.32, 0.55)):
        b = bell(f, dur, 0.16, 0.9) * a
        i0 = int(SR * t0)
        n = min(len(b), len(y) - i0)
        y[i0:i0 + n] += b[:n]
    write_wav('SFX_Checkpoint.wav', y, 0.7)


def sfx_finish():
    dur = 1.7
    y = np.zeros(int(SR * dur))
    notes = ((0.0, 523.25, 0.8), (0.09, 659.25, 0.85), (0.18, 783.99, 0.9), (0.27, 1046.5, 1.0),
             (0.42, 1318.5, 0.75), (0.42, 783.99, 0.5), (0.42, 1046.5, 0.6))
    for t0, f, a in notes:
        b = bell(f, dur, 0.42, 1.0) * a
        i0 = int(SR * t0)
        n = min(len(b), len(y) - i0)
        y[i0:i0 + n] += b[:n]
    # shimmer tail
    t = t_axis(dur)
    y += 0.05 * np.sin(2 * np.pi * 2093.0 * t) * np.exp(-t / 0.6) * (0.6 + 0.4 * np.sin(2 * np.pi * 9.0 * t))
    y *= np.clip((dur - t) / 0.2, 0.0, 1.0)
    write_wav('SFX_Finish.wav', y, 0.8)


if __name__ == '__main__':
    sfx_engine(); sfx_wind(); sfx_boost()
    sfx_thunder(); sfx_ui_move(); sfx_ui_confirm(); sfx_ui_back(); sfx_ui_bump()
    sfx_checkpoint(); sfx_finish()
    print('[sfx] done')