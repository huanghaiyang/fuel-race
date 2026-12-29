"""P47: 给全部 PBR 母材质注入“全局湿润度”节点（幂等；先清理旧 FRWet 节点再重建，输出引脚按节点实际输出名校验）。

湿润模型（由 MPC_FuelWet.Wetness ∈ [0,1] 驱动，C++ 每帧写入）：
  Roughness' = lerp(Roughness, Roughness * 0.14, Wetness)       —— 湿表面粗糙度大幅下降 → 强烈天光/环境反射
  BaseColor' = BaseColor * lerp(1.0, 0.55, Wetness)             —— 湿表面反照率压暗（水膜/浸湿变深）
覆盖母材质：地面/混合地面/道路/植被/建筑/车辆/道具/路标/海面（存在即注入，缺失跳过）。
P51: M_SinaiTerrain 已从 MASTERS 移除——地形材质改由 Tools/upgrade_terrain_material.py 原生实现湿润
     （裸地同此公式；植被地面经 SinaiSplatB.Bss + MPC_FuelWet.VegWetness 额外加湿/保水），不可在此重复注入。

P67 修复（彻底修好“重跑后 BaseColor/Roughness 断开 → 植被/建筑/道路/道具全变黑”）：
  UE 5.9 的 MaterialEditingLibrary.get_inputs_for_material_expression(mat, node) 返回的是 Array[MaterialExpression]
  （每个输入引脚对应的上游节点本身），不是带 .expression / .output_index 的 FExpressionInput 结构体；
  get_input_node_output_names_for_material_expression(node) 也只接受 1 个参数（节点），返回“每个输入引脚接到的
  上游输出名”。旧脚本按结构体读取并在 try/except 里吞掉异常 → 永远拿不到原始来源 → cleanup 删掉 FRWet 链后
  BaseColor/Roughness 悬空（母材质默认黑色）。现在：
    * 用 get_inputs_for_material_expression + get_input_node_output_names_for_material_expression(node) 取回
      “上游节点 + 输出引脚名”；
    * 若当前属性直接接的就是 FRWet 根节点而源头取不回来 → 直接中止该材质（不清理、不保存），宁可不湿润也不变黑；
    * 每次连接都用 get_inputs_for_material_expression 回读校验（节点 + 输出引脚名）；
    * 运行日志写入 Saved/Logs/wetmat_script.log（commandlet 下 unreal.log 不进主日志）。
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/add_wetness_to_materials.py -unattended -nosplash -AllowCommandletRendering
"""
import os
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

LOGFILE = r'D:/sgames/fuel-race/Saved/Logs/wetmat_script.log'


def log(m):
    s = '[FR-WETMAT] ' + str(m)
    unreal.log(s)
    try:
        os.makedirs(os.path.dirname(LOGFILE), exist_ok=True)
        with open(LOGFILE, 'a', encoding='utf-8') as f:
            f.write(s + '\n')
    except Exception:
        pass


def find_mat(name):
    for p in (BASE + '/Materials/' + name, BASE + '/Materials/Props/' + name):
        if EAL.does_asset_exist(p):
            return p
    return None


def out_names_of(node):
    """节点的全部输出引脚名（UE 5.9: get_material_expression_output_names(node)，1 个参数）。"""
    try:
        return [str(x) for x in MEL.get_material_expression_output_names(node)]
    except Exception:
        return []


def _desc_of(e):
    try:
        return str(e.get_editor_property('desc'))
    except Exception:
        return ''


def _input_src(mat, node, idx):
    """取节点 node 第 idx 个输入引脚的上游 (expression, 输出引脚名)。

    UE 5.9 API：
      get_inputs_for_material_expression(mat, node) -> Array[MaterialExpression]（按输入引脚顺序）
      get_input_node_output_names_for_material_expression(node) -> Array[str]（按输入引脚顺序，上游输出名）
    """
    try:
        ins = MEL.get_inputs_for_material_expression(mat, node)
        if not ins or len(ins) <= idx or ins[idx] is None:
            return None, ''
        src = ins[idx]
        pin = ''
        try:
            names = [str(x) for x in MEL.get_input_node_output_names_for_material_expression(node)]
            if names and len(names) > idx:
                pin = names[idx]
        except Exception:
            pin = ''
        # 用输出名表校验/规范化 pin；若 pin 不在输出表里（例如空名但只有一个输出）保持原样
        outs = out_names_of(src)
        if pin and outs and pin not in outs:
            pin = ''
        return src, pin
    except Exception:
        return None, ''


