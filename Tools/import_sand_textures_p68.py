# -*- coding: utf-8 -*-
"""P68-4: 导入 Poly Haven（PolyForge CC0）沙地贴图到 /Game/FuelRace/Textures。

  * 替换（同名覆盖，不删除旧对象以保留材质引用）：T_PH_DuneSand / _N / _R / _NR  ← build_sand_blend_p68.py 生成的三源混合版
  * 新增 2K 素材：T_PH_SandyGravel02 / T_PH_AerialBeach01 / T_PH_DampSand 各带 _N / _R / _NR

Run:  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript
        -script=D:/sgames/fuel-race/Tools/import_sand_textures_p68.py -unattended -nosplash -AllowCommandletRendering
"""
import os
import unreal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
DEST = '/Game/FuelRace/Textures'
EAL = unreal.EditorAssetLibrary
TASKS = unreal.AssetToolsHelpers.get_asset_tools()
LOG = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), 'Saved', 'Logs', 'sand_textures_p68_import.log')

NAMES = ['T_PH_DuneSand', 'T_PH_SandyGravel02', 'T_PH_AerialBeach01', 'T_PH_DampSand']


def log(m):
    unreal.log('[FR-SAND-P68] ' + str(m))
    try:
        with open(LOG, 'a', encoding='utf-8') as f:
            f.write(str(m) + '\n')
    except Exception:
        pass


def import_one(name, kind):
    src = os.path.join(SRC, name + '.png')
    if not os.path.exists(src):
        log('MISSING ' + src)
        return False
    dst = DEST + '/' + name
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = DEST
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    TASKS.import_asset_tasks([task])
    tex = EAL.load_asset(dst)
    if not tex:
        log('IMPORT FAILED ' + name)
        return False
    try:
        if kind == 'normal':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        elif kind == 'mask':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        else:
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
            tex.set_editor_property('srgb', True)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('props %s: %s' % (name, ex))
    log('OK %-24s %-6s %dx%d' % (name, kind, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
    return True


def main():
    ok = 0
    total = 0
    for base in NAMES:
        for suffix, kind in (('', 'albedo'), ('_N', 'normal'), ('_R', 'mask'), ('_NR', 'mask')):
            total += 1
            ok += 1 if import_one(base + suffix, kind) else 0
    log('DONE imported %d/%d' % (ok, total))


main()