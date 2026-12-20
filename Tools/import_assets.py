"""FUEL: AFTERBURN - Unreal Engine asset import / material / map builder.
Run inside the editor commandlet:
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_assets.py -unattended -nosplash
Idempotent: re-running re-imports meshes/textures/audio and rebuilds materials.
"""
import os
import traceback
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log('[FR-IMPORT] ' + str(msg))


def step(name, fn):
    try:
        fn()
        log('OK   ' + name)
        return True
    except Exception:
        log('FAIL ' + name + '\n' + traceback.format_exc())
        return False


# ------------------------------------------------------------------ meshes
def import_meshes():
    src_dir = os.path.join(RAW, 'Meshes')
    files = sorted(f for f in os.listdir(src_dir) if f.lower().endswith('.fbx'))
    for fn in files:
        name = os.path.splitext(fn)[0]
        task = unreal.AssetImportTask()
        task.filename = os.path.join(src_dir, fn)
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
        task.options = ui
        AT.import_asset_tasks([task])
    # report
    for fn in files:
        name = os.path.splitext(fn)[0]
        path = BASE + '/Meshes/' + name
        sm = EAL.load_asset(path)
        if not sm:
            log('MESH MISSING after import: ' + name)
            continue
        try:
            b = sm.get_bounds()
            org = b.origin
            ext = b.box_extent
            slots = [str(m.material_slot_name) for m in sm.get_editor_property('static_materials')]
            log('MESH %-18s origin=(%.1f,%.1f,%.1f) extent=(%.1f,%.1f,%.1f) size_m=(%.2f,%.2f,%.2f) slots=%s' % (
                name, org.x, org.y, org.z, ext.x, ext.y, ext.z, ext.x * 2 / 100.0, ext.y * 2 / 100.0, ext.z * 2 / 100.0, ','.join(slots)))
        except Exception as e:
            log('MESH %s bounds error %s' % (name, e))


# ------------------------------------------------------------------ textures
def _tex_kind(name):
    if name.endswith('_BC') or '_BC_' in name:
        return 'BC'
    if name.endswith('_N'):
        return 'N'
    if name.endswith('_ORM'):
        return 'ORM'
    if name.endswith('_E'):
        return 'E'
    return 'DEFAULT'


def import_textures():
    src_dir = os.path.join(RAW, 'Textures')
    files = []
    for base, _dirs, fns in os.walk(src_dir):
        for fn in sorted(fns):
            if fn.lower().endswith('.png'):
                files.append(os.path.join(base, fn))
    files.sort()
    tasks = []
    for fp in files:
        fn = os.path.basename(fp)
        name = os.path.splitext(fn)[0]
        task = unreal.AssetImportTask()
        task.filename = fp
        task.destination_path = BASE + '/Textures'
        task.destination_name = name
        task.replace_existing = True
        task.automated = True
        task.save = True
        tasks.append(task)
    # import in batches of 8 to keep memory / time per task sane for 4K atlases
    for i in range(0, len(tasks), 8):
        AT.import_asset_tasks(tasks[i:i + 8])
    for fp in files:
        fn = os.path.basename(fp)
        name = os.path.splitext(fn)[0]
        kind = _tex_kind(name)
        tex = EAL.load_asset(BASE + '/Textures/' + name)
        if tex:
            try:
                if kind == 'N':
                    tex.set_editor_property('srgb', False)
                    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
                elif kind in ('ORM', 'E'):
                    tex.set_editor_property('srgb', False)
                    try:
                        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
                    except Exception:
                        pass
                else:
                    tex.set_editor_property('srgb', True)
                EAL.save_loaded_asset(tex)
            except Exception as e:
                log('tex setting fail %s: %s' % (name, e))
            log('TEX  %-26s kind=%s -> %s' % (name, kind, tex.get_class().get_name()))
        else:
            log('TEX MISSING: ' + name)


