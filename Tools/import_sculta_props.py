"""Import Sculta-built ground props (SM_Prop_*) into UE: textures, master material, instances, meshes.

Pipeline (paired with Tools/gen_sculta_prop_textures.py and ArtSource/Blender/sculta_glb2fbx.py):
  1. RawAssets/Textures/Props/T_Prop_<Family>{,_N,_R}.png -> /Game/FuelRace/Textures/Props/
  2. Master material /Game/FuelRace/Materials/Props/M_PropPBR
       BaseColor = BaseTex.rgb * Tint, Normal = NormalTex, Roughness = saturate(RoughTex.r * RoughMul),
       Metallic / Specular / EmissiveColor / EmissiveStrength scalar-or-vector params
  3. One MaterialInstanceConstant MI_Prop_<ScultaMat> per Sculta material name (32 total)
  4. RawAssets/Meshes/SM_Prop_*.fbx -> /Game/FuelRace/Meshes/SM_Prop_* with slots bound to MI_Prop_*

Run:  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_sculta_props.py -unattended -nosplash
Idempotent: re-imports everything and overwrites assets in place.
"""
import os
import re
import json
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
TEX_SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Props')
MESH_SRC = os.path.join(ROOT, 'RawAssets', 'Meshes')
MAT_JSON = os.path.join(ROOT, 'Tools', 'sculta_prop_materials.json')
BASE = '/Game/FuelRace'
TEX_DST = BASE + '/Textures/Props'
MAT_DST = BASE + '/Materials/Props'
MESH_DST = BASE + '/Meshes'
MASTER_NAME = 'M_PropPBR'

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()

FAMILIES = ['PaintWorn', 'MetalGalv', 'RustWorn', 'Rubber', 'Concrete', 'Fabric', 'LightLens']
MAPS = [('', True), ('_N', False), ('_R', False)]

# Sculta material name -> (texture family, metallic overdrive or None, roughness mul, emissive (r,g,b) or None, emissive strength)
MAT_DESC = {
    'PaintBlack':      ('PaintWorn', 0.30, 1.00, None, 0.0),
    'PaintOrange':     ('PaintWorn', 0.00, 1.00, None, 0.0),
    'PaintRed':        ('PaintWorn', 0.00, 1.00, None, 0.0),
    'PaintWhite':      ('PaintWorn', 0.00, 1.00, None, 0.0),
    'ReflectiveWhite': ('PaintWorn', 0.00, 0.72, None, 0.0),
    'ReflectiveYellow': ('PaintWorn', 0.00, 0.78, None, 0.0),
    'SteelBlue':       ('PaintWorn', 0.35, 1.00, None, 0.0),
    'SteelYellow':     ('PaintWorn', 0.25, 1.00, None, 0.0),
    'PlasticBlue':     ('PaintWorn', 0.00, 1.00, None, 0.0),
    'PlasticGreen':    ('PaintWorn', 0.00, 1.00, None, 0.0),
    'PlasticOrange':   ('PaintWorn', 0.00, 1.00, None, 0.0),
    'PlasticRed':      ('PaintWorn', 0.00, 1.00, None, 0.0),
    'PlasticYellow':   ('PaintWorn', 0.00, 1.00, None, 0.0),
    'RubberYellow':    ('PaintWorn', 0.00, 1.35, None, 0.0),
    'SteelGalv':       ('MetalGalv', 0.90, 1.15, None, 0.0),
    'SteelSilver':     ('MetalGalv', 0.92, 0.95, None, 0.0),
    'Brass':           ('MetalGalv', 0.90, 0.92, None, 0.0),
    'SteelRust':       ('RustWorn', 0.35, 1.00, None, 0.0),
    'RubberBlack':     ('Rubber', 0.00, 1.00, None, 0.0),
    'RubberTire':      ('Rubber', 0.00, 1.00, None, 0.0),
    'PlasticBlack':    ('Rubber', 0.00, 0.72, None, 0.0),
    'Concrete':        ('Concrete', 0.00, 1.00, None, 0.0),
    'RockGravel':      ('Concrete', 0.00, 1.04, None, 0.0),
    'FabricBlack':     ('Fabric', 0.00, 0.95, None, 0.0),
    'FabricBurlap':    ('Fabric', 0.00, 1.05, None, 0.0),
    'FabricGlove':     ('Fabric', 0.00, 1.08, None, 0.0),
    'FabricGloveCuff': ('Fabric', 0.00, 1.08, None, 0.0),
    'FabricOrange':    ('Fabric', 0.00, 1.00, None, 0.0),
    'FabricTapeYellow': ('Fabric', 0.00, 0.95, None, 0.0),
    'FabricWhite':     ('Fabric', 0.00, 1.02, None, 0.0),
    'Cardboard':       ('Fabric', 0.00, 1.04, None, 0.0),
    'PlasticRedLight': ('LightLens', 0.00, 1.00, (1.0, 0.08, 0.04), 7.0),
    'BeaconBulb':      ('LightLens', 0.00, 1.00, (1.0, 0.62, 0.22), 14.0),
}


