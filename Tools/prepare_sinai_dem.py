"""Crop, rotate and resample the Copernicus GLO-30 DEM window to the 40 km game grid (2049 x 2049).

Outputs (all inside the project):
  RawAssets/DEM/Sinai/SinaiDEM_rot_2049.npy     float32 metres, row 0 = south, col 0 = west (game orientation)
  RawAssets/DEM/Sinai/SinaiDEM_norm_2049.png    16-bit normalised (0..65535 -> 0..DEM_NORM_MAX_M)
  RawAssets/DEM/Sinai/dem_manifest.json         full provenance / window / CRS / min-max / licence
  Tools/gaea/DEM_Base.png                       16-bit heightfield input for the Gaea 40 km graph
  .tmp/dem_final_preview.png                    hillshade check

The real window (Gulf of Suez coast near Ras Sudr) is rotated 180 degrees so land is NE and sea is SW,
matching the existing game map orientation (local +x east, +y north; origin = window centre).

Run: PYTHONPATH=.deps python Tools/prepare_sinai_dem.py
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, '.deps'))
sys.path.insert(0, os.path.join(ROOT, 'Tools'))
import numpy as np                       # noqa: E402
import rasterio                          # noqa: E402
from rasterio.windows import from_bounds  # noqa: E402
from rasterio.warp import reproject, Resampling  # noqa: E402
from PIL import Image                    # noqa: E402

from fetch_sinai_dem import WINDOW, tile_name, tiles_for_window, BASE, TILES_DIR  # noqa: E402

DEM_DIR = os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai')
GAEA_DIR = os.path.join(ROOT, 'Tools', 'gaea')
N = 4097
DEM_NORM_MAX_M = 1200.0   # Copernicus elevation range 0..1200 m maps to 0..65535 in Gaea input


def load_window():
    w = WINDOW
    tiles = tiles_for_window(w)
    lats = [t[0] for t in tiles]
    lons = [t[1] for t in tiles]
    lat0, lat1 = min(lats), max(lats) + 1
    lon0, lon1 = min(lons), max(lons) + 1
    dst_transform = rasterio.transform.from_bounds(lon0, lat0, lon1, lat1, 3600, 3600)
    acc = np.zeros((3600, 3600), np.float32)
    for lat, lon in tiles:
        tn = tile_name(lat, lon)
        p = os.path.join(TILES_DIR, tn + '.tif')
        if not os.path.exists(p):
            raise FileNotFoundError(p + ' - run Tools/fetch_sinai_dem.py first')
        with rasterio.open(p) as ds:
            src = np.zeros((3600, 3600), np.float32)
            reproject(source=rasterio.band(ds, 1), destination=src,
                      src_transform=ds.transform, src_crs=ds.crs,
                      dst_transform=dst_transform, dst_crs='EPSG:4326',
                      resampling=Resampling.bilinear, src_nodata=None, dst_nodata=0)
            acc = np.maximum(acc, src)
    # crop exact window from the 1 arcsec mosaic
    x0 = (w['lon_min'] - lon0) / (lon1 - lon0) * 3600
    x1 = (w['lon_max'] - lon0) / (lon1 - lon0) * 3600
    y0 = (lat1 - w['lat_max']) / (lat1 - lat0) * 3600
    y1 = (lat1 - w['lat_min']) / (lat1 - lat0) * 3600
    # sample via PIL to our game grid (rows south->north), then rotate 180 (land SW -> NE)
    crop = Image.fromarray(acc, mode='F').crop((int(round(x0)), int(round(y0)), int(round(x1)), int(round(y1))))
    # PIL rows are north->south; game grid rows are south->north
    arr_ns = np.asarray(crop.resize((N, N), Image.BILINEAR), np.float32)[::-1]
    arr_rot = arr_ns[::-1, ::-1].copy()     # rotate 180: sea SW, land NE
    return arr_rot, (lon0, lat0, lon1, lat1), [tile_name(*t) for t in tiles]


def main():
    os.makedirs(DEM_DIR, exist_ok=True)
    os.makedirs(GAEA_DIR, exist_ok=True)
    h, mosaic_bounds, tile_names = load_window()
    # treat Copernicus sea zeros as sea level; keep tiny negatives clamped to -1 m
    h = np.where(h < 0.0, -1.0, h).astype(np.float32)
    print('DEM window %s shape=%s min=%.2f max=%.2f mean=%.2f sea%%=%.1f' % (
        WINDOW['name'], h.shape, h.min(), h.max(), h.mean(), float((h <= 0.01).mean()) * 100.0), flush=True)

    np.save(os.path.join(DEM_DIR, 'SinaiDEM_rot_2049.npy'), h)
    q = np.rint(np.clip(h / DEM_NORM_MAX_M, 0.0, 1.0) * 65535.0).astype(np.uint16)
    Image.fromarray(q).save(os.path.join(DEM_DIR, 'SinaiDEM_norm_2049.png'))
    Image.fromarray(q).save(os.path.join(GAEA_DIR, 'DEM_Base.png'))

    # hillshade preview (same orientation as the game)
    gy, gx = np.gradient(h, 19.53125)
    sh = np.clip((0.62 - gx * 0.70 + gy * 0.55) * 255.0, 0, 255).astype(np.uint8)
    rgb = np.stack([sh, sh, sh], -1)
    rgb[h <= 0.01] = (25, 70, 125)
    os.makedirs(os.path.join(ROOT, '.tmp'), exist_ok=True)
    Image.fromarray(rgb).resize((900, 900), Image.LANCZOS).save(os.path.join(ROOT, '.tmp', 'dem_final_preview.png'))

    manifest = {
        'source': 'Copernicus DEM GLO-30 Public (COG GeoTIFF, 30 m / 1 arcsec)',
        'provider': 'Copernicus DEM via AWS Open Data (copernicus-dem-30m S3)',
        'base_url': BASE,
        'license_attribution': '(c) DLR e.V. 2010-2018 / (c) Airbus Defence and Space GmbH 2014-2018, provided under COPERNICUS by the European Union and ESA.',
        'download_date': json.load(open(os.path.join(DEM_DIR, 'dem_manifest_download.json'), encoding='utf-8')).get('download_date'),
        'tiles': [{'name': t, 'url': '%s/%s/%s.tif' % (BASE, t, t)} for t in tile_names],
        'window_lonlat': {
            'lon_min': WINDOW['lon_min'], 'lon_max': WINDOW['lon_max'],
            'lat_min': WINDOW['lat_min'], 'lat_max': WINDOW['lat_max'],
        },
        'window_name': WINDOW['name'],
        'rotate_180_for_game_orientation': True,
        'orientation': 'row 0 = south, col 0 = west; land NE, Gulf of Suez / Red Sea sea SW; origin = window centre',
        'crs_source': 'EPSG:4326 (WGS84)',
        'crs_game': 'local tangent plane, 1 unit = 1 m, +x east, +y north, origin at window centre (29.3605 N, 32.5850 E)',
        'resolution_arcsec': 1.0,
        'resolution_ground_m': 30.0,
        'game_grid': {'size': N, 'step_m': 40000.0 / (N - 1), 'extent_km': 40.0},
        'elevation_m': {
            'min': float(h.min()), 'max': float(h.max()), 'mean': float(h.mean()),
            'sea_fraction': float((h <= 0.01).mean()),
            'p1_p50_p99': [float(x) for x in np.percentile(h, [1, 50, 99])],
        },
        'norm_png': {'file': 'SinaiDEM_norm_2049.png', 'dtype': 'uint16', 'max_m': DEM_NORM_MAX_M},
        'note': 'Sea cells are Copernicus 0 m ocean; bathymetry / turquoise shelf is synthesised from the real coastline in compose_sinai_height.py.',
    }
    with open(os.path.join(DEM_DIR, 'dem_manifest.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print('wrote', os.path.join(DEM_DIR, 'dem_manifest.json'), flush=True)


if __name__ == '__main__':
    main()