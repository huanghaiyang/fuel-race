# -*- coding: utf-8 -*-
"""P62 独立音频导入脚本（只导入 RawAssets/Audio/*.wav → /Game/FuelRace/Audio）。
必须用 UnrealEditor.exe（带编辑器）执行：
  UnrealEditor.exe FuelRace.uproject -ExecutePythonScript=Tools/import_audio.py -unattended -nosplash
"""
import os
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Audio')
DEST = '/Game/FuelRace/Audio'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()

AUDIO_LOOPS = {
    'SFX_Engine', 'SFX_Engine_Idle', 'SFX_Engine_Low', 'SFX_Engine_Mid', 'SFX_Engine_High', 'SFX_Engine_Grit',
    'SFX_Wind', 'SFX_Boost', 'SFX_Skid', 'SFX_BodySand', 'SFX_BodyRain',
    'SFX_Tire_Sand', 'SFX_Tire_Gravel', 'SFX_Tire_Road', 'SFX_Tire_Rock',
    'AMB_Desert_Wind', 'AMB_Sandstorm', 'AMB_Rain', 'AMB_Tornado',
}


def log(msg):
    unreal.log('[FR-AUDIO] ' + str(msg))


def main():
    files = sorted(f for f in os.listdir(RAW) if f.lower().endswith('.wav'))
    tasks = []
    for fn in files:
        name = os.path.splitext(fn)[0]
        task = unreal.AssetImportTask()
        task.filename = os.path.join(RAW, fn)
        task.destination_path = DEST
        task.destination_name = name
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = False
        tasks.append(task)
    AT.import_asset_tasks(tasks)
    ok = 0
    for fn in files:
        name = os.path.splitext(fn)[0]
        snd = EAL.load_asset(DEST + '/' + name)
        if not snd:
            log('MISSING ' + name)
            continue
        try:
            snd.set_editor_property('looping', name in AUDIO_LOOPS)
            snd.set_editor_property('volume', 1.0)
            EAL.save_loaded_asset(snd)
            ok += 1
            log('OK %s loop=%s dur=%.2f' % (name, name in AUDIO_LOOPS, snd.get_editor_property('duration')))
        except Exception as e:
            log('FAIL %s %s\n%s' % (name, e, traceback.format_exc()))
    log('DONE imported=%d/%d' % (ok, len(files)))


try:
    main()
except Exception:
    log('FATAL\n' + traceback.format_exc())
finally:
    unreal.SystemLibrary.quit_editor()