def log(m):
    unreal.log('[FR-PROPPBR] ' + str(m))


def step(name, fn):
    try:
        fn()
        log('OK   ' + name)
    except Exception:
        log('FAIL ' + name + '\n' + traceback.format_exc())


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


# ------------------------------------------------------------------ textures
def import_textures():
    tasks = []
    for fam in FAMILIES:
        for sfx, _srgb in MAPS:
            fp = os.path.join(TEX_SRC, 'T_Prop_%s%s.png' % (fam, sfx))
            if not os.path.exists(fp):
                log('TEX FILE MISSING: ' + fp)
                continue
            t = unreal.AssetImportTask()
            t.filename = fp
            t.destination_path = TEX_DST
            t.destination_name = 'T_Prop_%s%s' % (fam, sfx)
            t.replace_existing = True
            t.automated = True
            t.save = True
            tasks.append(t)
    for i in range(0, len(tasks), 6):
        AT.import_asset_tasks(tasks[i:i + 6])
    for fam in FAMILIES:
        for sfx, srgb in MAPS:
            nm = 'T_Prop_%s%s' % (fam, sfx)
            tex = EAL.load_asset(TEX_DST + '/' + nm)
            if not tex:
                log('TEX MISSING after import: ' + nm)
                continue
            try:
                tex.set_editor_property('srgb', srgb)
                if sfx == '_N':
                    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
                elif sfx == '_R':
                    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
                try:
                    tex.set_editor_property('max_texture_size', 0)
                except Exception:
                    pass
                EAL.save_loaded_asset(tex)
                log('TEX  %-26s %dx%d srgb=%s' % (nm, tex.blueprint_get_size_x(), tex.blueprint_get_size_y(), srgb))
            except Exception as e:
                log('tex setting fail %s: %s' % (nm, e))


