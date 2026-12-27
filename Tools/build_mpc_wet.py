"""P47/P51: 创建/补齐全局湿润度材质参数集合 /Game/FuelRace/Materials/MPC_FuelWet。

参数：
  Wetness (scalar, 0..1)：全模型湿润度（P47b 暴雨上限 0.45）。由 AFuelWorld::UpdateRainFX 每帧按雷雨强度推进（湿透快、风干慢）。
  VegWetness (scalar, 0..1)：P51 植被地面保水度。随雨快涨，雨后风干比 Wetness 慢约 8 倍；
      地形材质 M_SinaiTerrain 用它 + 植被遮罩（SinaiSplatB.a）让有植物的地面比裸沙更湿（见 Tools/upgrade_terrain_material.py P51）。
其它 PBR 母材质（地面/植被/建筑/道具/车辆/路标/海面）通过 MaterialExpressionCollectionParameter 读取 Wetness，
统一做“粗糙度下降 + 反照率压暗”的湿润效果（见 Tools/add_wetness_to_materials.py；M_SinaiTerrain 已改为原生湿润，不在该表内）。

幂等：已存在则只追加缺失参数（保留已有结构体条目 → Wetness 的 ParameterId GUID 不变，其它材质引用不失效）。
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/build_mpc_wet.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
PATH = BASE + '/Materials/MPC_FuelWet'
PARAMS = [('Wetness', 0.0), ('VegWetness', 0.0)]


def log(m):
    unreal.log('[FR-MPCWET] ' + str(m))


def main():
    if EAL.does_asset_exist(PATH):
        mpc = EAL.load_asset(PATH)
        sps = list(mpc.get_editor_property('scalar_parameters'))
        names = [str(x.get_editor_property('parameter_name')) for x in sps]
        changed = False
        for nm, dv in PARAMS:
            if nm not in names:
                sp = unreal.CollectionScalarParameter()
                sp.set_editor_property('parameter_name', nm)
                sp.set_editor_property('default_value', dv)
                sps.append(sp)
                changed = True
        if not changed:
            log('MPC_FuelWet already exists: %s' % names)
            return
        mpc.set_editor_property('scalar_parameters', sps)
        EAL.save_loaded_asset(mpc)
        log('MPC_FuelWet appended: %s' % [str(x.get_editor_property('parameter_name')) for x in sps])
        return
    mpc = AT.create_asset('MPC_FuelWet', BASE + '/Materials', unreal.MaterialParameterCollection,
                          unreal.MaterialParameterCollectionFactoryNew())
    sps = []
    for nm, dv in PARAMS:
        sp = unreal.CollectionScalarParameter()
        sp.set_editor_property('parameter_name', nm)
        sp.set_editor_property('default_value', dv)
        sps.append(sp)
    mpc.set_editor_property('scalar_parameters', sps)
    EAL.save_loaded_asset(mpc)
    names = [str(x.get_editor_property('parameter_name')) for x in mpc.get_editor_property('scalar_parameters')]
    log('MPC_FuelWet ready: %s' % names)


try:
    main()
except Exception as ex:  # noqa
    import traceback
    log('FAILED: %s\n%s' % (ex, traceback.format_exc()))