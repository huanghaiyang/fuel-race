"""P80: build dedicated /Game/FuelRace/Materials/M_RutDeform for the near-field rut deform patch.

Root cause of the persistent bright mosaic / "亮片" behind the car: RutDeformMesh used M_SinaiGroundBlend
(translucent LIT, T_PH_DuneSand texture + Tint from terrain ColorAt). A separately lit translucent patch cannot
match the underlying terrain/road/overlay shading (different texture set, no matching shadows, specular 0.30,
T_PH_DuneSand_N + per-vertex normals) -> visible bright beige polygons / sparkles wherever ruts exist.

Fix (same proven approach as M_TireTrack P46): BLEND_Modulate + Unlit. The patch multiplies the already-rendered
scene colour (terrain/road/overlay + lighting + shadows + weather) by a per-vertex modulation derived from the real
rut height field:
  VC.rgb = darkening for grooves (compacted sand), slightly lighter for pushed-up lips (never a foreign colour)
  VC.a   = coverage feather from |delta|
  Emissive = lerp(float3(1,1,1), VC.rgb * grain, VC.a)
No lighting, no specular, no normal map -> zero bright flakes; colour matches any surface (packed dirt, dune sand,
coastal sand, even start pad) and time of day.

Note: geometry deformation of the 113x113 (0.5 m) mesh is unchanged (still a real displaced height mesh);
only its shading is made embedded.
Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_rutdeform_material.py -unattended -nosplash -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-RUTDEFMAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def main():
    path = BASE + '/Materials/M_RutDeform'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_RutDeform', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        log('FAILED create')
        return
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MODULATE)
    mat.set_editor_property('two_sided', False)
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    tc = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1500, 120)
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1500, -200)
    custom = expr(mat, unreal.MaterialExpressionCustom, -950, 0)
    custom.set_editor_property('code',
        'float2 uv = UV;\n'
        'float n = sin(uv.x * 173.0 + 1.7 * sin(uv.y * 37.0)) * sin(uv.y * 191.0 + 1.3 * sin(uv.x * 29.0));\n'
        'float grain = 0.95 + 0.05 * n;\n'
        'float3 col = VC.rgb * grain;\n'
        'return lerp(float3(1.0, 1.0, 1.0), col, saturate(VA));')
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    ins = []
    for nm in ('UV', 'VC', 'VA'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ins.append(ci)
    custom.set_editor_property('inputs', ins)
    MEL.connect_material_expressions(tc, '', custom, 'UV')
    MEL.connect_material_expressions(vc, '', custom, 'VC')
    MEL.connect_material_expressions(vc, 'A', custom, 'VA')
    MEL.connect_material_property(custom, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    one = expr(mat, unreal.MaterialExpressionConstant, -900, -260)
    one.set_editor_property('r', 1.0)
    MEL.connect_material_property(one, '', unreal.MaterialProperty.MP_OPACITY)
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('built M_RutDeform (Modulate+Unlit, vertex-colour embedded rut modulation)')


try:
    main()
except Exception as ex:
    import traceback
    log('FAILED %s\n%s' % (ex, traceback.format_exc()))