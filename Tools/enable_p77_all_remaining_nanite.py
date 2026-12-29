"""P77: 给除车辆外所有剩余 FuelRace 静态网格开启 Nanite（补齐 SM_Prop_* 等小道具）。

背景：VSM Non-Nanite Marking Job Queue overflow 的队列按线程组 64 线程共享 128 槽，每个非 Nanite 实例
在任一 clipmap 层覆盖 >8 页就占一个 large job；大量小道具（道具 ISM/路边摆件，0.5m 物件在 0.125m 页下
也 >8 页）同样会挤爆队列。本脚本把 /Game/FuelRace/Meshes 下除车辆系列外的所有未开 Nanite 网格打开，
不做几何/贴图/材质改动。

运行：
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_p77_all_remaining_nanite.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
BASE = '/Game/FuelRace/Meshes'
VEHICLE_PREFIXES = ('SM_DuneReaper', 'SM_RidgeBreaker', 'SM_SandViper', 'SM_Wheel_Dune', 'SM_Wheel_Ridge', 'SM_Wheel_Viper')


def log(s):
    unreal.log('[FR-P77ALL] ' + str(s))


def main():
    assets = sorted([a.split('.')[0] for a in EAL.list_assets(BASE, recursive=False, include_folder=False)])
    done = 0
    skipped = 0
    fail = 0
    for path in assets:
        n = path.split('/')[-1]
        if n.startswith(VEHICLE_PREFIXES):
            skipped += 1
            continue
        sm = EAL.load_asset(path)
        if not sm:
            continue
        try:
            ns = sm.get_editor_property('nanite_settings')
            if ns.enabled:
                skipped += 1
                continue
            sm.modify()
            ns.enabled = True
            sm.set_editor_property('nanite_settings', ns)
            try:
                sm.post_edit_change()
            except Exception:
                pass
            ok = EAL.save_asset(path, False)
            try:
                EAL.save_loaded_asset(sm, False)
            except Exception:
                pass
            log('enabled %s save=%s' % (n, ok))
            done += 1
        except Exception as e:
            log('FAIL %s: %s' % (n, e))
            fail += 1
    log('=== done=%d skipped=%d fail=%d ===' % (done, skipped, fail))


main()