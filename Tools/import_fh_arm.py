"""P12: import the FH model ARM maps (RawAssets/Textures/Sinai/T_FH_*_arm.png) into /Game/FuelRace/Textures.

RGBA linear (TC_MASKS, sRGB off): R = roughness, G = AO, B = metallic, A = 1.
Run inside UnrealEditor-Cmd:
  ... -run=pythonscript -script=Tools/import_fh_arm.py -unattended -nosplash -AllowCommandletRendering
"""
import glob
import os

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
DEST = '/Game/FuelRace/Textures'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-IMPORT-FHARM] ' + str(m))


def import_one(name):
    src = os.path.join(SRC, name + '.png')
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
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('props %s: %s' % (name, ex))
    return True


def main():
    files = sorted(glob.glob(os.path.join(SRC, 'T_FH_*_arm.png')))
    only = [s for s in os.environ.get('FR_ARM_ONLY', '').split(',') if s]
    if only:
        files = [f for f in files if any(os.path.basename(f).startswith(n) for n in only)]
    ok = 0
    for f in files:
        n = os.path.splitext(os.path.basename(f))[0]
        ok += 1 if import_one(n) else 0
    log('DONE imported %d/%d FH arm maps' % (ok, len(files)))


main()