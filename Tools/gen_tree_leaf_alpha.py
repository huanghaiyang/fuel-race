"""P28: alpha-cutout masks for the scanned wadi trees (IslandTree01/02/03, TreeSmall02).

The Poly Haven tree leaf atlases are leaf cards painted on a black background (JPEG, no alpha channel).
The scatter code rendered every tree material slot with the opaque M_SinaiGround master, so the leaf cards
drew as black rectangles -> the trees looked like bare trunks with no leaves at distance ("远处棕榈树只渲染
树干，不渲染叶片").  This script derives an opacity mask from the diffuse luminance (pure black = cut out)
and writes T_FH_<Name>_diff[K]_alpha.png next to the diffuse jpgs.  The UE-side scatter code switches a slot
to the masked two-sided M_SinaiFoliage master whenever such an alpha map exists.

Run: python -I Tools/gen_tree_leaf_alpha.py
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXDIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
TREES = ['IslandTree01', 'IslandTree02', 'IslandTree03', 'TreeSmall02']
SUFFIX = ['', '1', '2']


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def main():
    made = 0
    for name in TREES:
        for suf in SUFFIX:
            base = 'T_FH_%s_diff%s' % (name, suf)
            src = os.path.join(TEXDIR, base + '.jpg')
            if not os.path.exists(src):
                continue
            dx = os.path.join(TEXDIR, base + '_N.png')
            # only textures that actually carry a normal map belong to the tree (skip split variant atlases)
            if not os.path.exists(dx):
                continue
            im = Image.open(src).convert('RGB')
            a = np.asarray(im).astype(np.float32) / 255.0
            lum = a.max(axis=2)
            dark_frac = float((lum < 0.08).mean())
            if dark_frac < 0.15:
                print('  %-34s dark=%.2f  opaque (skipped)' % (base, dark_frac))
                continue
            # black background -> 0, leaf pixels -> 1, soft knee keeps the card edge antialiased
            alpha = smoothstep(0.035, 0.16, lum)
            out = (alpha * 255.0 + 0.5).astype(np.uint8)
            dst = os.path.join(TEXDIR, base + '_alpha.png')
            Image.fromarray(out, mode='L').save(dst)
            print('  %-34s dark=%.2f  -> %s (%.0f%% opaque)' % (base, dark_frac, os.path.basename(dst), float((out > 127).mean()) * 100.0))
            made += 1
    print('alpha masks written: %d' % made)


if __name__ == '__main__':
    main()