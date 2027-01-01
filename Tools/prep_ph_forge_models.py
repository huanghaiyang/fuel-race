"""Prepare PolyForge-downloaded Poly Haven desert models for UE (textures + manifest).

Reads  D:\\sgames\\assets-all\\library\\polyhaven\\models\\<id>\\{1k,2k}_gltf\\<id>_*k.gltf
Writes RawAssets/Textures/Sinai/T_FH_<Name>_diff[K].jpg    (Poly Haven diffuse per material texture)
       RawAssets/Textures/Sinai/T_FH_<Name>_diff[K]_N.png  (normal, OpenGL -> DirectX green flip)
       RawAssets/Textures/Sinai/T_FH_<Name>_diff_alpha.png (BLEND/MASK foliage alpha map from polyhaven API)
       Tools/ph_forge_models.json                          (manifest for Blender convert + UE import + C++ scatter)

Run: D:\\ProgramData\\anaconda3\\python.exe -I Tools/prep_ph_forge_models.py
"""
import json
import os
import re
import shutil
import urllib.request

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIB = r'D:\sgames\assets-all\library\polyhaven\models'
OUT_TEX = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')
os.makedirs(OUT_TEX, exist_ok=True)

ROCKS = {'boulder_01', 'namaqualand_boulder_02', 'namaqualand_boulder_03', 'namaqualand_boulder_04',
         'namaqualand_boulder_05', 'namaqualand_boulder_06', 'namaqualand_boulders_01',
         'namaqualand_cliff_01', 'namaqualand_cliff_02', 'namaqualand_rocks_01', 'namaqualand_stones_01',
         'rock_07', 'rock_09', 'sand_rocks_small_01', 'stone_01', 'bark_debris_01',
         'rock_face_01', 'rock_face_02', 'mountainside', 'coastal_cliff_02',
         # P92 coastal ecology: shoreline rock formations / tidal shelves
         'coast_rocks_05', 'coast_land_rocks_02', 'coast_land_rocks_03', 'coast_land_rocks_04'}
ITEMS = {'wooden_barrels_01', 'wooden_crate_01', 'wooden_crate_02', 'old_military_crate', 'barrel_03',
         'ceramic_pot', 'brass_pot_01', 'wooden_bucket_01'}
UA = {'User-Agent': 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) FuelRaceAssetPrep/1.0'}


def camel(aid):
    parts = re.split(r'[_\-\s]+', aid)
    return ''.join(p[:1].upper() + p[1:] for p in parts if p)


def find_gltf(aid):
    d = os.path.join(LIB, aid)
    for sub in sorted(os.listdir(d)):
        if sub.endswith('_gltf'):
            for f in os.listdir(os.path.join(d, sub)):
                if f.lower().endswith('.gltf'):
                    return os.path.join(d, sub, f), os.path.join(d, sub), sub.split('_')[0]
    return None, None, None


