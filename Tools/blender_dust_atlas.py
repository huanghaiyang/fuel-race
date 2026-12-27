"""P38: 用开源 Blender（Cycles 路径追踪体积渲染）烘焙真实体积感尘团 sprite 图集。

背景：M_SoftPuffBall 一直用 `Tools/build_puff_noise_textures.py` 手写的 2D 噪声贴图拼“烟团”，
      用户评价“效果太差，去开源网站找代码和素材”。现改用开源 Blender 5.2 + Cycles 体积散射
      （Principled Volume + 3D fbm 密度 + 多瓣球团簇 + Sun 光自阴影 + 多次散射）真实渲染 16 个
      不同形态的尘团（512×512 RGBA，透明背景），再由 Tools/pack_dust_atlas.py 合成 4×4 图集
      T_PuffNoiseA.png（R=受光亮度/脊线，A=光学厚度覆盖）。

用法：
  & D:\\blender\\blender.exe -b -P Tools\\blender_dust_atlas.py
输出：
  RawAssets/Textures/Sandstorm/DustAtlasTiles/tile_00.png ... tile_15.png
"""
import math
import os
import random

import bmesh
import bpy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sandstorm', 'DustAtlasTiles')
os.makedirs(OUT, exist_ok=True)

RES = 512
VARIANTS = 16


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'GPU'
    try:
        prefs = bpy.context.preferences.addons['cycles'].preferences
        for dt in ('OPTIX', 'CUDA'):
            try:
                prefs.compute_device_type = dt
                prefs.get_devices()
                for d in prefs.devices:
                    d.use = True
                break
            except Exception:
                continue
    except Exception as ex:
        print('[DUST-ATLAS] GPU setup skipped:', ex)
    scene.cycles.samples = 48
    scene.cycles.use_denoising = True
    scene.cycles.volume_bounces = 6
    scene.cycles.volume_step_rate = 0.6
    scene.cycles.volume_max_steps = 256
    scene.cycles.max_bounces = 8
    scene.render.resolution_x = RES
    scene.render.resolution_y = RES
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGBA'
    scene.render.image_settings.color_depth = '8'
    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.look = 'None'
    return scene


def make_world(scene):
    w = bpy.data.worlds.new('DustWorld')
    w.use_nodes = True
    bg = w.node_tree.nodes['Background']
    bg.inputs[0].default_value = (0.42, 0.46, 0.55, 1.0)
    bg.inputs[1].default_value = 0.16
    scene.world = w


def make_lights():
    # 主光：模拟沙漠正午偏侧上方太阳（顶亮、底暗自阴影）
    key = bpy.data.lights.new('KeySun', 'SUN')
    key.energy = 7.5
    key.angle = math.radians(9.0)
    key.color = (1.0, 0.95, 0.86)
    ko = bpy.data.objects.new('KeySun', key)
    ko.rotation_euler = (math.radians(52.0), 0.0, math.radians(-38.0))
    bpy.context.collection.objects.link(ko)
    # 补光：背面弱天光，让暗部仍透一点暖色
    fill = bpy.data.lights.new('FillSun', 'SUN')
    fill.energy = 0.20
    fill.angle = math.radians(40.0)
    fill.color = (0.95, 0.78, 0.60)
    fo = bpy.data.objects.new('FillSun', fill)
    fo.rotation_euler = (math.radians(120.0), 0.0, math.radians(140.0))
    bpy.context.collection.objects.link(fo)


def make_camera(scene):
    cam = bpy.data.cameras.new('DustCam')
    cam.lens = 50.0
    co = bpy.data.objects.new('DustCam', cam)
    co.location = (0.0, -4.3, 0.05)
    co.rotation_euler = (math.radians(90.0), 0.0, 0.0)
    bpy.context.collection.objects.link(co)
    scene.camera = co


