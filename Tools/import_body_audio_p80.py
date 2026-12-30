# -*- coding: utf-8 -*-
"""P80: import only SFX_BodySand / SFX_BodyRain (RawAssets/Audio -> /Game/FuelRace/Audio) as looping cues."""
import os
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Audio')
DEST = '/Game/FuelRace/Audio'
NAMES = ['SFX_BodySand', 'SFX_BodyRain']
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-BODYAUDIO] ' + str(m))


def main():
    tasks = []
    for name in NAMES:
        task = unreal.AssetImportTask()
        task.filename = os.path.join(RAW, name + '.wav')
        task.destination_path = DEST
        task.destination_name = name
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = False
        tasks.append(task)
    AT.import_asset_tasks(tasks)
    for name in NAMES:
        snd = EAL.load_asset(DEST + '/' + name)
        if not snd:
            log('MISSING ' + name)
            continue
        snd.set_editor_property('looping', True)
        snd.set_editor_property('volume', 1.0)
        EAL.save_loaded_asset(snd)
        log('OK %s loop=%s dur=%.2f' % (name, snd.get_editor_property('looping'), snd.get_editor_property('duration')))


try:
    main()
except Exception:
    log('FATAL\n' + traceback.format_exc())