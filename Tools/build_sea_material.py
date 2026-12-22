"""Rebuild M_Sea: layered shallow->deep colour comes from sea mesh vertex colours (gradient computed from
real DEM coastline distance); this material adds animated shore wash / breaker foam from VertexColor.A
(shore distance encoded 0..1 = 0..16 km), wave glints and a deep emissive lift so the shelf reads at 40 km.

Run: UE_EDITOR_CMD ... -run=pythonscript -script=Tools/build_sea_material.py -AllowCommandletRendering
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


def add_custom(mat, code, out_type, inputs, conns, x, y):
    c = expr(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property('code', code)
    c.set_editor_property('output_type', out_type)
    arr = []
    for nm in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        arr.append(ci)
    c.set_editor_property('inputs', arr)
    for nm, node in conns:
        MEL.connect_material_expressions(node, '', c, nm)
    return c


SEA_HLSL = r'''
// P = world cm, VC.rgb = layered water colour, DIST = shore distance / 16 km
float2 p = P.xy * 0.01;
float s = DIST * 16.0;                      // km from shore (beyond the 40 km square = deep open sea)
float t = T;
// shore wash 0-120 m + two breaker bands at ~220 m and ~550 m with moving scalloped edges
float wave = sin(p.x * 0.013 + p.y * 0.011 + t * 1.4) * 0.5 + sin(p.x * 0.031 - p.y * 0.027 - t * 2.1) * 0.35;
float wash = 1.0 - smoothstep(0.0, 0.13 + 0.02 * wave, s);
float b1 = exp(-pow((s - 0.24 - 0.025 * wave) / 0.055, 2.0));
float b2 = exp(-pow((s - 0.58 - 0.04 * wave) / 0.10, 2.0));
float b3 = exp(-pow((s - 1.15 - 0.06 * wave) / 0.20, 2.0)) * 0.35;
float foam = saturate(wash * 0.95 + (b1 * 0.85 + b2 * 0.55 + b3) * (0.62 + 0.38 * saturate(wave + 0.5)));

// extra turquoise / aqua shelf band 0-900 m and a deep-blue push beyond 9 km
float aqua = (1.0 - smoothstep(0.0, 1.1, s));
float deep = smoothstep(5.5, 13.0, s);
float3 c = VC.rgb;
c = lerp(c, float3(0.070, 0.560, 0.520), aqua * 0.55);
c = lerp(c, float3(0.004, 0.042, 0.135), deep * 0.55);
// subtle large-scale swirls in the water colour (reef / current patches)
float swirl = 0.5 + 0.5 * sin(p.x * 0.0019 + sin(p.y * 0.0023) * 1.7 + p.y * 0.0011);
c *= 0.90 + 0.18 * swirl * (1.0 - deep * 0.5);
c = lerp(c, float3(0.94, 0.97, 0.96), foam * 0.90);

// glint on open water only
float ph1 = dot(p, float2(0.83, 0.55)) * (6.2831853 / 7.0) + t * 1.9;
float ph2 = dot(p, float2(-0.42, 0.91)) * (6.2831853 / 13.0) + t * 1.15;
float ph3 = dot(p, float2(0.64, -0.77)) * (6.2831853 / 2.3) + t * 3.4;
float a = sin(ph1) * 0.5 + sin(ph2) * 0.5 + sin(ph3) * 0.28;
float glint = pow(saturate(a * 0.42 + 0.18), 14.0) * saturate(smoothstep(0.8, 2.2, s));
return float4(c, saturate(foam + glint));
'''


def main():
    path = BASE + '/Materials/M_Sea'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_Sea', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    vc = expr(m, unreal.MaterialExpressionVertexColor, -900, -220)
    vc_a = expr(m, unreal.MaterialExpressionVertexColor, -900, -100)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, -900, 300)
    tm = expr(m, unreal.MaterialExpressionTime, -900, 460)
    custom = add_custom(m, SEA_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4, ['P', 'T', 'VC', 'DIST'],
                        [('P', wp), ('T', tm), ('VC', vc)], -560, 120)
    try:
        MEL.connect_material_expressions(vc_a, 'A', custom, 'DIST')
    except Exception as ex:
        log('vc alpha: %s' % ex)
        MEL.connect_material_expressions(vc_a, '', custom, 'DIST')
    out_rgb = expr(m, unreal.MaterialExpressionComponentMask, -300, 100)
    out_rgb.set_editor_property('r', True); out_rgb.set_editor_property('g', True); out_rgb.set_editor_property('b', True); out_rgb.set_editor_property('a', False)
    MEL.connect_material_expressions(custom, '', out_rgb, '')
    MEL.connect_material_property(out_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)
    out_f = expr(m, unreal.MaterialExpressionComponentMask, -300, 260)
    out_f.set_editor_property('r', False); out_f.set_editor_property('g', False); out_f.set_editor_property('b', False); out_f.set_editor_property('a', True)
    MEL.connect_material_expressions(custom, '', out_f, '')
    # emissive: deep water lift + foam / glint glow
    em_col = vec_param(m, 'EmissiveTint', (0.80, 0.90, 1.0, 1.0), -560, 420)
    em = expr(m, unreal.MaterialExpressionMultiply, -60, 380)
    MEL.connect_material_expressions(out_rgb, '', em, 'A')
    MEL.connect_material_expressions(const(m, 0.20, -320, 520), '', em, 'B')
    foam_em = expr(m, unreal.MaterialExpressionMultiply, -60, 560)
    MEL.connect_material_expressions(out_f, '', foam_em, 'A')
    MEL.connect_material_expressions(const(m, 0.55, -320, 650), '', foam_em, 'B')
    em_sum = expr(m, unreal.MaterialExpressionAdd, 140, 440)
    MEL.connect_material_expressions(em, '', em_sum, 'A')
    MEL.connect_material_expressions(foam_em, '', em_sum, 'B')
    MEL.connect_material_property(em_sum, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    op = scalar_param(m, 'Opacity', 0.94, -560, 760)
    MEL.connect_material_property(op, '', unreal.MaterialProperty.MP_OPACITY)
    rg = scalar_param(m, 'Roughness', 0.16, -560, 860)
    MEL.connect_material_property(rg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    sp = const(m, 0.78, -560, 940)
    MEL.connect_material_property(sp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    try:
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as ex:
        log('tl: %s' % ex)
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(m)
    except Exception as ex:
        log('recompile: %s' % ex)
    EAL.save_loaded_asset(m)
    log('M_Sea rebuilt: shelf gradient + shore wash + breaker foam + glints')


if __name__ == '__main__':
    main()
    log('DONE')