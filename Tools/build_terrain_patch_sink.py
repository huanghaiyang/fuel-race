# -*- coding: utf-8 -*-
"""P70-A: 近景高精度地形补丁配套 —— M_SinaiTerrain 粗基底下沉 WPO。

背景与约束（UE 5.9 实测）：
  - M_SinaiTerrain 已引用 2 个全局材质参数集合（MPC_FuelWind / MPC_FuelWet），引擎硬限制
    "A material may only reference 2 different collections"，无法再挂第三个 MPC；
  - 因此 6 个下沉标量（PatchCX / PatchCY / SinkHalf / SinkFeather / SinkDepth / Enabled）追加进
    MPC_FuelWind（地形材质已引用的那个集合），由 AFuelSinaiMap::RebuildNearTerrainPatch 运行时写入；
  - 粗基底在补丁区内整体下沉，避免与近景 9.77m 细面 z-fighting / 穿插；Enabled=0 时整条链输出 0（无位移）。

材质链（追加节点全部 Desc='FR_TerrainPatch'，可重复运行；保留 MPC_FuelWind / MPC_FuelWet 既有节点不动）：
  WorldPosition(绝对世界坐标, WPT_ABSOLUTE_WORLD) -> |WP.xy - (PatchCX,PatchCY)| 的切比雪夫半径 r
  -> smoothstep(SinkHalf, SinkHalf+SinkFeather, r) × Enabled × (1 - NearPatchMask)
  -> 取负 × SinkDepth -> MP_WORLD_POSITION_OFFSET(Z)
  NearPatchMask：材质标量参数，默认 0（粗基底）；近景补丁网格的 MID 置 1，使细面自身不下沉。

幂等：WPO 已接本脚本节点则跳过；被其它节点占用则原样保留、中止保存。

Run:
  . Tools\\Env.ps1
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/build_terrain_patch_sink.py -AllowCommandletRendering -unattended -nosplash -stdout
"""
import os
import traceback
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
# 地形材质已引用的集合（2/2 占用）：下沉标量追加到此集合，不再新建第三个 MPC。
MPC_PATH = BASE + '/Materials/MPC_FuelWind'
MAT_PATH = BASE + '/Materials/M_SinaiTerrain'
TAG = 'FR_TerrainPatch'
LOG_PATH = os.path.join(
    unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()),
    'Saved', 'Logs', 'terrain_patch_sink.log')

# 默认值（cm / 开关）：运行时由 C++ 覆盖；SinkHalf ≈ 29 细格、SinkFeather ≈ 3 细格、SinkDepth 800cm。
PARAMS = [
    ('PatchCX', 0.0),
    ('PatchCY', 0.0),
    ('SinkHalf', 28320.0),
    ('SinkFeather', 2930.0),
    ('SinkDepth', 800.0),
    ('Enabled', 0.0),
]


def log(msg):
    unreal.log('[FR-TERPATCH] ' + str(msg))
    try:
        os.makedirs(os.path.dirname(LOG_PATH), exist_ok=True)
        with open(LOG_PATH, 'a', encoding='utf-8') as f:
            f.write(str(msg) + '\n')
    except Exception:
        pass


def ensure_mpc():
    mpc = EAL.load_asset(MPC_PATH) if EAL.does_asset_exist(MPC_PATH) else None
    if mpc is None:
        log('ABORT: MPC_FuelWind missing')
        return None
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
    if changed:
        # 复用已有结构体条目：只追加缺失参数，保留已有 ParameterId GUID（风场节点引用不失效）。
        mpc.set_editor_property('scalar_parameters', sps)
    EAL.save_loaded_asset(mpc)
    log('MPC_FuelWind sink params ready: %s' % [
        str(x.get_editor_property('parameter_name'))
        for x in mpc.get_editor_property('scalar_parameters')])
    return mpc


def cleanup(mat):
    """删除旧的 FR_TerrainPatch 节点（每次重取快照，避免持有已删除对象）。"""
    n = 0
    for _ in range(64):
        target = None
        for e in list(MEL.get_material_expressions(mat)):
            if str(e.get_editor_property('desc')) == TAG:
                target = e
                break
        if target is None:
            break
        MEL.delete_material_expression(mat, target)
        n += 1
    return n


