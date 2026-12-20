# Render beauty shots of the HD vehicles WITH wheels mounted (opened from Vehicles.blend).
# Usage:  & $env:BLENDER --background --python ArtSource\Blender\render_vehicle_previews.py
# Output: ArtSource\Renders\Preview_{DuneReaper,DuneReaper_Rear,RidgeBreaker,SandViper}.png
import bpy
import os
import sys

ROOT = r"D:\sgames\fuel-race"
for p in (os.path.join(ROOT, ".deps"), os.path.join(ROOT, "ArtSource", "Blender")):
    if p not in sys.path:
        sys.path.insert(0, p)

import vehicle_textures as vt   # noqa: E402
from fr_lib import studio_render   # noqa: E402

TEX = os.path.join(ROOT, "RawAssets", "Textures", "Vehicles")
WTEX = os.path.join(ROOT, "RawAssets", "Textures", "Wheels")
REN = os.path.join(ROOT, "ArtSource", "Renders")

CARS = {
    "DuneReaper": dict(wheel="SM_Wheel_Dune", axles=(1.55, -1.50), track=0.92, ground_z=-0.46, focal=58,
                       dist=11.4, dist_r=11.8, target=(0.0, 0.0, 0.16), target_r=(0.0, 0.0, 0.30)),
    "RidgeBreaker": dict(wheel="SM_Wheel_Ridge", axles=(1.62, -1.58), track=0.98, ground_z=-0.50, focal=58,
                         dist=12.4, dist_r=12.8, target=(0.0, 0.0, 0.26), target_r=(0.0, 0.0, 0.34)),
    "SandViper": dict(wheel="SM_Wheel_Viper", axles=(1.35, -1.30), track=0.86, ground_z=-0.44, focal=58,
                      dist=11.0, dist_r=11.4, target=(0.0, 0.0, 0.08), target_r=(0.0, 0.0, 0.22)),
}


def apply_preview(obj, bc, n, orm, e=None):
    prev = [s.material for s in obj.material_slots]
    mat = vt.make_preview_material('PV_' + obj.name, bc, n, orm, e)
    for s in obj.material_slots:
        s.material = mat
    return prev


def restore(obj, prev):
    for s, m in zip(obj.material_slots, prev):
        s.material = m


def main():
    bpy.ops.wm.open_mainfile(filepath=os.path.join(ROOT, "ArtSource", "Blender", "Vehicles.blend"))
    for car_key, c in CARS.items():
        obj = bpy.data.objects.get('SM_' + car_key)
        wobj = bpy.data.objects.get(c["wheel"])
        if obj is None or wobj is None:
            print('[FuelRace] preview skip %s (missing object)' % car_key)
            continue
        wobj.location = (0.0, 0.0, 0.0)
        copies = []
        for ax in c["axles"]:
            for sy in (-1, 1):
                cw = wobj.copy()          # linked duplicate: shares mesh data
                cw.name = "PV_Wheel_%s_%s_%s" % (car_key, ax, sy)
                bpy.context.scene.collection.objects.link(cw)
                cw.location = (ax, sy * c["track"], 0.0)
                cw.rotation_euler = (0.0, 0.0, 0.0)
                copies.append(cw)

        car_bc = os.path.join(TEX, 'T_Car%s_BC_0.png' % car_key)
        car_n = os.path.join(TEX, 'T_Car%s_N.png' % car_key)
        car_orm = os.path.join(TEX, 'T_Car%s_ORM.png' % car_key)
        car_e = os.path.join(TEX, 'T_Car%s_E.png' % car_key)
        wkey = c["wheel"].replace("SM_Wheel_", "")
        w_bc = os.path.join(WTEX, 'T_Wheel%s_BC.png' % wkey)
        w_n = os.path.join(WTEX, 'T_Wheel%s_N.png' % wkey)
        w_orm = os.path.join(WTEX, 'T_Wheel%s_ORM.png' % wkey)

        prev_car = apply_preview(obj, car_bc, car_n, car_orm, car_e)
        prev_w = [apply_preview(cw, w_bc, w_n, w_orm) for cw in copies]

        studio_render(os.path.join(REN, 'Preview_%s.png' % car_key), [obj] + copies,
                      direction=(0.80, 0.55, 0.28), res=(1280, 720), samples=32,
                      ground_z=c["ground_z"], focal=c["focal"], distance=c["dist"], target=c["target"], exposure=-0.45)
        if car_key == 'DuneReaper':
            studio_render(os.path.join(REN, 'Preview_%s_Rear.png' % car_key), [obj] + copies,
                          direction=(-0.82, 0.50, 0.30), res=(1280, 720), samples=32,
                          ground_z=c["ground_z"], focal=c["focal"], distance=c["dist_r"], target=c["target_r"], exposure=-0.45)

        restore(obj, prev_car)
        for cw, pw in zip(copies, prev_w):
            restore(cw, pw)
        for cw in copies:
            bpy.data.objects.remove(cw, do_unlink=True)
        print('[FuelRace] rendered preview %s' % car_key)
    print('[FuelRace] previews done')


if __name__ == '__main__':
    main()