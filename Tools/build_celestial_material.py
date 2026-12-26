"""Build M_FuelCelestial: post-process sun disc + moon disc + facing-sun screen vignette (P27).

Replaces the old HUD-painted flat circles (DrawCelestial drew stacked 2D discs that ignored terrain occlusion and
had no limb darkening / corona / lunar surface -> "太阳和月亮效果太假").

Material domain : Post Process, Before Bloom (same slot as M_FuelStars / M_HeatHaze)
Inputs (set per frame by AFuelWorld):
  CamFwd/CamRight/CamUp + TanH/TanV (camera basis), SunDir, MoonDir, SunColor, MoonColor,
  SunOcc, MoonOcc (weather / night visibility), MoonPhase (rad, 0 = full), SunVignette (0..1 facing-sun amount), T
Output: float4(rgb = celestial light (limb-darkened sun + granulation + corona, cratered phased moon + aureole),
               a   = screen vignette multiplier applied to scene colour when looking toward the sun)

Idempotent: creates / replaces /Game/FuelRace/Materials/M_FuelCelestial only.
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-CELESTIAL-MAT] ' + str(m))


def connect_any(src, dst, out_names, in_names, label):
    last = None
    for o in out_names:
        for i in in_names:
            try:
                MEL.connect_material_expressions(src, o, dst, i)
                return True
            except Exception as ex:  # noqa
                last = ex
    log('connect %s FAILED: %s' % (label, last))
    return False


CODE = r"""
float2 ndc = UV * 2.0 - 1.0;
float3 dir = normalize(Fwd + Right * (ndc.x * TanH) - Up * (ndc.y * TanV));
float skyM = saturate((D - 3000000.0) / 1000000.0);

// ---------- facing-sun screen vignette (elliptical, corner-weighted) ----------
float aspect = max(TanH / max(TanV, 0.01), 0.3);
float2 vq = float2(ndc.x * aspect, ndc.y) / sqrt(aspect * aspect + 1.0);
float vr = length(vq);
float vig = 1.0 - SunVignette * (0.56 * smoothstep(0.22, 1.0, vr) + 0.16 * smoothstep(0.72, 1.0, vr));
vig = max(vig, 0.18);

float3 light = float3(0.0, 0.0, 0.0);

// ---------- Sun: limb-darkened photosphere + granulation + layered corona ----------
float3 Sd = normalize(SunDir);
float angS = acos(clamp(dot(dir, Sd), -1.0, 1.0));
float lowSun = saturate(1.0 - Sd.z * 2.4);
float RS = 0.0155 + 0.0055 * lowSun;   // P27c: low sun reads larger through the haze
float rs = angS / RS;
float3 sunTint = SunColor * lerp(float3(1.0, 1.0, 1.0), float3(1.0, 0.56, 0.28), lowSun * 0.85);
float discGain = lerp(1.7, 1.55, lowSun);   // P27b: 20.0 clipped to a flat pure-white blob once bloom stacked on top
float coronaGain = lerp(0.80, 1.15, lowSun);
if (rs < 26.0 && SunOcc > 0.002)
{
    float mu = sqrt(saturate(1.0 - rs * rs));
    float disc = smoothstep(1.0, 0.955, rs);
    float limb = 0.42 + 0.58 * pow(mu, 0.55);
    float3 Rt = normalize(cross(Sd, float3(0.0, 0.0, 1.0)));
    float3 Ut = cross(Sd, Rt);
    float2 gq = float2(dot(dir, Rt), dot(dir, Ut)) / RS;
    float gran = 0.92 + 0.08 * sin(gq.x * 37.0 + T * 0.6) * sin(gq.y * 31.0 - T * 0.35)
                      + 0.04 * sin(gq.x * 83.0 - gq.y * 71.0);
    float e = max(rs - 1.0, 0.0);
    float fade = saturate((26.0 - rs) / 9.0); // soft cut-off so the halo never draws a ring
    float corona = (exp(-e * 3.4) * 0.62 + exp(-e * 0.90) * 0.085 + exp(-e * 0.24) * 0.014) * fade;
    light += sunTint * (disc * limb * gran * discGain + corona * (1.0 - disc) * coronaGain) * SunOcc;
    light += float3(0.42, 0.58, 0.95) * exp(-e * 0.30) * fade * 0.012 * SunOcc * lowSun;
}
// warm veiling glare over the whole screen when looking into the sun (P27b: was inside the rs<26 block -> the hard
// cut-off drew a giant 23 deg circle in the sky)
light += sunTint * SunVignette * exp(-vr * 3.4) * lerp(0.040, 0.060, lowSun) * SunOcc;

