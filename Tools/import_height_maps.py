"""P20: import every generated height map (RawAssets/Textures/**/*_H.png + T_SinaiHeightAtlas.png)
into /Game/FuelRace/Textures as linear 8-bit grayscale textures.

Run inside UnrealEditor-Cmd:
  ... -run=pythonscript -script=Tools/import_height_maps.py -unattended -nosplash -AllowCommandletRendering
Optional argv after the script:  --only=T_PH_   (substring filter)
"""
import glob
import os
import sys

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RT = os.path.join(ROOT, 'RawAssets', 'Textures')
DEST = '/Game/FuelRace/Textures'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()
ONLY = ''
for a in sys.argv:
    if a.startswith('--only='):
        ONLY = a.split('=', 1)[1]


def log(m):
    unreal.log('[FR-IMPORT-H] ' + str(m))


def pick_compression(tex):
    for enum_name in ('TC_GRAYSCALE', 'TC_DISPLACEMENTMAP', 'TC_MASKS'):
        try:
            cs = getattr(unreal.TextureCompressionSettings, enum_name)
            tex.set_editor_property('compression_settings', cs)
            return enum_name
        except Exception as ex:
            log('compression %s failed: %s' % (enum_name, ex))
    return 'NONE'


def main():
    files = []
    for pat in ('*/T_*_H.png', 'Sinai/T_SinaiHeightAtlas.png'):
        files += glob.glob(os.path.join(RT, pat))
    files = sorted(set(f for f in files if (not ONLY or ONLY in os.path.basename(f))))
    log('found %d files' % len(files))
    ok = 0
    batch = []
    for i, f in enumerate(files):
        name = os.path.splitext(os.path.basename(f))[0]
        dst = DEST + '/' + name
        if EAL.does_asset_exist(dst):
            EAL.delete_asset(dst)
        t = unreal.AssetImportTask()
        t.filename = f
        t.destination_path = DEST
        t.destination_name = name
        t.replace_existing = True
        t.automated = True
        t.save = False
        batch.append(t)
        if len(batch) >= 12 or i == len(files) - 1:
            TASKS.import_asset_tasks(batch)
            for tt in batch:
                tex = EAL.load_asset(DEST + '/' + tt.destination_name)
                if not tex:
                    log('IMPORT FAILED ' + tt.destination_name)
                    continue
                try:
                    cs = pick_compression(tex)
                    tex.set_editor_property('srgb', False)
                    tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
                    if tt.destination_name == 'T_SinaiHeightAtlas':
                        tex.set_editor_property('never_stream', True)
                    EAL.save_loaded_asset(tex)
                    ok += 1
                    if ok <= 3 or tt.destination_name.startswith('T_SinaiHeight'):
                        log('ok %s (%s)' % (tt.destination_name, cs))
                except Exception as ex:
                    log('props %s: %s' % (tt.destination_name, ex))
            batch = []
    log('DONE imported %d/%d height maps' % (ok, len(files)))


main()