"""P102: import the baked distant-mountain heightfield into /Game/FuelRace/Textures/T_SinaiMountainHeight.

Source: RawAssets/Textures/Sinai/T_SinaiMountainHeight.png (1024^2 RGBA: R = altitude/4400 m, G = rock exposure,
B = regional tone, A = 1) produced by Tools/gen_sinai_mountains.py.
Settings: TC_MASKS, linear (sRGB off), clamp addressing so out-of-domain UVs are harmless.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/import_sinai_mountains.py -unattended -nosplash -AllowCommandletRendering
"""
import os

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai', 'T_SinaiMountainHeight.png')
DEST = '/Game/FuelRace/Textures'
NAME = 'T_SinaiMountainHeight'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-MTN-IMPORT] ' + str(m))


def main():
    if not os.path.exists(SRC):
        log('MISSING ' + SRC)
        return
    dst = DEST + '/' + NAME
    if EAL.does_asset_exist(dst):
        EAL.delete_asset(dst)
    task = unreal.AssetImportTask()
    task.filename = SRC
    task.destination_path = DEST
    task.destination_name = NAME
    task.replace_existing = True
    task.automated = True
    task.save = True
    TASKS.import_asset_tasks([task])
    tex = EAL.load_asset(dst)
    if not tex:
        log('IMPORT FAILED ' + NAME)
        return
    try:
        try:
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
        except Exception as ex:
            log('BC7 unavailable (%s) -> TC_MASKS' % ex)
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        tex.set_editor_property('never_stream', True)
        EAL.save_loaded_asset(tex)
        log('imported %s (%dx%d, %s)' % (NAME, tex.blueprint_get_size_x(), tex.blueprint_get_size_y(),
                                         tex.get_editor_property('compression_settings')))
    except Exception as ex:
        log('props %s: %s' % (NAME, ex))
    log('DONE')


try:
    main()
except Exception as ex:  # noqa
    import traceback
    log('FAILED: %s\n%s' % (ex, traceback.format_exc()))
