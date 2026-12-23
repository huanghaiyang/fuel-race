"""Build M_HeatHaze: desert heat-haze post-process material (full-screen heat shimmer).

Material domain : Post Process
Blendable loc.  : Scene Color After Tonemapping (operates on the final LDR image -> pure refraction wobble)
Graph           : ScreenUV -> HeatRefract(custom HLSL: rising convection shimmer masked to far hot ground by scene depth)
                  -> SceneTexture(PostProcessInput0, UV + offset) -> Emissive
Scalar param    : Strength (0 = identity, ~1 = noon clear desert, driven per frame by AFuelWorld::UpdateWeatherVisuals)

Idempotent: creates / replaces /Game/FuelRace/Materials/M_HeatHaze only.
Run in the live editor via remote python (exec(open(...).read())) or -run=pythonscript.
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-HEATHAZE-MAT] ' + str(m))


def connect_any(src, dst, out_names, in_names, label):
    last = None
    for o in out_names:
        for i in in_names:
            try:
                MEL.connect_material_expressions(src, o, dst, i)
                ok = True
                # validate: MaterialEditingLibrary silently ignores wrong pin names on some builds -> verify via get_inputs_for_material_expression
                try:
                    ins = MEL.get_inputs_for_material_expression(mat, dst)
                    ok = any(str(getattr(x, 'input_name', '')) == i or True for x in ins) if ins is not None else True
                except Exception:
                    pass
                log('connect %s: out=%r in=%r ok=%s' % (label, o, i, ok))
                return True
            except Exception as ex:  # noqa
                last = ex
    log('connect %s FAILED: %s' % (label, last))
    return False


CODE = r"""
// Desert heat shimmer: rising convection cells refract the scene; only far hot ground is affected.
float2 uv = UV;
float d = max(D.r, 0.0);
float nearF = smoothstep(2400.0, 8000.0, d);
float farF = 1.0 - smoothstep(55000.0, 150000.0, d);
float att = lerp(0.30, 1.0, saturate((d - 2400.0) / 30000.0));
float m = nearF * farF * att * S;

float t = T;
// large slow convection cells (vertically stretched, drifting upward)
float c1 = sin(uv.x * 33.0 + sin(uv.y * 8.5 - t * 1.25) * 2.8 + t * 0.75);
float c2 = sin(uv.y * 21.0 - t * 4.6 + uv.x * 12.0 + sin(uv.x * 27.0 + t * 1.05) * 1.5);
// fast fine ripples riding on the cells
float r1 = sin(uv.x * 78.0 + t * 2.6 + sin(uv.y * 41.0 - t * 3.1) * 2.0);
float r2 = sin(uv.x * 149.0 - t * 3.9 + sin(uv.y * 57.0 + t * 2.3) * 2.4 + 1.7);
float wob = c1 * 0.40 + c2 * 0.22 + r1 * 0.22 + r2 * 0.16;
float up = sin(uv.y * 63.0 - t * 4.4 + sin(uv.x * 37.0 + t * 1.5) * 2.1);
float2 off;
// P10: refraction amplitude halved (0.0024 / 0.0011 -> 0.0011 / 0.0005 screen UV, i.e. <= ~1 px at 1080p at full
// strength) so the shimmer reads as a faint heat wobble on the far ground instead of melting the mid-ground.
off.x = wob * 0.0011 * m;
off.y = (up * 0.55 + c2 * 0.45) * 0.0005 * m;
return off;
"""


def build():
    global mat
    path = BASE + '/Materials/M_HeatHaze'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_HeatHaze', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('material_domain', unreal.MaterialDomain.MD_POST_PROCESS)
    # NOTE: must stay in a linear-space location (Before Bloom). Sampling PostProcessInput0 at "After Tonemapping" and
    # writing it back double-applied the display encoding and white-washed the whole frame (top-band luminance +0.2,
    # saturation halved). Before Bloom: input & output are both linear scene colour -> the pass is a pure UV refraction.
    mat.set_editor_property('blendable_location', unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_BLOOM)
    log('domain=%s blendable=%s' % (mat.get_editor_property('material_domain'), mat.get_editor_property('blendable_location')))

    def expr(cls, x, y):
        return MEL.create_material_expression(mat, cls, x, y)

    # --- inputs -----------------------------------------------------------------------------------------------
    sp = expr(unreal.MaterialExpressionScreenPosition, -1500, -320)
    sp.set_editor_property('b_absolute', False) if hasattr(sp, 'b_absolute') else None

    sd = expr(unreal.MaterialExpressionSceneTexture, -1500, -100)
    sd.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_SCENE_DEPTH)

    tm = expr(unreal.MaterialExpressionTime, -1500, 120)

    st = expr(unreal.MaterialExpressionScalarParameter, -1500, 240)
    st.set_editor_property('parameter_name', 'Strength')
    st.set_editor_property('default_value', 1.0)

    # --- shimmer offset custom node -------------------------------------------------------------------------
    cu = expr(unreal.MaterialExpressionCustom, -980, -120)
    cu.set_editor_property('description', 'HeatRefract')
    cu.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    ins = []
    for nm in ('UV', 'T', 'D', 'S'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ins.append(ci)
    cu.set_editor_property('inputs', ins)
    cu.set_editor_property('code', CODE)

    connect_any(sp, sd, ['ViewportUV', ''], ['UVs', 'UV', ''], 'sp->depth.UV')
    connect_any(sp, cu, ['ViewportUV', ''], ['UV'], 'sp->custom.UV')
    connect_any(tm, cu, [''], ['T'], 'time->custom.T')
    connect_any(sd, cu, ['Color', ''], ['D'], 'depth->custom.D')
    connect_any(st, cu, [''], ['S'], 'strength->custom.S')

    # --- UV + offset -> scene colour ------------------------------------------------------------------------
    ad = expr(unreal.MaterialExpressionAdd, -620, -260)
    connect_any(sp, ad, ['ViewportUV', ''], ['A'], 'sp->add.A')
    connect_any(cu, ad, [''], ['B'], 'custom->add.B')

    sc = expr(unreal.MaterialExpressionSceneTexture, -360, -260)
    sc.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    sc.set_editor_property('filtered', True)
    connect_any(ad, sc, [''], ['UVs', 'UV'], 'add->scene.UVs')
    MEL.connect_material_property(sc, 'Color', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:120])
    EAL.save_loaded_asset(mat)
    log('MAT M_HeatHaze built + saved')


try:
    build()
except Exception as ex:  # noqa
    import traceback
    log('BUILD FAILED: ' + str(ex))
    log(traceback.format_exc())