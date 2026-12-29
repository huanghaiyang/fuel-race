"""P77: 给 PrimeRidge 老地图散布网格补开 Nanite，并给其运行时母材质 M_FuelParam 加 Nanite 用途。

背景：VSM `[VSM] Non-Nanite Marking Job Queue overflow` 警告的根因是非 Nanite 大面积网格在
VSM 页标记阶段生成大量 large job，超过每组 128 槽的队列。P77 已先把 109 个关闭 Nanite 的
SM_FH_* 散布网格重新打开；高预设复测后仍溢出的来源是 FuelPrimeMap 的群系散布 ISM：
SM_Rock_01..05 / SM_Pine / SM_DeadTree / SM_Cactus / SM_Scrub（全部 non-nanite，部分缩放 7..18 倍）。
本脚本只改 Nanite 开关和材质用途标记，不动几何/贴图/材质参数，视觉不变。

运行：
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_p77_legacy_nanite.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
MESH_BASE = '/Game/FuelRace/Meshes'
MAT_BASE = '/Game/FuelRace/Materials'
MESHES = ['SM_Rock_01', 'SM_Rock_02', 'SM_Rock_03', 'SM_Rock_04', 'SM_Rock_05',
          'SM_Pine', 'SM_DeadTree', 'SM_Cactus', 'SM_Scrub']
MATS = ['M_FuelParam']


def log(s):
    unreal.log('[FR-P77NANITE] ' + str(s))


def main():
    for mn in MATS:
        path = MAT_BASE + '/' + mn
        mat = EAL.load_asset(path)
        if not mat:
            log('MAT MISSING ' + mn)
            continue
        try:
            mat.modify()
            MEL.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE)
            try:
                MEL.recompile_material(mat)
            except Exception:
                pass
            ok = EAL.save_asset(path, False)
            try:
                EAL.save_loaded_asset(mat, False)
            except Exception:
                pass
            log('MAT usage Nanite set %s saved=%s' % (mn, ok))
        except Exception as e:
            log('MAT FAIL %s: %s' % (mn, e))

    for n in MESHES:
        path = MESH_BASE + '/' + n
        sm = EAL.load_asset(path)
        if not sm:
            log('MESH MISSING ' + n)
            continue
        try:
            ns = sm.get_editor_property('nanite_settings')
            if ns.enabled:
                log('already ' + n)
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
            log('MESH enabled %s save=%s' % (n, ok))
        except Exception as e:
            log('MESH FAIL %s: %s' % (n, e))
    log('=== done ===')


main()