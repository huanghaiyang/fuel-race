"""P47: 雨天视觉系统材质构建（幂等，全部重建）：
  1) 导入程序化贴图 T_RainStreak / T_RainCurtain / T_RainSplash（RawAssets/Textures/Rain → /Game/FuelRace/Textures）
  2) M_RainStreak     ：拉长柔边雨丝（Translucent + Unlit + TwoSided，ISM 使用；Color/Opacity 由 C++ 每帧写）
  3) M_RainCurtain    ：远景雨幕卡（滚动雨线贴图 + 边缘衰减 + DepthFade）
  4) M_RainSplash     ：地面溅水花（水环+冠状水花，PerInstanceCustomData[0]=年龄）
  5) M_DustVeil       ：P47 车辆沙尘“竖直尘幕”（自定义数据 [0]=Seed [1]=Age01 [2]=OpacityK；底浓顶淡的侵蚀式渐变 + 底暗顶亮）
  6) M_RainScreenDrops：镜头雨滴后处理（静止水珠 + 下滑水痕 + 折射/高光，Before Bloom 线性空间混合）
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/build_rain_materials.py -unattended -nosplash -AllowCommandletRendering
"""
import os

import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAIN_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Rain')


def log(m):
    unreal.log('[FR-RAINMAT] ' + str(m))


def import_tex(name, wrap=True):
    src = os.path.join(RAIN_DIR, name + '.png')
    if not os.path.exists(src):
        log('MISSING ' + src)
        return None
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/' + name)
    if not tex:
        log('IMPORT FAILED ' + name)
        return None
    try:
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        addr = unreal.TextureAddress.TA_WRAP if wrap else unreal.TextureAddress.TA_CLAMP
        tex.set_editor_property('address_x', addr)
        tex.set_editor_property('address_y', addr)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('tex prop %s: %s' % (name, ex))
    return tex


def new_mat(name):
    path = BASE + '/Materials/' + name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    return AT.create_asset(name, BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())


def finish(m, name, ism=False, recompile=True):
    if ism:
        for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
            try:
                m.set_editor_property(prop, True)
            except Exception as ex:
                log('usage %s %s: %s' % (name, prop, ex))
    try:
        MEL.recompile_material(m)
    except Exception as ex:
        log('recompile %s deferred: %s' % (name, str(ex)[:120]))
    EAL.save_loaded_asset(m)
    log('MAT %s built + saved' % name)


