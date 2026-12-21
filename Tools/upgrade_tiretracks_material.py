"""Builds M_TireTrack: translucent dark rubber strip stamped by the tyre-track ring buffer (FuelWorld.cpp).
Opacity tapers across the quad width (UV.x 0..1) with a subtle centre groove pattern.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/upgrade_tiretracks_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-TIRE-MAT] ' + str(m))


def main():
    path = BASE + '/Materials/M_TireTrack'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_TireTrack', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    try:
        mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    except Exception as ex:
        log('blend_mode: %s' % ex)
    mat.set_editor_property('two_sided', False)

    uv = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -920, -260)
    custom = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, -620, -220)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    code = r'''
float u = saturate(UV.x);
float edge = saturate(min(u, 1.0 - u) * 5.0);
float tread = 0.72 + 0.28 * saturate(sin(u * 3.14159265 * 3.0));
return edge * tread * 0.60;
'''
    custom.set_editor_property('code', code)
    inputs = []
    ci = unreal.CustomInput()
    ci.set_editor_property('input_name', 'UV')
    inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    MEL.connect_material_expressions(uv, '', custom, 'UV')
    MEL.connect_material_property(custom, '', unreal.MaterialProperty.MP_OPACITY)

    col = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -620, 60)
    col.set_editor_property('constant', unreal.LinearColor(0.050, 0.042, 0.034, 1.0))
    MEL.connect_material_property(col, '', unreal.MaterialProperty.MP_BASE_COLOR)

    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -620, 200)
    rough.set_editor_property('r', 1.0)
    MEL.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    spec = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -620, 280)
    spec.set_editor_property('r', 0.05)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)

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
    log('M_TireTrack rebuilt')


main()