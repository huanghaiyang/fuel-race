"""Build the Sinai ground / road textures from Poly Haven CC0 photo textures (4K).
Run:  <blender python> Tools/build_ph_textures.py
Inputs : RawAssets/PolyHaven/Textures/<id>_diff_{4k,2k}.jpg / <id>_nor_dx_{4k,2k}.jpg
         RawAssets/PolyHaven/Models/<id>/<id>_diff_{4k,2k}.jpg / <id>_nor_dx_{4k,2k}.jpg
Outputs: RawAssets/Textures/Sinai/T_*.png  (albedo PNG 4096^2 / 4096x2048; normal maps end with _N, 4096^2 / 2048x1024)
         RawAssets/Meshes/SM_PH_*.fbx      (copies of the Poly Haven model FBX files)

v6 (2026-12-20): every albedo + normal map is built natively at 4K from the 4K CC0 photo sources.
  * ground tiles      4096^2 BC + 4096^2 N
  * Poly Haven layers 4096^2 BC + 4096^2 N
  * scanned models    T_PH_*_diff 4096^2 + T_PH_*_diff_N 4096^2
  * road strips       4096x2048 BC (24 m along x full width -> ~170 px/m) + 2048x1024 N (normal maps for SS1..SS10)
"""
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, '.deps'))
import numpy as np            # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

PHT = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
PHM = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Models')
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
MESH = os.path.join(ROOT, 'RawAssets', 'Meshes')
os.makedirs(OUT, exist_ok=True)
os.makedirs(MESH, exist_ok=True)

TILE = 4096           # tiling ground / cliff / PH texture size
ROAD_W, ROAD_H = 4096, 2048   # road strip albedo (U along = 24 m, V across = full road width)
ROAD_NW, ROAD_NH = 2048, 1024  # road strip normal maps (2K)


def _pick(folder, stem, res_pref=('4k', '2k')):
    for res in res_pref:
        p = os.path.join(folder, '%s_%s.jpg' % (stem, res))
        if os.path.exists(p):
            return p
    raise FileNotFoundError('%s_4k/2k.jpg not found in %s' % (stem, folder))


def load_diff(tid):
    return Image.open(_pick(PHT, tid + '_diff')).convert('RGB')


def load_nor(tid):
    return Image.open(_pick(PHT, tid + '_nor_dx')).convert('RGB')


def arr(im):
    return np.asarray(im, np.float32) / 255.0


def save(name, a):
    a = np.clip(a, 0.0, 1.0)
    Image.fromarray((a * 255.0 + 0.5).astype(np.uint8)).save(os.path.join(OUT, name + '.png'), optimize=False)


def save_im(name, im):
    im.save(os.path.join(OUT, name + '.png'), optimize=False)


def mean_rgb(a):
    return a[::4, ::4].reshape(-1, 3).mean(axis=0)


def tint_to(a, target):
    """Per-channel gain so the texture mean lands on target (0..255 tuple)."""
    m = mean_rgb(a)
    gain = (np.array(target, np.float32) / 255.0) / np.maximum(m, 1e-3)
    return np.clip(a * gain[None, None, :], 0.0, 1.0)


def desat(a, t):
    lum = (a * np.array([0.299, 0.587, 0.114], np.float32)).sum(axis=2, keepdims=True)
    return a * (1.0 - t) + lum * t


def stats(name, a):
    m = mean_rgb(a) * 255.0
    print('%-28s %s mean=(%.0f,%.0f,%.0f) min=%.2f max=%.2f' % (name, a.shape[:2], m[0], m[1], m[2], a.min(), a.max()), flush=True)


def fit(im, size=TILE):
    if im.size == (size, size):
        return im
    return im.resize((size, size), Image.LANCZOS)


