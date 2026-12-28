"""P12: rebuild /Game/FuelRace/Materials/M_SinaiGround with real per-texture Roughness / AO / Metallic maps.

M_SinaiGround is the tiling ground master used by:
  * MakeSurfaceMID overlays / pebbles / start apron / city pavement (TexName <T_*>_R  : R=roughness, G=AO, B=metal)
  * the 52 Poly Haven FH scatter meshes (TexName T_FH_*_diff -> T_FH_*_diff_arm : R=roughness, G=AO, B=metal)
  * sandbox sand grid / twister stones (T_PH_DuneSand_R / T_PH_Rubble_R)

Before P12 roughness was a single scalar parameter (0.90) and there was no AO input at all, so the roughness / AO
maps never showed on any non-terrain ground surface. Params kept: Tex / Tint / UVScale / NormalTex (+ Roughness for
back-compat, now the fallback used when RoughTex is a flat map). New: RoughTex / RoughMul / AOStrength / AOCavity /
MetalMul / Specular.

Run: UE_EDITOR_CMD ... -run=pythonscript -script=Tools/build_ground_material.py -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-GROUNDMAT] ' + str(m))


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


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3]))
    return e


def mul(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def add(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionAdd, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def minimum(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMin, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def lerp(mat, a, b, alpha, x, y):
    e = expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    MEL.connect_material_expressions(alpha, '', e, 'Alpha')
    return e


def mask_rgba(mat, src, r, g, b, a, x, y):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', r)
    e.set_editor_property('g', g)
    e.set_editor_property('b', b)
    e.set_editor_property('a', a)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def tex_sample_param(mat, pname, tex, sampler, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler %s: %s' % (pname, ex))
    if tex:
        e.set_editor_property('texture', tex)
    return e


def main():
    t_alb = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan')
    t_nrm = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan_N')
    t_rgh = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan_R')
    t_flat = EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_R')
    if t_rgh is None:
        log('MISSING T_Sinai_SaltPan_R')
        return
    if t_flat is None:
        t_flat = t_rgh
    path = BASE + '/Materials/M_SinaiGround'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiGround', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)

    guv = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1200, 150)
    guvs = scalar_param(mat, 'UVScale', 1.0, -1200, 280)
    guvm = mul(mat, guv, guvs, -1000, 200)

    COLOR = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    NORM = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    LIN = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    # albedo (sRGB) * Tint
    gt = tex_sample_param(mat, 'Tex', t_alb, COLOR, -820, -220)
    MEL.connect_material_expressions(guvm, '', gt, 'UVs')
    gtint = vec_param(mat, 'Tint', (1.0, 1.0, 1.0, 1.0), -820, 40)
    # P13: crack / void fill. Ground albedo maps carry the coverage mask in .a (P10): a = 0 pixels are the dark seams
    # between stones / inside cracks. M_SinaiTerrain fills them with loose sand, this master did not, so the start
    # apron, pebbles, cliffs and city paving showed near-black crack speckle. Fill voids with warm sand.
    # (pin 'A' of the Tex sample: a ComponentMask on the default float3 RGB output can not read alpha)
    t_inv = expr(mat, unreal.MaterialExpressionOneMinus, -680, -100)
    MEL.connect_material_expressions(gt, 'A', t_inv, '')
    vf = scalar_param(mat, 'VoidFill', 0.85, -820, -40)
    t_amt = mul(mat, t_inv, vf, -520, -100)
    vcol = vec_param(mat, 'VoidColor', (0.60, 0.48, 0.32, 1.0), -680, -210)
    gt_rgb = mask_rgba(mat, gt, True, True, True, False, -680, -300)
    gt_fill = lerp(mat, gt_rgb, vcol, t_amt, -380, -200)
    alb = mul(mat, gt_fill, gtint, -560, -110)

    # normal
    gn = tex_sample_param(mat, 'NormalTex', t_nrm, NORM, -820, 440)
    MEL.connect_material_expressions(guvm, '', gn, 'UVs')
    nrm = mask_rgba(mat, gn, True, True, True, False, -560, 420)
    MEL.connect_material_property(nrm, '', unreal.MaterialProperty.MP_NORMAL)

    # P12 packed PBR map: R = roughness, G = AO, B = metallic (same UV tiling as albedo)
    rt = tex_sample_param(mat, 'RoughTex', t_rgh, LIN, -820, 720)
    MEL.connect_material_expressions(guvm, '', rt, 'UVs')
    r_ch = mask_rgba(mat, rt, True, False, False, False, -600, 660)
    g_ch = mask_rgba(mat, rt, False, True, False, False, -600, 740)
    b_ch = mask_rgba(mat, rt, False, False, True, False, -600, 820)

    # Roughness = saturate(RoughTex.r * RoughMul)
    rough_fallback = scalar_param(mat, 'Roughness', 0.90, -820, 900)
    rough_mul = scalar_param(mat, 'RoughMul', 1.0, -600, 900)
    r_mul = mul(mat, r_ch, rough_mul, -420, 720)
    r_sat = expr(mat, unreal.MaterialExpressionSaturate, -260, 720)
    MEL.connect_material_expressions(r_mul, '', r_sat, '')

    # AO -> Ambient Occlusion (indirect light) + soft cavity on base colour (visible in direct sun)
    ao_str = scalar_param(mat, 'AOStrength', 0.60, -420, 860)
    one = const(mat, 1.0, -420, 960)
    ao_out = lerp(mat, one, g_ch, ao_str, -220, 860)
    MEL.connect_material_property(ao_out, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    ao_cav = scalar_param(mat, 'AOCavity', 0.10, -420, 1060)
    cav = lerp(mat, one, g_ch, ao_cav, -220, 1020)
    # P21: linear albedo gain (FH scatter MIDs set the per-texture calibrated value; 1.0 = untouched for all other users)
    alb_gain = scalar_param(mat, 'AlbedoGain', 1.0, -420, 1160)
    alb_cav = mul(mat, alb, cav, -260, -110)
    bc = mul(mat, alb_cav, alb_gain, -100, -110)
    MEL.connect_material_property(bc, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # P65 金属质感：Metallic = saturate(B * MetalMul + MetalAdd)；MetalPolish 按金属度把粗糙度压到 MetalRoughMax 以内，
    # 让黄铜壶 / 铁皮油桶 / 木桶铁箍等道具呈现可见的金属高光。默认 MetalAdd=0 / MetalPolish=0 → 既有地表/岩石/植被外观完全不变。
    met_mul = scalar_param(mat, 'MetalMul', 1.0, -420, 1140)
    met_add = scalar_param(mat, 'MetalAdd', 0.0, -420, 1180)
    met_raw = mul(mat, b_ch, met_mul, -320, 1100)
    met_sum = add(mat, met_raw, met_add, -220, 1140)
    met = expr(mat, unreal.MaterialExpressionSaturate, -100, 1140)
    MEL.connect_material_expressions(met_sum, '', met, '')
    MEL.connect_material_property(met, '', unreal.MaterialProperty.MP_METALLIC)

    met_polish = scalar_param(mat, 'MetalPolish', 0.0, -420, 1300)
    met_rmax = scalar_param(mat, 'MetalRoughMax', 0.22, -420, 1340)
    r_min = minimum(mat, r_sat, met_rmax, -220, 860)
    pol_alpha = mul(mat, met, met_polish, -220, 1300)
    r_out = lerp(mat, r_sat, r_min, pol_alpha, -80, 720)
    MEL.connect_material_property(r_out, '', unreal.MaterialProperty.MP_ROUGHNESS)

    spec = scalar_param(mat, 'Specular', 0.30, -420, 1240)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)
    _ = rough_fallback  # kept as a parameter so existing MIDs that set Roughness stay valid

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
    log('M_SinaiGround rebuilt P12: RoughTex(R rough / G AO / B metal) -> Roughness + AmbientOcclusion + cavity + Metallic')


main()