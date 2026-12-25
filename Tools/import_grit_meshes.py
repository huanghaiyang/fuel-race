"""Import the P19 wheel-spray gravel meshes (RawAssets/Meshes/SM_Grit_01..04.fbx, built by
ArtSource/Blender/build_grit_meshes.py) into /Game/FuelRace/Meshes/.

They are ~200-tri decimations of the scanned Poly Haven river stones that already ship with the project; the
ISM materials are assigned at runtime from C++ (M_SinaiGround MID + T_FH_Stone01/Rock09 PBR sets), so the FBX
is imported without materials and without Nanite (tris are tiny).

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_grit_meshes.py -unattended -nosplash
Idempotent: replaces /Game/FuelRace/Meshes/SM_Grit_01..04 only.
"""
import os
import traceback

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()

NAMES = ['SM_Grit_01', 'SM_Grit_02', 'SM_Grit_03', 'SM_Grit_04']


def log(m):
    unreal.log('[FR-GRIT] ' + str(m))


def main():
    ok = 0
    for name in NAMES:
        fbx = os.path.join(MESH_DIR, name + '.fbx')
        if not os.path.exists(fbx):
            log('MISSING FBX ' + fbx)
            continue
        try:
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
                continue
            ok += 1
            b = sm.get_bounds()
            o, e = b.origin, b.box_extent
            log('MESH %-12s org=(%.1f,%.1f,%.1f) size_cm=(%.1f,%.1f,%.1f) radius=%.1f' % (
                name, o.x, o.y, o.z, e.x * 2, e.y * 2, e.z * 2, b.sphere_radius))
        except Exception:
            log('MESH IMPORT EXC %s\n%s' % (name, traceback.format_exc()))
    log('DONE meshes=%d/%d' % (ok, len(NAMES)))


main()