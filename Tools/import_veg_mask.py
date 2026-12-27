"""P51: 只重导入 SinaiSplatB（R=Salt G=Gravel B=Rubble A=植被地面湿度遮罩），保持 TC_MASKS 线性设置。

由 Tools/build_veg_mask.py 生成 RawAssets/Textures/Sinai/SinaiSplatB.png（只改 A 通道），本脚本把它导回
/Game/FuelRace/Textures/SinaiSplatB（与 Tools/import_desert_textures.py 的 mask 分支完全一致）。
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=D:/sgames/fuel-race/Tools/import_veg_mask.py -unattended -nosplash -AllowCommandletRendering
"""
import os

import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai', 'SinaiSplatB.png')
DEST = '/Game/FuelRace/Textures'
NAME = 'SinaiSplatB'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log('[FR-VEGMASK-IMPORT] ' + str(m))


def main():
    if not os.path.exists(SRC):
        log('MISSING ' + SRC)
        return
    dst = DEST + '/' + NAME
    if EAL.does_asset_exist(dst):
        EAL.delete_asset(dst)
    task = unreal.AssetImportTask()
    task.filename = SRC
    task.destination_path = DEST
    task.destination_name = NAME
    task.replace_existing = True
    task.automated = True
    task.save = True
    TASKS.import_asset_tasks([task])
    tex = EAL.load_asset(dst)
    if not tex:
        log('IMPORT FAILED ' + NAME)
        return
    try:
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        EAL.save_loaded_asset(tex)
        log('reimported %s (%dx%d, %s)' % (NAME, tex.blueprint_get_size_x(), tex.blueprint_get_size_y(),
                                           tex.get_editor_property('compression_settings')))
    except Exception as ex:
        log('props %s: %s' % (NAME, ex))
    log('DONE')


try:
    main()
except Exception as ex:  # noqa
    import traceback
    log('FAILED: %s\n%s' % (ex, traceback.format_exc()))