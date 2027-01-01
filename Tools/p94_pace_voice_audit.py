# -*- coding: utf-8 -*-
"""P94 路书语音素材审计 + 归一化：
原始 TTS 下载在 .tmp/p94_vo_raw/<NAME>.bin -> 裁剪首尾静音、统一响度(-19 dBFS RMS, 峰值<=-0.5 dBFS)、
写出 16-bit 44.1kHz 立体声 WAV 到 RawAssets/Audio/<NAME>.wav。
用法：python Tools/p94_pace_voice_audit.py [--write]
"""
import os, sys, wave, struct, math, json

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, '.tmp', 'p94_vo_raw')
OUT = os.path.join(ROOT, 'RawAssets', 'Audio')
WRITE = '--write' in sys.argv
TARGET_RMS_DB = -19.0
PEAK_CAP_DB = -0.5

# 名称 -> 播报文本（用于日志核对）
MANIFEST = [
    ('VO_P_R1', '右一'), ('VO_P_R2', '右二'), ('VO_P_R3', '右三'), ('VO_P_R4', '右四'), ('VO_P_R5', '右五'), ('VO_P_R6', '右六'),
    ('VO_P_L1', '左一'), ('VO_P_L2', '左二'), ('VO_P_L3', '左三'), ('VO_P_L4', '左四'), ('VO_P_L5', '左五'), ('VO_P_L6', '左六'),
    ('VO_P_SHORT', '短弯'), ('VO_P_LONG', '长弯'), ('VO_P_TIGHT', '收紧'), ('VO_P_OPEN', '放开'),
    ('VO_P_CREST', '坡顶'), ('VO_P_JUMP', '跳坡'), ('VO_P_DIP', '凹谷'), ('VO_P_BUMPS', '颠簸'), ('VO_P_STEEPUP', '陡上坡'), ('VO_P_STEEPDN', '陡下坡'),
    ('VO_P_D50', '五十米'), ('VO_P_D100', '一百米'), ('VO_P_D150', '一百五十米'), ('VO_P_D200', '两百米'), ('VO_P_D250', '两百五十米'),
    ('VO_P_D300', '三百米'), ('VO_P_D350', '三百五十米'), ('VO_P_D400', '四百米'), ('VO_P_D500', '五百米'), ('VO_P_D600', '六百米'),
    ('VO_P_D700', '七百米'), ('VO_P_D800', '八百米'), ('VO_P_D900', '九百米'), ('VO_P_D1000', '一公里'), ('VO_P_D1500', '一千五百米'),
    ('VO_P_D2000', '两公里'), ('VO_P_D3000', '三公里'), ('VO_P_D4000', '四公里'), ('VO_P_D5000', '五公里'),
    ('VO_P_STRAIGHT', '直道'), ('VO_P_ENTRY', '进弯'), ('VO_P_FLATOUT', '全油门'),
]


def db(x):
    return 20.0 * math.log10(max(x, 1e-9))


