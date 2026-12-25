"""Rebuild Sharm El-Sheikh city buildings with real PBR materials.

1. Re-imports the five regenerated building FBX (SM_Sinai_Building_A-D / SM_Sinai_Mosque) from
   RawAssets/Meshes (world-scale box UVs baked by ArtSource/Blender/build_sinai.py --only-buildings).
2. Imports the Poly Haven CC0 wall PBR sets (downloaded by Tools/fetch_building_textures.py) as
   T_Sinai_Wall{Plaster,Terracotta,White,Sandstone,Concrete}{,_N,_R,_AO}.
3. Builds the master material /Game/FuelRace/Materials/M_BuildingPBR:
       BaseColor = BaseTex.rgb * AOTex.r * Tint        Normal = NormalTex
       Roughness = saturate(RoughTex.r * RoughMul)     Metallic / Specular scalar params
       UV = TexCoord * UVMul (per-set tile scale, defaults to the real-world coverage)

Run:  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_building_pbr.py -unattended -nosplash
Idempotent: replaces the five mesh assets, the twenty wall textures and M_BuildingPBR.
"""
import os
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
PH_DIR = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()

BUILDINGS = ['SM_Sinai_Building_A', 'SM_Sinai_Building_B', 'SM_Sinai_Building_C', 'SM_Sinai_Building_D', 'SM_Sinai_Mosque']

# (logical slot key, texture prefix, Poly Haven id, tile scale relative to the 3 m box-UV grid)
WALLS = [
    ('Plaster', 'T_Sinai_WallPlaster', 'beige_wall_002', 1.00),
    ('Terracotta', 'T_Sinai_WallTerracotta', 'red_plaster_weathered', 1.50),
    ('White', 'T_Sinai_WallWhite', 'plastered_wall', 1.50),
    ('Sandstone', 'T_Sinai_WallSandstone', 'large_sandstone_blocks', 1.00),
    ('Concrete', 'T_Sinai_WallConcrete', 'concrete_wall_004', 1.50),
]
MAPS = [('diff', '', True), ('nor_dx', '_N', False), ('rough', '_R', False), ('ao', '_AO', False)]


def log(m):
    unreal.log('[FR-BLDPBR] ' + str(m))


def step(name, fn):
    try:
        fn()
        log('OK   ' + name)
    except Exception:
        log('FAIL ' + name + '\n' + traceback.format_exc())


# ------------------------------------------------------------------ meshes
def import_meshes():
    for name in BUILDINGS:
        fp = os.path.join(MESH_DIR, name + '.fbx')
        if not os.path.exists(fp):
            log('MESH FILE MISSING: ' + fp)
            continue
        task = unreal.AssetImportTask()
        task.filename = fp
        task.destination_path = BASE + '/Meshes'
        task.destination_name = name
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = True
        ui = unreal.FbxImportUI()
        ui.import_mesh = True
        ui.import_as_skeletal = False
        ui.import_materials = False
        ui.import_textures = False
        ui.import_animations = False
        ui.automated_import_should_detect_type = False
        ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
        smd = ui.static_mesh_import_data
        smd.combine_meshes = True
        smd.auto_generate_collision = False
        smd.generate_lightmap_u_vs = False
        smd.remove_degenerates = True
        try:
            smd.convert_scene = True
        except Exception:
            pass
        try:
            smd.build_nanite = False
        except Exception:
            pass
        task.options = ui
        AT.import_asset_tasks([task])
        path = BASE + '/Meshes/' + name
        sm = EAL.load_asset(path)
        if not sm:
            log('MESH MISSING after import: ' + name)
            continue
        try:
            EAL.save_asset(path, False)
        except Exception as e:
            log('save %s: %s' % (name, e))
        try:
            b = sm.get_bounds()
            org, ext = b.origin, b.box_extent
            slots = [str(m.material_slot_name) for m in sm.get_editor_property('static_materials')]
            log('MESH %-20s origin=(%.1f,%.1f,%.1f) size_m=(%.2f,%.2f,%.2f) slots=%s' % (
                name, org.x, org.y, org.z, ext.x * 2 / 100.0, ext.y * 2 / 100.0, ext.z * 2 / 100.0, ','.join(slots)))
        except Exception as e:
            log('bounds %s: %s' % (name, e))


