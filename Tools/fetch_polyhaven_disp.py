"""P20: download the Poly Haven CC0 Displacement (height) maps for every Poly Haven texture set the project uses.

Run:  <blender python> Tools/fetch_polyhaven_disp.py [2k|4k]     (stdlib only, default 2k)
Output: RawAssets/PolyHaven/Displacement/<id>_disp_<res>.png   (8/16-bit grayscale height, Poly Haven original)
All writes stay under D:\\sgames\\fuel-race.
"""
import json
import os
import re
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
MODELS = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Models')
DST = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Displacement')
UA = {'User-Agent': 'FuelRace-PolyHavenFetcher/1.0 (offline game asset pipeline)'}
NAME_RE = re.compile(r'^(.*?)_(diff|nor_dx|nor_gl|rough|ao|arm|disp)_(\dk)\.(jpg|png)$')


def asset_ids():
    ids = set()
    for fn in os.listdir(SRC):
        m = NAME_RE.match(fn)
        if m:
            ids.add(m.group(1))
    return sorted(ids)


def model_ids():
    ids = []
    if os.path.isdir(MODELS):
        for d in sorted(os.listdir(MODELS)):
            if os.path.isdir(os.path.join(MODELS, d)):
                ids.append(d)
    return ids


def get_json(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=90) as r:
        return json.loads(r.read().decode('utf-8'))


def download(url, dst, retries=3):
    if os.path.exists(dst) and os.path.getsize(dst) > 1024:
        return True
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    for k in range(retries):
        try:
            req = urllib.request.Request(url, headers=UA)
            with urllib.request.urlopen(req, timeout=300) as r, open(dst + '.part', 'wb') as f:
                while True:
                    buf = r.read(1 << 20)
                    if not buf:
                        break
                    f.write(buf)
            os.replace(dst + '.part', dst)
            return True
        except Exception as e:  # noqa
            print('  retry %d %s: %s' % (k + 1, url, e), flush=True)
            time.sleep(2 + k * 2)
    return False


def pick_url(files, res):
    d = files.get('Displacement')
    if not d:
        return None
    for r in (res, '2k', '1k'):
        if r in d:
            for fmt in ('png', 'jpg'):
                if fmt in d[r] and d[r][fmt].get('url'):
                    return d[r][fmt]['url'], r, fmt
    return None


def main():
    res = sys.argv[1].lower() if len(sys.argv) > 1 else '2k'
    os.makedirs(DST, exist_ok=True)
    ids = asset_ids()
    ok, missing = [], []
    for i, aid in enumerate(ids + model_ids()):
        is_model = aid in model_ids()
        try:
            files = get_json('https://api.polyhaven.com/files/' + aid)
        except Exception as e:  # noqa
            print('API-FAIL %s: %s' % (aid, e), flush=True)
            missing.append(aid)
            continue
        u = pick_url(files, res)
        if not u:
            print('NO-DISP %-32s keys=%s' % (aid, ','.join(sorted(files.keys()))), flush=True)
            missing.append(aid)
            continue
        url, r, fmt = u
        dst = os.path.join(DST, '%s_disp_%s.%s' % (aid, r, fmt))
        good = download(url, dst)
        print('DISP %-32s %s %s ok=%s' % (aid, r, fmt, good), flush=True)
        if good:
            ok.append(aid)
        else:
            missing.append(aid)
    print('DONE %d ok, %d missing' % (len(ok), len(missing)), flush=True)
    if missing:
        print('MISSING: ' + ', '.join(missing), flush=True)
    with open(os.path.join(DST, 'manifest.json'), 'w') as f:
        json.dump({'res': res, 'ok': ok, 'missing': missing, 'license': 'CC0 (polyhaven.com)'}, f, indent=1)


if __name__ == '__main__':
    main()