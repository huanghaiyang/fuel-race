"""P91-2: import the real CC0 tumbleweed model (grab3d.com, 14,798 tris, 2K PBR) as
/Game/FuelRace/Scatter/SM_FH_Tumbleweed and build /Game/FuelRace/Materials/M_Tumbleweed.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:\\sgames\\fuel-race\\Tools\\import_tumbleweed_model.py -unattended -nosplash -AllowCommandletRendering
"""
import os
import traceback

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SRC = os.path.join(ROOT, 'RawAssets', 'Meshes', 'Tumbleweed')
OBJ = os.path.join(SRC, 'obj')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-TUMBLEWEED-IMPORT] ' + str(m))


def import_tex(src, name, kind):
    if not os.path.exists(src):
        log('MISSING ' + src)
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
        log('TEX FAIL ' + name)
        return None
    if kind == 'normal':
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
    elif kind == 'mask':
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    else:
        tex.set_editor_property('srgb', True)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    EAL.save_loaded_asset(tex)
    return tex


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def build_material(tex_base, tex_nrm, tex_rgh, tex_met):
    path = BASE + '/Materials/M_Tumbleweed'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_Tumbleweed', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    m.set_editor_property('two_sided', True)
    # base colour
    tb = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -700, -260)
    tb.set_editor_property('parameter_name', 'Tex')
    tb.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if tex_base:
        tb.set_editor_property('texture', tex_base)
    tint = expr(m, unreal.MaterialExpressionVectorParameter, -700, -40)
    tint.set_editor_property('parameter_name', 'Tint')
    tint.set_editor_property('default_value', unreal.LinearColor(1.0, 0.97, 0.92, 1.0))
    mul = expr(m, unreal.MaterialExpressionMultiply, -380, -160)
    MEL.connect_material_expressions(tb, 'RGB', mul, 'A')
    MEL.connect_material_expressions(tint, '', mul, 'B')
    # slight warm desaturation toward dry-straw palette is kept mild so the 2K scan stays natural
    MEL.connect_material_property(mul, '', unreal.MaterialProperty.MP_BASE_COLOR)
    # normal
    tn = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -700, 220)
    tn.set_editor_property('parameter_name', 'NormalTex')
    tn.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if tex_nrm:
        tn.set_editor_property('texture', tex_nrm)
    MEL.connect_material_property(tn, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    # roughness
    tr = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -700, 480)
    tr.set_editor_property('parameter_name', 'RoughTex')
    tr.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if tex_rgh:
        tr.set_editor_property('texture', tex_rgh)
    rmask = expr(m, unreal.MaterialExpressionComponentMask, -420, 500)
    rmask.set_editor_property('r', True); rmask.set_editor_property('g', False)
    rmask.set_editor_property('b', False); rmask.set_editor_property('a', False)
    MEL.connect_material_expressions(tr, '', rmask, '')
    MEL.connect_material_property(rmask, '', unreal.MaterialProperty.MP_ROUGHNESS)
    # metallic (source mesh is plant matter; keep constant 0 to avoid stray metal sheen)
    mc = expr(m, unreal.MaterialExpressionConstant, -420, 640)
    mc.set_editor_property('r', 0.0)
    MEL.connect_material_property(mc, '', unreal.MaterialProperty.MP_METALLIC)
    spec = expr(m, unreal.MaterialExpressionConstant, -420, 720)
    spec.set_editor_property('r', 0.22)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception as ex:
            log('usage %s: %s' % (prop, ex))
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m)
    log('MAT M_Tumbleweed built')
    return m


def main():
    tex_base = import_tex(os.path.join(OBJ, 'tumbleweed_body_basecolor.jpg'), 'T_Tumbleweed_BaseColor', 'albedo')
    tex_nrm = import_tex(os.path.join(OBJ, 'tumbleweed_body_normal.jpg'), 'T_Tumbleweed_Normal', 'normal')
    tex_rgh = import_tex(os.path.join(OBJ, 'tumbleweed_body_metallic-tumbleweed_body_roughness_roughness.jpg'),
                         'T_Tumbleweed_Roughness', 'mask')
    mat = build_material(tex_base, tex_nrm, tex_rgh, None)

    fbx = os.path.join(SRC, 'tumbleweed.fbx')
    task = unreal.AssetImportTask()
    task.filename = fbx
    task.destination_path = BASE + '/Scatter'
    task.destination_name = 'SM_FH_Tumbleweed'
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
    sm = EAL.load_asset(BASE + '/Scatter/SM_FH_Tumbleweed')
    if not sm:
        log('MESH IMPORT FAILED')
        return
    # assign our material to every slot
    sm.set_material(0, mat)
    mats = sm.get_editor_property('static_materials')
    for i in range(1, len(mats)):
        sm.set_material(i, mat)
    EAL.save_loaded_asset(sm)
    b = sm.get_bounds()
    o, e = b.origin, b.box_extent
    tri = 0
    try:
        tri = sm.get_num_triangles(0)
    except Exception:
        pass
    log('MESH org=(%.2f,%.2f,%.2f)cm extent=(%.2f,%.2f,%.2f)cm size_m=(%.3f,%.3f,%.3f) tris=%d mats=%d' % (
        o.x, o.y, o.z, e.x, e.y, e.z, e.x * 2 / 100.0, e.y * 2 / 100.0, e.z * 2 / 100.0, tri, len(mats)))
    log('DONE')


try:
    main()
except Exception:
    log('EXC\n' + traceback.format_exc())
