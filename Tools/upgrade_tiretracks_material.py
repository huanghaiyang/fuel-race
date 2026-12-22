"""Rebuild M_TireTrack (P2) — translucent, surface-per-pixel lit tyre ruts.
Per-vertex colour carries the ground-specific tint (rubber black / warm sand rut / dark wet mud / pale salt crust / grey
gravel scuff) in RGB and the opacity in A; UV.x runs across the rut (0..1), UV.y along it.
Opacity = EdgeProfile(UV.x) * TreadProfile(UV.x) * VertexColor.A
Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/upgrade_tiretracks_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-TIRETRACK-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def main():
    path = BASE + '/Materials/M_TireTrack'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_TireTrack', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('two_sided', False)
    try:
        mat.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception:
        try:
            mat.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
        except Exception as ex:
            log('translucency mode: %s' % ex)
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    # --- vertex colour: RGB = tint, A = opacity scale ---
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -700, 250)
    MEL.connect_material_property(vc, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)

    # --- opacity profile from UV.x ---
    tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1500, -260)
    custom = expr(mat, unreal.MaterialExpressionCustom, -1150, -260)
    custom.set_editor_property('code', 'float u = saturate(UV.x);\n'
                                         'float edge = smoothstep(0.0, 0.20, u) * smoothstep(0.0, 0.20, 1.0 - u);\n'
                                         'float tread = 0.70 + 0.30 * saturate(sin(u * 12.5663706));\n'
                                         'return edge * tread;')
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    inp = unreal.CustomInput()
    inp.set_editor_property('input_name', 'UV')
    custom.set_editor_property('inputs', [inp])
    MEL.connect_material_expressions(tc, '', custom, 'UV')

    mul = expr(mat, unreal.MaterialExpressionMultiply, -650, -120)
    MEL.connect_material_expressions(custom, '', mul, 'A')
    MEL.connect_material_expressions(vc, 'A', mul, 'B')
    MEL.connect_material_property(mul, '', unreal.MaterialProperty.MP_OPACITY)

    MEL.connect_material_property(const(mat, 0.92, -420, 40), '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(const(mat, 0.12, -420, 140), '', unreal.MaterialProperty.MP_SPECULAR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_TireTrack rebuilt: translucent, BaseColor = VertexColor.rgb, Opacity = profile(UV.x) * VertexColor.a')


main()