class MB:
    """小型节点搭建助手：只依赖 MaterialEditingLibrary，引脚用常见别名容错尝试。"""

    def __init__(self, m):
        self.m = m

    def e(self, cls, x, y):
        return MEL.create_material_expression(self.m, cls, x, y)

    def connect_any(self, src, out_names, dst, in_names, label=''):
        last = None
        if isinstance(out_names, str):
            out_names = [out_names]
        if isinstance(in_names, str):
            in_names = [in_names]
        for o in out_names:
            for i in in_names:
                try:
                    if MEL.connect_material_expressions(src, o, dst, i):
                        return True
                except Exception as ex:
                    last = ex
        log('connect FAILED %s (out=%s in=%s): %s' % (label, list(out_names), list(in_names), last))
        return False

    def scalar(self, name, default, x, y):
        e = self.e(unreal.MaterialExpressionScalarParameter, x, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', default)
        return e

    def vector(self, name, default, x, y):
        e = self.e(unreal.MaterialExpressionVectorParameter, x, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3] if len(default) > 3 else 1.0))
        return e

    def const(self, v, x, y):
        e = self.e(unreal.MaterialExpressionConstant, x, y)
        e.set_editor_property('r', v)
        return e

    def const2(self, a, b, x, y):
        e = self.e(unreal.MaterialExpressionConstant2Vector, x, y)
        e.set_editor_property('r', a)
        e.set_editor_property('g', b)
        return e

    def mul(self, a, ao, b, bo, x, y, label=''):
        e = self.e(unreal.MaterialExpressionMultiply, x, y)
        self.connect_any(a, ao, e, ['A'], label + '.A')
        self.connect_any(b, bo, e, ['B'], label + '.B')
        return e

    def add(self, a, ao, b, bo, x, y, label=''):
        e = self.e(unreal.MaterialExpressionAdd, x, y)
        self.connect_any(a, ao, e, ['A'], label + '.A')
        self.connect_any(b, bo, e, ['B'], label + '.B')
        return e

    def sub(self, a, ao, b, bo, x, y, label=''):
        e = self.e(unreal.MaterialExpressionSubtract, x, y)
        self.connect_any(a, ao, e, ['A'], label + '.A')
        self.connect_any(b, bo, e, ['B'], label + '.B')
        return e

    def sat(self, a, ao, x, y, label=''):
        e = self.e(unreal.MaterialExpressionSaturate, x, y)
        self.connect_any(a, ao, e, [''], label + '.sat')
        return e

    def one_minus(self, a, ao, x, y, label=''):
        e = self.e(unreal.MaterialExpressionOneMinus, x, y)
        self.connect_any(a, ao, e, [''], label + '.1m')
        return e

    def power(self, base, bo, exp, eo, x, y, label=''):
        e = self.e(unreal.MaterialExpressionPower, x, y)
        self.connect_any(base, bo, e, ['Base'], label + '.Base')
        self.connect_any(exp, eo, e, ['Exp'], label + '.Exp')
        return e

    def lerp(self, a, ao, b, bo, alpha, alo, x, y, label=''):
        e = self.e(unreal.MaterialExpressionLinearInterpolate, x, y)
        self.connect_any(a, ao, e, ['A'], label + '.A')
        self.connect_any(b, bo, e, ['B'], label + '.B')
        self.connect_any(alpha, alo, e, ['Alpha'], label + '.Alpha')
        return e

    def tex_param(self, pname, tex, x, y):
        e = self.e(unreal.MaterialExpressionTextureSampleParameter2D, x, y)
        e.set_editor_property('parameter_name', pname)
        try:
            e.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        except Exception as ex:
            log('sampler %s: %s' % (pname, ex))
        if tex:
            e.set_editor_property('texture', tex)
        return e

    def custom(self, desc, out_type, inputs, code, x, y):
        e = self.e(unreal.MaterialExpressionCustom, x, y)
        e.set_editor_property('description', desc)
        e.set_editor_property('output_type', out_type)
        ins = []
        for nm in inputs:
            ci = unreal.CustomInput()
            ci.set_editor_property('input_name', nm)
            ins.append(ci)
        e.set_editor_property('inputs', ins)
        e.set_editor_property('code', code)
        return e

    def mask(self, src, so, keep, x, y):
        e = self.e(unreal.MaterialExpressionComponentMask, x, y)
        e.set_editor_property('r', keep[0])
        e.set_editor_property('g', keep[1])
        e.set_editor_property('b', keep[2])
        e.set_editor_property('a', keep[3] if len(keep) > 3 else False)
        self.connect_any(src, so, e, [''], 'mask')
        return e

    def depth_fade(self, in_op, io, dist, x, y):
        try:
            e = self.e(unreal.MaterialExpressionDepthFade, x, y)
            try:
                e.set_editor_property('fade_distance_default', dist)
                e.set_editor_property('opacity_default', 1.0)
            except Exception as ex:
                log('depthfade props: %s' % ex)
            ok = self.connect_any(in_op, io, e, ['InOpacity', 'Opacity', ''], 'depthfade.In')
            if not ok:
                return in_op, io
            return e, ''
        except Exception as ex:
            log('depthfade unavailable: %s' % ex)
            return in_op, io


# =====================================================================================================
def build_streak(tex):
    m = new_mat('M_RainStreak')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    b = MB(m)
    ta = b.tex_param('Tex', tex, -900, -200)
    col = b.vector('Color', (0.78, 0.84, 0.94), -900, 80)
    op = b.scalar('Opacity', 1.0, -900, 240)
    em = b.mul(col, '', ta, 'R', -560, 0, 'em')
    op0 = b.mul(ta, 'A', op, '', -560, 200, 'op')
    df, dfo = b.depth_fade(op0, '', 90.0, -300, 200)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(df, dfo, unreal.MaterialProperty.MP_OPACITY)
    finish(m, 'M_RainStreak', ism=True)


