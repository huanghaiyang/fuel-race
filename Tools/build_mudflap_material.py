"""P49: 构建后轮软体挡泥板材质 M_MudflapRubber（双面不透明，默认光照）。

节点结构：
  VertexColor.R → 脏污量（C++ 侧按“上净下脏”写入顶点色：顶部 18% 为 0，向下渐增并带竖向条纹噪声）
  BaseColor  = lerp(RubberColor(0.016,0.017,0.018), DustColor(0.30,0.22,0.135), VertexColor.R)
               * lerp(1.0, 0.55, MPC_FuelWet.Wetness)        （P47 全模型湿润：湿表面反照率压暗）
  Roughness  = lerp(0.88, 0.88*0.14=0.123, MPC_FuelWet.Wetness)（湿橡胶粗糙度大幅下降 → 天光反射）
  Specular   = 0.25
  two_sided = True（挡泥板是薄片，双面渲染，背面法线由引擎翻转）

Run: UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/build_mudflap_material.py -unattended -nosplash -AllowCommandletRendering
"""
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
MPC_PATH = BASE + '/Materials/MPC_FuelWet'


def log(m):
    unreal.log('[FR-MUDFLAP-MAT] ' + str(m))


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def const(mat, v, x, y):
    e = expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property('r', v)
    return e


def out_names_of(mat, node):
    try:
        return [str(x) for x in MEL.get_input_node_output_names_for_material_expression(mat, node)]
    except Exception:
        return []


def try_connect(mat, src, pin, dst, in_name, in_pin_idx):
    try:
        MEL.connect_material_expressions(src, pin, dst, in_name)
    except Exception:
        return False
    try:
        ins = MEL.get_inputs_for_material_expression(mat, dst)
        if not ins or len(ins) <= in_pin_idx:
            return False
        c = ins[in_pin_idx]
        ce = c.get_editor_property('expression') if c is not None else None
        if ce is None or ce.get_name() != src.get_name():
            return False
        outs = out_names_of(mat, src)
        if pin in outs:
            oi = c.get_editor_property('output_index')
            if oi != outs.index(pin):
                return False
        return True
    except Exception:
        return True


def connect_src(mat, src, pins, dst, in_name, in_pin_idx=0):
    for p in pins:
        if try_connect(mat, src, p, dst, in_name, in_pin_idx):
            return p
    return None


def main():
    path = BASE + '/Materials/M_MudflapRubber'
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = AT.create_asset('M_MudflapRubber', BASE + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    except Exception as ex:
        log('shading model set failed: %s' % ex)

    # ---- 参数节点 ----
    rubber = expr(mat, unreal.MaterialExpressionVectorParameter, -1300, -300)
    rubber.set_editor_property('parameter_name', 'RubberColor')
    rubber.set_editor_property('default_value', unreal.LinearColor(0.022, 0.023, 0.024, 1.0))
    dust = expr(mat, unreal.MaterialExpressionVectorParameter, -1300, -100)
    dust.set_editor_property('parameter_name', 'DustColor')
    dust.set_editor_property('default_value', unreal.LinearColor(0.36, 0.27, 0.17, 1.0))
    vc = expr(mat, unreal.MaterialExpressionVertexColor, -1300, 120)

    # ---- BaseColor 基础 = lerp(Rubber, Dust, VertexColor.R) ----
    lerp_bc = expr(mat, unreal.MaterialExpressionLinearInterpolate, -900, -180)
    p1 = connect_src(mat, rubber, ['RGB', 'RGBA', '', 'R'], lerp_bc, 'A', 0)
    p2 = connect_src(mat, dust, ['RGB', 'RGBA', '', 'R'], lerp_bc, 'B', 1)
    p3 = connect_src(mat, vc, ['R', 'RGBA', 'RGB', ''], lerp_bc, 'Alpha', 2)
    log('lerp_bc connects: A=%s B=%s Alpha=%s' % (p1, p2, p3))

    # ---- 湿润 MPC（缺失时只用常量，不影响主材质）----
    wet = None
    if EAL.does_asset_exist(MPC_PATH):
        try:
            mpc = EAL.load_asset(MPC_PATH)
            wet = expr(mat, unreal.MaterialExpressionCollectionParameter, -1300, 420)
            wet.set_editor_property('collection', mpc)
            wet.set_editor_property('parameter_name', 'Wetness')
        except Exception as ex:
            log('wet collection param failed: %s' % ex)
            wet = None
    else:
        log('MPC_FuelWet missing — mudflap material has no wetness blend')

    # ---- BaseColor = lerp_bc * lerp(1.0, 0.55, Wet) ----
    bc_node = lerp_bc
    if wet is not None:
        wmul = expr(mat, unreal.MaterialExpressionLinearInterpolate, -1100, 600)
        wmul.set_editor_property('const_a', 1.0)
        wmul.set_editor_property('const_b', 0.55)
        pw = connect_src(mat, wet, [''], wmul, 'Alpha', 2)
        bmul = expr(mat, unreal.MaterialExpressionMultiply, -700, -120)
        q1 = connect_src(mat, lerp_bc, ['RGB', 'RGBA', '', 'R'], bmul, 'A', 0)
        q2 = connect_src(mat, wmul, [''], bmul, 'B', 1)
        log('basecolor wet multiply: wet=%s lerp=%s mul=%s' % (pw, q1, q2))
        MEL.connect_material_property(bmul, '', unreal.MaterialProperty.MP_BASE_COLOR)
        bc_node = bmul
    else:
        MEL.connect_material_property(lerp_bc, '', unreal.MaterialProperty.MP_BASE_COLOR)

    # ---- 阴影可读性：程序化网格不参与 Lumen 表面缓存，被车身遮住直射阳光时会一片死黑；
    #      给 6% BaseColor 的微弱自发光，让挡泥板在阴影里仍能读出橡胶/积沙的色阶（夜间几乎不可见）----
    emul = expr(mat, unreal.MaterialExpressionMultiply, -500, 720)
    e1 = connect_src(mat, bc_node, ['RGB', 'RGBA', '', 'R'], emul, 'A', 0)
    e2 = connect_src(mat, const(mat, 0.06, -700, 720), [''], emul, 'B', 1)
    MEL.connect_material_property(emul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    log('emissive shadow-lift multiply 0.06: bc=%s k=%s' % (e1, e2))

    # ---- Roughness = lerp(0.88, 0.1232, Wet) 或常量 0.88 ----
    if wet is not None:
        rlerp = expr(mat, unreal.MaterialExpressionLinearInterpolate, -900, 420)
        rlerp.set_editor_property('const_a', 0.88)
        rlerp.set_editor_property('const_b', 0.1232)
        pr = connect_src(mat, wet, [''], rlerp, 'Alpha', 2)
        log('roughness wet lerp: wet=%s' % pr)
        MEL.connect_material_property(rlerp, '', unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        MEL.connect_material_property(const(mat, 0.88, -700, 420), '', unreal.MaterialProperty.MP_ROUGHNESS)

    MEL.connect_material_property(const(mat, 0.25, -700, 520), '', unreal.MaterialProperty.MP_SPECULAR)

    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    log('M_MudflapRubber built (two-sided rubber: VertexColor.R dust lerp, wetness MPC, rough 0.88)')


main()