"""Multi-layer 40 km desert terrain material M_SinaiTerrain.

Layers (weights baked per terrain vertex; base T_Sinai_Grain takes the remainder):
  base sand   neutral 4K grain * VertexColor, 42 m world tile + 336 m macro + wind ripples
  UV1.x Dune  T_PH_DuneSand     32 m tile   (SS2/SS8 + far ergs)
  UV1.y Coast T_PH_CoastSand    28 m tile   (beach + SS4 shelf)
  UV2.x Canyon T_PH_CanyonFloor 12 m tile   (SS3 red floor)
  UV2.y Wadi  T_Sinai_WadiMud   12 m tile   (SS5 cracked riverbed)
  UV3.x Salt  T_Sinai_SaltPan   14 m tile   (SS6 sabkha)
  UV3.y Gravel T_Sinai_GravelField 10 m tile (SS9 + far reg)
  VC.a  Rubble T_PH_Rubble      20 m tile   (talus aprons / mountain skirts)
  slope rock  T_PH_RockFace     36 m dual projection (XY + (X+Y,Z)) driven by slope mask
Albedo + normal are blended by the same weights; high-frequency detail fades with distance while
macro variation and wind ripples keep the 40 km desert readable without obvious tiling.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/upgrade_terrain_material.py -unattended -nosplash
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


def coord(mat, index, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureCoordinate, x, y)
    try:
        e.set_editor_property('coordinate_index', index)
    except Exception as ex:
        log('texcoord %d: %s' % (index, ex))
    return e


def binop(mat, cls, a, aout, b, bout, x, y):
    e = expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, aout, e, 'A')
    MEL.connect_material_expressions(b, bout, e, 'B')
    return e


def mask_rgba(mat, src, r, g, b, a, x, y):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', r)
    e.set_editor_property('g', g)
    e.set_editor_property('b', b)
    e.set_editor_property('a', a)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def tex_param(mat, pname, tex, sampler, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    if tex:
        e.set_editor_property('texture', tex)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler_type %s: %s' % (pname, ex))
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


ALBEDO_CODE = r'''
float3 P = WorldPos;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);

// ---- seven layer weights (UV1/2/3 + vertex alpha); the base grain owns the remainder
float wDune   = saturate(UV1.x);
float wCoast  = saturate(UV1.y);
float wCanyon = saturate(UV2.x);
float wWadi   = saturate(UV2.y);
float wSalt   = saturate(UV3.x);
float wGravel = saturate(UV3.y);
float wRubble = saturate(RubbleW);
float wSum = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble;
float wScale = min(1.0, 0.97 / max(wSum, 0.001));
wDune *= wScale; wCoast *= wScale; wCanyon *= wScale; wWadi *= wScale;
wSalt *= wScale; wGravel *= wScale; wRubble *= wScale;

// ---- base sand grain: 42 m tile, 336 m macro, distance detail fade, wind ripples
float2 uv = P.xy / 4200.0;
float4 g = Texture2DSample(GrainTexObj, GrainTexObjSampler, uv);
// Three decorrelated macro scales (210 m / 1.55 km / 5.5 km) break the regular grid of repeated sand tiles
// in high-altitude / 40 km overview shots; near the camera the 42 m grain still dominates.
float4 mk1 = Texture2DSample(GrainTexObj, GrainTexObjSampler, P.xy / 21000.0);
float4 mk2 = Texture2DSample(GrainTexObj, GrainTexObjSampler, P.xy / 156000.0);
float4 mk3 = Texture2DSample(GrainTexObj, GrainTexObjSampler, P.xy / 546000.0);
float macro = saturate((mk1.r * 0.24 + mk2.r * 0.30 + mk3.r * 0.28 + 0.18) * 0.92 + 0.06);
float farF = saturate((Depth - 6000.0) / 55000.0);
float detail = 1.0 - 0.94 * farF;
float3 gd = lerp(float3(0.5, 0.5, 0.5), g.rgb, detail);
float ph = (P.x * 0.86 + P.y * 0.50) * 0.0040 + sin(P.y * 0.0010) * 1.5 + sin(P.x * 0.0007 + 1.1) * 1.2;
float rip = sin(ph) * (0.62 + 0.38 * sin(P.x * 0.00031 + P.y * 0.00047 + 2.0));
float sandRip = 1.0 + RippleStrength * rip * (1.0 - 0.6 * farF);
float3 farSand = VC.rgb * float3(1.10, 1.04, 0.96) * Boost * macro;
float3 col = lerp(VC.rgb * gd * Boost * macro * sandRip, farSand, farF * 0.55);

// ---- photo layers: normalise each photo to its mean luminance so VertexColor drives the Sinai hue script
if (wDune > 0.002)
{
    float3 t = Texture2DSample(DuneTexObj, DuneTexObjSampler, P.xy / 3200.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.632, detail) * 1.04 * macro;
    col = lerp(col, c, wDune);
}
if (wCoast > 0.002)
{
    float3 t = Texture2DSample(CoastTexObj, CoastTexObjSampler, P.xy / 2800.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.694, detail) * 1.02 * macro;
    col = lerp(col, c, wCoast);
}
if (wCanyon > 0.002)
{
    float3 t = Texture2DSample(CanyonTexObj, CanyonTexObjSampler, P.xy / 1200.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.434, detail) * 1.10 * macro;
    col = lerp(col, c, wCanyon);
}
if (wWadi > 0.002)
{
    float3 t = Texture2DSample(WadiTexObj, WadiTexObjSampler, P.xy / 1200.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.569, detail) * 1.06 * macro;
    col = lerp(col, c, wWadi);
}
if (wSalt > 0.002)
{
    float3 t = Texture2DSample(SaltTexObj, SaltTexObjSampler, P.xy / 1400.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.812, detail) * 1.10 * macro;
    col = lerp(col, c, wSalt);
}
if (wGravel > 0.002)
{
    float3 t = Texture2DSample(GravelTexObj, GravelTexObjSampler, P.xy / 1000.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.480, detail) * 1.00 * macro;
    col = lerp(col, c, wGravel);
}
if (wRubble > 0.002)
{
    float3 t = Texture2DSample(RubbleTexObj, RubbleTexObjSampler, P.xy / 2000.0).rgb;
    float3 c = VC.rgb * lerp(float3(1.0, 1.0, 1.0), t / 0.457, detail) * 0.98 * macro;
    col = lerp(col, c, wRubble);
}

// ---- steep canyon / mountain flanks: dual-projected T_PH_RockFace
float slope = saturate((1.0 - Nz) * RockSharp - RockBias);
float invT = 1.0 / max(RockTile, 1.0);
float2 uvTop = P.xy * invT;
float2 uvSide = float2((P.x + P.y) * 0.7071 * invT, P.z * invT);
float4 rTop = Texture2DSample(RockTexObj, RockTexObjSampler, uvTop);
float4 rSide = Texture2DSample(RockTexObj, RockTexObjSampler, uvSide);
float sideW = saturate((1.0 - Nz) * 3.0);
float3 rTex = lerp(rTop.rgb, rSide.rgb, sideW);
float3 rTexD = lerp(float3(0.5, 0.5, 0.5), rTex, 1.0 - 0.9 * farF);
float3 rock = rTexD * VC.rgb * RockBoost * macro;
col = lerp(col, rock, slope);
return float4(col, slope);
'''

NORMAL_CODE = r'''
float3 P = WorldPos;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);
float wDune   = saturate(UV1.x);
float wCoast  = saturate(UV1.y);
float wCanyon = saturate(UV2.x);
float wWadi   = saturate(UV2.y);
float wSalt   = saturate(UV3.x);
float wGravel = saturate(UV3.y);
float wRubble = saturate(RubbleW);
float wSum = wDune + wCoast + wCanyon + wWadi + wSalt + wGravel + wRubble;
float wScale = min(1.0, 0.97 / max(wSum, 0.001));
wDune *= wScale; wCoast *= wScale; wCanyon *= wScale; wWadi *= wScale;
wSalt *= wScale; wGravel *= wScale; wRubble *= wScale;

float3 n = normalize(Texture2DSample(GrainNObj, GrainNObjSampler, P.xy / 4200.0).rgb * 2.0 - 1.0);
if (wDune > 0.002)   n = lerp(n, normalize(Texture2DSample(DuneNObj, DuneNObjSampler, P.xy / 3200.0).rgb * 2.0 - 1.0), wDune);
if (wCoast > 0.002)  n = lerp(n, normalize(Texture2DSample(CoastNObj, CoastNObjSampler, P.xy / 2800.0).rgb * 2.0 - 1.0), wCoast);
if (wCanyon > 0.002) n = lerp(n, normalize(Texture2DSample(CanyonNObj, CanyonNObjSampler, P.xy / 1200.0).rgb * 2.0 - 1.0), wCanyon);
if (wWadi > 0.002)   n = lerp(n, normalize(Texture2DSample(WadiNObj, WadiNObjSampler, P.xy / 1200.0).rgb * 2.0 - 1.0), wWadi);
if (wSalt > 0.002)   n = lerp(n, normalize(Texture2DSample(SaltNObj, SaltNObjSampler, P.xy / 1400.0).rgb * 2.0 - 1.0), wSalt);
if (wGravel > 0.002) n = lerp(n, normalize(Texture2DSample(GravelNObj, GravelNObjSampler, P.xy / 1000.0).rgb * 2.0 - 1.0), wGravel);
if (wRubble > 0.002) n = lerp(n, normalize(Texture2DSample(RubbleNObj, RubbleNObjSampler, P.xy / 2000.0).rgb * 2.0 - 1.0), wRubble);

float invT = 1.0 / max(RockTile, 1.0);
float2 uvTop = P.xy * invT;
float2 uvSide = float2((P.x + P.y) * 0.7071 * invT, P.z * invT);
float3 nTop = normalize(Texture2DSample(RockNObj, RockNObjSampler, uvTop).rgb * 2.0 - 1.0);
float3 nSide = normalize(Texture2DSample(RockNObj, RockNObjSampler, uvSide).rgb * 2.0 - 1.0);
float sideW = saturate((1.0 - Nz) * 3.0);
float3 nRock = lerp(nTop, nSide, sideW);
float slope = saturate((1.0 - Nz) * RockSharp - RockBias);
n = normalize(lerp(n, nRock, slope));
// Fade layered normal detail out to a flat up normal at distance; otherwise 10-42 m normal tiles read as a
// crisp checkerboard grid from 1-2 km altitude in the 40 km map overview.
float farNF = saturate((Depth - 6000.0) / 55000.0);
n = normalize(lerp(float3(0.0, 0.0, 1.0), n, 1.0 - 0.95 * farNF));
// MP_NORMAL expects an encoded 0..1 tangent-space normal (the compiler unpacks *2-1 itself); returning -1..1
// here would get unpacked twice and turn shadowed terrain pitch black.
return n * 0.5 + 0.5;
'''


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


def main():
    tex_names = [
        'T_Sinai_Grain', 'T_PH_DuneSand', 'T_PH_CoastSand', 'T_PH_CanyonFloor', 'T_Sinai_WadiMud',
        'T_Sinai_SaltPan', 'T_Sinai_GravelField', 'T_PH_Rubble', 'T_PH_RockFace',
    ]
    texs = {}
    for nm in tex_names:
        t = EAL.load_asset(BASE + '/Textures/' + nm)
        tn = EAL.load_asset(BASE + '/Textures/' + nm + '_N')
        texs[nm] = (t, tn)
        if not t or not tn:
            log('MISSING ' + nm + ' albedo=%s normal=%s' % (bool(t), bool(tn)))
            return
    log('9 albedo + 9 normal terrain layer textures present')

    path = BASE + '/Materials/M_SinaiTerrain'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiTerrain', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)

    # ---------------- params ----------------
    p_boost = scalar_param(mat, 'Boost', 1.25, -2400, -760)
    p_rboost = scalar_param(mat, 'RockBoost', 2.55, -2400, -660)
    p_rtile = scalar_param(mat, 'RockTile', 3600.0, -2400, -560)
    p_rsharp = scalar_param(mat, 'RockSharp', 5.5, -2400, -460)
    p_rbias = scalar_param(mat, 'RockBias', 0.82, -2400, -360)
    p_ripple = scalar_param(mat, 'RippleStrength', 0.075, -2400, -260)
    p_rsand = scalar_param(mat, 'RoughSand', 0.92, -2400, -160)
    p_rrock = scalar_param(mat, 'RoughRock', 0.80, -2400, -60)

    wp = expr(mat, unreal.MaterialExpressionWorldPosition, -2400, 120)
    try:
        wp.set_editor_property('world_position_shader_offset', unreal.WorldPositionIncludedOffsets.WPT_ABSOLUTE_WORLD)
    except Exception as ex:
        log('wpos offset: %s' % ex)
    nws = expr(mat, unreal.MaterialExpressionVertexNormalWS, -2400, 320)
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -2400, 480)
    vc_a = expr(mat, unreal.MaterialExpressionVertexColor, -2400, 530)
    uv0 = coord(mat, 0, -2400, 560)
    uv1 = coord(mat, 1, -2400, 600)
    uv2 = coord(mat, 2, -2400, 700)
    uv3 = coord(mat, 3, -2400, 800)
    depth_node = expr(mat, unreal.MaterialExpressionPixelDepth, -2400, 900)

    # ---------------- albedo custom node ----------------
    alb_tex_order = ['T_Sinai_Grain', 'T_PH_DuneSand', 'T_PH_CoastSand', 'T_PH_CanyonFloor',
                     'T_Sinai_WadiMud', 'T_Sinai_SaltPan', 'T_Sinai_GravelField', 'T_PH_Rubble', 'T_PH_RockFace']
    alb_param = ['GrainTexObj', 'DuneTexObj', 'CoastTexObj', 'CanyonTexObj', 'WadiTexObj',
                 'SaltTexObj', 'GravelTexObj', 'RubbleTexObj', 'RockTexObj']
    alb_objs = []
    for i, (nm, pn) in enumerate(zip(alb_tex_order, alb_param)):
        alb_objs.append(tex_obj_param(mat, pn, texs[nm][0], unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -2400, 1040 + i * 70))

    alb_in = ['WorldPos', 'NormalWS', 'VC', 'RubbleW', 'UV1', 'UV2', 'UV3'] + alb_param + \
             ['Boost', 'RockBoost', 'RockTile', 'RockSharp', 'RockBias', 'RippleStrength', 'Depth']
    alb_conns = [('WorldPos', wp), ('NormalWS', nws), ('VC', vc), ('UV1', uv1), ('UV2', uv2), ('UV3', uv3)]
    alb_conns += list(zip(alb_param, alb_objs))
    alb_conns += [('Boost', p_boost), ('RockBoost', p_rboost), ('RockTile', p_rtile), ('RockSharp', p_rsharp),
                  ('RockBias', p_rbias), ('RippleStrength', p_ripple), ('Depth', depth_node)]
    custom = add_custom(mat, ALBEDO_CODE, alb_in, alb_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT4, -1500, -320)
    try:
        ok_a = MEL.connect_material_expressions(vc_a, 'A', custom, 'RubbleW')
        log('VertexColor alpha pin A connected: %s' % bool(ok_a))
    except Exception as ex:
        log('alpha pin A failed, trying default output: %s' % ex)
        try:
            ok_a = MEL.connect_material_expressions(vc_a, '', custom, 'RubbleW')
            log('VertexColor default output connected: %s' % bool(ok_a))
        except Exception as ex2:
            log('RubbleW connection FAILED: %s' % ex2)

    out_rgb = mask_rgba(mat, custom, True, True, True, False, -1100, -420)
    out_slope = mask_rgba(mat, custom, False, False, False, True, -1100, -240)
    MEL.connect_material_property(out_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # ---------------- normal custom node ----------------
    nrm_tex_order = ['T_Sinai_Grain', 'T_PH_DuneSand', 'T_PH_CoastSand', 'T_PH_CanyonFloor',
                     'T_Sinai_WadiMud', 'T_Sinai_SaltPan', 'T_Sinai_GravelField', 'T_PH_Rubble', 'T_PH_RockFace']
    nrm_param = ['GrainNObj', 'DuneNObj', 'CoastNObj', 'CanyonNObj', 'WadiNObj',
                 'SaltNObj', 'GravelNObj', 'RubbleNObj', 'RockNObj']
    nrm_objs = []
    for i, (nm, pn) in enumerate(zip(nrm_tex_order, nrm_param)):
        nrm_objs.append(tex_obj_param(mat, pn, texs[nm][1], unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1500, 300 + i * 70))

    nrm_in = ['WorldPos', 'NormalWS', 'VC', 'RubbleW', 'UV1', 'UV2', 'UV3'] + nrm_param + ['RockTile', 'RockSharp', 'RockBias', 'Depth']
    nrm_conns = [('WorldPos', wp), ('NormalWS', nws), ('VC', vc), ('UV1', uv1), ('UV2', uv2), ('UV3', uv3)]
    nrm_conns += list(zip(nrm_param, nrm_objs))
    nrm_conns += [('RockTile', p_rtile), ('RockSharp', p_rsharp), ('RockBias', p_rbias), ('Depth', depth_node)]
    custom_n = add_custom(mat, NORMAL_CODE, nrm_in, nrm_conns, unreal.CustomMaterialOutputType.CMOT_FLOAT3, -900, 520)
    try:
        ok_na = MEL.connect_material_expressions(vc_a, 'A', custom_n, 'RubbleW')
        log('normal VertexColor alpha pin A connected: %s' % bool(ok_na))
    except Exception as ex:
        log('normal alpha pin A failed: %s' % ex)
        try:
            ok_na = MEL.connect_material_expressions(vc_a, '', custom_n, 'RubbleW')
            log('normal VertexColor default connected: %s' % bool(ok_na))
        except Exception as ex2:
            log('normal RubbleW connection FAILED: %s' % ex2)
    MEL.connect_material_property(custom_n, '', unreal.MaterialProperty.MP_NORMAL)

    # ---------------- roughness blend ----------------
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
    log('M_SinaiTerrain rebuilt: 7 photo layers + base grain + dual-projection slope rock, albedo+normal, 40 km far fade')


main()