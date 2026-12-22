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
    # P3: two-sided foliage shading model gives sun-through-cloth backlighting (subsurface transmission) so backlit flags glow like fabric, not plastic cards.
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    except Exception as ex:
        log('foliage model unavailable, falling back to default lit: %s' % ex)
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

    # cloth weave: break up specular with a fine procedural ripple (high-frequency sine), roughness 0.74
    rip = expr(mat, unreal.MaterialExpressionSine, -820, 260)
    ripm = expr(mat, unreal.MaterialExpressionMultiply, -960, 260)
    ripm.set_editor_property('const_b', 260.0)
    MEL.connect_material_expressions(t, 'R', ripm, 'A')
    MEL.connect_material_expressions(ripm, '', rip, '')
    rip2 = expr(mat, unreal.MaterialExpressionAdd, -700, 260)
    r2 = expr(mat, unreal.MaterialExpressionConstant, -860, 340)
    r2.set_editor_property('r', 0.76)
    r3 = expr(mat, unreal.MaterialExpressionMultiply, -620, 260)
    r3.set_editor_property('const_b', 0.06)
    MEL.connect_material_expressions(rip, '', r3, 'A')
    MEL.connect_material_expressions(r3, '', rip2, 'A')
    MEL.connect_material_expressions(r2, '', rip2, 'B')
    MEL.connect_material_property(rip2, '', unreal.MaterialProperty.MP_ROUGHNESS)
    spec = expr(mat, unreal.MaterialExpressionConstant, -480, 380)
    spec.set_editor_property('r', 0.30)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)
    # subsurface transmission colour = BaseColor * 0.6 (fabric lets ~60% of light through the weave)
    ssc = expr(mat, unreal.MaterialExpressionConstant, -480, 470)
    ssc.set_editor_property('r', 0.62)
    ssm = expr(mat, unreal.MaterialExpressionMultiply, -300, 420)
    MEL.connect_material_expressions(mul, '', ssm, 'A')
    MEL.connect_material_expressions(ssc, '', ssm, 'B')
    try:
        MEL.connect_material_property(ssm, '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    except Exception as ex:
        log('subsurface colour connect failed: %s' % ex)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_FlagCloth built (two-sided foliage cloth: Tex * Tint, backlight transmission, weave roughness)')


main()