"""P22: build M_RouteRuts — translucent, surface-per-pixel lit procedural route ruts (印痕).
Per-vertex colour carries the darkened compacted-sand tint in RGB and the opacity scale in A;
UV.x runs across the scar (0..1), UV.y along it (1 unit = 6 m, set in FuelSinaiRuts.cpp).
Opacity = profile(UV.x) * breakup(UV.y) * VertexColor.A
  profile  = twin wheel grooves (u = 0.28 / 0.72) + soft compacted bed, feathered at both edges
  breakup  = slow along-path breathing so the scar is never a uniform stripe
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
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('two_sided', False)
    try:
        mat.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception:
        try:
            mat.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
        except Exception as ex:
            log('translucency mode: %s' % ex)
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    # --- vertex colour: RGB = compacted-sand tint, A = opacity scale ---
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -900, 260)

    # P28 ("继续优化路线车辙痕迹"): press-down relief.  Beyond the twin grooves the vertex tint is shaded:
    #   * pushed-up lips just outside each groove (|d| ~ 1.55) are LIFTED toward raw sand colour (+75 %)
    #   * a thin dark core in the centre of each groove (-34 %) sells depth where the tyre actually sank in
    tc0 = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1300, -620)
    shade = expr(mat, unreal.MaterialExpressionCustom, -780, 120)
    shade.set_editor_property('code',
                              'float u = saturate(UV.x);\n'
                              'float3 c = VC;\n'
                              'float d1 = (u - 0.28) / 0.085;\n'
                              'float d2 = (u - 0.72) / 0.085;\n'
                              'float rim = exp(-pow((abs(d1) - 1.55) / 0.55, 2.0)) + exp(-pow((abs(d2) - 1.55) / 0.55, 2.0));\n'
                              'float core = exp(-pow(d1 / 0.34, 2.0)) + exp(-pow(d2 / 0.34, 2.0));\n'
                              'c *= (1.0 + 0.75 * saturate(rim));\n'
                              'c *= (1.0 - 0.34 * saturate(core));\n'
                              'return c;')
    shade.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inp0 = unreal.CustomInput()
    inp0.set_editor_property('input_name', 'UV')
    inp1 = unreal.CustomInput()
    inp1.set_editor_property('input_name', 'VC')
    shade.set_editor_property('inputs', [inp0, inp1])
    MEL.connect_material_expressions(tc0, '', shade, 'UV')
    MEL.connect_material_expressions(vc, '', shade, 'VC')
    MEL.connect_material_property(shade, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # --- opacity profile from UV ---
    tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1700, -260)
    custom = expr(mat, unreal.MaterialExpressionCustom, -1350, -260)
    custom.set_editor_property('code',
                               'float u = saturate(UV.x);\n'
                               'float d1 = (u - 0.28) / 0.085;\n'
                               'float d2 = (u - 0.72) / 0.085;\n'
                               'float d3 = (u - 0.50) / 0.34;\n'
                               'float twin = exp(-d1 * d1) + exp(-d2 * d2);\n'
                               'float bed = exp(-d3 * d3) * 0.50;\n'
                               'float prof = saturate(twin * 0.80 + bed);\n'
                               'float along = 0.72 + 0.28 * sin(UV.y * 4.2 + 1.1 * sin(UV.y * 2.7 + 0.7));\n'
                               'return prof * along;')
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    inp = unreal.CustomInput()
    inp.set_editor_property('input_name', 'UV')
    custom.set_editor_property('inputs', [inp])
    MEL.connect_material_expressions(tc, '', custom, 'UV')

    mul = expr(mat, unreal.MaterialExpressionMultiply, -750, -120)
    MEL.connect_material_expressions(custom, '', mul, 'A')
    MEL.connect_material_expressions(vc, 'A', mul, 'B')
    # P84：与地形相交处做 8cm 软深度淡出，避免硬穿入/硬边；凹陷本体仍由顶点抬起 + 轮沟剖面表现
    df = expr(mat, unreal.MaterialExpressionDepthFade, -600, -120)
    try:
        df.set_editor_property('fade_distance_default', 8.0)
    except Exception as ex:
        log('DepthFade distance prop: %s' % ex)
    MEL.connect_material_expressions(mul, '', df, 'Opacity')
    MEL.connect_material_property(df, '', unreal.MaterialProperty.MP_OPACITY)

    MEL.connect_material_property(const(mat, 0.95, -520, 40), '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(const(mat, 0.05, -520, 140), '', unreal.MaterialProperty.MP_SPECULAR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_RouteRuts built: translucent surface-lit, twin grooves, BaseColor = VertexColor.rgb, Opacity = profile(UV) * VertexColor.a')


main()