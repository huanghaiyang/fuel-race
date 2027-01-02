"""P102: build M_FuelMountains - heightfield-raymarched distant mountain range (post-process blendable).

Material domain : Post Process
Blendable loc.  : Scene Color Before Bloom (same linear slot as M_HeatHaze / M_FuelStars / M_FuelCelestial, added LAST
                  so the range is composited over the sky and occludes sun / stars behind its silhouette)
Graph           : SceneDepth true-sky mask + camera basis (CamFwd/CamRight/CamUp/TanH/TanV written each frame by
                  AFuelWorld::UpdateParticles) -> world-space view ray -> Custom HLSL "DistantMountains":
   1) height-field sphere tracing along the ray with a distance-scaled floor (0.0018 * dist) and a 0.40x conservative
      near-field probe; sign change outside->inside then FIVE bisection steps lock the first hit to 1/32 of a step;
      rays rising above the highest summit exit early (sky early-out); the march starts at the exit point of the
      playable square so only the 20..47 km mountain belt is sampled (about 30 height taps per sky pixel);
   2) the heightfield itself (Tools/gen_sinai_mountains.py) was built with a 256x256 periodic lattice table, 5 rotated
      Value-Noise octaves + derivative erosion (steep slopes lose high-frequency weight -> eroded ridges);
   3) on hit: 9-tap height-difference normal (centre + 8 neighbours), world-space folded strata (3-D-ish warped beds,
      sandstone / red-brown / pale limestone palette), altitude + slope (nor.z) driven snow on gentle high slopes with
      exposed cliff rock, and a 10-step soft shadow ray toward the sun;
   4) shade with sun + sky/ground ambient, then composite over the scene colour using the real sky pixel as the
      atmospheric-haze colour, attenuated by exp(-dist * HazeK * low-altitude boost) and a warm forward-scatter term.
Scalar params   : AltScale (max height m), SnowLine (0..1), SnowAmt, HazeK (extinction /km), Bright, Daylight, WeatherVis
Vector params   : CamPos, SunDir, SunColor, HazeColor, CamFwd, CamRight, CamUp
Texture param   : MountainTex (T_SinaiMountainHeight, TC_MASKS linear; R = altitude, G/B = baked normal XY, A = tone)

Idempotent: creates / replaces /Game/FuelRace/Materials/M_FuelMountains only.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/build_mountains_material.py -unattended -nosplash -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-MTN-MAT] ' + str(m))


def connect_any(src, dst, out_names, in_names, label):
    last = None
    for o in out_names:
        for i in in_names:
            try:
                MEL.connect_material_expressions(src, o, dst, i)
                log('connect %s: out=%r in=%r ok' % (label, o, i))
                return True
            except Exception as ex:  # noqa
                last = ex
    log('connect %s FAILED: %s' % (label, last))
    return False


PREAMBLE = r"""
float FRM_Hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float FRM_VNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float a = FRM_Hash21(i);
    float b = FRM_Hash21(i + float2(1.0, 0.0));
    float c = FRM_Hash21(i + float2(0.0, 1.0));
    float d = FRM_Hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float FRM_FBM3(float2 p)
{
    float s = 0.0;
    float a = 0.55;
    s += a * FRM_VNoise(p);
    p = float2(p.x * 0.80 - p.y * 0.60, p.x * 0.60 + p.y * 0.80) * 2.03 + float2(13.7, 5.1);
    a *= 0.5;
    s += a * FRM_VNoise(p);
    p = float2(p.x * 0.36 + p.y * 0.93, -p.x * 0.93 + p.y * 0.36) * 2.11 + float2(4.3, 17.9);
    a *= 0.5;
    s += a * FRM_VNoise(p);
    return s / 0.9625;
}

// baked distant heightfield: 96 km square centred on the 40 km map, local metres -> texture-UV, clamped outside
float2 FRM_UV(float2 wm)
{
    return float2((wm.x + 48000.0) / 96000.0, (48000.0 - wm.y) / 96000.0);
}

// Altitude lives in R as a normalised float (BC7, 8-bit linear); G = regional tone.
// Normals are taken by the shader from this channel with a wide two-radius difference, which is smooth
// enough once the texture is BC7 (the old TC_MASKS build was BC1 with 5-bit endpoint quantisation).
float FRM_DecodeH(float4 t, float altScale)
{
    return t.r * altScale;
}

