"""Fetch the missing PBR maps (Roughness + AO) for the Poly Haven CC0 ground/rock textures.

The original fetch_polyhaven.py only pulled Diffuse + nor_dx, so every ground layer in
RawAssets/Textures/Sinai had no roughness information (terrain material fell back to a flat
scalar RoughSand/RoughRock).  This script fills the gap: for each Poly Haven asset id used by
the terrain / road / rock pipeline it downloads the CC0 `Rough` and `AO` maps as JPG:

    RawAssets/PolyHaven/Textures/<id>_rough_<res>.jpg
    RawAssets/PolyHaven/Textures/<id>_ao_<res>.jpg

res = 4k | 2k matching the resolution the asset is consumed at (4k for the primary 4K layers,
models and rock faces; 2k for the 2K secondary detail layers).

Run:  D:\\ProgramData\\anaconda3\\python.exe -I Tools/fetch_polyhaven_rough.py [--force]
Stdlib only, never writes to C:.
"""
import json
import os
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
UA = {'User-Agent': 'FuelRace-PolyHavenFetcher/1.0 (offline game asset pipeline)'}

# id -> resolutions needed by the pipeline
NEEDED = {
    # ---- 4K primary terrain layers + cliff / pavers / rock face ----
    'aerial_sand': ('4k',),
    'coast_sand_01': ('4k',),
    'cracked_red_ground': ('4k',),
    'mud_cracked_dry_riverbed_002': ('4k',),
    'mud_cracked_dry_03': ('4k',),
    'rocks_ground_01': ('4k',),
    'rubble': ('4k',),
    'rock_face_03': ('4k',),
    'cliff_side': ('4k',),
    'concrete_pavers_02': ('4k',),
    # ---- 2K secondary detail layers ----
    'sand_03': ('2k',),
    'coast_sand_03': ('2k',),
    'old_sandstone_02': ('2k',),
    'brown_mud_dry': ('2k',),
    'dry_mud_field_001': ('2k',),
    'gravel_floor_02': ('2k',),
    'rocky_trail': ('2k',),
    # ---- scanned rock models (T_PH_Cliff01/02, T_PH_Boulder1..5) ----
    'namaqualand_cliff_01': ('4k',),
    'namaqualand_cliff_02': ('4k',),
    'namaqualand_boulder_02': ('4k',),
    'namaqualand_boulder_03': ('4k',),
    'namaqualand_boulder_04': ('4k',),
    'namaqualand_boulder_05': ('4k',),
    'namaqualand_boulder_06': ('4k',),
}

KINDS = [('Rough', 'rough'), ('AO', 'ao')]


def get_json(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=90) as r:
        return json.loads(r.read().decode('utf-8'))


def download(url, dst, retries=3, force=False):
    if (not force) and os.path.exists(dst) and os.path.getsize(dst) > 1024:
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
    force = '--force' in sys.argv
    ok = 0
    total = 0
    for tid, res_list in NEEDED.items():
        try:
            files = get_json('https://api.polyhaven.com/files/' + tid)
        except Exception as e:  # noqa
            print('API FAIL %-32s %s' % (tid, e), flush=True)
            continue
        for api_key, suffix in KINDS:
            node = files.get(api_key)
            if not node:
                print('SKIP %-32s %-6s (not published)' % (tid, suffix), flush=True)
                continue
            for res in res_list:
                rnode = node.get(res)
                if not rnode:
                    continue
                fmt = rnode.get('jpg') or rnode.get('png')
                if not fmt:
                    continue
                ext = '.jpg' if 'jpg' in rnode else '.png'
                url = fmt['url']
                dst = os.path.join(OUT, '%s_%s_%s%s' % (tid, suffix, res, ext))
                total += 1
                good = download(url, dst, force=force)
                ok += int(good)
                print('MAP %-32s %-6s %s -> %s' % (tid, suffix, res, 'OK' if good else 'FAIL'), flush=True)
    print('DONE maps=%d/%d' % (ok, total), flush=True)


if __name__ == '__main__':
    main()