"""Enable Nanite on the Poly Haven scanned meshes (SM_PH_*) and save.
Run inside the editor commandlet:
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_nanite.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
BASE = '/Game/FuelRace/Meshes'
NAMES = ['SM_PH_Cliff01', 'SM_PH_Cliff02', 'SM_PH_Boulder1', 'SM_PH_Boulder2', 'SM_PH_Boulder3', 'SM_PH_Boulder4', 'SM_PH_Boulder5']
for n in NAMES:
    path = BASE + '/' + n
    sm = EAL.load_asset(path)
    if not sm:
        unreal.log('[FR-NANITE] MISSING ' + n)
        continue
    try:
        sm.modify()
        ns = sm.get_editor_property('nanite_settings')
        ns.enabled = True
        sm.set_editor_property('nanite_settings', ns)
        try:
            sm.post_edit_change()
        except Exception:
            pass
        ok = EAL.save_asset(path, False)
        try:
            ok2 = EAL.save_loaded_asset(sm, False)
        except Exception:
            ok2 = None
        unreal.log('[FR-NANITE] enabled %s -> %s save=%s/%s' % (n, sm.get_editor_property('nanite_settings').enabled, ok, ok2))
    except Exception as e:
        unreal.log('[FR-NANITE] FAIL %s: %s' % (n, e))
unreal.log('=== nanite pass finished ===')