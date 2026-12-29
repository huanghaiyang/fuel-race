"""P72: procedural extra livery BaseColor atlases (BC_4 .. BC_7) for the three stock vehicles.

The vehicle table in FuelTypesInternal.h gives each car 4 baked liveries (BC_0..3) plus 4 custom
paint colours (indices 4..7). This script derives the four custom-colour atlases from the car's
BC_0 diffuse: paint pixels are re-tinted toward the target colour while shading / trim / glass /
lamp pixels are left untouched. If the generated PNGs are imported (see import_p72_livery.py),
FuelVehicle::ApplyAppearance loads T_Car<Key>_BC_<4..7>; a missing atlas falls back to the
parametric paint material automatically, so the P65 metallic / P67 no-black baselines stay intact.

Run (plain CPython, PIL + numpy on PYTHONPATH via Tools/Env.ps1):
  . Tools/Env.ps1
  python -I Tools/build_p72_livery_variants.py

Outputs: RawAssets/Textures/Vehicles/T_Car<Key>_BC_4.png .. BC_7.png
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXDIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Vehicles')

# Car key -> (source paint colour of BC_0, custom target colours for atlas idx 4..7)
# Values mirror FFuelVehicleSpec.Colors in FuelTypesInternal.h (custom colours, index 4..7).
CARS = {
    'DuneReaper': {
        'src': (1.00, 0.19, 0.018),
        'targets': [
            (0.10, 0.24, 0.62),  # RALLY NAVY
            (0.55, 0.16, 0.55),  # PLUM VIOLET
            (0.82, 0.55, 0.10),  # DESERT GOLD
            (0.16, 0.30, 0.20),  # OLIVE BRONZE
        ],
    },
    'RidgeBreaker': {
        'src': (0.55, 0.025, 0.018),
        'targets': [
            (0.12, 0.38, 0.34),  # FOREST TEAL
            (0.72, 0.72, 0.70),  # STONE SILVER
            (0.36, 0.18, 0.08),  # RUST BROWN
            (0.30, 0.30, 0.36),  # SLATE GRAPHITE
        ],
    },
    'SandViper': {
        'src': (0.95, 0.62, 0.015),
        'targets': [
            (0.16, 0.16, 0.20),  # MIDNIGHT BLUE
            (0.48, 0.10, 0.10),  # RACING CRIMSON
            (0.20, 0.42, 0.62),  # GLACIER CYAN
            (0.50, 0.42, 0.18),  # BRONZE SAND
        ],
    },
}


def recolor(src_rgb, src_paint, target):
    """Re-tint paint pixels toward target; preserve per-pixel shading relative to the source paint."""
    arr = src_rgb.astype(np.float32) / 255.0
    r, g, b = arr[..., 0], arr[..., 1], arr[..., 2]
    mx = arr.max(axis=2)
    mn = arr.min(axis=2)
    sat = mx - mn
    # Paint mask: bright enough and reasonably saturated; dark trim / glass / lamps stay as-is.
    mask = (mx > 0.30) & (sat > 0.12)
    src_luma = float(0.2126 * src_paint[0] + 0.7152 * src_paint[1] + 0.0722 * src_paint[2])
    src_luma = max(src_luma, 0.05)
    tgt_luma = float(0.2126 * target[0] + 0.7152 * target[1] + 0.0722 * target[2])
    tgt_luma = max(tgt_luma, 0.05)
    # Preserve the source shading ratio, then map onto the target colour's luminance.
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
    ratio = np.clip(luma / src_luma, 0.0, 1.6)
    for ch, t in enumerate(target):
        new_ch = t * ratio * (src_luma / tgt_luma)
        arr[..., ch] = np.where(mask, np.clip(new_ch, 0.0, 1.0), arr[..., ch])
    return (arr * 255.0 + 0.5).astype(np.uint8)


def main():
    made = 0
    for key, cfg in CARS.items():
        src_path = os.path.join(TEXDIR, 'T_Car%s_BC_0.png' % key)
        if not os.path.exists(src_path):
            print('  MISSING SOURCE %s' % src_path)
            continue
        img = Image.open(src_path).convert('RGB')
        src = np.asarray(img)
        for idx, target in enumerate(cfg['targets']):
            out_idx = 4 + idx
            out = recolor(src, cfg['src'], target)
            out_path = os.path.join(TEXDIR, 'T_Car%s_BC_%d.png' % (key, out_idx))
            Image.fromarray(out, mode='RGB').save(out_path)
            print('  wrote %s' % os.path.basename(out_path))
            made += 1
    print('P72 livery variants written: %d' % made)


if __name__ == '__main__':
    main()
