"""P47: 给全部 PBR 母材质注入“全局湿润度”节点（幂等；先清理旧 FRWet 节点再重建，输出引脚按节点实际输出名校验）。

湿润模型（由 MPC_FuelWet.Wetness ∈ [0,1] 驱动，C++ 每帧写入）：
  Roughness' = lerp(Roughness, Roughness * 0.14, Wetness)       —— 湿表面粗糙度大幅下降 → 强烈天光/环境反射
  BaseColor' = BaseColor * lerp(1.0, 0.55, Wetness)             —— 湿表面反照率压暗（水膜/浸湿变深）
覆盖母材质：地面/混合地面/道路/植被/建筑/车辆/道具/路标/海面（存在即注入，缺失跳过）。
P51: M_SinaiTerrain 已从 MASTERS 移除——地形材质改由 Tools/upgrade_terrain_material.py 原生实现湿润
     （裸地同此公式；植被地面经 SinaiSplatB.a 植被遮罩 + MPC_FuelWet.VegWetness 额外加湿/保水），不可在此重复注入。
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/add_wetness_to_materials.py -unattended -nosplash -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
MPC_PATH = BASE + '/Materials/MPC_FuelWet'
TAG = 'FRWet'

MASTERS = [
    'M_SinaiGround', 'M_SinaiGroundBlend', 'M_SinaiRoad',
    'M_SinaiFoliage', 'M_BuildingPBR', 'M_FuelVehiclePBR', 'M_PropPBR',
    'M_Sign', 'M_Sea', 'M_Track', 'M_Terrain',
]


def log(m):
    unreal.log('[FR-WETMAT] ' + str(m))


def find_mat(name):
    for p in (BASE + '/Materials/' + name, BASE + '/Materials/Props/' + name):
        if EAL.does_asset_exist(p):
            return p
    return None


def out_names_of(mat, node):
    try:
        return [str(x) for x in MEL.get_input_node_output_names_for_material_expression(mat, node)]
    except Exception:
        return []


def try_connect(mat, src, pin, dst, in_name, in_pin_idx):
    """连接并用 get_inputs_for_material_expression 回读校验（防止引脚名写错被静默忽略）。"""
    try:
        MEL.connect_material_expressions(src, pin, dst, in_name)
    except Exception:
        return False
    try:
        ins = MEL.get_inputs_for_material_expression(mat, dst)
        if not ins or len(ins) <= in_pin_idx:
            return False
        c = ins[in_pin_idx]
        ce = c.get_editor_property('expression') if c is not None else None
        if ce is None or ce.get_name() != src.get_name():
            return False
        outs = out_names_of(mat, src)
        if pin in outs:
            oi = c.get_editor_property('output_index')
            if oi != outs.index(pin):
                return False
        return True
    except Exception:
        return True


def connect_src(mat, src, pins, dst, in_name, in_pin_idx=0):
    used = None
    for p in pins:
        if try_connect(mat, src, p, dst, in_name, in_pin_idx):
            used = p
            break
    return used


def pin_order(mat, node, kind):
    outs = out_names_of(mat, node)
    if len(outs) <= 1:
        return outs or ['']
    if kind == 'color':
        pref = ['RGB', 'RGBA', 'Color', 'XY']
    else:
        pref = ['R', 'A', 'X']
    return [p for p in pref if p in outs] + [p for p in outs if p not in pref]


def cleanup(mat):
    n = 0
    try:
        exprs = list(MEL.get_material_expressions(mat))
    except Exception:
        exprs = []
    for e in exprs:
        try:
            if str(e.get_editor_property('desc')) == TAG:
                MEL.delete_material_expression(mat, e)
                n += 1
        except Exception:
            pass
    return n


def _desc_of(e):
    try:
        return str(e.get_editor_property('desc'))
    except Exception:
        return ''


def _input_src(mat, node, idx):
    """取某节点第 idx 个输入的来源 (expression, 输出引脚名)。用于在清理旧 FRWet 链之前找回它下游的真实源头。"""
    try:
        ins = MEL.get_inputs_for_material_expression(mat, node)
        if ins and len(ins) > idx:
            c = ins[idx]
            e = c.get_editor_property('expression') if c is not None else None
            if e is None:
                return None, ''
            oi = c.get_editor_property('output_index')
            outs = out_names_of(mat, e)
            pin = outs[oi] if 0 <= oi < len(outs) else ''
            return e, pin
    except Exception:
        pass
    return None, ''


def inject(path, mpc):
    mat = EAL.load_asset(path)
    if not mat:
        log('load failed ' + path)
        return False

    # P66 修复：旧版先 cleanup 再读属性输入，delete 会把输出引脚清空 → get_material_property_input_node 返回 None →
    #   第二次运行时湿润节点被删掉却没有重接，BaseColor/Roughness 变成默认值（黑色/0.5）→ 花草树木与车体全变黑。
    #   现在在 cleanup 之前穿透已有 FRWet 链，先缓存真正的原始 Roughness / BaseColor 来源（含输出引脚名）。
    propR = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_ROUGHNESS)
    propB = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    origR = origRpin = None
    origB = origBpin = None
    if propR is not None and _desc_of(propR) == TAG:
        # FRWet 粗糙度链根节点是 lerpR，输入 0(A) 就是原始粗糙度
        origR, origRpin = _input_src(mat, propR, 0)
    elif propR is not None:
        origR = propR
    if propB is not None and _desc_of(propB) == TAG:
        # FRWet 基色链根节点是 bmul，输入 0(A) 就是原始 BaseColor
        origB, origBpin = _input_src(mat, propB, 0)
    elif propB is not None:
        origB = propB

    removed = cleanup(mat)

    def expr(cls, x, y, desc=TAG):
        e = MEL.create_material_expression(mat, cls, x, y)
        try:
            e.set_editor_property('desc', desc)
        except Exception:
            pass
        return e

    w = expr(unreal.MaterialExpressionCollectionParameter, -1900, 900)
    w.set_editor_property('collection', mpc)
    w.set_editor_property('parameter_name', 'Wetness')

    done = []
    # ---------------- Roughness ----------------
    if origR:
        rpins = [origRpin] if origRpin else pin_order(mat, origR, 'scalar')
        wetMul = expr(unreal.MaterialExpressionMultiply, -1500, 800)
        wetMul.set_editor_property('const_b', 0.14)
        p1 = connect_src(mat, origR, rpins, wetMul, 'A', 0)
        lerpR = expr(unreal.MaterialExpressionLinearInterpolate, -1150, 820)
        p2 = connect_src(mat, origR, rpins, lerpR, 'A', 0)
        p3 = connect_src(mat, wetMul, [''], lerpR, 'B', 1)
        p4 = connect_src(mat, w, [''], lerpR, 'Alpha', 2)
        try:
            MEL.connect_material_property(lerpR, '', unreal.MaterialProperty.MP_ROUGHNESS)
        except Exception as ex:
            log('%s roughness prop: %s' % (path, ex))
        done.append('R[%s %s %s %s | pins=%s]' % (p1, p2, p3, p4, rpins))
    else:
        log('%s: no Roughness input node' % path)

    # ---------------- BaseColor ----------------
    if origB:
        bpins = [origBpin] if origBpin else pin_order(mat, origB, 'color')
        lk = expr(unreal.MaterialExpressionLinearInterpolate, -1500, 1100)
        lk.set_editor_property('const_a', 1.0)
        lk.set_editor_property('const_b', 0.55)
        connect_src(mat, w, [''], lk, 'Alpha', 2)
        bmul = expr(unreal.MaterialExpressionMultiply, -1150, 1080)
        p1 = connect_src(mat, origB, bpins, bmul, 'A', 0)
        p2 = connect_src(mat, lk, [''], bmul, 'B', 1)
        try:
            MEL.connect_material_property(bmul, '', unreal.MaterialProperty.MP_BASE_COLOR)
        except Exception as ex:
            log('%s basecolor prop: %s' % (path, ex))
        done.append('BC[%s %s | pins=%s]' % (p1, p2, bpins))
    else:
        log('%s: no BaseColor input node' % path)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile %s: %s' % (path, str(ex)[:140]))
    EAL.save_loaded_asset(mat)
    log('wet %s (removed %d old) %s' % (path, removed, ' '.join(done)))
    return True


def main():
    if not EAL.does_asset_exist(MPC_PATH):
        log('MPC_FuelWet missing — run build_mpc_wet.py first')
        return
    mpc = EAL.load_asset(MPC_PATH)
    n = 0
    for nm in MASTERS:
        p = find_mat(nm)
        if not p:
            log('missing master %s (skip)' % nm)
            continue
        if inject(p, mpc):
            n += 1
    log('DONE injected %d materials' % n)


try:
    main()
except Exception as ex:  # noqa
    import traceback
    log('FAILED: %s' % ex)
    log(traceback.format_exc())