def read_wav(path):
    w = wave.open(path, 'rb')
    ch, sr, sw, n = w.getnchannels(), w.getframerate(), w.getsampwidth(), w.getnframes()
    raw = w.readframes(n)
    w.close()
    if sw != 2:
        raise RuntimeError('only 16-bit wav supported: %s' % path)
    s = struct.unpack('<%dh' % (len(raw) // 2), raw)
    return s, ch, sr


def rms(vals):
    if not vals:
        return 0.0
    return math.sqrt(sum(float(v) * v for v in vals) / len(vals))


def main():
    rows = []
    flags = []
    for name, text in MANIFEST:
        src = os.path.join(RAW, name + '.bin')
        if not os.path.exists(src):
            flags.append('%s MISSING' % name)
            continue
        s, ch, sr = read_wav(src)
        n = len(s) // ch
        # 取各声道绝对峰值定位有声区间
        pk = max(abs(v) for v in s)
        thr = max(pk * 0.02, 120.0)
        first = 0
        last = len(s) - 1
        while first < last and abs(s[first]) < thr and abs(s[min(first + ch - 1, len(s) - 1)]) < thr:
            first += ch
        while last > first and abs(s[last]) < thr and abs(s[max(last - ch + 1, 0)]) < thr:
            last -= 1
        # 对齐到帧
        first = (first // ch) * ch
        last = (last // ch + 1) * ch
        lead = first // ch / sr
        tail = (len(s) - last) / ch / sr
        active = s[first:last]
        ar = rms(active)
        # 静音段底噪（首尾静音区）
        quiet = s[:first] + s[last:]
        qr = rms(quiet) if quiet else 0.0
        # 裁剪：前留 25ms、后留 80ms，再 4ms 淡入淡出
        pre = int(sr * 0.025) * ch
        post = int(sr * 0.080) * ch
        a = max(0, first - pre)
        b = min(len(s), last + post)
        seg = list(s[a:b])
        fade = int(sr * 0.004) * ch
        for i in range(min(fade, len(seg))):
            g = i / float(max(1, fade))
            seg[i] = int(seg[i] * g)
        for i in range(min(fade, len(seg))):
            g = i / float(max(1, fade))
            seg[len(seg) - 1 - i] = int(seg[len(seg) - 1 - i] * g)
        # 响度归一化：有声段 RMS -> TARGET_RMS_DB，峰值不超过 PEAK_CAP_DB
        seg_r = rms([v for i, v in enumerate(seg) if i % ch == 0]) or ar
        gain = (10 ** (TARGET_RMS_DB / 20.0) * 32768.0) / max(seg_r, 1.0)
        seg_pk = max(abs(v) for v in seg) if seg else 0
        cap = 32768.0 * (10 ** (PEAK_CAP_DB / 20.0))
        if seg_pk * gain > cap:
            gain = cap / max(seg_pk, 1.0)
        out = [max(-32768, min(32767, int(round(v * gain)))) for v in seg]
        out_r = rms([v for i, v in enumerate(out) if i % ch == 0])
        out_pk = max(abs(v) for v in out)
        dur = len(out) / ch / sr
        row = dict(name=name, text=text, sr=sr, ch=ch, raw_dur=len(s) / ch / sr, dur=dur, lead=lead, tail=tail,
                   active_db=db(ar / 32768.0), quiet_db=db(qr / 32768.0), out_rms_db=db(out_r / 32768.0),
                   out_peak_db=db(out_pk / 32768.0), gain_db=db(gain))
        rows.append(row)
        if sr != 44100 or ch != 2:
            flags.append('%s format sr=%d ch=%d' % (name, sr, ch))
        if dur > 3.2:
            flags.append('%s LONG dur=%.2f' % (name, dur))
        if dur < 0.30:
            flags.append('%s SHORT dur=%.2f' % (name, dur))
        if quiet and db(qr / 32768.0) > -55.0:
            flags.append('%s NOISY quiet=%.1fdB' % (name, db(qr / 32768.0)))
        if WRITE:
            dst = os.path.join(OUT, name + '.wav')
            w = wave.open(dst, 'wb')
            w.setnchannels(ch)
            w.setsampwidth(2)
            w.setframerate(sr)
            w.writeframes(struct.pack('<%dh' % len(out), *out))
            w.close()
    for r in rows:
        print('%-16s %-6s dur=%.2f(active %.2f) lead=%.2f tail=%.2f raw_rms=%.1f quiet=%.1f -> rms=%.1f peak=%.1f gain=%+.1f' % (
            r['name'], r['text'], r['dur'], r['raw_dur'], r['lead'], r['tail'], r['active_db'], r['quiet_db'],
            r['out_rms_db'], r['out_peak_db'], r['gain_db']))
    print('TOTAL %d clips, flags=%d' % (len(rows), len(flags)))
    for f in flags:
        print('FLAG', f)
    if WRITE:
        with open(os.path.join(ROOT, '.tmp', 'p94_pace_voice_audit.json'), 'w', encoding='utf-8') as fp:
            json.dump(rows, fp, ensure_ascii=False, indent=1)


if __name__ == '__main__':
    main()
