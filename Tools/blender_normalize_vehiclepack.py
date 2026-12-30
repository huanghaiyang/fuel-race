# -*- coding: utf-8 -*-
"""P86: normalize VehiclePack GLBs for UE vehicle code.
- Rotate so car front points +X, width along Y, up Z (matches UFuelVehicle conventions).
- Body mesh origin = wheel hub plane (axle midpoint X, track centre Y, hub height Z).
- Representative wheel mesh origin = its own hub centre, axle along Y.
Outputs RawAssets/VehiclePack/<slug>/blender/<Short>_body_n.fbx / _wheel_n.fbx and .tmp/p86/pack_specs.json
Run: blender.exe --background --python Tools/blender_normalize_vehiclepack.py
"""
import bpy, json, os, math
from mathutils import Vector, Matrix

ROOT = r"D:\sgames\fuel-race"
PACK = os.path.join(ROOT, "RawAssets", "VehiclePack")
MAP = {
    "dune-buggy": "DuneBuggy",
    "rally-car": "RallyHatch",
    "1990s-off-roader": "TrailBlazer",
    "monster-truck": "MonsterTruck",
    "pickup-truck": "PickupTruck",
}

def wbounds(o):
    pts = [o.matrix_world @ Vector((c[0], c[1], c[2])) for c in o.bound_box]
    lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    return lo, hi

def export_fbx(objects, path):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objects:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={'MESH'},
        apply_scale_options='FBX_SCALE_NONE', axis_forward='-Y', axis_up='Z',
        bake_space_transform=True, mesh_smooth_type='FACE', use_tspace=True, add_leaf_bones=False)

specs = {}
for slug, short in MAP.items():
    glb = os.path.join(PACK, slug, slug + ".glb")
    outdir = os.path.join(PACK, slug, "blender")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=glb)
    bpy.context.view_layer.update()
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    wheels = [o for o in meshes if 'wheel' in o.name.lower() and 'steering' not in o.name.lower()]
    body = [o for o in meshes if o not in wheels]
    # wheel data
    wc = {}
    for o in wheels:
        lo, hi = wbounds(o)
        c = (lo + hi) * 0.5
        wc[o.name.lower()] = {"o": o, "c": c, "lo": lo, "hi": hi, "r": (hi.z - lo.z) * 0.5}
    def find(tag):
        for k, v in wc.items():
            if k.endswith("_" + tag) or ("_" + tag) in k:
                return v
        return None
    fl, fr, rl, rr = find("fl"), find("fr"), find("rl"), find("rr")
    if not all([fl, fr, rl, rr]):
        raise RuntimeError("wheel names missing for " + slug + " " + str(list(wc.keys())))
    front_c = (fl["c"] + fr["c"]) * 0.5
    rear_c = (rl["c"] + rr["c"]) * 0.5
    fwd = Vector((front_c.x - rear_c.x, front_c.y - rear_c.y, 0.0))
    if fwd.length < 1e-4:
        raise RuntimeError("bad wheelbase " + slug)
    fwd.normalize()
    theta = -math.atan2(fwd.y, fwd.x)
    R = Matrix.Rotation(theta, 4, 'Z')
    hub_z = sum(x["c"].z for x in (fl, fr, rl, rr)) / 4.0
    wheel_r = sum(x["r"] for x in (fl, fr, rl, rr)) / 4.0
    origin = Vector(((front_c.x + rear_c.x) * 0.5, (fl["c"].y + fr["c"].y + rl["c"].y + rr["c"].y) * 0.5, hub_z))
    # body transform (rotate around Z then move origin)
    Mbody = R @ Matrix.Translation(-origin)
    for o in body:
        o.data = o.data.copy()
        o.data.transform(Mbody @ o.matrix_world)
        o.matrix_world = Matrix.Identity(4)
    bpy.ops.object.select_all(action='DESELECT')
    for o in body:
        o.select_set(True)
    bpy.context.view_layer.objects.active = body[0]
    if len(body) > 1:
        bpy.ops.object.join()
    body_obj = bpy.context.view_layer.objects.active
    body_obj.name = "SM_Pack_" + short
    # body bounds in new local space
    pts = [Vector((c[0], c[1], c[2])) for c in body_obj.bound_box]
    blo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    bhi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    # front axle x & rear axle x after rotation (relative origin)
    def rx(c):
        v = R @ (c - origin)
        return v.x
    fx = 0.5 * (rx(fl["c"]) + rx(fr["c"]))
    rx_ = 0.5 * (rx(rl["c"]) + rx(rr["c"]))
    # after transform front should be +X
    if fx < rx_:
        raise RuntimeError("front axle ended behind rear for " + slug)
    track_half = 0.25 * sum(abs((R @ (x["c"] - origin)).y) for x in (fl, fr, rl, rr))
    body_fbx = os.path.join(outdir, short + "_body_n.fbx")
    export_fbx([body_obj], body_fbx)
    # representative wheel (front-left) centered at hub
    rep = fl["o"]
    rep.data = rep.data.copy()
    Mwheel = R @ Matrix.Translation(-fl["c"])
    rep.data.transform(Mwheel @ rep.matrix_world)
    rep.matrix_world = Matrix.Identity(4)
    rep.name = "SM_PackWheel_" + short
    wpts = [Vector((c[0], c[1], c[2])) for c in rep.bound_box]
    wlo = Vector((min(p.x for p in wpts), min(p.y for p in wpts), min(p.z for p in wpts)))
    whi = Vector((max(p.x for p in wpts), max(p.y for p in wpts), max(p.z for p in wpts)))
    wheel_fbx = os.path.join(outdir, short + "_wheel_n.fbx")
    export_fbx([rep], wheel_fbx)
    specs[short] = {
        "slug": slug, "short": short,
        "front_axle_m": round(fx, 4), "rear_axle_m": round(rx_, 4),
        "wheelbase_m": round(fx - rx_, 4), "track_half_m": round(track_half, 4),
        "wheel_radius_m": round(wheel_r, 4), "hub_z_m": round(hub_z, 4), "rot_deg": round(math.degrees(theta), 2),
        "body_min_m": [round(v, 4) for v in blo], "body_max_m": [round(v, 4) for v in bhi],
        "wheel_min_m": [round(v, 4) for v in wlo], "wheel_max_m": [round(v, 4) for v in whi],
        "body_fbx": os.path.relpath(body_fbx, ROOT).replace("\\", "/"),
        "wheel_fbx": os.path.relpath(wheel_fbx, ROOT).replace("\\", "/"),
    }
    print("[P86-NORM]", short, specs[short])

os.makedirs(os.path.join(ROOT, ".tmp", "p86"), exist_ok=True)
with open(os.path.join(ROOT, ".tmp", "p86", "pack_specs.json"), "w", encoding="utf-8") as f:
    json.dump(specs, f, indent=1)
print("[P86-NORM] done")
