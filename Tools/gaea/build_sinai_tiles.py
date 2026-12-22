"""Gaea 2.3 tiled 40 km Sinai pipeline — prepare 4x4 tile inputs + .terrain graphs.

The 40 km Copernicus DEM is split into 4x4 core tiles of 10 km (1024 px on the 4097 grid).
Every tile is cropped with a 96 px (~940 m, ~9.4%) overlap margin on all sides, resampled to
1024 x 1024 for Gaea, processed by the SAME graph/parameters/seed and stitched back by
Tools/compose_sinai_height.py:

  401 File(TileDEM.png)  -> exported TileEroded
  402 Erosion2(DEM)      -> exported TileErosion (hydraulic gullies / wadi washes)
  403 Ridge anisotropic  -> exported TileRidges  (linear dune chains)
  404 DuneSea            -> exported TileDunes   (barchan / crescent dune hummocks)

Run: python Tools/gaea/build_sinai_tiles.py
Then build every saved .terrain (Gaea.Swarm.exe; see Tools/gaea/build_tiles.ps1).
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, '.deps'))
import numpy as np               # noqa: E402
from PIL import Image            # noqa: E402
from gaea_json import GaeaProject  # noqa: E402

N = 4097
GRID = 4
CORE = 1024           # 10 km core tile in global pixels (stride)
OVER = 96             # ~940 m overlap each side (~9.4% of a tile)
GAEA_RES = 1024       # Gaea builds 1024 x 1024 per tile (10.5 m/px after overlap)
DEM_NORM_MAX_M = 1200.0
TILE_DIR = os.path.join(ROOT, 'ArtSource', 'Gaea', 'tiles')
IN_DIR = os.path.join(ROOT, '.tmp', 'gaea_tiles', 'input')
DEM_NPY = os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'SinaiDEM_rot_2049.npy')


def main():
    os.makedirs(TILE_DIR, exist_ok=True)
    os.makedirs(IN_DIR, exist_ok=True)
    # the 4097 DEM npy is written by prepare_sinai_dem.py with the same filename prefix
    dem_npy = os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'SinaiDEM_rot_4097.npy')
    if not os.path.exists(dem_npy):
        # fall back to the 2049 npy name if the script was run before the 4097 upgrade
        dem_npy = DEM_NPY
    h = np.load(dem_npy)
    if h.shape != (N, N):
        raise RuntimeError('DEM grid %s != %d' % (h.shape, N))
    meta = {'grid': GRID, 'core_px': CORE, 'overlap_px': OVER, 'global_px': N,
            'ground_m_per_px': 40000.0 / (N - 1), 'garea_res': GAEA_RES, 'tiles': []}
    for r in range(GRID):
        for c in range(GRID):
            y0 = max(0, r * CORE - OVER)
            y1 = min(N, (r + 1) * CORE + OVER + (1 if r == GRID - 1 else 0))
            x0 = max(0, c * CORE - OVER)
            x1 = min(N, (c + 1) * CORE + OVER + (1 if c == GRID - 1 else 0))
            crop = h[y0:y1, x0:x1]
            # normalise to 16-bit for Gaea's heightfield File input
            q = np.rint(np.clip(crop / DEM_NORM_MAX_M, 0.0, 1.0) * 65535.0).astype(np.uint16)
            png_path = os.path.join(IN_DIR, 'tile_r%d_c%d.png' % (r, c))
            Image.fromarray(q).resize((GAEA_RES, GAEA_RES), Image.BILINEAR).save(png_path)
            p = GaeaProject(os.path.join(HERE, 'envelope.terrain'))
            p.node(401, 'File', {'FileName': png_path.replace('\\', '/'), 'RelativePath': False, 'IsRGB': False},
                   export={'Filename': 'TileDEM', 'Format': 'PNG16'}, pos=(0, 0))
            p.node(402, 'Erosion2', {
                'Duration': 0.28, 'Downcutting': 0.40, 'ErosionScale': 110.0, 'Seed': 8102,
                'Shape': 0.62, 'ShapeSharpness': 0.55, 'ShapeDetailScale': 0.5,
                'SuspendedLoadDischargeAmount': 0.22, 'CoarseSedimentsDischargeAmount': 0.32,
                'BedLoadDischargeAmount': 0.18, 'DepositionBoost': 0.08, 'Version': 2,
            }, inputs={'In': (401, 'Out')}, primary_in_type='PrimaryIn, Required',
                export={'Filename': 'TileEroded', 'Format': 'PNG16'}, pos=(1, 0))
            # Anisotropic Ridge = parallel linear dune chains, same direction/seed in every tile.
            p.node(403, 'Ridge', {
                'Scale': 0.34, 'Height': 0.35, 'Definition': 0.25, 'Seed': 9102,
                'ScaleX': 0.10, 'ScaleY': 3.2,
            }, export={'Filename': 'TileRidges', 'Format': 'PNG16'}, pos=(0, 1))
            p.node(404, 'DuneSea', {
                'Scale': 0.38, 'DuneType': 'B', 'Chaos': 'Medium', 'Undulation': 'Medium',
                'Direction': 38, 'Height': 0.48, 'Softness': 7, 'Sharpness': 0.86, 'Seed': 7711,
            }, export={'Filename': 'TileDunes', 'Format': 'PNG16'}, pos=(0, 2))
            tp = os.path.join(TILE_DIR, 'SinaiTile_r%d_c%d.terrain' % (r, c))
            p.save(tp, resolution=GAEA_RES, bake=GAEA_RES)
            meta['tiles'].append({
                'id': 'r%d_c%d' % (r, c), 'row': r, 'col': c,
                'core_px': [x0 + (c * CORE - x0), y0 + (r * CORE - y0), x1 - (c * CORE - x0), y1 - (r * CORE - y0)],
                'crop_px_global': [x0, y0, x1, y1], 'overlap_px': OVER,
                'terrain': os.path.relpath(tp, ROOT).replace('\\', '/'),
                'height_png16_max_m': DEM_NORM_MAX_M,
            })
            print('tile r%d_c%d crop[%d:%d,%d:%d] %dx%d' % (r, c, x0, x1, y0, y1, x1 - x0, y1 - y0), flush=True)
    with open(os.path.join(TILE_DIR, 'tile_meta.json'), 'w', encoding='utf-8') as f:
        json.dump(meta, f, indent=2)
    print('wrote', len(meta['tiles']), 'terrains under', TILE_DIR)


if __name__ == '__main__':
    main()