# --------------------------------------------------------------------------- ground / cliff tiling textures (4096^2)
def build_tiles():
    # 1) Terrain grain: neutral luminance sand ripples (multiplied by vertex colours in M_SinaiTerrain)
    a = arr(fit(load_diff('aerial_sand')))
    lum = (a * np.array([0.299, 0.587, 0.114], np.float32)).sum(axis=2)
    v = 0.82 * lum / max(float(lum.mean()), 1e-3)
    v = np.clip(v, 0.0, 1.0)
    # v7: make the sand grain periodic (wrap-blend) and re-derive the normal map from it, otherwise the
    # non-tileable photo crop shows 16 m grid seams across the dunes (checkerboard artefact).
    from fix_grain_seamless import make_seamless, normal_from_height
    v = make_seamless(v.astype(np.float32))
    g = np.dstack([v, v, v])
    save('T_Sinai_Grain', g); stats('T_Sinai_Grain', g)
    del a, lum, g
    save_im('T_Sinai_Grain_N', Image.fromarray(normal_from_height(v, 1.8), 'RGB'))
    del v

    # 2) Red sandstone cliff (layered orange rock) for cliff / mesa / spire / boulder modules
    a = arr(fit(load_diff('cliff_side')))
    a = tint_to(a, (188, 108, 62))
    save('T_Sinai_Cliff', a); stats('T_Sinai_Cliff', a)
    del a
    save_im('T_Sinai_Cliff_N', fit(load_nor('cliff_side')))

    # 3) SS5 wadi cracked mud
    a = tint_to(arr(fit(load_diff('mud_cracked_dry_riverbed_002'))), (176, 138, 100))
    save('T_Sinai_WadiMud', a); stats('T_Sinai_WadiMud', a)
    del a
    save_im('T_Sinai_WadiMud_N', fit(load_nor('mud_cracked_dry_riverbed_002')))

    # 4) SS6 salt pan: pale polygon-cracked crust (desaturated + lifted)
    a = arr(fit(load_diff('mud_cracked_dry_03')))
    a = desat(a, 0.72)
    a = tint_to(a, (226, 222, 210))
    a = np.clip((a - 0.5) * 0.85 + 0.5, 0, 1)  # soften the crack contrast so the pan reads as bright salt crust
    save('T_Sinai_SaltPan', a); stats('T_Sinai_SaltPan', a)
    del a
    save_im('T_Sinai_SaltPan_N', fit(load_nor('mud_cracked_dry_03')))

    # 5) SS9 gravel field: pale stones in grit
    a = tint_to(arr(fit(load_diff('rocks_ground_01'))), (126, 122, 116))
    save('T_Sinai_GravelField', a); stats('T_Sinai_GravelField', a)
    del a
    save_im('T_Sinai_GravelField_N', fit(load_nor('rocks_ground_01')))

    # 6) SS10 city paving: sandstone-coloured brick pavers
    a = tint_to(arr(fit(load_diff('concrete_pavers_02'))), (176, 150, 116))
    save('T_Sinai_CityPaving', a); stats('T_Sinai_CityPaving', a)
    del a
    save_im('T_Sinai_CityPaving_N', fit(load_nor('concrete_pavers_02')))

    # 7) Overlay textures for the dune stages / coast / canyon floor / alternate rock face (all 4K)
    a = tint_to(arr(fit(load_diff('aerial_sand'))), (214, 150, 82))
    save('T_PH_DuneSand', a); stats('T_PH_DuneSand', a)
    del a
    save_im('T_PH_DuneSand_N', fit(load_nor('aerial_sand')))

    a = tint_to(arr(fit(load_diff('coast_sand_01'))), (198, 174, 138))
    save('T_PH_CoastSand', a); stats('T_PH_CoastSand', a)
    del a
    save_im('T_PH_CoastSand_N', fit(load_nor('coast_sand_01')))

    a = tint_to(arr(fit(load_diff('cracked_red_ground'))), (158, 96, 64))
    save('T_PH_CanyonFloor', a); stats('T_PH_CanyonFloor', a)
    del a
    save_im('T_PH_CanyonFloor_N', fit(load_nor('cracked_red_ground')))

    a = arr(fit(load_diff('rock_face_03')))
    save('T_PH_RockFace', a); stats('T_PH_RockFace', a)
    del a
    save_im('T_PH_RockFace_N', fit(load_nor('rock_face_03')))

    a = tint_to(arr(fit(load_diff('rubble'))), (120, 116, 110))
    save('T_PH_Rubble', a); stats('T_PH_Rubble', a)
    del a
    save_im('T_PH_Rubble_N', fit(load_nor('rubble')))