def build_splash(tex):
    m = new_mat('M_RainSplash')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    b = MB(m)
    ta = b.tex_param('Tex', tex, -1000, -200)
    col = b.vector('Color', (0.80, 0.87, 0.95), -1000, 80)
    op = b.scalar('Opacity', 1.0, -1000, 240)
    cd = b.e(unreal.MaterialExpressionPerInstanceCustomData, -1000, 380)
    cd.set_editor_property('data_index', 0)
    cd.set_editor_property('const_default_value', 0.0)
    om = b.one_minus(cd, '', -760, 380, 'splash.age')
    fade = b.power(om, '', b.const(1.6, -760, 470), '', -560, 400, 'splash.fade')
    op0 = b.mul(ta, 'A', op, '', -560, 200, 'splash.op')
    op1 = b.mul(op0, '', fade, '', -320, 240, 'splash.op2')
    em = b.mul(col, '', ta, 'R', -560, 0, 'splash.em')
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(op1, '', unreal.MaterialProperty.MP_OPACITY)
    finish(m, 'M_RainSplash', ism=True)


def build_curtain(tex):
    m = new_mat('M_RainCurtain')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    b = MB(m)
    tc = b.e(unreal.MaterialExpressionTextureCoordinate, -1500, -420)
    tm = b.e(unreal.MaterialExpressionTime, -1500, -260)
    tile = b.vector('Tile', (1.8, 1.0, 0.0, 0.0), -1500, -140)
    uv = b.custom('CurtainUV', unreal.CustomMaterialOutputType.CMOT_FLOAT2, ['UV', 'T', 'Tile'], r"""
float2 tile = Tile.xy;
return UV * tile + float2(-0.035 * T, -0.62 * T);
""", -1180, -360)
    b.connect_any(tc, '', uv, ['UV'], 'tc->uv')
    b.connect_any(tm, '', uv, ['T'], 'tm->uv')
    b.connect_any(tile, '', uv, ['Tile'], 'tile->uv')
    ta = b.tex_param('Tex', tex, -900, -300)
    b.connect_any(uv, '', ta, ['UVs', 'UV'], 'uv->ta')
    mk = b.custom('CurtainMask', unreal.CustomMaterialOutputType.CMOT_FLOAT1, ['UV'], r"""
float ex = smoothstep(0.0, 0.14, UV.x) * smoothstep(0.0, 0.14, 1.0 - UV.x);
float ey = smoothstep(0.0, 0.20, UV.y) * smoothstep(0.0, 0.28, 1.0 - UV.y);
return ex * ey;
""", -900, -60)
    b.connect_any(tc, '', mk, ['UV'], 'tc->mk')
    col = b.vector('Color', (0.74, 0.80, 0.90), -640, 140)
    op = b.scalar('Opacity', 0.3, -640, 300)
    em = b.mul(col, '', ta, 'R', -360, 80, 'cur.em')
    op0 = b.mul(ta, 'A', mk, '', -360, -40, 'cur.op.mask')
    op1 = b.mul(op0, '', op, '', -160, -20, 'cur.op')
    df, dfo = b.depth_fade(op1, '', 500.0, 60, -20)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(df, dfo, unreal.MaterialProperty.MP_OPACITY)
    finish(m, 'M_RainCurtain', ism=True)


VEIL_COV = r"""
float h = saturate(UV.y);          // 0 = 底边（贴地） .. 1 = 顶边
float u = UV.x;
// 轮廓：底部最宽、向上收窄
float halfW = lerp(0.94, 0.30, pow(h, 0.85));
float du = abs(u - 0.5) * 2.0;
float side = saturate((halfW - du) / 0.32);
side = side * side * (3.0 - 2.0 * side);
// 垂直密度：底部 1.0 → 顶部 0；噪声阈值随高度升高 → 上缘被撕成絮丝
float n = N1 * 0.60 + N2 * 0.40;
float dens = pow(saturate(1.0 - h), 1.30);
float erode = n + dens * 0.80 - 0.38 * h - 0.30;
float body = saturate(erode * 2.4);
float a = side * body * (1.12 - h * 0.95);
a *= saturate(Age * 7.0) * saturate((1.0 - Age) * 3.4);
return saturate(a);
"""

