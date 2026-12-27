"""P47: import the sparse animal-remains assets into the fuel project.

  Textures  RawAssets/Textures/Bones/T_FH_Bone{Skull,Ribcage,Pile}_{diff,N,arm}.png -> /Game/FuelRace/Textures/
  Meshes    RawAssets/Meshes/SM_FH_Bone{Skull,Ribcage,Pile}.fbx                       -> /Game/FuelRace/Meshes/

The runtime scatter streamer (FuelSinaiScatterStream.cpp -> CreateFHScatterComponent) binds the textures through
M_SinaiGround MIDs using the T_FH_<Name>_diff / _N / _arm naming rule, so the FBX is imported without materials.

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_bone_assets.py -unattended -nosplash
Idempotent: replaces the 9 textures + 3 meshes only.
"""
import os
import traceback

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
TEX_DIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Bones')
MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()

BASES = ['T_FH_BoneSkull_diff', 'T_FH_BoneRibcage_diff', 'T_FH_BonePile_diff']
MESHES = ['SM_FH_BoneSkull', 'SM_FH_BoneRibcage', 'SM_FH_BonePile']


def log(m):
    unreal.log('[FR-BONE] ' + str(m))


def import_texture(name):
    src = os.path.join(TEX_DIR, name + '.png')
    if not os.path.exists(src):
        log('MISSING TEX ' + src)
        return False
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/' + name)
    if not tex:
        log('TEX IMPORT FAILED ' + name)
        return False
    if name.endswith('_N'):
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
    elif name.endswith('_arm'):
        tex.set_editor_property('srgb', False)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
    else:
        tex.set_editor_property('srgb', True)
        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
    tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    EAL.save_loaded_asset(tex)
    return True


def import_mesh(name):
    fbx = os.path.join(MESH_DIR, name + '.fbx')
    if not os.path.exists(fbx):
        log('MISSING FBX ' + fbx)
        return False
    task = unreal.AssetImportTask()
    task.filename = fbx
    task.destination_path = BASE + '/Meshes'
    task.destination_name = name
    task.replace_existing = True
    task.replace_existing_settings = True
    task.automated = True
    task.save = True
    ui = unreal.FbxImportUI()
    ui.import_mesh = True
    ui.import_as_skeletal = False
    ui.import_materials = False
    ui.import_textures = False
    ui.import_animations = False
    ui.automated_import_should_detect_type = False
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    smd = ui.static_mesh_import_data
    smd.combine_meshes = True
    smd.auto_generate_collision = False
    smd.generate_lightmap_u_vs = False
    smd.remove_degenerates = True
    try:
        smd.convert_scene = True
    except Exception:
        pass
    try:
        smd.build_nanite = False
    except Exception as ex:
        log('build_nanite %s: %s' % (name, ex))
    task.options = ui
    AT.import_asset_tasks([task])
    sm = EAL.load_asset(BASE + '/Meshes/' + name)
    if not sm:
        log('MESH IMPORT FAILED ' + name)
        return False
    b = sm.get_bounds()
    o, e = b.origin, b.box_extent
    log('MESH %-16s org=(%.1f,%.1f,%.1f) size_cm=(%.1f,%.1f,%.1f) mats=%d' % (
        name, o.x, o.y, o.z, e.x * 2, e.y * 2, e.z * 2, len(sm.static_materials)))
    return True


def main():
    tok = 0
    for b in BASES:
        for suf in ('', '_N', '_arm'):
            try:
                if import_texture(b + suf):
                    tok += 1
            except Exception:
                log('TEX EXC %s%s\n%s' % (b, suf, traceback.format_exc()))
    log('textures imported %d/%d' % (tok, len(BASES) * 3))
    mok = 0
    for m in MESHES:
        try:
            if import_mesh(m):
                mok += 1
        except Exception:
            log('MESH EXC %s\n%s' % (m, traceback.format_exc()))
    log('meshes imported %d/%d' % (mok, len(MESHES)))


if __name__ == '__main__':
    main()