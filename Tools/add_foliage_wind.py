# -*- coding: utf-8 -*-
"""P68-1: 给植被母材质 M_SinaiFoliage 注入顶点风摆（World Position Offset）。

设计：
  - 不重建母材质（保留 P47/P51 注入的湿润链：MPC_FuelWet.Wetness 驱动 Roughness / BaseColor）；
  - 新增节点全部打上 Desc='FR_FoliageWind' 标签，可重复运行（已接入则跳过）；
  - 摆动只取决于顶点在模型局部空间的高度（MaterialExpressionLocalPosition，HISM 实例同样按各自局部坐标）：
      h = max(LP.z, 0) * 0.01 (m)   w = saturate(h/1.6 + h*0.12)   根部固定，越高摆幅越大（草 ~0.25，灌木 ~0.8，树冠 1.0）
  - 风场直接读已有全局 MPC_FuelWind（AFuelWorld::UpdateWeatherVisuals 每帧写入）：
      WindStrength（阵风包络 × 天气风力）、WindDir（归一化风向 XY）、
      再叠加 Time 驱动的主摆（1.15 + 0.95·strength Hz）+ 侧向二次摆 + 垂直抖动（叶簇颤动）；
  - 世界坐标做相位错开（相邻植株不同步），SwayScale 标量参数默认 1.0 可被单个 MID 关掉。

运行：
  UnrealEditor-Cmd.exe D:/sgames/fuel-race/FuelRace.uproject -run=pythonscript
      -script=D:/sgames/fuel-race/Tools/add_foliage_wind.py -unattended -nosplash
"""
import os
import traceback
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TAG = 'FR_FoliageWind'
LOG_PATH = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), 'Saved', 'Logs', 'foliage_wind_script.log')


def log(msg):
    unreal.log('[FR-FOLWIND] ' + str(msg))
    try:
        with open(LOG_PATH, 'a', encoding='utf-8') as f:
            f.write(str(msg) + '\n')
    except Exception:
        pass


WIND_CODE = (
    'float h = max(LP.z, 0.0) * 0.01;\n'
    'float w = saturate(h / 1.6 + h * 0.12);\n'
    'float ws = saturate(Strength);\n'
    'float amp = 8.0 * SwayScale * (0.30 + 0.85 * ws) * w;\n'
    'float2 d = Dir.xy;\n'
    'float dl = length(d);\n'
    'd = dl > 0.01 ? d / dl : float2(0.85, 0.53);\n'
    'float2 p = float2(WP.x, WP.y) * 0.01;\n'
    'float ph = p.x * 0.35 + p.y * 0.42 + TM * (1.15 + 0.95 * ws);\n'
    'float s1 = sin(ph) + 0.42 * sin(ph * 2.13 + 1.3);\n'
    'float s2 = sin(ph * 1.57 + 0.6);\n'
    'float s3 = sin(ph * 2.37 + 2.1);\n'
    'float3 fwd = float3(d.x, d.y, 0.0);\n'
    'float3 side = float3(-d.y, d.x, 0.0);\n'
    'return fwd * (s1 * amp) + side * (s2 * amp * 0.32) + float3(0.0, 0.0, 1.0) * (s3 * amp * 0.16);'
)


def main():
    mat = EAL.load_asset(BASE + '/Materials/M_SinaiFoliage')
    if not mat:
        log('ABORT: M_SinaiFoliage missing')
        return
    mpc = EAL.load_asset(BASE + '/Materials/MPC_FuelWind')
    if not mpc:
        log('ABORT: MPC_FuelWind missing')
        return

    # 幂等：WPO 已接到本脚本的节点则直接返回
    cur = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    if cur is not None:
        try:
            desc = str(cur.get_editor_property('desc'))
        except Exception:
            desc = ''
        if desc == TAG:
            log('already wired (FR_FoliageWind), skip')
            return
        log('WPO already driven by another node (%s) — leave untouched' % cur.get_name())
        return

    def mk(cls, x, y, desc=None):
        e = MEL.create_material_expression(mat, cls, x, y)
        e.set_editor_property('desc', desc or TAG)
        return e

    def coll(name, x, y):
        e = mk(unreal.MaterialExpressionCollectionParameter, x, y)
        e.set_editor_property('collection', mpc)
        e.set_editor_property('parameter_name', name)
        return e

    wp = mk(unreal.MaterialExpressionWorldPosition, -1500, -200)
    lp = mk(unreal.MaterialExpressionLocalPosition, -1500, -20)
    tm = mk(unreal.MaterialExpressionTime, -1500, 160)
    phase = coll('WindPhase', -1500, 300)
    strength = coll('WindStrength', -1500, 420)
    wdir = coll('WindDir', -1500, 540)
    sway = mk(unreal.MaterialExpressionScalarParameter, -1500, 700)
    sway.set_editor_property('parameter_name', 'SwayScale')
    sway.set_editor_property('default_value', 1.0)

    custom = mk(unreal.MaterialExpressionCustom, -1050, 80)
    custom.set_editor_property('code', WIND_CODE)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = ['WP', 'LP', 'TM', 'Phase', 'Strength', 'Dir', 'SwayScale']
    ci_list = []
    for nm in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ci_list.append(ci)
    custom.set_editor_property('inputs', ci_list)

    conns = [('WP', wp), ('LP', lp), ('TM', tm), ('Phase', phase), ('Strength', strength), ('Dir', wdir), ('SwayScale', sway)]
    for nm, node in conns:
        ok = MEL.connect_material_expressions(node, '', custom, nm)
        log('connect %s -> %s : %s' % (node.get_class().get_name(), nm, ok))
    okp = MEL.connect_material_property(custom, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    log('connect WPO property: %s' % okp)

    # 回读校验：WPO 输入节点必须是本 Custom 节点
    chk = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    log('verify WPO input = %s' % (chk.get_name() if chk else 'None'))
    if chk is None or chk.get_name() != custom.get_name():
        log('VERIFY FAILED — abort save')
        return
    # 顺带校验湿润链仍在（Roughness 必须还有输入）
    rgh = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_ROUGHNESS)
    bc = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    log('wet chain check: Roughness=%s BaseColor=%s' % (rgh.get_name() if rgh else 'None', bc.get_name() if bc else 'None'))
    if rgh is None or bc is None:
        log('WARNING: wet chain missing (was it broken before?)')

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile note: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('DONE: M_SinaiFoliage wind WPO wired (MPC_FuelWind: WindPhase/WindStrength/WindDir + Time, local-height mask)')


try:
    main()
except Exception:
    log('FATAL\n' + traceback.format_exc())