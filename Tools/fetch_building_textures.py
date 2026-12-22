"""Download CC0 building facade PBR sets from Poly Haven (https://polyhaven.com) for the
Sharm El-Sheikh city buildings (SM_Sinai_Building_A-D / SM_Sinai_Mosque).

Run:  D:\\blender\\5.2\\python\\bin\\python.exe Tools\\fetch_building_textures.py [2k]
Output: RawAssets/PolyHaven/Textures/<id>_{diff,nor_dx,rough,ao}_2k.jpg
        RawAssets/PolyHaven/building_manifest.json  (source, license, real tile size in metres)
All files land inside D:\\sgames\\fuel-race (never the C: drive).
"""
import json
import os
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'PolyHaven')
UA = {'User-Agent': 'FuelRace-PolyHavenFetcher/1.0 (offline game asset pipeline)'}

# Poly Haven texture id -> real-world coverage of one tile in metres (from asset metadata)
BUILDING_TEXTURES = {
    # sand-beige exterior plaster with grain -> Plaster walls (replaces the flat beige_wall_001)
    'beige_wall_002': {'tile_m': 3.0, 'use': 'Plaster'},
    # weathered red-ochre clay plaster -> Terracotta trims / end piers
    'red_plaster_weathered': {'tile_m': 2.0, 'use': 'Terracotta'},
    # clean white lime render -> White cornices / domes / minarets (plastered_wall_05 was slate-dark)
    'plastered_wall': {'tile_m': 2.0, 'use': 'White'},
    # coral/sandstone ashlar -> Sandstone plinths, mosque base
    'large_sandstone_blocks': {'tile_m': 3.0, 'use': 'Sandstone'},
    # light board-marked concrete -> Concrete spandrels / podiums / parapets
    'concrete_wall_004': {'tile_m': 2.0, 'use': 'Concrete'},
}

MAPS = [('Diffuse', 'diff'), ('nor_dx', 'nor_dx'), ('Rough', 'rough'), ('AO', 'ao')]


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


def main():
    res = sys.argv[1].lower() if len(sys.argv) > 1 else '2k'
    dst_dir = os.path.join(OUT, 'Textures')
    os.makedirs(dst_dir, exist_ok=True)
    ok = 0
    total = 0
    for tid in BUILDING_TEXTURES:
        files = get_json('https://api.polyhaven.com/files/' + tid)
        for api_key, suffix in MAPS:
            total += 1
            eff_key = api_key
            node = files.get(api_key, {}).get(res, {})
            if not node and api_key == 'nor_dx' and files.get('nor_gl', {}).get(res):
                # some Poly Haven sets ship only the OpenGL normal: fetch it, then run Tools/fix_gl_normal.py
                # (Blender) to flip the green channel into the DirectX convention UE expects.
                eff_key = 'nor_gl'
                node = files['nor_gl'][res]
                suffix = 'nor_gl'
            fmt = 'jpg' if 'jpg' in node else ('png' if 'png' in node else None)
            if not fmt:
                print('SKIP %-28s %s missing @%s' % (tid, api_key, res), flush=True)
                continue
            url = node[fmt]['url']
            dst = os.path.join(dst_dir, '%s_%s_%s.%s' % (tid, suffix, res, fmt))
            ok += int(download(url, dst))
            print('TEX %-28s %-6s %s -> %s' % (tid, suffix, res, os.path.basename(dst)), flush=True)
    meta = {
        'source': 'https://polyhaven.com/textures',
        'license': 'CC0',
        'resolution': res,
        'textures': BUILDING_TEXTURES,
    }
    with open(os.path.join(OUT, 'building_manifest.json'), 'w') as f:
        json.dump(meta, f, indent=1)
    print('DONE building textures %d/%d' % (ok, total), flush=True)


if __name__ == '__main__':
    main()