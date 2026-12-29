"""P72: import the extra procedural livery BaseColor atlases (BC_4 .. BC_7) into /Game/FuelRace/Textures.

Run inside UnrealEditor-Cmd (Unattended):
  ... -run=pythonscript -script=Tools/import_p72_livery.py -unattended -nosplash -AllowCommandletRendering

Prerequisite: Tools/build_p72_livery_variants.py has generated the PNGs under RawAssets/Textures/Vehicles.
Missing a PNG is logged and skipped; FuelVehicle::ApplyAppearance falls back to the parametric paint
material when an atlas is absent, so existing P65 / P67 baselines are unaffected.
"""
import os
import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Vehicles')
DEST = '/Game/FuelRace/Textures'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()

CAR_KEYS = ['DuneReaper', 'RidgeBreaker', 'SandViper']
LIVERY_IDS = [4, 5, 6, 7]


def log(m):
    unreal.log('[FR-P72-IMPORT] ' + str(m))


def import_one(name):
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
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property('srgb', True)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('props %s: %s' % (name, ex))
    log('imported ' + name)
    return True


def main():
    ok = 0
    total = 0
    for key in CAR_KEYS:
        for livery in LIVERY_IDS:
            total += 1
            name = 'T_Car%s_BC_%d' % (key, livery)
            ok += 1 if import_one(name) else 0
    log('DONE imported %d/%d' % (ok, total))


main()
