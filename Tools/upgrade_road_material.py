"""Rebuild M_SinaiRoad with shoulder blending: the road ribbon now has 5 columns (road UV.y 0..1 + shoulder columns at
-0.17 / 1.17 whose vertex colour = local terrain tint). Outside UV.y [0,1] the material blends the road texture into
vertex colour (local sand/ground tint) modulated by the road texture's green channel, so edges feather into the terrain.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/upgrade_road_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-ROAD-MAT] ' + str(m))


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


def binop(mat, cls, a, aout, b, bout, x, y):
    e = expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, aout, e, 'A')
    MEL.connect_material_expressions(b, bout, e, 'B')
    return e


def mask(mat, src, r, g, b, a, x, y):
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
        log('sampler %s: %s' % (pname, ex))
    return e


def main():
    road_tex = EAL.load_asset(BASE + '/Textures/T_Sinai_RoadSS1')
    flat_n = EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_N')
    path = BASE + '/Materials/M_SinaiRoad'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiRoad', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)

    rt = tex_param(mat, 'Tex', road_tex, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1100, -320)
    tint = vec_param(mat, 'Tint', (1.0, 1.0, 1.0, 1.0), -1100, -80)
    road = binop(mat, unreal.MaterialExpressionMultiply, rt, 'RGB', tint, '', -760, -240)

    # shoulder edge factor: outV = max(-V, V - 1) * EdgeSharp, saturate
    uv = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1500, 260)
    v = mask(mat, uv, False, True, False, False, -1300, 260)
    vneg = binop(mat, unreal.MaterialExpressionMultiply, v, '', const(mat, -1.0, -1300, 380), '', -1100, 300)
    vm1 = binop(mat, unreal.MaterialExpressionSubtract, v, '', const(mat, 1.0, -1300, 480), '', -1100, 400)
    vmax = binop(mat, unreal.MaterialExpressionMax, vneg, '', vm1, '', -900, 340)
    esharp = scalar_param(mat, 'EdgeSharp', 6.25, -900, 480)
    eraw = binop(mat, unreal.MaterialExpressionMultiply, vmax, '', esharp, '', -720, 360)
    edge = expr(mat, unreal.MaterialExpressionSaturate, -560, 360)
    MEL.connect_material_expressions(eraw, '', edge, '')

    # shoulder colour = vertex colour (local terrain tint) * (0.82 + 0.30 * Tex.G)
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1100, 120)
    gmul = binop(mat, unreal.MaterialExpressionMultiply, rt, 'G', const(mat, 0.30, -1100, 620), '', -900, 580)
    gadd = binop(mat, unreal.MaterialExpressionAdd, gmul, '', const(mat, 0.82, -900, 700), '', -720, 620)
    shoulder = binop(mat, unreal.MaterialExpressionMultiply, vc, '', gadd, '', -540, 520)

    final = expr(mat, unreal.MaterialExpressionLinearInterpolate, -300, -140)
    MEL.connect_material_expressions(road, '', final, 'A')
    MEL.connect_material_expressions(shoulder, '', final, 'B')
    MEL.connect_material_expressions(edge, '', final, 'Alpha')
    MEL.connect_material_property(final, '', unreal.MaterialProperty.MP_BASE_COLOR)

    rn = tex_param(mat, 'NormalTex', flat_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 760)
    MEL.connect_material_property(rn, 'RGB', unreal.MaterialProperty.MP_NORMAL)

    # P10 roughness: per-stage Roughness map (RawAssets/Textures/Sinai/<road>_R.png .r, desert-lifted values); the
    # road MIDs override RoughTex per stage next to Tex. Shoulder columns fall back to the terrain's sand roughness.
    rough_tex = EAL.load_asset(BASE + '/Textures/T_Sinai_RoadSS1_R')
    rmap = tex_param(mat, 'RoughTex', rough_tex, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -760, 960)
    lerp_r = expr(mat, unreal.MaterialExpressionLinearInterpolate, -420, 920)
    MEL.connect_material_expressions(rmap, 'R', lerp_r, 'A')
    MEL.connect_material_expressions(const(mat, 0.94, -420, 1040), '', lerp_r, 'B')
    MEL.connect_material_expressions(edge, '', lerp_r, 'Alpha')
    MEL.connect_material_property(lerp_r, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(const(mat, 0.25, -420, 1120), '', unreal.MaterialProperty.MP_SPECULAR)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_SinaiRoad rebuilt with UV.y shoulder blend')


main()