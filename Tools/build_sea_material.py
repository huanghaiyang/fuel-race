"""P0: rebuild M_Sea with animated wave glints + brighter shallow band.
Run:  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_sea_material.py -unattended -nosplash
Idempotent: replaces /Game/FuelRace/Materials/M_Sea only.
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-SEA-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3]))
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


GLINT_HLSL = r"""
// Two crossing swell trains + wind chop -> moving sun-glint streaks and a slow brightness swell.
float2 p = P.xy * 0.01;
float t = T;
float ph1 = dot(p, float2(0.83, 0.55)) * (6.2831853 / 7.0) + t * 1.9;
float ph2 = dot(p, float2(-0.42, 0.91)) * (6.2831853 / 13.0) + t * 1.15;
float ph3 = dot(p, float2(0.64, -0.77)) * (6.2831853 / 2.3) + t * 3.4;
float ph4 = dot(p, float2(-0.90, -0.44)) * (6.2831853 / 1.3) - t * 4.1;
float a = sin(ph1) * 0.5 + sin(ph2) * 0.5 + sin(ph3) * 0.28 + sin(ph4) * 0.16;
float glint = pow(saturate(a * 0.42 + 0.18), 14.0);
return saturate(glint);
"""


def main():
    path = BASE + '/Materials/M_Sea'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_Sea', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    vc = expr(m, unreal.MaterialExpressionVertexColor, -900, -220)
    tint = vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -900, 20)
    base = mul(m, vc, tint, -560, -140)
    MEL.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # animated glint term
    wp = expr(m, unreal.MaterialExpressionWorldPosition, -900, 300)
    tm = expr(m, unreal.MaterialExpressionTime, -900, 460)
    custom = expr(m, unreal.MaterialExpressionCustom, -560, 320)
    custom.set_editor_property('code', GLINT_HLSL)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    try:
        custom.set_editor_property('description', 'WaveGlint')
        ins = []
        i1 = unreal.CustomInput()
        i1.set_editor_property('input_name', 'P')
        ins.append(i1)
        i2 = unreal.CustomInput()
        i2.set_editor_property('input_name', 'T')
        ins.append(i2)
        custom.set_editor_property('inputs', ins)
    except Exception as ex:
        log('custom inputs: %s' % str(ex)[:160])
    try:
        MEL.connect_material_expressions(wp, '', custom, 'P')
        MEL.connect_material_expressions(tm, '', custom, 'T')
    except Exception as ex:
        log('custom connect: %s' % str(ex)[:160])
    glint_col = vec_param(m, 'GlintColor', (0.85, 0.93, 1.0, 1.0), -560, 100)
    glint_amt = scalar_param(m, 'GlintAmount', 0.22, -560, 560)
    gc = mul(m, glint_col, custom, -320, 160)
    try:
        MEL.connect_material_expressions(custom, '', gc, 'B')
    except Exception as ex:
        log('glint mul: %s' % str(ex)[:160])
    gc2 = mul(m, gc, glint_amt, -160, 200)
    try:
        MEL.connect_material_expressions(glint_amt, '', gc2, 'B')
    except Exception as ex:
        log('glint amt: %s' % str(ex)[:160])
    em_base = mul(m, vc, const(m, 0.16, -900, 620), -560, 700)
    em = add(m, em_base, gc2, 40, 300)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    op = scalar_param(m, 'Opacity', 0.93, -900, 800)
    MEL.connect_material_property(op, '', unreal.MaterialProperty.MP_OPACITY)
    # Higher roughness (0.18) than the old mirror-like 0.05: at 40 km overview altitude Fresnel otherwise reflects
# a flat grey sky and hides the turquoise shelf / deep-blue gradient baked into the sea vertex colours.
    rg = scalar_param(m, 'Roughness', 0.18, -900, 920)
    MEL.connect_material_property(rg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    sp = const(m, 0.72, -560, 980)
    MEL.connect_material_property(sp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    try:
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as ex:
        log('tl mode: %s' % str(ex)[:100])
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(m)
    except Exception as ex:
        log('recompile: %s' % str(ex)[:120])
    EAL.save_loaded_asset(m)
    log('M_Sea rebuilt with wave glints')


if __name__ == '__main__':
    main()
    log('DONE')