# --------------------------------------------------------------------------- road strips (U along road = 24 m, V across)
def tile_to_canvas(im, nx_along, ny_across):
    """Tile a seamless square texture onto a ROAD_W x ROAD_H canvas (nx tiles along U=24 m, ny tiles across V)."""
    w = max(1, int(round(float(ROAD_W) / nx_along)))
    h = max(1, int(round(float(ROAD_H) / ny_across)))
    t = np.asarray(im.resize((w, h), Image.LANCZOS), np.float32) / 255.0
    out = np.empty((ROAD_H, ROAD_W, 3), np.float32)
    for iy in range(0, ROAD_H, h):
        for ix in range(0, ROAD_W, w):
            hh = min(h, ROAD_H - iy); ww = min(w, ROAD_W - ix)
            out[iy:iy + hh, ix:ix + ww] = t[:hh, :ww]
    return out


def ruts(v, centers=(0.30, 0.70), w=0.06):
    v = v[:, None]
    m = np.zeros_like(v + 0.0)
    for c in centers:
        d = (v - c) / w
        m += np.exp(-d * d)
    return np.clip(m[:, 0], 0, 1)


def mix(a, col, t):
    t = np.asarray(t, np.float32)
    if t.ndim == 1:
        t = np.repeat(t[:, None], a.shape[1], axis=1)
    return a * (1.0 - t[..., None]) + np.array(col, np.float32) / 255.0 * t[..., None]


