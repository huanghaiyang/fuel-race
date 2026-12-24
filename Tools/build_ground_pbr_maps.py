"""Build the missing Roughness + Opacity PBR maps for the ground textures in RawAssets/Textures/Sinai.

Problem: the ground layer textures (T_PH_*, T_Sinai_*, road strips, rock scans) only shipped
albedo + normal.  The terrain material had no roughness information (flat scalar RoughSand /
RoughRock) and no layer coverage mask, so stony / rubble layers rendered their baked dark
crevices as near-black slabs.

This script adds one RGBA map per ground texture:   <name>_R.png
    R = Roughness   (Poly Haven CC0 `Rough` map when available, lifted to dry-desert values;
                     procedural for the generated T_Sinai_* / road strips / Grain)
    G = AO          (Poly Haven CC0 `AO` map, informational)
    B = Height hint (currently constant 1.0)
    A = Opacity / coverage mask  (1 = solid material, 0 = void between stones / cracks -> the
                     terrain shader fills those with base sand instead of black)

Inputs : RawAssets/PolyHaven/Textures/<id>_rough_{4k,2k}.jpg / <id>_ao_{4k,2k}.jpg
         RawAssets/Textures/Sinai/T_*.png  (albedo, same basename)
Outputs: RawAssets/Textures/Sinai/<name>_R.png

Run:  D:\\ProgramData\\anaconda3\\python.exe -I Tools/build_ground_pbr_maps.py [--only Name,Name]
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PHT = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')

# name -> (poly_haven id | None, albedo size (w,h), class, roughness lift)
#   class 'sand' -> opacity is solid 1.0 (loose sand has no void); 'void' -> coverage mask from crevices
GROUND_MAPS = {
    'T_PH_DuneSand':         ('aerial_sand',               (4096, 4096), 'sand', 0.00),
    'T_PH_SandRipples':      ('sand_03',                   (2048, 2048), 'sand', 0.00),
    'T_PH_CoastSand':        ('coast_sand_01',             (4096, 4096), 'sand', 0.00),
    'T_PH_FineSand':         ('coast_sand_03',             (2048, 2048), 'sand', 0.00),
    'T_PH_CanyonFloor':      ('cracked_red_ground',        (4096, 4096), 'void', 0.06),
    'T_PH_SandstoneStrata':  ('old_sandstone_02',          (2048, 2048), 'void', 0.04),
    'T_Sinai_WadiMud':       ('mud_cracked_dry_riverbed_002', (4096, 4096), 'void', 0.06),
    'T_PH_CrackedMud':       ('brown_mud_dry',             (2048, 2048), 'void', 0.14),
    'T_Sinai_SaltPan':       ('mud_cracked_dry_03',        (4096, 4096), 'void', 0.06),
    'T_PH_SaltCrust':        ('dry_mud_field_001',         (2048, 2048), 'void', 0.04),
    'T_Sinai_GravelField':   ('rocks_ground_01',           (4096, 4096), 'void', 0.10),
    'T_PH_Gravel2':          ('gravel_floor_02',           (2048, 2048), 'void', 0.32),
    'T_PH_Rubble':           ('rubble',                    (4096, 4096), 'void', 0.10),
    'T_PH_Rubble2':          ('rocky_trail',               (2048, 2048), 'void', 0.12),
    'T_PH_RockFace':         ('rock_face_03',              (4096, 4096), 'void', 0.05),
    'T_Sinai_Cliff':         ('cliff_side',                (4096, 4096), 'void', 0.02),
    'T_Sinai_CityPaving':    ('concrete_pavers_02',        (4096, 4096), 'void', 0.02),
    'T_Sinai_Grain':         (None,                        (4096, 4096), 'sand', 0.00),
    'T_PH_Cliff01_diff':     ('namaqualand_cliff_01',      (4096, 4096), 'void', 0.04),
    'T_PH_Cliff02_diff':     ('namaqualand_cliff_02',      (4096, 4096), 'void', 0.04),
    'T_PH_Boulder1_diff':    ('namaqualand_boulder_02',    (4096, 4096), 'void', 0.08),
    'T_PH_Boulder2_diff':    ('namaqualand_boulder_03',    (4096, 4096), 'void', 0.08),
    'T_PH_Boulder3_diff':    ('namaqualand_boulder_04',    (4096, 4096), 'void', 0.08),
    'T_PH_Boulder4_diff':    ('namaqualand_boulder_05',    (4096, 4096), 'void', 0.08),
    'T_PH_Boulder5_diff':    ('namaqualand_boulder_06',    (4096, 4096), 'void', 0.08),
}

# road strips (4096 x 2048): source texture id + base roughness of the surface
ROAD_MAPS = {
    1: ('aerial_sand', 0.90), 2: ('aerial_sand', 0.91), 3: ('rocky_trail', 0.80), 4: ('coast_sand_01', 0.94),
    5: ('mud_cracked_dry_riverbed_002', 0.85), 6: ('mud_cracked_dry_03', 0.83), 7: ('rocky_trail', 0.82),
    8: ('aerial_sand', 0.91), 9: ('rocks_ground_01', 0.80), 10: ('asphalt_04', 0.84),
}


def load_gray(path, size):
    """Load an L image resized to size (returns PIL L image)."""
    im = Image.open(path).convert('L')
    if im.size != size:
        im = im.resize(size, Image.LANCZOS)
    return im


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / max(e1 - e0, 1e-6), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def coverage_from_albedo(albedo_path, size, cls):
    """Opacity / coverage mask: 1 = solid, 0 = crevice between stones / crack."""
    if cls == 'sand':
        return Image.new('L', size, 255)
    im = Image.open(albedo_path).convert('RGB')
    small = im.resize((min(1024, size[0]), min(1024, size[1])), Image.BILINEAR)
    a = np.asarray(small, np.float32) / 255.0
    lum = a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114
    p12, p50 = float(np.percentile(lum, 12)), float(np.percentile(lum, 50))
    lo = p12 + 0.22 * (p50 - p12)
    hi = p12 + 0.80 * (p50 - p12)
    op = smoothstep(lo, hi, lum)
    # soften the mask edge a little so crevice fills feather into the stones
    op_im = Image.fromarray((op * 255.0 + 0.5).astype(np.uint8), 'L').resize(size, Image.BICUBIC)
    return op_im


def normalize_ao(ao):
    """P12: remap each scan's AO to a usable cavity map (open surface -> ~0.98, crevices -> ~0.30).
    Several Poly Haven AO scans are globally dark (aerial_sand median 0.36, p90 0.48), so plugging them raw into
    the material would dim the whole layer. Percentile stretch keeps their local crevice detail."""
    a = np.asarray(ao, np.float32) / 255.0
    p2, p90 = float(np.percentile(a, 2)), float(np.percentile(a, 90))
    if p90 - p2 < 0.03:
        return np.asarray(ao, np.float32)  # flat map (255) -> leave untouched
    t = np.clip((a - p2) / (p90 - p2), 0.0, 1.0)
    n = 0.30 + 0.68 * (t * t * (3.0 - 2.0 * t))
    return n * 255.0


def shape_roughness(r, op_f, cls, mean_solid):
    """P12: make the roughness map actually read on the desert ground.
    1) void pixels (coverage 0) carry undefined roughness (often 0 in Poly Haven scans) -> relax them to the solid
       mean so a crevice that the terrain shader fills with sand is not a mirror-shiny pixel;
    2) expand contrast around the solid mean (the raw scan is nearly flat: std 0.02-0.06) and clamp to a dry-desert
       range per class so salt/mud/rock catch glancing sun while sand stays matte."""
    relax = np.clip(op_f / 0.35, 0.0, 1.0)
    relax = relax * relax * (3.0 - 2.0 * relax)
    r = mean_solid + (r - mean_solid) * relax
    gain = 1.35 if cls == 'sand' else 1.90
    r = mean_solid + (r - mean_solid) * gain
    lo, hi = (0.78, 0.98) if cls == 'sand' else (0.45, 0.98)
    return np.clip(r, lo, hi)


def build_one(name, ph_id, size, cls, lift):
    albedo_path = os.path.join(OUT, name + '.png')
    if not os.path.exists(albedo_path):
        print('SKIP missing albedo', name, flush=True)
        return False
    w, h = size
    if ph_id:
        # ---- roughness from Poly Haven CC0 Rough map (4k for 4K layers, 2k for 2K layers) ----
        rough_path = None
        for res in ('4k', '2k', '1k'):
            p = os.path.join(PHT, '%s_rough_%s.jpg' % (ph_id, res))
            if os.path.exists(p):
                rough_path = p
                break
        if rough_path:
            r = np.asarray(load_gray(rough_path, size), np.float32) / 255.0
            r = np.clip(r + lift, 0.0, 0.99)
        else:
            print('  WARN no Rough map for %s (%s) -> procedural' % (name, ph_id), flush=True)
            r = None
        ao_path = None
        for res in ('4k', '2k', '1k'):
            p = os.path.join(PHT, '%s_ao_%s.jpg' % (ph_id, res))
            if os.path.exists(p):
                ao_path = p
                break
        ao = np.asarray(load_gray(ao_path, size), np.float32) if ao_path else np.full((h, w), 255.0, np.float32)
        if ao_path and ao_path.endswith('.jpg'):
            ao = ao  # already 0..255 uint8 -> float
    else:
        r = None
        ao = np.full((h, w), 255.0, np.float32)

    if r is None:
        # ---- procedural roughness from albedo luminance (generated textures) ----
        im = Image.open(albedo_path).convert('RGB').resize((min(1024, w), min(1024, h)), Image.BILINEAR)
        a = np.asarray(im, np.float32) / 255.0
        lum = a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114
        base = 0.93 + lift
        rr = np.clip(base + 0.18 * (0.5 - lum), 0.80, 0.98)
        r_im = Image.fromarray((rr * 255.0 + 0.5).astype(np.uint8), 'L').resize((w, h), Image.BICUBIC)
        r = np.asarray(r_im, np.float32) / 255.0

    op_im = coverage_from_albedo(albedo_path, (w, h), cls)
    op8 = np.asarray(op_im, np.uint8)
    op_f = op8.astype(np.float32) / 255.0
    solid = op_f > 0.5
    mean_solid = float(r[solid].mean()) if bool(solid.any()) else float(r.mean())
    r = shape_roughness(r, op_f, cls, mean_solid)
    ao_n = normalize_ao(np.asarray(ao, np.float32))

    r8 = (np.clip(r, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    ao8 = np.clip(ao_n + 0.5, 0, 255).astype(np.uint8)
    b8 = np.zeros((h, w), np.uint8)  # P12: B = metallic (ground is dielectric; FH ARM maps carry metal here)
    rgba = np.dstack([r8, ao8, b8, op8])
    Image.fromarray(rgba, 'RGBA').save(os.path.join(OUT, name + '_R.png'), optimize=False)
    print('%-24s -> %s_R.png %dx%d  rough mean=%.3f sd=%.3f  ao mean=%.3f  op mean=%.3f' % (
        name, name, w, h, float(r.mean()), float(r.std()), float(ao_n.mean()) / 255.0,
        float(op8.mean()) / 255.0), flush=True)
    return True


def build_road(k):
    name = 'T_Sinai_RoadSS%d' % k
    albedo_path = os.path.join(OUT, name + '.png')
    if not os.path.exists(albedo_path):
        return False
    size = (4096, 2048)
    w, h = size
    ph_id, base = ROAD_MAPS[k]
    r = None
    for res in ('4k', '2k'):
        p = os.path.join(PHT, '%s_rough_%s.jpg' % (ph_id, res))
        if os.path.exists(p):
            # tile the Rough map across the road strip exactly like the albedo tiling does
            r_src = Image.open(p).convert('L')
            tile = min(w, h) if k not in (10, 3, 5, 7, 9) else 1024
            tile = 1024
            r_src = r_src.resize((tile, tile), Image.LANCZOS)
            canvas = Image.new('L', size)
            for iy in range(0, h, tile):
                for ix in range(0, w, tile):
                    canvas.paste(r_src, (ix, iy))
            r = np.asarray(canvas, np.float32) / 255.0
            break
    # albedo detail (ruts are darker + compacted -> slightly smoother)
    im = Image.open(albedo_path).convert('RGB').resize((1024, 512), Image.BILINEAR)
    a = np.asarray(im, np.float32) / 255.0
    lum = a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114
    lum_full = np.asarray(Image.fromarray((lum * 255).astype(np.uint8), 'L').resize(size, Image.BICUBIC), np.float32) / 255.0
    if r is None:
        r = np.full((h, w), base, np.float32)
    else:
        # lift the source Rough map to the dry-desert base of this stage, keep its local variation
        r = base + 0.55 * (r - float(r.mean()))
    r = np.clip(r - 0.22 * (0.55 - lum_full), 0.62, 0.98)
    op_im = coverage_from_albedo(albedo_path, size, 'void' if k not in (2, 4, 6, 8, 1) else 'void')
    if k in (1, 2, 4, 6, 8):
        # sandy tracks: cracks / ruts are not voids, keep them solid
        op_im = Image.new('L', size, 255)
    op8 = np.asarray(op_im, np.uint8)
    op_f = op8.astype(np.float32) / 255.0
    solid = op_f > 0.5
    mean_solid = float(r[solid].mean()) if bool(solid.any()) else float(r.mean())
    r = shape_roughness(r, op_f, 'sand' if k in (1, 2, 4, 6, 8) else 'void', mean_solid)
    r8 = (r * 255.0 + 0.5).astype(np.uint8)
    ao8 = np.full((h, w), 255, np.uint8)
    b8 = np.zeros((h, w), np.uint8)
    Image.fromarray(np.dstack([r8, ao8, b8, op8]), 'RGBA').save(os.path.join(OUT, name + '_R.png'), optimize=False)
    print('%-24s -> %s_R.png %dx%d  rough mean=%.3f  op mean=%.3f' % (
        name, name, w, h, float(r.mean()), float(op8.mean()) / 255.0), flush=True)
    return True


def main():
    only = None
    for i, a in enumerate(sys.argv):
        if a == '--only' and i + 1 < len(sys.argv):
            only = set(sys.argv[i + 1].split(','))
    ok = 0
    for name, (ph_id, size, cls, lift) in GROUND_MAPS.items():
        if only and name not in only:
            continue
        ok += int(build_one(name, ph_id, size, cls, lift))
    for k in ROAD_MAPS:
        nm = 'T_Sinai_RoadSS%d' % k
        if only and nm not in only:
            continue
        ok += int(build_road(k))
    print('DONE ground PBR maps built: %d' % ok, flush=True)


if __name__ == '__main__':
    main()