"""Import PolyForge-downloaded Poly Haven desert models + textures into UE and build M_SinaiFoliage.

Pipeline (paired with Tools/prep_ph_forge_models.py + ArtSource/Blender/ph_forge_gltf2fbx.py):
  1. T_FH_<Name>_diff[K]     (sRGB albedo jpg)
     T_FH_<Name>_diff[K]_N   (normal PNG, already DX-flipped)
     T_FH_<Name>_diff_alpha  (foliage opacity mask, linear)
  2. M_SinaiFoliage: two-sided, BLEND_MASKED, params Tex / NormalTex / AlphaTex / Tint / UVScale / Roughness
  3. /Game/FuelRace/Meshes/SM_FH_<Name>  (FBX, classic LODs - project has Nanite disabled, pivot = bottom-centre)

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/import_ph_forge_models.py -unattended -nosplash -AllowCommandletRendering
"""
import json
import os
import traceback

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')
MESH_DIR = os.path.join(ROOT, 'RawAssets', 'Meshes')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()

# P48：运行时 LOD 减免改用 Nanite 虚拟几何，不再靠低模。≥ NANITE_MIN_TRIS 的网格导入时直接烘焙 Nanite 数据并在
# 网格资源上启用 nanite_settings.enabled；更小的细碎植物（草簇/小花）本来就只有几百~几千三角，保持经典 LOD0 全精度。
NANITE_MIN_TRIS = 8000


def log(m):
    unreal.log('[FR-PHFH] ' + str(m))


def import_tex(src, name, kind):
    if not src or not os.path.exists(src):
        log('MISSING TEX FILE %s (%s)' % (src, name))
        return None
    dst = BASE + '/Textures/' + name
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = name
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(dst)
    if not tex:
        log('TEX IMPORT FAILED ' + name)
        return None
    try:
        if kind == 'normal':
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        elif kind == 'mask':
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        else:
            tex.set_editor_property('srgb', True)
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT)
            tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
        EAL.save_loaded_asset(tex)
    except Exception as ex:
        log('tex prop %s: %s' % (name, ex))
    return tex


# ------------------------------------------------------------------ material helpers
def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def scalar_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', default)
    return e