float FRM_SampleH(Texture2D Tex, SamplerState Samp, float2 wm, float altScale)
{
    float2 uv = FRM_UV(wm);
    float inside = step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(uv.y, 1.0);
    float4 t = Texture2DSampleLevel(Tex, Samp, saturate(uv), 0);
    return FRM_DecodeH(t, altScale) * inside;
}
"""

CODE = r"""
float2 ndc = UV * 2.0 - 1.0;
float3 dir = normalize(Fwd + Right * (ndc.x * TanH) - Up * (ndc.y * TanV));

// only true sky pixels (real terrain, sea and horizon skirt keep their pixels; 120 km+ = sky in this project)
float skyM = saturate((D - 12000000.0) / 2000000.0);
if (skyM <= 0.001 || WeatherVis <= 0.001 || dir.z < -0.05) return SceneCol;

// map-local metres: (CamPos.x - 2,200,000 cm) * 0.01, CamPos.y * 0.01, CamPos.z * 0.01 -> (lx, ly, z) metres
float3 ro = float3((CamPos.x - 2200000.0) * 0.01, CamPos.y * 0.01, CamPos.z * 0.01);
float3 sd = normalize(SunDir);
float sunUp = saturate(sd.z * 8.0 + 0.04);

// ---------------------------------------------------------------------------------------------------------
// 1) heightfield march: start where the view ray leaves the 40 km playable square (the mountain belt starts
//    just outside it), step with a stride that grows with distance, distance-scaled floor 0.0018*dist,
//    sky early-out above the highest summit, then 5 bisection steps to lock the first crossing to 1/32 step.
// ---------------------------------------------------------------------------------------------------------
float2 ad = abs(dir.xy);
float2 tAxis = float2(1.0e9, 1.0e9);
if (ad.x > 0.0005) tAxis.x = (sign(dir.x) * 20150.0 - ro.x) / dir.x;
if (ad.y > 0.0005) tAxis.y = (sign(dir.y) * 20150.0 - ro.y) / dir.y;
float tExit = min(tAxis.x, tAxis.y);
// no per-pixel start jitter: the baked height is bilinearly interpolated and 5 bisections already give sub-50 m
// precision, while a 260 m jitter shifted snow/strata phases per pixel and read as speckle after TSR.
float t = clamp(tExit - 350.0, 250.0, 46000.0);
float tPrev = t - 260.0;
float HCap = AltScale * 1.03;
bool hit = false;
float tHit = 0.0;
const int MARCH_STEPS = 44;
for (int i = 0; i < MARCH_STEPS; i++)
{
    float2 wm = ro.xy + dir.xy * t;
    float hgt = FRM_SampleH(MTex, MTexSampler, wm, AltScale);
    float eps = 0.0018 * t;
    float hTest = hgt + eps;
    // near-field 0.40x conservative probe (lesson): a slightly lowered mountain near the camera cannot be tunnelled
    if (t - tExit < 1800.0) hTest *= 0.40;
    float rayz = ro.z + dir.z * t;
    if (rayz <= hTest)
    {
        float a = tPrev;
        float b = t;
        for (int k = 0; k < 5; k++)
        {
            float m = 0.5 * (a + b);
            float2 wmM = ro.xy + dir.xy * m;
            float hM = FRM_SampleH(MTex, MTexSampler, wmM, AltScale) + 0.0018 * m;
            if (ro.z + dir.z * m > hM) a = m; else b = m;
        }
        tHit = 0.5 * (a + b);
        hit = true;
        break;
    }
    if (dir.z > 0.0 && rayz > HCap) break;       // sky early-out: every future sample is higher than any summit
    if (rayz < -120.0) break;                     // fell far below sea level -> nothing to hit
    tPrev = t;
    float dt = 420.0 + t * 0.030;                 // ~30 taps across 20..47 km, 31 m resolution after 5 bisections
    t += dt;
    if (t > 47200.0) break;
}
if (!hit) return SceneCol;

float2 wm = ro.xy + dir.xy * tHit;
float2 uvC = saturate(FRM_UV(wm));
float4 hTex = Texture2DSampleLevel(MTex, MTexSampler, uvC, 0);
float hC = FRM_DecodeH(hTex, AltScale);
// Shading altitude comes from the continuous ray height at the hit point (ro.z + dir.z * tHit) instead of
// the 8-bit texel: strata / snow masks then have no 14 m terraces and no patches where the byte rounded.
float hRay = max(ro.z + dir.z * tHit, 1.0);
float3 P = float3(wm, hRay);

