"""Import the calibrated desert layer textures + splat masks into /Game/FuelRace/Textures.

Run inside UnrealEditor-Cmd:
  ... -run=pythonscript -script=Tools/import_desert_textures.py -unattended -nosplash -AllowCommandletRendering
"""
import os
import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
DEST = '/Game/FuelRace/Textures'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-IMPORT-DESERT] ' + str(m))


ALBEDO = ['T_PH_DuneSand', 'T_PH_CoastSand', 'T_PH_CanyonFloor', 'T_Sinai_WadiMud', 'T_Sinai_SaltPan',
          'T_Sinai_GravelField', 'T_PH_Rubble', 'T_PH_SandRipples', 'T_PH_FineSand', 'T_PH_SandstoneStrata',
          'T_PH_CrackedMud', 'T_PH_SaltCrust', 'T_PH_Gravel2', 'T_PH_Rubble2']
NORMALS = [n + '_N' for n in ALBEDO]
MASKS = ['SinaiSplatA', 'SinaiSplatB']


def import_one(name, kind):
    src = os.path.join(SRC, name + '.png')
    if not os.path.exists(src):
        log('MISSING FILE ' + src)
        return False
    dst = DEST + '/' + name
    if EAL.does_asset_exist(dst):
        EAL.delete_asset(dst)
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = DEST
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    TASKS.import_asset_tasks([task])
    tex = EAL.load_asset(dst)
    if not tex:
        log('IMPORT FAILED ' + name)
        return False
    try:
        if kind == 'normal':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        elif kind == 'mask':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        else:
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
            tex.set_editor_property('srgb', True)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('props %s: %s' % (name, ex))
    log('imported %s (%s)' % (name, kind))
    return True


def main():
    ok = 0
    for n in ALBEDO:
        ok += 1 if import_one(n, 'albedo') else 0
    for n in NORMALS:
        ok += 1 if import_one(n, 'normal') else 0
    for n in MASKS:
        ok += 1 if import_one(n, 'mask') else 0
    log('DONE imported %d/%d' % (ok, len(ALBEDO) + len(NORMALS) + len(MASKS)))


main()