# ------------------------------------------------------------------ master material
def build_master():
    path = MAT_DST + '/' + MASTER_NAME
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset(MASTER_NAME, MAT_DST, unreal.Material, unreal.MaterialFactoryNew())
    tc = _expr(m, unreal.MaterialExpressionTextureCoordinate, -1500, -320)
    uvmul = _scalar_param(m, 'UVMul', 1.0, -1500, -180)
    uv = _binop(m, unreal.MaterialExpressionMultiply, tc, '', uvmul, '', -1280, -260)

    t_bc = _tex_param(m, 'BaseTex', EAL.load_asset(TEX_DST + '/T_Prop_PaintWorn'),
                      unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1020, -460, uv)
    t_n = _tex_param(m, 'NormalTex', EAL.load_asset(TEX_DST + '/T_Prop_PaintWorn_N'),
                     unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1020, -180, uv)
    t_r = _tex_param(m, 'RoughTex', EAL.load_asset(TEX_DST + '/T_Prop_PaintWorn_R'),
                     unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -1020, 100, uv)

    tint = _vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -1020, -720)
    base_t = _binop(m, unreal.MaterialExpressionMultiply, t_bc, 'RGB', tint, '', -660, -560)
    MEL.connect_material_property(base_t, '', unreal.MaterialProperty.MP_BASE_COLOR)

    r_mul = _scalar_param(m, 'RoughMul', 1.0, -1020, 300)
    r0 = _binop(m, unreal.MaterialExpressionMultiply, t_r, 'R', r_mul, '', -660, 180)
    r_sat = _expr(m, unreal.MaterialExpressionSaturate, -420, 180)
    MEL.connect_material_expressions(r0, '', r_sat, '')
    MEL.connect_material_property(r_sat, '', unreal.MaterialProperty.MP_ROUGHNESS)

    met = _scalar_param(m, 'Metallic', 0.0, -660, 420)
    MEL.connect_material_property(met, '', unreal.MaterialProperty.MP_METALLIC)
    spec = _scalar_param(m, 'Specular', 0.42, -660, 540)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)
    MEL.connect_material_property(t_n, 'RGB', unreal.MaterialProperty.MP_NORMAL)

    em_col = _vec_param(m, 'EmissiveColor', (0.0, 0.0, 0.0, 1.0), -1020, 560)
    em_str = _scalar_param(m, 'EmissiveStrength', 0.0, -1020, 760)
    em = _binop(m, unreal.MaterialExpressionMultiply, em_col, '', em_str, '', -660, 660)
    MEL.connect_material_property(em, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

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
    log(MASTER_NAME + ' rebuilt')


# ------------------------------------------------------------------ instances
def build_instances():
    mats = json.load(open(MAT_JSON, 'r'))
    master = EAL.load_asset(MAT_DST + '/' + MASTER_NAME)
    if not master:
        log('MASTER MISSING')
        return
    # family mean albedo used to normalise the Tint so the original Sculta colour is preserved after texturing
    fam_mean = {}
    for fam in FAMILIES:
        tex = EAL.load_asset(TEX_DST + '/T_Prop_%s' % fam)
        try:
            import unreal as _u
            fam_mean[fam] = 0.74 if fam != 'RustWorn' else 0.42
        except Exception:
            fam_mean[fam] = 0.74
    for name, info in sorted(mats.items()):
        desc = MAT_DESC.get(name)
        if desc is None:
            log('NO DESC for material ' + name)
            desc = ('PaintWorn', None, 1.0, None, 0.0)
        fam, met_ov, rmul, em, emstr = desc
        col = info.get('color', [0.8, 0.8, 0.8, 1.0])
        mi_name = 'MI_Prop_' + name
        mi_path = MAT_DST + '/' + mi_name
        if EAL.does_asset_exist(mi_path):
            EAL.delete_asset(mi_path)
        mi = AT.create_asset(mi_name, MAT_DST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MEL.set_material_instance_parent(mi, master)
        k = 1.0 / fam_mean.get(fam, 0.74) if fam != 'RustWorn' else 1.0
        tint = unreal.LinearColor(min(col[0] * k, 1.6), min(col[1] * k, 1.6), min(col[2] * k, 1.6), 1.0)
        MEL.set_material_instance_vector_parameter_value(mi, 'Tint', tint)
        met = info.get('metallic', 0.0) if met_ov is None else met_ov
        MEL.set_material_instance_scalar_parameter_value(mi, 'Metallic', float(met))
        MEL.set_material_instance_scalar_parameter_value(mi, 'RoughMul', float(rmul))
        MEL.set_material_instance_texture_parameter_value(mi, 'BaseTex', EAL.load_asset(TEX_DST + '/T_Prop_%s' % fam))
        MEL.set_material_instance_texture_parameter_value(mi, 'NormalTex', EAL.load_asset(TEX_DST + '/T_Prop_%s_N' % fam))
        MEL.set_material_instance_texture_parameter_value(mi, 'RoughTex', EAL.load_asset(TEX_DST + '/T_Prop_%s_R' % fam))
        if em:
            MEL.set_material_instance_vector_parameter_value(mi, 'EmissiveColor', unreal.LinearColor(em[0], em[1], em[2], 1.0))
            MEL.set_material_instance_scalar_parameter_value(mi, 'EmissiveStrength', float(emstr))
        else:
            MEL.set_material_instance_scalar_parameter_value(mi, 'EmissiveStrength', 0.0)
        # roughness normalisation for families whose mean roughness differs from the GLB scalar
        try:
            MEL.update_material_instance(mi)
        except Exception:
            pass
        EAL.save_loaded_asset(mi)
    log('instances built: %d' % len(mats))


# ------------------------------------------------------------------ meshes
def import_meshes():
    files = sorted(f for f in os.listdir(MESH_SRC) if f.startswith('SM_Prop_') and f.lower().endswith('.fbx'))
    mis = {n: MAT_DST + '/MI_Prop_' + n for n in MAT_DESC}
    for i in range(0, len(files), 4):
        batch = files[i:i + 4]
        tasks = []
        for fn in batch:
            name = os.path.splitext(fn)[0]
            t = unreal.AssetImportTask()
            t.filename = os.path.join(MESH_SRC, fn)
            t.destination_path = MESH_DST
            t.destination_name = name
            t.replace_existing = True
            t.replace_existing_settings = True
            t.automated = True
            t.save = True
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
            try:
                smd.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS
            except Exception:
                pass
            t.options = ui
            tasks.append(t)
        AT.import_asset_tasks(tasks)
        for fn in batch:
            name = os.path.splitext(fn)[0]
            path = MESH_DST + '/' + name
            sm = EAL.load_asset(path)
            if not sm:
                log('MESH MISSING after import: ' + name)
                continue
            try:
                smats = sm.get_editor_property('static_materials')
                slots = []
                for idx, smat in enumerate(smats):
                    slot = str(smat.material_slot_name)
                    key = re.sub(r'_\d{3}$', '', slot.split('.')[0])  # FBX dedup suffixes like FabricWhite_001
                    slots.append(key)
                    mi = EAL.load_asset(mis[key]) if key in mis else None
                    if mi:
                        sm.set_material(idx, mi)
                    else:
                        log('  %s: no MI for slot %s' % (name, slot))
                EAL.save_asset(path, False)
                b = sm.get_bounds()
                ext = b.box_extent
                log('MESH %-28s size_m=(%.2f,%.2f,%.2f) slots=%s' % (
                    name, ext.x * 2 / 100.0, ext.y * 2 / 100.0, ext.z * 2 / 100.0, ','.join(slots)))
            except Exception as e:
                log('slot assign fail %s: %s' % (name, e))


def main():
    step('import_textures', import_textures)
    step('build_master', build_master)
    step('build_instances', build_instances)
    step('import_meshes', import_meshes)
    log('DONE')


if __name__ == '__main__':
    main()