// ---------- Moon: phased sphere with maria / crater mottling, limb darkening, aureole ----------
float3 Md = normalize(MoonDir);
float angM = acos(clamp(dot(dir, Md), -1.0, 1.0));
float RM = 0.0150;
float rm = angM / RM;
if (rm < 16.0 && MoonOcc > 0.002)
{
    float3 Rv = normalize(cross(float3(0.0, 0.0, 1.0), Md));
    float3 Uv = cross(Md, Rv);
    float2 mp = float2(dot(dir, Rv), dot(dir, Uv)) / RM;
    float r2 = dot(mp, mp);
    float rl = sqrt(r2);
    float discM = smoothstep(1.0, 0.94, rl);
    float nz = sqrt(saturate(1.0 - r2));
    float3 n = normalize(Rv * mp.x + Uv * mp.y + Md * nz);
    float3 Ld = normalize(cos(MoonPhase) * Md + sin(MoonPhase) * Rv);
    float lam = dot(n, Ld);
    float lit = smoothstep(-0.05, 0.28, lam);
    float m1 = sin(mp.x * 3.1 + 1.3) * sin(mp.y * 2.7 - 0.4);
    float m2 = sin(mp.x * 6.9 - mp.y * 5.3 + 2.1) * sin(mp.x *2.3 + mp.y * 8.1 + 0.7);
    float m3 = sin(mp.x * 13.1 + mp.y * 11.7 - 1.4);
    float maria = saturate(0.80 + 0.17 * m1 + 0.12 * m2 + 0.05 * m3);
    float limbM = 0.55 + 0.45 * pow(nz, 0.42);
    float3 mc = MoonColor * (0.38 + 0.62 * maria) * limbM;
    float e2 = max(rm - 1.0, 0.0);
    float halo = exp(-e2 * 2.2) * 0.14 + exp(-e2 * 0.55) * 0.024;
    // P27b: 2.80 saturated to a featureless white coin at night (exposure is high after dark) -> 1.0 keeps the
    // maria / terminator readable at full MoonOcc
    light += mc * discM * lit * 1.00 * MoonOcc;
    light += mc * discM * (1.0 - lit) * 0.022 * MoonOcc;            // earthshine on the dark limb
    light += MoonColor * halo * (1.0 - discM) * 0.55 * MoonOcc;     // aureole
    light += float3(0.55, 0.68, 1.0) * exp(-e2 * 0.45) * 0.014 * MoonOcc * (1.0 - discM);
}