# ------------------------------------------------------------------ textures
def import_textures():
    tasks = []
    for _key, prefix, ph_id, _sc in WALLS:
        for suffix, tex_sfx, _srgb in MAPS:
            fp = os.path.join(PH_DIR, '%s_%s_2k.jpg' % (ph_id, suffix))
            if not os.path.exists(fp):
                log('TEX FILE MISSING: ' + fp)
                continue
            task = unreal.AssetImportTask()
            task.filename = fp
            task.destination_path = BASE + '/Textures'
            task.destination_name = prefix + tex_sfx
            task.replace_existing = True
            task.automated = True
            task.save = True
            tasks.append(task)
    for i in range(0, len(tasks), 6):
        AT.import_asset_tasks(tasks[i:i + 6])
    for _key, prefix, _ph_id, _sc in WALLS:
        for _suffix, tex_sfx, srgb in MAPS:
            nm = prefix + tex_sfx
            tex = EAL.load_asset(BASE + '/Textures/' + nm)
            if not tex:
                log('TEX MISSING after import: ' + nm)
                continue
            try:
                if tex_sfx == '_N':
                    tex.set_editor_property('srgb', False)
                    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
                    try:
                        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
                    except Exception:
                        pass
                elif tex_sfx in ('_R', '_AO'):
                    tex.set_editor_property('srgb', False)
                    try:
                        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
                    except Exception:
                        pass
                    try:
                        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
                    except Exception:
                        pass
                else:
                    tex.set_editor_property('srgb', True)
                try:
                    tex.set_editor_property('max_texture_size', 0)
                except Exception:
                    pass
                try:
                    tex.set_editor_property('never_stream', True)
                except Exception:
                    pass
                EAL.save_loaded_asset(tex)
                log('TEX  %-28s %dx%d srgb=%s' % (nm, tex.blueprint_get_size_x(), tex.blueprint_get_size_y(), srgb))
            except Exception as e:
                log('tex setting fail %s: %s' % (nm, e))


# ------------------------------------------------------------------ material
def _expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def _binop(mat, cls, a, aout, b, bout, x, y):
    e = _expr(mat, cls, x, y)
    MEL.connect_material_expressions(a, aout, e, 'A')
    MEL.connect_material_expressions(b, bout, e, 'B')
    return e


def _vec_param(mat, name, default, x, y):
    e = _expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3]))
    return e


def _scalar_param(mat, name, default, x, y):
    e = _expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def _tex_param(mat, pname, default_tex, sampler, x, y, uv_node=None):
    e = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    if default_tex:
        e.set_editor_property('texture', default_tex)
    e.set_editor_property('sampler_type', sampler)
    if uv_node is not None:
        try:
            MEL.connect_material_expressions(uv_node, '', e, 'UVs')
        except Exception as ex:
            log('uv connect %s: %s' % (pname, str(ex)[:120]))
    return e


def parallax_uv(m, uv_node, uvmul_node):
    """P20: parallax-shifted UV (wall tangent frame).  HeightTex = Poly Haven displacement <prefix>_H (TC_GRAYSCALE,
    SAMPLERTYPE_LINEAR_GRAYSCALE, imported by Tools/import_height_maps.py).  The buildings use a 3 m box-UV grid, so
    one UV tile spans 3 / UVMul metres and a relief of ParallaxDepth metres is ParallaxDepth * UVMul / 3 UV units."""
    cam = _expr(m, unreal.MaterialExpressionCameraPositionWS, -1500, -560)
    wp = _expr(m, unreal.MaterialExpressionWorldPosition, -1500, -640)
    nws = _expr(m, unreal.MaterialExpressionVertexNormalWS, -1500, -720)
    tws = _expr(m, unreal.MaterialExpressionVertexTangentWS, -1500, -800)
    pdepth = _scalar_param(m, 'ParallaxDepth', 0.02, -1500, -880)
    ppar = _scalar_param(m, 'Parallax', 1.0, -1500, -940)
    htex = None
    for nm in ('T_Sinai_WallPlaster_H', 'T_Sinai_WallConcrete_H'):
        htex = EAL.load_asset(BASE + '/Textures/' + nm)
        if htex:
            break
    th = _expr(m, unreal.MaterialExpressionTextureObjectParameter, -1500, 560)
    th.set_editor_property('parameter_name', 'HeightTex')
    if htex:
        th.set_editor_property('texture', htex)
    try:
        th.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    except Exception as ex:
        log('HeightTex sampler_type: %s' % str(ex)[:140])
    code = (
        'float3 V = normalize(CamPos - WP);\n'
        'float3 N = normalize(NWS);\n'
        'float3 T = normalize(TWS);\n'
        'float3 B = normalize(cross(N, T));\n'
        'float3 vt = float3(dot(V, T), dot(V, B), dot(V, N));\n'
        'float h = Texture2DSample(HeightTex, HeightTexSampler, UV).r - 0.5;\n'
        'float2 off = -(vt.xy / max(abs(vt.z), 0.30) * sign(vt.z)) * (h * ParallaxDepth * UVMul / 3.0);\n'
        'off = clamp(off, float2(-0.06, -0.06), float2(0.06, 0.06));\n'
        'return UV + off * Parallax;\n')
    custom = _expr(m, unreal.MaterialExpressionCustom, -1250, -560)
    custom.set_editor_property('code', code)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    ins = ['UV', 'WP', 'CamPos', 'NWS', 'TWS', 'HeightTex', 'ParallaxDepth', 'Parallax', 'UVMul']
    ci_list = []
    for nm in ins:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ci_list.append(ci)
    custom.set_editor_property('inputs', ci_list)
    conns = [('UV', uv_node), ('WP', wp), ('CamPos', cam), ('NWS', nws), ('TWS', tws), ('HeightTex', th),
             ('ParallaxDepth', pdepth), ('Parallax', ppar), ('UVMul', uvmul_node)]
    for nm, node in conns:
        MEL.connect_material_expressions(node, '', custom, nm)
    return custom


