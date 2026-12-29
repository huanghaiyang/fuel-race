"""Enable AllowCPUAccess on the three player/AI vehicle body static meshes so the runtime collision-hull builder
(BuildCollisionHull in FuelVehicleCollisionHull.cpp) can read LOD0 vertices in cooked Shipping builds too.
Also logs the mesh bounds for reference.
Run inside the editor commandlet:
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_vehicle_cpu_access.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
BASE = '/Game/FuelRace/Meshes'
NAMES = ['SM_DuneReaper', 'SM_RidgeBreaker', 'SM_SandViper']
for n in NAMES:
    path = BASE + '/' + n
    sm = EAL.load_asset(path)
    if not sm:
        unreal.log('[FR-VEHACC] MISSING ' + n)
        continue
    try:
        sm.modify()
        before = sm.get_editor_property('allow_cpu_access')
        sm.set_editor_property('allow_cpu_access', True)
        try:
            sm.post_edit_change()
        except Exception:
            pass
        ok = EAL.save_asset(path, False)
        try:
            ok2 = EAL.save_loaded_asset(sm, False)
        except Exception:
            ok2 = None
        after = sm.get_editor_property('allow_cpu_access')
        try:
            bb = sm.get_bounding_box()
            ext = 'bounds min=(%.0f,%.0f,%.0f) max=(%.0f,%.0f,%.0f)' % (
                bb.min.x, bb.min.y, bb.min.z, bb.max.x, bb.max.y, bb.max.z)
        except Exception as e:
            ext = 'bounds n/a (%s)' % e
        unreal.log('[FR-VEHACC] %s: allow_cpu_access %s -> %s save=%s/%s %s' % (n, before, after, ok, ok2, ext))
    except Exception as e:
        unreal.log('[FR-VEHACC] FAIL %s: %s' % (n, e))
unreal.log('=== vehicle cpu access pass finished ===')