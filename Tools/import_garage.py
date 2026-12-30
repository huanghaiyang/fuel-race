"""P84-12: import the Blender-built indoor garage/workshop (SM_Garage_Workshop.fbx) and its custom M_PropPBR instances.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/import_garage.py -unattended -nosplash -AllowCommandletRendering
Creates /Game/FuelRace/Materials/Props/MI_Prop_Garage{Floor,Wall,Paint,Door,Lamp,Window,Glow}
and /Game/FuelRace/Meshes/SM_Garage_Workshop.
"""
import os
import re
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
MESH_SRC = os.path.join(ROOT, 'RawAssets', 'Meshes', 'SM_Garage_Workshop.fbx')
BASE = '/Game/FuelRace'
TEX_DST = BASE + '/Textures/Props'
MAT_DST = BASE + '/Materials/Props'
MESH_DST = BASE + '/Meshes'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-GARAGE] ' + str(m))


CUSTOM = {
    # name: (family, tint rgb, metallic, roughmul, specular, emissive rgb or None, emissive strength)
    'GarageFloor':  ('Concrete',  (0.115, 0.13, 0.15),  0.00, 0.36, 0.55, None, 0.0),
    'GarageWall':   ('Concrete',  (0.34, 0.32, 0.30),   0.00, 0.96, 0.40, None, 0.0),
    'GaragePaint':  ('Concrete',  (0.36, 0.40, 0.45),   0.00, 0.92, 0.42, None, 0.0),
    'GarageDoor':   ('MetalGalv', (0.27, 0.33, 0.40),   0.55, 0.95, 0.45, None, 0.0),
    'GarageLamp':   ('PaintWorn', (1.00, 0.95, 0.85),   0.00, 0.40, 0.50, (1.0, 0.84, 0.62), 8.0),
    'GarageWindow': ('PaintWorn', (0.55, 0.68, 0.86),   0.00, 0.22, 0.50, (0.34, 0.50, 0.84), 1.2),
    'GarageGlow':   ('PaintWorn', (1.00, 0.42, 0.08),   0.00, 0.45, 0.50, (1.0, 0.30, 0.045), 5.0),
}


def build_custom_mis():
    master = EAL.load_asset(MAT_DST + '/M_PropPBR')
    if not master:
        log('ERROR master M_PropPBR missing')
        return
    for name, (fam, tint, met, rmul, spec, em, emstr) in sorted(CUSTOM.items()):
        path = MAT_DST + '/MI_Prop_' + name
        if EAL.does_asset_exist(path):
            EAL.delete_asset(path)
        mi = AT.create_asset('MI_Prop_' + name, MAT_DST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MEL.set_material_instance_parent(mi, master)
        MEL.set_material_instance_vector_parameter_value(mi, 'Tint', unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
        MEL.set_material_instance_scalar_parameter_value(mi, 'Metallic', float(met))
        MEL.set_material_instance_scalar_parameter_value(mi, 'RoughMul', float(rmul))
        MEL.set_material_instance_scalar_parameter_value(mi, 'Specular', float(spec))
        MEL.set_material_instance_texture_parameter_value(mi, 'BaseTex', EAL.load_asset(TEX_DST + '/T_Prop_' + fam))
        MEL.set_material_instance_texture_parameter_value(mi, 'NormalTex', EAL.load_asset(TEX_DST + '/T_Prop_' + fam + '_N'))
        MEL.set_material_instance_texture_parameter_value(mi, 'RoughTex', EAL.load_asset(TEX_DST + '/T_Prop_' + fam + '_R'))
        if em:
            MEL.set_material_instance_vector_parameter_value(mi, 'EmissiveColor', unreal.LinearColor(em[0], em[1], em[2], 1.0))
            MEL.set_material_instance_scalar_parameter_value(mi, 'EmissiveStrength', float(emstr))
        else:
            MEL.set_material_instance_scalar_parameter_value(mi, 'EmissiveStrength', 0.0)
        try:
            MEL.update_material_instance(mi)
        except Exception:
            pass
        EAL.save_loaded_asset(mi)
        log('MI built: MI_Prop_' + name)


def import_mesh():
    if not os.path.exists(MESH_SRC):
        log('ERROR missing FBX: ' + MESH_SRC)
        return
    t = unreal.AssetImportTask()
    t.filename = MESH_SRC
    t.destination_path = MESH_DST
    t.destination_name = 'SM_Garage_Workshop'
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
    AT.import_asset_tasks([t])
    path = MESH_DST + '/SM_Garage_Workshop'
    sm = EAL.load_asset(path)
    if not sm:
        log('ERROR mesh missing after import')
        return
    smats = sm.get_editor_property('static_materials')
    missing = []
    keys = []
    for idx, smat in enumerate(smats):
        slot = str(smat.material_slot_name)
        key = re.sub(r'_\d{3}$', '', slot.split('.')[0])
        keys.append(key)
        mi = EAL.load_asset(MAT_DST + '/MI_Prop_' + key)
        if mi:
            sm.set_material(idx, mi)
        else:
            missing.append(slot)
    EAL.save_asset(path, False)
    b = sm.get_bounds()
    ext = b.box_extent
    log('MESH SM_Garage_Workshop size_m=(%.2f,%.2f,%.2f) slots=%d missing=%s' % (
        ext.x * 2 / 100.0, ext.y * 2 / 100.0, ext.z * 2 / 100.0, len(keys), ','.join(missing)))
    log('SLOTS ' + ','.join(keys))


def main():
    try:
        build_custom_mis()
    except Exception:
        log('FAIL build_custom_mis\n' + traceback.format_exc())
    if os.environ.get('FR_GARAGE_MIS_ONLY') != '1':
        try:
            import_mesh()
        except Exception:
            log('FAIL import_mesh\n' + traceback.format_exc())
    log('DONE')


if __name__ == '__main__':
    main()