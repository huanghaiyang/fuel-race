"""P0 sandbox assets: volumetric raymarch material (M_SandVolume) + 3D density slice atlas default texture.
Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_sandbox_assets.py -unattended -nosplash
Idempotent: only creates / replaces T_SandVolAtlas + /Game/FuelRace/Materials/M_SandVolume.
"""
import os
import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm')
BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-SANDBOX-ASSETS] ' + str(m))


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


def new_material(name):
    path = BASE + '/Materials/' + name
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    return AT.create_asset(name, BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())


def set_usage(mat):
    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass


def try_recompile(mat):
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: ' + str(ex)[:120])


def import_default_atlas():
    src = os.path.join(RAW, 'T_SandVolAtlas.png')
    if not os.path.exists(src):
        log('MISSING ' + src)
        return None
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = BASE + '/Textures'
    task.destination_name = 'T_SandVolAtlas'
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])
    tex = EAL.load_asset(BASE + '/Textures/T_SandVolAtlas')
    if tex:
        tex.set_editor_property('srgb', False)
        try:
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
        except Exception as ex:
            log('compression: %s' % ex)
        tex.set_editor_property('never_stream', True)
        EAL.save_loaded_asset(tex)
        log('TEX T_SandVolAtlas imported (srgb=False)')
    return tex


def build_sand_volume(default_tex):
    mat = new_material('M_SandVolume')
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('two_sided', False)

    cam = expr(mat, unreal.MaterialExpressionCameraPositionWS, -1900, -260)
    wpos = expr(mat, unreal.MaterialExpressionWorldPosition, -1900, -160)
    try:
        wpos.set_editor_property('world_position_shader_offset', unreal.WorldPositionIncludedOffsets.WPT_ABSOLUTE_WORLD)
    except Exception as ex:
        log('wpos offset: %s' % ex)

    bmin = vec_param(mat, 'BoxMin', (-1000.0, -1000.0, -1000.0, 0.0), -1900, -40)
    bmax = vec_param(mat, 'BoxMax', (1000.0, 1000.0, 1000.0, 1.0), -1900, 60)
    color = vec_param(mat, 'Color', (0.62, 0.42, 0.24, 1.0), -1900, 160)
    dens = scalar_param(mat, 'DensityScale', 1.0, -1900, 280)
    dims = vec_param(mat, 'AtlasDims', (8.0, 3.0, 20.0, 0.0), -1900, 360)

    atlas = expr(mat, unreal.MaterialExpressionTextureObjectParameter, -1900, 470)
    atlas.set_editor_property('parameter_name', 'AtlasTex')
    if default_tex:
        atlas.set_editor_property('texture', default_tex)
    try:
        atlas.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    except Exception as ex:
        log('atlas sampler_type: %s' % ex)

    code = r'''
float3 ro = CamPos;
float3 rd = normalize(WorldPos - ro);
float3 inv = 1.0 / rd;
float3 t0 = (BoxMin - ro) * inv;
float3 t1 = (BoxMax - ro) * inv;
float3 tmn = min(t0, t1);
float3 tmx = max(t0, t1);
float tn = max(max(tmn.x, tmn.y), tmn.z);
float tf = min(min(tmx.x, tmx.y), tmx.z);
if (tf <= max(tn, 0.0)) { return float4(0.0, 0.0, 0.0, 0.0); }
tn = max(tn, 0.0);
float3 ext = max(BoxMax - BoxMin, float3(1.0, 1.0, 1.0));
float dt = (tf - tn) / 24.0;
float rnd = frac(sin(dot(WorldPos.xy, float2(12.9898, 78.233))) * 43758.5453);
float cols = AtlasDims.x;
float rows = AtlasDims.y;
float nz = AtlasDims.z;
float3 acc = float3(0.0, 0.0, 0.0);
float tr = 1.0;
float t = tn + dt * rnd;
for (int i = 0; i < 24; i++)
{
    float3 p = ro + rd * t;
    float3 q = (p - BoxMin) / ext;
    if (q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0 && q.z > 0.0 && q.z < 1.0)
    {
        float zf = clamp(q.z, 0.0, 1.0) * (nz - 1.001);
        float z0 = floor(zf);
        float fz = zf - z0;
        float z1 = min(z0 + 1.0, nz - 1.0);
        float2 g0 = float2(fmod(z0, cols), floor(z0 / cols));
        float2 g1 = float2(fmod(z1, cols), floor(z1 / cols));
        float2 uv0 = (g0 + float2(q.x, q.y)) / float2(cols, rows);
        float2 uv1 = (g1 + float2(q.x, q.y)) / float2(cols, rows);
        float d0 = Texture2DSampleLevel(AtlasTex, AtlasTexSampler, uv0, 0).r;
        float d1 = Texture2DSampleLevel(AtlasTex, AtlasTexSampler, uv1, 0).r;
        float d = saturate(lerp(d0, d1, fz) * DensityScale);
        float light = 0.60 + 0.55 * q.z + 0.10 * (q.x - 0.5);
        float a = 1.0 - exp(-d * dt * 0.050);
        acc += tr * a * light * Color;
        tr *= (1.0 - a);
    }
    t += dt;
}
float op = saturate(1.0 - tr);
float3 avg = op > 0.001 ? acc / op : float3(0.0, 0.0, 0.0);
return float4(avg, op);
'''
    custom = expr(mat, unreal.MaterialExpressionCustom, -1300, -100)
    custom.set_editor_property('code', code)
    try:
        custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    except Exception as ex:
        log('custom float4: %s' % ex)
        custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for nm in ('CamPos', 'WorldPos', 'BoxMin', 'BoxMax', 'Color', 'DensityScale', 'AtlasDims', 'AtlasTex'):
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        inputs.append(ci)
    custom.set_editor_property('inputs', inputs)
    MEL.connect_material_expressions(cam, '', custom, 'CamPos')
    MEL.connect_material_expressions(wpos, '', custom, 'WorldPos')
    MEL.connect_material_expressions(bmin, '', custom, 'BoxMin')
    MEL.connect_material_expressions(bmax, '', custom, 'BoxMax')
    MEL.connect_material_expressions(color, '', custom, 'Color')
    MEL.connect_material_expressions(dens, '', custom, 'DensityScale')
    MEL.connect_material_expressions(dims, '', custom, 'AtlasDims')
    MEL.connect_material_expressions(atlas, '', custom, 'AtlasTex')

    # Split float4 -> RGB emissive (emissive is multiplied by Opacity in unlit translucent, so feed un-premultiplied avg colour)
    mask_rgb = expr(mat, unreal.MaterialExpressionComponentMask, -900, -180)
    mask_rgb.set_editor_property('r', True)
    mask_rgb.set_editor_property('g', True)
    mask_rgb.set_editor_property('b', True)
    mask_rgb.set_editor_property('a', False)
    MEL.connect_material_expressions(custom, '', mask_rgb, '')
    MEL.connect_material_property(mask_rgb, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mask_a = expr(mat, unreal.MaterialExpressionComponentMask, -900, 60)
    mask_a.set_editor_property('r', False)
    mask_a.set_editor_property('g', False)
    mask_a.set_editor_property('b', False)
    mask_a.set_editor_property('a', True)
    MEL.connect_material_expressions(custom, '', mask_a, '')
    MEL.connect_material_property(mask_a, '', unreal.MaterialProperty.MP_OPACITY)

    set_usage(mat)
    try_recompile(mat)
    EAL.save_loaded_asset(mat)
    log('MAT M_SandVolume built')


if __name__ == '__main__':
    tex = import_default_atlas()
    build_sand_volume(tex)
    log('DONE')