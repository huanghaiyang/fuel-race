"""Build the Sinai ground / road textures from Poly Haven CC0 photo textures.
Run:  <blender python> Tools/build_ph_textures.py
Inputs : RawAssets/PolyHaven/Textures/<id>_diff_2k.jpg / <id>_nor_dx_2k.jpg
         RawAssets/PolyHaven/Models/<id>/<id>_diff_2k.jpg / <id>_nor_dx_2k.jpg
Outputs: RawAssets/Textures/Sinai/T_*.png  (albedo PNG; normal maps end with _N)
         RawAssets/Meshes/SM_PH_*.fbx      (copies of the Poly Haven model FBX files)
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


def load_diff(tid):
    return Image.open(os.path.join(PHT, tid + '_diff_2k.jpg')).convert('RGB')


def load_nor(tid):
    return Image.open(os.path.join(PHT, tid + '_nor_dx_2k.jpg')).convert('RGB')


def arr(im):
    return np.asarray(im, np.float32) / 255.0


def save(name, a):
    a = np.clip(a, 0.0, 1.0)
    Image.fromarray((a * 255.0 + 0.5).astype(np.uint8)).save(os.path.join(OUT, name + '.png'), optimize=False)


def save_im(name, im):
    im.save(os.path.join(OUT, name + '.png'), optimize=False)


def mean_rgb(a):
    return a.reshape(-1, 3).mean(axis=0)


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
    print('%-28s mean=(%.0f,%.0f,%.0f) min=%.2f max=%.2f' % (name, m[0], m[1], m[2], a.min(), a.max()))


# --------------------------------------------------------------------------- ground / cliff tiling textures
def build_tiles():
    # 1) Terrain grain: neutral luminance sand ripples (multiplied by vertex colours in M_SinaiTerrain)
    a = arr(load_diff('aerial_sand'))
    lum = (a * np.array([0.299, 0.587, 0.114], np.float32)).sum(axis=2)
    v = 0.82 * lum / max(lum.mean(), 1e-3)
    v = np.clip(v, 0.0, 1.0)
    g = np.dstack([v, v, v])
    save('T_Sinai_Grain', g); stats('T_Sinai_Grain', g)
    save_im('T_Sinai_Grain_N', load_nor('aerial_sand').resize((1024, 1024), Image.LANCZOS))

    # 2) Red sandstone cliff (layered orange rock) for cliff / mesa / spire / boulder modules
    a = arr(load_diff('cliff_side').resize((1024, 1024), Image.LANCZOS))
    a = tint_to(a, (188, 108, 62))
    save('T_Sinai_Cliff', a); stats('T_Sinai_Cliff', a)
    save_im('T_Sinai_Cliff_N', load_nor('cliff_side').resize((1024, 1024), Image.LANCZOS))

    # 3) SS5 wadi cracked mud
    im = load_diff('mud_cracked_dry_riverbed_002').resize((1024, 1024), Image.LANCZOS)
    a = tint_to(arr(im), (176, 138, 100))
    save('T_Sinai_WadiMud', a); stats('T_Sinai_WadiMud', a)
    save_im('T_Sinai_WadiMud_N', load_nor('mud_cracked_dry_riverbed_002').resize((1024, 1024), Image.LANCZOS))

    # 4) SS6 salt pan: pale polygon-cracked crust (desaturated + lifted)
    a = arr(load_diff('mud_cracked_dry_03').resize((1024, 1024), Image.LANCZOS))
    a = desat(a, 0.72)
    a = tint_to(a, (226, 222, 210))
    a = np.clip((a - 0.5) * 0.85 + 0.5, 0, 1)  # soften the crack contrast so the pan reads as bright salt crust
    save('T_Sinai_SaltPan', a); stats('T_Sinai_SaltPan', a)
    save_im('T_Sinai_SaltPan_N', load_nor('mud_cracked_dry_03').resize((1024, 1024), Image.LANCZOS))

    # 5) SS9 gravel field: pale stones in grit
    a = arr(load_diff('rocks_ground_01').resize((1024, 1024), Image.LANCZOS))
    a = tint_to(a, (126, 122, 116))
    save('T_Sinai_GravelField', a); stats('T_Sinai_GravelField', a)
    save_im('T_Sinai_GravelField_N', load_nor('rocks_ground_01').resize((1024, 1024), Image.LANCZOS))

    # 6) SS10 city paving: sandstone-coloured brick pavers
    a = arr(load_diff('concrete_pavers_02').resize((1024, 1024), Image.LANCZOS))
    a = tint_to(a, (176, 150, 116))
    save('T_Sinai_CityPaving', a); stats('T_Sinai_CityPaving', a)
    save_im('T_Sinai_CityPaving_N', load_nor('concrete_pavers_02').resize((1024, 1024), Image.LANCZOS))

    # 7) New overlay textures for the dune stages / coast / canyon floor / alternate rock face
    a = tint_to(arr(load_diff('aerial_sand')), (214, 150, 82))
    save('T_PH_DuneSand', a); stats('T_PH_DuneSand', a)
    save_im('T_PH_DuneSand_N', load_nor('aerial_sand'))

    a = tint_to(arr(load_diff('coast_sand_01')), (198, 174, 138))
    save('T_PH_CoastSand', a); stats('T_PH_CoastSand', a)
    save_im('T_PH_CoastSand_N', load_nor('coast_sand_01'))

    a = tint_to(arr(load_diff('cracked_red_ground')), (158, 96, 64))
    save('T_PH_CanyonFloor', a); stats('T_PH_CanyonFloor', a)
    save_im('T_PH_CanyonFloor_N', load_nor('cracked_red_ground'))

    a = arr(load_diff('rock_face_03'))
    save('T_PH_RockFace', a); stats('T_PH_RockFace', a)
    save_im('T_PH_RockFace_N', load_nor('rock_face_03'))

    a = tint_to(arr(load_diff('rubble').resize((1024, 1024), Image.LANCZOS)), (120, 116, 110))
    save('T_PH_Rubble', a); stats('T_PH_Rubble', a)
    save_im('T_PH_Rubble_N', load_nor('rubble').resize((1024, 1024), Image.LANCZOS))


# --------------------------------------------------------------------------- road strips (U along road, V across)
def tile_to_canvas(im, nx_along, ny_across):
    """Tile a seamless square texture onto a 2048x1024 canvas (nx tiles along U=24 m, ny tiles across V)."""
    w = max(1, int(round(2048.0 / nx_along)))
    h = max(1, int(round(1024.0 / ny_across)))
    t = np.asarray(im.resize((w, h), Image.LANCZOS), np.float32) / 255.0
    out = np.empty((1024, 2048, 3), np.float32)
    for iy in range(0, 1024, h):
        for ix in range(0, 2048, w):
            hh = min(h, 1024 - iy); ww = min(w, 2048 - ix)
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
    yy = (np.arange(1024, dtype=np.float32) + 0.5) / 1024.0

    specs = {
        1: dict(tex='asphalt_04', cov=4.04, W=12.0, target=(104, 102, 100), marks='ss1'),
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
    for k, sp in specs.items():
        cov, W = sp['cov'], sp['W']
        nx = max(1, int(round(W_ALONG / cov)))
        ny = max(1, int(round(W / cov)))
        diff_im = load_diff(sp['tex'])
        nor_im = load_nor(sp['tex'])
        col = tile_to_canvas(diff_im, nx, ny)
        if sp.get('target') is not None:
            col = tint_to(col, sp['target'])
        if sp.get('salt'):
            col = desat(col, 0.72)
            col = tint_to(col, sp['target'])
            col = np.clip((col - 0.5) * 0.85 + 0.5, 0, 1)
        nrm = tile_to_canvas(nor_im, nx, ny)

        if sp.get('marks') == 'ss1':
            # dark worn asphalt with dust edges, solid edge lines + 3-dash centre line
            col = col * 0.98
            dust = np.exp(-(np.minimum(yy, 1 - yy) / 0.055) ** 2) * (0.55 + 0.45 * np.random.default_rng(3105).random(1024).astype(np.float32))
            col = mix(col, (186, 150, 105), 0.45 * dust)
            col = np.clip(col, 0, 1)
            im = Image.fromarray((col * 255 + 0.5).astype(np.uint8)); d = ImageDraw.Draw(im)
            paint = (228, 226, 216)
            ew = 26
            d.rectangle([0, 50, 2048, 50 + ew], fill=paint)
            d.rectangle([0, 972 - ew, 2048, 972], fill=paint)
            cw = 22
            for j in range(3):
                x0 = int((j / 3.0 + 0.01) * 2048); x1 = x0 + int(0.15 * 2048)
                d.rectangle([x0, 512 - cw // 2, x1, 512 + cw // 2], fill=paint)
            col = arr(im)
            wear = np.random.default_rng(3106).random((1024, 2048)).astype(np.float32)
            col = np.clip(col * (0.93 + 0.07 * wear[..., None]), 0, 1)
        elif sp.get('marks') == 'ss10':
            dust = np.exp(-(np.minimum(yy, 1 - yy) / 0.035) ** 2)
            col = mix(col, (196, 170, 130), 0.42 * dust)
            col = np.clip(col, 0, 1)
            im = Image.fromarray((col * 255 + 0.5).astype(np.uint8)); d = ImageDraw.Draw(im)
            paint = (232, 230, 222)
            ew = 20
            d.rectangle([0, 38, 2048, 38 + ew], fill=paint)
            d.rectangle([0, 982 - ew, 2048, 982], fill=paint)
            cw = 20
            for c in (0.26, 0.50, 0.74):
                for j in range(3):
                    x0 = int((j / 3.0 + 0.02) * 2048); x1 = x0 + int(0.13 * 2048)
                    d.rectangle([x0, int(c * 1024) - cw // 2, x1, int(c * 1024) + cw // 2], fill=paint)
            col = arr(im)
            wear = np.random.default_rng(5015).random((1024, 2048)).astype(np.float32)
            col = np.clip(col * (0.93 + 0.07 * wear[..., None]), 0, 1)
        else:
            if sp.get('ruts'):
                rt = ruts(yy, sp['ruts'], 0.06)
                col = col * (1.0 - sp.get('rut', 0.18) * rt)[:, None, None]
                if sp.get('streak'):
                    streak = np.random.default_rng(100 + k).random((1024, 2048)).astype(np.float32)
                    col = col * (1.0 - sp['streak'] * rt[:, None, None] * (0.6 + 0.4 * streak[..., None]))
            if sp.get('arcs'):
                xx = (np.arange(2048, dtype=np.float32) + 0.5) / 2048.0
                arcs = np.exp(-((yy[:, None] - 0.5 - 0.28 * np.sin(xx[None, :] * 2 * np.pi * 2)) / 0.035) ** 2)
                col = col * (1.0 - 0.18 * arcs)[..., None]
            if sp.get('edge'):
                edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.07) ** 2)
                col = mix(col, sp['edge'], 0.40 * edge)
            if sp.get('salt'):
                rng = np.random.default_rng(6005)
                streak_n = 0.55 + 0.45 * rng.random((1024, 2048)).astype(np.float32)
                rub = np.zeros(1024, np.float32)
                for c, wd, st in ((0.285, 0.020, 0.60), (0.325, 0.016, 0.45), (0.675, 0.016, 0.45), (0.715, 0.020, 0.60), (0.50, 0.010, 0.25)):
                    rub += st * np.exp(-((yy - c) / wd) ** 2)
                smear = np.clip(0.5 + 0.5 * np.random.default_rng(6007).random((1024, 2048)).astype(np.float32), 0, 1)
                a = np.clip(rub[:, None] * (0.35 + 0.65 * streak_n) * (0.5 + 0.5 * smear), 0, 0.8)
                dark = np.array([52, 50, 52], np.float32) / 255.0
                col = col * (1 - a[..., None]) + (dark * np.ones((1024, 2048, 1), np.float32)) * a[..., None]
                edge = np.exp(-(np.minimum(yy, 1 - yy) / 0.05) ** 2)
                col = mix(col, (206, 180, 140), 0.35 * edge)
            col = np.clip(col, 0, 1)
        save('T_Sinai_RoadSS%d' % k, col)
        stats('T_Sinai_RoadSS%d' % k, col)
        if 2 <= k <= 9:
            save_im('T_Sinai_RoadSS%d_N' % k, Image.fromarray((np.clip(nrm, 0, 1) * 255 + 0.5).astype(np.uint8)))


# --------------------------------------------------------------------------- Poly Haven model textures + FBX staging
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
        diff = Image.open(os.path.join(src, mid + '_diff_2k.jpg')).convert('RGB')
        nor = Image.open(os.path.join(src, mid + '_nor_dx_2k.jpg')).convert('RGB')
        save('T_PH_%s_diff' % short[6:], arr(diff))        # e.g. T_PH_Cliff01_diff
        save_im('T_PH_%s_diff_N' % short[6:], nor)         # e.g. T_PH_Cliff01_diff_N
        shutil.copyfile(os.path.join(src, mid + '.fbx'), os.path.join(MESH, short + '.fbx'))
        print('MODEL %-22s -> %s.fbx  tex T_PH_%s_diff (+_N)' % (mid, short, short[6:]))


if __name__ == '__main__':
    build_tiles()
    build_roads()
    build_models()
    print('POLYHAVEN TEXTURE BUILD DONE')