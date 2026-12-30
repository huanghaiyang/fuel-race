"""P80: rebuild /Game/FuelRace/Materials/M_FuelVehiclePBR as a vehicle-only surface material.

Why recreate instead of patching: the P65/P47 graph had several stacked wrappers (P65Metal + FRWet) and the
metallic chain was effectively muted (paint ORM B median = 0, MetallicAdd only 0.15 -> glossy plastic). Rebuilding
from the four texture samples gives one clean, verifiable chain and keeps every parameter name used by C++ MIDs:

  BaseColorTex / NormalTex / ORMTex / EmissiveTex / EmissiveStrength
  MetallicScale / MetallicAdd / RoughnessScale / RoughnessMin        (P65 metallic paint / rim controls)
  DirtDust / DirtMud / WaterStain                                   (P80 per-vehicle dirt & water stain system)
  DustColor / MudColor                                              (vector params, default sand / dark mud)

Chain:
  Keep      = saturate((G - 0.72) * 12.5)                  rubber / very rough parts stay non-metal
  Metallic  = saturate(B * MetallicScale + MetallicAdd) * (1 - Keep)
  Roughness = max(lerp(G * RoughnessScale, G, Keep), RoughnessMin)
  Global wet (MPC_FuelWet.Wetness): Rough *= lerp(1, 0.14, Wet), BC *= lerp(1, 0.55, Wet)
  Dirt: Up = saturate(NormalWS.z); DustMask = DirtDust * lerp(0.65, 1, Up); MudMask = DirtMud * lerp(1, 0.35, Up)
        BC = lerp(BC, DustColor, DustMask*0.85); BC = lerp(BC, MudColor, MudMask*0.90)
        Rough = lerp(Rough, 0.92, saturate(DustMask + MudMask)); Metallic *= 1 - saturate(DustMask + MudMask)*0.95
  Water: BC *= lerp(1, 0.78, WaterStain); Rough = lerp(Rough, Rough*0.22 + 0.02, WaterStain)

The material is only referenced by vehicle MIDs (body / parts / wheels), so no other model's material is affected.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/upgrade_vehicle_surface_p80.py -unattended -nosplash -NoZenAutoLaunch
"""
import unreal

BASE = '/Game/FuelRace'
MAT_PATH = BASE + '/Materials/M_FuelVehiclePBR.M_FuelVehiclePBR'
MPC_PATH = BASE + '/Materials/MPC_FuelWet'
TAG = 'P80Surf'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-VEHSURF] ' + str(m))


def expr(mat, cls, x, y):
    e = MEL.create_material_expression(mat, cls, x, y)
    try:
        e.set_editor_property('desc', TAG)
    except Exception:
        pass
    return e


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def scalar(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def vector(mat, name, r, g, b, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(r, g, b, 1.0))
    return e


def binary(mat, cls, a, b, x, y, in_a='A', in_b='B'):
    e = expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, '', e, in_a)
    MEL.connect_material_expressions(b, '', e, in_b)
    return e


def mul(mat, a, b, x, y):
    return binary(mat, unreal.MaterialExpressionMultiply, a, b, x, y)


def add(mat, a, b, x, y):
    return binary(mat, unreal.MaterialExpressionAdd, a, b, x, y)


def lerp(mat, a, b, alpha, x, y):
    e = expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    MEL.connect_material_expressions(alpha, '', e, 'Alpha')
    return e


def sat(mat, a, x, y):
    e = expr(mat, unreal.MaterialExpressionSaturate, x, y)
    MEL.connect_material_expressions(a, '', e, '')
    return e


def one_minus(mat, a, x, y):
    e = expr(mat, unreal.MaterialExpressionOneMinus, x, y)
    MEL.connect_material_expressions(a, '', e, '')
    return e


def maximum(mat, a, b, x, y):
    return binary(mat, unreal.MaterialExpressionMax, a, b, x, y)