def main():
    if not EAL.does_asset_exist(MAT_PATH):
        log('ABORT: M_SinaiTerrain missing')
        return
    mpc = ensure_mpc()
    if mpc is None:
        return

    mat = EAL.load_asset(MAT_PATH)
    cur = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    if cur is not None:
        try:
            desc = str(cur.get_editor_property('desc'))
        except Exception:
            desc = ''
        if desc != TAG:
            log('WPO owned by another node (%s) — leave untouched' % cur.get_name())
            return
        # WPO 已由本脚本节点驱动：落入下方 cleanup + 重建，保证重复运行时节点/参数被刷新。

    removed = cleanup(mat)

    def mk(cls, x, y):
        e = MEL.create_material_expression(mat, cls, x, y)
        e.set_editor_property('desc', TAG)
        return e

    wp = mk(unreal.MaterialExpressionWorldPosition, -3200, 120)
    try:
        # 绝对世界坐标，排除材质自身 shader offset（与任务口径一致）
        wp.set_editor_property('world_position_shader_offset',
                               unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    except Exception as ex:
        log('wpos offset note: %s' % ex)

    def coll(name, x, y):
        e = mk(unreal.MaterialExpressionCollectionParameter, x, y)
        e.set_editor_property('collection', mpc)
        e.set_editor_property('parameter_name', name)
        return e

    c_cx = coll('PatchCX', -3200, 260)
    c_cy = coll('PatchCY', -3200, 340)
    c_half = coll('SinkHalf', -3200, 420)
    c_feather = coll('SinkFeather', -3200, 500)
    c_depth = coll('SinkDepth', -3200, 580)
    c_enabled = coll('Enabled', -3200, 660)

    # 近景补丁掩码：材质标量参数，默认 0（粗基底参与下沉）；近景补丁 MID 置 1 时细面自身不下沉。
    mask = mk(unreal.MaterialExpressionScalarParameter, -3200, 740)
    mask.set_editor_property('parameter_name', 'NearPatchMask')
    mask.set_editor_property('default_value', 0.0)

    code = (
        'float2 d = abs(WP.xy - float2(CX, CY));\n'
        'float r = max(d.x, d.y);\n'
        'float w = smoothstep(Half, Half + Feather, r);\n'
        'w *= saturate(Enabled) * (1.0 - Mask);\n'
        'return float3(0.0, 0.0, -w * Depth);\n'
    )
    custom = mk(unreal.MaterialExpressionCustom, -2700, 360)
    custom.set_editor_property('code', code)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = ['WP', 'CX', 'CY', 'Half', 'Feather', 'Depth', 'Enabled', 'Mask']
    ci_list = []
    for nm in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ci_list.append(ci)
    custom.set_editor_property('inputs', ci_list)

    conns = [('WP', wp), ('CX', c_cx), ('CY', c_cy), ('Half', c_half),
             ('Feather', c_feather), ('Depth', c_depth), ('Enabled', c_enabled),
             ('Mask', mask)]
    for nm, node in conns:
        ok = MEL.connect_material_expressions(node, '', custom, nm)
        log('connect %s -> %s : %s' % (node.get_class().get_name(), nm, ok))

    okp = MEL.connect_material_property(custom, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    log('connect WPO property: %s' % okp)

    chk = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    if chk is None or chk.get_name() != custom.get_name():
        log('VERIFY FAILED — abort save')
        return
    # 既有链完整性抽查：BaseColor / Roughness 仍有输入，避免误删导致母材质发黑。
    rgh = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_ROUGHNESS)
    bc = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    log('chain check: Roughness=%s BaseColor=%s' % (
        rgh.get_name() if rgh else 'None', bc.get_name() if bc else 'None'))
    if rgh is None or bc is None:
        log('WARNING: wet/terrain chain missing an input (was it broken before?)')

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile note: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('DONE: M_SinaiTerrain sink WPO wired (MPC_FuelWind, removed %d old nodes)' % removed)


try:
    main()
except Exception:
    log('FATAL\n' + traceback.format_exc())
