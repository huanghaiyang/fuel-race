"""P77: 给西奈场景大型环境网格补开 Nanite，并给其运行时母材质补 Nanite 用途。

背景：VSM Non-Nanite Marking Job Queue overflow。补开旧 PrimeRidge 散布网格后，高预设复测
仍报告 FuelWorld_0.StaticMeshComponent_*（城镇建筑/加油站/检查点等 ISM，单实例 200+ 页）
和 FuelPrimeMap ISM，均为 non-nanite 大面积网格。本脚本仅开启下列网格的 nanite_settings.enabled
（不动几何/UV/贴图/材质参数），并给 M_BuildingPBR / M_Sign / M_FuelParam 补 MATUSAGE_Nanite。

运行：
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_p77_env_nanite.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
MESH_BASE = '/Game/FuelRace/Meshes'
MAT_BASE = '/Game/FuelRace/Materials'
MESHES = [
    'SM_Sinai_Barrier', 'SM_Sinai_Boulder_A', 'SM_Sinai_Boulder_B',
    'SM_Sinai_Building_A', 'SM_Sinai_Building_B', 'SM_Sinai_Building_C', 'SM_Sinai_Building_D',
    'SM_Sinai_Cliff_A', 'SM_Sinai_Cliff_B', 'SM_Sinai_DuneMarker',
    'SM_Sinai_FinishGate', 'SM_Sinai_FlagPole', 'SM_Sinai_Gantry', 'SM_Sinai_Grandstand',
    'SM_Sinai_LampPost', 'SM_Sinai_Mesa', 'SM_Sinai_Mosque', 'SM_Sinai_RoadBoard',
    'SM_Sinai_Spire', 'SM_Sinai_Tent', 'SM_Sinai_TireStack',
    'SM_Arch_01', 'SM_Billboard_01', 'SM_Billboard_02', 'SM_Billboard_03',
    'SM_Container', 'SM_Grit_01', 'SM_Grit_02', 'SM_Grit_03', 'SM_Grit_04',
    'SM_Observatory', 'SM_RadioTower', 'SM_Refuel', 'SM_StartGate', 'SM_WindTurbine',
    'SM_FlarePylon', 'SM_FuelCache',
    'SM_PH_Boulder1', 'SM_PH_Boulder2', 'SM_PH_Boulder3', 'SM_PH_Boulder4', 'SM_PH_Boulder5',
    'SM_PH_Cliff01', 'SM_PH_Cliff02',
]
MATS = ['M_FuelParam', 'M_BuildingPBR', 'M_Sign']


def log(s):
    unreal.log('[FR-P77ENV] ' + str(s))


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