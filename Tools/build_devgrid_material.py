"""Builds M_DevGrid: unlit translucent vertex-colour material for the dev-only QA grid matrix (FuelWorld::BuildSinaiDevGrid).
Emissive = VertexColor.rgb * EmissiveMul, Opacity = VertexColor.a * OpacityMul.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_devgrid_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-DEVGRID-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def main():
    path = BASE + '/Materials/M_DevGrid'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_DevGrid', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    try:
        mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    except Exception as ex:
        log('blend_mode: %s' % ex)
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    except Exception as ex:
        log('shading_model: %s' % ex)
    mat.set_editor_property('two_sided', True)

    vc = expr(mat, unreal.MaterialExpressionVertexColor, -900, 0)
    rgb = expr(mat, unreal.MaterialExpressionComponentMask, -680, -60)
    rgb.set_editor_property('r', True)
    rgb.set_editor_property('g', True)
    rgb.set_editor_property('b', True)
    rgb.set_editor_property('a', False)
    MEL.connect_material_expressions(vc, '', rgb, '')

    emul = expr(mat, unreal.MaterialExpressionScalarParameter, -680, 80)
    emul.set_editor_property('parameter_name', 'EmissiveMul')
    emul.set_editor_property('default_value', 3.5)
    emissive = expr(mat, unreal.MaterialExpressionMultiply, -440, -20)
    MEL.connect_material_expressions(rgb, '', emissive, 'A')
    MEL.connect_material_expressions(emul, '', emissive, 'B')
    MEL.connect_material_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    alpha = expr(mat, unreal.MaterialExpressionComponentMask, -680, 220)
    alpha.set_editor_property('r', False)
    alpha.set_editor_property('g', False)
    alpha.set_editor_property('b', False)
    alpha.set_editor_property('a', True)
    # VertexColor '' pin is float3 (rgb only); alpha must come from the 'A' output pin.
    MEL.connect_material_expressions(vc, 'A', alpha, '')

    omul = expr(mat, unreal.MaterialExpressionScalarParameter, -680, 340)
    omul.set_editor_property('parameter_name', 'OpacityMul')
    omul.set_editor_property('default_value', 0.85)
    opacity = expr(mat, unreal.MaterialExpressionMultiply, -440, 240)
    MEL.connect_material_expressions(alpha, '', opacity, 'A')
    MEL.connect_material_expressions(omul, '', opacity, 'B')
    MEL.connect_material_property(opacity, '', unreal.MaterialProperty.MP_OPACITY)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_DevGrid rebuilt')


main()