"""Build M_FuelStars: procedural night-sky starfield post-process material (P14: "黑夜不能太黑，要能看到星星").

Material domain : Post Process
Blendable loc.  : Scene Color Before Bloom (same linear-space slot as M_HeatHaze)
Graph           : SceneDepth (sky mask: depth > 30 km) + camera basis (CamFwd/CamRight/CamUp/TanH/TanV set per frame
                  by AFuelWorld) -> StarField(custom HLSL: cube-face cell hash starfield with magnitudes, twinkle,
                  colour temperatures, tilted Milky Way band) -> added onto SceneTexture(PostProcessInput0) -> Emissive
Scalar param    : Night (0 = invisible, 1 = clear moonless night; driven per frame by AFuelWorld::UpdateWeatherVisuals,
                  already faded by cloud cover / storm weather).

Idempotent: creates / replaces /Game/FuelRace/Materials/M_FuelStars only.
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-STARS-MAT] ' + str(m))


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


CODE = r"""
// World-space view ray from the per-frame camera basis (Exact: ndc.x * TanH etc. matches the perspective projection).
float2 ndc = UV * 2.0 - 1.0;
float3 dir = Fwd + Right * (ndc.x * TanH) - Up * (ndc.y * TanV);
dir = normalize(dir);

// Stars only on true sky pixels: terrain / sea / props are within ~30 km => depth mask 0, far plane (sky) => 1.
float skyM = saturate((D - 3000000.0) / 1000000.0);
if (skyM <= 0.001 || Night <= 0.001) return float3(0.0, 0.0, 0.0);

// Horizon extinction: stars drown in the atmospheric haze band near the horizon, full density from ~12 deg up.
float hf = smoothstep(0.015, 0.21, dir.z);

// Cube-face parameterisation: equal-area-ish cells over the whole celestial sphere (no polar pinching).
float3 a = abs(dir);
float2 uv; float face;
if (a.x >= a.y && a.x >= a.z) { uv = dir.yz / a.x; face = dir.x > 0.0 ? 0.0 : 1.0; }
else if (a.y >= a.z) { uv = dir.xz / a.y; face = dir.y > 0.0 ? 2.0 : 3.0; }
else { uv = dir.xy / a.z; face = dir.z > 0.0 ? 4.0 : 5.0; }
float2 g = uv * 46.0 + float2(face * 31.0, face * 17.0);
float2 cell = floor(g);
float2 f = frac(g);

// Faint tilted Milky Way band (great circle) -> more stars + soft unresolved glow inside the band.
float3 mwn = normalize(float3(0.42, 0.30, 0.86));
float band = exp(-pow(dot(dir, mwn) / 0.27, 2.0));

// Three independent hashes per cell: presence, star position inside the cell, magnitude / colour temperature.
float2 c0 = cell + face * 19.0;
float h1 = frac(sin(dot(c0, float2(127.1, 311.7))) * 43758.5453);
float h2 = frac(sin(dot(c0, float2(269.5, 183.3))) * 24634.6345);
float h3 = frac(sin(dot(c0, float2(419.2, 371.9))) * 43758.5453);
float keep = step(1.0 - (0.085 + 0.170 * band), h1);
float2 sp = float2(h2, h3) * 0.68 + 0.16;
float rr = length(f - sp);
float rad = 0.036 + 0.052 * h2;
float core = saturate(1.0 - rr / rad);
float halo = saturate(1.0 - rr / (rad * 2.8));
float mag = pow(0.22 + 0.78 * h3, 2.4);
float tw = 0.70 + 0.30 * sin(T * (1.1 + 3.6 * h1) + h2 * 41.0);
float3 tint = lerp(float3(0.70, 0.81, 1.00), float3(1.00, 0.86, 0.68), h3);
float3 star = tint * (core * core * 2.6 + halo * halo * halo * 0.40) * (0.30 + 0.95 * mag) * tw;
star *= keep * hf;