def make_volume_material():
    """体积尘团密度场：
    density = fbm_大瓣(域扭曲) × fbm_细絮 × 椭球包络（Length → MapRange 1→0）
    之前“多球并集”会露出光滑球面缝，读成橡皮泥；改成单一椭球内用噪声雕出花椰菜云瓣和撕裂边缘，
    边界处密度自然归零（无硬壳）。
    """
    mat = bpy.data.materials.new('DustVolume')
    mat.use_nodes = True
    nt = mat.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    pv = nt.nodes.new('ShaderNodeVolumePrincipled')
    pv.inputs['Color'].default_value = (1.0, 0.93, 0.84, 1.0)
    pv.inputs['Anisotropy'].default_value = 0.45
    pv.inputs['Emission Strength'].default_value = 0.0

    tc = nt.nodes.new('ShaderNodeTexCoord')
    mp = nt.nodes.new('ShaderNodeMapping')

    # 包络：物体坐标长度 0.28→0.95 映射 1→0（椭球内密度渐变归零）
    vlen = nt.nodes.new('ShaderNodeVectorMath')
    vlen.operation = 'LENGTH'
    env = nt.nodes.new('ShaderNodeMapRange')
    env.clamp = True
    env.inputs['From Min'].default_value = 0.68
    env.inputs['From Max'].default_value = 1.12
    env.inputs['To Min'].default_value = 1.0
    env.inputs['To Max'].default_value = 0.0

    # 大瓣 fbm（域扭曲 → 卷动絮瓣）
    n1 = nt.nodes.new('ShaderNodeTexNoise')
    n1.noise_dimensions = '3D'
    n1.inputs['Scale'].default_value = 1.10
    n1.inputs['Detail'].default_value = 8.0
    n1.inputs['Roughness'].default_value = 0.62
    n1.inputs['Lacunarity'].default_value = 2.1
    try:
        n1.inputs['Distortion'].default_value = 2.5
    except Exception:
        pass
    r1 = nt.nodes.new('ShaderNodeValToRGB')
    r1.color_ramp.elements[0].position = 0.520
    r1.color_ramp.elements[1].position = 0.600

    # 细絮 fbm（撕裂边缘/毛边）
    n2 = nt.nodes.new('ShaderNodeTexNoise')
    n2.noise_dimensions = '3D'
    n2.inputs['Scale'].default_value = 7.6
    n2.inputs['Detail'].default_value = 6.0
    n2.inputs['Roughness'].default_value = 0.62
    r2 = nt.nodes.new('ShaderNodeValToRGB')
    r2.color_ramp.elements[0].position = 0.30
    r2.color_ramp.elements[1].position = 0.68

    m01 = nt.nodes.new('ShaderNodeMath')
    m01.operation = 'MULTIPLY'
    m12 = nt.nodes.new('ShaderNodeMath')
    m12.operation = 'MULTIPLY'
    m23 = nt.nodes.new('ShaderNodeMath')
    m23.operation = 'MULTIPLY'
    m23.inputs[1].default_value = 6.0

    nt.links.new(tc.outputs['Object'], mp.inputs['Vector'])
    nt.links.new(tc.outputs['Object'], vlen.inputs[0])
    nt.links.new(vlen.outputs['Value'], env.inputs['Value'])
    nt.links.new(mp.outputs['Vector'], n1.inputs['Vector'])
    nt.links.new(n1.outputs['Fac'], r1.inputs['Fac'])
    nt.links.new(mp.outputs['Vector'], n2.inputs['Vector'])
    nt.links.new(n2.outputs['Fac'], r2.inputs['Fac'])
    nt.links.new(r1.outputs['Color'], m01.inputs[0])
    nt.links.new(env.outputs['Result'], m01.inputs[1])
    nt.links.new(m01.outputs[0], m12.inputs[0])
    nt.links.new(r2.outputs['Color'], m12.inputs[1])
    nt.links.new(m12.outputs[0], m23.inputs[0])
    nt.links.new(m23.outputs[0], pv.inputs['Density'])
    nt.links.new(pv.outputs['Volume'], out.inputs['Volume'])
    return mat, mp


def build_cluster(seed):
    """单一椭球体积域（密度由噪声雕刻，不再用多球并集）。"""
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=3, radius=1.0)
    me = bpy.data.meshes.new('PuffCluster')
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new('PuffCluster', me)
    bpy.context.collection.objects.link(ob)
    return ob


def main():
    scene = reset_scene()
    make_world(scene)
    make_lights()
    make_camera(scene)
    mat, mp = make_volume_material()
    for i in range(VARIANTS):
        for ob in [o for o in bpy.data.objects if o.name.startswith('PuffCluster')]:
            bpy.data.objects.remove(ob, do_unlink=True)
        ob = build_cluster(i + 1)
        ob.data.materials.append(mat)
        # 每个变体使用不同的 3D 噪声偏移（密度纹理错位 → 内部褶皱不同）
        mp.inputs['Location'].default_value = (i * 3.71 + 0.37, i * 1.93, i * 2.57 + 0.11)
        # 随机翻转/旋转团簇，形态更多样
        ob.rotation_euler = (0.0, 0.0, (i * 0.83) % math.tau)
        ob.scale = (1.38, 1.0, 0.92)
        scene.render.filepath = os.path.join(OUT, 'tile_%02d.png' % i)
        bpy.ops.render.render(write_still=True)
        print('[DUST-ATLAS] rendered', scene.render.filepath)


if __name__ == '__main__':
    main()