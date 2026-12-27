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

    # ---------------------------------------------------------------- coverage (P34h)
    # P34h：T_PuffNoiseA 已重做为“19 个实心圆瓣并集”的花椰菜轮廓（平顶 0.92 + 7px 软边），
    #   这里只做轻微噪声侵蚀：外缘被大块噪声啃出小幅凹凸，内部永远保持不透明（不再出现“饼干孔洞”）。
    #   core = saturate(A * 1.9 - 0.03)：瓣内≈1.0，瓣外≈0
    core = sat(m, sub(m, mul(m, ta, 'R', const(m, 1.9, -1850, -640), '', -1700, -640), '',
                      const(m, 0.03, -1700, -560), '', -1560, -640), '', -1420, -640)
    #   lob = 0.62*B + 0.38*C（均值≈0.52，σ≈0.20）
    lob = add(m, mul(m, tb, 'R', const(m, 0.62, -1850, -400), '', -1700, -400), '',
              mul(m, tcn, 'R', const(m, 0.38, -1850, -320), '', -1700, -320), '', -1560, -400)
    #   nlob = max(lob - 0.52, -0.20)：低侧钳制，保证侵蚀最多把边界往里推约 0.24 的 core（≈瓣软边带），不会在瓣中央挖穿
    ldev = sub(m, lob, '', const(m, 0.52, -1420, -360), '', -1280, -360)
    ncl = expr(m, unreal.MaterialExpressionMax, -1140, -360)
    MEL.connect_material_expressions(ldev, '', ncl, 'A')
    MEL.connect_material_expressions(const(m, -0.20, -1280, -260), '', ncl, 'B')
    #   F = core - 0.42 + nlob * 1.35：内部 core=1 时 F≥0.31（cov0=1 全不透明）；
    #   边界 core* = 0.42 - 1.35*nlob 在 0.0..0.69 间随噪声起伏 → 轮廓毛糙不规则
    fld = add(m, sub(m, core, '', const(m, 0.42, -1280, -520), '', -1140, -520), '',
              mul(m, ncl, '', const(m, 1.35, -1000, -400), '', -860, -420), '', -720, -460)
    #   cov0 = saturate(F * 3.2)
    cov0 = sat(m, mul(m, fld, '', const(m, 3.2, -720, -340), '', -580, -400), '', -440, -400)
    #   细碎薄厚变化 ×(0.90 + 26*D)（D 均值 0.51 → 系数均值≈1.0；内部接近全不透明，不再透出背景的“水彩鬼影”）
    det = add(m, mul(m, td, 'R', const(m, 0.26, -860, -140), '', -720, -140), '',
              const(m, 0.90, -720, -40), '', -580, -140)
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
    # P34i：明暗 = 球面项光 + 云内高度梯度（云底深褐、云顶奶金，模拟整团尘云的自遮挡）+ 轻噪声明暗斑驳
    #   h = saturate((WorldZ - CloudBaseZ) * CloudInvTop)   两个参数由 C++ 每帧按相机脚下地形写入
    wz = mask2(m, wp, (False, False, True), -2300, 1480)
    hbase = scalar_param(m, 'CloudBaseZ', 0.0, -2420, 1620)
    hinv = scalar_param(m, 'CloudInvTop', 0.004167, -2420, 1740)
    hz = mul(m, sub(m, wz, '', hbase, '', -2120, 1520), '', hinv, '', -1980, 1520)
    hh = sat(m, hz, '', -1840, 1520)
    # wr = wrap0 * 0.45 ; nl = saturate(wr + h*0.95 - 0.30 + brk)
    wr = mul(m, wrap0, '', const(m, 0.45, -980, 1140), '', -840, 1120)
    hterm = mul(m, hh, '', const(m, 0.95, -980, 1280), '', -840, 1260)
    brB = mul(m, sub(m, tb, 'R', const(m, 0.52, -1850, 1100), '', -1700, 1100), '',
              const(m, 0.42, -1700, 1180), '', -1560, 1100)
    brC = mul(m, sub(m, tcn, 'R', const(m, 0.48, -1850, 1260), '', -1700, 1260), '',
              const(m, 0.22, -1700, 1340), '', -1560, 1260)
    brD = mul(m, sub(m, td, 'R', const(m, 0.50, -1850, 1400), '', -1700, 1400), '',
              const(m, 0.30, -1700, 1480), '', -1560, 1400)
    brk = add(m, add(m, brB, '', brC, '', -1400, 1160), '', brD, '', -1280, 1240)
    nlbase = sub(m, add(m, wr, '', hterm, '', -700, 1180), '', const(m, 0.36, -700, 1300), '', -560, 1180)
    nl = sat(m, add(m, nlbase, '', brk, '', -420, 1040), '', -280, 1040)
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

    # back-lit silver lining: glow = pow(1 - N.V, 2.4) * (0.22 + 0.90 * saturate(V.L)) * BackGlow
    camv = expr(m, unreal.MaterialExpressionCameraVectorWS, -1900, 1480)
    ndv = expr(m, unreal.MaterialExpressionDotProduct, -1540, 1440)
    MEL.connect_material_expressions(nws, '', ndv, 'A')
    MEL.connect_material_expressions(camv, '', ndv, 'B')
    nv = sat(m, ndv, '', -1400, 1440)
    invnv = sat(m, sub(m, const(m, 1.0, -1400, 1580), '', nv, '', -1260, 1540), '', -1120, 1540)
    rim = expr(m, unreal.MaterialExpressionPower, -980, 1540)
    MEL.connect_material_expressions(invnv, '', rim, 'Base')
    MEL.connect_material_expressions(const(m, 4.0, -1120, 1660), '', rim, 'Exp')
    vdl = expr(m, unreal.MaterialExpressionDotProduct, -1540, 1720)
    MEL.connect_material_expressions(camv, '', vdl, 'A')
    MEL.connect_material_expressions(ldir, '', vdl, 'B')
    back = sat(m, vdl, '', -1400, 1720)
    backg = scalar_param(m, 'BackGlow', 0.30, -1400, 1860)
    g0 = add(m, mul(m, back, '', const(m, 0.90, -1400, 1940), '', -1260, 1780), '', const(m, 0.22, -1260, 1860), '', -1100, 1780)
    glow = mul(m, mul(m, rim, '', g0, '', -960, 1660), '', backg, '', -820, 1660)
    e2 = mul(m, mul(m, bcol, '', suncol, '', 140, 1600), '', glow, '', 280, 1600)
    em = add(m, e1, '', e2, '', 760, 900)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # ---------------------------------------------------------------- opacity
    rimp = scalar_param(m, 'RimPower', 0.38, 140, 400)
    pw = expr(m, unreal.MaterialExpressionPower, 380, 260)
    MEL.connect_material_expressions(nv, '', pw, 'Base')
    MEL.connect_material_expressions(rimp, '', pw, 'Exp')
    opa = scalar_param(m, 'Opacity', 0.94, 380, 120)
    op = mul(m, mul(m, cov, '', opa, '', 580, -200), '', pw, '', 760, -60)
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