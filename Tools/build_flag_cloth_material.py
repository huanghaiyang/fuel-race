"""Build M_FlagCloth — two-sided lit cloth material for the Verlet-simulated rally flags (T_Sinai_Flag / T_Sinai_CheckFlag).
BaseColor = Tex.RGB * Tint ; Roughness = 0.82 ; no specular gloss.
Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_flag_cloth_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-FLAG-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def main():
    tex = EAL.load_asset(BASE + '/Textures/T_Sinai_Flag')
    if not tex:
        log('MISSING T_Sinai_Flag')
        return
    path = BASE + '/Materials/M_FlagCloth'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_FlagCloth', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    t = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -820, -220)
    t.set_editor_property('parameter_name', 'Tex')
    t.set_editor_property('texture', tex)

    tint = expr(mat, unreal.MaterialExpressionVectorParameter, -820, 40)
    tint.set_editor_property('parameter_name', 'Tint')
    tint.set_editor_property('default_value', unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    mul = expr(mat, unreal.MaterialExpressionMultiply, -480, -160)
    MEL.connect_material_expressions(t, 'RGB', mul, 'A')
    MEL.connect_material_expressions(tint, '', mul, 'B')
    MEL.connect_material_property(mul, '', unreal.MaterialProperty.MP_BASE_COLOR)

    rough = expr(mat, unreal.MaterialExpressionConstant, -480, 80)
    rough.set_editor_property('r', 0.82)
    MEL.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    spec = expr(mat, unreal.MaterialExpressionConstant, -480, 180)
    spec.set_editor_property('r', 0.18)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_FlagCloth built (two-sided, Tex * Tint)')


main()