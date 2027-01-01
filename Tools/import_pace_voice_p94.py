# -*- coding: utf-8 -*-
"""P94 路书语音导入脚本（只导入 RawAssets/Audio/VO_P_*.wav → /Game/FuelRace/Audio，不影响其它资产）。
用法：UnrealEditor-Cmd.exe FuelRace.uproject -ExecutePythonScript=Tools/import_pace_voice_p94.py -unattended -nosplash
"""
import os
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Audio')
DEST = '/Game/FuelRace/Audio'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log('[FR-PACE-AUDIO] ' + str(msg))


def main():
    files = sorted(f for f in os.listdir(RAW) if f.lower().endswith('.wav') and f.startswith('VO_P_'))
    log('found %d VO_P_*.wav' % len(files))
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
            snd.set_editor_property('looping', False)
            snd.set_editor_property('volume', 1.0)
            EAL.save_loaded_asset(snd)
            ok += 1
            log('OK %s dur=%.3f' % (name, snd.get_editor_property('duration')))
        except Exception as e:
            log('FAIL %s %s\n%s' % (name, e, traceback.format_exc()))
    log('DONE imported=%d/%d' % (ok, len(files)))


try:
    main()
except Exception:
    log('FATAL\n' + traceback.format_exc())
finally:
    unreal.SystemLibrary.quit_editor()