def build_material():
    path = BASE + '/Materials/M_BuildingPBR'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_BuildingPBR', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    tc = _expr(m, unreal.MaterialExpressionTextureCoordinate, -1500, -320)
    uvmul = _scalar_param(m, 'UVMul', 1.0, -1500, -180)
    uv = _binop(m, unreal.MaterialExpressionMultiply, tc, '', uvmul, '', -1280, -260)
    uv_p = parallax_uv(m, uv, uvmul)

    t_bc = _tex_param(m, 'BaseTex', EAL.load_asset(BASE + '/Textures/T_Sinai_WallPlaster'),
                      unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1020, -460, uv_p)
    t_n = _tex_param(m, 'NormalTex', EAL.load_asset(BASE + '/Textures/T_Sinai_WallPlaster_N'),
                     unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1020, -180, uv_p)
    t_r = _tex_param(m, 'RoughTex', EAL.load_asset(BASE + '/Textures/T_Sinai_WallPlaster_R'),
                     unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -1020, 100, uv_p)
    t_ao = _tex_param(m, 'AOTex', EAL.load_asset(BASE + '/Textures/T_Sinai_WallPlaster_AO'),
                      unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -1020, 380, uv_p)

    tint = _vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -1020, -720)
    base_t = _binop(m, unreal.MaterialExpressionMultiply, t_bc, 'RGB', tint, '', -660, -560)
    # AO is blended in softly (Lerp(1, AO, AOStrength)) so cavity dirt never crushes shaded facades to black.
    ao_str = _scalar_param(m, 'AOStrength', 0.85, -1020, 300)
    ao_one = _expr(m, unreal.MaterialExpressionConstant, -1020, 180)
    ao_one.set_editor_property('r', 1.0)
    ao_lerp = _expr(m, unreal.MaterialExpressionLinearInterpolate, -760, 240)
    MEL.connect_material_expressions(ao_one, '', ao_lerp, 'A')
    MEL.connect_material_expressions(t_ao, 'R', ao_lerp, 'B')
    MEL.connect_material_expressions(ao_str, '', ao_lerp, 'Alpha')
    base_ao = _binop(m, unreal.MaterialExpressionMultiply, base_t, '', ao_lerp, '', -420, -420)
    MEL.connect_material_property(base_ao, '', unreal.MaterialProperty.MP_BASE_COLOR)
    # P12: also feed the AO map into the Ambient Occlusion pin (indirect light) - it was only mixed into base colour
    MEL.connect_material_property(ao_lerp, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    r_mul = _scalar_param(m, 'RoughMul', 1.0, -1020, 660)
    r0 = _binop(m, unreal.MaterialExpressionMultiply, t_r, 'R', r_mul, '', -660, 180)
    r_sat = _expr(m, unreal.MaterialExpressionSaturate, -420, 180)
    MEL.connect_material_expressions(r0, '', r_sat, '')
    MEL.connect_material_property(r_sat, '', unreal.MaterialProperty.MP_ROUGHNESS)

    met = _scalar_param(m, 'Metallic', 0.0, -660, 420)
    MEL.connect_material_property(met, '', unreal.MaterialProperty.MP_METALLIC)
    spec = _scalar_param(m, 'Specular', 0.35, -660, 540)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)
    MEL.connect_material_property(t_n, 'RGB', unreal.MaterialProperty.MP_NORMAL)

    try:
        m.set_editor_property('two_sided', False)
    except Exception:
        pass
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(m)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:120])
    EAL.save_loaded_asset(m)
    log('M_BuildingPBR rebuilt')


def main():
    if os.environ.get('FR_BLD_MAT_ONLY'):
        step('build_material', build_material)
        return
    step('import_meshes', import_meshes)
    step('import_textures', import_textures)
    step('build_material', build_material)
    log('DONE')


if __name__ == '__main__':
    main()