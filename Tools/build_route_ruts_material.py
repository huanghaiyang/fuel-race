"""P86: build M_RouteRuts — multiply-blended UNLIT route ruts (印痕).

Why rewritten: P22..P85 used BLEND_TRANSLUCENT + surface-per-pixel lighting + DepthFade(8cm). The ribbon sits
0.2..7 cm above the ground, i.e. INSIDE the depth-fade band, so most of its opacity was faded away; the lit
translucent surface also picked up different shading than the terrain and read as a flat painted strip with
no depth. P86 switches to the same proven embedded-shading approach as M_RutDeform / M_TireTrack:
  BLEND_MODULATE + MSM_UNLIT, Emissive = lerp(white, modColour, weight), Opacity = 1.
modColour is derived analytically from UV.x (cross-section) and UV.y (along path):
  * twin wheel grooves at u=0.28/0.72: deep dark core (down to ~0.40x) + darker compacted walls
  * outer sand lips (|d|~1.3): slight bright rim (~+7%) sells the pushed-up ridge catching light
  * centre sand ridge u=0.50: slightly darkened lee side
  * along-path breathing + fine sand grain break-up (no uniform stripe)
VertexColor.A = coverage feather/strength from FuelSinaiRuts.cpp. No DepthFade, no lighting, no specular, no
bright flakes; it multiplies whatever ground (sand/gravel/packed pad) is already rendered, at any time of day.
Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_route_ruts_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-RUTS-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def main():
    path = BASE + '/Materials/M_RouteRuts'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_RouteRuts', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MODULATE)
    mat.set_editor_property('two_sided', False)
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1500, -180)
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1500, 120)
    shade = expr(mat, unreal.MaterialExpressionCustom, -950, 0)
    shade.set_editor_property('code',
        'float u = saturate(UV.x);\n'
        'float d1 = (u - 0.28) / 0.085;\n'
        'float d2 = (u - 0.72) / 0.085;\n'
        'float core = exp(-pow(d1 / 0.42, 2.0)) + exp(-pow(d2 / 0.42, 2.0));\n'
        'float wall = exp(-pow((abs(d1) - 1.34) / 0.46, 2.0)) + exp(-pow((abs(d2) - 1.34) / 0.46, 2.0));\n'
        'float bed  = exp(-pow((u - 0.50) / 0.36, 2.0));\n'
        'float ridge = exp(-pow((u - 0.50) / 0.060, 2.0));\n'
        'float along = 0.80 + 0.20 * sin(UV.y * 4.2 + 1.1 * sin(UV.y * 2.7 + 0.7));\n'
        'float grain = 0.94 + 0.06 * sin(UV.x * 313.0 + 2.1 * sin(UV.y * 157.0)) * sin(UV.y * 271.0 + 1.7 * sin(UV.x * 89.0));\n'
        'float dark = saturate(core) * 0.58 * along + saturate(bed) * 0.10 + saturate(ridge) * 0.10;\n'
        'float m = 1.0 - dark * grain + saturate(wall) * 0.075;\n'
        'm = clamp(m, 0.28, 1.08);\n'
        'float3 col = float3(m, m * 0.985, m * 0.955);\n'
        'return lerp(float3(1.0, 1.0, 1.0), col, saturate(VA * 1.55));')
    shade.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    ins = []
    for nm in ('UV', 'VA'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ins.append(ci)
    shade.set_editor_property('inputs', ins)
    MEL.connect_material_expressions(tc, '', shade, 'UV')
    MEL.connect_material_expressions(vc, 'A', shade, 'VA')
    MEL.connect_material_property(shade, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(const(mat, 1.0, -900, -260), '', unreal.MaterialProperty.MP_OPACITY)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_RouteRuts built: BLEND_MODULATE + UNLIT, embedded groove/lip shading from UV + VertexColor.A')


main()
