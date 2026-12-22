"""Download CC0 textures & models from Poly Haven (https://polyhaven.com) into RawAssets/PolyHaven.
Run:  <blender python> Tools/fetch_polyhaven.py [2k|4k|both]     (stdlib only, default: both)
All files are written under D:\\sgames\\fuel-race (never the C: drive).

Layout:
  RawAssets/PolyHaven/Textures/<id>_diff_<res>.jpg, <id>_nor_dx_<res>.jpg        (res = 2k|4k)
  RawAssets/PolyHaven/Models/<id>/<id>.fbx                                       (2k FBX, mesh only)
  RawAssets/PolyHaven/Models/<id>/<id>_diff_<res>.jpg / _nor_dx_<res>.jpg        (res = 2k|4k)
"""
import json
import os
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'PolyHaven')
UA = {'User-Agent': 'FuelRace-PolyHavenFetcher/1.0 (offline game asset pipeline)'}

# id -> real world coverage in metres of one tile (from Poly Haven asset metadata)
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
    # 2026-12-22 desert layer expansion (6 additional CC0 photo sets)
    'sand_03': 2.2,
    'coast_sand_03': 8.0,
    'gravel_floor_02': 2.5,
    'brown_mud_dry': 2.5,
    'old_sandstone_02': 4.0,
    'dry_mud_field_001': 2.0,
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
            print('  retry %d %s: %s' % (k + 1, url, e), flush=True)
            time.sleep(2 + k * 2)
    return False


def fetch_textures(resolutions):
    dst_dir = os.path.join(OUT, 'Textures')
    ok = 0
    total = 0
    for tid in TEXTURES:
        files = get_json('https://api.polyhaven.com/files/' + tid)
        for res in resolutions:
            total += 1
            diff = files['Diffuse'][res]['jpg']['url']
            nor = files['nor_dx'][res]['jpg']['url']
            a = download(diff, os.path.join(dst_dir, '%s_diff_%s.jpg' % (tid, res)))
            b = download(nor, os.path.join(dst_dir, '%s_nor_dx_%s.jpg' % (tid, res)))
            print('TEX %-32s %s diff=%s nor=%s' % (tid, res, a, b), flush=True)
            ok += int(a and b)
    return ok, total


def fetch_models(resolutions):
    dst_dir = os.path.join(OUT, 'Models')
    ok = 0
    total = 0
    for mid in MODELS:
        files = get_json('https://api.polyhaven.com/files/' + mid)
        d = os.path.join(dst_dir, mid)
        for res in resolutions:
            total += 1
            diff = files['Diffuse'][res]['jpg']['url']
            nor = files['nor_dx'][res]['jpg']['url']
            b = download(diff, os.path.join(d, '%s_diff_%s.jpg' % (mid, res)))
            c = download(nor, os.path.join(d, '%s_nor_dx_%s.jpg' % (mid, res)))
            a = True
            if res == '2k':
                fbx = files['fbx']['2k']['fbx']['url']
                a = download(fbx, os.path.join(d, mid + '.fbx'))
            print('MODEL %-30s %s fbx=%s diff=%s nor=%s' % (mid, res, a, b, c), flush=True)
            ok += int(a and b and c)
    return ok, total


if __name__ == '__main__':
    arg = sys.argv[1].lower() if len(sys.argv) > 1 else 'both'
    if arg == 'both':
        res_list = ['2k', '4k']
    else:
        res_list = [arg]
    print('out =', OUT, 'res =', res_list, flush=True)
    n1, t1 = fetch_textures(res_list)
    n2, t2 = fetch_models(res_list)
    print('DONE textures=%d/%d models=%d/%d' % (n1, t1, n2, t2), flush=True)
    meta = {'textures': TEXTURES, 'models': MODELS, 'resolutions': res_list, 'license': 'CC0 (polyhaven.com)'}
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'manifest.json'), 'w') as f:
        json.dump(meta, f, indent=1)