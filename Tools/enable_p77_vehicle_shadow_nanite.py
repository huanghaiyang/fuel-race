"""P77: 给车辆合并车身（仅投影代理用）与车轮网格开 Nanite，并给 M_FuelVehiclePBR 补 Nanite 用途。

背景：除车辆外所有环境/散布网格已开 Nanite 后，VSM 页重叠诊断只剩 FuelVehicle_0 的 BodyMesh（95 页）
与 WheelFL/FR（95 页），高预设 frame 2 的 Non-Nanite Marking Job Queue overflow 仍复现（4 辆车
× (1 合并车身 + 4 轮) 的非 Nanite large job，叠加程序化地形网格）。分件 Part_* 仍保持非 Nanite（不投影，
仅主通道），只把作为 shadow-only 代理的合并 SM_<Car> 与 SM_Wheel_* 改走 Nanite VSM 路径。

运行：
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_p77_vehicle_shadow_nanite.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
MESH_BASE = '/Game/FuelRace/Meshes'
MAT_BASE = '/Game/FuelRace/Materials'
MESHES = ['SM_DuneReaper', 'SM_RidgeBreaker', 'SM_SandViper',
          'SM_Wheel_Dune', 'SM_Wheel_Ridge', 'SM_Wheel_Viper']
MATS = ['M_FuelVehiclePBR', 'M_FuelParam']


def log(s):
    unreal.log('[FR-P77VEH] ' + str(s))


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