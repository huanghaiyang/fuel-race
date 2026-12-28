"""P65: upgrade /Game/FuelRace/Materials/M_FuelVehiclePBR with car-paint metallic / gloss controls.

The vehicle master material previously wired ORMTex straight into Roughness (G) / Metallic (B), so whatever the
baked atlas said was final: the body paint read as satin plastic (metallic 0, roughness ~0.60) and the rims'
painted faces could not pick up any metal highlight.  This script inserts a small modulation chain between the
ORM sample and the material outputs and exposes four scalar parameters (all default to neutral values, so
existing MIDs that do not set them behave exactly like before):

    RoughKeep = saturate((G - 0.72) * 12.5)                 // 1 for rubber / very rough surfaces, 0 otherwise
    Metallic  = saturate(B * MetallicScale + MetallicAdd * (1 - RoughKeep))
    Roughness = max( lerp(G * RoughnessScale, G, RoughKeep), RoughnessMin )

Because the wetness injection (Tools/add_wetness_to_materials.py) swaps MP_ROUGHNESS / MP_BASECOLOR to its own
FRWet chain, this script first strips the FRWet nodes from M_FuelVehiclePBR and the caller must re-run
add_wetness_to_materials.py right after (it is idempotent and restores the wet chain on top of the new roughness).

Idempotent: every node it creates carries description 'P65Metal'; a re-run deletes and rebuilds them.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/upgrade_vehicle_metal.py -unattended -nosplash -NoZenAutoLaunch -DDC-ForceMemoryCache
"""
import unreal

MAT_PATH = '/Game/FuelRace/Materials/M_FuelVehiclePBR.M_FuelVehiclePBR'
TAG = 'P65Metal'
WET_TAG = 'FRWet'

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-VEHMETAL] ' + str(m))


def expr(mat, cls, x, y):
    e = MEL.create_material_expression(mat, cls, x, y)
    try:
        e.set_editor_property('desc', TAG)
    except Exception:
        pass
    return e


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def mul(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def add(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionAdd, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def sub(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionSubtract, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def maximum(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMax, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def lerp(mat, a, b, alpha, x, y):
    e = expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    MEL.connect_material_expressions(alpha, '', e, 'Alpha')
    return e


def saturate(mat, a, x, y):
    e = expr(mat, unreal.MaterialExpressionSaturate, x, y)
    MEL.connect_material_expressions(a, '', e, '')
    return e


def mask_ch(mat, src, r, g, b, x, y):
    e = expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    e.set_editor_property('r', r)
    e.set_editor_property('g', g)
    e.set_editor_property('b', b)
    e.set_editor_property('a', False)
    MEL.connect_material_expressions(src, '', e, '')
    return e


def cleanup(mat):
    removed = 0
    try:
        exprs = list(MEL.get_material_expressions(mat))
    except Exception:
        exprs = []
    for e in exprs:
        try:
            d = str(e.get_editor_property('desc'))
        except Exception:
            d = ''
        if d in (TAG, WET_TAG):
            # first disconnect so property pins never point at a deleted node
            try:
                MEL.disconnect_material_expressions(e)
            except Exception:
                pass
            try:
                MEL.delete_material_expression(mat, e)
                removed += 1
            except Exception:
                pass
    return removed


def main():
    mat = EAL.load_asset(MAT_PATH)
    if not mat:
        log('MISSING ' + MAT_PATH)
        return
    removed = cleanup(mat)
    log('cleaned %d old nodes' % removed)

    # P66 修复：cleanup 删掉 FRWet 根节点后 MP_BASE_COLOR 引脚会悬空 → 车体变黑。这里先把 BaseColor 接回 BaseColorTex，
    # 随后 add_wetness_to_materials.py（已修好穿透旧链）会把湿润基色链重新注入。
    bc_node = None
    for e in MEL.get_material_expressions(mat):
        try:
            if isinstance(e, unreal.MaterialExpressionTextureSampleParameter2D) and str(e.get_editor_property('parameter_name')) == 'BaseColorTex':
                bc_node = e
                break
        except Exception:
            pass
    if bc_node is not None:
        try:
            MEL.connect_material_property(bc_node, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
            log('MP_BASE_COLOR reconnected to BaseColorTex')
        except Exception as ex:
            log('BaseColor reconnect failed: %s' % ex)

    # locate the ORM texture sample parameter (keep whatever textures / params the MID already uses)
    orm = None
    for e in MEL.get_material_expressions(mat):
        try:
            if isinstance(e, unreal.MaterialExpressionTextureSampleParameter2D) and str(e.get_editor_property('parameter_name')) == 'ORMTex':
                orm = e
                break
        except Exception:
            pass
    if not orm:
        log('FAILED: ORMTex sample node not found')
        return

    # inputs from the ORM atlas (R=AO, G=Roughness, B=Metallic)
    g_ch = mask_ch(mat, orm, False, True, False, -900, 140)
    b_ch = mask_ch(mat, orm, False, False, True, -900, 220)

    # RoughKeep = saturate((G - 0.72) * 12.5)  -> 0 for paint / trim / glass, 1 for rubber & very rough surfaces
    keep_start = const(mat, 0.72, -900, 320)
    keep_range = const(mat, 12.5, -900, 400)
    k_sub = sub(mat, g_ch, keep_start, -760, 160)
    k_mul = mul(mat, k_sub, keep_range, -620, 160)
    keep = saturate(mat, k_mul, -480, 160)

    # Metallic = saturate(B * MetallicScale + MetallicAdd * (1 - Keep))
    met_scale = scalar_param(mat, 'MetallicScale', 1.0, -760, 260)
    met_add = scalar_param(mat, 'MetallicAdd', 0.0, -760, 400)
    met_b = mul(mat, b_ch, met_scale, -620, 260)
    inv_keep = expr(mat, unreal.MaterialExpressionOneMinus, -480, 300)
    MEL.connect_material_expressions(keep, '', inv_keep, '')
    add_masked = mul(mat, met_add, inv_keep, -360, 320)
    met_sum = add(mat, met_b, add_masked, -240, 260)
    metal = saturate(mat, met_sum, -120, 260)
    MEL.connect_material_property(metal, '', unreal.MaterialProperty.MP_METALLIC)

    # Roughness = max(lerp(G * RoughnessScale, G, Keep), RoughnessMin)
    r_scale = scalar_param(mat, 'RoughnessScale', 1.0, -760, 520)
    r_min_p = scalar_param(mat, 'RoughnessMin', 0.0, -760, 640)
    r_scaled = mul(mat, g_ch, r_scale, -620, 520)
    r_lerp = lerp(mat, r_scaled, g_ch, keep, -480, 520)
    rough = maximum(mat, r_lerp, r_min_p, -340, 520)
    MEL.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)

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
    log('M_FuelVehiclePBR upgraded: MetallicScale/MetallicAdd/RoughnessScale/RoughnessMin + RoughKeep(0.72,12.5); REMEMBER to re-run add_wetness_to_materials.py')


try:
    main()
except Exception as ex:  # noqa
    import traceback
    log('FAILED: %s' % ex)
    log(traceback.format_exc())