VEIL_LIT = r"""
float h = saturate(UV.y);
float n = N1 * 0.58 + N2 * 0.42;
// 底部浓密背光暗赭，向上逐渐受光发亮（与竖直密度衰减配合成“底厚顶薄、底暗顶亮”）
return saturate(0.08 + h * 0.92 + (n - 0.5) * 0.70);
"""


def build_veil(tex_b, tex_c):
    m = new_mat('M_DustVeil')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    b = MB(m)
    tc = b.e(unreal.MaterialExpressionTextureCoordinate, -1900, -600)
    tm = b.e(unreal.MaterialExpressionTime, -1900, -460)
    cd0 = b.e(unreal.MaterialExpressionPerInstanceCustomData, -1900, -340)
    cd0.set_editor_property('data_index', 0)
    cd0.set_editor_property('const_default_value', 0.0)
    cd1 = b.e(unreal.MaterialExpressionPerInstanceCustomData, -1900, 420)
    cd1.set_editor_property('data_index', 1)
    cd1.set_editor_property('const_default_value', 0.5)
    cd2 = b.e(unreal.MaterialExpressionPerInstanceCustomData, -1900, 560)
    cd2.set_editor_property('data_index', 2)
    cd2.set_editor_property('const_default_value', 1.0)

    uv1 = b.custom('VeilUV1', unreal.CustomMaterialOutputType.CMOT_FLOAT2, ['UV', 'T', 'Seed'], r"""
return UV * float2(1.55, 1.05) + float2(Seed * 3.71, -T * 0.16 + Seed * 1.37);
""", -1480, -560)
    b.connect_any(tc, '', uv1, ['UV'], 'tc->uv1')
    b.connect_any(tm, '', uv1, ['T'], 'tm->uv1')
    b.connect_any(cd0, '', uv1, ['Seed'], 'cd0->uv1')
    uv2 = b.custom('VeilUV2', unreal.CustomMaterialOutputType.CMOT_FLOAT2, ['UV', 'T', 'Seed'], r"""
return UV * float2(2.65, 1.85) + float2(-T * 0.09 + Seed * 5.13, -T * 0.24 + Seed * 2.71);
""", -1480, -300)
    b.connect_any(tc, '', uv2, ['UV'], 'tc->uv2')
    b.connect_any(tm, '', uv2, ['T'], 'tm->uv2')
    b.connect_any(cd0, '', uv2, ['Seed'], 'cd0->uv2')

    tb = b.tex_param('TexB', tex_b, -1120, -560)
    tc2 = b.tex_param('TexC', tex_c, -1120, -300)
    b.connect_any(uv1, '', tb, ['UVs', 'UV'], 'uv1->tb')
    b.connect_any(uv2, '', tc2, ['UVs', 'UV'], 'uv2->tc')

    cov = b.custom('VeilCoverage', unreal.CustomMaterialOutputType.CMOT_FLOAT1, ['UV', 'N1', 'N2', 'Age'], VEIL_COV, -700, -360)
    b.connect_any(tc, '', cov, ['UV'], 'tc->cov')
    b.connect_any(tb, 'R', cov, ['N1'], 'tb->cov')
    b.connect_any(tc2, 'R', cov, ['N2'], 'tc2->cov')
    b.connect_any(cd1, '', cov, ['Age'], 'cd1->cov')

    lit = b.custom('VeilLit', unreal.CustomMaterialOutputType.CMOT_FLOAT1, ['UV', 'N1', 'N2'], VEIL_LIT, -700, -80)
    b.connect_any(tc, '', lit, ['UV'], 'tc->lit')
    b.connect_any(tb, 'R', lit, ['N1'], 'tb->lit')
    b.connect_any(tc2, 'R', lit, ['N2'], 'tc2->lit')

    bcol = b.vector('BaseColor', (0.90, 0.84, 0.78), -700, 160)
    suncol = b.vector('SunColor', (0.94, 0.56, 0.25), -700, 320)
    shdcol = b.vector('ShadeColor', (0.040, 0.016, 0.005), -700, 480)
    op = b.scalar('Opacity', 1.0, -700, 660)
    tone = b.lerp(shdcol, '', suncol, '', lit, '', -360, 280, 'veil.tone')
    em = b.mul(bcol, '', tone, '', -80, 200, 'veil.em')
    op0 = b.mul(cov, '', op, '', -360, -220, 'veil.op')
    op1 = b.mul(op0, '', cd2, '', -120, -220, 'veil.op2')
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(op1, '', unreal.MaterialProperty.MP_OPACITY)
    finish(m, 'M_DustVeil', ism=True)


