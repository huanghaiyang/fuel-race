"""P12: prepare Poly Haven ARM (AO / Roughness / Metal) maps for the 52 FH desert scatter models.

RawAssets/Textures/Sinai/T_FH_<Name>_diff[K]_arm.png  (RGBA, 2K, linear)
    R = Roughness        (Poly Haven arm.g)
    G = AO               (Poly Haven arm.r, percentile-normalised like the ground _R maps)
    B = Metallic         (Poly Haven arm.b - brass pot 0.96 etc.)
    A = 255

Also writes a neutral fallback RawAssets/Textures/Sinai/T_Sinai_Flat_R.png (R=0.88 rough, G=1 O, B=0, A=1)
used as the default RoughTex of M_SinaiGround / M_SinaiGroundBlend / M_SinaiFoliage.

Run:  D:\\ProgramData\\anaconda3\\python.exe -I Tools/prep_fh_arm_maps.py
"""
import json
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_TEX = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')

sys.path.insert(0, os.path.join(ROOT, 'Tools'))
from build_ground_pbr_maps import normalize_ao  # noqa: E402


def arm_map_for_gltf(gf):
    """diff uri -> arm uri from the glTF materials (Poly Haven packs occlusion+rough+metal into one *_arm map)."""
    g = json.load(open(gf, 'r', encoding='utf-8'))
    out = {}
    for m in g.get('materials', []):
        pbr = m.get('pbrMetallicRoughness', {})
        bt = pbr.get('baseColorTexture')
        if bt is None:
            continue
        d = g['images'][g['textures'][bt['index']]['source']]['uri']
        arm = None
        for key in ('metallicRoughnessTexture',):
            t = pbr.get(key)
            if t is not None:
                arm = g['images'][g['textures'][t['index']]['source']]['uri']
        oc = m.get('occlusionTexture')
        if arm is None and oc is not None:
            arm = g['images'][g['textures'][oc['index']]['source']]['uri']
        if arm and d not in out:
            out[d] = arm
    return out


def build_one(rec):
    gf = os.path.abspath(os.path.join(ROOT, rec['gltf']))
    gdir = os.path.dirname(gf)
    amap = arm_map_for_gltf(gf)
    done = 0
    for t in rec['texs']:
        out_name = t['tex'] + '_arm'
        dst = os.path.join(OUT_TEX, out_name + '.png')
        diff_path = t['diff']
        diff_sz = Image.open(diff_path).size
        # find the arm file whose partner diff has the same pixel size + count: use glTF pairing in order
        # (our tex list was built from the glTF material order of unique diffuse uris)
        arm_src = None
        if amap:
            # match by file: diff basenames in RawAssets were copied from gltf; compare dims fallback to any unused
            arms = [v for v in amap.values() if os.path.exists(os.path.join(gdir, v))]
            # prefer order-preserving assignment
            idx = rec['texs'].index(t)
            keys = list(amap.keys())
            if idx < len(keys):
                cand = amap[keys[idx]]
                if os.path.exists(os.path.join(gdir, cand)):
                    arm_src = os.path.join(gdir, cand)
            if arm_src is None and arms:
                arm_src = os.path.join(gdir, arms[0])
        if not arm_src:
            print('  WARN no arm for %s' % out_name, flush=True)
            continue
        im = Image.open(arm_src).convert('RGB')
        if im.size != diff_sz:
            im = im.resize(diff_sz, Image.LANCZOS)
        a = np.asarray(im, np.float32)
        ao_n = normalize_ao(a[..., 0])
        rough = np.clip(a[..., 1], 8.0, 252.0)
        metal = a[..., 2]
        rgba = np.dstack([rough, ao_n + 0.5, metal, np.full(a.shape[:2], 255.0)]).clip(0, 255).astype(np.uint8)
        Image.fromarray(rgba, 'RGBA').save(dst, optimize=False)
        done += 1
        print('%-34s %s  <- %-40s rough=%.3f  ao=%.3f  metal=%.3f' % (
            out_name, im.size, os.path.basename(arm_src), rough.mean() / 255.0, ao_n.mean() / 255.0,
            metal.mean() / 255.0), flush=True)
    return done


def main():
    recs = json.load(open(MANIFEST, 'r', encoding='utf-8'))
    total = 0
    for rec in recs:
        total += build_one(rec)
    # neutral fallback rough/AO/metal map (R = 0.88 matte rough, G = 1.0 open AO, B = 0 metal)
    flat = np.zeros((64, 64, 4), np.uint8)
    flat[..., 0] = 224
    flat[..., 1] = 255
    flat[..., 2] = 0
    flat[..., 3] = 255
    Image.fromarray(flat, 'RGBA').save(os.path.join(OUT_TEX, 'T_Sinai_Flat_R.png'))
    print('DONE fh arm maps: %d / %d textures + T_Sinai_Flat_R.png' % (total, sum(len(r['texs']) for r in recs)), flush=True)


if __name__ == '__main__':
    main()