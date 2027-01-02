"""P98: rebuild M_Sea (Red Sea ocean) and M_OasisWater (desert oasis ponds) as physically based
Single Layer Water materials with texture-driven organic detail.

  * engine Single Layer Water shading: real water absorption / in-scattering, sky + sun reflections,
    refraction of the terrain behind the surface;
  * animated multi-scale analytic wave normals + T_WaterNoise_N detail normal (world-space tangent,
    respects ProceduralMeshComponent tangent basis);
  * T_WaterNoise mask texture (R=algae scum mats, G=duckweed clumps, B=foam breakup, A=macro):
      - Sea: broken, wind-rowed whitecaps / shore wash / dark floating-weed streaks near the coast;
        deep Red Sea blue-teal palette, no uniform repeating foam lines.
      - Oasis ponds (desert water, deliberately NOT clean): turbid green-brown body, thick algae scum
        sheets, yellow-green bloom streaks, duckweed speckle clusters, muddy silt film at the bank
        (no pristine white foam ring, no emissive glow).

Prereq: Tools/build_pond_plants.py imported T_WaterNoise / T_WaterNoise_N.
Run: UE_EDITOR_CMD ... -run=pythonscript -script=Tools/build_sea_material.py -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
MAT_DIR = BASE + '/Materials'
TEX_DIR = BASE + '/Textures'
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
        ok = MEL.connect_material_expressions(node, pin, c, nm)
        if not ok:
            log('connect FAILED %s' % nm)
    return c


def mask(mat, src, r, g, b, a, x, y, src_pin=''):
    m = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property('r', r)
    m.set_editor_property('g', g)
    m.set_editor_property('b', b)
    m.set_editor_property('a', a)
    MEL.connect_material_expressions(src, src_pin, m, '')
    return m


# ── 世界空间解析波浪法线 + 细节法线贴图扰动 ──
WAVE_HLSL = r'''
float2 p = P.xy * 0.01 * Scale;          // metres * wave scale
float t = T * Speed;
float2 g = float2(0, 0);
// analytic swell / chop: dir, wavenumber, amplitude, angular speed
float2 d1 = float2(0.83, 0.55);  float k1 = 0.105; g += d1 * (0.34 * k1 * cos(dot(p, d1) * k1 + t * 0.82));
float2 d2 = float2(-0.36, 0.93); float k2 = 0.23;  g += d2 * (0.20 * k2 * cos(dot(p, d2) * k2 + t * 1.05));
float2 d3 = float2(0.62, -0.78); float k3 = 0.52;  g += d3 * (0.095 * k3 * cos(dot(p, d3) * k3 + t * 1.38));
float2 d4 = float2(-0.91, -0.41);float k4 = 1.13;  g += d4 * (0.045 * k4 * cos(dot(p, d4) * k4 + t * 1.92));
float2 d5 = float2(0.21, 0.97);  float k5 = 2.35;  g += d5 * (0.020 * k5 * cos(dot(p, d5) * k5 + t * 2.65));
float2 d6 = float2(0.73, 0.68);  float k6 = 4.10;  g += d6 * (0.0085 * k6 * cos(dot(p, d6) * k6 + t * 3.35));
float2 d7 = float2(0.97, -0.24); float k7 = 0.052; g += d7 * (0.55 * k7 * cos(dot(p, d7) * k7 + t * 0.55));
// detail normal map: two scales, slow drift; pond is calm so ripple detail dominates
float2 wm = P.xy * 0.0001;               // metres
float2 uvA = wm * 0.085 + float2(t * 0.014, t * 0.009);
float2 uvB = wm * 0.243 + float2(-t * 0.021, t * 0.015);
float2 tnA = Texture2DSample(WaterNormal, WaterNormalSampler, uvA).rg * 2.0 - 1.0;
float2 tnB = Texture2DSample(WaterNormal, WaterNormalSampler, uvB).rg * 2.0 - 1.0;
float nK = (Mode < 0.5) ? 1.0 : 0.62;
float2 nxy = float2(tnA.x, -tnA.y) * 0.62 * nK + float2(tnB.x, -tnB.y) * 0.40 * nK;
float2 grad = -g * Strength + nxy * NoiseStrength;
return normalize(float3(grad.x, grad.y, 1.0));
'''

# ── 水面颜色 + 藻类/浮萍覆盖 + 泡沫：输出 rgb=基色，a=表面覆盖量（驱动粗糙度/微弱泡沫亮） ──
SURFACE_HLSL = r'''
float2 p = P.xy * 0.01;
float t = T;
float2 wUV = P.xy * 0.0001;             // world metres
float foam = 0.0;
float matCover = 0.0;
float3 c = Shallow.rgb;
if (Mode < 0.5)
{
    // ---- Red Sea ocean: DIST = shore distance / 16 km (VertexColor.A) ----
    float s = DIST * 16.0;
    float4 m1 = Texture2DSample(WaterNoise, WaterNoiseSampler, wUV * 0.021 + float2(t * 0.0007, t * 0.0004));
    float4 m2 = Texture2DSample(WaterNoise, WaterNoiseSampler, wUV * 0.073 + float2(-t * 0.0011, t * 0.0008));
    float4 m3 = Texture2DSample(WaterNoise, WaterNoiseSampler, wUV * 0.0045 + float2(t * 0.0002, -t * 0.00015));
    float wave = sin(p.x * 0.013 + p.y * 0.011 + t * 1.25) * 0.5 + sin(p.x * 0.031 - p.y * 0.027 - t * 1.85) * 0.35;
    float breakup = saturate(m1.b * 0.55 + m2.b * 0.45);
    float breakup2 = smoothstep(0.24, 0.80, breakup);
    // slim shore wash, broken by noise (no uniform white ribbon along the coast)
    float wash = (1.0 - smoothstep(0.0, 0.085 + 0.020 * wave, s)) * (0.45 + 0.55 * breakup2);
    float b1 = exp(-pow((s - 0.20 - 0.035 * wave) / 0.052, 2.0)) * smoothstep(0.25, 0.78, breakup + 0.22 * wave);
    float b2 = exp(-pow((s - 0.46 - 0.065 * wave) / 0.085, 2.0)) * smoothstep(0.30, 0.82, breakup * 0.75 + m1.b * 0.35);
    float b3 = exp(-pow((s - 0.95 - 0.11 * wave) / 0.20, 2.0)) * 0.24 * smoothstep(0.42, 0.82, breakup);
    float windrows = smoothstep(0.72, 0.90, m2.b * 0.55 + m3.b * 0.45) * smoothstep(0.35, 0.9, s) * 0.22;
    foam = saturate(wash * 0.90 + b1 * 0.75 + b2 * 0.42 + b3 + windrows);
    float shelf = 1.0 - smoothstep(0.0, 1.35, s);
    c = lerp(Deep.rgb, Shallow.rgb, shelf * (0.82 + 0.18 * m3.a));
    float swirl = 0.5 + 0.5 * sin(p.x * 0.0021 + sin(p.y * 0.0027) * 1.7 + p.y * 0.0013 + t * 0.02);
    c *= 0.86 + 0.16 * swirl + 0.18 * (m3.a - 0.5);
    // dark weed / reef streaks in the shallow coastal shelf
    float weed = smoothstep(0.70, 0.88, m1.r * 0.65 + m2.r * 0.35) * (1.0 - smoothstep(0.15, 1.1, s));
    c = lerp(c, float3(0.018, 0.036, 0.020), weed * 0.55);
    matCover = saturate(weed * 0.45 + foam * 0.35);
}
else
{
    // ---- Oasis pond: DIST = 0 at the bank .. 1 at the pond centre ----
    float depth = saturate(DIST);
    float4 m1 = Texture2DSample(WaterNoise, WaterNoiseSampler, wUV * 0.36 + float2(t * 0.0012, t * 0.0008));
    float4 m2 = Texture2DSample(WaterNoise, WaterNoiseSampler, wUV * 1.15 + float2(-t * 0.0020, t * 0.0013));
    float4 m3 = Texture2DSample(WaterNoise, WaterNoiseSampler, wUV * 0.11 + float2(t * 0.0004, -t * 0.0003));
    float rip = sin(p.x * 2.1 + p.y * 1.7 + t * 1.4) * 0.5 + sin(p.x * 3.7 - p.y * 2.9 - t * 1.9) * 0.35;
    // turbid green-brown body (desert water is never a clean cyan mirror)
    c = lerp(Shallow.rgb, Deep.rgb, smoothstep(0.05, 0.80, depth));
    c *= 0.82 + 0.25 * m3.a;
    // algae scum mats: large soft sheets, denser near banks / shallow shelves
    float scumEdge = smoothstep(0.06, 0.42, 1.0 - depth);
    float scumN = m1.r * (0.72 + 0.28 * m2.r) + 0.12 * m3.a + 0.10 * scumEdge;
    float scum = smoothstep(0.26, 0.64, scumN);
    float scumCore = smoothstep(0.54, 0.86, scumN);
    // duckweed speckle clusters drifting on the surface
    float duck = smoothstep(0.40, 0.72, m2.g * 0.65 + m1.g * 0.35 + 0.10 * m3.r) * smoothstep(0.28, 0.60, m1.a);
    // yellow-green algal bloom streaks
    float bloom = smoothstep(0.55, 0.82, m1.r * 0.50 + m2.r * 0.30 + m3.a * 0.25) * (0.35 + 0.65 * smoothstep(0.35, 0.75, depth));
    // P98b: darker, muddier algae palette (olive-brown mats, restrained yellow-green bloom)
    float3 scumCol = lerp(float3(0.016, 0.024, 0.008), float3(0.058, 0.074, 0.020), m2.r);
    float3 duckCol = lerp(float3(0.055, 0.105, 0.020), float3(0.115, 0.150, 0.038), m1.g);
    float3 bloomCol = float3(0.095, 0.105, 0.032) * (0.75 + 0.40 * m2.a);
    c = lerp(c, scumCol, scum * 0.88);
    c = lerp(c, bloomCol, bloom * 0.38 * (0.35 + 0.65 * scum));
    c = lerp(c, duckCol, duck * 0.90);
    // muddy silt / old algae film at the eroded bank (dark brown-green sludge, NOT white foam)
    float bank = 1.0 - smoothstep(0.015, 0.275 + 0.05 * rip, depth);
    float bankN = 0.50 + 0.50 * smoothstep(0.30, 0.78, m2.b);
    float bankScum = bank * bankN;
    c = lerp(c, float3(0.042, 0.038, 0.019), bankScum * 0.90);
    float foamBank = saturate(bankScum * 0.95 + duck * 0.22 + scumCore * 0.12);
    foam = foamBank;
    matCover = saturate(scum * 0.82 + duck * 0.92 + bloom * 0.55 + bankScum * 0.85);
}
foam = saturate(foam * FoamAmount);
c = lerp(c, Foam.rgb, foam * 0.42);
return float4(c, matCover);
'''


def tex_obj_param(mat, name, tex, sampler, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureObjectParameter, x, y)
    e.set_editor_property('parameter_name', name)
    if tex:
        e.set_editor_property('texture', tex)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler_type %s: %s' % (name, ex))
    return e


def build_water(asset_name, mode):
    path = MAT_DIR + '/' + asset_name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset(asset_name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    is_sea = mode == 'sea'

    noise_tex = EAL.load_asset(TEX_DIR + '/T_WaterNoise')
    normal_tex = EAL.load_asset(TEX_DIR + '/T_WaterNoise_N')
    if not noise_tex or not normal_tex:
        log('WARNING missing water noise textures (run Tools/build_pond_plants.py first)')

    vc = expr(m, unreal.MaterialExpressionVertexColor, -1500, -220)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, -1500, 320)
    tm = expr(m, unreal.MaterialExpressionTime, -1500, 480)

    wave_strength = scalar_param(m, 'WaveStrength', 1.35 if is_sea else 0.50, -1500, 620)
    wave_scale = scalar_param(m, 'WaveScale', 1.0 if is_sea else 2.6, -1500, 710)
    wave_speed = scalar_param(m, 'WaveSpeed', 1.0 if is_sea else 0.45, -1500, 800)
    foam_amount = scalar_param(m, 'FoamAmount', 0.95 if is_sea else 0.90, -1500, 890)
    noise_strength = scalar_param(m, 'NoiseStrength', 0.95 if is_sea else 0.70, -1500, 1060)
    mode_const = const(m, 0.0 if is_sea else 1.0, -1500, 980)

    if is_sea:
        shallow_def = (0.016, 0.135, 0.155, 1.0)
        deep_def = (0.004, 0.030, 0.090, 1.0)
        foam_def = (0.80, 0.86, 0.84, 1.0)
        scatter_def = (0.0018, 0.0060, 0.0085, 1.0)
        absorb_def = (0.0032, 0.0011, 0.00055, 1.0)
        behind_def = (0.50, 0.72, 0.80, 1.0)
        rough_def = 0.085
        foam_rough_def = 0.55
        phase_def = 0.42
        glow_def = 0.10
        spec_def = 0.50
    else:
        # turbid, tannin/algae-stained desert pond water (dark olive-brown, opaque)
        shallow_def = (0.042, 0.048, 0.020, 1.0)
        deep_def = (0.009, 0.014, 0.006, 1.0)
        foam_def = (0.16, 0.15, 0.075, 1.0)
        scatter_def = (0.2600, 0.3100, 0.1200, 1.0)
        absorb_def = (6.0000, 5.0000, 4.2000, 1.0)
        behind_def = (0.10, 0.12, 0.06, 1.0)
        rough_def = 0.24
        foam_rough_def = 0.66
        phase_def = 0.25
        glow_def = 0.0
        spec_def = 0.22

    shallow = vec_param(m, 'ShallowColor', shallow_def, -1500, -100)
    deep = vec_param(m, 'DeepColor', deep_def, -1500, 40)
    foam_col = vec_param(m, 'FoamColor', foam_def, -1500, 180)

    noise_obj = tex_obj_param(m, 'WaterNoise', noise_tex, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -1500, 1150)
    normal_obj = tex_obj_param(m, 'WaterNormal', normal_tex, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1500, 1260)

    # 1) world-space wave normal + detail normal map
    n_ws = add_custom(m, WAVE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      ['P', 'T', 'Strength', 'Scale', 'Speed', 'Mode', 'NoiseStrength', 'WaterNormal'],
                      [('P', wp, ''), ('T', tm, ''), ('Strength', wave_strength, ''), ('Scale', wave_scale, ''),
                       ('Speed', wave_speed, ''), ('Mode', mode_const, ''), ('NoiseStrength', noise_strength, ''),
                       ('WaterNormal', normal_obj, '')],
                      -900, 420)
    # World -> Tangent (sea / pond mesh tangents are explicit +X, +Y = world X, Y)
    n_ts = expr(m, unreal.MaterialExpressionTransform, -520, 420)
    try:
        n_ts.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        n_ts.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    except Exception as ex:
        log('normal transform props: %s' % ex)
    MEL.connect_material_expressions(n_ws, '', n_ts, '')
    MEL.connect_material_property(n_ts, '', unreal.MaterialProperty.MP_NORMAL)

    # 2) surface colour + algae/foam coverage
    surf = add_custom(m, SURFACE_HLSL, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
                      ['P', 'T', 'DIST', 'Shallow', 'Deep', 'Foam', 'FoamAmount', 'Mode', 'WaterNoise'],
                      [('P', wp, ''), ('T', tm, ''), ('DIST', vc, 'A'), ('Shallow', shallow, ''), ('Deep', deep, ''),
                       ('Foam', foam_col, ''), ('FoamAmount', foam_amount, ''), ('Mode', mode_const, ''),
                       ('WaterNoise', noise_obj, '')],
                      -900, -40)
    base_rgb = mask(m, surf, True, True, True, False, -480, -120)
    cover_a = mask(m, surf, False, False, False, True, -480, 30)
    MEL.connect_material_property(base_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # 3) roughness: water -> rough algae mats / foam
    water_rough = scalar_param(m, 'WaterRoughness', rough_def, -820, 720)
    foam_rough = scalar_param(m, 'FoamRoughness', foam_rough_def, -820, 810)
    rg = expr(m, unreal.MaterialExpressionLinearInterpolate, -160, 620)
    MEL.connect_material_expressions(water_rough, '', rg, 'A')
    MEL.connect_material_expressions(foam_rough, '', rg, 'B')
    MEL.connect_material_expressions(cover_a, '', rg, 'Alpha')
    MEL.connect_material_property(rg, '', unreal.MaterialProperty.MP_ROUGHNESS)

    # 4) tiny emissive lift on sea foam only (pond FoamGlow = 0)
    glow_amt = scalar_param(m, 'FoamGlow', glow_def, -820, 900)
    glow = expr(m, unreal.MaterialExpressionMultiply, -160, 840)
    MEL.connect_material_expressions(cover_a, '', glow, 'A')
    MEL.connect_material_expressions(glow_amt, '', glow, 'B')
    em = expr(m, unreal.MaterialExpressionMultiply, 40, 840)
    MEL.connect_material_expressions(glow, '', em, 'A')
    MEL.connect_material_expressions(foam_col, '', em, 'B')
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    sp = scalar_param(m, 'Specular', spec_def, -160, 960)
    MEL.connect_material_property(sp, '', unreal.MaterialProperty.MP_SPECULAR)

    # 5) Single Layer Water volume parameters
    scatter = vec_param(m, 'ScatteringCoefficients', scatter_def, -480, 1120)
    absorb = vec_param(m, 'AbsorptionCoefficients', absorb_def, -480, 1260)
    phase = scalar_param(m, 'PhaseG', phase_def, -480, 1400)
    behind = vec_param(m, 'ColorScaleBehindWater', behind_def, -480, 1490)
    slw = expr(m, unreal.MaterialExpressionSingleLayerWaterMaterialOutput, 40, 1160)
    for pin, node, src_pin in (('ScatteringCoefficients', scatter, ''),
                               ('AbsorptionCoefficients', absorb, ''),
                               ('PhaseG', phase, ''),
                               ('ColorScaleBehindWater', behind, '')):
        try:
            ok = MEL.connect_material_expressions(node, src_pin, slw, pin)
            if not ok:
                log('%s SLW connect FAILED for %s (names=%s)' % (asset_name, pin, list(MEL.get_material_expression_input_names(slw))))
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
    log('%s rebuilt as P98 Single Layer Water (mode=%s)' % (asset_name, mode))


def main():
    build_water('M_Sea', 'sea')
    build_water('M_OasisWater', 'oasis')


if __name__ == '__main__':
    main()
    log('DONE')
