"""P28: import the tree leaf-cutout alpha masks (Tools/gen_tree_leaf_alpha.py output) as linear mask textures.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_tree_leaf_alpha.py -unattended -nosplash
"""
import os
import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXDIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
DEST = '/Game/FuelRace/Textures'
NAMES = [
    'T_FH_IslandTree01_diff1_alpha',
    'T_FH_IslandTree02_diff1_alpha',
    'T_FH_IslandTree03_diff1_alpha',
    'T_FH_TreeSmall02_diff1_alpha',
]
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-TREEALPHA] ' + str(m))


def main():
    ok = 0
    for name in NAMES:
        src = os.path.join(TEXDIR, name + '.png')
        if not os.path.exists(src):
            log('MISSING ' + src)
            continue
        task = unreal.AssetImportTask()
        task.filename = src
        task.destination_path = DEST
        task.destination_name = name
        task.replace_existing = True
        task.automated = True
        task.save = True
        AT.import_asset_tasks([task])
        tex = EAL.load_asset(DEST + '/' + name)
        if not tex:
            log('IMPORT FAILED ' + name)
            continue
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        EAL.save_loaded_asset(tex)
        ok += 1
        log('imported %s' % name)
    log('done: %d/%d' % (ok, len(NAMES)))


if __name__ == '__main__':
    main()