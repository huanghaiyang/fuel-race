# -*- coding: utf-8 -*-
"""
P62 音频资产构建脚本（ArtSource/Audio/build_audio_p62.py）
============================================================================
职责：把「工具生成（text_to_audio_plus）的真实录音风格 WAV + OpenGameArt CC0 录音循环」
      后处理为游戏内统一的 48 kHz / 16-bit WAV，并用 numpy 合成全部现代赛车风 UI / 赛事提示音，
      输出到 RawAssets/Audio/（旧 10 个 SFX_* 名称全部被新素材覆盖，旧文件不删除）。

处理流程：
  1. load_any()：读 16-bit PCM WAV，多声道取均值或保留立体声，44100→48000 重采样（resample_poly）；
  2. trim_silence()：按 RMS 包络阈值裁掉首尾静音/长渐隐（环境声生成素材首尾各带 ~0.5s 淡入淡出）；
  3. make_loop()：尾部与头部等功率交叉淡化（默认 0.6s，环境声 1.5s），得到无缝循环；
  4. finish()：去直流、归一化（循环按 RMS，一次性按峰值）、软限幅、3ms 起止淡入淡出，写 48k/16-bit PCM；
  5. 合成段（synth_*）：纯 sine/谐波 + 指数包络 + 带通噪声 + 短混响，做出 Forza 风干净利落的
     UI 点击/确认/返回/滑杆、倒计时蜂鸣/GO、检查点双音、完赛号角、逆行警报、奖励/新纪录/拾取提示音。

用法（项目根执行）：
  & D:\\ProgramData\\anaconda3\\python.exe ArtSource\\Audio\\build_audio_p62.py
输入：
  .tmp\\pf\\p62\\gen\\gen_*.wav   —— text_to_audio_plus 生成（见 Docs/Audio_Credits_P62.md）
  .tmp\\pf\\p62\\dl\\loop_1_0.wav —— OpenGameArt "racing car engine sound loops" (domasx2, CC0)
输出：
  RawAssets\\Audio\\<Name>.wav
"""
import os
import wave
import glob
import numpy as np
from scipy.signal import resample_poly, butter, sosfilt

SR = 48000
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
GEN = os.path.join(ROOT, '.tmp', 'pf', 'p62', 'gen')
DL = os.path.join(ROOT, '.tmp', 'pf', 'p62', 'dl')
OUT = os.path.join(ROOT, 'RawAssets', 'Audio')


