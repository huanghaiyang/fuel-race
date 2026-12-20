"""Download CC0 textures & models from Poly Haven (https://polyhaven.com) into RawAssets/PolyHaven.
Run:  <blender python> Tools/fetch_polyhaven.py        (stdlib only)
All files are written under D:\\sgames\\fuel-race (never the C: drive).
"""
import json
import os
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'PolyHaven')
UA = {'User-Agent': 'FuelRace-PolyHavenFetcher/1.0 (offline game asset pipeline)'}

# id -> real world coverage in metres of one 2K tile (from Poly Haven asset metadata)
TEXTURES = {
    'aerial_sand': 15.0,
    'coast_sand_01': 15.0,
    'cliff_side': 1.83,
    'rock_face_03': 2.7,
    'cracked_red_ground': 2.0,
    'rocky_trail': 2.0,
    'mud_cracked_dry_riverbed_002': 2.0,
    'mud_cracked_dry_03': 1.5,
    'rocks_ground_01': 2.0,
    'rubble': 2.0,
    'gravel_road': 2.0,
    'concrete_pavers_02': 2.0,
    'asphalt_04': 4.04,
}

MODELS = [
    'namaqualand_cliff_01',
    'namaqualand_cliff_02',
    'namaqualand_boulder_02',
    'namaqualand_boulder_03',
    'namaqualand_boulder_04',
    'namaqualand_boulder_05',
    'namaqualand_boulder_06',
]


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
            print('  retry %d %s: %s' % (k + 1, url, e))
            time.sleep(2 + k * 2)
    return False


def fetch_textures():
    dst_dir = os.path.join(OUT, 'Textures')
    ok = 0
    for tid in TEXTURES:
        files = get_json('https://api.polyhaven.com/files/' + tid)
        diff = files['Diffuse']['2k']['jpg']['url']
        nor = files['nor_dx']['2k']['jpg']['url']
        a = download(diff, os.path.join(dst_dir, tid + '_diff_2k.jpg'))
        b = download(nor, os.path.join(dst_dir, tid + '_nor_dx_2k.jpg'))
        print('TEX %-32s diff=%s nor=%s' % (tid, a, b))
        ok += int(a and b)
    return ok


def fetch_models():
    ok = 0
    for mid in MODELS:
        files = get_json('https://api.polyhaven.com/files/' + mid)
        d = os.path.join(OUT, 'Models', mid)
        fbx = files['fbx']['2k']['fbx']['url']
        diff = files['Diffuse']['2k']['jpg']['url']
        nor = files['nor_dx']['2k']['jpg']['url']
        a = download(fbx, os.path.join(d, mid + '.fbx'))
        b = download(diff, os.path.join(d, mid + '_diff_2k.jpg'))
        c = download(nor, os.path.join(d, mid + '_nor_dx_2k.jpg'))
        print('MODEL %-30s fbx=%s diff=%s nor=%s' % (mid, a, b, c))
        ok += int(a and b and c)
    return ok


if __name__ == '__main__':
    print('out =', OUT)
    n1 = fetch_textures()
    n2 = fetch_models()
    print('DONE textures=%d/%d models=%d/%d' % (n1, len(TEXTURES), n2, len(MODELS)))
    meta = {'textures': TEXTURES, 'models': MODELS, 'license': 'CC0 (polyhaven.com)'}
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'manifest.json'), 'w') as f:
        json.dump(meta, f, indent=1)