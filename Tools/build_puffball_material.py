"""Build M_SoftPuffBall: unlit translucent 'soft volume ball' for pooled sphere puffs (wheel dust / flare smoke).

Why: the shared M_SoftSprite material shows raw radial texture on the engine sphere, whose UV wrap leaves a bright
hard rim at the sphere silhouette (reads as a white bubble). This material feathers opacity with a view-angle term
  Opacity = Tex.R * OpacityParam * saturate(dot(VertexNormalWS, CameraVectorWS)) ^ RimPower
so the sphere centre is dense while the rim dissolves into the air -> soft billowing dust puff.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_puffball_material.py -unattended -nosplash
Idempotent: replaces /Game/FuelRace/Materials/M_SoftPuffBall only.
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-PUFFBALL] ' + str(m))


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


def mul(mat, a, b, out_pin, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, out_pin, e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def build():
    path = BASE + '/Materials/M_SoftPuffBall'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_SoftPuffBall', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)

    soft_tex = EAL.load_asset(BASE + '/Textures/T_SoftPuff')
    tc = expr(m, unreal.MaterialExpressionTextureCoordinate, -1180, 40)
    tex = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -960, 40)
    tex.set_editor_property('parameter_name', 'Tex')
    if soft_tex:
        tex.set_editor_property('texture', soft_tex)
    try:
        tex.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    except Exception as ex:
        log('sampler: %s' % ex)
    MEL.connect_material_expressions(tc, '', tex, 'UVs')

    col = vec_param(m, 'BaseColor', (0.95, 0.86, 0.72), -960, -220)
    MEL.connect_material_property(col, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # view-angle feather: saturate(dot(N, V)) ^ RimPower
    vn = expr(m, unreal.MaterialExpressionVertexNormalWS, -1180, 300)
    cv = expr(m, unreal.MaterialExpressionCameraVectorWS, -1180, 420)
    dot = expr(m, unreal.MaterialExpressionDotProduct, -960, 340)
    MEL.connect_material_expressions(vn, '', dot, 'A')
    MEL.connect_material_expressions(cv, '', dot, 'B')
    sat = expr(m, unreal.MaterialExpressionSaturate, -790, 340)
    MEL.connect_material_expressions(dot, '', sat, '')
    rimp = scalar_param(m, 'RimPower', 0.9, -960, 540)
    pw = expr(m, unreal.MaterialExpressionPower, -600, 380)
    MEL.connect_material_expressions(sat, '', pw, 'Base')
    MEL.connect_material_expressions(rimp, '', pw, 'Exp')

    opa = scalar_param(m, 'Opacity', 0.85, -960, 680)
    t_op = mul(m, tex, opa, 'R', -600, 120)      # tex.R * Opacity
    rim_op = mul(m, pw, t_op, '', -400, 220)     # * rim^power
    MEL.connect_material_property(rim_op, '', unreal.MaterialProperty.MP_OPACITY)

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
    log('MAT M_SoftPuffBall built (unlit translucent, rim-feathered)')

    # sanity: re-report compile errors that the editor logged for this asset
    try:
        errs = unreal.MaterialEditingLibrary.get_statistics(m)
        log('stats: %s' % errs)
    except Exception:
        pass


build()