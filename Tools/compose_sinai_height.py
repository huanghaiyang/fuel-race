"""Stitch the 4x4 Gaea DEM tiles, add real coastline/shelf + dunes, grade the route corridor,
and export the 4097^2 height field plus 7-layer splat masks for the 40 km x 40 km Sinai map.

Pipeline (reproducible):
  1. Tools/fetch_sinai_dem.py       Copernicus GLO-30 Public tile download
  2. Tools/prepare_sinai_dem.py     40 km window -> 4097^2 DEM (rotated: land NE / sea SW)
  3. Tools/gaea/build_sinai_tiles.py 4x4 tiles with 96 px (~940 m) overlap -> Gaea .terrain
  4. Gaea.Swarm.exe loop             TileEroded / TileRidges / TileDunes per tile
  5. this script                     cosine-feather stitch + composition + splat export

Outputs:
  Content/Data/SinaiHeight.bin      FSHR v2: int32 cm, 4097^2, step 976.5625 cm
  RawAssets/Textures/Sinai/SinaiSplatA.png  2049^2 RGBA: R=Dune G=Coast B=Canyon A=Wadi
  RawAssets/Textures/Sinai/SinaiSplatB.png  2049^2 RGBA: R=Salt G=Gravel B=Rubble A=unused
  RawAssets/DEM/Sinai/splats/layer_*.png     7 grayscale masks (documentation / inspection)
  .tmp/gaea_test/final_hillshade_40km.png    global hillshade for seam inspection
  RawAssets/DEM/Sinai/compose_manifest.json
Run: PYTHONPATH=.deps python Tools/compose_sinai_height.py
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, '.deps'))
sys.path.insert(0, os.path.join(ROOT, 'Tools'))
sys.path.insert(0, os.path.join(ROOT, 'Tools', 'gaea'))
import numpy as np                       # noqa: E402
from PIL import Image                    # noqa: E402
from scipy.ndimage import distance_transform_edt, gaussian_filter  # noqa: E402
from scipy.spatial import cKDTree        # noqa: E402
from sinai_events import route_samples_for, EVENTS, stage_lengths_m  # noqa: E402

N = 4097
HALF_M = 20000.0
STEP = 2.0 * HALF_M / (N - 1)            # 9.765625 m
DEM_NORM_MAX_M = 1200.0
GAEA_BUILD = r'D:\GaeaWork\Builds'
TILE_DIR = os.path.join(ROOT, 'ArtSource', 'Gaea', 'tiles')
SPLAT_N = 2049


def ss(a, b, x):
    t = np.clip((x - a) / (b - a + 1e-9), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def noise_img(cells, seed):
    rng = np.random.default_rng(seed)
    g = rng.random((cells, cells)).astype(np.float32)
    return np.asarray(Image.fromarray(g, mode='F').resize((N, N), Image.BICUBIC), np.float32)


def latest_build_dir(tile_id):
    """P22: Gaea.Swarm writes a new numbered sub-folder (001, 002, ...) per run. Use the LATEST build:
    the old hard-coded '001' was a stale run built from an earlier tile input, which flattened the high tiles
    (e.g. r0_c2 450 m -> 104 m) and made the 0.65-erosion blend shave mountain peaks."""
    base = os.path.join(GAEA_BUILD, 'SinaiTile_' + tile_id)
    subs = sorted([d for d in os.listdir(base) if os.path.isdir(os.path.join(base, d)) and d.isdigit()], key=int)
    if not subs:
        raise RuntimeError('no Gaea build folder under ' + base)
    return os.path.join(base, subs[-1])


def stitch_channel(name, decode):
    acc = np.zeros((N, N), np.float32)
    wsum = np.zeros((N, N), np.float32)
    meta = json.load(open(os.path.join(TILE_DIR, 'tile_meta.json'), encoding='utf-8'))
    for t in meta['tiles']:
        x0, y0, x1, y1 = t['crop_px_global']
        p = os.path.join(latest_build_dir(t['id']), name + '_Out.png')
        im = Image.open(p)
        a = np.asarray(im, np.float32) / 65535.0
        if a.shape != (y1 - y0, x1 - x0):
            a = np.asarray(Image.fromarray(a, mode='F').resize((x1 - x0, y1 - y0), Image.BILINEAR), np.float32)
        H, W = y1 - y0, x1 - x0
        yy = np.arange(H, dtype=np.float32)[:, None]
        xx = np.arange(W, dtype=np.float32)[None, :]
        over = float(meta['overlap_px'])
        wl = np.ones((1, W), np.float32) if x0 == 0 else np.clip(xx / over, 0, 1)
        wr = np.ones((1, W), np.float32) if x1 == N else np.clip((W - 1 - xx) / over, 0, 1)
        wt = np.ones((H, 1), np.float32) if y0 == 0 else np.clip(yy / over, 0, 1)
        wb = np.ones((H, 1), np.float32) if y1 == N else np.clip((H - 1 - yy) / over, 0, 1)
        w = (wl * wr * wt * wb).astype(np.float32)
        w = w * w * (3.0 - 2.0 * w)
        acc[y0:y1, x0:x1] += decode(a) * w
        wsum[y0:y1, x0:x1] += w
    return acc / np.maximum(wsum, 1e-6)


def main():
    meta = json.load(open(os.path.join(TILE_DIR, 'tile_meta.json'), encoding='utf-8'))
    dem_npy = os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'SinaiDEM_rot_2049.npy')
    dem = np.load(dem_npy).astype(np.float32)
    if dem.shape != (N, N):
        raise RuntimeError('DEM shape %s expected 4097^2' % (dem.shape,))
    print('DEM loaded', dem.shape, 'min/max/mean', dem.min(), dem.max(), dem.mean(), flush=True)

    print('stitching Gaea tiles (16 tiles, cosine feather overlap)...', flush=True)
    ero = stitch_channel('TileEroded', lambda a: a * DEM_NORM_MAX_M)
    # P22: the Gaea tile inputs were clipped at DEM_NORM_MAX_M (1200 m) before erosion, so a peak above 1200 m was
    # eroded as a flat plateau; lift the erosion result by the same overflow so the 0.65 blend keeps the real summit.
    over_clip = dem > (DEM_NORM_MAX_M - 1.0)
    if np.any(over_clip):
        ero[over_clip] += (dem[over_clip] - DEM_NORM_MAX_M)
        print('erosion overflow compensation on %d px (max dem %.1f m)' % (int(over_clip.sum()), float(dem.max())), flush=True)
    ridges = stitch_channel('TileRidges', lambda a: a)
    dunes = stitch_channel('TileDunes', lambda a: a)
    print('stitched: ero mean %.2f, ridge mean/std %.3f/%.3f, dune mean/std %.3f/%.3f' % (
        ero.mean(), ridges.mean(), ridges.std(), dunes.mean(), dunes.std()), flush=True)

    lx = np.linspace(-HALF_M, HALF_M, N, dtype=np.float32)[None, :]
    ly = np.linspace(-HALF_M, HALF_M, N, dtype=np.float32)[:, None]

    # ---------------- real land / sea mask + bathymetry from the DEM coastline ----------------
    raw_land = dem > 0.04
    # route footprint: all 4 Sinai events (multi-event corridor cut/fill), primary stage classes from Event 0
    EV9 = sorted(EVENTS.keys())
    ev_pts = {e: route_samples_for(e, 16) for e in EV9}
    pts, st = ev_pts[0]
    all_pts = np.concatenate([ev_pts[e][0] for e in EV9], 0).astype(np.float32)
    all_st = np.concatenate([ev_pts[e][1] for e in EV9]).astype(np.int16)
    # P22: per-sample surface theme code (each event carries a per-stage theme list in sinai_events.EVENTS)
    TH_CODES = {'dune': 0, 'coast': 1, 'canyon': 2, 'wadi': 3, 'salt': 4, 'gravel': 5, 'rubble': 6, 'city': 7}
    th_list = []
    th_code_list = []
    for e in EV9:
        p_e, s_e = ev_pts[e]
        th_e = EVENTS[e].get('themes') or ['dune'] * (int(s_e.max()) + 1)
        th_list.append(np.array(th_e)[np.clip(s_e, 0, len(th_e) - 1)])
        th_code_list.append(np.array([TH_CODES.get(t, 0) for t in th_e], np.int16)[np.clip(s_e, 0, len(th_e) - 1)])
    all_th = np.concatenate(th_list)
    all_thc = np.concatenate(th_code_list)
    tree = cKDTree(all_pts)
    for e in EV9:
        lens, tot = stage_lengths_m(e)
        print('Event %d %-18s %2d stages %5.2f km : %s' % (
            e, EVENTS[e]['name'], len(lens), tot / 1000.0, ' '.join('%.2f' % (x / 1000.0) for x in lens)), flush=True)
    print('route samples total', len(all_pts), 'stages', np.unique(st), flush=True)
    Dall = np.empty((N, N), np.float32)
    Sidx = np.empty((N, N), np.int16)
    Thidx = np.empty((N, N), np.int16)
    flat_xy = np.stack([lx.repeat(N, 0).ravel(), ly.repeat(N, 1).ravel()], 1)
    for k in range(0, len(flat_xy), 1 << 21):
        d, i = tree.query(flat_xy[k:k + (1 << 21)], workers=-1)
        Dall.ravel()[k:k + (1 << 21)] = d.astype(np.float32)
        ii = i
        # stage / theme class comes from whichever event owns the nearest sample (counts are per-event)
        cat = np.concatenate([ev_pts[e][1] for e in EV9]).astype(np.int16)
        Sidx.ravel()[k:k + (1 << 21)] = cat[ii]
        Thidx.ravel()[k:k + (1 << 21)] = all_thc[ii]
    land = raw_land | (Dall < 60.0)
    land = gaussian_filter(land.astype(np.float32), 1.2) > 0.5
    dist_land = distance_transform_edt(land).astype(np.float32) * STEP     # distance to sea for land px
    dist_sea = distance_transform_edt(~land).astype(np.float32) * STEP    # distance to shore for sea px
    slope_dem = np.hypot(*np.gradient(dem, STEP)).astype(np.float32)

    # ---------------- composition: DEM + Gaea erosion + Gaea dune chains / barchan hummocks ----------------
    Hraw = dem + 0.65 * (ero - dem)                                        # Gaea hydraulic erosion on real relief
    mean_r, std_r = float(ridges.mean()), max(float(ridges.std()), 1e-4)
    mean_d, std_d = float(dunes.mean()), max(float(dunes.std()), 1e-4)
    rn = (ridges - mean_r) / std_r
    dn = (dunes - mean_d) / std_d
    n_lo = noise_img(36, 4411)       # ~1.1 km patches
    n_mid = noise_img(110, 4412)     # ~360 m patches
    n_hi = noise_img(320, 4413)      # ~125 m
    n_reg = noise_img(75, 4414)

    lowland = ss(120.0, 12.0, dem) * ss(0.16, 0.05, slope_dem)
    near_dune = (Thidx == 0).astype(np.float32)
    near_avoid = ((Thidx == 4) | (Thidx == 7)).astype(np.float32)   # salt / city themed stages
    near_dune = gaussian_filter(near_dune, 5.0)
    near_avoid = gaussian_filter(near_avoid, 5.0)
    dune_mask = np.clip(lowland * (0.30 + 0.70 * n_lo) * ss(260.0, 40.0, dist_land) + 0.75 * near_dune, 0.0, 1.0)
    # avoid smoothing the salt pan / city core around salt + city themed stages
    dune_mask *= (1.0 - 0.85 * ss(480.0, 160.0, Dall) * np.clip(near_avoid * 2.0, 0.0, 1.0))
    ridge_amp = (6.5 + 17.0 * near_dune) * dune_mask
    cres_amp = (4.5 + 8.0 * near_dune) * dune_mask
    dune_h = rn * ridge_amp + dn * cres_amp
    # wind ripples in the near-dune zones (~55 m wavelength, 1.3 m amplitude, resolved by corridor mesh)
    ripple = np.sin((lx * 0.87 + ly * 0.49) * (2 * np.pi / 55.0) + 6.0 * n_mid) * (0.9 + 0.5 * n_hi)
    dune_h += ripple * (1.6 * near_dune * dune_mask)
    Hraw = Hraw + dune_h

    # ---------------- real coastline sea floor + land clamp ----------------
    sea_depth = 1.0 + 26.0 * (1.0 - np.exp(-dist_sea / 2400.0)) + 11.0 * (1.0 - np.exp(-dist_sea / 12000.0))
    sea_depth = np.minimum(sea_depth, 42.0)
    H = Hraw.copy()
    H[~land] = -sea_depth[~land]
    land_lift = 1.4 + 1.1 * ss(0.0, 320.0, dist_land)
    H[land] = np.maximum(H[land], land_lift[land])

    # ---------------- route corridor cut/fill: every Sinai event (10+10+4+8 = 32 stages) ----------------
    hw = 9.5
    yy, xx = np.where(Dall < (hw + 166.0))
    qxy = np.stack([lx[0, xx], ly[yy, 0]], 1).astype(np.float32)
    corridor_stats = {}
    for e in EV9:
        rpts, rst = ev_pts[e]
        rpts = rpts.astype(np.float32)
        ix = np.clip(np.rint((rpts[:, 0] + HALF_M) / STEP).astype(int), 0, N - 1)
        iy = np.clip(np.rint((rpts[:, 1] + HALF_M) / STEP).astype(int), 0, N - 1)
        rz = np.maximum(H[iy, ix], 2.4).astype(np.float64)
        seg = np.linalg.norm(np.diff(rpts, axis=0), axis=1)
        # Smooth along the route (±4 samples ≈ ±200 m) so the ribbon irons out DEM noise while still following the
        # real relief (hard grade clamps carved 100 m deep black trenches through the mountains — never do that).
        rzm = rz.copy()
        for _ in range(2):
            tmp = rzm.copy()
            for k in range(len(rzm)):
                a, b = max(0, k - 2), min(len(rzm), k + 3)
                tmp[k] = np.median(rzm[a:b])
            rzm = tmp
        # light average pass to kill median staircase steps
        for _ in range(2):
            tmp = rzm.copy()
            for k in range(1, len(rzm) - 1):
                tmp[k] = 0.25 * rzm[k - 1] + 0.5 * rzm[k] + 0.25 * rzm[k + 1]
            rzm = tmp
        tk = cKDTree(rpts)
        d, i = tk.query(qxy, workers=-1)
        sel = d < (hw + 164.0)
        if not np.any(sel):
            continue
        zt = rzm[i[sel]]
        t = np.ones_like(d[sel], dtype=np.float32)  # P0: corridor cut/fill disabled (it carved deep shadow trenches); road ribbon drapes the real DEM
        H[yy[sel], xx[sel]] = np.where(t < 0.999, zt * (1.0 - t) + H[yy[sel], xx[sel]] * t, H[yy[sel], xx[sel]])
        low = t < 0.05
        if np.any(low):
            H[yy[sel][low], xx[sel][low]] = np.maximum(H[yy[sel][low], xx[sel][low]], 2.2)
        corridor_stats[str(e)] = {'stages': int(rst.max()) + 1, 'samples': int(len(rpts)),
                                  'length_km': float(seg.sum() / 1000.0),
                                  'z_min_m': float(rzm.min()), 'z_max_m': float(rzm.max())}
        print('  corridor E%d graded: %.2f km z %.1f..%.1f m (pts %d)' % (
            e, seg.sum() / 1000.0, rzm.min(), rzm.max(), len(rpts)), flush=True)

    # ---------------- final height bin (FSHR v2, int32 cm, 4097^2) ----------------
    hcm = np.rint(np.clip(H, -4000.0, 3000.0) * 100.0).astype(np.int32)
    out_bin = os.path.join(ROOT, 'Content', 'Data', 'SinaiHeight.bin')
    with open(out_bin, 'wb') as f:
        f.write(b'FSHR')
        f.write(np.array([2, N], np.int32).tobytes())
        f.write(np.float32(STEP * 100.0).tobytes())
        f.write(hcm.reshape(-1).tobytes())
    land_z = hcm[land].astype(np.float32) / 100.0
    print('wrote %s (%d bytes) height %.2f..%.2f m; land %.2f..%.2f m mean %.2f; sea%% %.1f' % (
        out_bin, os.path.getsize(out_bin), hcm.min() / 100.0, hcm.max() / 100.0,
        land_z.min(), land_z.max(), land_z.mean(), float((~land).mean()) * 100.0), flush=True)

    # ---------------- splat masks at 2049 (7 layers, natural noise-warped transitions) ----------------
    print('building 7-layer splats at %d^2...' % SPLAT_N, flush=True)
    def down(a):
        return np.asarray(Image.fromarray(a.astype(np.float32), mode='F').resize((SPLAT_N, SPLAT_N), Image.BILINEAR), np.float32)
    lx2v = lx.ravel(); ly2v = ly.ravel()
    gx2, gy2 = np.meshgrid(np.linspace(-HALF_M, HALF_M, SPLAT_N, dtype=np.float32),
                           np.linspace(-HALF_M, HALF_M, SPLAT_N, dtype=np.float32))
    flat2 = np.stack([gx2.ravel(), gy2.ravel()], 1)
    D2 = np.empty((SPLAT_N, SPLAT_N), np.float32)
    S2 = np.empty((SPLAT_N, SPLAT_N), np.int16)
    for k in range(0, len(flat2), 1 << 20):
        d, i = tree.query(flat2[k:k + (1 << 20)], workers=-1)
        D2.ravel()[k:k + (1 << 20)] = d.astype(np.float32)
        S2.ravel()[k:k + (1 << 20)] = all_st[i].astype(np.int16)
    # P22: per-theme exact distance (union over every route sample of that theme across all events)
    theme_idx = {}
    for th_name in ('dune', 'coast', 'canyon', 'wadi', 'salt', 'gravel', 'rubble'):
        idx = np.where(all_th == th_name)[0]
        theme_idx[th_name] = cKDTree(all_pts[idx]) if len(idx) else None
        print('theme %-7s samples %d' % (th_name, len(idx)), flush=True)

    def theme_dist(th_name):
        tk = theme_idx.get(th_name)
        if tk is None:
            return np.full((SPLAT_N, SPLAT_N), 1e6, np.float32)
        out = np.full((SPLAT_N, SPLAT_N), 1e6, np.float32)
        for q in range(0, len(flat2), 1 << 20):
            d, _ = tk.query(flat2[q:q + (1 << 20)], workers=-1)
            out.ravel()[q:q + (1 << 20)] = d.astype(np.float32)
        return out
    dem2 = down(dem); land2 = down(land.astype(np.float32)) > 0.5
    dl2 = down(dist_land); slope2 = down(slope_dem); H2 = down(H)
    n_lo2 = down(n_lo); n_mid2 = down(n_mid); n_hi2 = down(n_hi); n_reg2 = down(n_reg)
    # multi-scale noise warp (10-30 m transition + 100-250 m organic lobes)
    wx = (down(noise_img(70, 5521)) - 0.5) * 170.0 + (down(noise_img(260, 5522)) - 0.5) * 42.0
    wy = (down(noise_img(70, 5523)) - 0.5) * 170.0 + (down(noise_img(260, 5524)) - 0.5) * 42.0
    def dwarp(d):
        return np.hypot(gx2 + wx - 0.0, gy2 + wy - 0.0) if False else d + (wx * 0.6 + wy * 0.4)
    Dth = {th_name: theme_dist(th_name) for th_name in theme_idx}

    def tmask(th_name, r0, r1):
        return ss(r1, r0, Dth[th_name] + wx * 0.65 + wy * 0.35)

    w_deep = down(dune_mask)
    wDune = np.clip(w_deep * (0.72 + 0.28 * n_lo2) * ss(200.0, 30.0, dl2), 0, 1)
    wDune = np.clip(np.maximum(wDune, tmask('dune', 40, 300) * (0.82 + 0.18 * n_mid2)), 0, 1)
    wCoast = np.clip(ss(260.0, 15.0, dl2) * (0.70 + 0.30 * n_mid2) * land2 + tmask('coast', 20, 160), 0, 1)
    wCanyon = np.clip(tmask('canyon', 25, 240) * (0.75 + 0.25 * n_mid2) +
                      0.55 * ss(0.16, 0.30, slope2) * ss(55.0, 90.0, dem2) * (0.6 + 0.4 * n_lo2), 0, 1)
    wWadi = np.clip(tmask('wadi', 20, 190) * (0.78 + 0.22 * n_mid2), 0, 1)
    wSalt = np.clip(tmask('salt', 30, 250) * (0.80 + 0.20 * n_mid2) +
                    0.65 * ss(0.05, 0.012, slope2) * np.exp(-(dl2 / 520.0) ** 2) * ss(5.0, 1.0, dem2) * (0.55 + 0.45 * n_reg2) * land2, 0, 1)
    wGravel = np.clip(tmask('gravel', 25, 230) * (0.75 + 0.25 * n_mid2) +
                      ss(0.58, 0.78, n_reg2) * ss(110.0, 25.0, dem2) * ss(0.18, 0.08, slope2) * 0.35, 0, 1)
    wRubble = np.clip(ss(0.10, 0.25, slope2) * (0.60 + 0.40 * n_lo2) +
                      tmask('rubble', 25, 220) * (0.75 + 0.25 * n_mid2) * 0.85, 0, 1)
    weights = [wDune, wCoast, wCanyon, wWadi, wSalt, wGravel, wRubble]
    ssum = np.sum(weights, axis=0)
    k = np.minimum(1.0, 0.94 / np.maximum(ssum, 1e-6))
    weights = [np.clip(w * k, 0, 1) for w in weights]
    tex_dir = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
    os.makedirs(os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'splats'), exist_ok=True)
    names = ['Dune', 'Coast', 'Canyon', 'Wadi', 'Salt', 'Gravel', 'Rubble']
    for nm, w in zip(names, weights):
        Image.fromarray((np.clip(w, 0, 1) * 255.0 + 0.5).astype(np.uint8)).save(
            os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'splats', 'layer_%s.png' % nm))
    def pack(a, b, c, d):
        return Image.fromarray(np.stack([np.clip(x, 0, 1) * 255.0 + 0.5 for x in (a, b, c, d)], -1).astype(np.uint8), 'RGBA')
    pack(*weights[0:4]).save(os.path.join(tex_dir, 'SinaiSplatA.png'))
    pack(weights[4], weights[5], weights[6], np.ones_like(weights[0])).save(os.path.join(tex_dir, 'SinaiSplatB.png'))
    print('wrote SinaiSplatA/B.png and 7 grayscale layers', flush=True)

    # ---------------- hillshade preview (seam check) ----------------
    Hsm = gaussian_filter(H, 0.8)
    gy, gx = np.gradient(Hsm, STEP)
    sh = np.clip((0.60 - gx * 0.72 + gy * 0.55) * 255.0, 0, 255).astype(np.uint8)
    rgb = np.stack([sh, sh, sh], -1)
    rgb[~land] = np.stack([np.clip(18 + 20 * np.exp(-dist_sea / 2500), 0, 80),
                           np.clip(64 + 50 * np.exp(-dist_sea / 2500), 0, 160),
                           np.clip(118 + 40 * np.exp(-dist_sea / 2500), 0, 180)], -1)[~land].astype(np.uint8)
    os.makedirs(os.path.join(ROOT, '.tmp', 'gaea_test'), exist_ok=True)
    Image.fromarray(rgb).resize((1400, 1400), Image.LANCZOS).save(os.path.join(ROOT, '.tmp', 'gaea_test', 'final_hillshade_40km.png'))
    Image.fromarray(rgb).resize((900, 900), Image.LANCZOS).save(os.path.join(ROOT, '.tmp', 'gaea_test', 'final_hillshade_small.png'))

    manifest = {
        'date': '2026-12-22',
        'grid': N, 'step_m': STEP, 'step_cm': STEP * 100.0, 'extent_m': 40000.0,
        'height_bin': {'file': 'Content/Data/SinaiHeight.bin', 'format': 'FSHR v2 int32 cm',
                       'min_m': float(hcm.min()) / 100.0, 'max_m': float(hcm.max()) / 100.0,
                       'land_mean_m': float(land_z.mean()), 'sea_fraction': float((~land).mean())},
        'dem': json.load(open(os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'dem_manifest.json'), encoding='utf-8')),
        'gaea_tiles': {'grid': '4x4', 'core_km': 10.0, 'overlap_px_global': meta['overlap_px'],
                       'overlap_m': meta['overlap_px'] * STEP, 'tiles_built': 16,
                       'outputs': ['TileEroded', 'TileRidges', 'TileDunes']},
        'splats': {'size': SPLAT_N, 'packing': 'A: R=Dune G=Coast B=Canyon A=Wadi; B: R=Salt G=Gravel B=Rubble A=unused',
                   'grayscale_dir': 'RawAssets/DEM/Sinai/splats/'},
        'statistics': {'dune_amp_max_m': float(np.abs(dune_h).max()), 'sea_depth_max_m': float(sea_depth.max())},
        'events': {str(e): {'name': EVENTS[e]['name'], 'stages': len(EVENTS[e]['gates']),
                            'controls_local_m': EVENTS[e]['ctrl'], 'gate_controls': EVENTS[e]['gates'],
                            'stage_themes': EVENTS[e].get('themes'),
                            'corridor': corridor_stats.get(str(e), {})} for e in EV9},
        'corridor_policy': {'half_width_m': hw, 'blend_inner_m': hw + 10.0, 'blend_outer_m': hw + 72.0,
                            'longitudinal_smooth_m': 200, 'max_grade': 0.30, 'min_height_m': 2.2},
    }
    with open(os.path.join(ROOT, 'RawAssets', 'DEM', 'Sinai', 'compose_manifest.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print('DONE compose', flush=True)


if __name__ == '__main__':
    main()