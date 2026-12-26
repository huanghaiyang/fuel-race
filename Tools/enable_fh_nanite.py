"""Enable Nanite on the PolyForge (SM_FH_*) desert scatter meshes and save.

P24: the streamed scatter now keeps ~10k HISM instances alive around the camera; every SM_FH_ mesh is a
~16k-triangle scan, so triangle throughput became the frame limit (gpu 32 -> 39 ms).  Nanite cluster LODs
give the dense near field a much cheaper raster path without touching the art.

Run inside the editor commandlet:
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/enable_fh_nanite.py -unattended -nosplash
"""
import unreal

EAL = unreal.EditorAssetLibrary
BASE = '/Game/FuelRace/Meshes'
assets = EAL.list_assets(BASE, recursive=False, include_folder=False)
names = sorted([a.split('.')[0] for a in assets if 'SM_FH_' in a])
unreal.log('[FR-NANITE] FH scatter assets: %d' % len(names))
ok = 0
fail = 0
for path in names:
    sm = EAL.load_asset(path)
    if not sm:
        unreal.log('[FR-NANITE] MISSING ' + path)
        fail += 1
        continue
    try:
        ns = sm.get_editor_property('nanite_settings')
        if ns.enabled:
            unreal.log('[FR-NANITE] already %s' % path)
            ok += 1
            continue
        sm.modify()
        ns.enabled = True
        sm.set_editor_property('nanite_settings', ns)
        try:
            sm.post_edit_change()
        except Exception:
            pass
        ok_save = EAL.save_asset(path, False)
        try:
            EAL.save_loaded_asset(sm, False)
        except Exception:
            pass
        tris = -1
        try:
            tris = sm.get_num_triangles(0)
        except Exception:
            pass
        unreal.log('[FR-NANITE] enabled %s tris=%d save=%s' % (path, tris, ok_save))
        ok += 1
    except Exception as e:
        unreal.log('[FR-NANITE] FAIL %s: %s' % (path, e))
        fail += 1
unreal.log('=== FH nanite pass finished ok=%d fail=%d ===' % (ok, fail))