// ---------------------------------------------------------------------------------------------------------
// 2) 9-tap two-radius height-difference normal taken from the 16-bit packed height (+/-1 and +/-3 texels,
//    0.55 / 0.45 blend, texel = 93.75 m) -> a smooth 190 m-scale shading normal with no compression blocks.
// ---------------------------------------------------------------------------------------------------------
const float TX = 1.0 / 1024.0;
const float TXM = 93.75;
float4 tL1 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2(-TX, 0.0)), 0);
float4 tR1 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2( TX, 0.0)), 0);
float4 tD1 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2(0.0,  TX)), 0);   // +v = south = -y
float4 tU1 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2(0.0, -TX)), 0);
float4 tL3 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2(-3.0 * TX, 0.0)), 0);
float4 tR3 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2( 3.0 * TX, 0.0)), 0);
float4 tD3 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2(0.0,  3.0 * TX)), 0);
float4 tU3 = Texture2DSampleLevel(MTex, MTexSampler, saturate(uvC + float2(0.0, -3.0 * TX)), 0);
float gx1 = (FRM_DecodeH(tR1, AltScale) - FRM_DecodeH(tL1, AltScale)) / (2.0 * TXM);
float gx3 = (FRM_DecodeH(tR3, AltScale) - FRM_DecodeH(tL3, AltScale)) / (6.0 * TXM);
float gy1 = (FRM_DecodeH(tU1, AltScale) - FRM_DecodeH(tD1, AltScale)) / (2.0 * TXM);
float gy3 = (FRM_DecodeH(tU3, AltScale) - FRM_DecodeH(tD3, AltScale)) / (6.0 * TXM);
float dHdx = 0.55 * gx1 + 0.45 * gx3;
float dHdy = 0.55 * gy1 + 0.45 * gy3;
float3 n = normalize(float3(-dHdx, -dHdy, 1.0));
float toneMix = hTex.g;
float detailFade = saturate(1.0 - (tHit - 18000.0) / 26000.0);   // fade sub-pixel strata noise with distance

// ---------------------------------------------------------------------------------------------------------
// 3) soft shadow: march 10 heightfield taps toward the sun; min(k * clearance / dist) gives a penumbra
// ---------------------------------------------------------------------------------------------------------
float shadow = 1.0;
if (sd.z > 0.01)
{
    float st = 150.0;
    for (int s = 0; s < 10; s++)
    {
        st *= 1.60;
        float3 sp = P + sd * st;
        float hs = FRM_SampleH(MTex, MTexSampler, sp.xy, AltScale);
        float clear = sp.z - hs - 0.0018 * tHit;
        shadow = min(shadow, clamp(14.0 * clear / st, 0.0, 1.0));
        if (shadow < 0.02) break;
    }
    shadow = saturate(shadow);
}

// ---------------------------------------------------------------------------------------------------------
// 4) world-space 3-D folded strata (sandstone / red-brown / pale limestone beds) + slope snow + exposed rock
// ---------------------------------------------------------------------------------------------------------
float warp = 240.0 * sin(P.x * 0.00013 + P.y * 0.00011 + 0.8) + 190.0 * (FRM_FBM3(P.xy * 0.00019) - 0.5);
float zc = (P.z + warp) / 240.0;
float fineN = FRM_VNoise(float2(zc * 3.3, 4.2 + zc * 0.3));
fineN = lerp(0.5, fineN, detailFade);
float bedTone = FRM_VNoise(float2(zc * 1.15, 17.3));
float bedLine = sin(zc * 6.28318) * 0.5 + 0.5;
float3 rockWarm = float3(0.52, 0.36, 0.23);
float3 rockRed  = float3(0.42, 0.25, 0.16);
float3 rockPale = float3(0.62, 0.50, 0.36);
float3 rock = lerp(rockWarm, rockRed, saturate(bedTone * 1.2 - 0.10));
rock = lerp(rock, rockPale, saturate((fineN - 0.52) * 1.9));
rock *= 0.74 + 0.50 * saturate(bedLine * 0.55 + fineN * 0.45);
// exposed cliff faces read darker / greyer than dusty gentle slopes
rock *= lerp(0.76, 1.0, smoothstep(0.35, 0.72, n.z));
rock = lerp(rock, rock * float3(0.86, 0.84, 0.80), smoothstep(0.55, 0.85, toneMix) * 0.45);

