"""P20: build height maps for every PBR texture set in the project (data layer).

Sources, in order of preference:
  1. Poly Haven CC0 Displacement maps (RawAssets/PolyHaven/Displacement/<id>_disp_2k.png, Tools/fetch_polyhaven_disp.py)
     -> used for the 14 terrain layers, rock face, the 7 Poly Haven model sets and the 5 building wall sets.
  2. Normal-map integration (Frankot-Chellappa, FFT) for every set that has no shipped displacement map:
     the 52 FH scatter sets, vehicles, wheels, Sculta prop sets, road strips, grain, namaqualand_cliff_01.
     The sign is auto-fixed so raised texels are the brighter ones (corr(height, albedo luminance) > 0).

Outputs (8-bit grayscale PNG, name = <texture set>_H.png next to the set):
  RawAssets/Textures/Sinai/T_PH_<..>_H.png / T_Sinai_<..>_H.png / T_FH_<..>_diff_H.png
  RawAssets/Textures/Vehicles/T_Car<..>_H.png, RawAssets/Textures/Wheels/T_Wheel<..>_H.png,
  RawAssets/Textures/Props/T_Prop_<..>_H.png
  RawAssets/Textures/Sinai/T_SinaiHeightAtlas.png   4096^2 = 4x4 cells of 1024^2 (1 sampler for M_SinaiTerrain)
  RawAssets/Textures/Sinai/T_SinaiHeightAtlas.json  cell table shared with Tools/upgrade_terrain_material.py

Run:  <blender python> Tools/build_height_maps.py [--force]
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, '.deps'))
import numpy as np            # noqa: E402
from PIL import Image         # noqa: E402

RT = os.path.join(ROOT, 'RawAssets', 'Textures')
SINAI = os.path.join(RT, 'Sinai')
DISP = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Displacement')
FORCE = '--force' in sys.argv

# Terrain layer table: same order as Tools/upgrade_terrain_material.py LAYERS (primary, secondary).
TERRAIN = [
    ('T_PH_DuneSand', 'aerial_sand'),
    ('T_PH_SandRipples', 'sand_03'),
    ('T_PH_CoastSand', 'coast_sand_01'),
    ('T_PH_FineSand', 'coast_sand_03'),
    ('T_PH_CanyonFloor', 'cracked_red_ground'),
    ('T_PH_SandstoneStrata', 'old_sandstone_02'),
    ('T_Sinai_WadiMud', 'mud_cracked_dry_riverbed_002'),
    ('T_PH_CrackedMud', 'brown_mud_dry'),
    ('T_Sinai_SaltPan', 'mud_cracked_dry_03'),
    ('T_PH_SaltCrust', 'dry_mud_field_001'),
    ('T_Sinai_GravelField', 'rocks_ground_01'),
    ('T_PH_Gravel2', 'gravel_floor_02'),
    ('T_PH_Rubble', 'rubble'),
    ('T_PH_Rubble2', 'rocky_trail'),
]
ROCK = ('T_PH_RockFace', 'rock_face_03')
GRAIN = 'T_Sinai_Grain'

# (target set name, source diff/normal raw in RawAssets/Textures/<subdir>, poly haven disp id or None)
MODEL_SETS = [
    ('T_PH_Boulder1_diff', 'Sinai/T_PH_Boulder1_diff', 'namaqualand_boulder_02'),
    ('T_PH_Boulder2_diff', 'Sinai/T_PH_Boulder2_diff', 'namaqualand_boulder_03'),
    ('T_PH_Boulder3_diff', 'Sinai/T_PH_Boulder3_diff', 'namaqualand_boulder_04'),
    ('T_PH_Boulder4_diff', 'Sinai/T_PH_Boulder4_diff', 'namaqualand_boulder_05'),
    ('T_PH_Boulder5_diff', 'Sinai/T_PH_Boulder5_diff', 'namaqualand_boulder_06'),
    ('T_PH_Cliff01_diff', 'Sinai/T_PH_Cliff01_diff', None),
    ('T_PH_Cliff02_diff', 'Sinai/T_PH_Cliff02_diff', 'namaqualand_cliff_02'),
]
WALL_SETS = [
    ('T_Sinai_WallPlaster', 'beige_wall_002'),
    ('T_Sinai_WallTerracotta', 'red_plaster_weathered'),
    ('T_Sinai_WallWhite', 'plastered_wall'),
    ('T_Sinai_WallSandstone', 'large_sandstone_blocks'),
    ('T_Sinai_WallConcrete', 'concrete_wall_004'),
]
VEHICLE_SETS = ['T_CarDuneReaper', 'T_CarRidgeBreaker', 'T_CarSandViper']
WHEEL_SETS = ['T_WheelDune', 'T_WheelRidge', 'T_WheelViper']
PROP_SETS = ['T_Prop_Concrete', 'T_Prop_Fabric', 'T_Prop_LightLens', 'T_Prop_MetalGalv',
             'T_Prop_PaintWorn', 'T_Prop_Rubber', 'T_Prop_RustWorn']
ROAD_SETS = ['T_Sinai_RoadSS%d' % i for i in range(1, 11)]

ATLAS_CELL = 1024
ATLAS_GRID = 4
ATLAS_CELLS = []  # (label, texture set) in cell order


def log(m):
    print(m, flush=True)


def find(*cands):
    for c in cands:
        if c and os.path.exists(c):
            return c
    return None


def load_u8(path, size=None):
    im = Image.open(path)
    if im.mode in ('I;16', 'I;16B', 'I;16L', 'I', 'F'):
        a = np.asarray(im).astype(np.float32)
        mx = float(a.max()) if a.size else 255.0
        a = a / (65535.0 if mx > 255.0 else 255.0)
        u8 = (np.clip(a, 0, 1) * 255.0 + 0.5).astype(np.uint8)
        im = Image.fromarray(u8).convert('L')
    else:
        im = im.convert('RGB')
    if size and (im.size[0] != size[0] or im.size[1] != size[1]):
        im = im.resize(size, Image.LANCZOS)
    return im


def disp01(ph_id, size, min_range=0.08):
    """Poly Haven displacement -> float32 0..1 at size (percentile-stretched).
    Returns None when the map carries almost no dynamic range relative to its bit depth
    (the model-bake displacements of namaqualand_* are flat 16-bit plates; the caller then
    falls back to normal integration, which keeps a usable relief scale)."""
    p = find(os.path.join(DISP, ph_id + '_disp_2k.png'), os.path.join(DISP, ph_id + '_disp_2k.jpg'))
    if not p:
        return None
    raw = np.asarray(Image.open(p))
    full = 65535.0 if raw.max() > 255 else 255.0
    if raw.ndim == 3:
        raw = raw[..., 0]
    lo, hi = np.percentile(raw.astype(np.float32), [1.0, 99.0])
    if (hi - lo) / full < min_range:
        log('  disp %s flat (range %.1f%% of full) -> normal integration' % (ph_id, 100.0 * (hi - lo) / full))
        return None
    im = load_u8(p, size).convert('L')
    a = np.asarray(im, np.float32) / 255.0
    lo, hi = np.percentile(a, [1.0, 99.0])
    a = np.clip((a - lo) / max(hi - lo, 1e-4), 0.0, 1.0)
    return a


def lum_of(path, size):
    if not path or not os.path.exists(path):
        return None
    im = Image.open(path).convert('RGB')
    if im.size != size:
        im = im.resize(size, Image.LANCZOS)
    a = np.asarray(im, np.float32) / 255.0
    return a @ np.array([0.299, 0.587, 0.114], np.float32)


def integrate_normal(npath, size, gsign=-1.0):
    """Frankot-Chellappa integration of a tangent normal map -> zero-mean float height.
    gsign=-1: DirectX (green = +v down, UE convention); gsign=+1: OpenGL style (green up)."""
    im = Image.open(npath).convert('RGB').resize(size, Image.LANCZOS)
    n = np.asarray(im, np.float32) / 127.5 - 1.0
    nx, ny, nz = n[..., 0], n[..., 1], np.maximum(n[..., 2], 0.12)
    p = -nx / nz
    q = gsign * ny / nz
    H, W = p.shape
    kx = (2.0 * np.pi * np.fft.fftfreq(W)).astype(np.float32)[None, :]
    ky = (2.0 * np.pi * np.fft.fftfreq(H)).astype(np.float32)[:, None]
    F = np.fft.fft2(p)
    G = np.fft.fft2(q)
    den = kx * kx + ky * ky
    den[0, 0] = 1.0
    Hf = (-1j * kx * F - 1j * ky * G) / den
    Hf[0, 0] = 0.0
    h = np.fft.ifft2(Hf).real.astype(np.float32)
    return h


def fft01(h, sigma_clip=2.6):
    h = h - np.median(h)
    s = float(h.std()) + 1e-6
    return np.clip(0.5 + h / (2.0 * sigma_clip * s), 0.0, 1.0).astype(np.float32)


def corr(a, b):
    if a is None or b is None:
        return 0.0
    a = a.ravel()[::7].astype(np.float64)
    b = b.ravel()[::7].astype(np.float64)
    a = a - a.mean(); b = b - b.mean()
    d = (a.std() * b.std())
    return float((a * b).mean() / d) if d > 1e-9 else 0.0


def save_h(path, a01):
    u8 = (np.clip(a01, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray(u8).convert('L').save(path, optimize=False)


def build_synth(name, out_path, npath, diff_path, size, tag):
    if not FORCE and os.path.exists(out_path):
        return np.asarray(Image.open(out_path).convert('L'), np.float32) / 255.0
    lum = lum_of(diff_path, size)
    h_dx = integrate_normal(npath, size, -1.0)
    c_dx = corr(h_dx, lum)
    h, c, conv = h_dx, c_dx, 'DX'
    if lum is not None:
        h_gl = integrate_normal(npath, size, +1.0)
        c_gl = corr(h_gl, lum)
        if abs(c_gl) > abs(c_dx) + 0.02:
            h, c, conv = h_gl, c_gl, 'GL'
    if c < 0:
        h = -h
    a = fft01(h)
    save_h(out_path, a)
    log('H %-10s %-30s conv=%s <- normal %s  %s  corr=%+.2f' % (tag, name, conv, os.path.basename(npath), size, abs(c)))
    return a


def build_from_disp(name, out_path, ph_id, size, tag, diff_path=None):
    if not FORCE and os.path.exists(out_path):
        return np.asarray(Image.open(out_path).convert('L'), np.float32) / 255.0
    a = disp01(ph_id, size)
    if a is None:
        log('NO DISP for %s -> fallback to normal integration' % ph_id)
        return None
    save_h(out_path, a)
    log('H %-28s %s <- disp %s  %s  mean=%.3f std=%.3f corr=%+.2f' % (tag, name, ph_id, size, a.mean(), a.std(), corr(a, lum_of(diff_path, size))))
    return a


def main():
    cells = {}
    # ---- 1) terrain layers (1024^2) ----
    for name, pid in TERRAIN:
        out = os.path.join(SINAI, name + '_H.png')
        a = build_from_disp(name, out, pid, (ATLAS_CELL, ATLAS_CELL), 'terrain', find(os.path.join(SINAI, name + '.png')))
        if a is None:
            a = build_synth(name, out, os.path.join(SINAI, name + '_N.png'), find(os.path.join(SINAI, name + '.png')), (ATLAS_CELL, ATLAS_CELL), 'terrain')
        cells[name] = a
    # rock + grain
    a = build_from_disp(ROCK[0], os.path.join(SINAI, ROCK[0] + '_H.png'), ROCK[1], (ATLAS_CELL, ATLAS_CELL), 'terrain', os.path.join(SINAI, ROCK[0] + '.png'))
    cells[ROCK[0]] = a
    cells[GRAIN] = build_synth(GRAIN, os.path.join(SINAI, GRAIN + '_H.png'), os.path.join(SINAI, GRAIN + '_N.png'), os.path.join(SINAI, GRAIN + '.png'), (512, 512), 'terrain')

    # ---- atlas (4x4 cells, row-major) ----
    order = []
    for name, _ in TERRAIN:
        order.append(name)             # already stored primary, secondary, primary, secondary ... in LAYERS order
    order.append(ROCK[0])
    order.append(GRAIN)
    assert len(order) == ATLAS_GRID * ATLAS_GRID, len(order)
    atlas = np.zeros((ATLAS_CELL * ATLAS_GRID, ATLAS_CELL * ATLAS_GRID), np.float32)
    table = {}
    for i, name in enumerate(order):
        a = cells[name]
        im = Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)).convert('L')
        if im.size != (ATLAS_CELL, ATLAS_CELL):
            im = im.resize((ATLAS_CELL, ATLAS_CELL), Image.LANCZOS)
        r, c = i // ATLAS_GRID, i % ATLAS_GRID
        atlas[r * ATLAS_CELL:(r + 1) * ATLAS_CELL, c * ATLAS_CELL:(c + 1) * ATLAS_CELL] = np.asarray(im, np.float32) / 255.0
        table[name] = [c, r]
    apng = os.path.join(SINAI, 'T_SinaiHeightAtlas.png')
    save_h(apng, atlas)
    with open(os.path.join(SINAI, 'T_SinaiHeightAtlas.json'), 'w') as f:
        json.dump({'cell': ATLAS_CELL, 'grid': ATLAS_GRID, 'cells': table, 'order': order}, f, indent=1)
    log('ATLAS %s %dx%d cells=%d' % (apng, ATLAS_CELL * ATLAS_GRID, ATLAS_CELL * ATLAS_GRID, len(table)))
    del atlas

    # ---- 2) Poly Haven model sets (1024^2) ----
    for name, stem, pid in MODEL_SETS:
        out = os.path.join(SINAI, name + '_H.png')
        n = os.path.join(RT, stem + '_N.png')
        d = find(os.path.join(RT, stem + '.png'), os.path.join(RT, stem + '.jpg'))
        a = build_from_disp(name, out, pid, (1024, 1024), 'ph-model', d) if pid else None
        if a is None:
            build_synth(name, out, n, d, (1024, 1024), 'ph-model')

    # ---- 3) building wall sets ----
    for name, pid in WALL_SETS:
        im = Image.open(os.path.join(DISP, pid + '_disp_2k.png'))
        w, h = im.size
        s = 1024.0 / float(max(w, h))
        size = (max(8, int(round(w * s))), max(8, int(round(h * s))))
        out = os.path.join(SINAI, name + '_H.png')
        build_from_disp(name, out, pid, size, 'wall')

    # ---- 4) FH scatter sets (52) from their normal maps ----
    fh = sorted(set(f[:-len('_diff_N.png')] for f in os.listdir(SINAI) if f.startswith('T_FH_') and f.endswith('_diff_N.png')))
    for stem in fh:
        n = os.path.join(SINAI, stem + '_diff_N.png')
        out = os.path.join(SINAI, stem + '_diff_H.png')
        d = find(os.path.join(SINAI, stem + '_diff.jpg'), os.path.join(SINAI, stem + '_diff.png'), os.path.join(SINAI, stem + '_diff1.jpg'))
        build_synth(stem + '_diff', out, n, d, (1024, 1024), 'fh')
    log('FH sets: %d' % len(fh))

    # ---- 5) roads ----
    for name in ROAD_SETS:
        n = os.path.join(SINAI, name + '_N.png')
        out = os.path.join(SINAI, name + '_H.png')
        im = Image.open(n)
        size = (im.size[0] // 2, im.size[1] // 2)
        build_synth(name, out, n, os.path.join(SINAI, name + '.png'), size, 'road')

    # ---- 6) vehicles ----
    for name in VEHICLE_SETS:
        n = os.path.join(RT, 'Vehicles', name + '_N.png')
        out = os.path.join(RT, 'Vehicles', name + '_H.png')
        build_synth(name, out, n, os.path.join(RT, 'Vehicles', name + '_BC_0.png'), (1024, 1024), 'vehicle')

    # ---- 7) wheels ----
    for name in WHEEL_SETS:
        n = os.path.join(RT, 'Wheels', name + '_N.png')
        out = os.path.join(RT, 'Wheels', name + '_H.png')
        build_synth(name, out, n, os.path.join(RT, 'Wheels', name + '_BC.png'), (512, 512), 'wheel')

    # ---- 8) Sculta prop material sets ----
    for name in PROP_SETS:
        n = os.path.join(RT, 'Props', name + '_N.png')
        out = os.path.join(RT, 'Props', name + '_H.png')
        if os.path.exists(n):
            build_synth(name, out, n, os.path.join(RT, 'Props', name + '.png'), (512, 512), 'prop')
        else:
            log('MISSING prop normal ' + n)
    log('ALL DONE')


if __name__ == '__main__':
    main()