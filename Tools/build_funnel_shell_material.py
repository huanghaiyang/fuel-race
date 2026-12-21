"""Build M_SandFunnelShell (+ linear tileable T_FunnelShell): translucent unlit two-sided material for the tornado
shell mesh. UV scrolls upward; vertex colour carries baked sun/rim shading (RGB) and density (A).
  Emissive = BaseColor * VC.rgb * (0.68 + 0.45*Tex.B + 0.22*(Tex.G - 0.5))
  Opacity  = saturate( wisp*(0.35 + 1.15*Tex.G) + (Tex.G - 0.60)*0.5 ) * Opacity * Gain * VC.a
Built from standard material nodes only (no Custom node) so it compiles on PCD3D_SM6 everywhere.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_funnel_shell_material.py -unattended -nosplash
"""
import os
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-FUNNEL-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    c = expr(mat, unreal.MaterialExpressionConstant, x, y)
    c.set_editor_property('r', v)
    return c


def binop(mat, cls, a, aout, b, bout, x, y):
    e = expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, aout, e, 'A')
    MEL.connect_material_expressions(b, bout, e, 'B')
    return e


def sat(mat, src, sout, x, y):
    e = expr(mat, unreal.MaterialExpressionSaturate, x, y)
    MEL.connect_material_expressions(src, sout, e, '')
    return e


def import_tex():
    src = os.path.join(RAW, 'T_FunnelShell.png')
    if not os.path.exists(src):
        log('MISSING ' + src)
        return None
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = 'T_FunnelShell'
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/T_FunnelShell')
    if tex:
        tex.set_editor_property('srgb', False)
        EAL.save_loaded_asset(tex)
        log('TEX T_FunnelShell imported (srgb=False)')
    return tex


shell = import_tex()

path = BASE + '/Materials/M_SandFunnelShell'
if EAL.does_asset_exist(path):
    EAL.delete_asset(path)
mat = AT.create_asset('M_SandFunnelShell', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('two_sided', True)

# ---- UV = TexCoord + float2(ScrollU, ScrollV) ----
tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -2200, -300)
su = expr(mat, unreal.MaterialExpressionScalarParameter, -2200, -180)
su.set_editor_property('parameter_name', 'ScrollU')
su.set_editor_property('default_value', 0.0)
sv = expr(mat, unreal.MaterialExpressionScalarParameter, -2200, -80)
sv.set_editor_property('parameter_name', 'ScrollV')
sv.set_editor_property('default_value', 0.0)
scroll = expr(mat, unreal.MaterialExpressionAppendVector, -2000, -140)
MEL.connect_material_expressions(su, '', scroll, 'A')
MEL.connect_material_expressions(sv, '', scroll, 'B')
uva = binop(mat, unreal.MaterialExpressionAdd, tc, '', scroll, '', -1800, -220)

tex = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1500, -260)
tex.set_editor_property('parameter_name', 'Tex')
if shell:
    tex.set_editor_property('texture', shell)
    try:
        tex.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    except Exception as ex:
        log('sampler_type: ' + str(ex)[:100])
MEL.connect_material_expressions(uva, '', tex, 'UVs')

vc = expr(mat, unreal.MaterialExpressionVertexColor, -1500, 80)
col = expr(mat, unreal.MaterialExpressionVectorParameter, -1500, 300)
col.set_editor_property('parameter_name', 'BaseColor')
col.set_editor_property('default_value', unreal.LinearColor(0.78, 0.64, 0.48, 1.0))
opa = expr(mat, unreal.MaterialExpressionScalarParameter, -1500, 480)
opa.set_editor_property('parameter_name', 'Opacity')
opa.set_editor_property('default_value', 0.85)
gain = expr(mat, unreal.MaterialExpressionScalarParameter, -1500, 580)
gain.set_editor_property('parameter_name', 'Gain')
gain.set_editor_property('default_value', 1.0)

# ---- opacity graph ----
# wisp = saturate((Tex.R - 0.24) * 2.2)
r_sub = binop(mat, unreal.MaterialExpressionSubtract, tex, 'R', const(mat, 0.24, -1500, 780), '', -1240, 700)
r_mul = binop(mat, unreal.MaterialExpressionMultiply, r_sub, '', const(mat, 2.2, -1240, 820), '', -1040, 720)
wisp = sat(mat, r_mul, '', -860, 720)
# gfac = 0.35 + 1.15 * Tex.G
g_mul = binop(mat, unreal.MaterialExpressionMultiply, tex, 'G', const(mat, 1.15, -1240, 980), '', -1040, 940)
gfac = binop(mat, unreal.MaterialExpressionAdd, const(mat, 0.35, -1040, 1060), '', g_mul, '', -860, 960)
# term1 = wisp * gfac
t1 = binop(mat, unreal.MaterialExpressionMultiply, wisp, '', gfac, '', -680, 820)
# term2 = (Tex.G - 0.60) * 0.5
g_sub = binop(mat, unreal.MaterialExpressionSubtract, tex, 'G', const(mat, 0.60, -1240, 1200), '', -1040, 1180)
t2 = binop(mat, unreal.MaterialExpressionMultiply, g_sub, '', const(mat, 0.5, -1040, 1300), '', -860, 1200)
# dens = saturate(term1 + term2)
dsum = binop(mat, unreal.MaterialExpressionAdd, t1, '', t2, '', -480, 1000)
dens = sat(mat, dsum, '', -300, 1000)
# op = dens * Opacity * Gain * VC.A
o1 = binop(mat, unreal.MaterialExpressionMultiply, dens, '', opa, '', -120, 900)
o2 = binop(mat, unreal.MaterialExpressionMultiply, o1, '', gain, '', 60, 900)
o3 = binop(mat, unreal.MaterialExpressionMultiply, o2, '', vc, 'A', 240, 900)
MEL.connect_material_property(o3, '', unreal.MaterialProperty.MP_OPACITY)

# ---- emissive graph ----
# shade = 0.68 + 0.45*Tex.B + 0.22*(Tex.G - 0.5)
b_mul = binop(mat, unreal.MaterialExpressionMultiply, tex, 'B', const(mat, 0.45, -1500, 1420), '', -1240, 1380)
s1 = binop(mat, unreal.MaterialExpressionAdd, const(mat, 0.68, -1240, 1500), '', b_mul, '', -1040, 1400)
gg_sub = binop(mat, unreal.MaterialExpressionSubtract, tex, 'G', const(mat, 0.5, -1500, 1640), '', -1240, 1600)
gg_mul = binop(mat, unreal.MaterialExpressionMultiply, gg_sub, '', const(mat, 0.22, -1040, 1700), '', -860, 1620)
shade = binop(mat, unreal.MaterialExpressionAdd, s1, '', gg_mul, '', -680, 1480)
# e = VC.RGB * BaseColor * shade
e1 = binop(mat, unreal.MaterialExpressionMultiply, vc, 'RGB', col, '', -680, 300)
e2 = binop(mat, unreal.MaterialExpressionMultiply, e1, '', shade, '', -460, 400)
MEL.connect_material_property(e2, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

for prop in ('used_with_static_mesh', 'used_with_particle_sprites'):
    try:
        mat.set_editor_property(prop, True)
    except Exception as ex:
        log('usage %s: %s' % (prop, ex))
try:
    MEL.recompile_material(mat)
except Exception as ex:
    log('recompile deferred: ' + str(ex)[:100])
EAL.save_loaded_asset(mat)
log('MAT M_SandFunnelShell built + saved')