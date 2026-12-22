"""Upgrade M_SinaiTerrain into a layered terrain material:
  sand layer  = VertexColor * T_Sinai_Grain (42 m world tiles, macro 138.6 m) * Boost * macro (0.27x) * wind-ripple bands
  rock layer  = T_PH_RockFace photo rock (dual projection: top XY + curtain (X+Y, Z), 36 m tiles) * VertexColor * RockBoost * macro
  slope mask  = saturate((1 - Nz) * RockSharp - RockBias)  -> steep canyon/mountain flanks turn to rock, dunes stay sand
  normal/roughness blend between grain normal and rock normal by the same slope mask.
Standard nodes + one HLSL Custom colour node (same pattern as M_SandVolume, compiles on PCD3D_SM6).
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


def binop(mat, cls, a, aout, b, bout, x, y):
    e = expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, aout, e, 'A')
    MEL.connect_material_expressions(b, bout, e, 'B')
    return e


def mask_xyz(mat, src, x, y):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', True)
    e.set_editor_property('g', True)
    e.set_editor_property('b', True)
    e.set_editor_property('a', False)
    MEL.connect_material_expressions(src, '', e, '')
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


def main():
    grain = EAL.load_asset(BASE + '/Textures/T_Sinai_Grain')
    grain_n = EAL.load_asset(BASE + '/Textures/T_Sinai_Grain_N')
    rock = EAL.load_asset(BASE + '/Textures/T_PH_RockFace')
    rock_n = EAL.load_asset(BASE + '/Textures/T_PH_RockFace_N')
    log('textures: grain=%s grain_n=%s rock=%s rock_n=%s' % (bool(grain), bool(grain_n), bool(rock), bool(rock_n)))
    for nm, t in (('T_Sinai_Grain', grain), ('T_Sinai_Grain_N', grain_n), ('T_PH_RockFace', rock), ('T_PH_RockFace_N', rock_n)):
        if not t:
            log('MISSING ' + nm)
            return

    path = BASE + '/Materials/M_SinaiTerrain'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiTerrain', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)

    # ---------------- params ----------------
    p_boost = scalar_param(mat, 'Boost', 1.25, -2100, -560)
    p_rboost = scalar_param(mat, 'RockBoost', 2.55, -2100, -460)
    p_rtile = scalar_param(mat, 'RockTile', 3600.0, -2100, -360)
    p_rsharp = scalar_param(mat, 'RockSharp', 5.5, -2100, -260)
    p_rbias = scalar_param(mat, 'RockBias', 0.82, -2100, -160)
    p_ripple = scalar_param(mat, 'RippleStrength', 0.075, -2100, -60)
    p_rsand = scalar_param(mat, 'RoughSand', 0.92, -2100, 40)
    p_rrock = scalar_param(mat, 'RoughRock', 0.80, -2100, 140)

    wp = expr(mat, unreal.MaterialExpressionWorldPosition, -2100, 300)
    try:
        wp.set_editor_property('world_position_shader_offset', unreal.WorldPositionIncludedOffsets.WPT_ABSOLUTE_WORLD)
    except Exception as ex:
        log('wpos offset: %s' % ex)
    nws = expr(mat, unreal.MaterialExpressionVertexNormalWS, -2100, 520)
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -2100, 700)
    obj_grain = tex_obj_param(mat, 'TexObj', grain, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -2100, 900)
    obj_rock = tex_obj_param(mat, 'RockTexObj', rock, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -2100, 1040)
    depth_node = expr(mat, unreal.MaterialExpressionPixelDepth, -2100, 1180)

    # ---------------- colour custom node ----------------
    code = r'''
float3 P = WorldPos;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);
float2 uv = P.xy / 4200.0;
float2 uvMacro = P.xy / (4200.0 * 3.3);
float4 g = Texture2DSample(TexObj, TexObjSampler, uv);
float4 mk = Texture2DSample(TexObj, TexObjSampler, uvMacro);
float macro = saturate(mk.r * 0.42 + 0.58);
// distance detail fade: thins out high-contrast 42 m grain tiling far from the camera so distant hills read as
// macro colour bands instead of repeating stripes (moiré).
float farF = saturate((Depth - 5000.0) / 45000.0);
float detail = 1.0 - 0.72 * farF;
float3 gd = lerp(float3(0.5, 0.5, 0.5), g.rgb, detail);
// wind ripples: ~14 m sinuous bands warped by slow cross-waves, sand only (also fade with distance)
float ph = (P.x * 0.86 + P.y * 0.50) * 0.0040 + sin(P.y * 0.0010) * 1.5 + sin(P.x * 0.0007 + 1.1) * 1.2;
float rip = sin(ph) * (0.62 + 0.38 * sin(P.x * 0.00031 + P.y * 0.00047 + 2.0));
float sandRip = 1.0 + RippleStrength * rip * (1.0 - 0.6 * farF);
// far sand drifts toward a warmer low-frequency tone so the horizon stays soft and sandy
float3 farSand = VC.rgb * float3(1.10, 1.04, 0.96) * Boost * macro;
float3 sand = lerp(VC.rgb * gd * Boost * macro * sandRip, farSand, farF * 0.55);

float slope = saturate((1.0 - Nz) * RockSharp - RockBias);
float invT = 1.0 / max(RockTile, 1.0);
float2 uvTop = P.xy * invT;
float2 uvSide = float2((P.x + P.y) * 0.7071 * invT, P.z * invT);
float4 rTop = Texture2DSample(RockTexObj, RockTexObjSampler, uvTop);
float4 rSide = Texture2DSample(RockTexObj, RockTexObjSampler, uvSide);
float sideW = saturate((1.0 - Nz) * 3.0);
float3 rTex = lerp(rTop.rgb, rSide.rgb, sideW);
float3 rTexD = lerp(float3(0.5, 0.5, 0.5), rTex, 1.0 - 0.6 * farF);
float3 rock = rTexD * VC.rgb * RockBoost * macro;
float3 base = lerp(sand, rock, slope);
return float4(base, slope);
'''
    custom = expr(mat, unreal.MaterialExpressionCustom, -1500, -260)
    custom.set_editor_property('code', code)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    in_names = ('WorldPos', 'NormalWS', 'VC', 'TexObj', 'RockTexObj', 'Boost', 'RockBoost', 'RockTile', 'RockSharp', 'RockBias', 'RippleStrength', 'Depth')
    inputs = []
    for nm in in_names:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    conns = [('WorldPos', wp), ('NormalWS', nws), ('VC', vc), ('TexObj', obj_grain), ('RockTexObj', obj_rock),
             ('Boost', p_boost), ('RockBoost', p_rboost), ('RockTile', p_rtile), ('RockSharp', p_rsharp),
             ('RockBias', p_rbias), ('RippleStrength', p_ripple), ('Depth', depth_node)]
    for nm, node in conns:
        MEL.connect_material_expressions(node, '', custom, nm)

    out_rgb = mask_rgba(mat, custom, True, True, True, False, -1100, -360)
    out_slope = mask_rgba(mat, custom, False, False, False, True, -1100, -180)
    MEL.connect_material_property(out_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # ---------------- normals: grain normal vs dual-projected rock normal ----------------
    wpx = mask_rgba(mat, wp, True, False, False, False, -1500, 200)
    wpy = mask_rgba(mat, wp, False, True, False, False, -1500, 320)
    wpz = mask_rgba(mat, wp, False, False, True, False, -1500, 440)
    inv_t = binop(mat, unreal.MaterialExpressionDivide, const(mat, 1.0, -1500, 560), '', p_rtile, '', -1320, 560)
    xm = binop(mat, unreal.MaterialExpressionMultiply, wpx, '', inv_t, '', -1140, 220)
    ym = binop(mat, unreal.MaterialExpressionMultiply, wpy, '', inv_t, '', -1140, 340)
    zm = binop(mat, unreal.MaterialExpressionMultiply, wpz, '', inv_t, '', -1140, 460)
    uv_top = expr(mat, unreal.MaterialExpressionAppendVector, -960, 260)
    MEL.connect_material_expressions(xm, '', uv_top, 'A')
    MEL.connect_material_expressions(ym, '', uv_top, 'B')
    xpy = binop(mat, unreal.MaterialExpressionAdd, wpx, '', wpy, '', -1320, 680)
    xpy = binop(mat, unreal.MaterialExpressionMultiply, xpy, '', const(mat, 0.7071, -1320, 780), '', -1140, 680)
    xpym = binop(mat, unreal.MaterialExpressionMultiply, xpy, '', inv_t, '', -960, 680)
    uv_side = expr(mat, unreal.MaterialExpressionAppendVector, -780, 560)
    MEL.connect_material_expressions(xpym, '', uv_side, 'A')
    MEL.connect_material_expressions(zm, '', uv_side, 'B')

    n_grain = tex_param(mat, 'NormalTex', grain_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1100, 60)
    n_rtop = tex_param(mat, 'NormalRockTop', rock_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1100, 860)
    try:
        MEL.connect_material_expressions(uv_top, '', n_rtop, 'UVs')
    except Exception as ex:
        log('uv_top hookup: %s' % ex)
    n_rside = tex_param(mat, 'NormalRockSide', rock_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1100, 1080)
    try:
        MEL.connect_material_expressions(uv_side, '', n_rside, 'UVs')
    except Exception as ex:
        log('uv_side hookup: %s' % ex)

    nb = mask_rgba(mat, nws, False, False, True, False, -1500, 1220)      # Nz
    one_m = binop(mat, unreal.MaterialExpressionSubtract, const(mat, 1.0, -1500, 1340), '', nb, '', -1320, 1220)
    side_raw = binop(mat, unreal.MaterialExpressionMultiply, one_m, '', const(mat, 3.0, -1320, 1340), '', -1140, 1220)
    side_w = expr(mat, unreal.MaterialExpressionSaturate, -960, 1220)
    MEL.connect_material_expressions(side_raw, '', side_w, '')

    lerp_rockn = expr(mat, unreal.MaterialExpressionLinearInterpolate, -640, 960)
    MEL.connect_material_expressions(n_rtop, 'RGB', lerp_rockn, 'A')
    MEL.connect_material_expressions(n_rside, 'RGB', lerp_rockn, 'B')
    MEL.connect_material_expressions(side_w, '', lerp_rockn, 'Alpha')

    lerp_finaln = expr(mat, unreal.MaterialExpressionLinearInterpolate, -360, 360)
    MEL.connect_material_expressions(n_grain, 'RGB', lerp_finaln, 'A')
    MEL.connect_material_expressions(lerp_rockn, '', lerp_finaln, 'B')
    MEL.connect_material_expressions(out_slope, '', lerp_finaln, 'Alpha')
    MEL.connect_material_property(lerp_finaln, '', unreal.MaterialProperty.MP_NORMAL)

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
    log('M_SinaiTerrain upgraded: layered sand+rock, slope mask, wind ripples')


main()