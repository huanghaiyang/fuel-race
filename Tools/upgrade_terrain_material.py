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
Run: UE_EDITOR_CMD ... -run=pythonscript -script=Tools/upgrade_terrain_material.py -AllowCommandletRendering
"""
import unreal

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


def add_custom(mat, code, in_names, conns, out_type, x, y):
    custom = expr(mat, unreal.MaterialExpressionCustom, x, y)
    custom.set_editor_property('code', code)
    custom.set_editor_property('output_type', out_type)
    inputs = []
    for nm in in_names:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    for nm, node in conns:
        MEL.connect_material_expressions(node, '', custom, nm)
    return custom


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

ALBEDO_HEAD = r'''
float3 P = WorldPos;                     // world cm
float2 pm = P.xy * 0.01;                 // world metres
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
float farA = 0.93 * farF;
float farMix = saturate((Depth - 2500.0) / 12000.0);

// macro colour drift (~2.8 km / 7.5 km) keeps the 40 km erg from looking like one flat colour
float macro = 0.90 + 0.10 * sin(lx * 0.00071 + ly * 0.00043 + 0.5) + 0.06 * sin(lx * 0.00193 - ly * 0.00161 + 1.7);
macro = lerp(macro, 1.0, farF * 0.5);

// P2: blend selector between primary and secondary layer. Was a product of two sines, which forms a huge
// checkerboard / "田" lattice of ripple-vs-smooth patches across the erg. Now one warped gradient (no lattice).
float selBase = 0.5 + 0.5 * sin(lx * 0.0041 + ly * 0.0063 + 1.1 + 0.9 * sin(lx * 0.0011 - ly * 0.0017 + 0.4) + 0.35 * sin(lx * 0.0121 + ly * 0.0077 + 2.3));
selBase = smoothstep(0.30, 0.70, selBase);

// P3 procedural aeolian (wind) ripples: two world-space scales + a far megaripple band, aligned to a 32 deg wind axis.
// Fine 0.37 m crests carry the look under ~35 m, 4 m megaripples carry the mid distance, 19 m swells keep the far erg
// readable - all analytic (no tiling, no texture cost) and faded by view depth so they never moire.
float2 rW = float2(0.848, 0.530);        // wind travel direction
float2 rP = float2(-0.530, 0.848);       // crest normal (across wind)
float ra = dot(pm, rP);
float rb = dot(pm, rW);
float warp = 2.6 * sin(rb * 0.37 + ra * 0.21 + 1.3) + 1.1 * sin(rb * 1.13 - ra * 0.77 + 2.1) + 0.35 * sin(rb * 3.10 + ra * 2.30);
float phF = ra * 17.0 + warp * 1.15;
float phM = ra * 1.55 + warp * 0.55;
float phL = ra * 0.33 + warp * 0.30;
float fineV = saturate(1.0 - (Depth - 1800.0) / 3600.0);
float medV = saturate(1.0 - (Depth - 14000.0) / 42000.0);
float farV = saturate(1.0 - (Depth - 50000.0) / 130000.0);
float flatNz = saturate((Nz - 0.90) / 0.08);
float sandW = saturate(wDune + wCoast * 0.80 + wSalt * 0.10 + wBase * 0.45) * flatNz * inMap;
float ripAmp = 0.62 + 0.38 * sin(rb * 0.19 + ra * 0.27 + 0.9);
float ripH = ripAmp * (fineV * (0.62 * sin(phF) + 0.20 * sin(2.0 * phF + 0.7)) + medV * (0.68 * sin(phM) + 0.24 * sin(2.0 * phM + 1.1)) + farV * 0.55 * sin(phL));
'''

ALBEDO_BASE = r'''
// base sand: neutral grain re-tinted to pale Sinai gold (no saturated vertex colours)
float3 grain = Texture2DSample(GrainTexObj, GrainTexObjSampler, pm / 42.0).rgb;
float gLum = max(dot(grain, float3(0.299, 0.587, 0.114)), 0.05);
grain = lerp(grain, gLum.xxx, 0.55) / 0.38;
float3 baseTint = float3(0.62, 0.50, 0.34);
float3 albedo = grain * baseTint * macro * Boost;
if (outside > 0.001) {
    float3 farSand = baseTint * (0.92 + 0.16 * sin(lx * 0.00043 + ly * 0.00029) + 0.08 * sin(lx * 0.0011 - ly * 0.0009));
    albedo = lerp(albedo, farSand, outside);
}
float wR = wBase;
float3 lc;
'''

ALBEDO_LAYER = r'''
{{ // block scope: every layer repeats lcP/lcS, and all Custom nodes are concatenated into one generated function body
float3 lcP = lerp(Texture2DSample({p}Obj, {p}ObjSampler, pm / {pt}).rgb, Texture2DSample({p}Obj, {p}ObjSampler, pm / ({pt} * 2.37) + float2(0.37, 0.19)).rgb, farMix * 0.85);
float3 lcS = lerp(Texture2DSample({s}Obj, {s}ObjSampler, pm / {st}).rgb, Texture2DSample({s}Obj, {s}ObjSampler, pm / ({st} * 2.37) + float2(0.61, 0.43)).rgb, farMix * 0.85);
lc = lerp(lcP, lcS, selBase * (1.0 - 0.55 * farMix));
lc = lerp(lc, float3({tr}, {tg}, {tb}), farA);
lc *= macro * {g};
albedo = albedo * (1.0 - {w}) + lc * {w};
}}
'''

ALBEDO_ROCK = r'''
// ---- slope rock: sunlit ochre sandstone, dual projection (XY + side), lifted from dark chocolate to desert tan
float3 rTop = Texture2DSample(RockTexObj, RockTexObjSampler, pm / RockTile).rgb;
float3 rSide = Texture2DSample(RockTexObj, RockTexObjSampler, float2((lx + ly) * 0.7071 / RockTile, P.z * 0.01 / RockTile)).rgb;
float rSel = saturate(0.5 + 0.5 * sin(lx * 0.013 + ly * 0.009));
float3 rTex = lerp(rTop, rSide, saturate((1.0 - Nz) * 2.2));
float rLum = max(dot(rTex, float3(0.299, 0.587, 0.114)), 0.05);
rTex = lerp(rTex, rLum.xxx, 0.48);
float3 rockCol = lerp(rTex, float3(0.600, 0.470, 0.340), farA * 0.80);
rockCol = lerp(rockCol, rockCol * (0.86 + 0.20 * sin(lx * 0.0017 + ly * 0.0013)), 0.5);
rockCol *= RockBoost;
float slope = saturate((1.0 - Nz) * RockSharp - RockBias);
albedo = lerp(albedo, rockCol, slope);
// P3: ripple shading - crests a touch brighter / warmer, troughs cooler, strongest on low slopes
float ripT = saturate(ripH * 0.5 + 0.5);
albedo *= 1.0 + sandW * (1.0 - slope) * (0.20 * ripH);
albedo *= lerp(float3(0.93, 0.92, 0.90), float3(1.09, 1.05, 0.98), ripT * sandW * (1.0 - slope));
return float4(albedo, slope);
'''

NORMAL_HEAD = r'''
float3 P = WorldPos;
float2 pm = P.xy * 0.01;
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
float3 n = normalize(Texture2DSample(GrainNObj, GrainNObjSampler, pm / 42.0).rgb * 2.0 - 1.0);
float3 ln;
// P3 procedural ripple normal (same field as the albedo ripple block)
float2 rW = float2(0.848, 0.530);
float2 rP = float2(-0.530, 0.848);
float ra = dot(pm, rP);
float rb = dot(pm, rW);
float warp = 2.6 * sin(rb * 0.37 + ra * 0.21 + 1.3) + 1.1 * sin(rb * 1.13 - ra * 0.77 + 2.1) + 0.35 * sin(rb * 3.10 + ra * 2.30);
float phF = ra * 17.0 + warp * 1.15;
float phM = ra * 1.55 + warp * 0.55;
float phL = ra * 0.33 + warp * 0.30;
float fineV = saturate(1.0 - (Depth - 1800.0) / 3600.0);
float medV = saturate(1.0 - (Depth - 14000.0) / 42000.0);
float farV = saturate(1.0 - (Depth - 50000.0) / 130000.0);
float flatNz = saturate((Nz - 0.90) / 0.08);
float sandW = saturate(wDune + wCoast * 0.80 + wSalt * 0.10 + wBase * 0.45) * flatNz * inMap;
float ripAmp = 0.62 + 0.38 * sin(rb * 0.19 + ra * 0.27 + 0.9);
float dF = 17.0 * (0.62 * cos(phF) + 0.40 * cos(2.0 * phF + 0.7));
float dM = 1.55 * (0.68 * cos(phM) + 0.48 * cos(2.0 * phM + 1.1));
float dL = 0.33 * 0.55 * cos(phL);
float dhdr = ripAmp * (fineV * dF * 0.026 + medV * dM * 0.150 + farV * dL * 0.520);
'''

NORMAL_LAYER = r'''
float3 lnA_{w} = Texture2DSample({p}NObj, {p}NObjSampler, pm / {pt}).rgb * 2.0 - 1.0;
float3 lnB_{w} = Texture2DSample({p}NObj, {p}NObjSampler, pm / ({pt} * 2.37) + float2(0.37, 0.19)).rgb * 2.0 - 1.0;
ln = normalize(lerp(lnA_{w}, lnB_{w}, selBase));
n = normalize(lerp(n, ln, {w}));
'''

NORMAL_ROCK = r'''
float invT = 1.0 / max(RockTile, 1.0);
float3 nTop = normalize(Texture2DSample(RockNObj, RockNObjSampler, pm * invT).rgb * 2.0 - 1.0);
float3 nSide = normalize(Texture2DSample(RockNObj, RockNObjSampler, float2((lx + ly) * 0.7071 * invT, P.z * 0.01 * invT)).rgb * 2.0 - 1.0);
float3 nRock = lerp(nTop, nSide, saturate((1.0 - Nz) * 2.2));
float slope = saturate((1.0 - Nz) * RockSharp - RockBias);
n = normalize(lerp(n, nRock, slope));
// P3: add the analytic ripple slope onto tangent XY (world-planar UV => T ~ +X, B ~ +Y)
n = normalize(n + float3(-dhdr * rP.x, -dhdr * rP.y, 0.0) * sandW * (1.0 - slope) * 0.90);
n = normalize(lerp(float3(0.0, 0.0, 1.0), n, 1.0 - 0.93 * farF));
return n * 0.5 + 0.5;
'''


def main():
    names = ['T_Sinai_Grain', 'T_Sinai_Grain_N', 'T_PH_RockFace', 'T_PH_RockFace_N', 'SinaiSplatA', 'SinaiSplatB']
    for L in LAYERS:
        names += [L[1], L[1] + '_N', L[2], L[2] + '_N']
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

    # ---- build custom code + parameter lists ----
    alb_code = ALBEDO_HEAD + ALBEDO_BASE
    for i, (nm, tp, ts, pt, st, tint, gain) in enumerate(LAYERS):
        alb_code += ALBEDO_LAYER.format(
            p=tp, s=ts, pt='%.2f' % pt, st='%.2f' % st, w='w' + nm, g='%.2f' % gain,
            tr='%.3f' % tint[0], tg='%.3f' % tint[1], tb='%.3f' % tint[2])
    alb_code += ALBEDO_ROCK
    nrm_code = NORMAL_HEAD
    for i, (nm, tp, ts, pt, st, tint, gain) in enumerate(LAYERS):
        nrm_code += NORMAL_LAYER.format(p=tp, pt='%.2f' % pt, w='w' + nm)
    nrm_code += NORMAL_ROCK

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
    p_rsand = scalar_param(mat, 'RoughSand', 0.93, -2600, -160)
    p_rrock = scalar_param(mat, 'RoughRock', 0.82, -2600, -60)

    wp = expr(mat, unreal.MaterialExpressionWorldPosition, -2600, 120)
    try:
        wp.set_editor_property('world_position_shader_offset', unreal.WorldPositionIncludedOffsets.WPT_ABSOLUTE_WORLD)
    except Exception as ex:
        log('wpos: %s' % ex)
    nws = expr(mat, unreal.MaterialExpressionVertexNormalWS, -2600, 320)
    depth_node = expr(mat, unreal.MaterialExpressionPixelDepth, -2600, 900)

    COLOR = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    NORM = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    splatA_node = tex_obj_param(mat, 'SplatATex', texs['SinaiSplatA'], COLOR, -2600, 1000)
    splatB_node = tex_obj_param(mat, 'SplatBTex', texs['SinaiSplatB'], COLOR, -2600, 1060)
    grain_node = tex_obj_param(mat, 'GrainTexObj', texs['T_Sinai_Grain'], COLOR, -2600, 1120)
    rock_node = tex_obj_param(mat, 'RockTexObj', texs['T_PH_RockFace'], COLOR, -2600, 1180)
    alb_inputs = ['WorldPos', 'NormalWS', 'SplatATex', 'SplatBTex', 'GrainTexObj', 'RockTexObj']
    alb_conns = [('WorldPos', wp), ('NormalWS', nws),
                 ('SplatATex', splatA_node), ('SplatBTex', splatB_node),
                 ('GrainTexObj', grain_node), ('RockTexObj', rock_node)]
    y = 1040
    for nm, tp, ts, pt, st, tint, gain in LAYERS:
        for base_nm, suf in ((tp, ''), (ts, '')):
            # parameter names per layer are needed inside code as <texname>Obj -> add both albedo & normal params below
            pass
    # albedo texture object params (name = <tex>Obj for both primary and secondary)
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
    alb_inputs += ['Boost', 'RockBoost', 'RockTile', 'RockSharp', 'RockBias', 'Depth']
    alb_conns += [('Boost', p_boost), ('RockBoost', p_rboost), ('RockTile', p_rtile), ('RockSharp', p_rsharp),
                  ('RockBias', p_rbias), ('Depth', depth_node)]
    log('alb_inputs=%d %s' % (len(alb_inputs), alb_inputs))
    custom = add_custom(mat, alb_code, alb_inputs, alb_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT4, -1500, -320)
    out_rgb = mask_rgba(mat, custom, True, True, True, False, -1100, -420)
    out_slope = mask_rgba(mat, custom, False, False, False, True, -1100, -240)
    MEL.connect_material_property(out_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # normal custom node
    nrm_inputs = ['WorldPos', 'NormalWS', 'SplatATex', 'SplatBTex', 'GrainNObj', 'RockNObj']
    nrm_conns = [('WorldPos', wp), ('NormalWS', nws),
                 ('SplatATex', splatA_node), ('SplatBTex', splatB_node),
                 ('GrainNObj', tex_obj_param(mat, 'GrainNObj', texs['T_Sinai_Grain_N'], NORM, -1500, 1120)),
                 ('RockNObj', tex_obj_param(mat, 'RockNObj', texs['T_PH_RockFace_N'], NORM, -1500, 1180))]
    y = 1040
    for nm, tp, ts, pt, st, tint, gain in LAYERS:
        pn = tp + 'NObj'
        nrm_inputs.append(pn)
        nrm_conns.append((pn, tex_obj_param(mat, pn, texs[tp + '_N'], NORM, -1500, y)))
        y -= 55
    nrm_inputs += ['RockTile', 'RockSharp', 'RockBias', 'Depth']
    nrm_conns += [('RockTile', p_rtile), ('RockSharp', p_rsharp), ('RockBias', p_rbias), ('Depth', depth_node)]
    log('nrm_inputs=%d %s' % (len(nrm_inputs), nrm_inputs))
    custom_n = add_custom(mat, nrm_code, nrm_inputs, nrm_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT3, -900, 520)
    MEL.connect_material_property(custom_n, '', unreal.MaterialProperty.MP_NORMAL)

    lerp_rough = expr(mat, unreal.MaterialExpressionLinearInterpolate, -640, 1380)
    MEL.connect_material_expressions(p_rsand, '', lerp_rough, 'A')
    MEL.connect_material_expressions(p_rrock, '', lerp_rough, 'B')
    MEL.connect_material_expressions(out_slope, '', lerp_rough, 'Alpha')
    MEL.connect_material_property(lerp_rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(const(mat, 0.22, -640, 1480), '', unreal.MaterialProperty.MP_SPECULAR)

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
    log('M_SinaiTerrain rebuilt P3: procedural aeolian ripples (3 scales, albedo + normal), no-lattice selector, brighter dark layers')


main()