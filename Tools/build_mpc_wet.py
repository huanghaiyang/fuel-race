"""P47: 创建全局湿润度材质参数集合 /Game/FuelRace/Materials/MPC_FuelWet。

参数：
  Wetness (scalar, 0..1)：0=全干，1=暴雨饱和湿润。由 AFuelWorld::UpdateRainFX 每帧按雷雨强度推进（湿透快、风干慢）。
所有 PBR 母材质（地形/地面/植被/建筑/道具/车辆/路标/海面）通过 MaterialExpressionCollectionParameter 读取它，
统一做“粗糙度下降 + 反照率压暗”的湿润效果（见 Tools/add_wetness_to_materials.py）。

幂等：已存在则保留（不清空参数，避免 ParameterId 变化导致材质引用失效）。
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/build_mpc_wet.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
PATH = BASE + '/Materials/MPC_FuelWet'


def log(m):
    unreal.log('[FR-MPCWET] ' + str(m))


def main():
    if EAL.does_asset_exist(PATH):
        mpc = EAL.load_asset(PATH)
        names = [str(x.get_editor_property('parameter_name')) for x in mpc.get_editor_property('scalar_parameters')]
        log('MPC_FuelWet already exists: %s' % names)
        if 'Wetness' in names:
            return
        # 仅追加 Wetness，保留已有参数
        sps = list(mpc.get_editor_property('scalar_parameters'))
    else:
        mpc = AT.create_asset('MPC_FuelWet', BASE + '/Materials', unreal.MaterialParameterCollection,
                              unreal.MaterialParameterCollectionFactoryNew())
        sps = []
    sp = unreal.CollectionScalarParameter()
    sp.set_editor_property('parameter_name', 'Wetness')
    sp.set_editor_property('default_value', 0.0)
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