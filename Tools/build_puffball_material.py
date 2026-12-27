"""Build M_SoftPuffBall (P34): unlit translucent pseudo-volumetric billowing sand-dust puff.

P34 rework (user: 车辆轮胎甩尘，做成图中效果，持续迭代):
  The reference is a huge warm-golden backlit dust cloud rolling up behind the tyre: bright cream-gold lit
  tops/edges, deep umber shadowed core/bottom, torn fluffy edges and lumps.  The old material blended 4 noises
  purely on the sphere UV (coverage mean ~0.24, flat unlit constant colour) so the plume read as faint
  same-coloured blobs.  Now:
    * silhouette mask A (T_PuffNoiseA) stays on the sphere UV (soft radial-billow envelope, 0 at the border);
    * lumps B / wisps C / grain D are sampled in WORLD SPACE (two planar projections: XY, XZ) so every puff
      shows a different cauliflower structure and the pattern slides through the sphere as the puff moves
      -> rolling turbulence for free;
    * coverage  = saturate(core * (0.50 + 0.85*B) * (0.78 + 0.34*C) * 1.35 + (D - 0.5)*0.12 - 0.06)
    * fake volume lighting (works for an unlit material):
        wrap   = saturate(dot(N, LightDir) * 0.5 + 0.5)            (LightDir = unit vector toward the sun)
        break  = (B - 0.5)*0.42 + (C - 0.5)*0.26                    (lumpy self-shadow break-up)
        lit    = smoothstep(0, 1, saturate(wrap + break))
        Tone   = lerp(ShadeColor, SunColor, lit)                    (deep umber -> warm gold)
        glow   = pow(1 - saturate(dot(N, V)), 2.4) * (0.22 + 0.90*saturate(dot(V, LightDir))) * BackGlow
        Emissive = BaseColor * Tone + BaseColor * SunColor * glow    (back-lit silver lining on thin rims)
    * Opacity = coverage * Opacity * saturate(dot(N, V)) ^ RimPower  (soft feathered silhouette)
  parameter names: Tex (=A), TexB, TexC, TexD, BaseColor, Opacity, RimPower,
                   LightDir, SunColor, ShadeColor, BackGlow, WorldNoiseScale.
  Old MIDs that only set Tex/TexB/TexC/TexD/BaseColor/Opacity keep working (new params have warm defaults).

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=<abs path>/Tools/build_puffball_material.py -unattended -nosplash
Idempotent: replaces /Game/FuelRace/Materials/M_SoftPuffBall and re-imports the 4 noise textures.
"""
import os

import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
NOISE_TEX = ('T_PuffNoiseA', 'T_PuffNoiseB', 'T_PuffNoiseC', 'T_PuffNoiseD')
SANDSTORM_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm')


def log(m):
    unreal.log('[FR-PUFFBALL] ' + str(m))


def import_noise_tex(name, srgb=False):
    src = os.path.join(SANDSTORM_DIR, name + '.png')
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
        tex.set_editor_property('srgb', srgb)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        tex.set_editor_property('address_x', unreal.TextureAddress.TA_WRAP)
        tex.set_editor_property('address_y', unreal.TextureAddress.TA_WRAP)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('tex prop %s: %s' % (name, ex))
    return tex


# ------------------------------------------------------------------ node helpers
def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], 1.0))
    return e


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def binop(mat, cls, a, apin, b, bpin, x, y):
    e = expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, apin, e, 'A')
    MEL.connect_material_expressions(b, bpin, e, 'B')
    return e


def add(mat, a, apin, b, bpin, x, y):
    return binop(mat, unreal.MaterialExpressionAdd, a, apin, b, bpin, x, y)


def mul(mat, a, apin, b, bpin, x, y):
    return binop(mat, unreal.MaterialExpressionMultiply, a, apin, b, bpin, x, y)


