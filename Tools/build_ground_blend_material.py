"""P1 feathered ground-overlay material M_SinaiGroundBlend.

Same input parameters as M_SinaiGround (Tex / Tint / UVScale / NormalTex / Roughness) so MakeSurfaceMID can drive it,
but blended Translucent with Opacity = VertexColor.A and surface-per-pixel lighting. The verge sheets built by
AFuelSinaiMap::BuildOverlays write a smooth alpha ramp into the vertex colour (1 in the opaque core -> 0 on the outer
column), so every ground photo strip dissolves into the terrain material instead of ending in a hard/black seam.
Fallback: if TLM_SurfacePerPixelLighting is rejected by the engine version, TLM_Surface is used (still per-pixel sun).

Run: UE_EDITOR_CMD FuelRace.uproject -run=pythonscript -script=Tools/build_ground_blend_material.py -unattended -nosplash -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary


def log(m):
    unreal.log('[FR-GROUNDBLEND] ' + str(m))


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
    if tex:
        e.set_editor_property('texture', tex)
    try:
        e.set_editor_property('sampler_type', sampler)
    except Exception as ex:
        log('sampler %s: %s' % (pname, ex))
    return e


def main():
    salt = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan')
    salt_n = EAL.load_asset(BASE + '/Textures/T_Sinai_SaltPan_N')
    flat_n = EAL.load_asset(BASE + '/Textures/T_Sinai_Flat_N')
    if not salt:
        log('MISSING T_Sinai_SaltPan')
        return
    path = BASE + '/Materials/M_SinaiGroundBlend'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_SinaiGroundBlend', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    # per-pixel translucent lighting (sun + sky light + fog on the sheet); older enum spellings tried as fallback
    lit_ok = False
    for enum_name, val_name in (('TranslucencyLightingMode', 'TLM_SURFACE_PER_PIXEL_LIGHTING'),
                                ('TranslucencyLightingMode', 'SURFACE_PER_PIXEL_LIGHTING'),
                                ('TranslucencyLightingMode', 'TLM_SURFACE'),
                                ('TranslucencyLightingMode', 'SURFACE')):
        try:
            enum = getattr(unreal, enum_name)
            val = getattr(enum, val_name)
            mat.set_editor_property('translucency_lighting_mode', val)
            log('translucency_lighting_mode = %s' % val_name)
            lit_ok = True
            break
        except Exception as ex:
            log('translucency_lighting_mode %s rejected: %s' % (val_name, str(ex)[:90]))
    # fallback: if the property does not exist at all, the default (volumetric non-directional) stays
    try:
        mat.set_editor_property('cast_dynamic_shadow_as_masked', False)
    except Exception:
        pass

    guv = expr(mat, unreal.MaterialExpressionTextureCoordinate, -1120, 150)
    guvs = scalar_param(mat, 'UVScale', 1.0, -1120, 280)
    guvm = mul(mat, guv, guvs, -930, 200)
    gt = tex_param(mat, 'Tex', salt, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -760, -220)
    MEL.connect_material_expressions(guvm, '', gt, 'UVs')
    gtint = vec_param(mat, 'Tint', (1.0, 1.0, 1.0, 1.0), -760, 40)
    gmul = mul(mat, gt, gtint, -420, -110)
    # Distance detail fade: beyond FadeStart..FadeEnd (cm) the photo detail dissolves into the texture's own average
    # linear colour (FarColor) and a flat up normal. Grazing far ground can not resolve 4K texels anyway (aniso 16
    # caps out) so the sheet reads as smooth sand that matches the terrain instead of striped smear.
    depth = expr(mat, unreal.MaterialExpressionPixelDepth, -1120, 540)
    # P3: photo detail now holds to ~42 m and dissolves into FarColor over 42-112 m (was 11-35 m), so mid-distance
    # ground keeps real texture instead of turning into a flat colour patch.
    fstart = scalar_param(mat, 'FadeStartCm', 4200.0, -1120, 640)
    fspan = scalar_param(mat, 'FadeSpanCm', 7000.0, -1120, 740)
    fsub = expr(mat, unreal.MaterialExpressionSubtract, -900, 560)
    MEL.connect_material_expressions(depth, '', fsub, 'A')
    MEL.connect_material_expressions(fstart, '', fsub, 'B')
    fdiv = expr(mat, unreal.MaterialExpressionDivide, -760, 560)
    MEL.connect_material_expressions(fsub, '', fdiv, 'A')
    MEL.connect_material_expressions(fspan, '', fdiv, 'B')
    fsat = expr(mat, unreal.MaterialExpressionSaturate, -600, 560)
    MEL.connect_material_expressions(fdiv, '', fsat, '')
    farcol = vec_param(mat, 'FarColor', (0.55, 0.44, 0.30, 1.0), -420, 120)
    blerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -240, -60)
    MEL.connect_material_expressions(gmul, '', blerp, 'A')
    MEL.connect_material_expressions(farcol, '', blerp, 'B')
    MEL.connect_material_expressions(fsat, '', blerp, 'Alpha')
    MEL.connect_material_property(blerp, '', unreal.MaterialProperty.MP_BASE_COLOR)
    gn = tex_param(mat, 'NormalTex', salt_n if salt_n else flat_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -760, 440)
    MEL.connect_material_expressions(guvm, '', gn, 'UVs')
    upv = expr(mat, unreal.MaterialExpressionConstant3Vector, -420, 520)
    upv.set_editor_property('constant', unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    nlerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -240, 300)
    MEL.connect_material_expressions(gn, 'RGB', nlerp, 'A')
    MEL.connect_material_expressions(upv, '', nlerp, 'B')
    MEL.connect_material_expressions(fsat, '', nlerp, 'Alpha')
    MEL.connect_material_property(nlerp, '', unreal.MaterialProperty.MP_NORMAL)
    grg = scalar_param(mat, 'Roughness', 0.90, -760, 220)
    MEL.connect_material_property(grg, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(const(mat, 0.2, -420, 250), '', unreal.MaterialProperty.MP_SPECULAR)

    # opacity = vertex alpha (feather ramp written by BuildOverlays) x distance dissolve (P3): past AlphaStartCm the sheet
    # itself fades out over AlphaSpanCm so the layered terrain material (procedural ripples + photo layers) takes over
    # instead of leaving a flat FarColor slab painted over the desert.
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1120, 700)
    astart = scalar_param(mat, 'AlphaStartCm', 5200.0, -1120, 840)
    aspan = scalar_param(mat, 'AlphaSpanCm', 7600.0, -1120, 940)
    asub = expr(mat, unreal.MaterialExpressionSubtract, -900, 860)
    MEL.connect_material_expressions(depth, '', asub, 'A')
    MEL.connect_material_expressions(astart, '', asub, 'B')
    adiv = expr(mat, unreal.MaterialExpressionDivide, -760, 860)
    MEL.connect_material_expressions(asub, '', adiv, 'A')
    MEL.connect_material_expressions(aspan, '', adiv, 'B')
    asat = expr(mat, unreal.MaterialExpressionSaturate, -620, 860)
    MEL.connect_material_expressions(adiv, '', asat, '')
    aone = expr(mat, unreal.MaterialExpressionOneMinus, -480, 860)
    MEL.connect_material_expressions(asat, '', aone, '')
    opmul = expr(mat, unreal.MaterialExpressionMultiply, -320, 760)
    MEL.connect_material_expressions(vc, 'A', opmul, 'A')
    MEL.connect_material_expressions(aone, '', opmul, 'B')
    MEL.connect_material_property(opmul, '', unreal.MaterialProperty.MP_OPACITY)

    for prop in ('used_with_instanced_static_meshes', 'used_with_static_mesh', 'used_with_particle_sprites'):
        try:
            mat.set_editor_property(prop, True)
        except Exception:
            pass
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_SinaiGroundBlend rebuilt: translucent, opacity = VertexColor.A, per-pixel lit (%s)' % lit_ok)


main()