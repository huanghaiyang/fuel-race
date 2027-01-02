"""40 km Sinai terrain material M_SinaiTerrain — splat-driven 7 primary + 7 secondary Poly Haven layers.

Weight masks are baked at 2049^2 by Tools/compose_sinai_height.py (SinaiSplatA/B.png, world-planar) and
sampled here in world space, so layer boundaries are independent of terrain mesh triangles (no polygon
hard blocks). The shader adds a world-space noise wobble to the splat UV for 10-30 m organic edges.

Layer palette (linear targets, calibrated to real desert photo means — pale sand gold / beige, muted
terracotta, off-white salt, warm grey gravel, ochre sandstone):
  Dune  T_PH_DuneSand + T_PH_SandRipples       Coast T_PH_CoastSand + T_PH_FineSand
  Canyon T_PH_CanyonFloor + T_PH_SandstoneStrata   Wadi T_Sinai_WadiMud + T_PH_CrackedMud
  Salt  T_Sinai_SaltPan + T_PH_SaltCrust       Gravel T_Sinai_GravelField + T_PH_Gravel2
  Rubble T_PH_Rubble + T_PH_Rubble2            Rock  T_PH_RockFace (dual projection)

P6 wind-driven sand flow (shader, no textures): this script also creates the Material Parameter Collection
/Game/FuelRace/Materials/MPC_FuelWind, sampled by three MaterialExpressionCollectionParameter nodes:
  WindPhase (m, accumulated advection distance), WindStrength (gust-shaped 0..~1.5), WindLight (0..1),
  WindDir (xy unit wind travel direction). AFuelWorld::UpdateWeatherVisuals writes them every frame from the
  weather wind vector (CurWindX/CurWindY), so the same wind that drives the sandstorm particles drives the
  ground:  (1) the whole procedural ripple field CREEPs downwind with the accumulated phase,
           (2) broad gust sheets race downwind and swell / flatten the ripples and sweep light bands,
           (3) saltation: sparse bright grain filaments hop downwind ~10x faster than creep (albedo),
           (4) spindrift: curling sand veils sliding just above the dunes (emissive, scaled by WindLight).
Run: UE_EDITOR_CMD ... -run=pythonscript -script=Tools/upgrade_terrain_material.py -AllowCommandletRendering

P20 height maps (docs in Docs/QA_Report.md P20): RawAssets/Textures/Sinai/T_SinaiHeightAtlas.png (4096^2 = 4x4 cells
of 1024^2, built by Tools/build_height_maps.py from Poly Haven CC0 displacement maps + normal integration; cell table
in T_SinaiHeightAtlas.json). One extra sampler (28/32) feeds three things:
  (1) HeightBlend (1 = on): the primary/secondary member of every layer is mixed per texel by the real height atlas
      (hS - hP) instead of the P10 alpha-coverage proxy; HeightBlend 0 restores the legacy alpha blend;
  (2) parallax: every layer albedo / normal / rock fetch is shifted along the view ray (world-planar tangent frame)
      by the sampled relief (-0.5..0.5) * ParallaxDepth metres, faded out beyond ~25-60 m; Parallax 0 disables it;
  (3) rock face shares the same height cell for its parallax offset.

P51 vegetation-soil wetness (docs in Docs/DesertMap_40km_ChangeSummary.md P51): the PBR custom node reads MPC_FuelWet
Wetness / VegWetness plus the vegetation-ground mask stored in SinaiSplatB.a (built by Tools/build_veg_mask.py). Bare
ground keeps the P47 formula R'=lerp(R,R*0.14,Wetness) / BC'=BC*lerp(1,0.55,Wetness); vegetated ground gets a higher
effective wetness (dry baseline dampness VegDamp + faster rain gain VegRainMul + slower drying via VegWetness*VegRetain).
M_SinaiTerrain is therefore NOT in Tools/add_wetness_to_materials.py MASTERS (no double wetting).
"""
import json
import os

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
with open(os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai', 'T_SinaiHeightAtlas.json')) as _f:
    _atlas_json = json.load(_f)
CELL = {k: (int(v[0]), int(v[1])) for k, v in _atlas_json['cells'].items()}   # texture set -> (col, row)
ATLAS_TEX = 'T_SinaiHeightAtlas'

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-TERRAIN-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def mask_rgba(mat, src, r, g, b, a, x, y):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', r)
    e.set_editor_property('g', g)
    e.set_editor_property('b', b)
    e.set_editor_property('a', a)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def tex_obj_param(mat, pname, tex, sampler, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureObjectParameter, x, y)
    e.set_editor_property('parameter_name', pname)
    if tex:
        e.set_editor_property('texture', tex)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler_type %s: %s' % (pname, ex))
    return e


def add_custom(mat, code, in_names, conns, out_type, x, y, preamble=''):
    custom = expr(mat, unreal.MaterialExpressionCustom, x, y)
    custom.set_editor_property('code', code)
    custom.set_editor_property('output_type', out_type)
    if preamble:
        # Preamble (UE 5.9 MaterialExpressionCustom::Preamble) is emitted at global scope right above the generated
        # CustomExpressionN() function, so helper functions (open-source port FR_*) can be defined there.
        try:
            custom.set_editor_property('preamble', preamble)
        except Exception as ex:
            log('preamble rejected: %s' % ex)
    inputs = []
    for nm in in_names:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    for nm, node in conns:
        MEL.connect_material_expressions(node, '', custom, nm)
    return custom


WIND_SCALARS = [('WindPhase', 0.0), ('WindStrength', 0.32), ('WindLight', 1.0)]
WIND_VECTORS = [('WindDir', (0.848, 0.530, 0.0, 0.0))]

# ====================================================================================================================
# P6 open-source port: sand ripple height field from "Desert Sand" by Shane (Shadertoy, 2015-10-31)
#   https://www.shadertoy.com/view/Xs33Df   (Shadertoy default licence: CC BY-NC-SA 3.0, attribution kept here + Docs)
# Ported verbatim (FR_ prefix to avoid UE shader collisions): hash22(), gradN2D(), grad(), sandL(), sand().
#   grad():     asymmetric sawtooth ridge profile (steep lee face, gentle windward face)
#   sandL():    two ridge trains at different yaw, both domain-warped by gradN2D, unioned through a lenticular
#               fork mask -> crests split and merge like real aeolian ripples instead of an endless sine grid
#   sand():     sandL() at two scales fused by a gradN2D mask (Shane's anti-repetition trick)
# Adaptations: (1) Shadertoy's hash time term (iTime) is driven by WindPhase so the crest network evolves with the
# wind; (2) the field is evaluated in wind-aligned metres (along-wind, across-wind) advected downwind by WindPhase,
# so the crests creep downwind; (3) the 1/(1+gT*gT*.015) view fade is applied by the callers with our own depth fades.
# NOTE: emitted in MaterialExpressionCustom::Preamble (global scope, UE 5.9) and include-guarded because every Custom
# node in the material emits its preamble into the same generated .usf.
# ====================================================================================================================
SAND_PREAMBLE = r'''
#ifndef FR_SAND_OPENSOURCE_PREAMBLE
#define FR_SAND_OPENSOURCE_PREAMBLE
float2 FR_Hash22(float2 p, float t)
{
    float n = sin(dot(p, float2(113.0, 1.0)));
    p = frac(float2(2097152.0, 262144.0) * n) * 2.0 - 1.0;
    return cos(p * 6.2831853 + t);
}
float FR_GradN2D(float2 f, float t)
{
    const float2 e = float2(0.0, 1.0);
    float2 p = floor(f);
    f -= p;
    float2 w = f * f * (3.0 - 2.0 * f);
    float c = lerp(lerp(dot(FR_Hash22(p + e.xx, t), f - e.xx), dot(FR_Hash22(p + e.yx, t), f - e.yx), w.x),
                   lerp(dot(FR_Hash22(p + e.xy, t), f - e.xy), dot(FR_Hash22(p + e.yy, t), f - e.yy), w.x), w.y);
    return c * 0.5 + 0.5;
}
float FR_Grad(float x, float offs)
{
    x = abs(frac(x / 6.2831853 + offs - 0.25) - 0.5) * 2.0;
    float x2 = clamp(x * x * (-1.0 + 2.0 * x), 0.0, 1.0);
    x = smoothstep(0.0, 1.0, x);
    return lerp(x, x2, 0.15);
}
float2 FR_Rot(float2 p, float a)
{
    float c = cos(a), s = sin(a);
    return float2(c * p.x - s * p.y, s * p.x + c * p.y);
}
float FR_SandL(float2 p, float t)
{
    float2 q = FR_Rot(p, 3.14159 / 18.0);
    q.y += (FR_GradN2D(q * 18.0, t) - 0.5) * 0.05;
    float g1 = FR_Grad(q.y * 80.0, 0.0);
    q = FR_Rot(p, -3.14159 / 20.0);
    q.y += (FR_GradN2D(q * 12.0, t) - 0.5) * 0.05;
    float g2 = FR_Grad(q.y * 80.0, 0.5);
    q = FR_Rot(p, 3.14159 / 4.0);
    float a2 = dot(sin(q * 12.0 - cos(q.yx * 12.0)), float2(0.25, 0.25)) + 0.5;
    float a1 = 1.0 - a2;
    return 1.0 - (1.0 - g1 * a1) * (1.0 - g2 * a2);
}
float FR_Sand(float2 p, float t)
{
    p = float2(p.y - p.x, p.x + p.y) * 0.7071 / 4.0;
    float c1 = FR_SandL(p, t);
    float2 q = FR_Rot(p, 3.14159 / 12.0);
    float c2 = FR_SandL(q * 1.25, t);
    c1 = lerp(c1, c2, smoothstep(0.1, 0.9, FR_GradN2D(p * float2(4.0, 4.0), t)));
    return c1;
}
// P10: terrain layers pack tangent normal XY (rg), roughness (b) and AO (a) into one RGBA <tex>_NR map
// (sampler budget: a UE material shader supports at most 32 texture samplers). Reconstruct normal Z like BC5.
float3 FR_UnpackNR(float4 t)
{
    float2 xy = t.rg * 2.0 - 1.0;
    return float3(xy, sqrt(saturate(1.0 - dot(xy, xy))));
}
// P20 height atlas: 4x4 cells of 1024^2 in one 4096^2 texture (one sampler for all 16 relief maps).
// pm = world metres, tile = metres per repeat, cell = (col, row). 0.992 keeps bilinear taps inside the cell.
float2 FR_AtlasUV(float2 pm, float tile, float2 cell)
{
    float2 uv = frac(pm / tile);
    uv = 0.5 + (uv - 0.5) * 0.992;
    return (cell + uv) * 0.25;
}
#endif
'''


def ensure_wind_mpc():
    """Create / refresh /Game/FuelRace/Materials/MPC_FuelWind and return (mpc, {param_name: FGuid})."""
    path = BASE + '/Materials/MPC_FuelWind'
    mpc = None
    if EAL.does_asset_exist(path):
        mpc = EAL.load_asset(path)
    if mpc is None:
        if EAL.does_asset_exist(path):
            EAL.delete_asset(path)
        mpc = AT.create_asset('MPC_FuelWind', BASE + '/Materials', unreal.MaterialParameterCollection,
                              unreal.MaterialParameterCollectionFactoryNew())
    if mpc is None:
        log('MPC_FuelWind create FAILED')
        return None, {}
    # Reuse the existing collection and only append missing parameters: rewriting existing structs generates new
    # random FCollectionParameterBase::Id GUIDs, which invalidates the ParameterId cached in every material that
    # already references this collection (M_SinaiTerrain, M_SinaiGroundBlend and the P79 PatchCX/CY/Sink* WPO params).
    sps = list(mpc.get_editor_property('scalar_parameters'))
    vps = list(mpc.get_editor_property('vector_parameters'))
    have_s = [str(x.get_editor_property('parameter_name')) for x in sps]
    have_v = [str(x.get_editor_property('parameter_name')) for x in vps]
    changed = False
    for nm, dv in WIND_SCALARS:
        if nm not in have_s:
            sp = unreal.CollectionScalarParameter()
            sp.set_editor_property('parameter_name', nm)
            sp.set_editor_property('default_value', dv)
            sps.append(sp)
            have_s.append(nm)
            changed = True
    for nm, dv in WIND_VECTORS:
        if nm not in have_v:
            vp = unreal.CollectionVectorParameter()
            vp.set_editor_property('parameter_name', nm)
            vp.set_editor_property('default_value', unreal.LinearColor(dv[0], dv[1], dv[2], dv[3]))
            vps.append(vp)
            have_v.append(nm)
            changed = True
    if changed:
        mpc.set_editor_property('scalar_parameters', sps)
        mpc.set_editor_property('vector_parameters', vps)
        EAL.save_loaded_asset(mpc)
        log('MPC_FuelWind appended missing params (existing Ids preserved): %s' % (have_s + have_v))
    else:
        log('MPC_FuelWind reused (all params + Ids preserved): %s' % (have_s + have_v))
    return mpc, have_s + have_v


def mpc_param(mat, mpc, ids, name, x, y):
    # NOTE: FCollectionParameterBase::Id / UMaterialExpressionCollectionParameter::ParameterId are protected in Python.
    # Setting Collection then ParameterName through set_editor_property fires PostEditChangeProperty, which fills
    # ParameterId from Collection->GetParameterId(ParameterName) in C++ (MaterialExpressions.cpp).
    e = expr(mat, unreal.MaterialExpressionCollectionParameter, x, y)
    e.set_editor_property('collection', mpc)
    e.set_editor_property('parameter_name', name)
    return e


# layer order: Dune, Coast, Canyon, Wadi, Salt, Gravel, Rubble
# P1: each layer carries (tint for distance fade, albedo gain). Gains lift the dark photo layers (canyon / wadi /
# gravel / rubble were 0.22-0.32 linear luminance vs 0.49-0.70 for the sands) to the same sunlit luminance, so no
# terrain region reads as a black-brown slab next to the dunes; the distance-fade tints were brightened alike.
LAYERS = [
    ('Dune',   'T_PH_DuneSand',    'T_PH_SandRipples',    21.0, 12.0, (0.631, 0.468, 0.287), 1.00),
    ('Coast',  'T_PH_CoastSand',   'T_PH_FineSand',       18.0, 15.0, (0.665, 0.565, 0.392), 1.00),
    ('Canyon', 'T_PH_CanyonFloor', 'T_PH_SandstoneStrata', 13.0, 17.0, (0.580, 0.440, 0.310), 1.48),
    ('Wadi',   'T_Sinai_WadiMud',  'T_PH_CrackedMud',     11.0, 13.0, (0.610, 0.500, 0.355), 1.40),
    ('Salt',   'T_Sinai_SaltPan',  'T_PH_SaltCrust',      15.0, 11.0, (0.776, 0.745, 0.672), 1.00),
    ('Gravel', 'T_Sinai_GravelField', 'T_PH_Gravel2',     10.0, 12.0, (0.575, 0.520, 0.425), 1.46),
    ('Rubble', 'T_PH_Rubble',      'T_PH_Rubble2',        19.0, 16.0, (0.560, 0.495, 0.395), 1.72),
]

# P10/P12: mean roughness and AO of each layer's SECONDARY texture, measured from RawAssets/Textures/Sinai/<tex>_R.png
# (Poly Haven CC0 Rough/AO, P12 contrast-normalised). Primary layers read the real Rough (b) and AO (a) maps from
# their <tex>_NR channel.
RSEC = {'Dune': 0.83, 'Coast': 0.92, 'Canyon': 0.83, 'Wadi': 0.65, 'Salt': 0.86, 'Gravel': 0.78, 'Rubble': 0.75}
AOSEC = {'Dune': 0.80, 'Coast': 0.74, 'Canyon': 0.81, 'Wadi': 0.77, 'Salt': 0.84, 'Gravel': 0.78, 'Rubble': 0.76}

ALBEDO_HEAD = r'''
float3 P = WorldPos;                     // world cm
float2 pm = P.xy * 0.01;                 // world metres
float2 frWarp = float2(sin(pm.y * 0.071 + 1.3) + 0.55 * sin(pm.x * 0.113 - pm.y * 0.087 + 0.4),
                       cos(pm.x * 0.063 - 0.7) + 0.55 * sin(pm.y * 0.131 + pm.x * 0.091 + 2.2)) * 2.0
              + float2(sin(pm.x * 0.47 + pm.y * 0.39), sin(pm.y * 0.51 - pm.x * 0.43 + 1.1)) * 0.45;
float2 pmT = pm + frWarp;
// P20 parallax frame: view ray expressed in the world-planar tangent frame (T=+X, B=+Y, N=+Z), metres.
// pSign = horizontal shift of the sampled texel per metre of relief; clamped at grazing rays, faded with distance.
float2 vXY = (CamPos.xy - P.xy) * 0.01;
float vZ = max((CamPos.z - P.z) * 0.01, 0.30);
float2 pRat = vXY / vZ;
float pLen = length(pRat);
pRat *= min(pLen, 3.2) / max(pLen, 1e-3);
float pFade = saturate(1.0 - (Depth - 2200.0) / 4200.0);
float2 pSign = pRat * (Parallax * pFade);
float lx = (P.x - 2200000.0) * 0.01;
float ly = P.y * 0.01;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);

// world-space splat UV (2049^2 masks cover the 40 km square) + organic multi-scale wobble (10-30 m)
float2 sUV = float2(0.5 + (P.x - 2200000.0) / 4000000.0, 0.5 + P.y / 4000000.0);
float wobX = 0.5 * sin(lx * 0.021 + ly * 0.013) + 0.32 * sin(lx * 0.057 - ly * 0.049 + 1.3) + 0.18 * sin(lx * 0.103 + ly * 0.089 + 2.1) + 0.16 * sin(lx * 0.53 + ly * 0.47 + 2.7);
float wobY = 0.5 * sin(lx * 0.017 - ly * 0.023 + 0.7) + 0.32 * sin(lx * 0.047 + ly * 0.061 + 2.4) + 0.18 * sin(lx * 0.097 - ly * 0.083 + 0.4) + 0.16 * sin(lx * 0.49 - ly * 0.51 + 1.1);
float2 sUVw = sUV + float2(wobX, wobY) * (36.0 / 40000.0);
float4 sA = Texture2DSample(SplatATex, SplatATexSampler, sUVw);
float4 sB = Texture2DSample(SplatBTex, SplatBTexSampler, sUVw);
float wDune = saturate(sA.r), wCoast = saturate(sA.g), wCanyon = saturate(sA.b), wWadi = saturate(sA.a);
float wSalt = saturate(sB.r), wGravel = saturate(sB.g), wRubble = saturate(sB.b);
float outside = saturate((max(abs(lx), abs(ly)) - 19850.0) / 450.0);  // horizon skirt fades to far desert
float inMap = 1.0 - outside;
wDune *= inMap; wCoast *= inMap; wCanyon *= inMap; wWadi *= inMap; wSalt *= inMap; wGravel *= inMap; wRubble *= inMap;
float wSum = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble;
// P0: the 2049 masks only sum to ~0.36 on average (Dune .30, Gravel .05, Rubble .11 ...), so most pixels used to fall
// back to the dark grain*baseTint. Normalize the layer weights to sum to 1 wherever any layer is present.
float cov = saturate(wSum / 0.08);
float wNorm = cov / max(wSum, 0.001);
wDune *= wNorm; wCoast *= wNorm; wCanyon *= wNorm; wWadi *= wNorm; wSalt *= wNorm; wGravel *= wNorm; wRubble *= wNorm;
// P1: palette rebalance - wadi / rubble / gravel masks blanketed whole slopes in dark brown next to pale dunes.
// Shift most of that coverage into dune / coast / salt sand so the terrain stays in one sunlit desert family.
float shiftW = wWadi * 0.40 + wRubble * 0.45 + wGravel * 0.25;
wWadi *= 0.60; wRubble *= 0.55; wGravel *= 0.75;
wDune += shiftW * 0.62; wCoast += shiftW * 0.20; wSalt += shiftW * 0.18;
float wBase = saturate(1.0 - cov);

float farF = saturate((Depth - 6000.0) / 48000.0);
float farA = 0.66 * farF;  // P97: 远景少洗白（原 0.93 把 540m 外的层细节全拉平成一色沙）
float farMix = saturate((Depth - 2500.0) / 12000.0);

// macro colour drift (~2.8 km / 7.5 km) keeps the 40 km erg from looking like one flat colour
float macro = 0.90 + 0.10 * sin(lx * 0.00071 + ly * 0.00043 + 0.5) + 0.06 * sin(lx * 0.00193 - ly * 0.00161 + 1.7);
macro = lerp(macro, 1.0, farF * 0.25);  // P97: 远处保留更多大尺度色差，丘陵不再一片惨白

// P2: blend selector between primary and secondary layer. Was a product of two sines, which forms a huge
// checkerboard / "田" lattice of ripple-vs-smooth patches across the erg. Now one warped gradient (no lattice).
float selBase = 0.5 + 0.5 * sin(lx * 0.0041 + ly * 0.0063 + 1.1 + 0.9 * sin(lx * 0.0011 - ly * 0.0017 + 0.4) + 0.35 * sin(lx * 0.0121 + ly * 0.0077 + 2.3));
selBase = smoothstep(0.30, 0.70, selBase);

// ---- P6 wind field: every pattern below is derived from the open-source height field FR_Sand / FR_GradN2D
// (Shane "Desert Sand", Shadertoy Xs33Df - full source + attribution in SAND_PREAMBLE). No hand-rolled sine ripple grid.
float2 rW = float2(0.848, 0.530);        // prevailing wind axis (fallback when WindDir is degenerate)
float2 wd = WindDir.xy;
float wdl = length(wd);
wd = wdl > 0.001 ? wd / wdl : rW;
float ws = saturate(WindStrength);       // gust-shaped wind level 0..1
float wEx = max(WindStrength, 0.0);
float gPos = dot(pm, wd);
float gLat = dot(pm, float2(-wd.y, wd.x));
float tW = WindPhase * 0.35;             // hash boil time (Shane's hash22 time term) driven by the wind phase
// gust sheets racing downwind: 2 octaves of Shane's gradient noise -> broad non-repeating bands that swell / flatten
// the ripples and sweep light over the sand
float gustN = 0.50 + 0.90 * (FR_GradN2D(float2(gPos * 0.045 - WindPhase * 1.10, gLat * 0.020 + 3.7), tW) - 0.5)
                   + 0.60 * (FR_GradN2D(float2(gPos * 0.014 - WindPhase * 0.42, gLat * 0.008 - 1.9), tW) - 0.5);
float gust = smoothstep(0.30, 0.85, gustN);
float windAmp = 1.0 + 0.55 * (gust - 0.45) * ws;
float fineV = saturate(1.0 - (Depth - 1800.0) / 3600.0);
float medV = saturate(1.0 - (Depth - 9000.0) / 30000.0);
float farV = saturate(1.0 - (Depth - 50000.0) / 130000.0);
float flatNz = saturate((Nz - 0.90) / 0.08);
float sandW = saturate(wDune + wCoast * 0.80 + wSalt * 0.10 + wBase * 0.45) * flatNz * inMap;
// wind-aligned ripple coordinates (metres along / across wind) advected downwind by WindPhase (metres crept):
float2 rp = float2(gPos - WindPhase * 0.80, gLat);
float ripAmp = (0.62 + 0.38 * FR_GradN2D(rp * 0.14 + float2(5.3, 2.1), tW)) * windAmp;
// three ripple scales: fine ~0.44 m crests (Shane's default scale on metre input), ~2.8 m megaripples (sand() at 0.16x,
// the same two-scale trick Shane uses) and a 19 m noise-warped far swell
float fFine = 0.0, fMed = 0.0, fFar = 0.0;
if (fineV > 0.002) fFine = (FR_Sand(rp, tW) - 0.42) * 2.0;
if (medV > 0.002) fMed = (FR_Sand(rp * 0.16 + float2(17.0, 9.0), tW + 0.8) - 0.42) * 2.0;
float phL = rp.y * 0.33 + 1.9 * FR_GradN2D(rp * 0.013 + float2(2.2, 1.1), tW);
if (farV > 0.002) fFar = sin(phL);
float ripH = ripAmp * (fineV * fFine + medV * 0.75 * fMed + farV * 0.55 * fFar);
// P6 saltation: thin grain filaments stretched along the wind. Anisotropic gradient noise (cells ~17x longer along
// wind than across) advected ~4.5x faster than the ripple creep, thresholded down to sparse bright hopping grains.
float saltN = FR_GradN2D(float2(gPos * 0.16 - WindPhase * 3.6, gLat * 2.7), tW * 2.0);
float saltN2 = FR_GradN2D(float2(gPos * 0.08 - WindPhase * 3.6 + 3.3, gLat * 6.5 + 1.2), tW * 2.0);
float streak = pow(saturate((0.65 * saltN + 0.35 * saltN2 - 0.50) / 0.30), 3.0);
float streakW = streak * saturate(1.0 - (Depth - 2400.0) / 5200.0) * saturate(wEx * 6.0) * saturate(0.25 + wEx * (0.45 + 0.90 * gust));
'''

ALBEDO_BASE = r'''
// base sand: neutral grain re-tinted to pale Sinai gold (no saturated vertex colours)
float3 grain = Texture2DSample(GrainTexObj, GrainTexObjSampler, pmT / 42.0).rgb;
float gLum = max(dot(grain, float3(0.299, 0.587, 0.114)), 0.05);
grain = lerp(grain, gLum.xxx, 0.55) / 0.38;
float3 baseTint = float3(0.62, 0.50, 0.34);
float3 albedo = grain * baseTint * macro * Boost;
// P10 crevice fill colour: sunlit loose sand (same grain structure as the base sand layer)
float3 sandFill = albedo * 1.10;
if (outside > 0.001) {
    float3 farSand = baseTint * (0.92 + 0.16 * sin(lx * 0.00043 + ly * 0.00029) + 0.08 * sin(lx * 0.0011 - ly * 0.0009));
    albedo = lerp(albedo, farSand, outside);
}
float wR = wBase;
float3 lc;
'''

ALBEDO_LAYER = r'''
// P82-1: per-pixel layer culling. A layer with zero weight contributes exactly nothing to the albedo; skipping its
// height/parallax/albedo fetches and blend math removes up to 7x dead texture sampling on the dominant sand layers.
// The 0.0002 cutoff is below one 8-bit colour step (0.05/255), so the visible result is bit-equivalent.
if ({w} > 0.0002) {{
// P10: the albedo textures carry the layer coverage (opacity) mask in their alpha channel (RawAssets <tex>_R.png .a)
float fmL = farMix * 0.85;
float selL = selBase * (1.0 - 0.55 * farMix);
// P20 real-height mixing + parallax: both members of the layer are read from the height atlas cell; the raised
// texel pushes the lower texel out (hS - hP) and the blended relief shifts the sample along the view ray.
float hP = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, {pt}, float2({cpx}, {cpy}))).r;
float hS = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, {st}, float2({csx}, {csy}))).r;
float hMix = lerp(hP, hS, saturate(selL + (hS - hP) * HeightStrength));
float2 pmP = pmT - pSign * ((hMix - 0.5) * ParallaxDepth);
float4 aP = Texture2DSample({p}Obj, {p}ObjSampler, pmP / {pt});
float4 aS = Texture2DSample({s}Obj, {s}ObjSampler, pmP / {st});
float3 lcP = aP.rgb;
float3 lcS = aS.rgb;
float opP = aP.a;
float opS = aS.a;
// P82-1: the 2.37x far-distance detail taps are multiplied by fmL (zero below 2.5 km depth); don't fetch them when
// they cannot contribute. Same visual result, 2 fewer texture fetches for every active layer in the near field.
if (fmL > 0.0002) {{
float4 aP2 = Texture2DSample({p}Obj, {p}ObjSampler, pmP / ({pt} * 2.37) + float2(0.37, 0.19));
float4 aS2 = Texture2DSample({s}Obj, {s}ObjSampler, pmP / ({st} * 2.37) + float2(0.61, 0.43));
lcP = lerp(aP.rgb, aP2.rgb, fmL);
lcS = lerp(aS.rgb, aS2.rgb, fmL);
opP = lerp(aP.a, aP2.a, fmL);
opS = lerp(aS.a, aS2.a, fmL);
}}
// P18 coverage blend between the two photos of this layer: the opaque texel (solid stone, crust, ripple crest)
// pushes the void texel (crack, crevice) out locally; on sand layers (alpha ~ 1 everywhere) selA == selL.
float selA = saturate(selL + (opS - opP) * OpBlend);
// P20: HeightBlend 1 -> the measured height atlas decides per texel (cracks and crests interlock at texel scale)
//      HeightBlend 0 -> legacy P18 alpha-coverage proxy
float selH = lerp(selA, saturate(selL + (hS - hP) * HeightStrength), saturate(HeightBlend));
float3 lc = lerp(lcP, lcS, selH);
// P10 crevice fill: opacity 0 = void between stones / inside cracks. Fill those with sunlit sand instead of letting
// the baked photo shadows read as near-black slabs; faded on steep faces (loose sand cannot sit there).
float crev = saturate(1.0 - lerp(opP, opS, selH));
lc = lerp(lc, sandFill, crev * VoidFill * saturate((Nz - 0.30) * 2.2));
lc = lerp(lc, float3({tr}, {tg}, {tb}), farA);
lc *= macro * {g};
albedo = albedo * (1.0 - {w}) + lc * {w};
}}
'''

ALBEDO_ROCK = r'''
// ---- P91 高海拔山体三向岩石全覆盖：face(顶面 RockFace XY) / side(中坡 RockFace 侧投影) / cliff(陡壁 T_Sinai_Cliff 竖向投影)
//      三向权重按地形法线 Nz 平滑划分并归一化：Nz>=0.93 纯 face，0.78..0.93 过渡，0.60..0.78 侧投影，<0.60 混入 cliff，<0.34 纯 cliff。
//      RockFace 与 Cliff 均为真实 4K 扫描贴图；高海拔处 mtnRock=smoothstep→1，不再被沙地 mask 削出斑块。
if (slope > 0.0002) {{
float hRk = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, RockTile, float2({rcx}, {rcy}))).r - 0.5;
float2 pmRk = pmT - pSign * (hRk * ParallaxDepth * 1.6);
float3 nWk = normalize(NormalWS);
// P91-2: 禁止出现单独的 side/cliff/face：三向权重不再有硬阈值分区，每个投影始终保留基础占比（>=0.15）后归一化，
//       任何山体像素都是三向岩石的连续叠加；且三张贴图统一到同一暖砂岩色阶，消除灰/黄“补丁”边界。
float wfRaw = smoothstep(0.58, 0.95, Nz);
float wcRaw = 1.0 - smoothstep(0.28, 0.72, Nz);
float rwCliff = max(wcRaw, 0.18);
float rwFace = max(wfRaw, 0.18);
float rwSide = max(1.0 - wfRaw - wcRaw, 0.22);
float rwSum = max(rwCliff + rwFace + rwSide, 1e-4);
rwCliff /= rwSum; rwFace /= rwSum; rwSide /= rwSum;
float3 rFace = Texture2DSample(RockTexObj, RockTexObjSampler, pmRk / RockTile).rgb;
float3 rSide = Texture2DSample(RockTexObj, RockTexObjSampler, float2((lx + ly) * 0.7071 / RockTile, P.z * 0.01 / RockTile)).rgb;
float invCliff = 1.0 / max(CliffTile, 1.0);
float2 cuvY = float2(P.y * 0.01, P.z * 0.01) * invCliff;   // wall whose normal is along X (spans Y,Z)
float2 cuvX = float2(lx, P.z * 0.01) * invCliff;           // wall whose normal is along Y (spans X,Z)
float cAbsX = abs(nWk.x); float cAbsY = abs(nWk.y); float cSum = max(cAbsX + cAbsY, 1e-4);
float cwx = cAbsX / cSum; float cwy = cAbsY / cSum;
float3 cWallX = Texture2DSample(CliffTexObj, CliffTexObjSampler, cuvY).rgb;
float3 cWallY = Texture2DSample(CliffTexObj, CliffTexObjSampler, cuvX).rgb;
float3 rCliff = cWallX * cwx + cWallY * cwy;
float3 rTex = rFace * rwFace + rSide * rwSide + rCliff * rwCliff;
float rLum = max(dot(rTex, float3(0.299, 0.587, 0.114)), 0.05);
// 统一暖砂岩色阶：以亮度为主 + 固定砂岩色相，使 cliff(RockFace 之外) 与 RockFace/侧投影不再出现两种岩色拼接
float3 rockTone = float3(1.04, 0.93, 0.80);
rTex = lerp(rTex, rLum * rockTone, 0.60);
float3 rockCol = lerp(rTex, float3(0.600, 0.470, 0.340) * rockTone, farA * 0.80);
rockCol = lerp(rockCol, rockCol * (0.86 + 0.20 * sin(lx * 0.0017 + ly * 0.0013)), 0.5);
rockCol *= RockBoost;
albedo = lerp(albedo, rockCol, slope);
// P89-B: altitude-driven mountain massif uses its own rock-face palette. The legacy `farA` fade blended the rock
// 80 % into a pale sand-tan constant by 540 m, and RockBoost (1.68) pushed the already warm-brown RockFace scan to
// sand brightness, so whole mountains read as smooth dunes from the cockpit. Keep a grey-brown rock tone and real
// texture contrast at distance instead (still fades gently so no shimmer at the horizon).
float mtnLook = saturate(mtnRock);
float3 mRock = lerp(rockCol, rLum * rockTone, 0.45);
mRock = lerp(mRock, float3(0.215, 0.175, 0.140) * rockTone, 0.26);
mRock = lerp(mRock, float3(0.210, 0.170, 0.140) * rockTone, farF * 0.50);
float mStrata = saturate(0.80 + 0.22 * sin(lx * 0.0017 + ly * 0.0013 + P.z * 0.0022)
                              + 0.12 * sin(lx * 0.0043 - ly * 0.0037 + 1.9));
mRock *= mStrata * lerp(1.04, 1.14, rwCliff);
// cavities keep the scans' dark crevices (local luminance contrast) instead of washing them out
float mCav = saturate((rLum - 0.045) / 0.17);
mRock *= lerp(0.52, 1.14, mCav);
albedo = lerp(albedo, mRock, mtnLook * slope);
}}
// P3: ripple shading - crests a touch brighter / warmer, troughs cooler, strongest on low slopes
float ripT = saturate(ripH * 0.5 + 0.5);
// P10: ripple contrast calmed down (troughs were crushing to near-black between crests): the albedo band is +/-3 %,
// the cross-wind normal tilt is ~half (see NORMAL_ROCK), so ripples read as soft sand relief, not dark corduroy.
albedo *= 1.0 + sandW * (1.0 - slope) * (0.08 * ripH);
albedo *= lerp(float3(0.975, 0.965, 0.950), float3(1.040, 1.022, 0.990), ripT * sandW * (1.0 - slope));
// P6/P10: gust sheets sweep light / shade bands across the sand; saltation filaments add fine warm hopping grains
// (P10: grain highlight dimmed to a warm glint - the old 0.62/0.52/0.36 x 0.85 additive term bleached the sand white).
albedo *= 1.0 + sandW * (1.0 - slope) * 0.10 * (gust - 0.45) * ws;
albedo += streakW * sandW * (1.0 - slope) * float3(0.30, 0.245, 0.165) * (0.70 + 0.30 * ripH);
return float4(albedo, slope);
'''

NORMAL_HEAD = r'''
float3 P = WorldPos;
float2 pm = P.xy * 0.01;
float2 frWarp = float2(sin(pm.y * 0.071 + 1.3) + 0.55 * sin(pm.x * 0.113 - pm.y * 0.087 + 0.4),
                       cos(pm.x * 0.063 - 0.7) + 0.55 * sin(pm.y * 0.131 + pm.x * 0.091 + 2.2)) * 2.0
              + float2(sin(pm.x * 0.47 + pm.y * 0.39), sin(pm.y * 0.51 - pm.x * 0.43 + 1.1)) * 0.45;
float2 pmT = pm + frWarp;
// P20 parallax frame (same as ALBEDO_HEAD): horizontal texel shift per metre of relief along the view ray
float2 vXY = (CamPos.xy - P.xy) * 0.01;
float vZ = max((CamPos.z - P.z) * 0.01, 0.30);
float2 pRat = vXY / vZ;
float pLen = length(pRat);
pRat *= min(pLen, 3.2) / max(pLen, 1e-3);
float pFade = saturate(1.0 - (Depth - 2200.0) / 4200.0);
float2 pSign = pRat * (Parallax * pFade);
float lx = (P.x - 2200000.0) * 0.01;
float ly = P.y * 0.01;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);
float2 sUV = float2(0.5 + (P.x - 2200000.0) / 4000000.0, 0.5 + P.y / 4000000.0);
float wobX = 0.5 * sin(lx * 0.021 + ly * 0.013) + 0.32 * sin(lx * 0.057 - ly * 0.049 + 1.3) + 0.18 * sin(lx * 0.103 + ly * 0.089 + 2.1) + 0.16 * sin(lx * 0.53 + ly * 0.47 + 2.7);
float wobY = 0.5 * sin(lx * 0.017 - ly * 0.023 + 0.7) + 0.32 * sin(lx * 0.047 + ly * 0.061 + 2.4) + 0.18 * sin(lx * 0.097 - ly * 0.083 + 0.4) + 0.16 * sin(lx * 0.49 - ly * 0.51 + 1.1);
float2 sUVw = sUV + float2(wobX, wobY) * (36.0 / 40000.0);
float4 sA = Texture2DSample(SplatATex, SplatATexSampler, sUVw);
float4 sB = Texture2DSample(SplatBTex, SplatBTexSampler, sUVw);
float wDune = saturate(sA.r), wCoast = saturate(sA.g), wCanyon = saturate(sA.b), wWadi = saturate(sA.a);
float wSalt = saturate(sB.r), wGravel = saturate(sB.g), wRubble = saturate(sB.b);
float outside = saturate((max(abs(lx), abs(ly)) - 19850.0) / 450.0);
float inMap = 1.0 - outside;
wDune *= inMap; wCoast *= inMap; wCanyon *= inMap; wWadi *= inMap; wSalt *= inMap; wGravel *= inMap; wRubble *= inMap;
float wSum = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble;
// P0: the 2049 masks only sum to ~0.36 on average (Dune .30, Gravel .05, Rubble .11 ...), so most pixels used to fall
// back to the dark grain*baseTint. Normalize the layer weights to sum to 1 wherever any layer is present.
float cov = saturate(wSum / 0.08);
float wNorm = cov / max(wSum, 0.001);
wDune *= wNorm; wCoast *= wNorm; wCanyon *= wNorm; wWadi *= wNorm; wSalt *= wNorm; wGravel *= wNorm; wRubble *= wNorm;
// P1: must mirror the albedo rebalance exactly so normal layers follow the same weights.
float shiftW = wWadi * 0.40 + wRubble * 0.45 + wGravel * 0.25;
wWadi *= 0.60; wRubble *= 0.55; wGravel *= 0.75;
wDune += shiftW * 0.62; wCoast += shiftW * 0.20; wSalt += shiftW * 0.18;
float wBase = saturate(1.0 - cov);
float farF = saturate((Depth - 6000.0) / 48000.0);
float farMix = saturate((Depth - 2500.0) / 12000.0);
float selBase = 0.5 + 0.5 * sin(lx * 0.0041 + ly * 0.0063 + 1.1 + 0.9 * sin(lx * 0.0011 - ly * 0.0017 + 0.4) + 0.35 * sin(lx * 0.0121 + ly * 0.0077 + 2.3));
selBase = smoothstep(0.30, 0.70, selBase);
float3 n = normalize(FR_UnpackNR(Texture2DSample(GrainNObj, GrainNObjSampler, pmT / 42.0)));
float3 ln;
// P6 open-source ripple normal: FR_Sand (Shane "Desert Sand", see SAND_PREAMBLE) is the height field; its across-wind
// slope is differenced out of the very same function, so shading crests ride exactly the albedo crests.
float2 rW = float2(0.848, 0.530);
float2 rP = float2(-0.530, 0.848);
float2 wd = WindDir.xy;
float wdl = length(wd);
wd = wdl > 0.001 ? wd / wdl : rW;
rP = float2(-wd.y, wd.x);                // crest normal = across wind (follows the live wind direction)
float ws = saturate(WindStrength);
float gPos = dot(pm, wd);
float gLat = dot(pm, rP);
float tW = WindPhase * 0.35;
float2 rp = float2(gPos - WindPhase * 0.80, gLat);
float fineV = saturate(1.0 - (Depth - 1800.0) / 3600.0);
float medV = saturate(1.0 - (Depth - 9000.0) / 30000.0);
float farV = saturate(1.0 - (Depth - 50000.0) / 130000.0);
float flatNz = saturate((Nz - 0.90) / 0.08);
float sandW = saturate(wDune + wCoast * 0.80 + wSalt * 0.10 + wBase * 0.45) * flatNz * inMap;
float gustN = 0.50 + 0.90 * (FR_GradN2D(float2(gPos * 0.045 - WindPhase * 1.10, gLat * 0.020 + 3.7), tW) - 0.5)
                   + 0.60 * (FR_GradN2D(float2(gPos * 0.014 - WindPhase * 0.42, gLat * 0.008 - 1.9), tW) - 0.5);
float gust = smoothstep(0.30, 0.85, gustN);
float windAmp = 1.0 + 0.55 * (gust - 0.45) * ws;
float ripAmp = (0.62 + 0.38 * FR_GradN2D(rp * 0.14 + float2(5.3, 2.1), tW)) * windAmp;
float slopeFine = 0.0, slopeMed = 0.0, slopeFar = 0.0;
if (fineV > 0.002) { float eF = 0.012; slopeFine = (FR_Sand(rp + float2(0.0, eF), tW) - FR_Sand(rp, tW)) / eF; }
if (medV > 0.002) { float eM = 0.09; float2 rpM = rp * 0.16 + float2(17.0, 9.0); slopeMed = (FR_Sand(rpM + float2(0.0, eM), tW + 0.8) - FR_Sand(rpM, tW + 0.8)) / eM; }
float phL = rp.y * 0.33 + 1.9 * FR_GradN2D(rp * 0.013 + float2(2.2, 1.1), tW);
if (farV > 0.002) slopeFar = 0.33 * cos(phL);
// slopeFine/Med are d(FR_Sand)/d(metres); fFine = 2*(FR_Sand-0.42) => x2; med band is weighted 0.75 and scales 0.16
float dhdr = ripAmp * (fineV * slopeFine * 0.052 + medV * slopeMed * 0.240 + farV * slopeFar * 0.300);
'''

NORMAL_LAYER = r'''
// P82-1: zero-weight layers contribute exactly zero to the blended normal; skip their height-atlas + NR fetches.
if ({w} > 0.0002) {{
// P20: parallax-shifted normal fetch using the primary layer height cell (one extra atlas tap per layer)
float hN_{w} = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, {pt}, float2({cpx}, {cpy}))).r - 0.5;
float2 pmP_{w} = pmT - pSign * (hN_{w} * ParallaxDepth);
float3 lnA_{w} = FR_UnpackNR(Texture2DSample({p}NObj, {p}NObjSampler, pmP_{w} / {pt}));
float3 lnB_{w} = FR_UnpackNR(Texture2DSample({p}NObj, {p}NObjSampler, pmP_{w} / ({pt} * 2.37) + float2(0.37, 0.19)));
float3 ln = normalize(lerp(lnA_{w}, lnB_{w}, selBase));
n = normalize(lerp(n, ln, {w}));
}}
'''

NORMAL_ROCK = r'''
// P91：岩石法线三向混合（face=RockFace 顶投影 / side=RockFace 侧投影 / cliff=T_Sinai_Cliff 竖向双投影）。
// 法线贴图原始采样为 0..1 编码，这里手工 *2-1 解码 XY 并重建 Z；cliff 贴图切向 U/V 分别对应墙面水平/竖直方向。
if (slope > 0.0002) {{
float invT = 1.0 / max(RockTile, 1.0);
float hNk = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, RockTile, float2({rcx}, {rcy}))).r - 0.5;
float2 pmNk = pmT - pSign * (hNk * ParallaxDepth * 1.6);
float3 nFace = normalize(FR_UnpackNR(Texture2DSample(RockNObj, RockNObjSampler, pmNk * invT)));
float3 nSide = normalize(FR_UnpackNR(Texture2DSample(RockNObj, RockNObjSampler, float2((lx + ly) * 0.7071 * invT, P.z * 0.01 * invT))));
float3 nWk = normalize(NormalWS);
// P91-2：与 albedo 一致的三向软权重（所有投影始终参与，无单独分区）
float wfRaw = smoothstep(0.58, 0.95, Nz);
float wcRaw = 1.0 - smoothstep(0.28, 0.72, Nz);
float rwCliff = max(wcRaw, 0.18);
float rwFace = max(wfRaw, 0.18);
float rwSide = max(1.0 - wfRaw - wcRaw, 0.22);
float rwSum = max(rwCliff + rwFace + rwSide, 1e-4);
rwCliff /= rwSum; rwFace /= rwSum; rwSide /= rwSum;
float cAbsX = abs(nWk.x); float cAbsY = abs(nWk.y); float cSum = max(cAbsX + cAbsY, 1e-4);
float cwx = cAbsX / cSum; float cwy = cAbsY / cSum;
float invCliffN = 1.0 / max(CliffTile, 1.0);
float2 cuvNY = float2(P.y * 0.01, P.z * 0.01) * invCliffN;
float2 cuvNX = float2(lx, P.z * 0.01) * invCliffN;
float2 nxyX = Texture2DSample(CliffNObj, CliffNObjSampler, cuvNY).rg * 2.0 - 1.0;
float2 nxyY = Texture2DSample(CliffNObj, CliffNObjSampler, cuvNX).rg * 2.0 - 1.0;
float3 cnX = float3(nxyX, sqrt(saturate(1.0 - dot(nxyX, nxyX))));
float3 cnY = float3(nxyY, sqrt(saturate(1.0 - dot(nxyY, nxyY))));
// 切向→世界（平面切空间）：X 墙面法线 ±X，U→+Y，V→+Z；Y 墙面法线 ±Y，U→+X，V→+Z
float3 nCWX = float3(sign(nWk.x) * cnX.z, cnX.x, cnX.y);
float3 nCWY = float3(cnY.x, sign(nWk.y) * cnY.z, cnY.y);
float3 nCliffW = normalize(nCWX * cwx + nCWY * cwy);
// 符号校正：墙面法线的水平指向必须与地形法线水平分量一致（背坡法线反号）
float3 wFlat = float3(nWk.x, nWk.y, 0.0);
float3 cFlat = float3(nCliffW.x, nCliffW.y, 0.0);
nCliffW = (dot(wFlat, cFlat) < 0.0) ? float3(-nCliffW.x, -nCliffW.y, abs(nCliffW.z)) : nCliffW;
float3 nRock = normalize(nFace * rwFace + nSide * rwSide + nCliffW * rwCliff);
// P89-B: mountain rock faces keep stronger relief so facets still catch the sun from a few hundred metres away
nRock.xy *= 1.0 + 0.40 * saturate(mtnRock);
nRock = normalize(nRock);
n = normalize(lerp(n, nRock, slope));
}}
// P3/P6: add the ripple slope onto tangent XY (world-planar UV => T ~ +X, B ~ +Y); rP is the live across-wind normal
// P10: tilt scale 0.90 -> 0.46 (the steep lee faces of the 0.44 m ripples were shading to black at low sun)
n = normalize(n + float3(-dhdr * rP.x, -dhdr * rP.y, 0.0) * sandW * (1.0 - slope) * 0.46);
n = normalize(lerp(float3(0.0, 0.0, 1.0), n, 1.0 - lerp(0.93, 0.30, saturate(mtnRock)) * farF));
return n * 0.5 + 0.5;
'''

# P10 roughness / P12 AO: per-layer Roughness (b) and AO (a) maps out of the <tex>_NR textures the normal node
# already samples (zero extra samplers, sampler budget stays 27/32). P12: AO was packed but never wired - it now
# feeds MP_AMBIENT_OCCLUSION (indirect light occlusion) and a cavity term on base colour (visible in direct sun),
# and the roughness output shares the same float4 custom node (R=rough, G=AO, B=cavity albedo multiplier).
PBR_HEAD = r'''
float3 P = WorldPos;
float2 pm = P.xy * 0.01;
float2 frWarp = float2(sin(pm.y * 0.071 + 1.3) + 0.55 * sin(pm.x * 0.113 - pm.y * 0.087 + 0.4),
                       cos(pm.x * 0.063 - 0.7) + 0.55 * sin(pm.y * 0.131 + pm.x * 0.091 + 2.2)) * 2.0
              + float2(sin(pm.x * 0.47 + pm.y * 0.39), sin(pm.y * 0.51 - pm.x * 0.43 + 1.1)) * 0.45;
float2 pmT = pm + frWarp;
float lx = (P.x - 2200000.0) * 0.01;
float ly = P.y * 0.01;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);
float2 sUV = float2(0.5 + (P.x - 2200000.0) / 4000000.0, 0.5 + P.y / 4000000.0);
float wobX = 0.5 * sin(lx * 0.021 + ly * 0.013) + 0.32 * sin(lx * 0.057 - ly * 0.049 + 1.3) + 0.18 * sin(lx * 0.103 + ly * 0.089 + 2.1) + 0.16 * sin(lx * 0.53 + ly * 0.47 + 2.7);
float wobY = 0.5 * sin(lx * 0.017 - ly * 0.023 + 0.7) + 0.32 * sin(lx * 0.047 + ly * 0.061 + 2.4) + 0.18 * sin(lx * 0.097 - ly * 0.083 + 0.4) + 0.16 * sin(lx * 0.49 - ly * 0.51 + 1.1);
float2 sUVw = sUV + float2(wobX, wobY) * (36.0 / 40000.0);
float4 sA = Texture2DSample(SplatATex, SplatATexSampler, sUVw);
float4 sB = Texture2DSample(SplatBTex, SplatBTexSampler, sUVw);
float wDune = saturate(sA.r), wCoast = saturate(sA.g), wCanyon = saturate(sA.b), wWadi = saturate(sA.a);
float wSalt = saturate(sB.r), wGravel = saturate(sB.g), wRubble = saturate(sB.b);
float outside = saturate((max(abs(lx), abs(ly)) - 19850.0) / 450.0);
float inMap = 1.0 - outside;
wDune *= inMap; wCoast *= inMap; wCanyon *= inMap; wWadi *= inMap; wSalt *= inMap; wGravel *= inMap; wRubble *= inMap;
float wSum = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble;
float cov = saturate(wSum / 0.08);
float wNorm = cov / max(wSum, 0.001);
wDune *= wNorm; wCoast *= wNorm; wCanyon *= wNorm; wWadi *= wNorm; wSalt *= wNorm; wGravel *= wNorm; wRubble *= wNorm;
float shiftW = wWadi * 0.40 + wRubble * 0.45 + wGravel * 0.25;
wWadi *= 0.60; wRubble *= 0.55; wGravel *= 0.75;
wDune += shiftW * 0.62; wCoast += shiftW * 0.20; wSalt += shiftW * 0.18;
float wBase = saturate(1.0 - cov);
float selBase = 0.5 + 0.5 * sin(lx * 0.0041 + ly * 0.0063 + 1.1 + 0.9 * sin(lx * 0.0011 - ly * 0.0017 + 0.4) + 0.35 * sin(lx * 0.0121 + ly * 0.0077 + 2.3));
selBase = smoothstep(0.30, 0.70, selBase);
float4 gNR = Texture2DSample(GrainNObj, GrainNObjSampler, pmT / 42.0);
float rr = wBase * gNR.b;
float ao = wBase * gNR.a;
// P51: 植被地面湿度遮罩权重（SinaiSplatB.a：洼地底植物带/路肩草带/谷地/稀疏平原草，盐碱与陡坡为 0；由 Tools/build_veg_mask.py 写入）
float vegM = saturate(sB.a);
'''

PBR_LAYER = r'''
// P82-1: zero-weight layers contribute exactly zero to roughness/AO; skip their NR fetch.
if ({w} > 0.0002) {{
float4 nrp = Texture2DSample({p}NObj, {p}NObjSampler, pmT / {pt});
rr = lerp(rr, lerp(nrp.b, {rs}, selBase), {w});
ao = lerp(ao, lerp(nrp.a, {aos}, selBase), {w});
}}
'''

PBR_ROCK = r'''
// P91：粗糙度 / AO 三向岩石混合（face/side=RockFace_NR；cliff 用同一 CliffTexObj 的亮度推 Rough/AO，省 1 个采样器）。
if (slope > 0.0002) {{
float invT = 1.0 / max(RockTile, 1.0);
float4 nrTop = Texture2DSample(RockNObj, RockNObjSampler, pmT * invT);
float4 nrSide = Texture2DSample(RockNObj, RockNObjSampler, float2((lx + ly) * 0.7071 * invT, P.z * 0.01 * invT));
float3 nWk = normalize(NormalWS);
// P91-2：与 albedo 一致的三向软权重（所有投影始终参与，无单独分区）
float wfRaw = smoothstep(0.58, 0.95, Nz);
float wcRaw = 1.0 - smoothstep(0.28, 0.72, Nz);
float rwCliff = max(wcRaw, 0.18);
float rwFace = max(wfRaw, 0.18);
float rwSide = max(1.0 - wfRaw - wcRaw, 0.22);
float rwSum = max(rwCliff + rwFace + rwSide, 1e-4);
rwCliff /= rwSum; rwFace /= rwSum; rwSide /= rwSum;
float cAbsX = abs(nWk.x); float cAbsY = abs(nWk.y); float cSum = max(cAbsX + cAbsY, 1e-4);
float cwx = cAbsX / cSum; float cwy = cAbsY / cSum;
float invCliffR = 1.0 / max(CliffTile, 1.0);
float3 crX = Texture2DSample(CliffTexObj, CliffTexObjSampler, float2(P.y * 0.01, P.z * 0.01) * invCliffR).rgb;
float3 crY = Texture2DSample(CliffTexObj, CliffTexObjSampler, float2(lx, P.z * 0.01) * invCliffR).rgb;
float cLum = dot(crX * cwx + crY * cwy, float3(0.299, 0.587, 0.114));
float rCliff = lerp(0.92, 0.60, saturate(cLum * 1.55));
float aCliff = saturate(0.58 + 0.55 * cLum);
float rRock = nrTop.b * rwFace + nrSide.b * rwSide + rCliff * rwCliff;
float aRock = nrTop.a * rwFace + nrSide.a * rwSide + aCliff * rwCliff;
rr = lerp(rr, rRock, slope);
ao = lerp(ao, aRock, slope);
}}
ao = saturate(ao);
float aoOut = saturate(lerp(1.0, ao, AOStrength));
float cav = saturate(lerp(1.0, ao, AOCavity));
// ---- P51 植被地面更湿润：植被遮罩 vegM（SinaiSplatB.a）处土壤保水——无雨也带一点潮气，下雨更湿、雨后风干更慢（VegWetness）----
// 裸地（vegM→0）wet = Wetness，与 P47 全模型湿润公式完全一致：R' = lerp(R, R*0.14, wet)，BC' = BC * lerp(1, 0.55, wet)。
float wetBare = saturate(Wetness);
float wetVeg = saturate(Wetness * VegRainMul + VegWetness * VegRetain + VegDamp);
float wet = lerp(wetBare, wetVeg, vegM);
rr = lerp(rr, rr * 0.14, wet);
cav *= lerp(1.0, 0.55, wet);
return float4(saturate(rr), aoOut, saturate(cav), 1.0);
'''


# P6 spindrift: curling wind-stretched sand veils sliding just above the dunes. Emissive only (unlit) so the veil
# reads as lifted dust; masked to flat sand, faded with depth, and scaled by WindLight so it dies at night / dusk.
EMISSIVE_SPINDRIFT = r'''
float3 P = WorldPos;
float2 pm = P.xy * 0.01;
float2 frWarp = float2(sin(pm.y * 0.071 + 1.3) + 0.55 * sin(pm.x * 0.113 - pm.y * 0.087 + 0.4),
                       cos(pm.x * 0.063 - 0.7) + 0.55 * sin(pm.y * 0.131 + pm.x * 0.091 + 2.2)) * 2.0
              + float2(sin(pm.x * 0.47 + pm.y * 0.39), sin(pm.y * 0.51 - pm.x * 0.43 + 1.1)) * 0.45;
float2 pmT = pm + frWarp;
float lx = (P.x - 2200000.0) * 0.01;
float ly = P.y * 0.01;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);
float2 sUV = float2(0.5 + (P.x - 2200000.0) / 4000000.0, 0.5 + P.y / 4000000.0);
float wobX = 0.5 * sin(lx * 0.021 + ly * 0.013) + 0.32 * sin(lx * 0.057 - ly * 0.049 + 1.3) + 0.18 * sin(lx * 0.103 + ly * 0.089 + 2.1) + 0.16 * sin(lx * 0.53 + ly * 0.47 + 2.7);
float wobY = 0.5 * sin(lx * 0.017 - ly * 0.023 + 0.7) + 0.32 * sin(lx * 0.047 + ly * 0.061 + 2.4) + 0.18 * sin(lx * 0.097 - ly * 0.083 + 0.4) + 0.16 * sin(lx * 0.49 - ly * 0.51 + 1.1);
float2 sUVw = sUV + float2(wobX, wobY) * (36.0 / 40000.0);
float4 sA = Texture2DSample(SplatATex, SplatATexSampler, sUVw);
float4 sB = Texture2DSample(SplatBTex, SplatBTexSampler, sUVw);
float wDune = saturate(sA.r), wCoast = saturate(sA.g), wCanyon = saturate(sA.b), wWadi = saturate(sA.a);
float wSalt = saturate(sB.r), wGravel = saturate(sB.g), wRubble = saturate(sB.b);
float outside = saturate((max(abs(lx), abs(ly)) - 19850.0) / 450.0);
float inMap = 1.0 - outside;
wDune *= inMap; wCoast *= inMap; wCanyon *= inMap; wWadi *= inMap; wSalt *= inMap; wGravel *= inMap; wRubble *= inMap;
float wSum = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble;
float cov = saturate(wSum / 0.08);
float wNorm = cov / max(wSum, 0.001);
wDune *= wNorm; wCoast *= wNorm; wCanyon *= wNorm; wWadi *= wNorm; wSalt *= wNorm; wGravel *= wNorm; wRubble *= wNorm;
float shiftW = wWadi * 0.40 + wRubble * 0.45 + wGravel * 0.25;
wWadi *= 0.60; wRubble *= 0.55; wGravel *= 0.75;
wDune += shiftW * 0.62; wCoast += shiftW * 0.20; wSalt += shiftW * 0.18;
float wBase = saturate(1.0 - cov);
float flatNz = saturate((Nz - 0.90) / 0.08);
float sandW = saturate(wDune + wCoast * 0.80 + wSalt * 0.10 + wBase * 0.45) * flatNz * inMap * (1.0 - slope);
float2 wd = WindDir.xy;
float wdl = length(wd);
wd = wdl > 0.001 ? wd / wdl : float2(0.848, 0.530);
float gPos = dot(pm, wd);
float gLat = dot(pm, float2(-wd.y, wd.x));
float tW = WindPhase * 0.35;
// P6 open-source veil: anisotropic gradient noise (Shane's gradN2D, cells stretched ~5x downwind) instead of sines
float2 q = float2(gPos * 0.085 - WindPhase * 1.15, gLat * 0.42);
float n1 = FR_GradN2D(q, tW);
float n2 = FR_GradN2D(q * float2(2.3, 1.7) + float2(1.7, 4.1), tW + 1.3);
float veil = n1 * 0.60 + n2 * 0.40;
veil = smoothstep(0.50, 0.80, veil);
float n3 = FR_GradN2D(float2(q.x * 0.42, q.y * 0.8) + float2(5.2, 2.6), tW * 0.6);
veil *= 0.30 + 0.70 * smoothstep(0.35, 0.75, n3);
float visE = saturate(1.0 - (Depth - 6500.0) / 62000.0);
float e = veil * visE * sandW * (0.16 + 0.62 * saturate(WindStrength)) * WindLight;
// P10: warm amber spindrift at ~1/3 of the old emissive strength (the additive white veil washed the sand out to white).
return float3(1.0, 0.74, 0.46) * e * 0.17;
'''


# ====================================================================================================================
# P18 natural layer transitions — shared weight post-process injected into every custom node that recomputes the
# layer partition (albedo / normal / roughness+AO / spindrift), so the four nodes stay bit-identical in weights.
#   1) fractal boundary erosion: 3 octaves of the open-source gradient noise FR_GradN2D (Shane "Desert Sand", see
#      SAND_PREAMBLE) evaluated in weight space (~140 m / 24 m / 5 m cells). The 2049^2 splat has ~20 m texels and
#      40-80 m linear ramps; per-layer signed offsets push every layer front independently -> interlocking, lobed
#      seam with islets instead of a straight blurry band (works below the splat resolution, zero extra samplers).
#   2) gravel transition apron: wherever the sand family (dune/coast/salt) meets the rock family (canyon/wadi/
#      rubble) a gravel band is inserted, so the seam reads A -> gravel -> B (weathered intermediate) instead of
#      sand dissolving straight into rock. Peaks at a 50/50 balance and is modulated by the fine noise octaves.
#   3) contrast + renormalise: power curve Sharp narrows the wide 50/50 zones into crisp 2-5 m seams (the fractal
#      erosion supplies the detail), then all 8 weights incl. wBase are renormalised to sum to exactly 1.
# Tunables are material scalar parameters so QA can A/B them without touching the code.
# ====================================================================================================================
P18_TRANSITION = r'''
// ---- P18 natural layer transitions (shared by albedo / normal / PBR / emissive custom nodes) ----
float E0 = FR_GradN2D(pm * 0.0071 + float2(3.7, 11.3), 0.0) - 0.5;
float E1 = FR_GradN2D(pm * 0.0410 + float2(17.1, 2.9), 0.0) - 0.5;
float E2 = FR_GradN2D(pm * 0.1900 + float2(9.4, 5.6), 0.0) - 0.5;
wDune   = saturate(wDune   + ( E0 * 0.66 - E1 * 0.50 + E2 * 0.40) * Erode);
wCoast  = saturate(wCoast  + (-E0 * 0.52 + E1 * 0.62 - E2 * 0.32) * Erode);
wCanyon = saturate(wCanyon + ( E0 * 0.38 + E1 * 0.58 + E2 * 0.42) * Erode);
wWadi   = saturate(wWadi   + (-E0 * 0.58 - E1 * 0.36 + E2 * 0.52) * Erode);
wSalt   = saturate(wSalt   + ( E0 * 0.32 - E1 * 0.55 - E2 * 0.36) * Erode);
wGravel = saturate(wGravel + (-E0 * 0.42 + E1 * 0.34 + E2 * 0.58) * Erode);
wRubble = saturate(wRubble + ( E0 * 0.48 - E1 * 0.28 + E2 * 0.62) * Erode);
float sandM = wDune + wCoast + wSalt;
float rockM = wCanyon + wWadi + wRubble;
float apronBand = saturate(1.0 - abs(sandM - rockM) * 1.90) * saturate((sandM + rockM) * 2.2);
apronBand = apronBand * apronBand * (3.0 - 2.0 * apronBand);
float apron = apronBand * Apron * saturate(0.55 + 1.25 * E2 + 0.55 * E1);
wGravel = saturate(wGravel + apron);
float apronKeep = 1.0 - 0.70 * apron;
wDune *= apronKeep; wCoast *= apronKeep; wSalt *= apronKeep;
wCanyon *= apronKeep; wWadi *= apronKeep; wRubble *= apronKeep;
wDune = pow(wDune, Sharp); wCoast = pow(wCoast, Sharp); wCanyon = pow(wCanyon, Sharp);
wWadi = pow(wWadi, Sharp); wSalt = pow(wSalt, Sharp); wGravel = pow(wGravel, Sharp);
wRubble = pow(wRubble, Sharp); wBase = pow(wBase, Sharp);
float wT18 = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble + wBase;
float wI18 = 1.0 / max(wT18, 1e-4);
wDune *= wI18; wCoast *= wI18; wCanyon *= wI18; wWadi *= wI18; wSalt *= wI18;
wGravel *= wI18; wRubble *= wI18; wBase *= wI18;
'''


def p18_inject(src, label):
    anchor = 'float wBase = saturate(1.0 - cov);'
    assert src.count(anchor) == 1, 'P18 anchor mismatch in ' + label
    return src.replace(anchor, anchor + P18_TRANSITION)


ALBEDO_HEAD = p18_inject(ALBEDO_HEAD, 'ALBEDO_HEAD')
NORMAL_HEAD = p18_inject(NORMAL_HEAD, 'NORMAL_HEAD')
PBR_HEAD = p18_inject(PBR_HEAD, 'PBR_HEAD')
EMISSIVE_SPINDRIFT = p18_inject(EMISSIVE_SPINDRIFT, 'EMISSIVE_SPINDRIFT')


# P89 mountain rock-face coverage. The real DEM is a 40 km height field: its mountain slopes are gentle at
# 19.5 m cells (median 4.5 deg, 99th pct 22 deg), while the legacy slope-rock mask only starts at 25.1 deg
# (RockBias 0.34 / RockSharp 3.6) -> 99.4 % of terrain above 100 m never sampled T_PH_RockFace at all.
# Add an altitude-driven mountain mask (noise-warped contour, fully opaque above RockAltHigh) in the shared
# head so albedo / normal / roughness / AO / emissive all see the same rock coverage. Raw sand deposit weights
# (dune / coast / salt) captured before the P1 palette rebalance keep dune ergs and salt flats on their own layers.
def capture_deposit(src, label):
    anchor = 'wDune *= inMap; wCoast *= inMap; wCanyon *= inMap; wWadi *= inMap; wSalt *= inMap; wGravel *= inMap; wRubble *= inMap;'
    assert src.count(anchor) == 1, 'P89 deposit anchor mismatch in ' + label
    return src.replace(anchor, anchor + '\nfloat spDeposit = max(wDune, max(wCoast, wSalt));')

ALBEDO_HEAD = capture_deposit(ALBEDO_HEAD, 'ALBEDO_HEAD')
NORMAL_HEAD = capture_deposit(NORMAL_HEAD, 'NORMAL_HEAD')
PBR_HEAD = capture_deposit(PBR_HEAD, 'PBR_HEAD')
EMISSIVE_SPINDRIFT = capture_deposit(EMISSIVE_SPINDRIFT, 'EMISSIVE_SPINDRIFT')

ROCK_MASK = r'''
// ---- P89 mountain rock-face coverage (shared by albedo / normal / PBR / emissive) ----
float mtnAlt = saturate((P.z * 0.01 - RockAltLow) / max(RockAltHigh - RockAltLow, 1.0));
float mtnNoise = (E0 * 2.0 + E1) * RockAltBreak * (mtnAlt * (1.0 - mtnAlt) * 4.0);
float mtnRock = smoothstep(0.0, 1.0, saturate(mtnAlt + mtnNoise));
// P91 高海拔全覆盖：沉积沙层只在山脚过渡带（mtnAlt<0.65）允许削减岩石；mtnAlt≥0.65 之后山体 100% 岩石贴图，不再露沙斑块
float mtnDepositCut = saturate(spDeposit * RockDepositCut) * (1.0 - smoothstep(0.30, 0.65, mtnAlt));
mtnRock *= (1.0 - mtnDepositCut) * inMap;
float slope = saturate(max((1.0 - Nz) * RockSharp - RockBias, mtnRock));
'''

def inject_rock_mask(src, label):
    anchor = 'wGravel *= wI18; wRubble *= wI18; wBase *= wI18;'
    assert src.count(anchor) == 1, 'P89 rock-mask anchor mismatch in ' + label
    return src.replace(anchor, anchor + '\n' + ROCK_MASK)

ALBEDO_HEAD = inject_rock_mask(ALBEDO_HEAD, 'ALBEDO_HEAD')
NORMAL_HEAD = inject_rock_mask(NORMAL_HEAD, 'NORMAL_HEAD')
PBR_HEAD = inject_rock_mask(PBR_HEAD, 'PBR_HEAD')
EMISSIVE_SPINDRIFT = inject_rock_mask(EMISSIVE_SPINDRIFT, 'EMISSIVE_SPINDRIFT')


# ====================================================================================================================
# P96 地形材质单节点融合（性能）：旧实现用 4 个独立 Custom 节点（albedo/normal/PBR/spindrift emissive），每个节点都各自
# 重算整套公共头（frWarp 8×sin、splat 2 次采样、P18 3×FR_GradN2D + 8 次 pow、ROCK_MASK、风场、FR_Sand 涟漪高度场），
# 并在同一张像素上重复采样相同的 NR/岩石/Cliff 贴图。实测 CHEAPTERRAIN A/B 省 4~6ms GPU，地形着色器是 BasePass 最大单项。
# 这里把四者合并为一个多输出 Custom 节点（UE 5.9 AdditionalOutputs：OutNormal/OutPBR/OutEmissive + return=BaseColor）：
#   · 公共头只算一次（少 3 套 splat/wobble/P18/pow/rockmask）；
#   · FR_Sand：ALBEDO 的 fFine/fMed 中心值直接供 NORMAL 差分复用（6~8 次 → 4 次）；
#   · 逐层：albedo 与 normal/PBR 共用同一块 HeightAtlas 高度采样、同一张 <tex>_NR 采样；
#   · 岩石：albedo/normal/PBR 共用 RockFace/Cliff/RockFace_NR 采样 + 三向权重。
# 视觉公式与原四节点逐项一致（仅 PBR 的层 NR 采样改为与法线一致的视差偏移采样、岩石 PBR 复用视差后的 RockFace_NR）。
# ====================================================================================================================
FUSED_LAYER = r'''
if (@w@ > 0.0002) {
float fmL = farMix * 0.85;
float selL = selBase * (1.0 - 0.55 * farMix);
float hP = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, @pt@, float2(@cpx@, @cpy@))).r;
float hS = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, @st@, float2(@csx@, @csy@))).r;
float hMix = lerp(hP, hS, saturate(selL + (hS - hP) * HeightStrength));
float2 pmP = pmT - pSign * ((hMix - 0.5) * ParallaxDepth);
float4 aP = Texture2DSample(@p@Obj, @p@ObjSampler, pmP / @pt@);
float4 aS = Texture2DSample(@s@Obj, @s@ObjSampler, pmP / @st@);
float3 lcP = aP.rgb;
float3 lcS = aS.rgb;
float opP = aP.a;
float opS = aS.a;
if (fmL > 0.0002) {
float4 aP2 = Texture2DSample(@p@Obj, @p@ObjSampler, pmP / (@pt@ * 2.37) + float2(0.37, 0.19));
float4 aS2 = Texture2DSample(@s@Obj, @s@ObjSampler, pmP / (@st@ * 2.37) + float2(0.61, 0.43));
lcP = lerp(aP.rgb, aP2.rgb, fmL);
lcS = lerp(aS.rgb, aS2.rgb, fmL);
opP = lerp(aP.a, aP2.a, fmL);
opS = lerp(aS.a, aS2.a, fmL);
}
float selA = saturate(selL + (opS - opP) * OpBlend);
float selH = lerp(selA, saturate(selL + (hS - hP) * HeightStrength), saturate(HeightBlend));
float3 lc = lerp(lcP, lcS, selH);
float crev = saturate(1.0 - lerp(opP, opS, selH));
lc = lerp(lc, sandFill, crev * VoidFill * saturate((Nz - 0.30) * 2.2));
lc = lerp(lc, float3(@tr@, @tg@, @tb@), farA);
lc *= macro * @g@;
albedo = albedo * (1.0 - @w@) + lc * @w@;
// P96 融合：法线 + 粗糙度/AO 复用 hP 与同一个 <tex>_NR 采样
float2 pmPn = pmT - pSign * ((hP - 0.5) * ParallaxDepth);
float4 nrA = Texture2DSample(@p@NObj, @p@NObjSampler, pmPn / @pt@);
float3 lnA = FR_UnpackNR(nrA);
float3 lnB = FR_UnpackNR(Texture2DSample(@p@NObj, @p@NObjSampler, pmPn / (@pt@ * 2.37) + float2(0.37, 0.19)));
float3 ln = normalize(lerp(lnA, lnB, selBase));
n = normalize(lerp(n, ln, @w@));
rr = lerp(rr, lerp(nrA.b, @rs@, selBase), @w@);
ao = lerp(ao, lerp(nrA.a, @aos@, selBase), @w@);
}
'''

FUSED_ROCK = r'''
if (slope > 0.0002) {
float hRk = Texture2DSample(HeightAtlas, HeightAtlasSampler, FR_AtlasUV(pmT, RockTile, float2(@rcx@, @rcy@))).r - 0.5;
float2 pmRk = pmT - pSign * (hRk * ParallaxDepth * 1.6);
float3 nWk = normalize(NormalWS);
float wfRaw = smoothstep(0.58, 0.95, Nz);
float wcRaw = 1.0 - smoothstep(0.28, 0.72, Nz);
float rwCliff = max(wcRaw, 0.18);
float rwFace = max(wfRaw, 0.18);
float rwSide = max(1.0 - wfRaw - wcRaw, 0.22);
float rwSum = max(rwCliff + rwFace + rwSide, 1e-4);
rwCliff /= rwSum; rwFace /= rwSum; rwSide /= rwSum;
float invRockT = 1.0 / max(RockTile, 1.0);
float invCliff = 1.0 / max(CliffTile, 1.0);
float3 rFace = Texture2DSample(RockTexObj, RockTexObjSampler, pmRk * invRockT).rgb;
float2 sideUV = float2((lx + ly) * 0.7071 * invRockT, P.z * 0.01 * invRockT);
float3 rSide = Texture2DSample(RockTexObj, RockTexObjSampler, sideUV).rgb;
float2 cuvY = float2(P.y * 0.01, P.z * 0.01) * invCliff;
float2 cuvX = float2(lx, P.z * 0.01) * invCliff;
float cAbsX = abs(nWk.x); float cAbsY = abs(nWk.y); float cSum = max(cAbsX + cAbsY, 1e-4);
float cwx = cAbsX / cSum; float cwy = cAbsY / cSum;
float3 cWallX = Texture2DSample(CliffTexObj, CliffTexObjSampler, cuvY).rgb;
float3 cWallY = Texture2DSample(CliffTexObj, CliffTexObjSampler, cuvX).rgb;
float3 rCliff = cWallX * cwx + cWallY * cwy;
float3 rTex = rFace * rwFace + rSide * rwSide + rCliff * rwCliff;
float rLum = max(dot(rTex, float3(0.299, 0.587, 0.114)), 0.05);
float3 rockTone = float3(1.04, 0.93, 0.80);
rTex = lerp(rTex, rLum * rockTone, 0.60);
float3 rockCol = lerp(rTex, float3(0.600, 0.470, 0.340) * rockTone, farA * 0.80);
rockCol = lerp(rockCol, rockCol * (0.86 + 0.20 * sin(lx * 0.0017 + ly * 0.0013)), 0.5);
rockCol *= RockBoost;
albedo = lerp(albedo, rockCol, slope);
float mtnLook = saturate(mtnRock);
float3 mRock = lerp(rockCol, rLum * rockTone, 0.45);
mRock = lerp(mRock, float3(0.215, 0.175, 0.140) * rockTone, 0.26);
mRock = lerp(mRock, float3(0.210, 0.170, 0.140) * rockTone, farF * 0.50);
// P98 山体岩层：16m 沉积岩层带（两层频率 + 走向挠曲）+ 暖/冷岩层色调 + 崖面垂向冲刷条纹 + 凹层压暗
float strWarp = 0.55 * sin(lx * 0.0023 + ly * 0.0019 + 0.7) + 0.35 * sin(ly * 0.0061 - lx * 0.0047 + 1.7);
float strCoord = P.z * 0.01 / 24.0 + strWarp * 0.42 + 0.12 * sin(lx * 0.013 - ly * 0.017);
float strB1 = sin(strCoord * 6.28318) * 0.5 + 0.5;
float strB2 = sin(strCoord * 15.7 + 1.3) * 0.5 + 0.5;
float mStrata = lerp(0.83, 1.17, strB1) * lerp(0.91, 1.07, strB2);
float strTint = sin(lx * 0.0011 - ly * 0.0009 + strB1 * 2.0) * 0.5 + 0.5;
float3 mTone = lerp(float3(0.93, 0.95, 0.98), float3(1.10, 0.96, 0.80), saturate(0.25 + 0.55 * strTint + 0.20 * strB2));
mRock *= mTone;
float vStreak = sin((lx + ly * 1.7) * 0.018 + strWarp * 3.0) * 0.5 + sin((lx * 1.3 - ly) * 0.043 + 1.9) * 0.5;
vStreak = smoothstep(0.15, 0.85, vStreak);
mRock *= lerp(1.0, 0.80, vStreak * rwCliff * 0.65);
mRock *= mStrata * lerp(1.04, 1.14, rwCliff);
float mCav = saturate((rLum - 0.045) / 0.17);
mRock *= lerp(0.52, 1.14, mCav);
albedo = lerp(albedo, mRock, mtnLook * slope);
float4 nrRockFace = Texture2DSample(RockNObj, RockNObjSampler, pmRk * invRockT);
float4 nrRockSide = Texture2DSample(RockNObj, RockNObjSampler, sideUV);
float3 nFace = normalize(FR_UnpackNR(nrRockFace));
float3 nSide = normalize(FR_UnpackNR(nrRockSide));
float2 nxyX = Texture2DSample(CliffNObj, CliffNObjSampler, cuvY).rg * 2.0 - 1.0;
float2 nxyY = Texture2DSample(CliffNObj, CliffNObjSampler, cuvX).rg * 2.0 - 1.0;
float3 cnX = float3(nxyX, sqrt(saturate(1.0 - dot(nxyX, nxyX))));
float3 cnY = float3(nxyY, sqrt(saturate(1.0 - dot(nxyY, nxyY))));
float3 nCWX = float3(sign(nWk.x) * cnX.z, cnX.x, cnX.y);
float3 nCWY = float3(cnY.x, sign(nWk.y) * cnY.z, cnY.y);
float3 nCliffW = normalize(nCWX * cwx + nCWY * cwy);
float3 wFlat = float3(nWk.x, nWk.y, 0.0);
float3 cFlat = float3(nCliffW.x, nCliffW.y, 0.0);
nCliffW = (dot(wFlat, cFlat) < 0.0) ? float3(-nCliffW.x, -nCliffW.y, abs(nCliffW.z)) : nCliffW;
float3 nRock = normalize(nFace * rwFace + nSide * rwSide + nCliffW * rwCliff);
nRock.xy *= 1.0 + 0.55 * saturate(mtnRock);
nRock = normalize(nRock);
n = normalize(lerp(n, nRock, slope));
float cLum = dot(rCliff, float3(0.299, 0.587, 0.114));
float rCliffR = lerp(0.92, 0.60, saturate(cLum * 1.55));
float aCliff = saturate(0.58 + 0.55 * cLum);
float rRock = nrRockFace.b * rwFace + nrRockSide.b * rwSide + rCliffR * rwCliff;
float aRock = nrRockFace.a * rwFace + nrRockSide.a * rwSide + aCliff * rwCliff;
// P98 岩层凹槽环境遮蔽 + 粗糙度分层（与 albedo 岩层带同步）
aRock *= lerp(0.86, 1.0, saturate(strB1 * 0.75 + 0.25 * strB2));
rRock = saturate(rRock * lerp(0.92, 1.06, strB2));
rr = lerp(rr, rRock, slope);
ao = lerp(ao, aRock, slope);
}
'''

FUSED_TAILS = r'''
// ---- albedo tail (P3/P6/P10 ripple shading / gust / saltation) ----
float ripT = saturate(ripH * 0.5 + 0.5);
albedo *= 1.0 + sandW * (1.0 - slope) * (0.08 * ripH);
albedo *= lerp(float3(0.975, 0.965, 0.950), float3(1.040, 1.022, 0.990), ripT * sandW * (1.0 - slope));
albedo *= 1.0 + sandW * (1.0 - slope) * 0.10 * (gust - 0.45) * ws;
albedo += streakW * sandW * (1.0 - slope) * float3(0.30, 0.245, 0.165) * (0.70 + 0.30 * ripH);
// ---- normal: ripple cross-wind slope (reuse fFine/fMed centre values -> 2 fewer FR_Sand calls) ----
float2 rP = float2(-wd.y, wd.x);
float slopeFine = 0.0, slopeMed = 0.0, slopeFar = 0.0;
if (fineV > 0.002) { float eF = 0.012; float s0 = fFine * 0.5 + 0.42; slopeFine = (FR_Sand(rp + float2(0.0, eF), tW) - s0) / eF; }
if (medV > 0.002) { float eM = 0.09; float2 rpM = rp * 0.16 + float2(17.0, 9.0); float s0m = fMed * 0.5 + 0.42; slopeMed = (FR_Sand(rpM + float2(0.0, eM), tW + 0.8) - s0m) / eM; }
if (farV > 0.002) slopeFar = 0.33 * cos(phL);
float dhdr = ripAmp * (fineV * slopeFine * 0.052 + medV * slopeMed * 0.240 + farV * slopeFar * 0.300);
n = normalize(n + float3(-dhdr * rP.x, -dhdr * rP.y, 0.0) * sandW * (1.0 - slope) * 0.46);
n = normalize(lerp(float3(0.0, 0.0, 1.0), n, 1.0 - lerp(0.93, 0.30, saturate(mtnRock)) * farF));
// ---- PBR tail: AO / cavity / vegetation-soil wetness ----
float vegM = saturate(sB.a);
ao = saturate(ao);
float aoOut = saturate(lerp(1.0, ao, AOStrength));
float cav = saturate(lerp(1.0, ao, AOCavity));
float wetBare = saturate(Wetness);
float wetVeg = saturate(Wetness * VegRainMul + VegWetness * VegRetain + VegDamp);
float wet = lerp(wetBare, wetVeg, vegM);
rr = lerp(rr, rr * 0.14, wet);
cav *= lerp(1.0, 0.55, wet);
// ---- spindrift emissive ----
float2 qE = float2(gPos * 0.085 - WindPhase * 1.15, gLat * 0.42);
float eN1 = FR_GradN2D(qE, tW);
float eN2 = FR_GradN2D(qE * float2(2.3, 1.7) + float2(1.7, 4.1), tW + 1.3);
float veil = eN1 * 0.60 + eN2 * 0.40;
veil = smoothstep(0.50, 0.80, veil);
float eN3 = FR_GradN2D(float2(qE.x * 0.42, qE.y * 0.8) + float2(5.2, 2.6), tW * 0.6);
veil *= 0.30 + 0.70 * smoothstep(0.35, 0.75, eN3);
float visE = saturate(1.0 - (Depth - 6500.0) / 62000.0);
float eV = veil * visE * sandW * (1.0 - slope) * (0.16 + 0.62 * saturate(WindStrength)) * WindLight;
OutNormal = n * 0.5 + 0.5;
OutPBR = float4(saturate(rr), aoOut, saturate(cav), 1.0);
OutEmissive = float3(1.0, 0.74, 0.46) * eV * 0.17;
return float4(albedo.rgb * saturate(cav), 1.0);
'''


def cell2(name):
    c, r = CELL[name]
    return ('%d.0' % c, '%d.0' % r)


def main():
    names = ['T_Sinai_Grain', 'T_Sinai_Grain_NR', 'T_PH_RockFace', 'T_PH_RockFace_NR', 'T_Sinai_Cliff', 'T_Sinai_Cliff_N',
             'SinaiSplatA', 'SinaiSplatB', ATLAS_TEX]
    for L in LAYERS:
        names += [L[1], L[2], L[1] + '_NR']
    # dedupe preserving order
    seen = set()
    texs = {}
    for nm in names:
        if nm in seen:
            continue
        seen.add(nm)
        texs[nm] = EAL.load_asset(BASE + '/Textures/' + nm)
        if not texs[nm]:
            log('MISSING ' + nm)
            return
    log('terrain textures present: %d' % len(texs))

    # ---- P6 wind driver: Material Parameter Collection sampled by the albedo / normal / emissive custom nodes ----
    mpc, mpc_ids = ensure_wind_mpc()
    if mpc is None:
        log('ABORT: MPC_FuelWind unavailable')
        return

    # ---- build custom code + parameter lists ----
    rc = cell2('T_PH_RockFace')
    alb_code = ALBEDO_HEAD + ALBEDO_BASE
    for i, (nm, tp, ts, pt, st, tint, gain) in enumerate(LAYERS):
        cp = cell2(tp)
        cs = cell2(ts)
        alb_code += ALBEDO_LAYER.format(
            p=tp, s=ts, pt='%.2f' % pt, st='%.2f' % st, w='w' + nm, g='%.2f' % gain,
            tr='%.3f' % tint[0], tg='%.3f' % tint[1], tb='%.3f' % tint[2],
            cpx=cp[0], cpy=cp[1], csx=cs[0], csy=cs[1])
    alb_code += ALBEDO_ROCK.format(rcx=rc[0], rcy=rc[1])
    nrm_code = NORMAL_HEAD
    for i, (nm, tp, ts, pt, st, tint, gain) in enumerate(LAYERS):
        cp = cell2(tp)
        nrm_code += NORMAL_LAYER.format(p=tp, pt='%.2f' % pt, w='w' + nm, cpx=cp[0], cpy=cp[1])
    nrm_code += NORMAL_ROCK.format(rcx=rc[0], rcy=rc[1])

    path = BASE + '/Materials/M_SinaiTerrain'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiTerrain', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)

    p_boost = scalar_param(mat, 'Boost', 1.0, -2600, -760)
    p_rboost = scalar_param(mat, 'RockBoost', 1.68, -2600, -660)
    p_rtile = scalar_param(mat, 'RockTile', 32.0, -2600, -560)
    p_rsharp = scalar_param(mat, 'RockSharp', 3.6, -2600, -460)
    p_rbias = scalar_param(mat, 'RockBias', 0.34, -2600, -360)
    # P89 mountain rock-face coverage (altitude in metres; see ROCK_MASK)
    # DEM altitude bands: coastline / erg < 120 m, foothill plateaus 120-420 m (salt basin, south dune maze),
    # mountain massif 420-580 m transition, > 580 m full rock face (all summits up to 1274 m).
    p_rlow = scalar_param(mat, 'RockAltLow', 420.0, -2600, -300)
    p_rhigh = scalar_param(mat, 'RockAltHigh', 580.0, -2600, -240)
    p_rbreak = scalar_param(mat, 'RockAltBreak', 0.22, -2600, -180)
    p_rcut = scalar_param(mat, 'RockDepositCut', 1.25, -2600, -120)
    # P91: cliff (T_Sinai_Cliff) world tile in metres for the 3-way rock coverage
    p_clifftile = scalar_param(mat, 'CliffTile', 6.0, -2600, -60)
    rock_alt_in = [('RockAltLow', p_rlow), ('RockAltHigh', p_rhigh), ('RockAltBreak', p_rbreak),
                   ('RockDepositCut', p_rcut)]
    p_voidfill = scalar_param(mat, 'VoidFill', 0.82, -2600, -260)
    # P18 natural-transition tunables (shared by all four custom nodes; see P18_TRANSITION)
    p_erode = scalar_param(mat, 'Erode', 0.62, -2600, -1520)
    p_sharp = scalar_param(mat, 'Sharp', 2.20, -2600, -1460)
    p_apron = scalar_param(mat, 'Apron', 0.85, -2600, -1400)
    p_opblend = scalar_param(mat, 'OpBlend', 0.60, -2600, -1340)
    # P20 height-atlas tunables (albedo + normal custom nodes)
    p_parallax = scalar_param(mat, 'Parallax', 1.0, -2900, -1340)
    p_pdepth = scalar_param(mat, 'ParallaxDepth', 0.08, -2900, -1280)
    p_hblend = scalar_param(mat, 'HeightBlend', 1.0, -2900, -1220)
    p_hstr = scalar_param(mat, 'HeightStrength', 1.8, -2900, -1160)
    p_ao_str = scalar_param(mat, 'AOStrength', 0.65, -2600, -1380)
    p_ao_cav = scalar_param(mat, 'AOCavity', 0.12, -2600, -1320)
    p_spec = scalar_param(mat, 'Specular', 0.30, -640, 1480)
    campos = expr(mat, unreal.MaterialExpressionCameraPositionWS, -2900, 60)

    wp = expr(mat, unreal.MaterialExpressionWorldPosition, -2600, 120)
    try:
        wp.set_editor_property('world_position_shader_offset', unreal.WorldPositionIncludedOffsets.WPT_ABSOLUTE_WORLD)
    except Exception as ex:
        log('wpos: %s' % ex)
    nws = expr(mat, unreal.MaterialExpressionVertexNormalWS, -2600, 320)
    depth_node = expr(mat, unreal.MaterialExpressionPixelDepth, -2600, 900)

    # P6 wind parameters (MPC_FuelWind, driven per frame by AFuelWorld::UpdateWeatherVisuals)
    w_phase = mpc_param(mat, mpc, mpc_ids, 'WindPhase', -2600, -1120)
    w_strength = mpc_param(mat, mpc, mpc_ids, 'WindStrength', -2600, -1060)
    w_light = mpc_param(mat, mpc, mpc_ids, 'WindLight', -2600, -1000)
    w_dir = mpc_param(mat, mpc, mpc_ids, 'WindDir', -2600, -940)
    wind_in = [('WindPhase', w_phase), ('WindStrength', w_strength), ('WindDir', w_dir)]

    # ---- P51 全局湿润（MPC_FuelWet：Wetness 雨湿 + VegWetness 植被保水），只进 PBR 节点（粗糙度 + 反照率压暗）----
    wet_mpc = None
    wet_mpc_path = BASE + '/Materials/MPC_FuelWet'
    if EAL.does_asset_exist(wet_mpc_path):
        wet_mpc = EAL.load_asset(wet_mpc_path)
    if wet_mpc is None:
        log('ABORT: MPC_FuelWet unavailable — run Tools/build_mpc_wet.py first')
        return
    w_wet = mpc_param(mat, wet_mpc, None, 'Wetness', -2600, -820)
    w_vegwet = mpc_param(mat, wet_mpc, None, 'VegWetness', -2600, -760)
    # P51 植被湿润强度（可在 MI / 运行时调）：干地潮气 / 雨湿增益 / 保水回湿
    #   干地（Wetness=0, VegWetness=0）veg=1 时 wet=0.18 → 粗糙度 ×0.845、反照率 ×0.919（植物根部土壤常年带潮气）
    #   雷雨稳态（Wetness=0.45, VegWetness=1）：裸地 0.45；植被 0.45×1.15+0.12+0.18=0.8175
    p_vegdamp = scalar_param(mat, 'VegDamp', 0.18, -2600, -700)
    p_vegrain = scalar_param(mat, 'VegRainMul', 1.15, -2600, -640)
    p_vegret = scalar_param(mat, 'VegRetain', 0.12, -2600, -580)

    COLOR = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    NORM = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    splatA_node = tex_obj_param(mat, 'SplatATex', texs['SinaiSplatA'], COLOR, -2600, 1000)
    splatB_node = tex_obj_param(mat, 'SplatBTex', texs['SinaiSplatB'], COLOR, -2600, 1060)
    grain_node = tex_obj_param(mat, 'GrainTexObj', texs['T_Sinai_Grain'], COLOR, -2600, 1120)
    rock_node = tex_obj_param(mat, 'RockTexObj', texs['T_PH_RockFace'], COLOR, -2600, 1180)
    # P91: 3-way rock coverage cliff textures (albedo + normal; roughness/AO derived from cliff albedo luminance)
    cliff_node = tex_obj_param(mat, 'CliffTexObj', texs['T_Sinai_Cliff'], COLOR, -2600, 1240)
    cliff_n_node = tex_obj_param(mat, 'CliffNObj', texs['T_Sinai_Cliff_N'], NORM, -2100, 1240)
    # P20 height atlas sampler: import_height_maps.py stores it TC_GRAYSCALE + sRGB off, which requires the
    # LinearGrayscale sampler type (MaterialExpressions.cpp: TC_Grayscale && !SRGB -> SAMPLERTYPE_LinearGrayscale).
    GRAY = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    try:
        acs = texs[ATLAS_TEX].get_editor_property('compression_settings')
        log('atlas compression: %s srgb=%s' % (acs, texs[ATLAS_TEX].get_editor_property('srgb')))
        if acs == unreal.TextureCompressionSettings.TC_GRAYSCALE:
            for en in ('SAMPLERTYPE_LINEAR_GRAYSCALE', 'SAMPLERTYPE_GRAYSCALE'):
                if hasattr(unreal.MaterialSamplerType, en):
                    GRAY = getattr(unreal.MaterialSamplerType, en)
                    break
        elif acs == unreal.TextureCompressionSettings.TC_MASKS:
            GRAY = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
    except Exception as ex:
        log('atlas sampler probe: %s' % ex)
    log('atlas sampler type: %s' % GRAY)
    atlas_node = tex_obj_param(mat, 'HeightAtlas', texs[ATLAS_TEX], GRAY, -2900, 1240)
    alb_inputs = ['WorldPos', 'NormalWS', 'SplatATex', 'SplatBTex', 'GrainTexObj', 'RockTexObj', 'CliffTexObj']
    alb_conns = [('WorldPos', wp), ('NormalWS', nws),
                 ('SplatATex', splatA_node), ('SplatBTex', splatB_node),
                 ('GrainTexObj', grain_node), ('RockTexObj', rock_node), ('CliffTexObj', cliff_node)]
    # albedo texture object params (name = <tex>Obj for both primary and secondary); the coverage/opacity mask is
    # stored in the albedo alpha channel (P10), so the crevice fill costs zero extra samplers
    y = 1040
    seen_p = set()
    for nm, tp, ts, pt, st, tint, gain in LAYERS:
        for tn in (tp, ts):
            if tn in seen_p:
                continue
            seen_p.add(tn)
            pn = tn + 'Obj'
            alb_inputs.append(pn)
            alb_conns.append((pn, tex_obj_param(mat, pn, texs[tn], COLOR, -2600, y)))
            y -= 55
    alb_inputs += ['VoidFill']
    alb_conns += [('VoidFill', p_voidfill)]
    alb_inputs += ['Boost', 'RockBoost', 'RockTile', 'CliffTile', 'RockSharp', 'RockBias', 'Depth']
    alb_conns += [('Boost', p_boost), ('RockBoost', p_rboost), ('RockTile', p_rtile), ('CliffTile', p_clifftile),
                  ('RockSharp', p_rsharp), ('RockBias', p_rbias), ('Depth', depth_node)]
    alb_inputs += [nm for nm, _ in rock_alt_in]
    alb_conns += rock_alt_in
    alb_inputs += [nm for nm, _ in wind_in]
    alb_conns += wind_in
    alb_inputs += ['OpBlend', 'Erode', 'Sharp', 'Apron']
    alb_conns += [('OpBlend', p_opblend), ('Erode', p_erode), ('Sharp', p_sharp), ('Apron', p_apron)]
    alb_inputs += ['HeightAtlas', 'CamPos', 'Parallax', 'ParallaxDepth', 'HeightBlend', 'HeightStrength']
    alb_conns += [('HeightAtlas', atlas_node), ('CamPos', campos), ('Parallax', p_parallax), ('ParallaxDepth', p_pdepth),
                  ('HeightBlend', p_hblend), ('HeightStrength', p_hstr)]
    log('alb_inputs=%d %s' % (len(alb_inputs), alb_inputs))
    custom = add_custom(mat, alb_code, alb_inputs, alb_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT4, -1500, -320, preamble=SAND_PREAMBLE)
    out_rgb = mask_rgba(mat, custom, True, True, True, False, -1100, -420)
    out_slope = mask_rgba(mat, custom, False, False, False, True, -1100, -240)

    # P10 combined normal-xy + roughness + AO maps (<tex>_NR, RGBA linear). One node per texture, shared by the normal
    # node (rg -> tangent normal) and the roughness node (b -> roughness), so the sampler budget stays at 27 / 32.
    LIN = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    nr_nodes = {}
    grain_nr = tex_obj_param(mat, 'GrainNObj', texs['T_Sinai_Grain_NR'], LIN, -1500, 1120)
    rock_nr = tex_obj_param(mat, 'RockNObj', texs['T_PH_RockFace_NR'], LIN, -1500, 1180)
    y = 1040
    prim_order = []
    for nm, tp, ts, pt, st, tint, gain in LAYERS:
        pn = tp + 'NObj'
        nr_nodes[tp] = tex_obj_param(mat, pn, texs[tp + '_NR'], LIN, -1500, y)
        prim_order.append(tp)
        y -= 55
    # ── P96 融合单节点（性能优化）；FR_TERRAIN_UNFUSED=1 可回退到旧的四节点实现做 A/B ──
    if os.environ.get('FR_TERRAIN_UNFUSED', '0') != '1':
        f_code = ALBEDO_HEAD + ALBEDO_BASE
        f_code += r'''
float4 P96GrainNR = Texture2DSample(GrainNObj, GrainNObjSampler, pmT / 42.0);
float3 n = normalize(FR_UnpackNR(P96GrainNR));
float rr = wBase * P96GrainNR.b;
float ao = wBase * P96GrainNR.a;
'''
        for nm, tp, ts, pt, st, tint, gain in LAYERS:
            cp = cell2(tp)
            cs = cell2(ts)
            blk = FUSED_LAYER
            for k, v in (('@w@', 'w' + nm), ('@p@', tp), ('@s@', ts), ('@pt@', '%.2f' % pt), ('@st@', '%.2f' % st),
                         ('@g@', '%.2f' % gain), ('@tr@', '%.3f' % tint[0]), ('@tg@', '%.3f' % tint[1]), ('@tb@', '%.3f' % tint[2]),
                         ('@cpx@', cp[0]), ('@cpy@', cp[1]), ('@csx@', cs[0]), ('@csy@', cs[1]),
                         ('@rs@', '%.2f' % RSEC[nm]), ('@aos@', '%.2f' % AOSEC[nm])):
                blk = blk.replace(k, v)
            f_code += blk
        f_code += FUSED_ROCK.replace('@rcx@', rc[0]).replace('@rcy@', rc[1])
        f_code += FUSED_TAILS
        f_inputs = list(alb_inputs)
        f_conns = list(alb_conns)
        f_inputs.append('WindLight'); f_conns.append(('WindLight', w_light))
        f_inputs += ['GrainNObj', 'RockNObj', 'CliffNObj']
        f_conns += [('GrainNObj', grain_nr), ('RockNObj', rock_nr), ('CliffNObj', cliff_n_node)]
        for tn in prim_order:
            pn = tn + 'NObj'
            f_inputs.append(pn); f_conns.append((pn, nr_nodes[tn]))
        f_inputs += ['AOStrength', 'AOCavity', 'Wetness', 'VegWetness', 'VegDamp', 'VegRainMul', 'VegRetain']
        f_conns += [('AOStrength', p_ao_str), ('AOCavity', p_ao_cav), ('Wetness', w_wet), ('VegWetness', w_vegwet),
                    ('VegDamp', p_vegdamp), ('VegRainMul', p_vegrain), ('VegRetain', p_vegret)]
        log('fused input count=%d' % len(f_inputs))
        custom_f = add_custom(mat, f_code, f_inputs, f_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT4, -1500, 200, preamble=SAND_PREAMBLE)
        outs = []
        for onm, oty in (('OutNormal', unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                         ('OutPBR', unreal.CustomMaterialOutputType.CMOT_FLOAT4),
                         ('OutEmissive', unreal.CustomMaterialOutputType.CMOT_FLOAT3)):
            co = unreal.CustomOutput()
            co.set_editor_property('output_name', onm)
            co.set_editor_property('output_type', oty)
            outs.append(co)
        custom_f.set_editor_property('additional_outputs', outs)
        ok_bc = MEL.connect_material_property(custom_f, '', unreal.MaterialProperty.MP_BASE_COLOR)
        ok_n = MEL.connect_material_property(custom_f, 'OutNormal', unreal.MaterialProperty.MP_NORMAL)
        ok_e = MEL.connect_material_property(custom_f, 'OutEmissive', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        ok_sp = MEL.connect_material_property(p_spec, '', unreal.MaterialProperty.MP_SPECULAR)
        ok_mr = ok_mg = False
        for ch, prop, yy in (('r', unreal.MaterialProperty.MP_ROUGHNESS, 1240), ('g', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, 1320)):
            mk = expr(mat, unreal.MaterialExpressionComponentMask, -560, yy)
            mk.set_editor_property('r', ch == 'r'); mk.set_editor_property('g', ch == 'g')
            mk.set_editor_property('b', False); mk.set_editor_property('a', False)
            okc = MEL.connect_material_expressions(custom_f, 'OutPBR', mk, '')
            okp = MEL.connect_material_property(mk, '', prop)
            log('fused mask %s expr=%s prop=%s' % (ch, okc, okp))
            if ch == 'r': ok_mr = okp
            else: ok_mg = okp
        log('fused connects base=%s normal=%s emissive=%s spec=%s rough=%s ao=%s' % (ok_bc, ok_n, ok_e, ok_sp, ok_mr, ok_mg))
        for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
            try:
                mat.set_editor_property(prop, True)
            except Exception:
                pass
        try:
            MEL.recompile_material(mat)
        except Exception as ex:
            log('recompile deferred: %s' % ex)
        EAL.save_loaded_asset(mat)
        log('M_SinaiTerrain rebuilt P96 fused (single multi-output custom node)')
        return
    # normal custom node
    nrm_inputs = ['WorldPos', 'NormalWS', 'SplatATex', 'SplatBTex', 'GrainNObj', 'RockNObj', 'CliffNObj'] + [tn + 'NObj' for tn in prim_order]
    nrm_conns = [('WorldPos', wp), ('NormalWS', nws),
                 ('SplatATex', splatA_node), ('SplatBTex', splatB_node),
                 ('GrainNObj', grain_nr), ('RockNObj', rock_nr), ('CliffNObj', cliff_n_node)]
    nrm_conns += [(tn + 'NObj', nr_nodes[tn]) for tn in prim_order]
    nrm_inputs += ['RockTile', 'CliffTile', 'RockSharp', 'RockBias', 'Depth']
    nrm_conns += [('RockTile', p_rtile), ('CliffTile', p_clifftile), ('RockSharp', p_rsharp), ('RockBias', p_rbias), ('Depth', depth_node)]
    nrm_inputs += [nm for nm, _ in rock_alt_in]
    nrm_conns += rock_alt_in
    nrm_inputs += [nm for nm, _ in wind_in]
    nrm_conns += wind_in
    nrm_inputs += ['Erode', 'Sharp', 'Apron']
    nrm_conns += [('Erode', p_erode), ('Sharp', p_sharp), ('Apron', p_apron)]
    nrm_inputs += ['HeightAtlas', 'CamPos', 'Parallax', 'ParallaxDepth']
    nrm_conns += [('HeightAtlas', atlas_node), ('CamPos', campos), ('Parallax', p_parallax), ('ParallaxDepth', p_pdepth)]
    log('nrm_inputs=%d %s' % (len(nrm_inputs), nrm_inputs))
    custom_n = add_custom(mat, nrm_code, nrm_inputs, nrm_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT3, -900, 520, preamble=SAND_PREAMBLE)
    MEL.connect_material_property(custom_n, '', unreal.MaterialProperty.MP_NORMAL)

    # P6 spindrift emissive: wind-blown sand veils above the dunes (shader-only, no texture cost beyond the 2 splats)
    em_inputs = ['WorldPos', 'NormalWS', 'SplatATex', 'SplatBTex', 'Depth', 'WindPhase', 'WindStrength', 'WindLight', 'WindDir']
    em_conns = [('WorldPos', wp), ('NormalWS', nws), ('SplatATex', splatA_node), ('SplatBTex', splatB_node),
                ('Depth', depth_node), ('WindPhase', w_phase), ('WindStrength', w_strength), ('WindLight', w_light),
                ('WindDir', w_dir), ('Erode', p_erode), ('Sharp', p_sharp), ('Apron', p_apron)]
    em_inputs += ['Erode', 'Sharp', 'Apron']
    em_inputs += ['RockSharp', 'RockBias']
    em_conns += [('RockSharp', p_rsharp), ('RockBias', p_rbias)]
    em_inputs += [nm for nm, _ in rock_alt_in]
    em_conns += rock_alt_in
    log('em_inputs=%d %s' % (len(em_inputs), em_inputs))
    custom_e = add_custom(mat, EMISSIVE_SPINDRIFT, em_inputs, em_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT3, -900, 900, preamble=SAND_PREAMBLE)
    MEL.connect_material_property(custom_e, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # P10/P12 per-layer roughness + AO: reads the <tex>_NR .b Roughness / .a AO channels with the exact albedo/normal
    # layer weights. One float4 custom node drives Roughness (R), Ambient Occlusion (G) and the AO cavity term on the
    # base colour (B) so the packed AO map is finally used by the renderer.
    # P13: the scanned AO maps ship with means 0.72-0.89 (whole-surface baked occlusion, not crevice-only). At full
    # strength they darkened the dune / coast / salt layers 10-28 % on top of their photo albedo -> SS2+ read as dirty
    # dark-brown next to SS1's clean base sand. AO is kept as a crevice signal instead: AOStrength 0.65 (indirect),
    # AOCavity 0.12 (albedo) instead of 1.0 / 0.38.
    # P13: ... (参数节点已在前面统一创建，供 P96 融合单节点使用)
    rgh_code = PBR_HEAD
    for nm, tp, ts, pt, st, tint, gain in LAYERS:
        rgh_code += PBR_LAYER.format(p=tp, pt='%.2f' % pt, rs='%.2f' % RSEC[nm], aos='%.2f' % AOSEC[nm], w='w' + nm)
    rgh_code += PBR_ROCK
    rgh_inputs = ['WorldPos', 'NormalWS', 'SplatATex', 'SplatBTex', 'GrainNObj', 'RockNObj', 'CliffTexObj'] + [tn + 'NObj' for tn in prim_order]
    rgh_conns = [('WorldPos', wp), ('NormalWS', nws), ('SplatATex', splatA_node), ('SplatBTex', splatB_node),
                 ('GrainNObj', grain_nr), ('RockNObj', rock_nr), ('CliffTexObj', cliff_node)]
    rgh_conns += [(tn + 'NObj', nr_nodes[tn]) for tn in prim_order]
    rgh_inputs += ['RockTile', 'CliffTile', 'RockSharp', 'RockBias', 'AOStrength', 'AOCavity']
    rgh_conns += [('RockTile', p_rtile), ('CliffTile', p_clifftile), ('RockSharp', p_rsharp), ('RockBias', p_rbias),
                  ('AOStrength', p_ao_str), ('AOCavity', p_ao_cav)]
    rgh_inputs += [nm for nm, _ in rock_alt_in]
    rgh_conns += rock_alt_in
    rgh_inputs += ['Erode', 'Sharp', 'Apron']
    rgh_conns += [('Erode', p_erode), ('Sharp', p_sharp), ('Apron', p_apron)]
    # P51 植被地面湿润：MPC_FuelWet 两个标量 + 三个强度标量参数
    rgh_inputs += ['Wetness', 'VegWetness', 'VegDamp', 'VegRainMul', 'VegRetain']
    rgh_conns += [('Wetness', w_wet), ('VegWetness', w_vegwet), ('VegDamp', p_vegdamp),
                  ('VegRainMul', p_vegrain), ('VegRetain', p_vegret)]
    log('rgh_inputs=%d %s' % (len(rgh_inputs), rgh_inputs))
    custom_r = add_custom(mat, rgh_code, rgh_inputs, rgh_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT4, -900, 1320, preamble=SAND_PREAMBLE)
    mr_r = mask_rgba(mat, custom_r, True, False, False, False, -560, 1240)
    mr_g = mask_rgba(mat, custom_r, False, True, False, False, -560, 1320)
    mr_b = mask_rgba(mat, custom_r, False, False, True, False, -560, 1400)
    MEL.connect_material_property(mr_r, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(mr_g, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    bc_cav = expr(mat, unreal.MaterialExpressionMultiply, -560, -420)
    MEL.connect_material_expressions(out_rgb, '', bc_cav, 'A')
    MEL.connect_material_expressions(mr_b, '', bc_cav, 'B')
    MEL.connect_material_property(bc_cav, '', unreal.MaterialProperty.MP_BASE_COLOR)
    # P12: specular 0.22 -> 0.30 parameter (sandy dielectric F0 ~0.024) so the roughness maps actually produce a
    # visible sun gloss / clearcoat on salt crust, mud and rock faces
    MEL.connect_material_property(p_spec, '', unreal.MaterialProperty.MP_SPECULAR)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_SinaiTerrain rebuilt P6: wind-driven sand flow via MPC_FuelWind (ripple creep, gust sheets, saltation, spindrift emissive)')


main()