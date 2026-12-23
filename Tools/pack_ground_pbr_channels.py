"""P10: wire the ground roughness / opacity data into the textures the terrain material already samples.

Why: a UE material shader supports at most 32 texture samplers. M_SinaiTerrain already used 27 (2 splats, grain albedo,
rock albedo, 14 layer albedos, grain+rock normals, 7 primary normals); adding 14+ roughness samplers failed to compile
("Shader is using too many Samplers: 41 (only 32 supported)"). So:

  1. LAYER ALBEDO  (<tex>.png  RGB -> RGBA): alpha := coverage / opacity mask from <tex>_R.png .a
     (1 = solid stone, 0 = crevice / crack -> terrain shader fills it with sunlit sand instead of black).
  2. TERRAIN NR    (<tex>_NR.png, RGBA linear):  R,G = tangent normal XY (from <tex>_N.png), B = roughness, A = AO
     (both from <tex>_R.png). Replaces <tex>_N in the terrain material normal node (normal Z reconstructed in shader)
     and feeds the new per-layer roughness -> zero extra samplers.
  3. Road roughness stays in T_Sinai_RoadSS*_R.png (r) and is sampled by M_SinaiRoad via its own RoughTex param.

Run:  D:\\ProgramData\\anaconda3\\python.exe -I Tools/pack_ground_pbr_channels.py
"""
import os

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')

# 7 primary + 7 secondary terrain layer albedos
LAYER_ALBEDOS = ['T_PH_DuneSand', 'T_PH_SandRipples', 'T_PH_CoastSand', 'T_PH_FineSand', 'T_PH_CanyonFloor',
                 'T_PH_SandstoneStrata', 'T_Sinai_WadiMud', 'T_PH_CrackedMud', 'T_Sinai_SaltPan', 'T_PH_SaltCrust',
                 'T_Sinai_GravelField', 'T_PH_Gravel2', 'T_PH_Rubble', 'T_PH_Rubble2']
# textures sampled by the terrain normal node (grain + 7 primary + rock face) -> combined normal+roughness+AO maps
NR_NAMES = ['T_Sinai_Grain', 'T_PH_RockFace', 'T_PH_DuneSand', 'T_PH_CoastSand', 'T_PH_CanyonFloor',
            'T_Sinai_WadiMud', 'T_Sinai_SaltPan', 'T_Sinai_GravelField', 'T_PH_Rubble']


def add_albedo_alpha(name):
    p_alb = os.path.join(SRC, name + '.png')
    p_r = os.path.join(SRC, name + '_R.png')
    alb = Image.open(p_alb).convert('RGB')
    cov = Image.open(p_r).getchannel('A')
    if cov.size != alb.size:
        cov = cov.resize(alb.size, Image.BICUBIC)
    out = Image.merge('RGBA', (*alb.split(), cov))
    out.save(p_alb, optimize=False)
    print('ALBEDO+alpha %-24s %s' % (name, alb.size), flush=True)


def build_nr(name):
    p_n = os.path.join(SRC, name + '_N.png')
    p_r = os.path.join(SRC, name + '_R.png')
    nor = Image.open(p_n).convert('RGB')
    r = Image.open(p_r)
    if r.size != nor.size:
        r = r.resize(nor.size, Image.BILINEAR)
    nr, ng, _nb = nor.split()
    rough = r.getchannel('R')
    ao = r.getchannel('G')
    out = Image.merge('RGBA', (nr, ng, rough, ao))
    outp = os.path.join(SRC, name + '_NR.png')
    out.save(outp, optimize=False)
    print('NR           %-24s %s  rough mean=%.3f' % (name, nor.size,
          float(np.asarray(rough.resize((512, 512), Image.BILINEAR), np.float32).mean()) / 255.0), flush=True)


def main():
    for n in LAYER_ALBEDOS:
        add_albedo_alpha(n)
    for n in NR_NAMES:
        build_nr(n)
    print('DONE pack: %d albedo RGBA, %d NR maps' % (len(LAYER_ALBEDOS), len(NR_NAMES)), flush=True)


if __name__ == '__main__':
    main()