return float4(light * skyM, vig);
"""


def build():
    path = BASE + '/Materials/M_FuelCelestial'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_FuelCelestial', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('material_domain', unreal.MaterialDomain.MD_POST_PROCESS)
    mat.set_editor_property('blendable_location', unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_BLOOM)
    log('domain=%s blendable=%s' % (mat.get_editor_property('material_domain'), mat.get_editor_property('blendable_location')))

    def expr(cls, x, y):
        return MEL.create_material_expression(mat, cls, x, y)

    sp = expr(unreal.MaterialExpressionScreenPosition, -1900, -520)
    tm = expr(unreal.MaterialExpressionTime, -1900, -360)
    sd = expr(unreal.MaterialExpressionSceneTexture, -1900, -240)
    sd.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_SCENE_DEPTH)

    def sparam(name, val, y):
        e = expr(unreal.MaterialExpressionScalarParameter, -1900, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', val)
        return e

    def vparam(name, rgb, y):
        e = expr(unreal.MaterialExpressionVectorParameter, -1900, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
        return e

    p_tanh = sparam('TanH', 1.3, 20)
    p_tanv = sparam('TanV', 0.75, 120)
    p_sunocc = sparam('SunOcc', 1.0, 220)
    p_moonocc = sparam('MoonOcc', 0.0, 320)
    p_phase = sparam('MoonPhase', 0.6, 420)
    p_vig = sparam('SunVignette', 0.0, 520)
    p_fwd = vparam('CamFwd', (1.0, 0.0, 0.0), 640)
    p_right = vparam('CamRight', (0.0, 1.0, 0.0), 830)
    p_up = vparam('CamUp', (0.0, 0.0, 1.0), 1020)
    p_sundir = vparam('SunDir', (0.0, 0.5, 0.8), 1210)
    p_moondir = vparam('MoonDir', (0.3, 0.2, 0.9), 1400)
    p_suncol = vparam('SunColor', (1.0, 0.95, 0.88), 1590)
    p_mooncol = vparam('MoonColor', (0.84, 0.90, 1.0), 1780)

    cu = expr(unreal.MaterialExpressionCustom, -1300, -200)
    cu.set_editor_property('description', 'CelestialSunMoon')
    cu.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    names = ('UV', 'T', 'D', 'Fwd', 'Right', 'Up', 'TanH', 'TanV', 'SunDir', 'MoonDir', 'SunColor',
             'MoonColor', 'SunOcc', 'MoonOcc', 'MoonPhase', 'SunVignette')
    ins = []
    for nm in names:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ins.append(ci)
    cu.set_editor_property('inputs', ins)
    cu.set_editor_property('code', CODE)

    connect_any(sp, cu, ['ViewportUV', ''], ['UV'], 'sp->UV')
    connect_any(tm, cu, [''], ['T'], 'time->T')
    connect_any(sd, cu, ['Color', ''], ['D'], 'depth->D')
    connect_any(p_tanh, cu, [''], ['TanH'], 'tanh')
    connect_any(p_tanv, cu, [''], ['TanV'], 'tanv')
    connect_any(p_sunocc, cu, [''], ['SunOcc'], 'sunocc')
    connect_any(p_moonocc, cu, [''], ['MoonOcc'], 'moonocc')
    connect_any(p_phase, cu, [''], ['MoonPhase'], 'phase')
    connect_any(p_vig, cu, [''], ['SunVignette'], 'vig')
    for nm, p in (('Fwd', p_fwd), ('Right', p_right), ('Up', p_up), ('SunDir', p_sundir), ('MoonDir', p_moondir),
                  ('SunColor', p_suncol), ('MoonColor', p_mooncol)):
        connect_any(p, cu, ['RGBA', 'RGB', ''], [nm], nm)

    sc = expr(unreal.MaterialExpressionSceneTexture, -420, -420)
    sc.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    sc.set_editor_property('filtered', True)
    connect_any(sp, sc, ['ViewportUV', ''], ['UVs', 'UV'], 'sp->scene.UVs')

    # scene rgb
    mk = expr(unreal.MaterialExpressionComponentMask, -420, -560)
    mk.set_editor_property('r', True)
    mk.set_editor_property('g', True)
    mk.set_editor_property('b', True)
    mk.set_editor_property('a', False)
    connect_any(sc, mk, ['Color', ''], ['', 'Input'], 'scene->mask')
    # light rgb (mask A=0..2)
    lk = expr(unreal.MaterialExpressionComponentMask, -420, -280)
    lk.set_editor_property('r', True)
    lk.set_editor_property('g', True)
    lk.set_editor_property('b', True)
    lk.set_editor_property('a', False)
    connect_any(cu, lk, [''], ['', 'Input'], 'cel->maskrgb')
    # vignette alpha
    vk = expr(unreal.MaterialExpressionComponentMask, -420, -120)
    vk.set_editor_property('r', False)
    vk.set_editor_property('g', False)
    vk.set_editor_property('b', False)
    vk.set_editor_property('a', True)
    connect_any(cu, vk, [''], ['', 'Input'], 'cel->maska')
    # broadcast vig to rgb: float3(vig, vig, vig)
    vv = expr(unreal.MaterialExpressionAppendVector, -240, -40)
    vvv = expr(unreal.MaterialExpressionAppendVector, -100, -40)
    connect_any(vk, vv, [''], ['A'], 'vig->vv.A')
    connect_any(vk, vv, [''], ['B'], 'vig->vv.B')
    connect_any(vv, vvv, [''], ['A'], 'vv->vvv.A')
    connect_any(vk, vvv, [''], ['B'], 'vig->vvv.B')
    mv = expr(unreal.MaterialExpressionMultiply, -240, -420)
    connect_any(mk, mv, [''], ['A'], 'scene->mul.A')
    connect_any(vvv, mv, [''], ['B'], 'vig3->mul.B')
    ad = expr(unreal.MaterialExpressionAdd, -60, -420)
    connect_any(mv, ad, [''], ['A'], 'scene*vig->add.A')
    connect_any(lk, ad, [''], ['B'], 'light->add.B')
    MEL.connect_material_property(ad, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:160])
    EAL.save_loaded_asset(mat)
    log('MAT M_FuelCelestial built + saved')


try:
    build()
except Exception as ex:  # noqa
    import traceback
    log('BUILD FAILED: ' + str(ex))
    log(traceback.format_exc())