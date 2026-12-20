"""Re-bake the vehicle & wheel PBR atlases at higher resolution WITHOUT touching geometry or FBX files.
Run:  blender.exe --background --python ArtSource/Blender/upgrade_vehicle_textures.py
Env:  FR_UP_TARGETS=cars|wheels|both (default both)

v6 (2026-12-20) texture resolution bump:
  cars   BC  4096^2 x 4 liveries (re-baked identically), N / ORM 4096^2 (was 2048^2), E 2048^2
  wheels BC / N / ORM 2048^2 (was 1024^2)
The UV layout is resolution independent (box-projected UVs are normalized atlas rects), so the existing FBX
UVs stay valid; only the PNGs in RawAssets/Textures/{Vehicles,Wheels} are rewritten.
"""
import os
import sys
import time

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
for p in (HERE, os.path.join(ROOT, '.deps')):
    if p not in sys.path:
        sys.path.insert(0, p)

BLEND = os.path.join(HERE, 'Vehicles.blend')
bpy.ops.wm.open_mainfile(filepath=BLEND)

import build_vehicles as bv      # noqa: E402  (constants only; main() is guarded)
import vehicle_textures as vt    # noqa: E402

CAR_OBJS = {
    'DuneReaper': 'SM_DuneReaper',
    'RidgeBreaker': 'SM_RidgeBreaker',
    'SandViper': 'SM_SandViper',
}
WHEEL_OBJS = {
    'Dune': 'SM_Wheel_Dune',
    'Ridge': 'SM_Wheel_Ridge',
    'Viper': 'SM_Wheel_Viper',
}

targets = os.environ.get('FR_UP_TARGETS', 'both').strip().lower()
t0 = time.time()

if targets in ('wheels', 'both'):
    for wkey, oname in WHEEL_OBJS.items():
        obj = bpy.data.objects.get(oname)
        if obj is None:
            print('[upgrade] MISSING wheel object', oname, flush=True)
            continue
        cfg = dict(bv.WHEEL_CFG[wkey])
        cfg['atlas'] = 2048
        t1 = time.time()
        vt.bake_wheel(obj, wkey, cfg, bv.WHEEL_TEX_DIR, dict(atlas=2048))
        print('[upgrade] wheel %s (2048) baked in %.1fs' % (wkey, time.time() - t1), flush=True)

if targets in ('cars', 'both'):
    for ckey, oname in CAR_OBJS.items():
        obj = bpy.data.objects.get(oname)
        if obj is None:
            print('[upgrade] MISSING car object', oname, flush=True)
            continue
        cfg = dict(bv.CAR_CFG[ckey])
        cfg['atlas'] = 4096
        cfg['shared_size'] = 4096
        cfg['emis_size'] = 2048
        t1 = time.time()
        vt.bake_car(obj, ckey, bv.LIVERIES[ckey], bv.TEX_DIR, cfg)
        print('[upgrade] car %s (BC 4K x4, N/ORM 4K, E 2K) baked in %.1fs' % (ckey, time.time() - t1), flush=True)

print('[upgrade] done in %.1fs' % (time.time() - t0), flush=True)