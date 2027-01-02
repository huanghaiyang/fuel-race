# -*- coding: utf-8 -*-
"""P100 item 4: vehicle-vs-vegetation interaction sway on M_SinaiFoliage.

Extends MPC_FuelWind with VehPos / VehVel / VehRadius (appended, existing parameter IDs preserved) and
replaces the WPO Custom node with a combined wind + vehicle-brush shader: plants within VehRadius bend away
from the moving car and fold down, then spring back as the car passes.  Works for all non-collider grass /
shrubs / flowers (no physics collider needed).

Run:
  UnrealEditor-Cmd.exe D:/sgames/fuel-race/FuelRace.uproject -run=pythonscript
      -script=D:/sgames/fuel-race/Tools/add_foliage_interaction.py -unattended -nosplash
"""
import os
import unreal

BASE = '/Game/FuelRace'
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TAG = 'FR_FoliageInteract'
LOG_PATH = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), 'Saved', 'Logs', 'foliage_interaction_script.log')


def log(msg):
    unreal.log('[FR-FOLINTER] ' + str(msg))
    try:
        with open(LOG_PATH, 'a', encoding='utf-8') as f:
            f.write(str(msg) + '\n')
    except Exception:
        pass


WIND_CODE = (
    'float h = max(LP.z, 0.0) * 0.01;\n'
    'float w = saturate(h / 1.6 + h * 0.12);\n'
    'float ws = saturate(Strength);\n'
    'float amp = 8.0 * SwayScale * (0.30 + 0.85 * ws) * w;\n'
    'float2 d = Dir.xy;\n'
    'float dl = length(d);\n'
    'd = dl > 0.01 ? d / dl : float2(0.85, 0.53);\n'
    'float2 p = float2(WP.x, WP.y) * 0.01;\n'
    'float ph = p.x * 0.35 + p.y * 0.42 + TM * (1.15 + 0.95 * ws);\n'
    'float s1 = sin(ph) + 0.42 * sin(ph * 2.13 + 1.3);\n'
    'float s2 = sin(ph * 1.57 + 0.6);\n'
    'float s3 = sin(ph * 2.37 + 2.1);\n'
    'float3 fwd = float3(d.x, d.y, 0.0);\n'
    'float3 side = float3(-d.y, d.x, 0.0);\n'
    'float3 outW = fwd * (s1 * amp) + side * (s2 * amp * 0.32) + float3(0.0, 0.0, 1.0) * (s3 * amp * 0.16);\n'
    '// P100: bend away from the passing vehicle (no collider -> shader-only crush / sway / spring-back)\n'
    'float2 vrel = p - VehPos.xy * 0.01;\n'
    'float vdist = length(vrel);\n'
    'float vr = max(VehRadius * 0.01, 0.5);\n'
    'float infl = saturate(1.0 - vdist / vr);\n'
    'infl = infl * infl * (3.0 - 2.0 * infl);\n'
    'float2 vvel = VehVel.xy;\n'
    'float vspd = length(vvel);\n'
    'float2 vdir = vspd > 1.0 ? vvel / vspd : float2(0.0, 0.0);\n'
    'float2 rdir = vdist > 0.01 ? vrel / vdist : float2(0.0, 0.0);\n'
    'float2 push = rdir * 0.45 + vdir * 0.65;\n'
    'float pl = length(push);\n'
    'push = pl > 0.01 ? push / pl : rdir;\n'
    'float wh = saturate(h / 0.9);\n'
    'float bend = infl * (0.38 + 0.62 * saturate(vspd / 1400.0)) * saturate(SwayScale);\n'
    'outW.xy += push * (bend * 92.0 * wh);\n'
    'outW.z -= bend * 46.0 * wh;\n'
    'return outW;'
)


def main():
    mat = EAL.load_asset(BASE + '/Materials/M_SinaiFoliage')
    mpc = EAL.load_asset(BASE + '/Materials/MPC_FuelWind')
    if not mat or not mpc:
        log('ABORT: M_SinaiFoliage or MPC_FuelWind missing')
        return
    # 1) append MPC params without touching existing IDs
    sps = list(mpc.get_editor_property('scalar_parameters'))
    vps = list(mpc.get_editor_property('vector_parameters'))
    have_s = [str(x.get_editor_property('parameter_name')) for x in sps]
    have_v = [str(x.get_editor_property('parameter_name')) for x in vps]
    changed = False
    for nm, dv in [('VehRadius', 260.0)]:
        if nm not in have_s:
            sp = unreal.CollectionScalarParameter()
            sp.set_editor_property('parameter_name', nm)
            sp.set_editor_property('default_value', dv)
            sps.append(sp); have_s.append(nm); changed = True
    for nm in ('VehPos', 'VehVel'):
        if nm not in have_v:
            vp = unreal.CollectionVectorParameter()
            vp.set_editor_property('parameter_name', nm)
            vp.set_editor_property('default_value', unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
            vps.append(vp); have_v.append(nm); changed = True
    if changed:
        mpc.set_editor_property('scalar_parameters', sps)
        mpc.set_editor_property('vector_parameters', vps)
        EAL.save_loaded_asset(mpc)
        log('MPC_FuelWind params appended: %s' % (have_s + have_v))
    else:
        log('MPC_FuelWind params already present')

    # 2) wire combined WPO custom
    def mk(cls, x, y, desc=TAG):
        e = MEL.create_material_expression(mat, cls, x, y)
        e.set_editor_property('desc', desc)
        return e

    def coll(name, x, y):
        e = mk(unreal.MaterialExpressionCollectionParameter, x, y)
        e.set_editor_property('collection', mpc)
        e.set_editor_property('parameter_name', name)
        return e

    wp = mk(unreal.MaterialExpressionWorldPosition, -1500, -200)
    lp = mk(unreal.MaterialExpressionLocalPosition, -1500, -20)
    tm = mk(unreal.MaterialExpressionTime, -1500, 160)
    phase = coll('WindPhase', -1500, 300)
    strength = coll('WindStrength', -1500, 420)
    wdir = coll('WindDir', -1500, 540)
    sway = mk(unreal.MaterialExpressionScalarParameter, -1500, 700)
    sway.set_editor_property('parameter_name', 'SwayScale')
    sway.set_editor_property('default_value', 1.0)
    vpos = coll('VehPos', -1500, 820)
    vvel = coll('VehVel', -1500, 940)
    vrad = coll('VehRadius', -1500, 1060)

    custom = mk(unreal.MaterialExpressionCustom, -1050, 80)
    custom.set_editor_property('code', WIND_CODE)
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = ['WP', 'LP', 'TM', 'Phase', 'Strength', 'Dir', 'SwayScale', 'VehPos', 'VehVel', 'VehRadius']
    ci_list = []
    for nm in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', nm)
        ci_list.append(ci)
    custom.set_editor_property('inputs', ci_list)
    conns = [('WP', wp), ('LP', lp), ('TM', tm), ('Phase', phase), ('Strength', strength), ('Dir', wdir),
             ('SwayScale', sway), ('VehPos', vpos), ('VehVel', vvel), ('VehRadius', vrad)]
    for nm, node in conns:
        ok = MEL.connect_material_expressions(node, '', custom, nm)
        log('connect %s -> %s : %s' % (node.get_class().get_name(), nm, ok))
    okp = MEL.connect_material_property(custom, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    log('connect WPO property: %s' % okp)
    try:
        MEL.recompile_material(mat)
    except Exception as ex:
        log('recompile deferred: %s' % ex)
    EAL.save_loaded_asset(mat)
    chk = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    log('verify WPO input = %s' % (chk.get_name() if chk else 'None'))


main()