def build_roads():
    W_ALONG = 24.0
    H, W = ROAD_H, ROAD_W
    yy = (np.arange(H, dtype=np.float32) + 0.5) / float(H)
    xx = (np.arange(W, dtype=np.float32) + 0.5) / float(W)

    specs = {
        # P3: SS1 is a desert stage - packed sand/gravel track with wheel ruts, no asphalt, no painted lane lines.
        1: dict(tex='aerial_sand', cov=15.0, W=12.0, target=(198, 150, 96), edge=(224, 182, 122), ruts=(0.30, 0.70), rut=0.20, streak=0.14),
        2: dict(tex='aerial_sand', cov=15.0, W=10.0, target=(220, 150, 82), edge=(236, 172, 96), ruts=(0.30, 0.70), rut=0.15, streak=0.12),
        3: dict(tex='rocky_trail', cov=2.0, W=8.4, target=(166, 98, 64), edge=(198, 134, 94), ruts=(0.30, 0.70), rut=0.20),
        4: dict(tex='coast_sand_01', cov=15.0, W=9.0, target=(196, 172, 136), edge=(222, 206, 176), ruts=(0.30, 0.70), rut=0.17, streak=0.12),
        5: dict(tex='mud_cracked_dry_riverbed_002', cov=2.0, W=11.0, target=(176, 140, 102), edge=(206, 178, 138), ruts=(0.26, 0.74), rut=0.16),
        6: dict(tex='mud_cracked_dry_03', cov=1.5, W=10.0, target=(230, 226, 214), salt=True),
        7: dict(tex='rocky_trail', cov=2.0, W=9.0, target=(150, 138, 122), edge=(192, 180, 160), ruts=(0.30, 0.70), rut=0.22),
        8: dict(tex='aerial_sand', cov=15.0, W=10.0, target=(226, 174, 86), edge=(238, 196, 110), ruts=(0.30, 0.70), rut=0.14, arcs=True),
        9: dict(tex='rocks_ground_01', cov=2.0, W=11.0, target=(118, 114, 108), edge=(150, 146, 140), ruts=(0.30, 0.70), rut=0.24),
        10: dict(tex='asphalt_04', cov=4.04, W=17.0, target=(92, 92, 95), marks='ss10'),
    }
    _only = os.environ.get('PH_ROADS', '').strip()
    _only = set(int(x) for x in _only.split(',') if x.strip()) if _only else None
    for k, sp in specs.items():
        if _only is not None and k not in _only:
            continue
        cov, Wspec = sp['cov'], sp['W']
        nx = max(1, int(round(W_ALONG / cov)))
        ny = max(1, int(round(Wspec / cov)))
        diff_im = load_diff(sp['tex'])
        nor_im = load_nor(sp['tex'])
        print('road SS%d  src=%s(%s) tiles=%dx%d  bulge=%s' % (k, sp['tex'], diff_im.size[0], nx, ny, sp.get('marks', '-')), flush=True)
        col = tile_to_canvas(diff_im, nx, ny)
        if sp.get('target') is not None:
            col = tint_to(col, sp['target'])
        if sp.get('salt'):
            col = desat(col, 0.72)
            col = tint_to(col, sp['target'])
            col = np.clip((col - 0.5) * 0.85 + 0.5, 0, 1)
        nrm = tile_to_canvas(nor_im, nx, ny)

        if sp.get('marks') == 'ss1':
            # dark worn asphalt with dust edges, solid edge lines + 3-dash centre line (dash period 8 m @ 24 m tile)
            col = col * 0.98
            dust = np.exp(-(np.minimum(yy, 1 - yy) / 0.055) ** 2) * (0.55 + 0.45 * np.random.default_rng(3105).random(H).astype(np.float32))
            col = mix(col, (186, 150, 105), 0.45 * dust)
            col = np.clip(col, 0, 1)
            im = Image.fromarray((col * 255 + 0.5).astype(np.uint8)); d = ImageDraw.Draw(im)
            paint = (228, 226, 216)
            ew = 52
            d.rectangle([0, 100, W, 100 + ew], fill=paint)
            d.rectangle([0, 1944 - ew, W, 1944], fill=paint)
            cw = 44
            for j in range(3):
                x0 = int((j / 3.0 + 0.01) * W); x1 = x0 + int(0.15 * W)
                d.rectangle([x0, 1024 - cw // 2, x1, 1024 + cw // 2], fill=paint)
            col = arr(im)
            del im
            # worn paint noise at 4K
            wear = np.random.default_rng(3106).random((H // 2, W // 2)).astype(np.float32)
            wear = np.asarray(Image.fromarray((wear * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255.0
            col = np.clip(col * (0.93 + 0.07 * wear[..., None]), 0, 1)
        elif sp.get('marks') == 'ss10':
            dust = np.exp(-(np.minimum(yy, 1 - yy) / 0.035) ** 2)
            col = mix(col, (196, 170, 130), 0.42 * dust)
            col = np.clip(col, 0, 1)
            im = Image.fromarray((col * 255 + 0.5).astype(np.uint8)); d = ImageDraw.Draw(im)
            paint = (232, 230, 222)
            ew = 40
            d.rectangle([0, 76, W, 76 + ew], fill=paint)
            d.rectangle([0, 1964 - ew, W, 1964], fill=paint)
            cw = 40
            for c in (0.26, 0.50, 0.74):
                for j in range(3):
                    x0 = int((j / 3.0 + 0.02) * W); x1 = x0 + int(0.13 * W)
                    d.rectangle([x0, int(c * H) - cw // 2, x1, int(c * H) + cw // 2], fill=paint)
            col = arr(im)
            del im
            wear = np.random.default_rng(5015).random((H // 2, W // 2)).astype(np.float32)
            wear = np.asarray(Image.fromarray((wear * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255.0
            col = np.clip(col * (0.93 + 0.07 * wear[..., None]), 0, 1)
        else:
            if sp.get('ruts'):
                rt = ruts(yy, sp['ruts'], 0.06)
                col = col * (1.0 - sp.get('rut', 0.18) * rt)[:, None, None]
                if sp.get('streak'):
                    streak = np.random.default_rng(100 + k).random((H // 2, W // 2)).astype(np.float32)
                    streak = np.asarray(Image.fromarray((streak * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255.0
                    col = col * (1.0 - sp['streak'] * rt[:, None, None] * (0.6 + 0.4 * streak[..., None]))
            if sp.get('arcs'):
                arcs = np.exp(-((yy[:, None] - 0.5 - 0.28 * np.sin(xx[None, :] * 2 * np.pi * 2)) / 0.035) ** 2)
                col = col * (1.0 - 0.18 * arcs)[..., None]
            if sp.get('edge'):
                edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.07) ** 2)
                col = mix(col, sp['edge'], 0.40 * edge)
            if sp.get('salt'):
                rng = np.random.default_rng(6005)
                streak_n = 0.55 + 0.45 * rng.random((H // 2, W // 2)).astype(np.float32)
                streak_n = np.asarray(Image.fromarray((streak_n * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255.0
                rub = np.zeros(H, np.float32)
                for c, wd, st in ((0.285, 0.020, 0.60), (0.325, 0.016, 0.45), (0.675, 0.016, 0.45), (0.715, 0.020, 0.60), (0.50, 0.010, 0.25)):
                    rub += st * np.exp(-((yy - c) / wd) ** 2)
                smear = np.random.default_rng(6007).random((H // 2, W // 2)).astype(np.float32)
                smear = np.asarray(Image.fromarray((smear * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255.0
                a = np.clip(rub[:, None] * (0.35 + 0.65 * streak_n) * (0.5 + 0.5 * smear), 0, 0.8)
                dark = np.array([52, 50, 52], np.float32) / 255.0
                col = col * (1 - a[..., None]) + (dark * np.ones((H, W, 1), np.float32)) * a[..., None]
                edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.05) ** 2)
                col = mix(col, (206, 180, 140), 0.35 * edge)
            col = np.clip(col, 0, 1)
        save('T_Sinai_RoadSS%d' % k, col)
        stats('T_Sinai_RoadSS%d' % k, col)
        del col
        # normal maps for every stage (asphalt gets a gentler relief), saved at 2K
        n_im = Image.fromarray((np.clip(nrm, 0, 1) * 255 + 0.5).astype(np.uint8)).resize((ROAD_NW, ROAD_NH), Image.LANCZOS)
        if sp.get('marks') in ('ss1', 'ss10'):
            n_im = Image.blend(Image.new('RGB', n_im.size, (128, 128, 255)), n_im, 0.55)
        save_im('T_Sinai_RoadSS%d_N' % k, n_im)
        del nrm, n_im


# --------------------------------------------------------------------------- Poly Haven model textures (4K) + FBX staging
MODEL_MAP = {
    'namaqualand_cliff_01': 'SM_PH_Cliff01',
    'namaqualand_cliff_02': 'SM_PH_Cliff02',
    'namaqualand_boulder_02': 'SM_PH_Boulder1',
    'namaqualand_boulder_03': 'SM_PH_Boulder2',
    'namaqualand_boulder_04': 'SM_PH_Boulder3',
    'namaqualand_boulder_05': 'SM_PH_Boulder4',
    'namaqualand_boulder_06': 'SM_PH_Boulder5',
}


def build_models():
    for mid, short in MODEL_MAP.items():
        src = os.path.join(PHM, mid)
        diff = Image.open(_pick(src, mid + '_diff')).convert('RGB')
        nor = Image.open(_pick(src, mid + '_nor_dx')).convert('RGB')
        save('T_PH_%s_diff' % short[6:], arr(diff))        # e.g. T_PH_Cliff01_diff (4096^2)
        save_im('T_PH_%s_diff_N' % short[6:], nor)         # e.g. T_PH_Cliff01_diff_N (4096^2)
        shutil.copyfile(os.path.join(src, mid + '.fbx'), os.path.join(MESH, short + '.fbx'))
        print('MODEL %-22s -> %s.fbx  tex T_PH_%s_diff %s (+_N %s)' % (mid, short, short[6:], diff.size, nor.size), flush=True)


if __name__ == '__main__':
    if os.environ.get('PH_ROADS', '').strip():
        build_roads()          # selective: tools can rebuild one road strip via PH_ROADS=1
    else:
        build_tiles()
        build_roads()
        build_models()
    print('POLYHAVEN TEXTURE BUILD DONE (4K)', flush=True)