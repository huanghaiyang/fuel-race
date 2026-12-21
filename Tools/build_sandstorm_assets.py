"""Import sandstorm particle/funnel textures and build the two soft/funnel materials.
Run:  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_sandstorm_assets.py -unattended -nosplash
Idempotent: replaces the textures + M_SoftSprite / M_SandFunnel, leaves every other asset untouched.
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
    unreal.log('[FR-STORM-ASSETS] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3] if len(default) > 3 else 1.0))
    return e


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def mul(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def add(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionAdd, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def tex_param(mat, pname, default_tex, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    if default_tex:
        e.set_editor_property('texture', default_tex)
    try:
        e.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    except Exception as ex:
        log('sampler_type: %s' % ex)
    return e


def set_usage(mat):
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass


def try_recompile(mat):
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:120])


def new_material(name):
    path = BASE + '/Materials/' + name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    return AT.create_asset(name, BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())


def import_textures():
    names = ['T_SoftStreak', 'T_SoftVeil', 'T_SoftPuff', 'T_FunnelNoise']
    for name in names:
        task = unreal.AssetImportTask()
        task.filename = os.path.join(RAW, name + '.png')
        task.destination_path = BASE + '/Textures'
        task.destination_name = name
        task.replace_existing = True
        task.automated = True
        task.save = True
        AT.import_asset_tasks([task])
        tex = EAL.load_asset(BASE + '/Textures/' + name)
        if not tex:
            log('MISSING texture ' + name)
            continue
        tex.set_editor_property('srgb', True)
        try:
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_EFFECTS)
        except Exception:
            pass
        tex.set_editor_property('max_texture_size', 0)
        tex.set_editor_property('never_stream', True)
        EAL.save_loaded_asset(tex)
        log('TEX %s -> %dx%d' % (name, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
    return {n: EAL.load_asset(BASE + '/Textures/' + n) for n in names}


def build_soft_sprite(texs):
    # Soft additive-looking translucent sprite: constant sand colour, opacity = texture.R * Opacity.
    # Works on instanced planes (billboarded sand streaks, veils, soft dust puffs).
    m = new_material('M_SoftSprite')
    tex = tex_param(m, 'Tex', texs.get('T_SoftStreak'), -820, -180)
    col = vec_param(m, 'BaseColor', (0.80, 0.60, 0.38, 1.0), -820, -360)
    MEL.connect_material_property(col, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    opa = scalar_param(m, 'Opacity', 0.5, -820, 120)
    om = mul(m, tex, opa, -480, 40)
    try:
        MEL.connect_material_expressions(tex, 'R', om, 'A')
    except Exception as ex:
        log('M_SoftSprite tex.R connect: %s' % ex)
    MEL.connect_material_property(om, '', unreal.MaterialProperty.MP_OPACITY)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)
    log('MAT M_SoftSprite built')


def build_funnel(texs):
    # Tornado funnel: scrolled turbulence texture, vertex-colour alpha for wispy gaps, two-sided translucent.
    m = new_material('M_SandFunnel')
    tc = expr(m, unreal.MaterialExpressionTextureCoordinate, -1120, 40)
    t = expr(m, unreal.MaterialExpressionTime, -1120, 200)
    fu = scalar_param(m, 'FlowU', 0.035, -1120, 300)
    fv = scalar_param(m, 'FlowV', 0.34, -1120, 390)
    app = expr(m, unreal.MaterialExpressionAppendVector, -900, 330)
    MEL.connect_material_expressions(fu, '', app, 'A')
    MEL.connect_material_expressions(fv, '', app, 'B')
    flow = mul(m, t, app, -720, 240)
    uv = add(m, tc, flow, -560, 100)
    tex = tex_param(m, 'Tex', texs.get('T_FunnelNoise'), -820, -120)
    try:
        MEL.connect_material_expressions(uv, '', tex, 'UVs')
    except Exception as ex:
        log('M_SandFunnel uv connect: %s' % ex)
    base = vec_param(m, 'BaseColor', (0.72, 0.44, 0.20, 1.0), -820, -420)
    vc = expr(m, unreal.MaterialExpressionVertexColor, -820, 360)
    # brightness modulation by noise: 0.62 + 0.46 * tex
    tmod0 = mul(m, tex, const(m, 0.46, -520, -280), -360, -240)
    tmod1 = add(m, tmod0, const(m, 0.62, -520, -180), -220, -240)
    c0 = mul(m, base, vc, -520, -420)
    cc = mul(m, c0, tmod1, -40, -300)
    MEL.connect_material_property(cc, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    op_s = scalar_param(m, 'Opacity', 0.8, -820, 520)
    op0 = mul(m, tex, op_s, -520, 420)
    op1 = op0
    try:
        op1 = mul(m, op0, vc, -300, 420)
        MEL.connect_material_expressions(vc, 'A', op1, 'B')
        log('M_SandFunnel vertex alpha connected')
    except Exception as ex:
        log('M_SandFunnel vertex alpha fallback: %s' % str(ex)[:140])
        op1 = mul(m, op0, const(m, 1.35, -520, 540), -300, 420)
    sat = expr(m, unreal.MaterialExpressionSaturate, -140, 420)
    MEL.connect_material_expressions(op1, '', sat, '')
    MEL.connect_material_property(sat, '', unreal.MaterialProperty.MP_OPACITY)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)
    log('MAT M_SandFunnel built')


if __name__ == '__main__':
    texs = import_textures()
    build_soft_sprite(texs)
    build_funnel(texs)
    log('DONE')