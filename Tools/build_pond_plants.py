"""P98: import water noise textures + generated pond aquatic plant meshes into UE,
and build the vertex-colored M_AquaticPlant material.

Inputs:
  .tmp/p98_tex/T_WaterNoise.png / T_WaterNoise_N.png
  .tmp/p98_assets/SM_FH_Reed01.fbx, SM_FH_LilyPad01.fbx, SM_FH_DuckweedMat01.fbx

Outputs:
  /Game/FuelRace/Textures/T_WaterNoise, T_WaterNoise_N
  /Game/FuelRace/Materials/M_AquaticPlant
  /Game/FuelRace/Scatter/SM_FH_Reed01, SM_FH_LilyPad01, SM_FH_DuckweedMat01

Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_pond_plants.py -AllowCommandletRendering -unattended -nosplash
"""
import json
import os
import traceback

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
TEX_DIR = os.path.join(ROOT, '.tmp', 'p98_tex')
MESH_DIR = os.path.join(ROOT, '.tmp', 'p98_assets')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-P98] ' + str(m))


def import_tex(src, name, kind):
    if not os.path.exists(src):
        log('MISSING TEX ' + src)
        return None
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/' + name)
    if not tex:
        log('TEX IMPORT FAILED ' + name)
        return None
    try:
        if kind == 'normal':
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        elif kind == 'mask':
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    except Exception as ex:
        log('tex prop %s: %s' % (name, ex))
    EAL.save_loaded_asset(tex)
    log('TEX %s ok' % name)
    return tex


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def build_aquatic_plant_material():
    path = BASE + '/Materials/M_AquaticPlant'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_AquaticPlant', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    m.set_editor_property('two_sided', True)

    vc = expr(m, unreal.MaterialExpressionVertexColor, -720, -180)
    tint = expr(m, unreal.MaterialExpressionVectorParameter, -720, 20)
    tint.set_editor_property('parameter_name', 'Tint')
    tint.set_editor_property('default_value', unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    mul = expr(m, unreal.MaterialExpressionMultiply, -420, -110)
    MEL.connect_material_expressions(vc, 'RGB', mul, 'A')
    MEL.connect_material_expressions(tint, '', mul, 'B')
    MEL.connect_material_property(mul, '', unreal.MaterialProperty.MP_BASE_COLOR)

    r = expr(m, unreal.MaterialExpressionScalarParameter, -420, 120)
    r.set_editor_property('parameter_name', 'Roughness')
    r.set_editor_property('default_value', 0.48)
    MEL.connect_material_property(r, '', unreal.MaterialProperty.MP_ROUGHNESS)

    sp = expr(m, unreal.MaterialExpressionScalarParameter, -420, 220)
    sp.set_editor_property('parameter_name', 'Specular')
    sp.set_editor_property('default_value', 0.34)
    MEL.connect_material_property(sp, '', unreal.MaterialProperty.MP_SPECULAR)

    mt = expr(m, unreal.MaterialExpressionConstant, -420, 320)
    mt.set_editor_property('r', 0.0)
    MEL.connect_material_property(mt, '', unreal.MaterialProperty.MP_METALLIC)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception as ex:
            log('usage %s: %s' % (prop, ex))
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m)
    log('MAT M_AquaticPlant built')
    return m


def import_mesh(name, mat):
    src = os.path.join(MESH_DIR, name + '.fbx')
    if not os.path.exists(src):
        log('MISSING MESH ' + src)
        return None
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Scatter'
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
    smd.remove_degenerates = False
    for prop, val in (('convert_scene', True), ('build_nanite', False)):
        try:
            smd.set_editor_property(prop, val)
        except Exception:
            pass
    task.options = ui
    AT.import_asset_tasks([task])
    sm = EAL.load_asset(BASE + '/Scatter/' + name)
    if not sm:
        log('MESH IMPORT FAILED ' + name)
        return None
    sm.set_material(0, mat)
    try:
        mats = sm.get_editor_property('static_materials')
        for i in range(1, len(mats)):
            sm.set_material(i, mat)
    except Exception:
        pass
    EAL.save_loaded_asset(sm)
    b = sm.get_bounds()
    o, e = b.origin, b.box_extent
    tris = 0
    try:
        tris = sm.get_num_triangles(0)
    except Exception:
        pass
    log('MESH %s org=(%.1f,%.1f,%.1f) extent=(%.1f,%.1f,%.1f) cm size_m=(%.3f,%.3f,%.3f) tris=%d' % (
        name, o.x, o.y, o.z, e.x, e.y, e.z, e.x * 2 / 100.0, e.y * 2 / 100.0, e.z * 2 / 100.0, tris))
    return sm


def main():
    import_tex(os.path.join(TEX_DIR, 'T_WaterNoise.png'), 'T_WaterNoise', 'mask')
    import_tex(os.path.join(TEX_DIR, 'T_WaterNoise_N.png'), 'T_WaterNoise_N', 'normal')
    mat = build_aquatic_plant_material()
    for nm in ('SM_FH_DuckweedMat01', 'SM_FH_LilyPad01', 'SM_FH_Reed01'):
        import_mesh(nm, mat)
    log('DONE')


try:
    main()
except Exception:
    log('EXC\n' + traceback.format_exc())