float3 mwglow = float3(0.50, 0.58, 0.86) * (band * hf * 0.032);
return (star + mwglow) * (Night * skyM);
"""


def build():
    path = BASE + '/Materials/M_FuelStars'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_FuelStars', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('material_domain', unreal.MaterialDomain.MD_POST_PROCESS)
    mat.set_editor_property('blendable_location', unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_BLOOM)
    log('domain=%s blendable=%s' % (mat.get_editor_property('material_domain'), mat.get_editor_property('blendable_location')))

    def expr(cls, x, y):
        return MEL.create_material_expression(mat, cls, x, y)

    sp = expr(unreal.MaterialExpressionScreenPosition, -1700, -420)
    tm = expr(unreal.MaterialExpressionTime, -1700, -260)
    sd = expr(unreal.MaterialExpressionSceneTexture, -1700, -140)
    sd.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_SCENE_DEPTH)

    def sparam(name, val, y):
        e = expr(unreal.MaterialExpressionScalarParameter, -1700, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', val)
        return e

    def vparam(name, rgb, y):
        e = expr(unreal.MaterialExpressionVectorParameter, -1700, y)
        e.set_editor_property('parameter_name', name)
        e.set_editor_property('default_value', unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
        return e

    p_night = sparam('Night', 0.0, 40)
    p_tanh = sparam('TanH', 1.3, 160)
    p_tanv = sparam('TanV', 0.75, 280)
    p_fwd = vparam('CamFwd', (1.0, 0.0, 0.0), 400)
    p_right = vparam('CamRight', (0.0, 1.0, 0.0), 640)
    p_up = vparam('CamUp', (0.0, 0.0, 1.0), 880)

    cu = expr(unreal.MaterialExpressionCustom, -1200, -200)
    cu.set_editor_property('description', 'StarField')
    cu.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    ins = []
    for nm in ('UV', 'T', 'D', 'Night', 'TanH', 'TanV', 'Fwd', 'Right', 'Up'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ins.append(ci)
    cu.set_editor_property('inputs', ins)
    cu.set_editor_property('code', CODE)

    connect_any(sp, cu, ['ViewportUV', ''], ['UV'], 'sp->custom.UV')
    connect_any(tm, cu, [''], ['T'], 'time->custom.T')
    connect_any(sd, cu, ['Color', ''], ['D'], 'depth->custom.D')
    connect_any(p_night, cu, [''], ['Night'], 'night->custom.Night')
    connect_any(p_tanh, cu, [''], ['TanH'], 'tanh->custom.TanH')
    connect_any(p_tanv, cu, [''], ['TanV'], 'tanv->custom.TanV')
    connect_any(p_fwd, cu, ['RGBA', 'RGB', ''], ['Fwd'], 'fwd->custom.Fwd')
    connect_any(p_right, cu, ['RGBA', 'RGB', ''], ['Right'], 'right->custom.Right')
    connect_any(p_up, cu, ['RGBA', 'RGB', ''], ['Up'], 'up->custom.Up')

    # scene colour (already fogged / lit) + stars -> emissive
    sc = expr(unreal.MaterialExpressionSceneTexture, -420, -420)
    sc.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    sc.set_editor_property('filtered', True)
    connect_any(sp, sc, ['ViewportUV', ''], ['UVs', 'UV'], 'sp->scene.UVs')

    ad = expr(unreal.MaterialExpressionAdd, -200, -420)
    # scene colour comes out of the SceneTexture node as float4 -> mask to RGB (float3) before adding the float3 stars
    mk = expr(unreal.MaterialExpressionComponentMask, -420, -560)
    mk.set_editor_property('r', True)
    mk.set_editor_property('g', True)
    mk.set_editor_property('b', True)
    mk.set_editor_property('a', False)
    connect_any(sc, mk, ['Color', ''], ['', 'Input'], 'scene->mask')
    connect_any(mk, ad, [''], ['A'], 'mask->add.A')
    connect_any(cu, ad, [''], ['B'], 'stars->add.B')
    MEL.connect_material_property(ad, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:160])
    EAL.save_loaded_asset(mat)
    log('MAT M_FuelStars built + saved')


try:
    build()
except Exception as ex:  # noqa
    import traceback
    log('BUILD FAILED: ' + str(ex))
    log(traceback.format_exc())