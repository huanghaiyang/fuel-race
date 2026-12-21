"""Enable AllowCPUAccess on the Sinai rock static meshes that feed the runtime footprint-collider generator
(RegisterRockISM / NudgeRocksClearOfRoute read LOD0 PositionVertexBuffer). Cooked Shipping builds strip CPU vertex
data unless bAllowCPUAccess is set, which crashed the packaged game at world build (null Data, NumVertices>0).
Run inside the editor commandlet:
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_rock_cpu_access.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
BASE = '/Game/FuelRace/Meshes'
NAMES = ['SM_Sinai_Cliff_A', 'SM_Sinai_Cliff_B', 'SM_Sinai_Mesa', 'SM_Sinai_Spire', 'SM_PH_Cliff01', 'SM_PH_Cliff02']
for n in NAMES:
    path = BASE + '/' + n
    sm = EAL.load_asset(path)
    if not sm:
        unreal.log('[FR-CPUACC] MISSING ' + n)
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
        unreal.log('[FR-CPUACC] %s: allow_cpu_access %s -> %s save=%s/%s' % (n, before, after, ok, ok2))
    except Exception as e:
        unreal.log('[FR-CPUACC] FAIL %s: %s' % (n, e))
unreal.log('=== rock cpu access pass finished ===')