float altN = saturate((hRay - SnowLine * AltScale) / max(AltScale * (1.0 - SnowLine), 1.0));
float snowN = FRM_FBM3(wm * 0.00075 + float2(3.7, 9.2)) * 0.70 + FRM_VNoise(wm * 0.0030 + float2(11.1, 2.4)) * 0.30 * detailFade;
float snowAlt = saturate((altN + (snowN - 0.5) * 0.55) * 1.9);
float snowSlope = smoothstep(0.40, 0.78, n.z);       // nor.z / up component: gentle high slopes hold snow, cliffs stay bare
float snow = snowAlt * snowSlope * SnowAmt;

// dusty talus apron on gentle low slopes, bare rock on cliffs (cliff = nor.z low)
float talus = smoothstep(0.86, 0.985, n.z) * saturate(1.30 - altN * 1.5);
float3 albedo = lerp(rock, float3(0.56, 0.45, 0.33), talus * 0.55);
albedo = lerp(albedo, float3(0.80, 0.85, 0.92), snow);

// lighting
float ndl = saturate(dot(n, sd));
float dayK = saturate(Daylight);
float3 sunTint = SunColor;
float3 direct = sunTint * (ndl * shadow * sunUp * 1.15 * dayK);
float3 ambSky = float3(0.20, 0.27, 0.40) * (0.40 + 0.60 * n.z) * (0.20 + 0.80 * dayK);
float3 ambGnd = float3(0.24, 0.18, 0.13) * (0.55 - 0.45 * n.z) * (0.20 + 0.80 * dayK);
float3 lit = albedo * (direct + ambSky + ambGnd);
lit += snow * float3(0.04, 0.05, 0.08) * dayK * (0.4 + 0.6 * ndl);

// ---------------------------------------------------------------------------------------------------------
// 5) aerial perspective: extinction exp(-dist * HazeK), thicker near the mountain feet; the existing sky pixel
//    serves as the haze colour so the range dissolves seamlessly into the real horizon;
//    warm forward scattering when looking toward the sun.
// ---------------------------------------------------------------------------------------------------------
float distKm = tHit * 0.001;
float lowF = saturate(1.0 - P.z / (AltScale * 0.55));
float trans = exp(-distKm * HazeK * (1.0 + 0.60 * lowF));
lit *= Bright;
float sunFwd = pow(saturate(dot(dir, sd)), 5.0);
float3 col = lit * trans + HazeColor * (1.0 - trans);
col += sunTint * (sunFwd * (1.0 - trans) * 0.45 * sunUp * dayK);

