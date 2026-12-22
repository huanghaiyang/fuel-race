"""Download Copernicus DEM GLO-30 Public tiles for the Sinai 40 km x 40 km playable window.

Data: Copernicus DEM GLO-30 Public (COG GeoTIFF, 1 arcsec / ~30 m)
  https://copernicus-dem-30m.s3.amazonaws.com/Copernicus_DSM_COG_10_<Nxx>_00_<Exxx>_00_DEM/...
License / attribution:
  (c) DLR e.V. 2010-2018 / (c) Airbus Defence and Space GmbH 2014-2018,
  provided under COPERNICUS by the European Union and ESA.
Raw tiles are cached in RawAssets/DEM/Sinai/tiles/ (under the project, never on C:).

Run: python Tools/fetch_sinai_dem.py
"""
import json
import os
import sys
import time
import urllib.request
from datetime import datetime, timezone

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai')
TILES_DIR = os.path.join(OUT, 'tiles')
UA = {'User-Agent': 'FuelRace-SinaiDEMFetcher/1.0 (reproducible game asset pipeline)'}

# 40 km x 40 km window on the Gulf of Suez coast of the Sinai Peninsula (Ras Sudr / El Tor road area).
# Aspect corrected at the window centre latitude (~29.36 N: 1 deg lon = 97.1 km, 1 deg lat = 110.8 km).
# The DEM is rotated 180 deg by Tools/prepare_sinai_dem.py so that, like the game map, land sits NE and the
# Red Sea / Gulf of Suez shelf sits SW. Local origin (0,0) lands ~3 km inland from the real coastline.
WINDOW = {
    'name': 'sinai_gulf_of_suez_ras_sudr_40km',
    'lon_min': 32.3690, 'lon_max': 32.7770,
    'lat_min': 29.1690, 'lat_max': 29.5300,
    'center_lon': 32.5730, 'center_lat': 29.3495,
    'width_km': 40.0, 'height_km': 40.0,
}
BASE = 'https://copernicus-dem-30m.s3.amazonaws.com'


def tile_name(lat, lon):
    ns = 'N' if lat >= 0 else 'S'
    ew = 'E' if lon >= 0 else 'W'
    return 'Copernicus_DSM_COG_10_%s%02d_00_%s%03d_00_DEM' % (ns, abs(lat), ew, abs(lon))


def tiles_for_window(w):
    out = []
    for lat in range(int(w['lat_min'] // 1), int(w['lat_max'] // 1) + 1):
        for lon in range(int(w['lon_min'] // 1), int(w['lon_max'] // 1) + 1):
            out.append((lat, lon))
    return out


def download(url, dst, retries=3, optional=False):
    if os.path.exists(dst) and os.path.getsize(dst) > 1024:
        print('cached', os.path.basename(dst), os.path.getsize(dst), flush=True)
        return True
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    for k in range(retries):
        try:
            req = urllib.request.Request(url, headers=UA)
            with urllib.request.urlopen(req, timeout=600) as r, open(dst + '.part', 'wb') as f:
                while True:
                    buf = r.read(1 << 20)
                    if not buf:
                        break
                    f.write(buf)
            os.replace(dst + '.part', dst)
            print('downloaded', os.path.basename(dst), os.path.getsize(dst), flush=True)
            return True
        except urllib.error.HTTPError as e:
            if e.code == 404 and optional:
                print('optional 404', os.path.basename(dst), flush=True)
                return False
            print('retry %d %s: %s' % (k + 1, url, e), flush=True)
            time.sleep(2 + k * 2)
        except Exception as e:  # noqa
            print('retry %d %s: %s' % (k + 1, url, e), flush=True)
            time.sleep(2 + k * 2)
    return False


def main():
    os.makedirs(TILES_DIR, exist_ok=True)
    w = WINDOW
    manifest = {
        'source': 'Copernicus DEM GLO-30 Public (COG GeoTIFF, 30 m / 1 arcsec)',
        'base_url': BASE,
        'license': '(c) DLR e.V. 2010-2018 / (c) Airbus Defence and Space GmbH 2014-2018, provided under COPERNICUS by the European Union and ESA.',
        'download_date': datetime.now(timezone.utc).strftime('%Y-%m-%d'),
        'window': w,
        'crs': 'EPSG:4326 (WGS84 lon/lat)',
        'tiles': [],
    }
    ok = 0
    for lat, lon in tiles_for_window(w):
        tn = tile_name(lat, lon)
        dem_url = '%s/%s/%s.tif' % (BASE, tn, tn)
        dem_dst = os.path.join(TILES_DIR, tn + '.tif')
        a = download(dem_url, dem_dst)
        rec = {'tile': tn, 'url': dem_url, 'file': 'tiles/' + tn + '.tif', 'ok': bool(a), 'aux': {}}
        if a:
            ok += 1
        # AUXFILES: EDM (editing mask), WBM (water body mask), FLM, HEM
        for aux in ('EDM', 'WBM', 'FLM', 'HEM'):
            an = '%s_%s' % (tn, aux)
            aux_url = '%s/%s/AUXFILES/%s.tif' % (BASE, tn, an)
            aux_dst = os.path.join(TILES_DIR, an + '.tif')
            b = download(aux_url, aux_dst, retries=1, optional=True)
            rec['aux'][aux] = {'url': aux_url, 'file': 'tiles/' + an + '.tif', 'ok': bool(b)}
        manifest['tiles'].append(rec)
    manifest['downloaded_tiles'] = ok
    with open(os.path.join(OUT, 'dem_manifest_download.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print('DONE tiles ok=%d manifest=%s' % (ok, os.path.join(OUT, 'dem_manifest_download.json')), flush=True)


if __name__ == '__main__':
    main()