def vec_param(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property('parameter_name', name)
    e.set_editor_property('default_value', unreal.LinearColor(default[0], default[1], default[2], default[3]))
    return e


def mul(mat, a, b, x, y):
    e = expr(mat, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(a, '', e, 'A')
    MEL.connect_material_expressions(b, '', e, 'B')
    return e


def tex_param(mat, pname, tex, sampler, x, y):
    e = expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property('parameter_name', pname)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler %s: %s' % (pname, ex))
    if tex:
        e.set_editor_property('texture', tex)
    return e


def build_foliage_material(default_alpha):
    path = BASE + '/Materials/M_SinaiFoliage'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset('M_SinaiFoliage', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    try:
        m.set_editor_property('opacity_mask_clip_value', 0.35)
    except Exception as ex:
        log('opacity_mask_clip_value: %s' % ex)
    uv = expr(m, unreal.MaterialExpressionTextureCoordinate, -1120, 150)
    uvs = scalar_param(m, 'UVScale', 1.0, -1120, 280)
    uvm = mul(m, uv, uvs, -930, 200)
    tex = tex_param(m, 'Tex', None, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    MEL.connect_material_expressions(uvm, '', tex, 'UVs')
    tint = vec_param(m, 'Tint', (1.0, 1.0, 1.0, 1.0), -760, 40)
    bc = mul(m, tex, tint, -420, -110)
    # (P12: base colour is wired after the AO cavity multiply further down)
    nrm_default = EAL.load_asset('/Engine/EngineMaterials/DefaultNormal')
    if nrm_default is None:
        nrm_default = EAL.load_asset(BASE + '/Textures/T_FH_Boulder01_diff_N')
    nrm = tex_param(m, 'NormalTex', nrm_default, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 440)
    MEL.connect_material_expressions(uvm, '', nrm, 'UVs')
    MEL.connect_material_property(nrm, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    if default_alpha is None:
        default_alpha = EAL.load_asset(BASE + '/Textures/T_FH_WildRooibosBush_diff_alpha')
    alp = tex_param(m, 'AlphaTex', default_alpha, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -760, 700)
    MEL.connect_material_expressions(uvm, '', alp, 'UVs')
    MEL.connect_material_property(alp, 'R', unreal.MaterialProperty.MP_OPACITY_MASK)
    rg = scalar_param(m, 'Roughness', 0.85, -760, 220)
    # P12: real per-model ARM map (R = roughness, G = AO, B = metallic; T_FH_*_diff_arm) replaces the 0.85 constant;
    # flat fallback T_Sinai_Flat_R (R 0.88, AO 1, metal 0) for models without an arm map.
    rt = tex_param(m, 'RoughTex', EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_R'),
                   unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -760, 900)
    MEL.connect_material_expressions(uvm, '', rt, 'UVs')
    rch = expr(m, unreal.MaterialExpressionComponentMask, -520, 860)
    rch.set_editor_property('r', True); rch.set_editor_property('g', False)
    rch.set_editor_property('b', False); rch.set_editor_property('a', False)
    MEL.connect_material_expressions(rt, '', rch, '')
    gch = expr(m, unreal.MaterialExpressionComponentMask, -520, 940)
    gch.set_editor_property('r', False); gch.set_editor_property('g', True)
    gch.set_editor_property('b', False); gch.set_editor_property('a', False)
    MEL.connect_material_expressions(rt, '', gch, '')
    bch = expr(m, unreal.MaterialExpressionComponentMask, -520, 1020)
    bch.set_editor_property('r', False); bch.set_editor_property('g', False)
    bch.set_editor_property('b', True); bch.set_editor_property('a', False)
    MEL.connect_material_expressions(rt, '', bch, '')
    rough_mul = scalar_param(m, 'RoughMul', 1.0, -520, 1100)
    r0 = mul(m, rch, rough_mul, -340, 860)
    rsat = expr(m, unreal.MaterialExpressionSaturate, -200, 860)
    MEL.connect_material_expressions(r0, '', rsat, '')
    MEL.connect_material_property(rsat, '', unreal.MaterialProperty.MP_ROUGHNESS)
    # P21: AO defaults softened (1.0 / 0.38 -> 0.45 / 0.08): the ARM AO maps were multiplying dark scan albedo into
    # near-black foliage.  FH scatter MIDs also set these explicitly in SpawnFHScatter.
    ao_str = scalar_param(m, 'AOStrength', 0.45, -520, 1180)
    one = const(m, 1.0, -520, 1260)
    ao_lerp = expr(m, unreal.MaterialExpressionLinearInterpolate, -340, 1140)
    MEL.connect_material_expressions(one, '', ao_lerp, 'A')
    MEL.connect_material_expressions(gch, '', ao_lerp, 'B')
    MEL.connect_material_expressions(ao_str, '', ao_lerp, 'Alpha')
    MEL.connect_material_property(ao_lerp, '', unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    ao_cav = scalar_param(m, 'AOCavity', 0.08, -520, 1340)
    cav = expr(m, unreal.MaterialExpressionLinearInterpolate, -340, 1300)
    MEL.connect_material_expressions(one, '', cav, 'A')
    MEL.connect_material_expressions(gch, '', cav, 'B')
    MEL.connect_material_expressions(ao_cav, '', cav, 'Alpha')
    bc_cav0 = mul(m, bc, cav, -120, -110)
    # P21: per-texture linear albedo gain (calibrated table in FuelFHAlbedoGain.inl -> AlbedoGain param)
    alb_gain = scalar_param(m, 'AlbedoGain', 1.0, -120, 40)
    bc_cav = mul(m, bc_cav0, alb_gain, 60, -110)
    MEL.connect_material_property(bc_cav, '', unreal.MaterialProperty.MP_BASE_COLOR)
    _ = rg  # kept as a parameter so any legacy MID that sets Roughness stays valid
    met_mul = scalar_param(m, 'MetalMul', 1.0, -520, 1420)
    mt = mul(m, bch, met_mul, -340, 1420)
    MEL.connect_material_property(mt, '', unreal.MaterialProperty.MP_METALLIC)
    MEL.connect_material_property(scalar_param(m, 'Specular', 0.30, -420, 250), '', unreal.MaterialProperty.MP_SPECULAR)
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh'):
        try:
            m.set_editor_property(prop, True)
        except Exception as ex:
            log('usage %s: %s' % (prop, ex))
    try:
        MEL.recompile_material(m)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:120])
    EAL.save_loaded_asset(m)
    log('MAT M_SinaiFoliage built (masked, two-sided)')


def main():
    recs = json.load(open(MANIFEST, 'r', encoding='utf-8'))
    only = [s for s in os.environ.get('FR_PHFH_ONLY', '').split(',') if s]
    if only:
        recs = [r for r in recs if r.get('id') in only]
    only = os.environ.get('FR_PHFH_ONLY', '')
    if only:
        ids = set(only.split(','))
        recs = [r for r in recs if r['id'] in ids]
    log('manifest models=%d' % len(recs))

    # P12 material-only refresh (no mesh / texture re-import): FR_PHFH_MAT_ONLY=1
    if os.environ.get('FR_PHFH_MAT_ONLY'):
        build_foliage_material(EAL.load_asset(BASE + '/Textures/T_FH_WildRooibosBush_diff_alpha'))
        log('MAT-ONLY done')
        return

    # 1) textures -------------------------------------------------------------
    tex_count = 0
    alpha_default = None
    for rec in recs:
        for i, t in enumerate(rec['texs']):
            nm = t['tex']
            if import_tex(t['diff'], nm, 'albedo'):
                tex_count += 1
            if t.get('normal') and import_tex(t['normal'], nm + '_N', 'normal'):
                tex_count += 1
        if rec.get('alpha_map') and rec.get('alpha_tex'):
            asrc = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai', rec['alpha_tex'] + '.png')
            atex = import_tex(asrc, rec['alpha_tex'], 'mask')
            if atex:
                tex_count += 1
                if alpha_default is None:
                    alpha_default = atex
    log('textures imported=%d' % tex_count)

    # 2) foliage material -----------------------------------------------------
    # P27: FR_PHFH_SKIP_MAT=1 keeps the existing M_SinaiFoliage master (used by split-variant / mesh-only imports
    # that do not re-import any texture).
    try:
        if os.environ.get('FR_PHFH_SKIP_MAT'):
            log('M_SinaiFoliage rebuild skipped (FR_PHFH_SKIP_MAT)')
        else:
            build_foliage_material(alpha_default)
    except Exception:
        log('M_SinaiFoliage FAIL\n' + traceback.format_exc())

    # 3) meshes ---------------------------------------------------------------
    ok_mesh = 0
    for rec in recs:
        if rec.get('split_meshes'):
            # P27: multi-specimen glb -> the welded mesh is retired, its SM_FH_<Name>V<k> variants are imported instead
            log('SKIP welded mesh %s (split into %d variants)' % (rec['mesh'], len(rec['split_meshes'])))
            continue
        name = rec['mesh']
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
                smd.build_nanite = rec['tris'] >= NANITE_MIN_TRIS
            except Exception as ex:
                log('build_nanite %s: %s' % (name, ex))
            task.options = ui
            AT.import_asset_tasks([task])
            sm = EAL.load_asset(BASE + '/Meshes/' + name)
            if not sm:
                log('MESH IMPORT FAILED ' + name)
                continue
            ok_mesh += 1
            b = sm.get_bounds()
            o, e = b.origin, b.box_extent
            slots = [str(m.material_slot_name) for m in sm.get_editor_property('static_materials')]
            log('MESH %-28s org=(%.1f,%.1f,%.1f) size_m=(%.2f,%.2f,%.2f) slots=%s' % (
                name, o.x, o.y, o.z, e.x * 2 / 100.0, e.y * 2 / 100.0, e.z * 2 / 100.0, ','.join(slots)))
        except Exception:
            log('MESH IMPORT EXC %s\n%s' % (name, traceback.format_exc()))
    log('DONE meshes=%d/%d textures=%d' % (ok_mesh, len(recs), tex_count))


main()