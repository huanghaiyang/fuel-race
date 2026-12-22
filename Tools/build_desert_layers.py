"""Build calibrated desert layer albedo+normal textures (Poly Haven CC0, 4K primary / 2K secondary).

Primary layers (re-tinted from the CC0 scans to natural Sinai sand/rock palettes — no neon orange):
  T_PH_DuneSand, T_PH_CoastSand, T_PH_CanyonFloor, T_Sinai_WadiMud, T_Sinai_SaltPan,
  T_Sinai_GravelField, T_PH_Rubble
Secondary detail layers (new Poly Haven downloads):
  T_PH_SandRipples (sand_03), T_PH_FineSand (coast_sand_03), T_PH_SandstoneStrata (old_sandstone_02),
  T_PH_CrackedMud (brown_mud_dry), T_PH_SaltCrust (dry_mud_field_001), T_PH_Gravel2 (gravel_floor_02),
  T_PH_Rubble2 (rocky_trail crop)
All targets are sRGB means measured against real desert photo references (pale sand gold / warm beige,
muted terracotta canyon, off-white salt, warm grey gravel, ochre sandstone).

Run: PYTHONPATH=.deps python Tools/build_desert_layers.py
Then: UnrealEditor-Cmd ... -run=pythonscript -script=Tools/import_desert_textures.py
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, '.deps'))
import numpy as np            # noqa: E402
from PIL import Image         # noqa: E402

PHT = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
os.makedirs(OUT, exist_ok=True)
TILE = 4096
SEC = 2048

# name: (source id, sRGB target mean, output size, desaturation 0..1, contrast 1.0=keep)
SPECS = {
    # ---- primary 7 layers (4K) ----
    'T_PH_DuneSand':      ('aerial_sand',               (208, 182, 146), TILE, 0.25, 1.00),
    'T_PH_CoastSand':     ('coast_sand_01',             (214, 198, 168), TILE, 0.20, 1.00),
    'T_PH_CanyonFloor':   ('cracked_red_ground',        (172, 136, 108), TILE, 0.35, 0.95),
    'T_Sinai_WadiMud':    ('mud_cracked_dry_riverbed_002', (170, 148, 118), TILE, 0.30, 0.95),
    'T_Sinai_SaltPan':    ('mud_cracked_dry_03',        (228, 224, 214), TILE, 0.72, 0.85),
    'T_Sinai_GravelField':('rocks_ground_01',           (142, 137, 128), TILE, 0.30, 1.00),
    'T_PH_Rubble':        ('rubble',                    (132, 122, 110), TILE, 0.25, 1.00),
    # ---- secondary 7 layers (2K) ----
    'T_PH_SandRipples':   ('sand_03',                   (210, 184, 148), SEC, 0.25, 1.00),
    'T_PH_FineSand':      ('coast_sand_03',             (218, 204, 178), SEC, 0.20, 1.00),
    'T_PH_SandstoneStrata':('old_sandstone_02',         (164, 132, 104), SEC, 0.35, 0.95),
    'T_PH_CrackedMud':    ('brown_mud_dry',             (166, 146, 120), SEC, 0.35, 0.95),
    'T_PH_SaltCrust':     ('dry_mud_field_001',         (232, 228, 218), SEC, 0.75, 0.82),
    'T_PH_Gravel2':       ('gravel_floor_02',           (146, 142, 134), SEC, 0.30, 1.00),
    'T_PH_Rubble2':       ('rocky_trail',               (130, 122, 112), SEC, 0.30, 1.00),
}


def pick(stem):
    for res in ('4k', '2k'):
        p = os.path.join(PHT, '%s_%s.jpg' % (stem, res))
        if os.path.exists(p):
            return p
    raise FileNotFoundError(stem)


def load(stem, kind):
    p = pick('%s_%s' % (stem, kind))
    return Image.open(p).convert('RGB')


def process(name):
    src, target, size, des, con = SPECS[name]
    im = load(src, 'diff')
    if im.size != (size, size):
        im = im.resize((size, size), Image.LANCZOS)
    a = np.asarray(im, np.float32) / 255.0
    lum = (a * np.array([0.299, 0.587, 0.114], np.float32)).sum(axis=2, keepdims=True)
    a = a * (1.0 - des) + lum * des
    if con != 1.0:
        a = np.clip((a - 0.5) * con + 0.5, 0.0, 1.0)
    mean = a[::4, ::4].reshape(-1, 3).mean(axis=0)
    gain = (np.array(target, np.float32) / 255.0) / np.maximum(mean, 1e-4)
    a = np.clip(a * gain[None, None, :], 0.0, 1.0)
    # clamp extreme highlights/shadows so photo noise never punches through at distance
    a = 0.06 + a * 0.90
    Image.fromarray((a * 255.0 + 0.5).astype(np.uint8)).save(os.path.join(OUT, name + '.png'), optimize=False)
    print('%-22s albedo %d^2 from %-30s target=%s' % (name, size, src, target), flush=True)
    del a, im, lum
    # normal map
    nim = load(src, 'nor_dx')
    nsize = TILE if name in ('T_PH_RockFace',) else size
    if nim.size != (nsize, nsize):
        nim = nim.resize((nsize, nsize), Image.LANCZOS)
    nim.save(os.path.join(OUT, name + '_N.png'), optimize=False)


def main():
    only = [x for x in sys.argv[1:] if x in SPECS]
    for name in (only or list(SPECS.keys())):
        process(name)


if __name__ == '__main__':
    main()