def mask_ch(mat, src, r, g, b, x, y, a=False):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', r)
    e.set_editor_property('g', g)
    e.set_editor_property('b', b)
    e.set_editor_property('a', a)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def tex_param(mat, name, sampler_type, x, y, default_tex=None):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', name)
    if default_tex and EAL.does_asset_exist(default_tex):
        e.set_editor_property('texture', EAL.load_asset(default_tex))
    e.set_editor_property('sampler_type', sampler_type)
    return e


def main():
    mpc = EAL.load_asset(MPC_PATH) if EAL.does_asset_exist(MPC_PATH) else None
    if EAL.does_asset_exist(MAT_PATH):
        EAL.delete_asset(MAT_PATH)
    mat = AT.create_asset('M_FuelVehiclePBR', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        log('FAILED create material')
        return
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property('two_sided', False)

    # ---- texture samples ----
    bc_tex = tex_param(mat, 'BaseColorTex', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -2200, -500, BASE + '/Textures/T_CarDuneReaper_BC_0')
    orm_tex = tex_param(mat, 'ORMTex', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -2200, -150, BASE + '/Textures/T_CarDuneReaper_ORM')
    nrm_tex = tex_param(mat, 'NormalTex', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -2200, 200, BASE + '/Textures/T_CarDuneReaper_N')
    em_tex = tex_param(mat, 'EmissiveTex', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -2200, 520, BASE + '/Textures/T_CarDuneReaper_E')
    bc = mask_ch(mat, bc_tex, True, True, True, -1900, -500)
    orm_r = mask_ch(mat, orm_tex, True, False, False, -1900, -150)
    g_ch = mask_ch(mat, orm_tex, False, True, False, -1900, 0)
    b_ch = mask_ch(mat, orm_tex, False, False, True, -1900, 150)

    # ---- metallic / roughness of the raw PBR atlas (P65 logic, same parameter names) ----
    k_sub = binary(mat, unreal.MaterialExpressionSubtract, g_ch, const(mat, 0.72, -1900, 320), -1650, 120)
    keep = sat(mat, mul(mat, k_sub, const(mat, 12.5, -1900, 400), -1500, 120), -1350, 120)
    paint_mask = one_minus(mat, keep, -1200, 120)

    met_scale = scalar(mat, 'MetallicScale', 1.0, -1650, 240)
    met_add = scalar(mat, 'MetallicAdd', 0.0, -1650, 340)
    met_raw = add(mat, mul(mat, b_ch, met_scale, -1450, 220), met_add, -1300, 240)
    met_raw_s = sat(mat, met_raw, -1150, 240)
    metallic0 = mul(mat, met_raw_s, paint_mask, -1000, 240)

    r_scale = scalar(mat, 'RoughnessScale', 1.0, -1650, 480)
    r_min = scalar(mat, 'RoughnessMin', 0.0, -1650, 580)
    r_scaled = mul(mat, g_ch, r_scale, -1450, 460)
    r_lerp = lerp(mat, r_scaled, g_ch, keep, -1300, 460)
    rough0 = maximum(mat, r_lerp, r_min, -1150, 460)

    # ---- global wetness (same formula as the previous FRWet chain, now inline) ----
    bc_wet = bc
    rough_wet = rough0
    if mpc:
        wet = expr(mat, unreal.MaterialExpressionCollectionParameter, -1650, 720)
        wet.set_editor_property('collection', mpc)
        wet.set_editor_property('parameter_name', 'Wetness')
        wet_r_mul = mul(mat, rough0, const(mat, 0.14, -1300, 650), -1100, 620)
        rough_wet = lerp(mat, rough0, wet_r_mul, wet, -900, 520)
        wet_keep = lerp(mat, const(mat, 1.0, -1300, 780), const(mat, 0.55, -1300, 860), wet, -1100, 800)
        bc_wet = mul(mat, bc, wet_keep, -900, -300)
    else:
        log('MPC_FuelWet missing: wetness chain skipped')

    # ---- P80 dirt layer: dust settles on upward faces, mud clings to flanks ----
    nws = expr(mat, unreal.MaterialExpressionVertexNormalWS, -2200, 920)
    up = sat(mat, mask_ch(mat, nws, False, False, True, -1950, 920), -1750, 920)
    dust_amt = scalar(mat, 'DirtDust', 0.0, -1900, 1100)
    mud_amt = scalar(mat, 'DirtMud', 0.0, -1900, 1200)
    dust_w = lerp(mat, const(mat, 0.65, -1700, 1180), const(mat, 1.0, -1700, 1260), up, -1500, 1120)
    mud_w = lerp(mat, const(mat, 1.0, -1700, 1360), const(mat, 0.35, -1700, 1440), up, -1500, 1320)
    dust_mask = sat(mat, mul(mat, dust_amt, dust_w, -1300, 1120), -1150, 1120)
    mud_mask = sat(mat, mul(mat, mud_amt, mud_w, -1300, 1320), -1150, 1320)

    dust_col = vector(mat, 'DustColor', 0.56, 0.43, 0.28, -1900, 1520)
    mud_col = vector(mat, 'MudColor', 0.17, 0.12, 0.08, -1900, 1680)
    dust_col_s = mul(mat, dust_col, const(mat, 0.85, -1650, 1600), -1500, 1520)
    # dust color * mask (lerp alpha must be 0..1; blend full color at a fraction)
    dust_alpha = mul(mat, dust_mask, const(mat, 0.85, -1150, 1000), -1000, 1000)
    bc_dust = lerp(mat, bc_wet, dust_col, dust_alpha, -750, -300)

    mud_alpha = mul(mat, mud_mask, const(mat, 0.90, -1150, 1200), -1000, 1200)
    bc_mud = lerp(mat, bc_dust, mud_col, mud_alpha, -550, -300)

    dirt_total = sat(mat, add(mat, dust_mask, mud_mask, -1000, 1350), -800, 1350)
    rough_dirt = lerp(mat, rough_wet, const(mat, 0.92, -800, 460), dirt_total, -600, 460)
    metal_dirt_keep = one_minus(mat, mul(mat, dirt_total, const(mat, 0.95, -800, 280), -650, 280), -500, 280)
    metallic_dirt = mul(mat, metallic0, metal_dirt_keep, -350, 240)

    # ---- P80 water stain: darker, glossier streaks / droplets (persists after rain) ----
    water = scalar(mat, 'WaterStain', 0.0, -800, 800)
    water_bc_k = lerp(mat, const(mat, 1.0, -700, 900), const(mat, 0.78, -700, 980), water, -500, 900)
    bc_final = mul(mat, bc_mud, water_bc_k, -300, -300)
    water_r_dry = const(mat, 0.02, -700, 1060)
    water_r_wetmul = add(mat, mul(mat, rough_dirt, const(mat, 0.22, -700, 1140), -500, 1140), water_r_dry, -400, 1060)
    rough_final = lerp(mat, rough_dirt, water_r_wetmul, water, -200, 460)

    MEL.connect_material_property(bc_final, '', unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(metallic_dirt, '', unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(rough_final, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(orm_r, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(nrm_tex, 'RGB', unreal.MaterialProperty.MP_NORMAL)

    em_strength = scalar(mat, 'EmissiveStrength', 0.0, -1650, 520)
    em_mul = mul(mat, em_tex, em_strength, -1400, 520)
    MEL.connect_material_property(em_mul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass
    # P77 车辆网格在部分平台启用 Nanite：必须显式带 MATUSAGE_NANITE，否则运行期回退 Default Material
    try:
        MEL.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE)
    except Exception as ex:
        log('set NANITE usage failed: %s' % ex)
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('rebuilt M_FuelVehiclePBR: metal + wetness + DirtDust/DirtMud/WaterStain (vehicle-only)')


try:
    main()
except Exception as ex:
    import traceback
    log('FAILED: %s' % ex)
    log(traceback.format_exc())