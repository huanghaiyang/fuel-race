"""Re-import only T_Sinai_RoadSS1 (+_N) - rebuilt as a packed desert dirt track (P3, no asphalt).
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/reimport_ss1_road.py -unattended -nosplash
"""
import os
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-SS1ROAD] ' + str(m))


for name, is_n in (('T_Sinai_RoadSS1', False), ('T_Sinai_RoadSS1_N', True)):
    task = unreal.AssetImportTask()
    task.filename = os.path.join(RAW, name + '.png')
    task.destination_path = BASE + '/Textures'
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/' + name)
    if not tex:
        log('MISSING ' + name)
        continue
    if is_n:
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
    else:
        tex.set_editor_property('srgb', True)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    tex.set_editor_property('max_texture_size', 0)
    tex.set_editor_property('never_stream', True)
    EAL.save_loaded_asset(tex)
    log('reimported %s %dx%d' % (name, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
log('DONE')