def sub(mat, a, apin, b, bpin, x, y):
    return binop(mat, unreal.MaterialExpressionSubtract, a, apin, b, bpin, x, y)


def sat(mat, src, spin, x, y):
    e = expr(mat, unreal.MaterialExpressionSaturate, x, y)
    MEL.connect_material_expressions(src, spin, e, '')
    return e


def lerp(mat, a, apin, b, bpin, alpha, ap, x, y):
    e = expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    MEL.connect_material_expressions(a, apin, e, 'A')
    MEL.connect_material_expressions(b, bpin, e, 'B')
    try:
        MEL.connect_material_expressions(alpha, ap, e, 'Alpha')
    except Exception as ex:
        log('lerp alpha: %s' % ex)
    return e


def tex_sample(mat, pname, tex, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    try:
        e.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    except Exception as ex:
        log('sampler %s: %s' % (pname, ex))
    if tex:
        e.set_editor_property('texture', tex)
    return e


def mask2(mat, src, keep, x, y):
    """ComponentMask: keep is a 3-tuple of bools (r, g, b) -> outputs the kept channels packed in order."""
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', keep[0])
    e.set_editor_property('g', keep[1])
    e.set_editor_property('b', keep[2])
    e.set_editor_property('a', False)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def build():
    texs = {n: import_noise_tex(n) for n in NOISE_TEX}
    path = BASE + '/Materials/M_SoftPuffBall'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_SoftPuffBall', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)

    # ---------------------------------------------------------------- texture samples
    # A = billowing silhouette on the sphere UV (zero at sprite border)
    tc = expr(m, unreal.MaterialExpressionTextureCoordinate, -2300, -520)
    ta = tex_sample(m, 'Tex', texs['T_PuffNoiseA'], -2050, -620)
    # ── P38：Tex（T_PuffNoiseA）改为 Blender Cycles 体积渲染的 4×4 尘团图集（16 种形态，2048²）──
    #    每实例 CustomData[3] = 格号(0..15) → col = frac(cell*0.25)，row = floor(cell*0.25)*0.25；
    #    UV = tc*0.25 + (col,row)。类不存在时退回整图 UV（兼容旧贴图）。
    try:
        FracCls = getattr(unreal, 'MaterialExpressionFrac', None) or getattr(unreal, 'MaterialExpressionFractional', None)
        cd3 = expr(m, unreal.MaterialExpressionPerInstanceCustomData, -2900, -900)
        cd3.set_editor_property('data_index', 3)
        cd3.set_editor_property('const_default_value', 0.0)
        cell_xy = mul(m, tc, '', const(m, 0.25, -2700, -480), '', -2560, -520)
        cell_q = mul(m, cd3, '', const(m, 0.25, -2700, -760), '', -2560, -760)
        cell_col = expr(m, FracCls, -2400, -860)
        MEL.connect_material_expressions(cell_q, '', cell_col, '')
        cell_fl = expr(m, unreal.MaterialExpressionFloor, -2400, -760)
        MEL.connect_material_expressions(cell_q, '', cell_fl, '')
        cell_row = mul(m, cell_fl, '', const(m, 0.25, -2240, -820), '', -2080, -780)
        cell_off = expr(m, unreal.MaterialExpressionAppendVector, -1900, -800)
        MEL.connect_material_expressions(cell_col, '', cell_off, 'A')
        MEL.connect_material_expressions(cell_row, '', cell_off, 'B')
        uv_ta = add(m, cell_xy, '', cell_off, '', -1740, -640)
        MEL.connect_material_expressions(uv_ta, '', ta, 'UVs')
        log('P38 atlas UV ok')
    except Exception as ex:
        log('P38 atlas UV unavailable: %s' % ex)
        MEL.connect_material_expressions(tc, '', ta, 'UVs')

    # B / C / D = world-space tiled noise on two planar projections (XY for B/D, XZ for C)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, -2700, 60)
    mxy = mask2(m, wp, (True, True, False), -2500, -20)
    mxz = mask2(m, wp, (True, False, True), -2500, 180)
    sb = scalar_param(m, 'WorldNoiseScale', 0.0030, -2500, 340)
    sc = scalar_param(m, 'WorldNoiseScaleC', 0.0022, -2500, 460)
    uvB = mul(m, mxy, '', sb, '', -2300, 0)
    uvC = mul(m, mxz, '', sc, '', -2300, 200)
    sd = mul(m, sb, '', const(m, 0.45, -2500, 560), '', -2420, 540)
    uvD = mul(m, mxy, '', sd, '', -2300, 400)
    tb = tex_sample(m, 'TexB', texs['T_PuffNoiseB'], -2050, -220)
    tcn = tex_sample(m, 'TexC', texs['T_PuffNoiseC'], -2050, 80)
    td = tex_sample(m, 'TexD', texs['T_PuffNoiseD'], -2050, 380)
    MEL.connect_material_expressions(uvB, '', tb, 'UVs')
    MEL.connect_material_expressions(uvC, '', tcn, 'UVs')
    MEL.connect_material_expressions(uvD, '', td, 'UVs')

    # ---------------------------------------------------------------- coverage (P34m/P34o)
    # P34m：T_PuffNoiseA 为 512 RGBA “真实烟团 sprite”——A 通道自带絮状花椰菜轮廓，RGB 是内部花椰菜明暗细节。
    # P34o：实拍发现世界空间平面噪声（B/C 平面投影）投射到球面上会产生“同心圆/月牙”裁切，
    #   每个烟团被切出 C 形缺口读成“卷壳/贝壳”。这里覆盖率不再用 B/C 做形状侵蚀：
    #   core = ta.A（sprite 自带的絮状轮廓）；只用细颗粒 D 做轻微的厚薄/透明度起伏。
    core = sat(m, ta, 'A', -1420, -640)
    cov0 = core
    #   细碎薄厚变化 ×(0.82 + 0.36*D)（D 均值 0.51 → 系数均值≈1.0）
    det = add(m, mul(m, td, 'R', const(m, 0.36, -860, -140), '', -720, -140), '',
              const(m, 0.82, -720, -40), '', -580, -140)
    cov = sat(m, mul(m, cov0, '', det, '', -300, -260), '', -160, -260)

    # ---------------------------------------------------------------- fake volume lighting
    nrm = expr(m, unreal.MaterialExpressionVertexNormalWS, -1900, 760)
    # flip normal on back faces (two-sided material): N * TwoSidedSign
    try:
        sign = expr(m, unreal.MaterialExpressionTwoSidedSign, -1900, 900)
        nws = mul(m, nrm, '', sign, '', -1700, 800)
    except Exception as ex:
        log('TwoSidedSign unavailable: %s' % ex)
        nws = nrm
    ldir = vec_param(m, 'LightDir', (0.35, 0.25, 0.90), -1900, 1040)
    ndl = expr(m, unreal.MaterialExpressionDotProduct, -1540, 820)
    MEL.connect_material_expressions(nws, '', ndl, 'A')
    MEL.connect_material_expressions(ldir, '', ndl, 'B')
    wrap0 = sat(m, add(m, mul(m, ndl, '', const(m, 0.5, -1400, 900), '', -1260, 860), '',
                       const(m, 0.5, -1340, 960), '', -1120, 860), '', -980, 860)
    # P34e：明暗拉开——项光只给到 0.58 权重（球面法线均匀分布时约 2/3 面积落在暗部），
    #       再用 B/C 的大块噪声（±0.3）撕出团块状的受光峰与深褐沟壑（参考图：亮部奶金、暗部深赭）
    # wr = wrap0 * 0.62 ; brk = (B - 0.50)*0.62 + (C - 0.48)*0.34 + (D - 0.50)*0.30 ; nl = saturate(wr + brk)
    # P34g：噪声明暗幅度收敛到 ±0.2（σ≈0.21）——p34f 的 ±0.4 会在球中央打出像“弹坑”的孤立黑斑；
    #       现在只保留受光面梯度上的轻度斑驳，深暗部交给背光面（wrap）
    # P34m：明暗 = 球面项光 + 云内高度梯度 + sprite 内部花椰菜细节（ta.R：隆起亮、沟壑暗，0.85 权重）
    #   + 轻世界噪声明暗斑驳（brk 幅度收敛到 B*0.28 + C*0.16 + D*0.20，避免盖过 sprite 细节）
    wz = mask2(m, wp, (False, False, True), -2300, 1480)
    hbase = scalar_param(m, 'CloudBaseZ', 0.0, -2420, 1620)
    hinv = scalar_param(m, 'CloudInvTop', 0.004167, -2420, 1740)
    hz = mul(m, sub(m, wz, '', hbase, '', -2120, 1520), '', hinv, '', -1980, 1520)
    hh = sat(m, hz, '', -1840, 1520)
    # P34q：改为“相机朝向广告牌（Plane 网格）”，法线恒指向相机 → 不再用球面项光；改用：
    #   nl = saturate( h*1.15 - 0.36 + (A.r-0.62)*1.15 + (D-0.5)*0.12 )
    #   其中 A.r 已烘焙“顶部亮 1.12 → 底部暗 0.70”的受光衰减 + 花椰菜隆起/沟壑细节（1.15 权重），
    #   h 为整团云在世界高度上的梯度 → 整片云从底到顶统一受光，重叠的烟团融成一片云墙
    # P35c：p35d 整体过亮发白（奶白轻飘）→ 斜率 0.85→0.95、基线 −0.05→−0.18 收回对比：
    #   Z≈0.2..0.6m 底层尘墙 → nl≈0..0.15（深赭暗核+细节起伏）；Z≈0.6..2.2m 中层翻卷 → nl 0.15..0.85（暗褐→暖金褐）；
    #   Z≈1.8m+ 顶层絮团 → nl 0.65..0.95（暖金云顶，不是过曝奶白）
    hterm = mul(m, hh, '', const(m, 0.95, -980, 1280), '', -840, 1260)
    brD = mul(m, sub(m, td, 'R', const(m, 0.50, -1850, 1400), '', -1700, 1400), '',
              const(m, 0.12, -1700, 1480), '', -1560, 1400)
    brk = brD
    # sprite 细节项：sd = (A.r - 0.62) * 0.62（P34u：1.00→0.62，单团内部对比过强会读成一颗颗“爆米花球”，降低后彼此融成整片云墙）
    # P38：ta.R 现为 Cycles 体积渲染的真实受光亮度（顶光/自阴影脊线，均值≈0.55）→ 权重 0.95、中心 0.54
    sdet = mul(m, sub(m, ta, 'R', const(m, 0.54, -1850, 1560), '', -1700, 1560), '',
               const(m, 0.60, -1700, 1640), '', -1560, 1560)
    nlbase = sub(m, hterm, '', const(m, 0.08, -700, 1300), '', -560, 1180)
    nlb2 = add(m, nlbase, '', brk, '', -420, 1040)
    nlb3 = add(m, nlb2, '', sdet, '', -300, 1040)
    # P35 per-instance lit bias（CustomData[0]，默认 0.5 = 无偏移）：同一张材质按实例分层明暗——
    #   底层尘墙写 <0.5（更暗的深赭核心）、顶层受光絮团写 >0.5（更亮的奶金云顶）→ 云体立体层次
    #   bias = (CD0 - 0.5) * 0.90，加在 saturate 之前
    try:
        cd0 = expr(m, unreal.MaterialExpressionPerInstanceCustomData, -560, 900)
        cd0.set_editor_property('data_index', 0)
        cd0.set_editor_property('const_default_value', 0.5)
        bias = mul(m, sub(m, cd0, '', const(m, 0.5, -430, 880), '', -310, 880), '',
                   const(m, 0.90, -330, 780), '', -200, 880)
        nlb4 = add(m, nlb3, '', bias, '', -80, 1000)
    except Exception as ex:
        log('PerInstanceCustomData[0] unavailable: %s' % ex)
        nlb4 = nlb3
    nl = sat(m, nlb4, '', 40, 1040)
    # smoothstep(nl) = nl*nl*(3 - 2*nl)，再 ^1.22 把中间调压暗 → 只有云顶/受光面真正亮，暗部面积更大（参考图 2/3 是暗部）
    lit0 = mul(m, nl, '', nl, '', -140, 1040)
    lit1 = sub(m, const(m, 3.0, -280, 1180), '', mul(m, nl, '', const(m, 2.0, -280, 1260), '', -140, 1200), '', 0, 1140)
    lit = sat(m, mul(m, lit0, '', lit1, '', 140, 1080), '', 280, 1080)
    litp = expr(m, unreal.MaterialExpressionPower, 420, 1080)
    MEL.connect_material_expressions(lit, '', litp, 'Base')
    MEL.connect_material_expressions(const(m, 1.22, 360, 1200), '', litp, 'Exp')

    bcol = vec_param(m, 'BaseColor', (0.90, 0.84, 0.78), 140, 620)
    # P34e 默认色按参考图实测标定（sRGB 亮部 0.87/0.67/0.46 -> 线性 0.73/0.41/0.18；暗部 0.27/0.16/0.07 -> 0.058/0.022/0.006）
    suncol = vec_param(m, 'SunColor', (0.94, 0.56, 0.25), 140, 480)
    shdcol = vec_param(m, 'ShadeColor', (0.040, 0.016, 0.005), 140, 360)
    tone = lerp(m, shdcol, '', suncol, '', litp, '', 360, 700)
    e1 = mul(m, bcol, '', tone, '', 540, 640)

    # P37 逆光透光絮边（重写）：相机朝向广告牌是 Plane，顶点法线恒指向相机 → N·V≡1 → 旧 pow(1−N·V, 4) 恒等于 0
    #   （BackGlow 项此前对所有尘团都是死代码）。现在改用 sprite 的轮廓通道 core=ta.A 定义“薄边”：
    #     edge = saturate(4·core·(1−core))   —— core≈0.5 的絮状边缘最亮，实心团心为 0；
    #     torn = (0.45 + 1.0·D)              —— 用细颗粒噪声把亮边撕成细碎絮丝（不做成规则的圆环）；
    #     window = 0.18 + 0.82·saturate(V·L) —— 相机迎着太阳看（V·L→1，逆光）时边缘透光最强，顺光时只留一点边光；
    #     glow = edge · torn · window · BackGlow · RimK（RimK = CustomData[2]，按层给：底层 0.35 / 中层 0.80 / 顶层 1.25）
    #   Emissive = BaseColor·Tone + BaseColor·SunColor·glow（逆光絮边用纯受光色，不被高度梯度压暗）
    camv = expr(m, unreal.MaterialExpressionCameraVectorWS, -1900, 1480)
    # nv = saturate(N·V)：广告牌 Plane 恒为 1（opacity 的 RimPower 羽化因子保持原行为，不改变不透明度曲线）
    ndv = expr(m, unreal.MaterialExpressionDotProduct, -1540, 1440)
    MEL.connect_material_expressions(nws, '', ndv, 'A')
    MEL.connect_material_expressions(camv, '', ndv, 'B')
    nv = sat(m, ndv, '', -1400, 1440)
    vdl = expr(m, unreal.MaterialExpressionDotProduct, -1540, 1720)
    MEL.connect_material_expressions(camv, '', vdl, 'A')
    MEL.connect_material_expressions(ldir, '', vdl, 'B')
    back = sat(m, vdl, '', -1400, 1720)
    window = add(m, mul(m, back, '', const(m, 0.82, -1400, 1940), '', -1260, 1780), '', const(m, 0.18, -1260, 1860), '', -1100, 1780)
    # P37c 高光絮边改用 sprite 烘焙的“隆起脊线”通道 ta.R（不再用 alpha 边缘/DDX）：
    #   p37（4·core·(1−core)）与 p37b（DDX/DDY）都会把 sprite 内部所有小絮团的边界点亮 → 实拍成“豹纹/蜂窝蕾丝”；
    #   真正像参考图的那种“絮团脊线受光/逆光金边”应该跟着已烘焙的顶光细节走：
    #     ridge = saturate((ta.R − 0.62) · 2.4)  → 只点亮 sprite 内部的高隆起（约 15% 面积）
    #     torn  = (0.55 + 0.9·D)                   → 再用细颗粒打碎，避免整条脊线一样亮
    #     window= 0.25 + 0.75·saturate(V·L)        → 迎着太阳看（逆光）时最亮
    ridge = sat(m, mul(m, sub(m, ta, 'R', const(m, 0.72, -1700, 1240), '', -1540, 1240), '',
                         const(m, 2.8, -1540, 1340), '', -1400, 1240), '', -1260, 1240)
    torn = add(m, mul(m, td, 'R', const(m, 0.9, -860, 1470), '', -700, 1420), '', const(m, 0.55, -700, 1520), '', -560, 1420)
    ridge2 = mul(m, ridge, '', torn, '', -1120, 1280)
    edge2 = ridge2
    backg = scalar_param(m, 'BackGlow', 0.30, -420, 1560)
    glow = mul(m, mul(m, edge2, '', window, '', -280, 1360), '', backg, '', -140, 1360)
    try:
        cd2 = expr(m, unreal.MaterialExpressionPerInstanceCustomData, -280, 1480)
        cd2.set_editor_property('data_index', 2)
        cd2.set_editor_property('const_default_value', 1.0)
        glow2 = mul(m, glow, '', cd2, '', -20, 1380)
    except Exception as ex:
        log('PerInstanceCustomData[2] unavailable: %s' % ex)
        glow2 = glow
    e2 = mul(m, mul(m, bcol, '', suncol, '', 140, 1600), '', glow2, '', 280, 1600)
    em = add(m, e1, '', e2, '', 760, 900)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # ---------------------------------------------------------------- opacity
    rimp = scalar_param(m, 'RimPower', 0.38, 140, 400)
    pw = expr(m, unreal.MaterialExpressionPower, 380, 260)
    MEL.connect_material_expressions(nv, '', pw, 'Base')
    MEL.connect_material_expressions(rimp, '', pw, 'Exp')
    opa = scalar_param(m, 'Opacity', 0.94, 380, 120)
    op0 = mul(m, mul(m, cov, '', opa, '', 580, -200), '', pw, '', 760, -60)
    # P35 per-instance opacity scale（CustomData[1]，默认 1.0）：底层尘墙 1.28 更厚实、顶层絮团 0.72 更轻薄
    try:
        cd1 = expr(m, unreal.MaterialExpressionPerInstanceCustomData, 600, -380)
        cd1.set_editor_property('data_index', 1)
        cd1.set_editor_property('const_default_value', 1.0)
        op = mul(m, op0, '', cd1, '', 920, -160)
    except Exception as ex:
        log('PerInstanceCustomData[1] unavailable: %s' % ex)
        op = op0
    MEL.connect_material_property(op, '', unreal.MaterialProperty.MP_OPACITY)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception as ex:
            log('usage %s: %s' % (prop, ex))
    try:
        MEL.recompile_material(m)
    except Exception as ex:
        log('recompile deferred: %s' % str(ex)[:120])
    EAL.save_loaded_asset(m)
    log('MAT M_SoftPuffBall built (P34: world-space billow + wrap sun lighting + backlit rim)')


build()