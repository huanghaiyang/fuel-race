"""Build M_SandTwister (+ RGBA T_TwisterPuff): translucent unlit two-sided soft-sprite material for the P0
sandbox tornado particles. Texture RGB already carries baked side lighting; alpha is wispy coverage.
  Emissive = Tex.RGB * BaseColor ; Opacity = Tex.A * Opacity * Gain
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_twister_material.py -unattended -nosplash
Idempotent: creates / replaces / Game/FuelRace/Textures/T_TwisterPuff + /Game/FuelRace/Materials/M_SandTwister only.
"""
import os
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-TWISTER-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def import_puff():
    src = os.path.join(RAW, 'T_TwisterPuff.png')
    if not os.path.exists(src):
        log('MISSING ' + src)
        return None
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = 'T_TwisterPuff'
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/T_TwisterPuff')
    if tex:
        tex.set_editor_property('srgb', True)  # RGB is authored colour; alpha stays linear
        EAL.save_loaded_asset(tex)
        log('TEX T_TwisterPuff imported (RGBA, srgb=True)')
    return tex


puff = import_puff()

path = BASE + '/Materials/M_SandTwister'
if EAL.does_asset_exist(path):
    EAL.delete_asset(path)
mat = AT.create_asset('M_SandTwister', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('two_sided', True)

tex = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, -200)
tex.set_editor_property('parameter_name', 'Tex')
if puff:
    tex.set_editor_property('texture', puff)

col = expr(mat, unreal.MaterialExpressionVectorParameter, -900, -440)
col.set_editor_property('parameter_name', 'BaseColor')
col.set_editor_property('default_value', unreal.LinearColor(0.80, 0.68, 0.55, 1.0))

# Emissive = Tex.RGB * BaseColor
mulrgb = expr(mat, unreal.MaterialExpressionMultiply, -480, -300)
MEL.connect_material_expressions(tex, 'RGB', mulrgb, 'A')
MEL.connect_material_expressions(col, '', mulrgb, 'B')
MEL.connect_material_property(mulrgb, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

opa = expr(mat, unreal.MaterialExpressionScalarParameter, -900, 60)
opa.set_editor_property('parameter_name', 'Opacity')
opa.set_editor_property('default_value', 0.7)

gain = expr(mat, unreal.MaterialExpressionScalarParameter, -900, 200)
gain.set_editor_property('parameter_name', 'Gain')
gain.set_editor_property('default_value', 1.0)

# Opacity = Tex.A * Opacity * Gain
mula = expr(mat, unreal.MaterialExpressionMultiply, -520, 40)
MEL.connect_material_expressions(tex, 'A', mula, 'A')
MEL.connect_material_expressions(opa, '', mula, 'B')
mula2 = expr(mat, unreal.MaterialExpressionMultiply, -300, 80)
MEL.connect_material_expressions(mula, '', mula2, 'A')
MEL.connect_material_expressions(gain, '', mula2, 'B')
MEL.connect_material_property(mula2, '', unreal.MaterialProperty.MP_OPACITY)

for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
    try:
        mat.set_editor_property(prop, True)
    except Exception as ex:
        log('usage %s: %s' % (prop, ex))
try:
    MEL.recompile_material(mat)
except Exception as ex:
    log('recompile deferred: ' + str(ex)[:100])
EAL.save_loaded_asset(mat)
log('MAT M_SandTwister built + saved')