// full replacement on sky pixels (no sky-image bleed: volumetric-cloud dither used to show through a trans-weighted blend)
float a = saturate(skyM * WeatherVis);
return lerp(SceneCol, col, a);
"""


def build():
    path = BASE + '/Materials/M_FuelMountains'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_FuelMountains', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('material_domain', unreal.MaterialDomain.MD_POST_PROCESS)
    mat.set_editor_property('blendable_location', unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_BLOOM)
    log('domain=%s blendable=%s' % (mat.get_editor_property('material_domain'), mat.get_editor_property('blendable_location')))

    def expr(cls, x, y):
        return MEL.create_material_expression(mat, cls, x, y)

    sp = expr(unreal.MaterialExpressionScreenPosition, -2400, -900)
    sd = expr(unreal.MaterialExpressionSceneTexture, -2400, -760)
    sd.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_SCENE_DEPTH)
    sc = expr(unreal.MaterialExpressionSceneTexture, -2400, -560)
    sc.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    sc.set_editor_property('filtered', True)
    connect_any(sp, sc, ['ViewportUV', ''], ['UVs', 'UV'], 'sp->scene.UVs')

    def sparam(name, val, y):
        e = expr(unreal.MaterialExpressionScalarParameter, -2400, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', val)
        return e

    def vparam(name, rgb, y):
        e = expr(unreal.MaterialExpressionVectorParameter, -2400, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
        return e

    p_alt = sparam('AltScale', 3600.0, -360)
    p_snowline = sparam('SnowLine', 0.72, -260)
    p_snowamt = sparam('SnowAmt', 0.85, -160)
    p_hazek = sparam('HazeK', 0.007, -60)
    p_bright = sparam('Bright', 1.0, 40)
    p_day = sparam('Daylight', 1.0, 140)
    p_vis = sparam('WeatherVis', 1.0, 240)
    p_tanh = sparam('TanH', 1.3, 340)
    p_tanv = sparam('TanV', 0.75, 440)
    p_fwd = vparam('CamFwd', (1.0, 0.0, 0.0), 560)
    p_right = vparam('CamRight', (0.0, 1.0, 0.0), 760)
    p_up = vparam('CamUp', (0.0, 0.0, 1.0), 960)
    p_campos = vparam('CamPos', (2200000.0, 0.0, 50000.0), 1160)
    p_sundir = vparam('SunDir', (0.3, 0.2, 0.9), 1360)
    p_suncol = vparam('SunColor', (1.0, 0.93, 0.82), 1560)
    p_hazecol = vparam('HazeColor', (0.66, 0.75, 0.88), 1960)

    # baked mountain heightfield texture object parameter
    tex = EAL.load_asset(BASE + '/Textures/T_SinaiMountainHeight')
    if not tex:
        log('WARNING: /Game/FuelRace/Textures/T_SinaiMountainHeight missing - parameter left empty')
    p_tex = expr(unreal.MaterialExpressionTextureObjectParameter, -2400, 2160)
    p_tex.set_editor_property('parameter_name', 'MountainTex')
    if tex:
        p_tex.set_editor_property('texture', tex)
    try:
        p_tex.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    except Exception as ex:
        log('sampler_type: ' + str(ex)[:120])

    # scene colour RGB mask
    mk = expr(unreal.MaterialExpressionComponentMask, -1900, -560)
    mk.set_editor_property('r', True)
    mk.set_editor_property('g', True)
    mk.set_editor_property('b', True)
    mk.set_editor_property('a', False)
    connect_any(sc, mk, ['Color', ''], ['', 'Input'], 'scene->mask')

    cu = expr(unreal.MaterialExpressionCustom, -1500, -200)
    cu.set_editor_property('description', 'DistantMountains')
    cu.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    try:
        cu.set_editor_property('preamble', PREAMBLE)
    except Exception as ex:
        log('preamble rejected: ' + str(ex)[:160])
    inputs = ['UV', 'D', 'SceneCol', 'Fwd', 'Right', 'Up', 'TanH', 'TanV', 'CamPos', 'SunDir', 'SunColor',
              'MTex', 'AltScale', 'SnowLine', 'SnowAmt', 'HazeK', 'Bright', 'Daylight', 'WeatherVis', 'HazeColor']
    ins = []
    for nm in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ins.append(ci)
    cu.set_editor_property('inputs', ins)
    cu.set_editor_property('code', CODE)

    connect_any(sp, cu, ['ViewportUV', ''], ['UV'], 'sp->UV')
    connect_any(sd, cu, ['Color', ''], ['D'], 'depth->D')
    connect_any(mk, cu, [''], ['SceneCol'], 'scene->SceneCol')
    connect_any(p_fwd, cu, ['RGBA', 'RGB', ''], ['Fwd'], 'fwd->Fwd')
    connect_any(p_right, cu, ['RGBA', 'RGB', ''], ['Right'], 'right->Right')
    connect_any(p_up, cu, ['RGBA', 'RGB', ''], ['Up'], 'up->Up')
    connect_any(p_tanh, cu, [''], ['TanH'], 'tanh->TanH')
    connect_any(p_tanv, cu, [''], ['TanV'], 'tanv->TanV')
    connect_any(p_campos, cu, ['RGBA', 'RGB', ''], ['CamPos'], 'campos->CamPos')
    connect_any(p_sundir, cu, ['RGBA', 'RGB', ''], ['SunDir'], 'sundir->SunDir')
    connect_any(p_suncol, cu, ['RGBA', 'RGB', ''], ['SunColor'], 'suncol->SunColor')
    connect_any(p_hazecol, cu, ['RGBA', 'RGB', ''], ['HazeColor'], 'hazecol->HazeColor')
    connect_any(p_tex, cu, [''], ['MTex'], 'tex->MTex')
    connect_any(p_alt, cu, [''], ['AltScale'], 'alt->AltScale')
    connect_any(p_snowline, cu, [''], ['SnowLine'], 'snowline->SnowLine')
    connect_any(p_snowamt, cu, [''], ['SnowAmt'], 'snowamt->SnowAmt')
    connect_any(p_hazek, cu, [''], ['HazeK'], 'hazek->HazeK')
    connect_any(p_bright, cu, [''], ['Bright'], 'bright->Bright')
    connect_any(p_day, cu, [''], ['Daylight'], 'day->Daylight')
    connect_any(p_vis, cu, [''], ['WeatherVis'], 'vis->WeatherVis')

    MEL.connect_material_property(cu, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:160])
    EAL.save_loaded_asset(mat)
    log('MAT M_FuelMountains built + saved')


try:
    build()
except Exception as ex:  # noqa
    import traceback
    log('BUILD FAILED: ' + str(ex))
    log(traceback.format_exc())