SCREEN_FIELD = r"""
float2 uv = float2(UV.x * Aspect, UV.y);
float4 res = float4(0.0, 0.0, 0.0, 0.0);

// ---- P66 车辆动力学（C++ 每帧写入）：dyn = 屏幕空间雨滴受力方向（+X 向右、+Y 向下）；spd = 车速/气流 0..1；shk = 颠簸/落地冲击 0..1 ----
float2 dyn = float2(DynX, DynY);
float dmag = saturate(length(dyn));
float2 ddir = (dmag > 0.001) ? dyn / max(length(dyn), 0.001) : float2(0.0, 1.0);
float2 dperp = float2(-ddir.y, ddir.x);
float spd = saturate(SpeedK);
float shk = saturate(Shake);
// 颠簸抖动（落地/起跳时整片雨珠轻微抖动）+ 受力偏移（气流把水珠整体推动）
float2 jit = float2(sin(T * 57.0), cos(T * 63.0)) * (0.0018 * shk) + dyn * (0.0045 * dmag);

// ---- 1) 附着在镜头上的水珠（三层尺度：大珠 / 中珠 / 细密雾珠）；受力时沿受力方向拉长并在反向拖出水痕 ----
for (int L = 0; L < 3; L++)
{
    float sc = (L == 0) ? 14.0 : ((L == 1) ? 26.0 : 46.0);
    float2 g = uv * sc + jit * sc;
    float2 cell = floor(g);
    float2 f = frac(g) - 0.5;
    float2 key = cell + float2(L * 31.7, L * 7.3);
    float2 rnd = float2(frac(sin(dot(key, float2(127.1, 311.7))) * 43758.5453),
                        frac(sin(dot(key + 17.37, float2(127.1, 311.7))) * 43758.5453));
    float2 rnd2 = float2(frac(sin(dot(key + 41.3, float2(269.5, 183.3))) * 43758.5453),
                         frac(sin(dot(key + 71.9, float2(269.5, 183.3))) * 43758.5453));
    // P47b：水珠数量/尺寸/高光大幅收敛（原 61% 格有珠 + 半径 0.15..0.36 格 + 高光 0.85 → 满屏白球）；P66 加第三层细雾珠
    float dens = (L == 2) ? (0.86 - 0.20 * Amount) : (0.78 - 0.26 * Amount);
    float exists = step(dens, rnd.x);
    float rad = lerp(0.10, 0.24, rnd.y) * ((L == 0) ? 1.0 : ((L == 1) ? 0.66 : 0.40));
    float2 cen = (rnd2 - 0.5) * 0.36;
    cen.y += sin(T * (0.35 + rnd.x) + rnd.y * 6.28) * 0.045;
    cen.x += sin(T * 0.21 + rnd2.y * 6.28) * 0.02;
    float2 d = f - cen;
    float dist = length(d);
    // 运动变形：沿受力方向 ddir 拉长（stretch），垂直方向略收窄 → 被气流拖住的水珠
    float along = dot(d, ddir);
    float across = dot(d, dperp);
    float stretch = 1.0 + 2.4 * dmag * (0.55 + 0.45 * rnd2.x);
    float de = length(float2(across * (1.0 + 0.35 * dmag), along / stretch));
    float m = smoothstep(rad, rad * 0.50, de) * exists;
    // 拖尾：水珠被推走时在反方向（-ddir）拖出渐细的湿痕
    float tailLen = rad * (0.4 + 6.0 * dmag * (0.6 + 0.4 * rnd2.y));
    float tAlong = -along;
    float tq = saturate((tAlong - rad * 0.25) / max(tailLen, 0.001));
    float tmask = (tAlong > rad * 0.25) ? (1.0 - tq) : 0.0;
    float tw = lerp(rad * 0.72, rad * 0.16, tq);
    float tail = smoothstep(tw, 0.0, abs(across)) * tmask * tmask * exists;
    // 透镜折射：水珠内部把场景反向放大；拖尾沿受力方向略拉动
    res.xy += -d * m * 0.055 - ddir * (tail * 0.028);
    res.z = max(res.z, max(m, tail * 0.32));
    // 左上角高光 + 下缘暗边
    float2 hp = d / max(rad, 0.001) - float2(-0.30, 0.36);
    res.w += exp(-dot(hp, hp) * 8.0) * m * 0.30 + tail * 0.06;
    float rim = smoothstep(rad, rad * 0.86, dist) * smoothstep(rad * 0.62, rad * 0.86, dist);
    res.z = max(res.z, rim * exists * 0.16);
}

// ---- 2) 沿镜头下滑的雨滴 + 下滑拖尾（响应加速/刹车：下滑相位与拖尾长度；响应转弯：整列横移、拖尾向弯内侧偏） ----
for (int R = 0; R < 2; R++)
{
    float cols = (R == 0) ? 4.0 : 7.0;
    float colF = UV.x * Aspect * cols + dyn.x * 0.55 * (0.4 + R * 0.6);
    float col = floor(colF);
    float lx = frac(colF) - 0.5;
    float2 crnd = float2(frac(sin(dot(float2(col, 3.7 + R * 19.1), float2(127.1, 311.7))) * 43758.5453),
                         frac(sin(dot(float2(col, 9.1 + R * 7.3), float2(269.5, 183.3))) * 43758.5453));
    if (crnd.x > 0.56 + 0.22 * Amount)
    {
        float speed = 0.10 + 0.20 * crnd.y;
        // 加速(+Y) → 雨滴被向后拖、下滑相位提前；刹车(-Y) → 雨滴上浮、相位回退
        float headY = 1.18 - frac(T * speed + crnd.x * 7.7 - dyn.y * 0.55 * (0.5 + 0.5 * crnd.y)) * 1.45;
        float wob = sin(headY * 11.0 + crnd.x * 6.28) * 0.13 + sin(headY * 23.0 + crnd.y * 6.28) * 0.04;
        float dx = lx - wob - dyn.x * 0.20 * (0.55 + 0.45 * crnd.y);
        float dy = UV.y - headY;                     // >0：水滴上方 = 拖尾
        float rhead = 0.11 + 0.04 * crnd.y;
        // 头部随受力略变形（沿下滑方向拉长）
        float mh = smoothstep(rhead, rhead * 0.5, length(float2(dx, dy / (2.0 + 1.6 * saturate(dyn.y)))));
        float trailLen = (0.22 + 0.32 * crnd.y) * (1.0 + 1.1 * dmag + 0.35 * spd);
        float tmask = (dy > 0.0) ? saturate(1.0 - dy / trailLen) : 0.0;
        float wT = lerp(0.080, 0.020, saturate(dy / max(trailLen, 0.001)));
        // 拖尾随受力/车速弯曲（加速时被气流向后压低，转弯时向一侧甩开）
        float dxT = dx - dyn.x * 0.22 * saturate(dy / max(trailLen, 0.001)) + dyn.y * 0.05 * sin(dy * 40.0);
        float trail = smoothstep(wT, 0.0, abs(dxT)) * tmask;
        trail *= 0.55 + 0.45 * sin(dy * 88.0 + crnd.x * 20.0);
        trail = max(trail, 0.0);
        res.xy += float2(-dx * 2.2, -dy * 2.6) * (mh * 0.050 + trail * 0.026);
        res.z = max(res.z, max(mh, trail * 0.5));
        res.w += exp(-(dx * dx * 85.0 + (dy - rhead * 0.55) * (dy - rhead * 0.55) * 800.0)) * mh * 0.28;
    }
}
res.xy *= Amount;
res.z = saturate(res.z) * Amount;
res.w = res.w * Amount;
return res;
"""

