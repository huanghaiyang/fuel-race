"""Build M_SoftPuffBall (P27): unlit translucent 'soft dust volume' for pooled sphere puffs (wheel dust / flare smoke).

P27 rework (user: 烟尘贴图是半圆的、重做噪声贴图，多做几个混合实现):
  * imports T_PuffNoiseA/B/C/D (Tools/build_puff_noise_textures.py) into /Game/FuelRace/Textures
  * M_SoftPuffBall now blends four noise volumes instead of one flat radial blob:
      A = billowing silhouette      core  = saturate(A.R * 1.90 - 0.06)   [P28: was 1.55 / 0.18]
      B = cauliflower lumps         carve = 0.55 + 0.45 * B.R            [P28: was 0.35 + 0.75]
      C = wind wisps                tear  = 0.72 + 0.28 * C.R            [P28: was 0.55 + 0.45]
      D = fine grain                grain = D.R
      coverage = saturate(core * carve * tear * 1.55 + 0.05 * (grain - 0.5))  [P28: was 1.28 / 0.10]
      shade    = 0.58 + 0.42 * B.R + 0.20 * C.R + 0.22 * D.R     (internal value mottling on the emissive)
      Opacity  = coverage * Opacity * saturate(dot(N, V)) ^ RimPower
      Emissive = BaseColor * shade
  * parameter names: Tex (=A), TexB, TexC, TexD, BaseColor, Opacity, RimPower (Tex keeps legacy MIDs valid).

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_puffball_material.py -unattended -nosplash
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
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('tex prop %s: %s' % (name, ex))
    return tex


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


def frac_lerp(mat, a, apin, b, bpin, alpha, apin_x_y=None, x=0, y=0):
    e = expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    MEL.connect_material_expressions(a, apin, e, 'A')
    MEL.connect_material_expressions(b, bpin, e, 'B')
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


def madd(mat, a, apin, b, bpin, c, cpin, x, y):
    """a * b + c"""
    m = mul(mat, a, apin, b, bpin, x, y)
    return add(mat, m, '', c, cpin, x + 130, y)


def build():
    texs = {n: import_noise_tex(n) for n in NOISE_TEX}
    path = BASE + '/Materials/M_SoftPuffBall'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_SoftPuffBall', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)

    tc = expr(m, unreal.MaterialExpressionTextureCoordinate, -1900, 40)
    ta = tex_sample(m, 'Tex', texs['T_PuffNoiseA'], -1650, -360)
    tb = tex_sample(m, 'TexB', texs['T_PuffNoiseB'], -1650, -80)
    tcn = tex_sample(m, 'TexC', texs['T_PuffNoiseC'], -1650, 200)
    td = tex_sample(m, 'TexD', texs['T_PuffNoiseD'], -1650, 480)
    for t in (ta, tb, tcn, td):
        MEL.connect_material_expressions(tc, '', t, 'UVs')

    # P28: raise coverage (old 1.55/-0.18/0.75/0.45/1.28 gave cover mean 0.12 -> the chase camera saw nothing and only
    # the densest overlaps showed up as isolated blobs from the rear view). New stats: mean ~0.24, p90 ~0.97.
    # core = saturate(A.R * 1.90 - 0.06)
    a155 = const(m, 1.90, -1400, -420)
    a018 = const(m, 0.06, -1400, -340)
    core0 = mul(m, ta, 'R', a155, '', -1240, -400)
    core1 = sub(m, core0, '', a018, '', -1100, -400)
    core = sat(m, core1, '', -960, -400)

    # carve = 0.55 + 0.45 * B.R
    b075 = const(m, 0.45, -1400, -200)
    b035 = const(m, 0.55, -1400, -120)
    carve = madd(m, tb, 'R', b075, '', b035, '', -1240, -180)

    # tear = 0.72 + 0.28 * C.R
    c045 = const(m, 0.28, -1400, 120)
    c055 = const(m, 0.72, -1400, 200)
    tear = madd(m, tcn, 'R', c045, '', c055, '', -1240, 140)

    # coverage = saturate(core * carve * tear * 1.55 + 0.05*(D.R - 0.5))
    c128 = const(m, 1.55, -820, -180)
    cc = mul(m, core, '', carve, '', -820, -340)
    cc2 = mul(m, cc, '', tear, '', -680, -260)
    cc3 = mul(m, cc2, '', c128, '', -540, -220)
    d05 = const(m, 0.5, -1240, 420)
    dshift = sub(m, td, 'R', d05, '', -1080, 420)
    d010 = const(m, 0.05, -1080, 520)
    dterm = mul(m, dshift, '', d010, '', -940, 440)
    cov0 = add(m, cc3, '', dterm, '', -400, -240)
    cov = sat(m, cov0, '', -260, -240)

    # shade = 0.58 + 0.42*B.R + 0.20*C.R + 0.22*D.R
    s_b = mul(m, tb, 'R', const(m, 0.42, -1400, 620), '', -1240, 620)
    s_c = mul(m, tcn, 'R', const(m, 0.20, -1400, 700), '', -1240, 700)
    s_d = mul(m, td, 'R', const(m, 0.22, -1400, 780), '', -1240, 780)
    s0 = add(m, s_b, '', s_c, '', -1100, 680)
    s1 = add(m, s0, '', s_d, '', -960, 680)
    shade = add(m, s1, '', const(m, 0.58, -960, 800), '', -820, 700)

    # emissive = BaseColor * shade
    col = vec_param(m, 'BaseColor', (0.95, 0.86, 0.72), -820, -520)
    em = mul(m, col, '', shade, '', -640, -480)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # rim feather: saturate(dot(N, V)) ^ RimPower
    vn = expr(m, unreal.MaterialExpressionVertexNormalWS, -1400, 900)
    cv = expr(m, unreal.MaterialExpressionCameraVectorWS, -1400, 1000)
    dot = expr(m, unreal.MaterialExpressionDotProduct, -1200, 940)
    MEL.connect_material_expressions(vn, '', dot, 'A')
    MEL.connect_material_expressions(cv, '', dot, 'B')
    satd = sat(m, dot, '', -1040, 940)
    rimp = scalar_param(m, 'RimPower', 0.9, -1040, 1100)
    pw = expr(m, unreal.MaterialExpressionPower, -860, 960)
    MEL.connect_material_expressions(satd, '', pw, 'Base')
    MEL.connect_material_expressions(rimp, '', pw, 'Exp')

    opa = scalar_param(m, 'Opacity', 0.85, -400, 60)
    op1 = mul(m, cov, '', opa, '', -100, -120)
    op2 = mul(m, op1, '', pw, '', 60, 0)
    MEL.connect_material_property(op2, '', unreal.MaterialProperty.MP_OPACITY)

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
    log('MAT M_SoftPuffBall built (P27: 4-noise blend, rim-feathered)')


build()