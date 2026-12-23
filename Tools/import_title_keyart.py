"""Import the title key art (ArtSource/UI/T_TitleKeyArt.png) into /Game/FuelRace/UI/T_TitleKeyArt.

Idempotent: re-imports / replaces the asset and re-applies the UI texture settings.
Usage (live editor, via remote execution):
  python .tmp/patch/ue_remote.py -f Tools/import_title_keyart.py
Usage (commandlet):
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_title_keyart.py -unattended -nosplash
"""
import os
import unreal

try:
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
except NameError:
    ROOT = 'D:/sgames/fuel-race'

SRC = os.path.join(ROOT, 'ArtSource', 'UI', 'T_TitleKeyArt.png').replace('\\', '/')
DEST = '/Game/FuelRace/UI'
NAME = 'T_TitleKeyArt'
DST = DEST + '/' + NAME
EAL = unreal.EditorAssetLibrary


def log(m):
    unreal.log('[FR-KEYART] ' + str(m))
    print('[FR-KEYART] ' + str(m))


if not os.path.exists(SRC):
    log('MISSING SOURCE ' + SRC)
else:
    task = unreal.AssetImportTask()
    task.filename = SRC
    task.destination_path = DEST
    task.destination_name = NAME
    task.replace_existing = True
    task.automated = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = EAL.load_asset(DST)
    if not tex:
        log('IMPORT FAILED ' + DST)
    else:
        try:
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
            tex.set_editor_property('srgb', True)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_UI)
            tex.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
            tex.set_editor_property('never_stream', True)
            tex.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
            tex.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
            tex.set_editor_property('max_texture_size', 2048)
            EAL.save_loaded_asset(tex)
            log('IMPORTED %s  %dx%d  (%s)' % (DST, tex.blueprint_get_size_x(), tex.blueprint_get_size_y(), tex.get_class().get_name()))
        except Exception as ex:
            log('SETTINGS ERROR: %s' % ex)