SCREEN_MIX = r"""
float a = saturate(Mask);
float3 c = lerp(Scene, Refr, a);
c += float3(0.86, 0.92, 1.0) * High * 0.22;
return c;
"""


def build_screen_drops():
    m = new_mat('M_RainScreenDrops')
    m.set_editor_property('material_domain', unreal.MaterialDomain.MD_POST_PROCESS)
    m.set_editor_property('blendable_location', unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_BLOOM)
    b = MB(m)
    sp = b.e(unreal.MaterialExpressionScreenPosition, -1700, -520)
    try:
        sp.set_editor_property('b_absolute', False)
    except Exception as ex:
        log('screenpos props: %s' % ex)
    tm = b.e(unreal.MaterialExpressionTime, -1700, -360)
    amt = b.scalar('Amount', 0.0, -1700, -240)
    asp = b.scalar('Aspect', 1.7778, -1700, -120)
    # P66：车辆动力学驱动（AFuelWorld::UpdateRainFX 每帧写入）
    dnx = b.scalar('DynX', 0.0, -1700, 0)
    dny = b.scalar('DynY', 0.0, -1700, 110)
    spk = b.scalar('SpeedK', 0.0, -1700, 220)
    shk = b.scalar('Shake', 0.0, -1700, 330)

    fld = b.custom('RainDropField', unreal.CustomMaterialOutputType.CMOT_FLOAT4, ['UV', 'Aspect', 'T', 'Amount', 'DynX', 'DynY', 'SpeedK', 'Shake'], SCREEN_FIELD, -1250, -380)
    b.connect_any(sp, ['ViewportUV', ''], fld, ['UV'], 'sp->fld')
    b.connect_any(asp, '', fld, ['Aspect'], 'asp->fld')
    b.connect_any(tm, '', fld, ['T'], 'tm->fld')
    b.connect_any(amt, '', fld, ['Amount'], 'amt->fld')
    b.connect_any(dnx, '', fld, ['DynX'], 'dnx->fld')
    b.connect_any(dny, '', fld, ['DynY'], 'dny->fld')
    b.connect_any(spk, '', fld, ['SpeedK'], 'spk->fld')
    b.connect_any(shk, '', fld, ['Shake'], 'shk->fld')

    off = b.mask(fld, '', (True, True, False, False), -900, -520)
    b.mask_connected = True
    msk = b.mask(fld, '', (False, False, True, False), -900, -380)
    hi = b.mask(fld, '', (False, False, False, True), -900, -260)
    # 基础画面（原 UV）
    sc0 = b.e(unreal.MaterialExpressionSceneTexture, -700, -640)
    sc0.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    sc0.set_editor_property('filtered', True)
    b.connect_any(sp, ['ViewportUV', ''], sc0, ['UVs', 'UV'], 'sp->sc0')
    # 折射画面（UV + offset）
    ad = b.add(sp, ['ViewportUV', ''], off, '', -900, -680, 'uv+off')
    sc1 = b.e(unreal.MaterialExpressionSceneTexture, -700, -420)
    sc1.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    sc1.set_editor_property('filtered', True)
    b.connect_any(ad, '', sc1, ['UVs', 'UV'], 'ad->sc1')

    mix = b.custom('RainDropsMix', unreal.CustomMaterialOutputType.CMOT_FLOAT3, ['Scene', 'Refr', 'Mask', 'High'], SCREEN_MIX, -360, -420)
    b.connect_any(sc0, ['Color', ''], mix, ['Scene'], 'sc0->mix')
    b.connect_any(sc1, ['Color', ''], mix, ['Refr'], 'sc1->mix')
    b.connect_any(msk, '', mix, ['Mask'], 'msk->mix')
    b.connect_any(hi, '', mix, ['High'], 'hi->mix')
    MEL.connect_material_property(mix, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(m, 'M_RainScreenDrops')


def main():
    ts = import_tex('T_RainStreak', wrap=False)
    tc = import_tex('T_RainCurtain', wrap=True)
    tsp = import_tex('T_RainSplash', wrap=False)
    tb = EAL.load_asset(BASE + '/Textures/T_PuffNoiseB')
    tcc = EAL.load_asset(BASE + '/Textures/T_PuffNoiseC')
    log('tex loaded: streak=%s curtain=%s splash=%s B=%s C=%s' % (bool(ts), bool(tc), bool(tsp), bool(tb), bool(tcc)))
    build_streak(ts)
    build_splash(tsp)
    build_curtain(tc)
    build_veil(tb, tcc)
    build_screen_drops()
    log('ALL RAIN MATERIALS DONE')


try:
    main()
except Exception as ex:  # noqa
    import traceback
    log('BUILD FAILED: %s' % ex)
    log(traceback.format_exc())