def try_connect(mat, src, pin, dst, in_name, in_pin_idx):
    """连接并用 get_inputs_for_material_expression 回读校验（节点名 + 上游输出名），失败返回 False。"""
    try:
        ok = MEL.connect_material_expressions(src, pin, dst, in_name)
        if ok is False:
            return False
    except Exception:
        return False
    try:
        ins = MEL.get_inputs_for_material_expression(mat, dst)
        if not ins or len(ins) <= in_pin_idx or ins[in_pin_idx] is None:
            return False
        if ins[in_pin_idx].get_name() != src.get_name():
            return False
        if pin:
            names = [str(x) for x in MEL.get_input_node_output_names_for_material_expression(dst)]
            if names and len(names) > in_pin_idx and names[in_pin_idx] and names[in_pin_idx] != pin:
                return False
        return True
    except Exception:
        return False


def connect_src(mat, src, pins, dst, in_name, in_pin_idx=0):
    used = None
    for p in pins:
        if try_connect(mat, src, p, dst, in_name, in_pin_idx):
            used = p
            break
    return used


def pin_order(node, kind):
    outs = out_names_of(node)
    if len(outs) <= 1:
        return ['']
    if kind == 'color':
        pref = ['RGB', 'RGBA', 'Color', 'XY']
    else:
        pref = ['R', 'A', 'X']
    return [p for p in pref if p in outs] + [p for p in outs if p not in pref]


def cleanup(mat):
    """逐个删除 desc==FRWet 的旧节点（每次重新取快照，避免持有已删除对象；delete_material_expression 会断开所有连接）。"""
    n = 0
    for _ in range(64):
        target = None
        try:
            for e in list(MEL.get_material_expressions(mat)):
                if _desc_of(e) == TAG:
                    target = e
                    break
        except Exception:
            break
        if target is None:
            break
        try:
            MEL.delete_material_expression(mat, target)
            n += 1
        except Exception:
            break
    return n


def inject(path, mpc):
    mat = EAL.load_asset(path)
    if not mat:
        log('load failed ' + path)
        return False

    # ── P67：在 cleanup 之前穿透已有 FRWet 链，缓存真正的原始 Roughness / BaseColor 来源（节点 + 输出引脚）──
    propR = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_ROUGHNESS)
    propB = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    origR = origRpin = None
    origB = origBpin = None
    if propR is not None and _desc_of(propR) == TAG:
        # FRWet 粗糙度链根节点是 lerpR，输入 0(A) 就是原始粗糙度
        origR, origRpin = _input_src(mat, propR, 0)
        if origR is None:
            log('%s ABORT: Roughness points at FRWet but source could not be recovered (leave material untouched)' % path)
            return False
    elif propR is not None:
        origR = propR
    if propB is not None and _desc_of(propB) == TAG:
        # FRWet 基色链根节点是 bmul，输入 0(A) 就是原始 BaseColor
        origB, origBpin = _input_src(mat, propB, 0)
        if origB is None:
            log('%s ABORT: BaseColor points at FRWet but source could not be recovered (leave material untouched)' % path)
            return False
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
    ok_all = True
    # ---------------- Roughness ----------------
    if origR:
        rpins = [origRpin] if origRpin else pin_order(origR, 'scalar')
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
        if None in (p1, p2, p3, p4):
            ok_all = False
    else:
        log('%s: no Roughness input node' % path)
        ok_all = False

    # ---------------- BaseColor ----------------
    if origB:
        bpins = [origBpin] if origBpin else pin_order(origB, 'color')
        lk = expr(unreal.MaterialExpressionLinearInterpolate, -1500, 1100)
        lk.set_editor_property('const_a', 1.0)
        lk.set_editor_property('const_b', 0.55)
        p0 = connect_src(mat, w, [''], lk, 'Alpha', 2)
        bmul = expr(unreal.MaterialExpressionMultiply, -1150, 1080)
        p1 = connect_src(mat, origB, bpins, bmul, 'A', 0)
        p2 = connect_src(mat, lk, [''], bmul, 'B', 1)
        try:
            MEL.connect_material_property(bmul, '', unreal.MaterialProperty.MP_BASE_COLOR)
        except Exception as ex:
            log('%s basecolor prop: %s' % (path, ex))
        done.append('BC[%s %s %s | pins=%s]' % (p0, p1, p2, bpins))
        if None in (p0, p1, p2):
            ok_all = False
    else:
        log('%s: no BaseColor input node' % path)
        ok_all = False

    if not ok_all:
        log('%s ERROR: some connections failed -> %s' % (path, ' '.join(done)))
        EAL.save_loaded_asset(mat)
        return False

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile %s: %s' % (path, str(ex)[:140]))
    EAL.save_loaded_asset(mat)
    log('wet %s (removed %d old) %s' % (path, removed, ' '.join(done)))
    return True


def main():
    try:
        os.makedirs(os.path.dirname(LOGFILE), exist_ok=True)
        with open(LOGFILE, 'w', encoding='utf-8') as f:
            f.write('[FR-WETMAT] ==== run start ====\n')
    except Exception:
        pass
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