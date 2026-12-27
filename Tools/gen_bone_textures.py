"""P47: procedural PBR textures for the sparse desert animal-remains meshes (RawAssets/Textures/Bones/).

Per mesh (T_FH_BoneSkull / T_FH_BoneRibcage / T_FH_BonePile):
  _diff.png  1024^2 sRGB weathered ivory / sun-bleached bone: mottled cream base, ochre sand stains, hairline cracks,
             porous dark speckles
  _N.png     1024^2 tangent-space normal map from the crack + pore + grain height field (mild: old dry bone is smooth)
  _arm.png   1024^2 linear mask pack (M_SinaiGround convention): R = roughness (0.62..0.92, dry chalky bone),
             G = AO (crevices/cracks slightly darker), B = metallic (0)

Run: D:\\ProgramData\\anaconda3\\python.exe -I Tools/gen_bone_textures.py
"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Bones')
REF = os.path.join(ROOT, '.tmp', 'ref')
os.makedirs(OUT, exist_ok=True)
os.makedirs(REF, exist_ok=True)

S = 1024


def value_noise(seed, cells, size=S):
    rng = np.random.RandomState(seed)
    g = rng.rand(cells, cells).astype(np.float32)
    img = Image.fromarray((g * 255.0).astype(np.uint8), 'L').resize((size, size), Image.BICUBIC)
    a = np.asarray(img, np.float32) / 255.0
    # seamless-ish wrap: blend the borders with the opposite edge (atlas islands rarely cross the border, but keeps
    # the noise from showing a seam along the UV tile edges)
    return a


def fbm(seed, spec):
    acc = np.zeros((S, S), np.float32)
    tot = 0.0
    for i, (cells, amp) in enumerate(spec):
        acc += value_noise(seed + i * 97, cells) * amp
        tot += amp
    return acc / max(1e-6, tot)


def smoothstep(a, b, x):
    t = np.clip((x - a) / max(1e-6, b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def crack_layer(seed, n_cracks, width=2):
    """random-walk hairline cracks drawn as an L mask (0..1)."""
    rng = np.random.RandomState(seed)
    img = Image.new('L', (S, S), 0)
    dr = ImageDraw.Draw(img)
    for _ in range(n_cracks):
        x, y = rng.uniform(0, S), rng.uniform(0, S)
        ang = rng.uniform(0, 2 * np.pi)
        steps = int(rng.uniform(40, 170))
        for _s in range(steps):
            ang += rng.normal(0.0, 0.28)
            x2 = x + np.cos(ang) * 3.2
            y2 = y + np.sin(ang) * 3.2
            dr.line((x, y, x2, y2), fill=int(rng.uniform(150, 255)), width=width if rng.rand() < 0.7 else 1)
            x, y = x2, y2
            if not (0 <= x < S and 0 <= y < S):
                break
    img = img.filter(ImageFilter.GaussianBlur(0.8))
    return np.asarray(img, np.float32) / 255.0


def build(name, seed, tone=(0.87, 0.84, 0.75), stain_amt=0.50, crack_n=26, crack_w=2):
    # ---- masks ---------------------------------------------------------------------------------------------
    low = fbm(seed, [(3, 0.55), (7, 0.30), (15, 0.15)])
    mid = fbm(seed + 500, [(10, 0.5), (24, 0.3), (60, 0.2)])
    fine = fbm(seed + 900, [(64, 0.55), (160, 0.45)])
    cracks = crack_layer(seed + 1300, crack_n, crack_w)
    pore_n = np.random.RandomState(seed + 1700).rand(S, S).astype(np.float32)
    pores = smoothstep(0.972, 0.998, pore_n) * 0.75
    pores = np.asarray(Image.fromarray((pores * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.7)), np.float32) / 255.0

    # ---- diffuse (sRGB) ------------------------------------------------------------------------------------
    base = np.array(tone, np.float32)
    col = np.ones((S, S, 3), np.float32) * base
    # broad sun-bleach / dirt mottling
    col *= (0.86 + 0.20 * low[..., None])
    col *= (0.92 + 0.12 * mid[..., None])
    # ochre desert-dust stains pooling in the low-frequency patches
    stain = smoothstep(0.48, 0.78, low * 0.6 + mid * 0.4) * stain_amt
    dust_col = np.array((0.62, 0.49, 0.33), np.float32)
    col = col * (1.0 - stain[..., None]) + (col * 0.35 + dust_col * 0.65) * stain[..., None]
    # hairline cracks + pores darken the ivory
    dark = np.clip(cracks * 0.80 + pores * 0.55, 0.0, 1.0)
    crack_col = np.array((0.30, 0.24, 0.17), np.float32)
    col = col * (1.0 - dark[..., None]) + crack_col * dark[..., None]
    # slight warm/cool grain
    col *= (0.955 + 0.09 * fine[..., None])
    diff = np.clip(col, 0.0, 1.0)
    Image.fromarray((diff * 255.0).astype(np.uint8), 'RGB').save(os.path.join(OUT, name + '.png'))

    # ---- normal map (tangent space, DirectX-style G) --------------------------------------------------------
    height = low * 0.35 + mid * 0.40 + fine * 0.25 - cracks * 1.15 - pores * 0.55
    gy, gx = np.gradient(height)
    strength = 3.2
    nx = -gx * strength
    ny = -gy * strength
    nz = np.ones_like(nx)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / ln, ny / ln, nz / ln
    nrm = np.dstack([nx * 0.5 + 0.5, 0.5 - ny * 0.5, nz * 0.5 + 0.5])
    Image.fromarray((np.clip(nrm, 0.0, 1.0) * 255.0).astype(np.uint8), 'RGB').save(os.path.join(OUT, name + '_N.png'))

    # ---- ARM (linear): R rough, G AO, B metallic ------------------------------------------------------------
    rough = np.clip(0.74 + 0.16 * (mid - 0.5) * 2.0 + 0.08 * (fine - 0.5) * 2.0 + 0.10 * cracks, 0.58, 0.94)
    ao = np.clip(1.0 - 0.42 * cracks - 0.26 * pores - 0.05 * stain, 0.45, 1.0)
    metal = np.zeros_like(rough)
    arm = np.dstack([rough, ao, metal])
    Image.fromarray((np.clip(arm, 0.0, 1.0) * 255.0).astype(np.uint8), 'RGB').save(os.path.join(OUT, name + '_arm.png'))
    print('wrote %-16s diff mean=(%.2f,%.2f,%.2f) rough=%.2f ao=%.2f crack_cov=%.3f' % (
        name, diff[..., 0].mean(), diff[..., 1].mean(), diff[..., 2].mean(), rough.mean(), ao.mean(), (cracks > 0.2).mean()))


def preview(names):
    tiles = []
    for n in names:
        im = Image.open(os.path.join(OUT, n + '.png')).resize((320, 320), Image.LANCZOS)
        tiles.append(im)
    sheet = Image.new('RGB', (320 * len(tiles), 320))
    for i, t in enumerate(tiles):
        sheet.paste(t, (i * 320, 0))
    sheet.save(os.path.join(REF, 'p47_bone_tex_preview.jpg'), quality=88)
    print('preview ->', os.path.join(REF, 'p47_bone_tex_preview.jpg'))


def main():
    names = ['T_FH_BoneSkull_diff', 'T_FH_BoneRibcage_diff', 'T_FH_BonePile_diff']
    # P47 QA：首版象牙色在烈日下的浅色沙面上对比过弱（实拍几乎看不出），整体压暗并偏暖做“风化旧骨”
    build(names[0], 4711, tone=(0.74, 0.69, 0.58), stain_amt=0.55, crack_n=20, crack_w=2)
    build(names[1], 4722, tone=(0.72, 0.67, 0.56), stain_amt=0.62, crack_n=30, crack_w=2)
    build(names[2], 4733, tone=(0.71, 0.66, 0.55), stain_amt=0.66, crack_n=36, crack_w=2)
    preview(names)


if __name__ == '__main__':
    main()

