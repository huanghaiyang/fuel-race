"""Rebuild M_TireTrack (P46 v7) — multiplicative ground-darkening press mark for live tyre tracks.

Why Modulate + Unlit: a translucent Alpha-blended ribbon is lit independently from the terrain, so it reads as a
raised bright ribbon / plastic tube and ignores dust shadows. BLEND_Modulate multiplies the scene colour that is
already there (terrain texture + sun + dust shade):  Out = SceneColor * Emissive.  So the mark is always embedded.

C++ (FuelSinaiRoad.cpp UpdateTireTracks v6) writes per-vertex colour:
  RGB = darkening ratio (TintK, TintK*0.96, TintK*0.90)  — slightly warmer as the sand gets compacted
  A   = coverage weight (AlphaK * breakup * depth * slip)
UV.x runs across one wheel mark (0..1), UV.y runs along it (1 unit = 6 m, accumulated in FuelSinaiRoad.cpp).

Graph (built from plain nodes so only UV goes through Custom expressions):
  weightFn(UV)  -> edge(u) * (0.55+0.45*core2(u)) * (0.70+0.30*n1) * (0.85+0.15*n2)      [float1]
  colFn(UV)     -> (1-0.12*core(u)) * (1+0.10*lip(u)) * (0.94+0.06*n1) * (0.95+0.05*rib)  [float3]
  w             = weightFn * VertexColor.A
  shaped        = VertexColor.RGB * colFn
  Emissive      = Lerp(A = (1,1,1), B = shaped, Alpha = w)
    core = wide gaussian at u = 0.5 (pressed centre -> darker & stronger)
    lip  = two narrow gaussians at u = 0.14 / 0.86 (pushed-out crumbs -> a touch lighter)
    rib  = tyre tread ribs across u (6 half-periods)
    n1   = slow along-path breathing, n2 = mid-frequency breakup
    edge = smooth feather over the outer 22 % each side so the mark melts into the sand
NOTE: HLSL pow(negative, 2.0) is NaN -> always write gaussians as exp(-a*a).
Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/upgrade_tiretracks_material.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-TIRETRACK-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def custom(mat, code, out_type, x, y):
    c = expr(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property('code', code)
    c.set_editor_property('output_type', out_type)
    i0 = unreal.CustomInput(); i0.set_editor_property('input_name', 'UV')
    c.set_editor_property('inputs', [i0])
    return c


def main():
    path = BASE + '/Materials/M_TireTrack'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_TireTrack', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    # set shading model first so the material never compiles as lit + modulate
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MODULATE)
    mat.set_editor_property('two_sided', False)
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1900, -260)
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1900, 320)

    weight = custom(mat,
                    'float u = saturate(UV.x);\n'
                    'float e3 = (u - 0.50) / 0.30;\n'
                    'float core2 = exp(-e3 * e3);\n'
                    'float n1 = sin(UV.y * 4.7 + 1.6 * sin(UV.y * 1.9 + 0.8));\n'
                    'float n2 = sin(UV.y * 19.0 + 2.1 * sin(UV.x * 5.0 + UV.y * 1.1));\n'
                    'float edge = smoothstep(0.0, 0.18, u) * smoothstep(0.0, 0.18, 1.0 - u);\n'
                    'float body = 0.55 + 0.45 * core2;\n'
                    'float along = 0.70 + 0.30 * n1;\n'
                    'float streak = 0.85 + 0.15 * n2;\n'
                    'return saturate(edge * body * along * streak);',
                    unreal.CustomMaterialOutputType.CMOT_FLOAT1, -1350, -120)
    MEL.connect_material_expressions(tc, '', weight, 'UV')

    colmul = custom(mat,
                    'float u = saturate(UV.x);\n'
                    'float d = (u - 0.50) / 0.27;\n'
                    'float core = exp(-d * d);\n'
                    'float a1 = (u - 0.14) / 0.075;\n'
                    'float a2 = (u - 0.86) / 0.075;\n'
                    'float lip = exp(-a1 * a1) + exp(-a2 * a2);\n'
                    'float n1 = sin(UV.y * 4.7 + 1.6 * sin(UV.y * 1.9 + 0.8));\n'
                    'float rib = sin(3.14159 * u * 6.0 + 0.8 * n1);\n'
                    'float m = 1.0 - 0.16 * core;\n'
                    'm *= 1.0 + 0.14 * lip;\n'
                    'm *= 0.94 + 0.06 * n1;\n'
                    'm *= 0.95 + 0.05 * rib;\n'
                    'return float3(m, m, m);',
                    unreal.CustomMaterialOutputType.CMOT_FLOAT3, -1350, 120)
    MEL.connect_material_expressions(tc, '', colmul, 'UV')

    # w = weight * VC.A  (VertexColor alpha pin is a separate scalar output)
    wmul = expr(mat, unreal.MaterialExpressionMultiply, -850, -120)
    MEL.connect_material_expressions(weight, '', wmul, 'A')
    MEL.connect_material_expressions(vc, 'A', wmul, 'B')
    ws = expr(mat, unreal.MaterialExpressionSaturate, -650, -120)
    MEL.connect_material_expressions(wmul, '', ws, '')

    # shaped = VC.RGB * colmul
    shaped = expr(mat, unreal.MaterialExpressionMultiply, -650, 160)
    MEL.connect_material_expressions(vc, '', shaped, 'A')
    MEL.connect_material_expressions(colmul, '', shaped, 'B')

    one = expr(mat, unreal.MaterialExpressionConstant3Vector, -650, 380)
    one.set_editor_property('constant', unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    lerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -350, 120)
    MEL.connect_material_expressions(one, '', lerp, 'A')
    MEL.connect_material_expressions(shaped, '', lerp, 'B')
    MEL.connect_material_expressions(ws, '', lerp, 'Alpha')
    MEL.connect_material_property(lerp, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # Opacity pin is unused by the RGB modulate blend state, but keep it defined for clarity.
    MEL.connect_material_property(const(mat, 1.0, -520, -280), '', unreal.MaterialProperty.MP_OPACITY)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_TireTrack rebuilt (P46 v7): BLEND_Modulate + Unlit, Emissive = lerp(1, VC.rgb*colmul, weight*VC.a)')


main()