# ------------------------------------------------------------------ materials
def new_material(name):
    path = BASE + '/Materials/' + name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset(name, BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    return mat


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3] if len(default) > 3 else 1.0))
    return e


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def mul(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def add(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionAdd, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def set_usage(mat):
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass


def try_recompile(mat):
    try:
        MEL.recompile_material(mat)
    except Exception as e:
        log('recompile deferred (no renderer in commandlet): ' + str(e)[:120])


def build_materials():
    # ---- M_FuelParam (master for vehicles + world palette MIDs)
    m = new_material('M_FuelParam')
    base = vec_param(m, 'BaseColor', (0.5, 0.5, 0.5, 1.0), -600, -260)
    met = scalar_param(m, 'Metallic', 0.0, -600, -40)
    rough = scalar_param(m, 'Roughness', 0.5, -600, 60)
    ecol = vec_param(m, 'EmissiveColor', (1.0, 1.0, 1.0, 1.0), -820, 220)
    estr = scalar_param(m, 'EmissiveStrength', 0.0, -600, 380)
    emul = mul(m, ecol, estr, -360, 240)
    MEL.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(met, '', unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(emul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_FuelVehiclePBR (hero vehicle material: baked BaseColor / Normal / ORM / Emissive atlases)
    m = new_material('M_FuelVehiclePBR')
    def tex_param(mat, pname, default_tex, sampler, x, y):
        e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
        e.set_editor_property('parameter_name', pname)
        if default_tex:
            try:
                e.set_editor_property('texture', default_tex)
            except Exception as ex:
                log('tex_param default fail %s: %s' % (pname, ex))
        try:
            e.set_editor_property('sampler_type', sampler)
        except Exception as ex:
            log('tex_param sampler fail %s: %s' % (pname, ex))
        return e
    t_bc = tex_param(m, 'BaseColorTex', EAL.load_asset(BASE + '/Textures/T_CarDuneReaper_BC_0'),
                     unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -340)
    t_orm = tex_param(m, 'ORMTex', EAL.load_asset(BASE + '/Textures/T_CarDuneReaper_ORM'),
                      unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -760, -100)
    t_n = tex_param(m, 'NormalTex', EAL.load_asset(BASE + '/Textures/T_CarDuneReaper_N'),
                    unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 140)
    t_e = tex_param(m, 'EmissiveTex', EAL.load_asset(BASE + '/Textures/T_CarDuneReaper_E'),
                    unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -760, 380)
    estr = scalar_param(m, 'EmissiveStrength', 6.0, -460, 520)
    emul = mul(m, t_e, estr, -400, 420)
    MEL.connect_material_property(t_bc, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(t_orm, 'R', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(t_orm, 'G', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(t_orm, 'B', unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(t_n, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    MEL.connect_material_property(emul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    try:
        m.set_editor_property('two_sided', False)
    except Exception:
        pass
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_FuelParticle (unlit translucent puffs / mist / dust)
    m = new_material('M_FuelParticle')
    col = vec_param(m, 'BaseColor', (1.0, 1.0, 1.0, 1.0), -600, -150)
    opa = scalar_param(m, 'Opacity', 0.4, -600, 90)
    MEL.connect_material_property(col, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(opa, '', unreal.MaterialProperty.MP_OPACITY)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_Terrain (procedural mesh vertex color * tiling detail)
    m = new_material('M_Terrain')
    tex = EAL.load_asset(BASE + '/Textures/T_TerrainDetail')
    vc = expr(m, unreal.MaterialExpressionVertexColor, -900, -220)
    ts = expr(m, unreal.MaterialExpressionTextureSample, -900, 20)
    ts.set_editor_property('texture', tex)
    boost = const(m, 0.85, -900, 260)
    tm = mul(m, ts, boost, -640, 40)
    bias = const(m, 0.50, -640, 180)
    ad = add(m, tm, bias, -560, 90)
    sat = expr(m, unreal.MaterialExpressionSaturate, -440, 90)
    MEL.connect_material_expressions(ad, '', sat, '')
    cm = mul(m, vc, sat, -300, -120)
    MEL.connect_material_property(cm, '', unreal.MaterialProperty.MP_BASE_COLOR)
    rg = const(m, 0.93, -300, 80)
    MEL.connect_material_property(rg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_Track (ribbon road: tiling tyre-track texture * Tint)
    m = new_material('M_Track')
    tex = EAL.load_asset(BASE + '/Textures/T_TrackDetail')
    ts = expr(m, unreal.MaterialExpressionTextureSample, -900, -60)
    ts.set_editor_property('texture', tex)
    boost = const(m, 1.55, -900, 180)
    tm = mul(m, ts, boost, -660, -20)
    sat = expr(m, unreal.MaterialExpressionSaturate, -500, -20)
    MEL.connect_material_expressions(tm, '', sat, '')
    tint = vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -660, 200)
    tm2 = mul(m, sat, tint, -320, 20)
    MEL.connect_material_property(tm2, '', unreal.MaterialProperty.MP_BASE_COLOR)
    rg = const(m, 0.86, -320, 180)
    MEL.connect_material_property(rg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    sp = const(m, 0.25, -320, 260)
    MEL.connect_material_property(sp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)


# ------------------------------------------------------------------ audio
def import_audio():
    src_dir = os.path.join(RAW, 'Audio')
    files = sorted(f for f in os.listdir(src_dir) if f.lower().endswith('.wav'))
    tasks = []
    for fn in files:
        name = os.path.splitext(fn)[0]
        task = unreal.AssetImportTask()
        task.filename = os.path.join(src_dir, fn)
        task.destination_path = BASE + '/Audio'
        task.destination_name = name
        task.replace_existing = True
        task.automated = True
        task.save = True
        tasks.append(task)
    AT.import_asset_tasks(tasks)
    loops = {'SFX_Engine', 'SFX_Wind', 'SFX_Boost'}
    for fn in files:
        name = os.path.splitext(fn)[0]
        snd = EAL.load_asset(BASE + '/Audio/' + name)
        if not snd:
            log('AUDIO MISSING: ' + name)
            continue
        try:
            if name in loops:
                snd.set_editor_property('looping', True)
            snd.set_editor_property('volume', 1.0)
            EAL.save_loaded_asset(snd)
        except Exception as e:
            log('audio setting fail %s: %s' % (name, e))
        log('AUDIO %s -> %s' % (name, snd.get_class().get_name()))


# ------------------------------------------------------------------ map
def create_map():
    map_path = BASE + '/Maps/PrimeRidge'
    if EAL.does_asset_exist(map_path):
        log('MAP already exists: ' + map_path)
        return
    created = False
    try:
        les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        if les:
            created = bool(les.new_level(map_path))
            if created:
                les.save_current_level()
                log('MAP created via LevelEditorSubsystem')
    except Exception:
        log('LevelEditorSubsystem path failed:\n' + traceback.format_exc())
    if not created:
        try:
            created = bool(unreal.EditorLevelLibrary.new_level(map_path))
            if created:
                unreal.EditorLevelLibrary.save_current_level()
                log('MAP created via EditorLevelLibrary')
        except Exception:
            log('EditorLevelLibrary path failed:\n' + traceback.format_exc())
    if not created:
        try:
            world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
            ok = unreal.EditorLoadingAndSavingUtils.save_map(world, map_path)
            log('MAP created via EditorLoadingAndSavingUtils: %s' % ok)
        except Exception:
            log('EditorLoadingAndSavingUtils path failed:\n' + traceback.format_exc())


log('=== FUEL: AFTERBURN asset import start === project=' + ROOT)
step('import_meshes', import_meshes)
step('import_textures', import_textures)
step('build_materials', build_materials)
step('import_audio', import_audio)
step('create_map', create_map)
log('=== asset import finished ===')