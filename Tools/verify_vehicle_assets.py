"""Quick post-import verification for the HD vehicles / PBR textures / M_FuelVehiclePBR.
Run:  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/verify_vehicle_assets.py -unattended -nosplash -nopause -nosound
"""
import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
BASE = '/Game/FuelRace'
TAG = '[FR-VERIFY] '


def log(m):
    unreal.log(TAG + str(m))


def main():
    for n in ['SM_DuneReaper', 'SM_RidgeBreaker', 'SM_SandViper', 'SM_Wheel_Dune', 'SM_Wheel_Ridge', 'SM_Wheel_Viper']:
        sm = EAL.load_asset(BASE + '/Meshes/' + n)
        if not sm:
            log('MISSING MESH ' + n)
            continue
        b = sm.get_bounds()
        slots = [str(m.material_slot_name) for m in sm.get_editor_property('static_materials')]
        extra = ''
        try:
            subsys = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
            extra = ' verts=%s' % subsys.get_number_verts(sm, 0)
        except Exception as e:
            extra += ' (verts err %s)' % e
        try:
            lod0 = sm.get_editor_property('render_data').lod_resources[0] if False else None
        except Exception:
            pass
        log('MESH %-16s size_m=(%.2f,%.2f,%.2f)%s slots=%s' % (
            n, b.box_extent.x * 2 / 100.0, b.box_extent.y * 2 / 100.0, b.box_extent.z * 2 / 100.0, extra, ','.join(slots)))
    for n in ['T_CarDuneReaper_BC_0', 'T_CarRidgeBreaker_BC_2', 'T_CarSandViper_BC_3',
              'T_CarDuneReaper_N', 'T_CarSandViper_ORM', 'T_CarRidgeBreaker_E',
              'T_WheelDune_BC', 'T_WheelDune_N', 'T_WheelViper_ORM']:
        t = EAL.load_asset(BASE + '/Textures/' + n)
        if not t:
            log('MISSING TEX ' + n)
            continue
        try:
            log('TEX %-24s %dx%d srgb=%s comp=%s group=%s' % (
                n, t.blueprint_get_size_x(), t.blueprint_get_size_y(),
                t.get_editor_property('srgb'), t.get_editor_property('compression_settings'),
                t.get_editor_property('lod_group')))
        except Exception as e:
            log('TEX %s err %s' % (n, e))
    m = EAL.load_asset(BASE + '/Materials/M_FuelVehiclePBR')
    if not m:
        log('MISSING MATERIAL M_FuelVehiclePBR')
        return
    for prop in ['MP_BASE_COLOR', 'MP_NORMAL', 'MP_ROUGHNESS', 'MP_METALLIC', 'MP_AMBIENT_OCCLUSION', 'MP_EMISSIVE_COLOR']:
        try:
            node = MEL.get_material_property_input_node(m, getattr(unreal.MaterialProperty, prop))
            desc = repr(node)
            if node is not None:
                try:
                    desc = '%s param=%s' % (node.get_class().get_name(), node.get_editor_property('parameter_name'))
                except Exception:
                    desc = node.get_class().get_name()
                inp = MEL.get_material_property_input_node_output_name(m, getattr(unreal.MaterialProperty, prop))
                desc += ' output=%s' % inp
            log('MAT %-22s <- %s' % (prop, desc))
        except Exception as e:
            log('MAT %s err %s' % (prop, e))
    log('done')


main()