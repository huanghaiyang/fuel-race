"""Import the P10 packed terrain maps into /Game/FuelRace/Textures:
  * 14 layer albedos (.png RGBA, sRGB; alpha = coverage / opacity)  -> TC_DEFAULT, sRGB on
  * 9 <tex>_NR maps (RGBA linear: normalXY, roughness, AO)          -> TC_MASKS, sRGB off

Run inside UnrealEditor-Cmd:
  ... -run=pythonscript -script=Tools/import_ground_pbr_pack.py -unattended -nosplash -AllowCommandletRendering
"""
import os
import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
DEST = '/Game/FuelRace/Textures'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()

ALBEDOS = ['T_PH_DuneSand', 'T_PH_SandRipples', 'T_PH_CoastSand', 'T_PH_FineSand', 'T_PH_CanyonFloor',
           'T_PH_SandstoneStrata', 'T_Sinai_WadiMud', 'T_PH_CrackedMud', 'T_Sinai_SaltPan', 'T_PH_SaltCrust',
           'T_Sinai_GravelField', 'T_PH_Gravel2', 'T_PH_Rubble', 'T_PH_Rubble2']
NR = ['T_Sinai_Grain_NR', 'T_PH_RockFace_NR', 'T_PH_DuneSand_NR', 'T_PH_CoastSand_NR', 'T_PH_CanyonFloor_NR',
      'T_Sinai_WadiMud_NR', 'T_Sinai_SaltPan_NR', 'T_Sinai_GravelField_NR', 'T_PH_Rubble_NR']


def log(m):
    unreal.log('[FR-IMPORT-PBRPACK] ' + str(m))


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
        if kind == 'nr':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        else:
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
            tex.set_editor_property('srgb', True)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('props %s: %s' % (name, ex))
    log('imported %-24s (%s) %dx%d' % (name, kind, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
    return True


def main():
    ok = 0
    for n in ALBEDOS:
        ok += 1 if import_one(n, 'albedo') else 0
    for n in NR:
        ok += 1 if import_one(n, 'nr') else 0
    log('DONE imported %d/%d' % (ok, len(ALBEDOS) + len(NR)))


main()