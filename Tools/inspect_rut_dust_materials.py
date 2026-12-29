# -*- coding: utf-8 -*-
"""
P72-B 车辙/沙尘材质只读巡检脚本（UE 编辑器 Python，由 Organizer 执行；Subagent B 不自行跑 UE）。

目的：用户反馈“引导车辙/车尾沙尘在不同环境或地面贴图下变蓝/变绿，尤其日出明显”。
C++ 侧已对地面反照率与太阳 tint 做冷暖收敛（见 FuelWorldWheelSpray / FuelSinaiRuts /
FuelSinaiRutDeform），本脚本只做材质侧取证，确认 uasset 内不存在：
  1) 烘焙好的冷色常量（Constant3Vector / VectorParameter 默认值 B>R 或 G>R）；
  2) 顶点色通道错位（VertexColor 表达式被接进错误通道）；
  3) 贴图 sRGB 标记异常（颜色贴图应 sRGB=true，通道掩码贴图应 sRGB=false）；
  4) 半透明/光照模型接了天光/环境色导致冷染。

用法（在 UE 编辑器内）：
  Tools → Execute Python Script，选择本文件；或命令行 -run=pythonscript -script=inspect_rut_dust_materials.py
日志前缀：[FR-RUTCOLOR] / [FR-RUTCOLOR-WARN]，结果同时写入 .tmp/p72/B/inspect_rut_dust_materials.log
"""
import os
import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary

MAT_PATHS = [
    '/Game/FuelRace/Materials/M_RouteRuts',
    '/Game/FuelRace/Materials/M_TireTrack',
    '/Game/FuelRace/Materials/M_SoftPuffBall',
    '/Game/FuelRace/Materials/M_DustVeil',
    '/Game/FuelRace/Materials/M_SandTwister',
    '/Game/FuelRace/Materials/M_MudflapRubber',
    '/Game/FuelRace/Materials/M_SinaiGroundBlend',
]

OUT = r'D:\sgames\fuel-race\.tmp\p72\B\inspect_rut_dust_materials.log'
os.makedirs(os.path.dirname(OUT), exist_ok=True)
_lines = []


def log(msg, warn=False):
    tag = '[FR-RUTCOLOR-WARN]' if warn else '[FR-RUTCOLOR]'
    line = '%s %s' % (tag, msg)
    _lines.append(line)
    unreal.log(line)


def is_cool(c):
    """冷色判定：蓝>红 或 绿>红（容差 0.02，避免量化噪声误报）。"""
    return c.b > c.r + 0.02 or c.g > c.r + 0.02


def cool_tag(c):
    if c.b > c.r + 0.02:
        return 'COOL-B'
    if c.g > c.r + 0.02:
        return 'COOL-G'
    return 'warm/neutral'


def fmt(c):
    return '(%.3f, %.3f, %.3f)' % (c.r, c.g, c.b)


def get_prop(obj, names):
    """按候选属性名依次尝试读取，兼容 unreal Python 大小写差异。"""
    for n in names:
        try:
            return obj.get_editor_property(n)
        except Exception:
            pass
    return None


def inspect_mat(path):
    mat = EAL.load_asset(path)
    if not mat:
        log('MISSING %s' % path, warn=True)
        return
    log('=== %s ===' % path)
    try:
        log('blend_mode=%s shading_model=%s two_sided=%s' % (
            mat.get_editor_property('blend_mode'),
            mat.get_editor_property('shading_model'),
            mat.get_editor_property('two_sided')))
    except Exception as ex:
        log('property read err: %s' % ex, warn=True)

    exprs = MEL.get_material_expressions(mat)
    log('expression count=%d' % len(exprs))
    for e in exprs:
        cls = e.get_class().get_name()
        name = e.get_name()

        # 常量三维向量
        if cls == 'MaterialExpressionConstant3Vector':
            c = get_prop(e, ['constant', 'Constant'])
            if c is not None:
                log('  Const3Vec %s %s -> %s' % (name, fmt(c), cool_tag(c)),
                    warn=is_cool(c))
        # 向量参数默认值
        elif cls == 'MaterialExpressionVectorParameter':
            c = get_prop(e, ['default_value', 'DefaultValue'])
            if c is not None:
                log('  VectorParam %s %s default=%s' % (name, fmt(c), cool_tag(c)),
                    warn=is_cool(c))
        # 贴图采样：记录贴图路径与 sRGB
        elif 'TextureSample' in cls:
            tex = e.get_editor_property('texture')
            tname = tex.get_name() if tex else 'NONE'
            srgb = '?'
            if tex:
                try:
                    srgb = tex.get_editor_property('srgb')
                except Exception:
                    srgb = '?'
            log('  TexSample %s texture=%s srgb=%s' % (name, tname, srgb))
        # 顶点色：确认其接进 BaseColor/Emissive（通道错位需人工看连线）
        elif cls == 'MaterialExpressionVertexColor':
            log('  VertexColor %s (check output channel wiring in graph)' % name, warn=True)
        # 标量常量（仅记录，不判冷暖）
        elif cls == 'MaterialExpressionConstant':
            log('  Constant %s r=%.3f' % (name, e.get_editor_property('r')))


def main():
    for p in MAT_PATHS:
        inspect_mat(p)
    try:
        with open(OUT, 'w', encoding='utf-8') as f:
            f.write('\n'.join(_lines))
        unreal.log('[FR-RUTCOLOR] log written: %s' % OUT)
    except Exception as ex:
        unreal.log('[FR-RUTCOLOR-WARN] write log failed: %s' % ex)


main()