def get_json(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.loads(r.read().decode('utf-8'))


def fetch_alpha(aid, res, dst):
    try:
        files = get_json('https://api.polyhaven.com/files/' + aid)
    except Exception as e:
        print('  alpha API fail %s: %s' % (aid, e))
        return False
    alpha = files.get('Alpha') or files.get('alpha')
    if not alpha:
        return False
    entry = alpha.get(res) or alpha.get('2k') or alpha.get('1k')
    if not entry:
        return False
    url = None
    for fmt in ('png', 'jpg'):
        if fmt in entry and isinstance(entry[fmt], dict):
            url = entry[fmt].get('url')
            break
    if not url:
        return False
    try:
        tmp = dst + '.dl'
        req = urllib.request.Request(url, headers=UA)
        with urllib.request.urlopen(req, timeout=60) as r, open(tmp, 'wb') as f:
            f.write(r.read())
        im = Image.open(tmp).convert('L')
        if im.size[0] > 2048:
            im = im.resize((2048, 2048), Image.LANCZOS)
        im.save(dst)
        os.remove(tmp)
        return True
    except Exception as e:
        print('  alpha dl fail %s: %s' % (aid, e))
        return False


def main():
    only = [s for s in os.environ.get('PH_ONLY_PREP', '').split(',') if s]
    manifest = []
    ids = sorted(d for d in os.listdir(LIB)
                 if os.path.isdir(os.path.join(LIB, d)) and d != 'ArmChair_01')
    if only:
        ids = [d for d in ids if d in only]
        old = json.load(open(MANIFEST, 'r', encoding='utf-8')) if os.path.exists(MANIFEST) else []
        drop = {'SM_FH_' + camel(a) for a in only}
        manifest = [r for r in old if r.get('mesh') not in drop and r.get('id') not in only]
    for aid in ids:
        gf, gdir, res = find_gltf(aid)
        if not gf:
            print('SKIP no gltf', aid)
            continue
        g = json.load(open(gf, 'r', encoding='utf-8'))
        tris = 0
        bmin = [1e9] * 3
        bmax = [-1e9] * 3
        for m in g.get('meshes', []):
            for p in m['primitives']:
                pos = g['accessors'][p['attributes']['POSITION']]
                tris += (g['accessors'][p['indices']]['count'] // 3) if 'indices' in p else pos['count'] // 3
                if pos.get('min') and pos.get('max'):
                    for k in range(3):
                        bmin[k] = min(bmin[k], pos['min'][k])
                        bmax[k] = max(bmax[k], pos['max'][k])
        alpha_modes = sorted(set(m.get('alphaMode', 'OPAQUE') for m in g.get('materials', [])))
        needs_alpha = any(a != 'OPAQUE' for a in alpha_modes)
        name = camel(aid)
        mesh = 'SM_FH_' + name
        base_tex = 'T_FH_' + name + '_diff'
        # ordered unique diffuse / normal files per material (shared glTF texture atlas)
        uniq = []      # list of diff rel paths in material order
        mats = []
        for m in g.get('materials', []):
            pbr = m.get('pbrMetallicRoughness', {})
            bt = pbr.get('baseColorTexture')
            nt = m.get('normalTexture')
            diff_uri = nor_uri = None
            if bt is not None:
                img_i = g['textures'][bt['index']]['source']
                diff_uri = g['images'][img_i]['uri']
            if nt is not None:
                img_i = g['textures'][nt['index']]['source']
                nor_uri = g['images'][img_i]['uri']
            if diff_uri is None:
                continue
            if diff_uri not in uniq:
                uniq.append(diff_uri)
            mats.append({'name': m.get('name', ''), 'alpha': m.get('alphaMode', 'OPAQUE'),
                         'slot': uniq.index(diff_uri)})
        if not uniq:
            print('SKIP no textures', aid)
            continue
        # resolve normal per unique diff: pair by material
        nor_for = {}
        for m in g.get('materials', []):
            bt = m.get('pbrMetallicRoughness', {}).get('baseColorTexture')
            nt = m.get('normalTexture')
            if bt is None or nt is None:
                continue
            d = g['images'][g['textures'][bt['index']]['source']]['uri']
            n = g['images'][g['textures'][nt['index']]['source']]['uri']
            if d not in nor_for:
                nor_for[d] = n
        texs = []
        for k, uri in enumerate(uniq):
            suffix = '' if k == 0 else str(k)
            diff_src = os.path.join(gdir, uri)
            nor_src = os.path.join(gdir, nor_for.get(uri, '')) if uri in nor_for else None
            if not os.path.exists(nor_src or ''):
                print('SKIP missing normal for', aid, uri)
                nor_src = None
            dst_diff = os.path.join(OUT_TEX, base_tex + suffix + '.jpg')
            if not os.path.exists(dst_diff) or os.path.getsize(dst_diff) != os.path.getsize(diff_src):
                shutil.copyfile(diff_src, dst_diff)
            dst_n = os.path.join(OUT_TEX, base_tex + suffix + '_N.png')
            if nor_src and not os.path.exists(dst_n):
                im = Image.open(nor_src).convert('RGB')
                a = np.asarray(im).copy()
                a[..., 1] = 255 - a[..., 1]  # OpenGL -> DirectX green flip
                Image.fromarray(a).save(dst_n)
            texs.append({'tex': base_tex + suffix, 'diff': dst_diff, 'normal': dst_n if nor_src else ''})
        dst_a = os.path.join(OUT_TEX, base_tex + '_alpha.png')
        has_alpha = False
        if needs_alpha:
            if not os.path.exists(dst_a):
                has_alpha = fetch_alpha(aid, res, dst_a)
            else:
                has_alpha = True
        kind = 'rock' if aid in ROCKS else ('item' if aid in ITEMS else 'plant')
        rec = {
            'id': aid, 'res': res, 'kind': kind, 'mesh': mesh, 'tex': base_tex,
            'tex_count': len(texs), 'texs': texs, 'mats': mats,
            'tris': tris,
            'width_m': round(bmax[0] - bmin[0], 3),
            'height_m': round(bmax[1] - bmin[1], 3),
            'depth_m': round(bmax[2] - bmin[2], 3),
            'alpha_modes': alpha_modes, 'alpha_map': has_alpha, 'alpha_tex': (base_tex + '_alpha') if has_alpha else '',
            'gltf': os.path.relpath(gf, ROOT),
        }
        manifest.append(rec)
        print('%-26s %-5s %-5s %7d tris  %.2fx%.2fx%.2f m  tex=%d mats=%d  alpha=%s/%s' % (
            aid, res, kind, tris, rec['width_m'], rec['height_m'], rec['depth_m'], len(texs), len(mats),
            ','.join(alpha_modes), has_alpha))
    if only:
        # partial update: keep prior manifest untouched, replace only the requested asset records
        old = json.load(open(MANIFEST, 'r', encoding='utf-8')) if os.path.exists(MANIFEST) else []
        drop_mesh = {r['mesh'] for r in manifest} | {'SM_FH_' + camel(a) for a in only}
        merged = [r for r in old if r.get('mesh') not in drop_mesh and r.get('id') not in only]
        by_id = {r['id']: r for r in manifest}
        merged.extend(r for r in manifest if r['id'] in by_id)
        manifest = merged
    json.dump(manifest, open(MANIFEST, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print('MANIFEST %s : %d models' % (MANIFEST, len(manifest)))


if __name__ == '__main__':
    main()