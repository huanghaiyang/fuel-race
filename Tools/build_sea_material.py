"""Rebuild M_Sea (Red Sea ocean) and M_OasisWater (low-lying grove ponds) as physically based
Single Layer Water materials:
  * engine Single Layer Water shading: real water absorption / in-scattering, sky + sun reflections,
    refraction of the terrain behind the surface (replaces the old flat translucent colour sheet);
  * animated multi-octave analytic wave normals in world space (no texture / UV dependency),
    transformed world -> tangent so ProceduralMeshComponent sea mesh tangent basis is respected;
  * layered shore wash + two breaker bands (ocean, driven by VertexColor.A = shore distance / 16 km)
    or radial shoreline foam (oasis pond, VertexColor.A = 0 at bank .. 1 at pond centre);
  * foam as bright high-roughness surface + small emissive lift so whitecaps read at 40 km.

Run: UE_EDITOR_CMD ... -run=pythonscript -script=Tools/build_sea_material.py -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
MAT_DIR = BASE + '/Materials'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-SEAMAT] ' + str(m))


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
    for nm, node, pin in conns:
        try:
            ok = MEL.connect_material_expressions(node, pin, c, nm)
            if not ok and pin:
                MEL.connect_material_expressions(node, '', c, nm)
        except Exception as ex:
            log('connect %s.%s -> %s: %s' % (nm, pin, type(c).__name__, ex))
            if pin:
                MEL.connect_material_expressions(node, '', c, nm)
    return c


def mask(mat, src, r, g, b, a, x, y, src_pin=''):
    m = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property('r', r)
    m.set_editor_property('g', g)
    m.set_editor_property('b', b)
    m.set_editor_property('a', a)
    MEL.connect_material_expressions(src, src_pin, m, '')
    return m


# ── 世界空间解析波浪法线：h = Σ A sin(k·p + ωt)，n = normalize(-dh/dx, -dh/dy, 1) ──
WAVE_HLSL = r'''
float2 p = P.xy * 0.01 * Scale;          // metres * wave scale
float t = T * Speed;
float2 g = float2(0, 0);
// dir, wavenumber (rad/m), amplitude (m), angular speed
float2 d1 = float2(0.83, 0.55);  float k1 = 0.105; g += d1 * (0.34 * k1 * cos(dot(p, d1) * k1 + t * 0.82));
float2 d2 = float2(-0.36, 0.93); float k2 = 0.23;  g += d2 * (0.20 * k2 * cos(dot(p, d2) * k2 + t * 1.05));
float2 d3 = float2(0.62, -0.78); float k3 = 0.52;  g += d3 * (0.095 * k3 * cos(dot(p, d3) * k3 + t * 1.38));
float2 d4 = float2(-0.91, -0.41);float k4 = 1.13;  g += d4 * (0.045 * k4 * cos(dot(p, d4) * k4 + t * 1.92));
float2 d5 = float2(0.21, 0.97);  float k5 = 2.35;  g += d5 * (0.020 * k5 * cos(dot(p, d5) * k5 + t * 2.65));
float2 d6 = float2(0.73, 0.68);  float k6 = 4.10;  g += d6 * (0.0085 * k6 * cos(dot(p, d6) * k6 + t * 3.35));
// slow large swell (120 m) keeps the open sea from looking like a repeating tile
float2 d7 = float2(0.97, -0.24); float k7 = 0.052; g += d7 * (0.55 * k7 * cos(dot(p, d7) * k7 + t * 0.55));
return normalize(float3(-g.x * Strength, -g.y * Strength, 1.0));
'''

# ── 水面颜色 + 泡沫：输出 rgb=水面基色，a=泡沫量 ──
SURFACE_HLSL = r'''
float2 p = P.xy * 0.01;
float t = T;
float foam = 0.0;
float3 c = Shallow.rgb;
if (Mode < 0.5)
{
    // Ocean: DIST = 离岸距离 / 16 km（VertexColor.A）
    float s = DIST * 16.0;
    float wave = sin(p.x * 0.013 + p.y * 0.011 + t * 1.25) * 0.5 + sin(p.x * 0.031 - p.y * 0.027 - t * 1.85) * 0.35;
    float wash = 1.0 - smoothstep(0.0, 0.11 + 0.025 * wave, s);
    float b1 = exp(-pow((s - 0.22 - 0.03 * wave) / 0.050, 2.0));
    float b2 = exp(-pow((s - 0.52 - 0.045 * wave) / 0.090, 2.0));
    float b3 = exp(-pow((s - 1.05 - 0.07 * wave) / 0.19, 2.0)) * 0.38;
    // fine breaking-wave streaks using world-space noise, no tiling texture
    float streak = sin(p.x * 0.11 + sin(p.y * 0.07 + t * 0.6) * 2.2 + t * 1.1) * 0.5 + 0.5;
    foam = saturate(wash * 0.95 + (b1 * 0.90 + b2 * 0.58 + b3) * (0.55 + 0.45 * saturate(wave + 0.5)) * (0.72 + 0.28 * streak));
    // ABSORPTION / SCATTERING handle deep colour; base albedo only supplies shallow shelf tint
    float shelf = 1.0 - smoothstep(0.0, 2.6, s);
    c = lerp(Deep.rgb, Shallow.rgb, shelf);
    // current / reef patches visible in the first kilometres
    float swirl = 0.5 + 0.5 * sin(p.x * 0.0021 + sin(p.y * 0.0027) * 1.7 + p.y * 0.0013 + t * 0.02);
    c *= 0.86 + 0.24 * swirl;
}
else
{
    // Oasis pond: DIST = 0 at the bank .. 1 at the pond centre
    float depth = saturate(DIST);
    c = lerp(Shallow.rgb, Deep.rgb, smoothstep(0.10, 0.85, depth));
    float rip = sin(p.x * 2.1 + p.y * 1.7 + t * 1.4) * 0.5 + sin(p.x * 3.7 - p.y * 2.9 - t * 1.9) * 0.35;
    float bank = 1.0 - smoothstep(0.02, 0.20 + 0.03 * rip, depth);
    foam = saturate(bank * 0.85 + exp(-pow((depth - 0.25) / 0.035, 2.0)) * 0.30);
}
foam = saturate(foam * FoamAmount);
c = lerp(c, Foam.rgb, foam * 0.92);
return float4(c, foam);
'''


def build_water(asset_name, mode):
    path = MAT_DIR + '/' + asset_name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset(asset_name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    is_sea = mode == 'sea'

    # Common inputs
    vc = expr(m, unreal.MaterialExpressionVertexColor, -1300, -220)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, -1300, 320)
    tm = expr(m, unreal.MaterialExpressionTime, -1300, 480)

    wave_strength = scalar_param(m, 'WaveStrength', 1.35 if is_sea else 0.85, -1300, 620)
    wave_scale = scalar_param(m, 'WaveScale', 1.0 if is_sea else 2.6, -1300, 710)
    wave_speed = scalar_param(m, 'WaveSpeed', 1.0 if is_sea else 0.55, -1300, 800)
    foam_amount = scalar_param(m, 'FoamAmount', 1.0, -1300, 890)
    mode_const = const(m, 0.0 if is_sea else 1.0, -1300, 980)

    if is_sea:
        shallow_def = (0.020, 0.230, 0.230, 1.0)
        deep_def = (0.008, 0.055, 0.120, 1.0)
        foam_def = (0.90, 0.94, 0.93, 1.0)
        scatter_def = (0.0014, 0.0052, 0.0058, 1.0)
        absorb_def = (0.0020, 0.00070, 0.00045, 1.0)
        rough_def = 0.085
        phase_def = 0.35
    else:
        shallow_def = (0.035, 0.330, 0.270, 1.0)
        deep_def = (0.010, 0.115, 0.105, 1.0)
        foam_def = (0.90, 0.94, 0.90, 1.0)
        scatter_def = (0.0018, 0.0055, 0.0042, 1.0)
        absorb_def = (0.0028, 0.0010, 0.0012, 1.0)
        rough_def = 0.075
        phase_def = 0.30

    shallow = vec_param(m, 'ShallowColor', shallow_def, -1300, -100)
    deep = vec_param(m, 'DeepColor', deep_def, -1300, 40)
    foam_col = vec_param(m, 'FoamColor', foam_def, -1300, 180)

    # 1) world-space wave normal
    n_ws = add_custom(m, WAVE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      ['P', 'T', 'Strength', 'Scale', 'Speed'],
                      [('P', wp, ''), ('T', tm, ''), ('Strength', wave_strength, ''), ('Scale', wave_scale, ''), ('Speed', wave_speed, '')],
                      -820, 420)
    # World -> Tangent (sea mesh tangents are explicit +X, +Y = world X, Y)
    n_ts = expr(m, unreal.MaterialExpressionTransform, -520, 420)
    try:
        n_ts.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        n_ts.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    except Exception as ex:
        log('normal transform props: %s' % ex)
    MEL.connect_material_expressions(n_ws, '', n_ts, '')
    MEL.connect_material_property(n_ts, '', unreal.MaterialProperty.MP_NORMAL)

    # 2) surface colour + foam
    surf = add_custom(m, SURFACE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
                      ['P', 'T', 'DIST', 'Shallow', 'Deep', 'Foam', 'FoamAmount', 'Mode'],
                      [('P', wp, ''), ('T', tm, ''), ('DIST', vc, 'A'), ('Shallow', shallow, ''), ('Deep', deep, ''),
                       ('Foam', foam_col, ''), ('FoamAmount', foam_amount, ''), ('Mode', mode_const, '')],
                      -820, -40)
    base_rgb = mask(m, surf, True, True, True, False, -480, -120)
    foam_a = mask(m, surf, False, False, False, True, -480, 30)
    MEL.connect_material_property(base_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # 3) roughness: glassy water -> rough foam
    water_rough = scalar_param(m, 'WaterRoughness', rough_def, -820, 720)
    foam_rough = scalar_param(m, 'FoamRoughness', 0.58, -820, 810)
    rg = expr(m, unreal.MaterialExpressionLinearInterpolate, -160, 620)
    MEL.connect_material_expressions(water_rough, '', rg, 'A')
    MEL.connect_material_expressions(foam_rough, '', rg, 'B')
    MEL.connect_material_expressions(foam_a, '', rg, 'Alpha')
    MEL.connect_material_property(rg, '', unreal.MaterialProperty.MP_ROUGHNESS)

    # 4) small emissive lift on foam so breakers / shore wash stay readable at distance
    glow_amt = scalar_param(m, 'FoamGlow', 0.22 if is_sea else 0.10, -820, 900)
    glow = expr(m, unreal.MaterialExpressionMultiply, -160, 840)
    MEL.connect_material_expressions(foam_a, '', glow, 'A')
    MEL.connect_material_expressions(glow_amt, '', glow, 'B')
    em = expr(m, unreal.MaterialExpressionMultiply, 40, 840)
    MEL.connect_material_expressions(glow, '', em, 'A')
    MEL.connect_material_expressions(foam_col, '', em, 'B')
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    sp = scalar_param(m, 'Specular', 0.5, -160, 960)
    MEL.connect_material_property(sp, '', unreal.MaterialProperty.MP_SPECULAR)

    # 5) Single Layer Water volume parameters
    scatter = vec_param(m, 'ScatteringCoefficients', scatter_def, -480, 1120)
    absorb = vec_param(m, 'AbsorptionCoefficients', absorb_def, -480, 1260)
    phase = scalar_param(m, 'PhaseG', phase_def, -480, 1400)
    behind = vec_param(m, 'ColorScaleBehindWater', (1.0, 1.0, 1.0, 1.0), -480, 1490)
    slw = expr(m, unreal.MaterialExpressionSingleLayerWaterMaterialOutput, 40, 1160)
    for pin, node, src_pin in (('ScatteringCoefficients', scatter, ''),
                               ('AbsorptionCoefficients', absorb, ''),
                               ('PhaseG', phase, ''),
                               ('ColorScaleBehindWater', behind, '')):
        try:
            MEL.connect_material_expressions(node, src_pin, slw, pin)
        except Exception as ex:
            log('%s connect %s: %s' % (asset_name, pin, ex))

    # 6) material switches
    try:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
        m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
        m.set_editor_property('two_sided', True)
    except Exception as ex:
        log('%s shading model: %s' % (asset_name, ex))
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
    log('%s rebuilt as Single Layer Water (mode=%s)' % (asset_name, mode))


def main():
    build_water('M_Sea', 'sea')
    build_water('M_OasisWater', 'oasis')


if __name__ == '__main__':
    main()
    log('DONE')