# ------------------------------------------------------------------ io
def load_wav(path):
    """Read PCM16 WAV -> (float32 [n, ch], sr)."""
    with wave.open(path, 'rb') as w:
        ch, sr, sw, n = w.getnchannels(), w.getframerate(), w.getsampwidth(), w.getnframes()
        raw = w.readframes(n)
    if sw != 2:
        raise RuntimeError('only 16-bit PCM supported: ' + path)
    x = np.frombuffer(raw, dtype='<i2').astype(np.float32) / 32768.0
    x = x.reshape(-1, ch)
    if sr != SR:
        g = np.gcd(SR, sr)
        x = resample_poly(x, SR // g, sr // g, axis=0).astype(np.float32)
    return x, SR


def save_wav(path, x, sr=SR):
    x = np.asarray(x, dtype=np.float32)
    if x.ndim == 1:
        x = x[:, None]
    x = np.clip(x, -0.999, 0.999)
    pcm = (x * 32767.0).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(x.shape[1])
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


# ------------------------------------------------------------------ dsp helpers
def mono(x):
    return x.mean(axis=1) if x.ndim == 2 else x


def rms(x):
    return float(np.sqrt(np.mean(np.square(x)) + 1e-12))


def trim_silence(x, thresh_ratio=0.12, win=0.04, pad=0.01):
    """Trim leading/trailing regions whose short-time RMS stays below thresh_ratio * median RMS."""
    m = np.abs(mono(x))
    w = max(1, int(win * SR))
    nf = len(m) // w
    if nf < 4:
        return x
    env = np.sqrt(np.mean(m[:nf * w].reshape(nf, w) ** 2, axis=1) + 1e-12)
    med = float(np.median(env))
    if med <= 1e-5:
        return x
    idx = np.where(env > thresh_ratio * med)[0]
    if len(idx) == 0:
        return x
    a = max(0, idx[0] * w - int(pad * SR))
    b = min(len(x), (idx[-1] + 1) * w + int(pad * SR))
    return x[a:b]


def make_loop(x, xf=0.6, head_trim=0.0, tail_trim=0.0):
    """Crossfade the tail into the head so the result loops seamlessly."""
    if head_trim > 0:
        x = x[int(head_trim * SR):]
    if tail_trim > 0:
        x = x[:-int(tail_trim * SR)]
    n = len(x)
    nxf = min(int(xf * SR), n // 2 - 1)
    if nxf <= 8:
        return x
    body = x[: n - nxf].copy()
    tail = x[n - nxf:]
    t = np.linspace(0.0, 1.0, nxf, dtype=np.float32)
    if body.ndim == 2:
        t = t[:, None]
    body[:nxf] = x[:nxf] * t + tail * (1.0 - t)
    return body


def finish(x, rms_target=None, peak_target=0.86, fade_in=0.003, fade_out=0.012, drive=0.0):
    """DC removal, loudness normalize, gentle soft clip, edge fades."""
    x = x - x.mean(axis=0, keepdims=True)
    if drive > 0:
        x = np.tanh(x * drive) / np.tanh(drive)
    if rms_target is not None:
        # loudness normalize, then tanh soft-limit peaks (keeps RMS roughly, avoids crest-factor pumping)
        x = x * (rms_target / max(rms(x), 1e-6))
        cap = peak_target * 0.93
        if float(np.max(np.abs(x))) > cap:
            x = cap * np.tanh(x / cap)
            x = x * (rms_target / max(rms(x), 1e-6))
            pk = float(np.max(np.abs(x)))
            if pk > 0.985:
                x = x * (0.985 / pk)
    else:
        pk = float(np.max(np.abs(x)))
        if pk > 1e-6:
            x = x * (peak_target / pk)
    ni, no = int(fade_in * SR), int(fade_out * SR)
    if ni > 1:
        x[:ni] *= np.linspace(0.0, 1.0, ni, dtype=np.float32)[:, None] if x.ndim == 2 else np.linspace(0.0, 1.0, ni, dtype=np.float32)
    if no > 1:
        x[-no:] *= np.linspace(1.0, 0.0, no, dtype=np.float32)[:, None] if x.ndim == 2 else np.linspace(1.0, 0.0, no, dtype=np.float32)
    return x.astype(np.float32)


def tail_fade(x, dur=0.06):
    n = min(len(x), int(dur * SR))
    ramp = np.linspace(1.0, 0.0, n, dtype=np.float32)
    if x.ndim == 2:
        x[-n:] *= ramp[:, None]
    else:
        x[-n:] *= ramp
    return x


def resample_playback(x, pitch):
    """Pitch-shift a one-shot by simple resampling (pitch>1 = higher & shorter)."""
    n = int(len(x) / pitch)
    xi = np.linspace(0, len(x) - 1, max(2, n))
    if x.ndim == 2:
        return np.stack([np.interp(xi, np.arange(len(x)), x[:, c]) for c in range(x.shape[1])], axis=1).astype(np.float32)
    return np.interp(xi, np.arange(len(x)), x).astype(np.float32)


# ------------------------------------------------------------------ synth primitives (UI / race)
def env_ad(n, attack, decay_tau):
    t = np.arange(n, dtype=np.float32) / SR
    e = np.exp(-t / decay_tau)
    a = max(1, int(attack * SR))
    if a > 1:
        e[:a] *= np.linspace(0.0, 1.0, a, dtype=np.float32)
    return e


def osc(freq, n, phase=0.0, kind='sine'):
    t = np.arange(n, dtype=np.float32) / SR
    ph = 2.0 * np.pi * (freq * t + phase)
    if kind == 'sine':
        return np.sin(ph)
    if kind == 'tri':
        return (2.0 / np.pi) * np.arcsin(np.sin(ph))
    if kind == 'saw':
        return 2.0 * ((freq * t + phase) % 1.0) - 1.0
    if kind == 'sq':
        return np.where(np.sin(ph) >= 0, 1.0, -1.0)
    raise ValueError(kind)


def sweep(f0, f1, n, kind='sine'):
    t = np.arange(n, dtype=np.float32) / SR
    u = np.clip(t / max(t[-1], 1e-6), 0.0, 1.0)
    freq = f0 * (f1 / f0) ** u
    ph = 2.0 * np.pi * np.cumsum(freq) / SR
    if kind == 'sine':
        return np.sin(ph)
    if kind == 'saw':
        return 2.0 * ((ph / (2.0 * np.pi)) % 1.0) - 1.0
    return np.sin(ph)


def noise(n, seed=1):
    return np.random.RandomState(seed).randn(n).astype(np.float32)


def bp(x, lo, hi, order=2):
    sos = butter(order, [lo / (SR / 2.0), hi / (SR / 2.0)], btype='band', output='sos')
    return sosfilt(sos, x).astype(np.float32)


def lp(x, hi, order=2):
    sos = butter(order, hi / (SR / 2.0), btype='low', output='sos')
    return sosfilt(sos, x).astype(np.float32)


def hp(x, lo, order=2):
    sos = butter(order, lo / (SR / 2.0), btype='high', output='sos')
    return sosfilt(sos, x).astype(np.float32)


def add_at(buf, x, t, g=1.0):
    i = int(t * SR)
    n = min(len(x), len(buf) - i)
    if n > 0:
        buf[i:i + n] += x[:n] * g


def reverb_tail(x, decay=0.25, wet=0.18, seed=3):
    """Cheap algorithmic tail: a few decaying comb-like echoes of filtered noise convolved signal."""
    n = len(x) + int(decay * 4.0 * SR)
    out = np.zeros(n, dtype=np.float32)
    out[:len(x)] += x
    rng = np.random.RandomState(seed)
    for k in range(4):
        d = int((0.017 + 0.013 * k) * SR)
        g = wet * (0.7 ** k)
        seg = np.zeros(n, dtype=np.float32)
        seg[d:d + min(len(x), n - d)] = x[:n - d]
        # exponential decay envelope on the echo
        seg *= np.exp(-np.arange(n, dtype=np.float32) / (decay * SR * (1.0 + 0.25 * k)))
        out += seg * g
    return out.astype(np.float32)


def bell(freq, dur, attack=0.004, tau=0.22, bright=0.35):
    n = int(dur * SR)
    e = env_ad(n, attack, tau)
    w = (osc(freq, n, kind='sine') + bright * osc(freq * 2.0, n, kind='sine') * np.exp(-np.arange(n, dtype=np.float32) / (tau * SR * 0.5))
         + 0.18 * bright * osc(freq * 3.01, n, kind='sine') * np.exp(-np.arange(n, dtype=np.float32) / (tau * SR * 0.35)))
    return (w * e).astype(np.float32)


# ------------------------------------------------------------------ build: generated natural sounds
def build_from_generated():
    jobs = []

    # ---- loops: engine layers (crossfade 0.8s, edges trimmed 0.3s) ----
    for name, src in [('SFX_Engine_Idle', 'gen_idle.wav'), ('SFX_Engine_Low', 'gen_low.wav'),
                      ('SFX_Engine_Mid', 'gen_mid.wav'), ('SFX_Engine_High', 'gen_high.wav')]:
        x, _ = load_wav(os.path.join(GEN, src))
        x = make_loop(x, xf=0.8, head_trim=0.3, tail_trim=0.3)
        x = finish(x, rms_target=0.18, peak_target=0.94, fade_in=0.002, fade_out=0.002)
        jobs.append((name, x))

    # legacy SFX_Engine = low layer (kept for old compatibility; new code uses 4 layers)
    x, _ = load_wav(os.path.join(GEN, 'gen_low.wav'))
    x = make_loop(x, xf=0.8, head_trim=0.3, tail_trim=0.3)
    jobs.append(('SFX_Engine', finish(x, rms_target=0.18, peak_target=0.94, fade_in=0.002, fade_out=0.002)))

    # ---- real CC0 recording loop (OpenGameArt domasx2 loop_1_0.wav) as combustion grit layer ----
    x, _ = load_wav(os.path.join(DL, 'loop_1_0.wav'))
    x = trim_silence(x, 0.05, 0.02, 0.005)
    x = make_loop(x, xf=0.08, head_trim=0.01, tail_trim=0.01)
    jobs.append(('SFX_Engine_Grit', finish(x, rms_target=0.18, peak_target=0.9, fade_in=0.002, fade_out=0.002)))

    # ---- vehicle loops ----
    for name, src, xf in [('SFX_Wind', 'gen_wind_fast.wav', 0.6), ('SFX_Boost', 'gen_boost.wav', 0.4),
                          ('SFX_Tire_Sand', 'gen_tire_sand.wav', 0.7), ('SFX_Tire_Gravel', 'gen_tire_gravel.wav', 0.7),
                          ('SFX_Tire_Road', 'gen_tire_road.wav', 0.7), ('SFX_Tire_Rock', 'gen_tire_rock.wav', 0.7),
                          ('SFX_Skid', 'gen_skid.wav', 0.45)]:
        x, _ = load_wav(os.path.join(GEN, src))
        x = trim_silence(x, 0.10, 0.04, 0.01)
        x = make_loop(x, xf=xf, head_trim=0.05, tail_trim=0.05)
        rms_t = 0.20 if name in ('SFX_Wind', 'SFX_Boost', 'SFX_Skid') else 0.17
        jobs.append((name, finish(x, rms_target=rms_t, peak_target=0.92, fade_in=0.002, fade_out=0.002)))

    # ---- weather / ambience loops (auto-trim generated fade-in/out, long crossfade 1.5s) ----
    for name, src, rms_t in [('AMB_Desert_Wind', 'gen_amb_desert.wav', 0.15), ('AMB_Sandstorm', 'gen_amb_sandstorm.wav', 0.19),
                             ('AMB_Rain', 'gen_amb_rain.wav', 0.17), ('AMB_Tornado', 'gen_amb_tornado.wav', 0.19)]:
        x, _ = load_wav(os.path.join(GEN, src))
        x = trim_silence(x, 0.35, 0.05, 0.05)
        x = make_loop(x, xf=1.5)
        jobs.append((name, finish(x, rms_target=rms_t, peak_target=0.92, fade_in=0.003, fade_out=0.003)))

    # ---- one-shots ----
    shots = [
        ('SFX_Engine_Start', 'gen_start.wav', 0.88),
        ('SFX_BoostStart', 'gen_booststart.wav', 0.86),
        ('SFX_GearShift', 'gen_gearshift.wav', 0.84),
        ('SFX_Exhaust_Pop', 'gen_exhaustpop.wav', 0.88),
        ('SFX_Gravel_Spray', 'gen_spray.wav', 0.84),
        ('SFX_Landing', 'gen_landing.wav', 0.90),
        ('SFX_Suspension', 'gen_suspension.wav', 0.84),
        ('SFX_Collision_Heavy', 'gen_collision_heavy.wav', 0.92),
        ('SFX_Collision_Light', 'gen_collision_light.wav', 0.86),
        ('SFX_Prop_Hit', 'gen_prop_hit.wav', 0.86),
        ('SFX_Crush', 'gen_crush.wav', 0.82),
        ('SFX_Thunder', 'gen_thunder_close.wav', 0.94),
        ('SFX_Thunder_Far', 'gen_thunder_far.wav', 0.90),
    ]
    for name, src, pk in shots:
        x, _ = load_wav(os.path.join(GEN, src))
        x = trim_silence(x, 0.06, 0.02, 0.01)
        x = tail_fade(x, 0.03)
        jobs.append((name, finish(x, rms_target=None, peak_target=pk, fade_in=0.003, fade_out=0.02)))
    return jobs


# ------------------------------------------------------------------ build: synthesized UI / race tones
def build_synth():
    out = []

    def P(name, x, pk=0.85, drive=1.2):
        out.append((name, finish(np.asarray(x, dtype=np.float32), rms_target=None, peak_target=pk,
                                 fade_in=0.0015, fade_out=0.010, drive=drive)))

    # -- SFX_UIMove: crisp short tick (cursor move) --
    n = int(0.075 * SR)
    x = osc(2350, n) * env_ad(n, 0.0015, 0.014) + 0.55 * osc(3520, n) * env_ad(n, 0.001, 0.008)
    x += 0.25 * hp(noise(n, 11), 4000) * env_ad(n, 0.001, 0.004)
    P('SFX_UIMove', x, 0.55)

    # -- SFX_UISlider: soft value tick (slightly lower, quieter than move) --
    n = int(0.09 * SR)
    x = osc(1500, n) * env_ad(n, 0.002, 0.018) + 0.4 * osc(750, n) * env_ad(n, 0.002, 0.02)
    P('SFX_UISlider', x, 0.5)

    # -- SFX_UIConfirm: low thump + rising chirp + airy click --
    n = int(0.34 * SR)
    x = np.zeros(n, dtype=np.float32)
    nt = int(0.10 * SR)
    add_at(x, sweep(190, 110, nt) * env_ad(nt, 0.002, 0.035), 0, 0.85)
    nc = int(0.11 * SR)
    add_at(x, sweep(980, 1760, nc) * env_ad(nc, 0.003, 0.045), 0.004, 0.70)
    add_at(x, bell(2637, 0.24, 0.002, 0.07, 0.2), 0.012, 0.30)
    add_at(x, hp(noise(int(0.03 * SR), 21), 5000) * env_ad(int(0.03 * SR), 0.0008, 0.006), 0, 0.25)
    P('SFX_UIConfirm', x, 0.82)

    # -- SFX_UIBack: soft downward chirp + low puff --
    n = int(0.26 * SR)
    x = np.zeros(n, dtype=np.float32)
    nc = int(0.13 * SR)
    add_at(x, sweep(880, 430, nc) * env_ad(nc, 0.003, 0.05), 0, 0.75)
    add_at(x, sweep(220, 150, nt) * env_ad(nt, 0.003, 0.03), 0, 0.45)
    P('SFX_UIBack', x, 0.68)

    # -- SFX_UIBump: dull blocked thud --
    n = int(0.16 * SR)
    x = sweep(150, 92, n) * env_ad(n, 0.002, 0.045) + 0.35 * lp(noise(n, 31), 900) * env_ad(n, 0.001, 0.02)
    P('SFX_UIBump', x, 0.72)

    # -- SFX_UIOpen: airy page-open whoosh --
    n = int(0.38 * SR)
    w = noise(n, 41)
    # two bandpassed layers crossfaded by time to mimic a moving band sweep
    t = np.linspace(0, 1, n, dtype=np.float32)
    a = bp(w, 450, 1400)
    b = bp(w, 1600, 5200)
    x = a * (1 - t) * 0.8 + b * t * 0.9
    x *= np.clip(np.sin(np.pi * np.clip(t * 1.05, 0, 1)), 0, 1) ** 1.4
    x += 0.35 * osc(1046, n) * env_ad(n, 0.01, 0.06)
    P('SFX_UIOpen', x, 0.60)

    # -- SFX_UIPurchase: coin/bell arpeggio + thunk --
    n = int(1.0 * SR)
    x = np.zeros(n, dtype=np.float32)
    for i, f in enumerate([1318.5, 1661.2, 2217.5, 2637.0]):
        add_at(x, bell(f, 0.65, 0.002, 0.14, 0.45), 0.035 * i, 0.55)
    nt2 = int(0.10 * SR)
    add_at(x, sweep(170, 95, nt2) * env_ad(nt2, 0.002, 0.035), 0, 0.8)
    x = reverb_tail(x, 0.22, 0.16)
    P('SFX_UIPurchase', x, 0.84)

    # -- SFX_Reward: bright 4-note bell arpeggio with tail (medal / result) --
    n = int(1.9 * SR)
    x = np.zeros(n, dtype=np.float32)
    for i, f in enumerate([587.3, 740.0, 880.0, 1174.7]):
        add_at(x, bell(f, 1.0, 0.004, 0.26, 0.4), 0.085 * i, 0.60)
    add_at(x, bell(2349.3, 0.9, 0.004, 0.22, 0.25), 0.34, 0.30)
    x = reverb_tail(x, 0.30, 0.22)
    P('SFX_Reward', x, 0.86)

    # -- SFX_NewBest: rising 3-note fanfare + shimmer --
    n = int(1.5 * SR)
    x = np.zeros(n, dtype=np.float32)
    for i, f in enumerate([784.0, 987.8, 1174.7]):
        add_at(x, bell(f, 0.8, 0.003, 0.20, 0.5), 0.10 * i, 0.62)
    add_at(x, bell(2349.3, 0.8, 0.004, 0.18, 0.2), 0.20, 0.32)
    x = reverb_tail(x, 0.26, 0.2)
    P('SFX_NewBest', x, 0.86)

    # -- SFX_Checkpoint: two-note up-chime (E5 -> B5) with an airy tick --
    n = int(0.9 * SR)
    x = np.zeros(n, dtype=np.float32)
    add_at(x, bell(659.3, 0.6, 0.002, 0.10, 0.35), 0.0, 0.62)
    add_at(x, bell(987.8, 0.75, 0.002, 0.17, 0.35), 0.075, 0.66)
    add_at(x, hp(noise(int(0.025 * SR), 51), 5000) * env_ad(int(0.025 * SR), 0.0008, 0.005), 0.0, 0.20)
    x = reverb_tail(x, 0.20, 0.16)
    P('SFX_Checkpoint', x, 0.84)

    # -- SFX_Finish: finish fanfare (C5 E5 G5 C6), sustained bells + low impact --
    n = int(2.6 * SR)
    x = np.zeros(n, dtype=np.float32)
    for i, f in enumerate([523.3, 659.3, 784.0, 1046.5]):
        add_at(x, bell(f, 1.3, 0.004, 0.34, 0.5) + 0.35 * osc(f, int(1.3 * SR), kind='saw') * 0.0, 0.12 * i, 0.56)
    add_at(x, bell(1568.0, 1.2, 0.004, 0.30, 0.3), 0.36, 0.30)
    nt3 = int(0.16 * SR)
    add_at(x, sweep(160, 70, nt3) * env_ad(nt3, 0.003, 0.06), 0, 0.6)
    x = reverb_tail(x, 0.42, 0.24)
    P('SFX_Finish', x, 0.90)

    # -- SFX_Countdown_Beep: modern race-start beep (880 Hz + 5th), 0.2s --
    n = int(0.22 * SR)
    t = np.arange(n, dtype=np.float32) / SR
    e = np.clip(t / 0.004, 0, 1) * np.clip((0.22 - t) / 0.03, 0, 1)
    x = (0.62 * osc(880, n) + 0.25 * osc(1320, n) + 0.20 * osc(2640, n) + 0.10 * osc(440, n, kind='tri')) * e
    P('SFX_Countdown_Beep', x, 0.86)

    # -- SFX_Countdown_Go: higher, longer GO chord + rising whoosh --
    n = int(0.75 * SR)
    t = np.arange(n, dtype=np.float32) / SR
    e = np.clip(t / 0.004, 0, 1) * np.clip((0.75 - t) / 0.10, 0, 1)
    x = (0.55 * osc(1320, n) + 0.40 * osc(1760, n) + 0.22 * osc(2640, n) + 0.30 * osc(660, n, kind='tri')) * e
    x += 0.25 * sweep(400, 3200, n) * np.exp(-t / 0.12) * (1 - np.exp(-t / 0.01))
    P('SFX_Countdown_Go', x, 0.92)

    # -- SFX_WrongWay: double low two-tone alarm (2 x [620->470]) --
    n = int(0.95 * SR)
    x = np.zeros(n, dtype=np.float32)
    for k in range(2):
        nb = int(0.20 * SR)
        b = lp(sweep(620, 470, nb, kind='saw'), 1500) + 0.5 * osc(310, nb, kind='sq')
        e = np.clip(np.arange(nb, dtype=np.float32) / (0.004 * SR), 0, 1) * np.clip((nb - np.arange(nb, dtype=np.float32)) / (0.02 * SR), 0, 1)
        add_at(x, b * e, 0.02 + 0.30 * k, 0.8)
    P('SFX_WrongWay', x, 0.78)

    # -- SFX_BoostPickup: short upward whoosh + blip --
    n = int(0.45 * SR)
    t = np.linspace(0, 1, n, dtype=np.float32)
    x = bp(noise(n, 61), 700, 4200) * t ** 1.5 * np.clip((1 - t) * 8, 0, 1) * 0.9
    x += 0.55 * sweep(760, 1520, n) * np.clip((1 - t) * 6, 0, 1) * np.clip(t * 20, 0, 1)
    add_at(x, bell(2280, 0.3, 0.002, 0.10, 0.3), 0.16, 0.4)
    P('SFX_BoostPickup', x, 0.78)

    # -- SFX_FuelPickup: cash-register-ish two-tone + whir (fuel cache) --
    n = int(1.1 * SR)
    x = np.zeros(n, dtype=np.float32)
    for i, f in enumerate([1046.5, 1318.5, 1568.0]):
        add_at(x, bell(f, 0.65, 0.002, 0.16, 0.45), 0.065 * i, 0.58)
    nt4 = int(0.18 * SR)
    add_at(x, sweep(240, 420, nt4, kind='tri') * env_ad(nt4, 0.005, 0.06), 0.0, 0.25)
    x = reverb_tail(x, 0.22, 0.16)
    P('SFX_FuelPickup', x, 0.84)

    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    all_jobs = build_from_generated() + build_synth()
    for name, x in all_jobs:
        path = os.path.join(OUT, name + '.wav')
        save_wav(path, x)
        m = mono(x)
        print('%-22s %5.2fs ch=%d rms=%.3f peak=%.2f' % (name, len(x) / SR, 1 if x.ndim == 1 else x.shape[1], rms(m), float(np.max(np.abs(x)))))
    print('TOTAL', len(all_jobs), 'wav ->', OUT)


if __name__ == '__main__':
    main()