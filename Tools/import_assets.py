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
    # Optional subset filter (comma separated name substrings): FR_IMPORT_MESH_FILTER=SM_DuneReaper,SM_Wheel_
    mesh_filter = [s.strip().lower() for s in os.environ.get('FR_IMPORT_MESH_FILTER', '').split(',') if s.strip()]
    if mesh_filter:
        files = [f for f in files if any(s in f.lower() for s in mesh_filter)]
        log('MESH filter %s -> %d files' % (','.join(mesh_filter), len(files)))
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
        try:
            # Poly Haven scanned meshes are 60k-200k tris: build them with Nanite so the instanced batches stay cheap.
            smd.build_nanite = bool(name.startswith('SM_PH_'))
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
            if name in ('SM_Sinai_Cliff_A', 'SM_Sinai_Cliff_B', 'SM_Sinai_Mesa', 'SM_Sinai_Spire', 'SM_PH_Cliff01', 'SM_PH_Cliff02'):
                # RegisterRockISM / NudgeRocksClearOfRoute read LOD0 position vertices at runtime for footprint
                # colliders; cooked builds strip CPU vertex data unless AllowCPUAccess is enabled on the asset.
                sm.set_editor_property('allow_cpu_access', True)
                EAL.save_asset(path, False)
        except Exception as e:
            log('MESH %s allow_cpu_access error %s' % (name, e))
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
    # Optional subset filter (comma separated path substrings, e.g. FR_TEXTURE_FILTER=Textures/Vehicles,Textures/Wheels)
    tex_filter = [s.strip().replace('\\', '/').lower() for s in os.environ.get('FR_TEXTURE_FILTER', '').split(',') if s.strip()]
    if tex_filter:
        files = [fp for fp in files if any(s in fp.replace('\\', '/').lower() for s in tex_filter)]
        log('TEXTURE filter %s -> %d files' % (','.join(tex_filter), len(files)))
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
                    try:
                        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
                    except Exception:
                        pass
                elif kind in ('ORM', 'E'):
                    tex.set_editor_property('srgb', False)
                    try:
                        tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
                    except Exception:
                        pass
                    try:
                        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
                    except Exception:
                        pass
                else:
                    tex.set_editor_property('srgb', True)
                    try:
                        tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
                    except Exception:
                        pass
                # v6 (4K texture pass): never cap the imported size, keep full mip chains, and pin the hero world /
                # ground / road / scanned-rock textures in GPU memory (never_stream) so streaming can never swap in
                # blurry low mips while driving or during the capture tour.
                try:
                    tex.set_editor_property('max_texture_size', 0)
                except Exception:
                    pass
                try:
                    if kind != 'E' and (name.startswith('T_Sinai_') or name.startswith('T_PH_') or name in ('T_TerrainDetail', 'T_TrackDetail')):
                        tex.set_editor_property('never_stream', True)
                except Exception:
                    pass
                EAL.save_loaded_asset(tex)
            except Exception as e:
                log('tex setting fail %s: %s' % (name, e))
            try:
                w, h = tex.blueprint_get_size_x(), tex.blueprint_get_size_y()
                log('TEX  %-26s kind=%-3s %dx%d never_stream=%s -> %s' % (name, kind, w, h, tex.get_editor_property('never_stream'), tex.get_class().get_name()))
            except Exception:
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

    # ---- M_SinaiRoad (per-stage Sinai ribbon: full texture parameter * Tint, UV tiled by the mesh, optional relief)
    m = new_material('M_SinaiRoad')
    rt = tex_param(m, 'Tex', EAL.load_asset(BASE + '/Textures/T_Sinai_RoadSS1'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    rtint = vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -760, 40)
    rmul = mul(m, rt, rtint, -420, -110)
    MEL.connect_material_property(rmul, '', unreal.MaterialProperty.MP_BASE_COLOR)
    rn = tex_param(m, 'NormalTex', EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_N'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 440)
    MEL.connect_material_property(rn, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    rrg = scalar_param(m, 'Roughness', 0.86, -760, 220)
    MEL.connect_material_property(rrg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    rsp = const(m, 0.25, -420, 250)
    MEL.connect_material_property(rsp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_SinaiGround (tiling ground overlays: salt pan / wadi mud / gravel field / city paving, with relief)
    m = new_material('M_SinaiGround')
    guv = expr(m, unreal.MaterialExpressionTextureCoordinate, -1120, 150)
    guvs = scalar_param(m, 'UVScale', 1.0, -1120, 280)
    guvm = mul(m, guv, guvs, -930, 200)
    gt = tex_param(m, 'Tex', EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    MEL.connect_material_expressions(guvm, '', gt, 'UVs')
    gtint = vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -760, 40)
    gmul = mul(m, gt, gtint, -420, -110)
    MEL.connect_material_property(gmul, '', unreal.MaterialProperty.MP_BASE_COLOR)
    gn = tex_param(m, 'NormalTex', EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan_N'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 440)
    MEL.connect_material_expressions(guvm, '', gn, 'UVs')
    MEL.connect_material_property(gn, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    grg = scalar_param(m, 'Roughness', 0.90, -760, 220)
    MEL.connect_material_property(grg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    gsp = const(m, 0.2, -420, 250)
    MEL.connect_material_property(gsp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_SinaiTerrain (Sinai vertex-coloured terrain * neutral desert grain detail with relief + macro mottling)
    m = new_material('M_SinaiTerrain')
    tt = tex_param(m, 'Tex', EAL.load_asset(BASE + '/Textures/T_Sinai_Grain'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    tboost = scalar_param(m, 'Boost', 1.25, -760, 20)
    tg = mul(m, tt, tboost, -520, -130)
    # second, much larger sampling of the same grain breaks the 24 m tile repetition
    ttc = expr(m, unreal.MaterialExpressionTextureCoordinate, -1080, 120)
    tuv2 = mul(m, ttc, const(m, 0.27, -1080, 240), -900, 150)
    tt2 = tex_param(m, 'TexMacro', EAL.load_asset(BASE + '/Textures/T_Sinai_Grain'),
                    unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, 330)
    try:
        MEL.connect_material_expressions(tuv2, '', tt2, 'UVs')
    except Exception as ex:
        log('M_SinaiTerrain macro UV hookup: %s' % str(ex)[:120])
    # macro value around 0.93 (texture mean 0.8): 0.55 + 0.42 * macro
    tmac0 = mul(m, tt2, const(m, 0.42, -520, 330), -520, 380)
    tmac1 = add(m, tmac0, const(m, 0.55, -520, 470), -420, 420)
    tsat = expr(m, unreal.MaterialExpressionSaturate, -340, 420)
    MEL.connect_material_expressions(tmac1, '', tsat, '')
    tgm = mul(m, tg, tsat, -260, -60)
    tvc = expr(m, unreal.MaterialExpressionVertexColor, -760, -420)
    tcm = mul(m, tvc, tgm, -140, -240)
    MEL.connect_material_property(tcm, '', unreal.MaterialProperty.MP_BASE_COLOR)
    tn = tex_param(m, 'NormalTex', EAL.load_asset(BASE + '/Textures/T_Sinai_Grain_N'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -520, 600)
    MEL.connect_material_property(tn, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    trg = scalar_param(m, 'Roughness', 0.92, -500, 60)
    MEL.connect_material_property(trg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    tsp = const(m, 0.22, -500, 140)
    MEL.connect_material_property(tsp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_Sign (banners / boards / sponsor panels / crowd / flags: emissive so they read at golden hour)
    m = new_material('M_Sign')
    st = tex_param(m, 'Tex', EAL.load_asset(BASE + '/Textures/T_Sinai_Banner_SS1'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    sstr = scalar_param(m, 'EmissiveStrength', 0.35, -760, 120)
    sem = mul(m, st, sstr, -420, 60)
    MEL.connect_material_property(st, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(sem, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    srg = const(m, 0.60, -420, 260)
    MEL.connect_material_property(srg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    ssp = const(m, 0.3, -420, 330)
    MEL.connect_material_property(ssp, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('two_sided', True)
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)

    # ---- M_Sea (Red Sea coastal water: vertex-colour gradient turquoise -> deep blue, translucent)
    m = new_material('M_Sea')
    svc = expr(m, unreal.MaterialExpressionVertexColor, -780, -200)
    stint = vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -780, 20)
    smul = mul(m, svc, stint, -440, -120)
    MEL.connect_material_property(smul, '', unreal.MaterialProperty.MP_BASE_COLOR)
    sem2 = mul(m, svc, const(m, 0.10, -780, 160), -440, 60)
    MEL.connect_material_property(sem2, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    sop = scalar_param(m, 'Opacity', 0.88, -780, 260)
    MEL.connect_material_property(sop, '', unreal.MaterialProperty.MP_OPACITY)
    srg2 = scalar_param(m, 'Roughness', 0.06, -780, 360)
    MEL.connect_material_property(srg2, '', unreal.MaterialProperty.MP_ROUGHNESS)
    ssp2 = const(m, 0.65, -440, 360)
    MEL.connect_material_property(ssp2, '', unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    try:
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as ex:
        log('M_Sea translucency mode: %s' % str(ex)[:100])
    set_usage(m)
    try_recompile(m)
    EAL.save_loaded_asset(m)


# ------------------------------------------------------------------ audio
# P62: 循环音频集合（导入后设置 looping=True；其余为一次性音效）
AUDIO_LOOPS = {
    'SFX_Engine', 'SFX_Engine_Idle', 'SFX_Engine_Low', 'SFX_Engine_Mid', 'SFX_Engine_High', 'SFX_Engine_Grit',
    'SFX_Wind', 'SFX_Boost', 'SFX_Skid',
    'SFX_Tire_Sand', 'SFX_Tire_Gravel', 'SFX_Tire_Road', 'SFX_Tire_Rock',
    'AMB_Desert_Wind', 'AMB_Sandstorm', 'AMB_Rain', 'AMB_Tornado',
}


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
    loops = AUDIO_LOOPS
    for fn in files:
        name = os.path.splitext(fn)[0]
        snd = EAL.load_asset(BASE + '/Audio/' + name)
        if not snd:
            log('AUDIO MISSING: ' + name)
            continue
        try:
            snd.set_editor_property('looping', name in loops)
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
ONLY = os.environ.get('FR_IMPORT_ONLY', '').strip()
if ONLY:
    log('FR_IMPORT_ONLY=' + ONLY)
for step_name, step_fn in [('import_meshes', import_meshes), ('import_textures', import_textures), ('build_materials', build_materials), ('import_audio', import_audio), ('create_map', create_map)]:
    if ONLY and step_name not in ONLY.split(','):
        continue
    step(step_name, step_fn)
log('=== asset import finished ===')