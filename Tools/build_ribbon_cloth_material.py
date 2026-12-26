"""Build M_RibbonCloth — two-sided lit cloth material for the P28 Verlet-simulated red silk route ribbons.
BaseColor = Tint * 0.95 (signal-red fabric); Roughness 0.78; Specular 0.30;
Subsurface transmission = BaseColor * 0.55 (sun glows through the strip, two-sided foliage shading model).
(V1 used a UV sine weave: UE's material compiler rejected Multiply(float3, float2) -> kept a clean constant weave.)
Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_ribbon_cloth_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-RIBBON-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def main():
    path = BASE + '/Materials/M_RibbonCloth'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_RibbonCloth', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    except Exception as ex:
        log('foliage model unavailable, falling back to default lit: %s' % ex)
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    tint = expr(mat, unreal.MaterialExpressionVectorParameter, -760, -80)
    tint.set_editor_property('parameter_name', 'Tint')
    tint.set_editor_property('default_value', unreal.LinearColor(0.56, 0.02, 0.015, 1.0))

    weave = const(mat, 0.95, -760, 120)
    colmul = expr(mat, unreal.MaterialExpressionMultiply, -460, -40)
    MEL.connect_material_expressions(tint, '', colmul, 'A')
    MEL.connect_material_expressions(weave, '', colmul, 'B')
    MEL.connect_material_property(colmul, '', unreal.MaterialProperty.MP_BASE_COLOR)

    MEL.connect_material_property(const(mat, 0.78, -460, 200), '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(const(mat, 0.30, -460, 280), '', unreal.MaterialProperty.MP_SPECULAR)

    ssc = const(mat, 0.55, -460, 360)
    ssm = expr(mat, unreal.MaterialExpressionMultiply, -220, 300)
    MEL.connect_material_expressions(colmul, '', ssm, 'A')
    MEL.connect_material_expressions(ssc, '', ssm, 'B')
    try:
        MEL.connect_material_property(ssm, '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    except Exception as ex:
        log('subsurface connect failed: %s' % ex)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_RibbonCloth built (two-sided foliage red silk: Tint * 0.95, backlight transmission)')


main()