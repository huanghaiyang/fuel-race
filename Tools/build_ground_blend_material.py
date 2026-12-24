"""P1 feathered ground-overlay material M_SinaiGroundBlend.

Same input parameters as M_SinaiGround (Tex / Tint / UVScale / NormalTex / Roughness) so MakeSurfaceMID can drive it,
but blended Translucent with Opacity = VertexColor.A and surface-per-pixel lighting. The verge sheets built by
AFuelSinaiMap::BuildOverlays write a smooth alpha ramp into the vertex colour (1 in the opaque core -> 0 on the outer
column), so every ground photo strip dissolves into the terrain material instead of ending in a hard/black seam.
Fallback: if TLM_SurfacePerPixelLighting is rejected by the engine version, TLM_Surface is used (still per-pixel sun).

Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_ground_blend_material.py -unattended -nosplash -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-GROUNDBLEND] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3]))
    return e


def mul(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def tex_param(mat, pname, tex, sampler, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler %s: %s' % (pname, ex))
    if tex:
        e.set_editor_property('texture', tex)
    return e


# P6 open-source port: sand ripple height field from "Desert Sand" by Shane (Shadertoy, 2015-10-31)
#   https://www.shadertoy.com/view/Xs33Df   (Shadertoy default licence: CC BY-NC-SA 3.0, attribution kept here + Docs)
# Verbatim functions (FR_ prefix): hash22(), gradN2D(), grad(), sandL(), sand(). Same source as M_SinaiTerrain's
# SAND_PREAMBLE in Tools/upgrade_terrain_material.py - keep both copies in sync. Emitted through
# MaterialExpressionCustom::Preamble (global scope) and include-guarded because all Custom nodes of a material share
# one generated .usf.
SAND_PREAMBLE = r'''
#ifndef FR_SAND_OPENSOURCE_PREAMBLE
#define FR_SAND_OPENSOURCE_PREAMBLE
float2 FR_Hash22(float2 p, float t)
{
    float n = sin(dot(p, float2(113.0, 1.0)));
    p = frac(float2(2097152.0, 262144.0) * n) * 2.0 - 1.0;
    return cos(p * 6.2831853 + t);
}
float FR_GradN2D(float2 f, float t)
{
    const float2 e = float2(0.0, 1.0);
    float2 p = floor(f);
    f -= p;
    float2 w = f * f * (3.0 - 2.0 * f);
    float c = lerp(lerp(dot(FR_Hash22(p + e.xx, t), f - e.xx), dot(FR_Hash22(p + e.yx, t), f - e.yx), w.x),
                   lerp(dot(FR_Hash22(p + e.xy, t), f - e.xy), dot(FR_Hash22(p + e.yy, t), f - e.yy), w.x), w.y);
    return c * 0.5 + 0.5;
}
float FR_Grad(float x, float offs)
{
    x = abs(frac(x / 6.2831853 + offs - 0.25) - 0.5) * 2.0;
    float x2 = clamp(x * x * (-1.0 + 2.0 * x), 0.0, 1.0);
    x = smoothstep(0.0, 1.0, x);
    return lerp(x, x2, 0.15);
}
float2 FR_Rot(float2 p, float a)
{
    float c = cos(a), s = sin(a);
    return float2(c * p.x - s * p.y, s * p.x + c * p.y);
}
float FR_SandL(float2 p, float t)
{
    float2 q = FR_Rot(p, 3.14159 / 18.0);
    q.y += (FR_GradN2D(q * 18.0, t) - 0.5) * 0.05;
    float g1 = FR_Grad(q.y * 80.0, 0.0);
    q = FR_Rot(p, -3.14159 / 20.0);
    q.y += (FR_GradN2D(q * 12.0, t) - 0.5) * 0.05;
    float g2 = FR_Grad(q.y * 80.0, 0.5);
    q = FR_Rot(p, 3.14159 / 4.0);
    float a2 = dot(sin(q * 12.0 - cos(q.yx * 12.0)), float2(0.25, 0.25)) + 0.5;
    float a1 = 1.0 - a2;
    return 1.0 - (1.0 - g1 * a1) * (1.0 - g2 * a2);
}
float FR_Sand(float2 p, float t)
{
    p = float2(p.y - p.x, p.x + p.y) * 0.7071 / 4.0;
    float c1 = FR_SandL(p, t);
    float2 q = FR_Rot(p, 3.14159 / 12.0);
    float c2 = FR_SandL(q * 1.25, t);
    c1 = lerp(c1, c2, smoothstep(0.1, 0.9, FR_GradN2D(p * float2(4.0, 4.0), t)));
    return c1;
}
#endif
'''


# P6 wind-driven sand flow on the near-route ground sheets. Same MPC_FuelWind parameters as M_SinaiTerrain and the same
# open-source field (FR_Sand ripple height field, FR_GradN2D gust sheets / saltation filaments / spindrift veil), so the
# foreground sand next to the road reacts to the weather wind exactly like the terrain further out.
# Output: rgb = wind-lit albedo, a = veil amount.
WIND_FLOW_CODE = r'''
float3 P = WorldPos;
float2 pm = P.xy * 0.01;
float Nz = clamp(normalize(NormalWS).z, 0.0, 1.0);
float flatNz = saturate((Nz - 0.86) / 0.10);
float2 wd = WindDir.xy;
float wdl = length(wd);
wd = wdl > 0.001 ? wd / wdl : float2(0.848, 0.530);
float ws = saturate(WindStrength);
float wEx = max(WindStrength, 0.0);
float gPos = dot(pm, wd);
float gLat = dot(pm, float2(-wd.y, wd.x));
float tW = WindPhase * 0.35;
float gustN = 0.50 + 0.90 * (FR_GradN2D(float2(gPos * 0.045 - WindPhase * 1.10, gLat * 0.020 + 3.7), tW) - 0.5)
                   + 0.60 * (FR_GradN2D(float2(gPos * 0.014 - WindPhase * 0.42, gLat * 0.008 - 1.9), tW) - 0.5);
float gust = smoothstep(0.30, 0.85, gustN);
float3 a = Albedo;
// P10: same de-bleaching as M_SinaiTerrain - gust sweep / ripple band / saltation grain are now subtle warm modulation
// (the old 0.30 gust / 0.14 ripple / 0.62x0.85 additive streak bleached the near sand to white in stills).
a *= 1.0 + flatNz * 0.10 * (gust - 0.45) * ws;
// open-source ripple field (FR_Sand, across-wind advected by WindPhase) as moving light bands on the photo sand
float2 rp = float2(gPos - WindPhase * 0.80, gLat);
float windAmp = 1.0 + 0.55 * (gust - 0.45) * ws;
float ripAmp = (0.62 + 0.38 * FR_GradN2D(rp * 0.14 + float2(5.3, 2.1), tW)) * windAmp;
float fineV = saturate(1.0 - (Depth - 1800.0) / 3600.0);
float fFine = 0.0, fMed = 0.0;
if (fineV > 0.002) fFine = (FR_Sand(rp, tW) - 0.42) * 2.0;
if (Depth < 14000.0) fMed = (FR_Sand(rp * 0.16 + float2(17.0, 9.0), tW + 0.8) - 0.42) * 2.0;
float ripH = ripAmp * (fineV * fFine + 0.75 * fMed);
a *= 1.0 + flatNz * 0.07 * ripH;
// saltation filaments: anisotropic gradient noise (cells ~17x longer along wind), advected ~4.5x faster than creep
float saltN = FR_GradN2D(float2(gPos * 0.16 - WindPhase * 3.6, gLat * 2.7), tW * 2.0);
float saltN2 = FR_GradN2D(float2(gPos * 0.08 - WindPhase * 3.6 + 3.3, gLat * 6.5 + 1.2), tW * 2.0);
float streak = pow(saturate((0.65 * saltN + 0.35 * saltN2 - 0.50) / 0.30), 3.0);
float streakW = streak * saturate(1.0 - (Depth - 2400.0) / 5200.0) * saturate(wEx * 6.0) * saturate(0.25 + wEx * (0.45 + 0.90 * gust));
a += streakW * flatNz * float3(0.30, 0.245, 0.165) * 0.60;
// spindrift veil: anisotropic gradient noise stretched downwind (same mask as the terrain emissive node)
float2 q = float2(gPos * 0.085 - WindPhase * 1.15, gLat * 0.42);
float n1 = FR_GradN2D(q, tW);
float n2 = FR_GradN2D(q * float2(2.3, 1.7) + float2(1.7, 4.1), tW + 1.3);
float veil = n1 * 0.60 + n2 * 0.40;
veil = smoothstep(0.50, 0.80, veil);
float n3 = FR_GradN2D(float2(q.x * 0.42, q.y * 0.8) + float2(5.2, 2.6), tW * 0.6);
veil *= 0.30 + 0.70 * smoothstep(0.35, 0.75, n3);
float em = veil * flatNz * (0.16 + 0.62 * ws) * WindLight * saturate(Depth / 900.0);
return float4(a, em);
'''


def mask_rgba(mat, src, r, g, b, a, x, y):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', r)
    e.set_editor_property('g', g)
    e.set_editor_property('b', b)
    e.set_editor_property('a', a)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def mpc_param(mat, mpc, name, x, y):
    # Collection then ParameterName: set_editor_property fires PostEditChangeProperty in C++, which fills ParameterId.
    e = expr(mat, unreal.MaterialExpressionCollectionParameter, x, y)
    e.set_editor_property('collection', mpc)
    e.set_editor_property('parameter_name', name)
    return e


def add_custom(mat, code, in_names, conns, out_type, x, y, preamble=''):
    custom = expr(mat, unreal.MaterialExpressionCustom, x, y)
    custom.set_editor_property('code', code)
    custom.set_editor_property('output_type', out_type)
    if preamble:
        # Preamble (UE 5.9) is emitted at global scope above CustomExpressionN(), where the open-source FR_* helpers live
        try:
            custom.set_editor_property('preamble', preamble)
        except Exception as ex:
            log('preamble rejected: %s' % ex)
    inputs = []
    for nm in in_names:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    for nm, node in conns:
        MEL.connect_material_expressions(node, '', custom, nm)
    return custom


def vec_const(mat, rgb, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    e.set_editor_property('constant', unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
    return e


def main():
    salt = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan')
    salt_n = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan_N')
    flat_n = EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_N')
    if not salt:
        log('MISSING T_Sinai_SaltPan')
        return
    path = BASE + '/Materials/M_SinaiGroundBlend'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiGroundBlend', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    # per-pixel translucent lighting (sun + sky light + fog on the sheet); older enum spellings tried as fallback
    lit_ok = False
    for enum_name, val_name in (('TranslucencyLightingMode', 'TLM_SURFACE_PER_PIXEL_LIGHTING'),
                                ('TranslucencyLightingMode', 'SURFACE_PER_PIXEL_LIGHTING'),
                                ('TranslucencyLightingMode', 'TLM_SURFACE'),
                                ('TranslucencyLightingMode', 'SURFACE')):
        try:
            enum = getattr(unreal, enum_name)
            val = getattr(enum, val_name)
            mat.set_editor_property('translucency_lighting_mode', val)
            log('translucency_lighting_mode = %s' % val_name)
            lit_ok = True
            break
        except Exception as ex:
            log('translucency_lighting_mode %s rejected: %s' % (val_name, str(ex)[:90]))
    # fallback: if the property does not exist at all, the default (volumetric non-directional) stays
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    guv = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1120, 150)
    guvs = scalar_param(mat, 'UVScale', 1.0, -1120, 280)
    guvm = mul(mat, guv, guvs, -930, 200)
    gt = tex_param(mat, 'Tex', salt, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    MEL.connect_material_expressions(guvm, '', gt, 'UVs')
    gtint = vec_param(mat, 'Tint', (1.0, 1.0, 1.0, 1.0), -760, 40)
    # P13: crack / void fill (same as M_SinaiGround): a = 0 are the dark seams -> fill with warm sand
    # (pin 'A' of the Tex sample: a ComponentMask on the default float3 RGB output can not read alpha)
    t_inv = expr(mat, unreal.MaterialExpressionOneMinus, -620, -140)
    MEL.connect_material_expressions(gt, 'A', t_inv, '')
    vf = scalar_param(mat, 'VoidFill', 0.85, -760, -80)
    t_amt = mul(mat, t_inv, vf, -480, -140)
    vcol = vec_param(mat, 'VoidColor', (0.60, 0.48, 0.32, 1.0), -620, -250)
    gt_rgb = mask_rgba(mat, gt, True, True, True, False, -620, -340)
    gt_fill = expr(mat, unreal.MaterialExpressionLinearInterpolate, -340, -220)
    MEL.connect_material_expressions(gt_rgb, '', gt_fill, 'A')
    MEL.connect_material_expressions(vcol, '', gt_fill, 'B')
    MEL.connect_material_expressions(t_amt, '', gt_fill, 'Alpha')
    gmul = mul(mat, gt_fill, gtint, -420, -110)
    # Distance detail fade: beyond FadeStart..FadeEnd (cm) the photo detail dissolves into the texture's own average
    # linear colour (FarColor) and a flat up normal. Grazing far ground can not resolve 4K texels anyway (aniso 16
    # caps out) so the sheet reads as smooth sand that matches the terrain instead of striped smear.
    depth = expr(mat, unreal.MaterialExpressionPixelDepth, -1120, 540)
    # P3: photo detail now holds to ~42 m and dissolves into FarColor over 42-112 m (was 11-35 m), so mid-distance
    # ground keeps real texture instead of turning into a flat colour patch.
    fstart = scalar_param(mat, 'FadeStartCm', 4200.0, -1120, 640)
    fspan = scalar_param(mat, 'FadeSpanCm', 7000.0, -1120, 740)
    fsub = expr(mat, unreal.MaterialExpressionSubtract, -900, 560)
    MEL.connect_material_expressions(depth, '', fsub, 'A')
    MEL.connect_material_expressions(fstart, '', fsub, 'B')
    fdiv = expr(mat, unreal.MaterialExpressionDivide, -760, 560)
    MEL.connect_material_expressions(fsub, '', fdiv, 'A')
    MEL.connect_material_expressions(fspan, '', fdiv, 'B')
    fsat = expr(mat, unreal.MaterialExpressionSaturate, -600, 560)
    MEL.connect_material_expressions(fdiv, '', fsat, '')
    farcol = vec_param(mat, 'FarColor', (0.55, 0.44, 0.30, 1.0), -420, 120)
    blerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -240, -60)
    MEL.connect_material_expressions(gmul, '', blerp, 'A')
    MEL.connect_material_expressions(farcol, '', blerp, 'B')
    MEL.connect_material_expressions(fsat, '', blerp, 'Alpha')
    # P12 packed PBR map (same UV tiling as albedo): R = roughness, G = AO, B = metallic
    salt_r = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan_R')
    flat_r = EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_R')
    rt = tex_param(mat, 'RoughTex', salt_r if salt_r else flat_r,
                   unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -760, 760)
    MEL.connect_material_expressions(guvm, '', rt, 'UVs')
    r_ch = mask_rgba(mat, rt, True, False, False, False, -600, 700)
    g_ch = mask_rgba(mat, rt, False, True, False, False, -600, 780)
    b_ch = mask_rgba(mat, rt, False, False, True, False, -600, 860)
    rough_mul = scalar_param(mat, 'RoughMul', 1.0, -600, 940)
    rm = mul(mat, r_ch, rough_mul, -420, 700)
    rsat = expr(mat, unreal.MaterialExpressionSaturate, -260, 700)
    MEL.connect_material_expressions(rm, '', rsat, '')
    MEL.connect_material_property(rsat, '', unreal.MaterialProperty.MP_ROUGHNESS)
    ao_str = scalar_param(mat, 'AOStrength', 0.60, -420, 840)
    one = const(mat, 1.0, -420, 940)
    ao_lerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -260, 840)
    MEL.connect_material_expressions(one, '', ao_lerp, 'A')
    MEL.connect_material_expressions(g_ch, '', ao_lerp, 'B')
    MEL.connect_material_expressions(ao_str, '', ao_lerp, 'Alpha')
    MEL.connect_material_property(ao_lerp, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    ao_cav = scalar_param(mat, 'AOCavity', 0.10, -420, 1060)
    cav = expr(mat, unreal.MaterialExpressionLinearInterpolate, -260, 1000)
    MEL.connect_material_expressions(one, '', cav, 'A')
    MEL.connect_material_expressions(g_ch, '', cav, 'B')
    MEL.connect_material_expressions(ao_cav, '', cav, 'Alpha')
    bc_cav = mul(mat, blerp, cav, -60, -160)
    met_mul = scalar_param(mat, 'MetalMul', 1.0, -420, 1140)
    bm = mul(mat, b_ch, met_mul, -260, 1140)
    MEL.connect_material_property(bm, '', unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(scalar_param(mat, 'Specular', 0.30, -420, 1240), '', unreal.MaterialProperty.MP_SPECULAR)
    # P6: BaseColor is wired at the end of the graph through the wind-flow custom node (straight from blerp if the
    # wind collection is missing).
    gn = tex_param(mat, 'NormalTex', salt_n if salt_n else flat_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 440)
    MEL.connect_material_expressions(guvm, '', gn, 'UVs')
    upv = expr(mat, unreal.MaterialExpressionConstant3Vector, -420, 520)
    upv.set_editor_property('constant', unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    nlerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -240, 300)
    MEL.connect_material_expressions(gn, 'RGB', nlerp, 'A')
    MEL.connect_material_expressions(upv, '', nlerp, 'B')
    MEL.connect_material_expressions(fsat, '', nlerp, 'Alpha')
    MEL.connect_material_property(nlerp, '', unreal.MaterialProperty.MP_NORMAL)
    # P12: roughness / AO / metallic now come from RoughTex (was: scalar Roughness 0.90, no AO)
    _ = scalar_param(mat, 'Roughness', 0.90, -760, 220)  # back-compat param, unused by the graph

    # opacity = vertex alpha (feather ramp written by BuildOverlays) x distance dissolve (P3): past AlphaStartCm the sheet
    # itself fades out over AlphaSpanCm so the layered terrain material (procedural ripples + photo layers) takes over
    # instead of leaving a flat FarColor slab painted over the desert.
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1120, 700)
    astart = scalar_param(mat, 'AlphaStartCm', 5200.0, -1120, 840)
    aspan = scalar_param(mat, 'AlphaSpanCm', 7600.0, -1120, 940)
    asub = expr(mat, unreal.MaterialExpressionSubtract, -900, 860)
    MEL.connect_material_expressions(depth, '', asub, 'A')
    MEL.connect_material_expressions(astart, '', asub, 'B')
    adiv = expr(mat, unreal.MaterialExpressionDivide, -760, 860)
    MEL.connect_material_expressions(asub, '', adiv, 'A')
    MEL.connect_material_expressions(aspan, '', adiv, 'B')
    asat = expr(mat, unreal.MaterialExpressionSaturate, -620, 860)
    MEL.connect_material_expressions(adiv, '', asat, '')
    aone = expr(mat, unreal.MaterialExpressionOneMinus, -480, 860)
    MEL.connect_material_expressions(asat, '', aone, '')
    opmul = expr(mat, unreal.MaterialExpressionMultiply, -320, 760)
    MEL.connect_material_expressions(vc, 'A', opmul, 'A')
    MEL.connect_material_expressions(aone, '', opmul, 'B')
    MEL.connect_material_property(opmul, '', unreal.MaterialProperty.MP_OPACITY)

    # ---- P6 wind-driven sand flow on the ground sheets (MPC_FuelWind, driven every frame by AFuelWorld) ----
    mpc = EAL.load_asset(BASE + '/Materials/MPC_FuelWind')
    if mpc:
        w_phase = mpc_param(mat, mpc, 'WindPhase', -1120, 1100)
        w_strength = mpc_param(mat, mpc, 'WindStrength', -1120, 1170)
        w_light = mpc_param(mat, mpc, 'WindLight', -1120, 1240)
        w_dir = mpc_param(mat, mpc, 'WindDir', -1120, 1310)
        wp2 = expr(mat, unreal.MaterialExpressionWorldPosition, -1120, 1380)
        nws2 = expr(mat, unreal.MaterialExpressionVertexNormalWS, -1120, 1440)
        wf = add_custom(mat, WIND_FLOW_CODE,
                        ['WorldPos', 'NormalWS', 'Depth', 'Albedo', 'WindPhase', 'WindStrength', 'WindLight', 'WindDir'],
                        [('WorldPos', wp2), ('NormalWS', nws2), ('Depth', depth), ('Albedo', bc_cav), ('WindPhase', w_phase),
                         ('WindStrength', w_strength), ('WindLight', w_light), ('WindDir', w_dir)],
                        unreal.CustomMaterialOutputType.CMOT_FLOAT4, -560, 1080, preamble=SAND_PREAMBLE)
        wf_rgb = mask_rgba(mat, wf, True, True, True, False, -260, 1040)
        MEL.connect_material_property(wf_rgb, '', unreal.MaterialProperty.MP_BASE_COLOR)
        wf_a = mask_rgba(mat, wf, False, False, False, True, -260, 1160)
        # P10: warm amber spindrift at ~1/3 of the old emissive strength (the additive white veil washed the near sand out)
        em_mul = mul(mat, vec_const(mat, (1.0, 0.74, 0.46), -560, 1240), wf_a, -100, 1200)
        em_sc = mul(mat, em_mul, const(mat, 0.17, -100, 1300), 60, 1240)
        MEL.connect_material_property(em_sc, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        log('wind flow wired: MPC_FuelWind -> gust sweep + saltation streaks + spindrift emissive')
    else:
        log('MPC_FuelWind missing - ground sheets stay static')
        MEL.connect_material_property(bc_cav, '', unreal.MaterialProperty.MP_BASE_COLOR)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_SinaiGroundBlend rebuilt: translucent, opacity = VertexColor.A, per-pixel lit (%s)' % lit_ok)


main()