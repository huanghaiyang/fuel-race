"""FUEL: AFTERBURN — P84-12 high-detail indoor garage/workshop (Blender headless -> SM_Garage_Workshop.fbx).

Usage:  D:\\blender\\blender.exe -b -P Tools/blender_garage.py
Output: RawAssets/Meshes/SM_Garage_Workshop.fbx  (Blender metres, Z-up; UE imports at 100 cm/m)

Layout (Blender space, X = car forward, +Y = UE -Y):
  room: X -6.5 .. +7.5  Y -5.5 .. +5.5  Z 0 .. 6.0
  car slot: origin, roll-up garage door on back wall X=-6.5, sign above door,
  workbench + pegboard back-right, tire rack back-left, engine on stand, engine hoist,
  lift posts? (no - free bay), compressor, tool chests, drums, gas bottles, wall wheels, ceiling trusses/ducts/high-bay lamps.
Materials are named exactly like UE MI_Prop_<Name> slots (see Tools/import_garage.py for the custom Garage* MIs).
"""
import bpy
import bmesh
import os
import math
from mathutils import Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_FBX = os.path.join(ROOT, 'RawAssets', 'Meshes', 'SM_Garage_Workshop.fbx')
os.makedirs(os.path.dirname(OUT_FBX), exist_ok=True)

PARTS = []
MATS = {}
TILE = {
    'GarageFloor': 2.4, 'GarageWall': 1.8, 'GaragePaint': 2.2, 'GarageDoor': 1.6,
    'GarageLamp': 0.5, 'GarageWindow': 1.5, 'GarageGlow': 0.5,
    'Concrete': 1.6, 'PaintBlack': 1.2, 'PaintOrange': 1.0, 'PaintWhite': 1.2,
    'PaintRed': 1.0, 'ReflectiveYellow': 1.0, 'PlasticYellow': 0.6, 'PlasticBlue': 0.6,
    'PlasticRed': 0.6, 'PlasticGreen': 0.6, 'PlasticOrange': 0.6, 'PlasticBlack': 0.5,
    'SteelBlue': 1.2, 'SteelYellow': 1.0, 'SteelGalv': 1.0, 'SteelSilver': 0.8,
    'SteelRust': 1.0, 'Brass': 0.5, 'RubberBlack': 0.6, 'RubberTire': 0.5,
    'FabricBlack': 0.7, 'FabricOrange': 0.7, 'Cardboard': 0.8, 'PlasticRedLight': 0.4,
}


def get_mat(name):
    m = MATS.get(name)
    if m is None:
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        MATS[name] = m
    return m


def box_uv(me, tile):
    if not me.uv_layers:
        me.uv_layers.new(name='UVMap')
    uvl = me.uv_layers.active.data
    for poly in me.polygons:
        n = poly.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for li in poly.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            if az >= ax and az >= ay:
                u, v = co.x, co.y
            elif ax >= ay:
                u, v = co.y, co.z
            else:
                u, v = co.x, co.z
            uvl[li].uv = (u / tile, v / tile)


def _finish(obj, mat, tile=None, bev=0.0, smooth=False):
    obj.data.materials.append(get_mat(mat))
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    if bev > 0.0:
        mod = obj.modifiers.new('bev', 'BEVEL')
        mod.width = bev
        mod.segments = 2
        mod.limit_method = 'ANGLE'
        mod.angle_limit = math.radians(35)
        bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if smooth:
        for p in obj.data.polygons:
            p.use_smooth = True
    box_uv(obj.data, tile if tile else TILE.get(mat, 1.0))
    obj.select_set(False)
    PARTS.append(obj)
    return obj


def cube(name, size, loc, mat, rot=(0, 0, 0), tile=None, bev=0.0):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = size
    return _finish(o, mat, tile, bev)


def cyl(name, r, h, loc, mat, rot=(0, 0, 0), verts=20, tile=None, bev=0.0, smooth=True, r2=None):
    if r2 is None:
        bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=h, location=loc, rotation=rot)
    else:
        bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r, radius2=r2, depth=h, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    return _finish(o, mat, tile, bev, smooth)


def torus(name, R, r, loc, mat, rot=(0, 0, 0), scale=(1, 1, 1), maj=28, mino=10, tile=None):
    bpy.ops.mesh.primitive_torus_add(major_radius=R, minor_radius=r, major_segments=maj, minor_segments=mino, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    return _finish(o, mat, tile, 0.0, True)


def sphere(name, r, loc, mat, scale=(1, 1, 1), seg=16, rings=10):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=seg, ring_count=rings, radius=r, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    return _finish(o, mat, None, 0.0, True)


def beam(name, p1, p2, wid, thick, mat, tile=None, bev=0.0, round_=False, verts=12):
    a, b = Vector(p1), Vector(p2)
    v = b - a
    L = v.length
    if L < 1e-5:
        return None
    mid = (a + b) * 0.5
    rot = v.to_track_quat('Z', 'Y').to_euler()
    if round_:
        return cyl(name, wid, L, mid, mat, rot=rot, verts=verts, tile=tile, smooth=True)
    return cube(name, (wid, thick, L), mid, mat, rot=rot, tile=tile, bev=bev)


def text(name, body, size, loc, rot, mat, extrude=0.03, bev=0.003, tile=None):
    cur = bpy.data.curves.new(name, 'FONT')
    cur.body = body
    cur.size = size
    cur.extrude = extrude
    cur.bevel_depth = bev
    cur.bevel_resolution = 2
    cur.align_x = 'CENTER'
    cur.align_y = 'CENTER'
    obj = bpy.data.objects.new(name, cur)
    bpy.context.collection.objects.link(obj)
    obj.location = loc
    obj.rotation_euler = rot
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target='MESH')
    return _finish(obj, mat, tile)


# =============================================================================================
# ROOM SHELL
# =============================================================================================
def build_shell():
    X0, X1 = -6.5, 7.5
    Y0, Y1 = -5.5, 5.5
    H = 5.8
    # floor slab
    cube('Floor', (X1 - X0 + 0.6, Y1 - Y0 + 0.6, 0.25), ((X0 + X1) * 0.5, 0, -0.125), 'GarageFloor', tile=2.4)
    # ceiling deck
    cube('Ceiling', (X1 - X0 + 0.6, Y1 - Y0 + 0.6, 0.18), ((X0 + X1) * 0.5, 0, H + 0.30), 'GaragePaint', tile=2.2)
    # back wall (X=-6.5): piers + header around roll-up door (opening Y -2.2..2.2, Z 0..3.9)
    dx = 0.30
    xw = X0 - dx * 0.5
    # left pier (Y 2.2..5.5) / right pier (Y -5.5..-2.2)
    cube('BackPierL', (dx, 3.3, H), (xw, 3.85, H * 0.5), 'GaragePaint')
    cube('BackPierR', (dx, 3.3, H), (xw, -3.85, H * 0.5), 'GaragePaint')
    cube('BackHeader', (dx, 4.4, H - 3.9), (xw, 0.0, (H + 3.9) * 0.5), 'GaragePaint')
    # front wall (X=+7.5) with one man-door opening (Y 1.3..2.3, Z 0..2.15)
    xf = X1 + dx * 0.5
    cube('FrontPierA', (dx, 7.5, H), (xf, -1.75 + 0.0, H * 0.5), 'GaragePaint')  # Y -5.5..2.0? adjust below
    # rebuild front wall cleanly: remove previous and use segments
    obj = PARTS.pop(); bpy.data.objects.remove(obj, do_unlink=True)
    cube('FrontSegA', (dx, 6.8, H), (xf, -2.1, H * 0.5), 'GaragePaint')       # Y -5.5..1.3
    cube('FrontSegB', (dx, 3.2, H), (xf, 3.9, H * 0.5), 'GaragePaint')        # Y 2.3..5.5
    cube('FrontSegC', (dx, 1.0, H - 2.15), (xf, 1.8, (H + 2.15) * 0.5), 'GaragePaint')  # over door
    # side walls
    cube('WallLeftY', (X1 - X0 + 0.6, dx, H), ((X0 + X1) * 0.5, Y1 + dx * 0.5, H * 0.5), 'GaragePaint')
    cube('WallRightY', (X1 - X0 + 0.6, dx, H), ((X0 + X1) * 0.5, Y0 - dx * 0.5, H * 0.5), 'GaragePaint')

    # concrete dado 0..1.35 + steel cap trim + orange safety band 1.35..1.47 along all interior faces
    dz = 1.35
    t = 0.035
    # back piers + door jambs
    cube('DadoBackL', (t, 3.3, dz), (X0 + t * 0.5, 3.85, dz * 0.5), 'GarageWall', tile=1.7)
    cube('DadoBackR', (t, 3.3, dz), (X0 + t * 0.5, -3.85, dz * 0.5), 'GarageWall', tile=1.7)
    cube('BandBackL', (t, 3.3, 0.11), (X0 + t * 0.6, 3.85, dz + 0.055), 'PaintOrange')
    cube('BandBackR', (t, 3.3, 0.11), (X0 + t * 0.6, -3.85, dz + 0.055), 'PaintOrange')
    cube('TrimBackL', (0.05, 3.3, 0.035), (X0 + 0.03, 3.85, dz + 0.13), 'SteelGalv')
    cube('TrimBackR', (0.05, 3.3, 0.035), (X0 + 0.03, -3.85, dz + 0.13), 'SteelGalv')
    # left wall (Y=+5.5)
    cube('DadoLeft', (X1 - X0, t, dz), ((X0 + X1) * 0.5, Y1 - t * 0.5, dz * 0.5), 'GarageWall', tile=1.7)
    cube('BandLeft', (X1 - X0, t, 0.11), ((X0 + X1) * 0.5, Y1 - t * 0.6, dz + 0.055), 'PaintOrange')
    cube('TrimLeft', (X1 - X0, 0.05, 0.035), ((X0 + X1) * 0.5, Y1 - 0.03, dz + 0.13), 'SteelGalv')
    # right wall (Y=-5.5) with segment around front man door none
    cube('DadoRight', (X1 - X0, t, dz), ((X0 + X1) * 0.5, Y0 + t * 0.5, dz * 0.5), 'GarageWall', tile=1.7)
    cube('BandRight', (X1 - X0, t, 0.11), ((X0 + X1) * 0.5, Y0 + t * 0.6, dz + 0.055), 'PaintOrange')
    cube('TrimRight', (X1 - X0, 0.05, 0.035), ((X0 + X1) * 0.5, Y0 + 0.03, dz + 0.13), 'SteelGalv')
    # front wall dado (skip door Y 1.3..2.3)
    cube('DadoFrontA', (t, 6.8, dz), (X1 - t * 0.5, -2.1, dz * 0.5), 'GarageWall', tile=1.7)
    cube('DadoFrontB', (t, 3.2, dz), (X1 - t * 0.5, 3.9, dz * 0.5), 'GarageWall', tile=1.7)

    # baseboards rubber skirting (dark) along walls
    sk = 0.09
    cube('SkirtBackL', (0.03, 3.3, sk), (X0 + t + 0.015, 3.85, sk * 0.5), 'RubberBlack')
    cube('SkirtBackR', (0.03, 3.3, sk), (X0 + t + 0.015, -3.85, sk * 0.5), 'RubberBlack')
    cube('SkirtLeft', (X1 - X0, 0.03, sk), ((X0 + X1) * 0.5, Y1 - t - 0.015, sk * 0.5), 'RubberBlack')
    cube('SkirtRight', (X1 - X0, 0.03, sk), ((X0 + X1) * 0.5, Y0 + t + 0.015, sk * 0.5), 'RubberBlack')

    # structural corner columns (steel I-beam look) in all 4 corners + mid back wall piers
    for (cx, cy) in [(X0 + 0.20, Y0 + 0.20), (X0 + 0.20, Y1 - 0.20), (X1 - 0.20, Y0 + 0.20), (X1 - 0.20, Y1 - 0.20)]:
        cube('ColFlangeA', (0.30, 0.05, H), (cx, cy + 0.12, H * 0.5), 'SteelBlue', bev=0.008)
        cube('ColFlangeB', (0.30, 0.05, H), (cx, cy - 0.12, H * 0.5), 'SteelBlue', bev=0.008)
        cube('ColWeb', (0.06, 0.24, H), (cx, cy, H * 0.5), 'SteelBlue')
        cube('ColBase', (0.42, 0.42, 0.12), (cx, cy, 0.06), 'SteelGalv', bev=0.01)
        cube('ColBaseStrip', (0.44, 0.44, 0.025), (cx, cy, 0.135), 'ReflectiveYellow')
        # column guard (yellow/black) bottom 1.0m
        cube('ColGuard', (0.34, 0.32, 0.72), (cx, cy, 0.55), 'ReflectiveYellow', bev=0.02)
        for gi in range(3):
            cube('ColGuardStripe', (0.35, 0.33, 0.10), (cx, cy, 0.30 + gi * 0.25), 'PaintBlack')


# =============================================================================================
# ROLL-UP GARAGE DOOR + SIGN
# =============================================================================================
def build_door_and_sign():
    XW = -6.5
    # opening Y -2.2..2.2, height 3.9
    y0, y1, h = -2.2, 2.2, 3.90
    # frame jambs / header (steel blue, bolted)
    cube('DoorJambL', (0.36, 0.24, h + 0.22), (XW + 0.20, y0 - 0.12, (h + 0.22) * 0.5), 'SteelBlue', bev=0.012)
    cube('DoorJambR', (0.36, 0.24, h + 0.22), (XW + 0.20, y1 + 0.12, (h + 0.22) * 0.5), 'SteelBlue', bev=0.012)
    cube('DoorHeader', (0.42, (y1 - y0) + 0.5, 0.30), (XW + 0.22, 0.0, h + 0.15), 'SteelBlue', bev=0.012)
    # door curtain: horizontal slats with dark gaps and hinge knuckles
    n_slat = 18
    sh = (h - 0.10) / n_slat
    for i in range(n_slat):
        zc = 0.08 + sh * (i + 0.5)
        cube('DoorSlat', (0.055, y1 - y0 - 0.04, sh - 0.016), (XW + 0.12, 0.0, zc), 'GarageDoor', bev=0.008)
        cube('DoorGap', (0.045, y1 - y0 - 0.04, 0.016), (XW + 0.125, 0.0, 0.08 + sh * (i + 1)), 'PaintBlack')
        for yy in (y0 - 0.02, y1 + 0.02):
            cube('DoorHinge', (0.09, 0.06, 0.055), (XW + 0.16, yy, 0.08 + sh * (i + 1)), 'SteelGalv', bev=0.004)
    # bottom rubber seal + aluminum bottom bar
    cube('DoorBottomBar', (0.12, y1 - y0, 0.07), (XW + 0.12, 0.0, 0.075), 'SteelGalv', bev=0.01)
    cube('DoorBottomSeal', (0.10, y1 - y0 - 0.02, 0.045), (XW + 0.12, 0.0, 0.03), 'RubberBlack')
    # vertical tracks/guides
    for yy in (y0 - 0.03, y1 + 0.03):
        cube('DoorTrack', (0.11, 0.045, h + 0.05), (XW + 0.28, yy, (h + 0.05) * 0.5), 'SteelGalv', bev=0.006)
        cube('DoorTrackBracket', (0.22, 0.06, 0.10), (XW + 0.27, yy, 0.45), 'SteelBlue')
        cube('DoorTrackBracket', (0.22, 0.06, 0.10), (XW + 0.27, yy, 2.6), 'SteelBlue')
    # door handles + red reflectors + windows row on door (3 small vision panels on top third? skip panes to stay industrial)
    for yy in (-0.55, 0.55):
        cube('DoorHandle', (0.09, 0.36, 0.055), (XW + 0.20, yy, 0.42), 'SteelSilver', bev=0.01)
        cube('DoorHandleGrip', (0.07, 0.06, 0.045), (XW + 0.26, yy, 0.42), 'PaintBlack', bev=0.006)
    for yy in (y0 + 0.28, y1 - 0.28):
        cube('DoorReflector', (0.05, 0.16, 0.09), (XW + 0.155, yy, 0.75), 'PlasticRedLight', bev=0.01)
    # hazard chevrons at bottom corners of the curtain
    for side in (-1, 1):
        for k in range(4):
            yc = (y0 + 0.52 + k * 0.22) if side < 0 else (y1 - 0.52 - k * 0.22)
            cube('DoorHazard', (0.065, 0.115, 0.20), (XW + 0.145, yc, 0.24), 'ReflectiveYellow', rot=(0.0, math.radians(32), 0), bev=0.004)
    # header sign: black backing board + orange pinstripes + 3D letters
    cube('SignBoard', (0.10, 6.6, 1.05), (XW + 0.10, 0.2, 4.92), 'PaintBlack', bev=0.02)
    cube('SignStripeTop', (0.035, 6.2, 0.035), (XW + 0.165, 0.2, 5.36), 'GarageGlow')
    cube('SignStripeBot', (0.035, 6.2, 0.025), (XW + 0.165, 0.2, 4.49), 'GarageGlow')
    text('SignText', 'FUEL: AFTERBURN', 0.60, (XW + 0.19, 0.2, 5.02), (math.pi / 2, 0, math.pi / 2), 'PaintWhite', extrude=0.05, bev=0.006)
    text('SignSub', 'SERVICE  BAY  01', 0.185, (XW + 0.19, 0.2, 4.60), (math.pi / 2, 0, math.pi / 2), 'PaintOrange', extrude=0.025, bev=0.002)
    # two sign gooseneck arm lamps above sign
    for yy in (-2.2, 2.6):
        beam('SignArm', (XW + 0.05, yy, 5.55), (XW + 0.62, yy, 5.55), 0.035, 0.035, 'SteelGalv', round_=True)
        cyl('SignShade', 0.075, 0.18, (XW + 0.62, yy, 5.46), 'SteelBlue', r2=0.045, verts=16)
        cyl('SignBulb', 0.055, 0.04, (XW + 0.62, yy, 5.36), 'GarageLamp', verts=12)


# =============================================================================================
# FLOOR MARKINGS / DRAIN / MATS
# =============================================================================================
def build_floor_details():
    z = 0.004
    # yellow bay outline around the car
    bx0, bx1, by0, by1 = -3.25, 3.35, -2.05, 2.05
    bw = 0.11
    cube('BayLineF', (bx1 - bx0, bw, 0.006), ((bx0 + bx1) * 0.5, by0, z), 'ReflectiveYellow')
    cube('BayLineB', (bx1 - bx0, bw, 0.006), ((bx0 + bx1) * 0.5, by1, z), 'ReflectiveYellow')
    cube('BayLineL', (bw, by1 - by0, 0.006), (bx0, 0.0, z), 'ReflectiveYellow')
    cube('BayLineR', (bw, by1 - by0, 0.006), (bx1, 0.0, z), 'ReflectiveYellow')
    # corner hazard blocks
    for sx in (-1, 1):
        for sy in (-1, 1):
            cx = bx0 if sx < 0 else bx1
            cy = by0 if sy < 0 else by1
            for k in range(3):
                cube('BayCorner', (0.26, 0.26, 0.0055), (cx + sx * 0.0, cy + sy * 0.0, z + 0.0005), 'PaintBlack', rot=(0, 0, math.radians(45)), tile=None)
    # orange accent pinstripes outside bay
    for sy in (-2.24, 2.24):
        cube('BayPin', (6.6, 0.035, 0.005), (0.05, sy, z), 'PaintOrange')
    # center alignment stripe (dashed white) leading from door to bay
    for k in range(6):
        xx = -4.9 + k * 0.42
        cube('LeadDash', (0.26, 0.06, 0.005), (xx, 0.0, z), 'PaintWhite')
    # trench drain along right side of the bay
    dy = -2.6
    cube('DrainTrough', (6.8, 0.24, 0.012), (0.2, dy, 0.003), 'PaintBlack')
    for k in range(31):
        cube('DrainBar', (0.055, 0.22, 0.018), (-3.1 + k * 0.22, dy, 0.009), 'SteelGalv', bev=0.003)
    for e in (-3.45, 3.85):
        cube('DrainEnd', (0.05, 0.28, 0.02), (e, dy, 0.008), 'SteelBlue')
    # floor expansion joints
    for xx in (-4.0, -2.5, 2.4, 4.4):
        cube('FloorJoint', (0.018, 10.6, 0.003), (xx, 0.0, 0.002), 'PaintBlack')
    for yy in (-3.6, 3.6):
        cube('FloorJoint', (13.6, 0.018, 0.003), (0.5, yy, 0.002), 'PaintBlack')
    # hazard striped threshold plate in front of the door
    tx = -4.45
    cube('ThresholdPlate', (0.62, 4.36, 0.015), (tx, 0.0, 0.008), 'SteelGalv', bev=0.004)
    for k in range(12):
        yc = -2.0 + k * 0.36
        cube('ThresholdStripe', (0.40, 0.095, 0.006), (tx, yc, 0.018), 'ReflectiveYellow', rot=(0, 0, math.radians(38)))
    # BAY 01 floor text
    text('BayText', 'BAY  01', 0.52, (2.75, -3.15, 0.012), (0, 0, math.radians(180)), 'PaintWhite', extrude=0.006, bev=0.001, tile=2.0)
    text('BayArrow', '>>>', 0.34, (-4.55, 3.3, 0.012), (0, 0, math.radians(180)), 'PaintOrange', extrude=0.006, bev=0.001, tile=2.0)
    # rubber anti-fatigue mats
    for (mx, my, mw, md) in [(0.0, 2.95, 2.6, 1.0), (-5.1, -3.95, 1.0, 2.2)]:
        cube('Mat', (mw, md, 0.03), (mx, my, 0.015), 'RubberBlack', bev=0.012)
        cube('MatEdge', (mw + 0.04, md + 0.04, 0.012), (mx, my, 0.006), 'ReflectiveYellow')
    # shadow-gap edge strip near walls
    cube('FloorEdgeBack', (0.08, 11.0, 0.01), (-6.19, 0.0, 0.005), 'SteelGalv')
    cube('FloorEdgeLeft', (14.0, 0.08, 0.01), (0.5, 5.19, 0.005), 'SteelGalv')
    cube('FloorEdgeRight', (14.0, 0.08, 0.01), (0.5, -5.19, 0.005), 'SteelGalv')


# =============================================================================================
# CEILING TRUSSES / DUCTS / HIGH-BAY LAMPS
# =============================================================================================
def build_ceiling():
    HCE = 5.85
    # roof trusses (Z 5.05..5.85) across Y
    for tx in (-4.9, -2.05, 0.8, 3.65, 6.35):
        cube('TrussBot', (0.12, 11.0, 0.12), (tx, 0.0, 5.12), 'SteelBlue', bev=0.008)
        cube('TrussTop', (0.12, 11.0, 0.12), (tx, 0.0, 5.82), 'SteelBlue', bev=0.008)
        n = 10
        for i in range(n + 1):
            yy = -5.0 + i * 1.0
            cube('TrussPost', (0.055, 0.055, 0.62), (tx, yy, 5.47), 'SteelBlue')
            if i < n:
                y2 = yy + 1.0
                if i % 2 == 0:
                    beam('TrussDiag', (tx, yy, 5.17), (tx, y2, 5.78), 0.045, 0.045, 'SteelBlue')
                else:
                    beam('TrussDiag', (tx, yy, 5.78), (tx, y2, 5.17), 0.045, 0.045, 'SteelBlue')
        # gusset plates at ends
        for yy in (-5.3, 5.3):
            cube('TrussGusset', (0.24, 0.22, 0.34), (tx, yy, 5.47), 'SteelGalv', bev=0.008)
    # longitudinal purlins
    for yy in (-4.2, -2.1, 0.0, 2.1, 4.2):
        cube('Purlin', (14.0, 0.09, 0.11), (0.5, yy, 5.94), 'SteelGalv', bev=0.006)
    # spiral HVAC ducts along X at Y=+3.9 (left high) and Y=-3.9
    for yy, zc in [(3.95, 4.95), (-3.95, 4.95)]:
        cyl('DuctMain', 0.30, 10.8, (0.4, yy, zc), 'SteelGalv', rot=(0, math.pi / 2, 0), verts=22, tile=1.2)
        for k in range(9):
            xx = -4.6 + k * 1.25
            torus('DuctSeam', 0.305, 0.018, (xx, yy, zc), 'SteelGalv', rot=(0, math.pi / 2, 0), maj=24, mino=6)
            beam('DuctStrap', (xx, yy - 0.33, zc), (xx, yy - 0.33, 5.95), 0.03, 0.03, 'SteelGalv')
            beam('DuctStrap', (xx, yy + 0.33, zc), (xx, yy + 0.33, 5.95), 0.03, 0.03, 'SteelGalv')
        for k in range(4):
            xx = -3.8 + k * 2.6
            cube('DuctVent', (0.62, 0.30, 0.045), (xx, yy, zc - 0.31), 'PaintBlack', bev=0.008)
            for v in range(4):
                cube('DuctVentFin', (0.62, 0.025, 0.015), (xx, yy - 0.10 + v * 0.065, zc - 0.34), 'SteelGalv')
    # elbow drops / ceiling diffusers
    for (xx, yy) in [(-4.0, -3.95), (3.8, 3.95)]:
        cyl('DuctDrop', 0.19, 0.55, (xx, yy, 4.50), 'SteelGalv', verts=18)
        cyl('DuctElbow', 0.22, 0.25, (xx, yy, 4.28), 'SteelGalv', verts=18)
        cyl('DuctDiffuser', 0.34, 0.08, (xx, yy, 4.12), 'PaintWhite', verts=20)
        cyl('DuctDiffuserCtr', 0.30, 0.035, (xx, yy, 4.07), 'PaintBlack', verts=20)

    # high-bay pendant lamps: housing cone + emissive disc + suspension rod + rim guard
    LAMPS = [(-4.2, -2.3), (-4.2, 2.3), (0.0, -2.3), (0.0, 2.3), (4.2, -2.3), (4.2, 2.3)]
    for (lx, ly) in LAMPS:
        beam('LampRod', (lx, ly, 5.02), (lx, ly, 5.95), 0.026, 0.026, 'SteelGalv', round_=True)
        cyl('LampCanopy', 0.09, 0.07, (lx, ly, 5.86), 'PaintBlack', verts=16)
        cyl('LampShade', 0.17, 0.34, (lx, ly, 4.90), 'SteelBlue', verts=28, r2=0.47, smooth=True)
        cyl('LampRim', 0.485, 0.035, (lx, ly, 4.725), 'SteelGalv', verts=28)
        cyl('LampLens', 0.44, 0.03, (lx, ly, 4.715), 'GarageLamp', verts=28)
        cyl('LampNeck', 0.12, 0.12, (lx, ly, 4.62), 'SteelBlue', verts=18)
        # safety chain loops (two small torus links at side)
        torus('LampChain', 0.055, 0.012, (lx + 0.045, ly, 5.55), 'SteelGalv', rot=(0, 0.25, 0), maj=16, mino=6)
        torus('LampChain', 0.055, 0.012, (lx - 0.045, ly, 5.62), 'SteelGalv', rot=(0, -0.25, 0.2), maj=16, mino=6)

    # hanging chain hoist trolley near the door (decor)
    beam('HoistBeam', (-3.5, 2.8, 4.95), (0.5, 2.8, 4.95), 0.10, 0.12, 'SteelYellow', bev=0.006)
    for xx in (-3.3, -1.5, 0.3):
        beam('HoistBeamHanger', (xx, 2.8, 4.95), (xx, 2.8, 5.12), 0.04, 0.04, 'SteelGalv')
    cube('HoistTrolley', (0.32, 0.22, 0.22), (-0.9, 2.8, 4.80), 'PaintOrange', bev=0.015)
    for k in range(6):
        cyl('HoistChain', 0.018, 0.11, (-0.9, 2.8, 4.62 - k * 0.10), 'SteelGalv', verts=8, rot=(0, math.pi / 2, 0) if k % 2 == 0 else (math.pi / 2, 0, 0))
    cube('HoistHook', (0.05, 0.05, 0.16), (-0.9, 2.8, 4.02), 'SteelSilver', bev=0.01)
    torus('HoistHookRing', 0.075, 0.022, (-0.9, 2.8, 3.90), 'SteelSilver', rot=(math.pi / 2, 0, 0), maj=18, mino=7)


# =============================================================================================
# WINDOWS (dusk glow) — left wall (Y=+5.5) and right wall (Y=-5.5) and front wall (X=+7.5)
# =============================================================================================
def build_window(cx, cy, cz, w, h, facing):
    """facing: '+X' back-wall-like, or wall normal axis. Only side walls used here (normal -Y for left wall, +Y for right)."""
    if facing == 'left':   # on Y=+5.44 plane, normal -Y
        cube('WinFrame', (w + 0.16, 0.07, h + 0.16), (cx, 5.46, cz), 'PaintBlack', bev=0.01)
        cube('WinPane', (w, 0.025, h), (cx, 5.415, cz), 'GarageWindow')
        # mullions
        cube('WinMullionV1', (0.05, 0.06, h), (cx - w / 6, 5.40, cz), 'SteelBlue')
        cube('WinMullionV2', (0.05, 0.06, h), (cx + w / 6, 5.40, cz), 'SteelBlue')
        cube('WinMullionH', (w, 0.06, 0.05), (cx, 5.40, cz + 0.02), 'SteelBlue')
        cube('WinSill', (w + 0.22, 0.16, 0.06), (cx, 5.38, cz - h / 2 - 0.06), 'SteelGalv', bev=0.008)
    else:                  # right wall Y=-5.44 normal +Y
        cube('WinFrame', (w + 0.16, 0.07, h + 0.16), (cx, -5.46, cz), 'PaintBlack', bev=0.01)
        cube('WinPane', (w, 0.025, h), (cx, -5.415, cz), 'GarageWindow')
        cube('WinMullionV1', (0.05, 0.06, h), (cx - w / 6, -5.40, cz), 'SteelBlue')
        cube('WinMullionV2', (0.05, 0.06, h), (cx + w / 6, -5.40, cz), 'SteelBlue')
        cube('WinMullionH', (w, 0.06, 0.05), (cx, -5.40, cz + 0.02), 'SteelBlue')
        cube('WinSill', (w + 0.22, 0.16, 0.06), (cx, -5.38, cz - h / 2 - 0.06), 'SteelGalv', bev=0.008)


def build_windows():
    for cx in (-3.9, -1.3, 1.3, 3.9):
        build_window(cx, 5.45, 4.25, 1.9, 1.45, 'left')
    for cx in (-4.2, -1.6, 1.0, 3.6, 5.6):
        build_window(cx, -5.45, 4.25, 1.9, 1.45, 'right')


# =============================================================================================
# WORKBENCH + PEGBOARD + TOOLS (back-right, Y -5.05..-2.85)
# =============================================================================================
def build_workbench():
    bx, by = -5.78, -3.95
    # bench top
    cube('BenchTop', (0.82, 2.35, 0.07), (bx, by, 0.94), 'SteelGalv', bev=0.012)
    cube('BenchTopEdge', (0.84, 2.37, 0.025), (bx, by, 0.895), 'SteelBlue')
    # legs
    for ly in (by - 1.1, by + 1.1):
        for lx in (bx - 0.34, bx + 0.34):
            cube('BenchLeg', (0.07, 0.07, 0.88), (lx, ly, 0.44), 'SteelBlue', bev=0.006)
    # lower shelf + drawers
    cube('BenchShelf', (0.74, 2.25, 0.045), (bx, by, 0.30), 'SteelBlue', bev=0.008)
    for i in range(3):
        yc = by - 0.72 + i * 0.72
        cube('BenchDrawer', (0.72, 0.64, 0.17), (bx, yc, 0.76), 'PaintRed', bev=0.01)
        cube('BenchDrawerPull', (0.035, 0.36, 0.028), (bx + 0.375, yc, 0.78), 'SteelSilver', bev=0.006)
    # pegboard back panel
    cube('Pegboard', (0.035, 2.35, 1.05), (-6.14, by, 1.52), 'GarageDoor', tile=1.4)
    cube('PegboardFrameT', (0.07, 2.43, 0.065), (-6.12, by, 2.06), 'SteelBlue', bev=0.008)
    cube('PegboardFrameB', (0.07, 2.43, 0.045), (-6.12, by, 0.99), 'SteelBlue', bev=0.006)
    for e in (-1.19, 1.19):
        cube('PegboardFrameS', (0.07, 0.05, 1.08), (-6.12, by + e, 1.52), 'SteelBlue', bev=0.006)

    # --- hanging tools on pegboard (x surface -6.12 facing +X)
    px = -6.075
    # wrench set: vertical thin steel bars with rounded ends
    for i in range(6):
        yc = by - 1.00 + i * 0.115
        L = 0.44 - i * 0.022
        cube('WrenchShaft', (0.022, 0.035, L), (px, yc, 1.70 - i * 0.01), 'SteelSilver', bev=0.005)
        cyl('WrenchHeadA', 0.050 - i * 0.003, 0.028, (px, yc, 1.70 - i * 0.01 + L / 2 + 0.025), 'SteelSilver', rot=(0, math.pi / 2, 0), verts=14)
        cyl('WrenchHeadB', 0.042 - i * 0.002, 0.028, (px, yc, 1.70 - i * 0.01 - L / 2 - 0.02), 'SteelSilver', rot=(0, math.pi / 2, 0), verts=14)
    # hammer
    cube('HammerHandle', (0.032, 0.035, 0.40), (px, by - 0.25, 1.55), 'PlasticYellow', bev=0.008)
    cube('HammerHead', (0.07, 0.19, 0.07), (px, by - 0.25, 1.77), 'SteelSilver', bev=0.012)
    # screwdrivers (three)
    for i, col in enumerate(['PlasticRed', 'PlasticYellow', 'PlasticBlue']):
        yc = by + 0.05 + i * 0.09
        cyl('ScrewdriverHandle', 0.024, 0.13, (px, yc, 1.80), col, verts=12)
        cyl('ScrewdriverShaft', 0.008, 0.24, (px, yc, 1.61), 'SteelSilver', verts=8)
    # pliers + cutters
    for i, (yc, moc) in enumerate([(by + 0.42, 'PaintRed'), (by + 0.56, 'PlasticYellow')]):
        cube('PliersJaw', (0.03, 0.035, 0.15), (px, yc, 1.78), 'SteelSilver', bev=0.008)
        beam('PliersHandleA', (px, yc, 1.70), (px, yc - 0.06, 1.52), 0.035, 0.028, moc, bev=0.006)
        beam('PliersHandleB', (px, yc, 1.70), (px, yc + 0.06, 1.52), 0.035, 0.028, moc, bev=0.006)
    # hacksaw
    beam('HacksawFrame', (px, by + 0.72, 1.83), (px, by + 1.04, 1.83), 0.025, 0.04, 'SteelBlue')
    beam('HacksawFrame2', (px, by + 0.72, 1.83), (px, by + 0.72, 1.62), 0.03, 0.035, 'SteelBlue')
    beam('HacksawBlade', (px, by + 0.72, 1.63), (px, by + 1.03, 1.80), 0.012, 0.03, 'SteelSilver')
    cube('HacksawGrip', (0.045, 0.05, 0.16), (px, by + 1.03, 1.72), 'PlasticOrange', bev=0.01)
    # tape measure + level
    cyl('TapeRoll', 0.06, 0.04, (px, by + 1.04, 1.42), 'PlasticYellow', rot=(0, math.pi / 2, 0), verts=16)
    cube('LevelBody', (0.035, 0.62, 0.06), (px, by + 0.36, 1.25), 'SteelYellow', bev=0.006)
    for k in range(2):
        cyl('LevelVial', 0.012, 0.03, (px + 0.026, by + 0.16 + k * 0.36, 1.25), 'PlasticGreen', rot=(0, math.pi / 2, 0), verts=10)

    # --- items on the bench top (z ~0.98+)
    bz = 0.975
    # vise
    cube('ViseBase', (0.24, 0.22, 0.05), (-5.86, by - 0.78, bz + 0.025), 'SteelBlue', bev=0.01)
    cube('ViseBody', (0.20, 0.20, 0.16), (-5.86, by - 0.78, bz + 0.12), 'SteelBlue', bev=0.012)
    cube('ViseJawA', (0.07, 0.24, 0.10), (-5.80, by - 0.78, bz + 0.22), 'SteelSilver', bev=0.006)
    cube('ViseJawB', (0.07, 0.24, 0.10), (-5.92, by - 0.78, bz + 0.22), 'SteelSilver', bev=0.006)
    beam('ViseHandle', (-5.74, by - 0.92, bz + 0.14), (-5.74, by - 0.64, bz + 0.14), 0.022, 0.022, 'SteelGalv', round_=True)
    # red toolbox on bench
    cube('BenchToolbox', (0.34, 0.56, 0.24), (-5.90, by + 0.05, bz + 0.12), 'PaintRed', bev=0.018)
    cube('BenchToolboxLid', (0.35, 0.57, 0.035), (-5.90, by + 0.05, bz + 0.235), 'PaintBlack', bev=0.01)
    cube('BenchToolboxHandle', (0.04, 0.28, 0.035), (-5.90, by + 0.05, bz + 0.275), 'SteelSilver', bev=0.008)
    for lc in (-0.16, 0.16):
        cube('BenchToolboxLatch', (0.03, 0.05, 0.07), (-5.72, by + 0.05 + lc, bz + 0.18), 'SteelGalv', bev=0.006)
    # parts bins
    for i, col in enumerate(['PlasticBlue', 'PlasticBlue', 'PlasticGreen']):
        yc = by + 0.56 + i * 0.22
        cube('BenchBin', (0.28, 0.19, 0.14), (-5.86, yc, bz + 0.07), col, bev=0.012)
        cube('BenchBinLip', (0.03, 0.19, 0.03), (-5.71, yc, bz + 0.10), col, bev=0.004)
    # oil cans + spray cans
    for i, col in enumerate(['PaintRed', 'SteelGalv', 'PlasticBlack']):
        cyl('BenchCan', 0.042, 0.16 + i * 0.03, (-5.68, by - 0.44 + i * 0.11, bz + 0.08), col, verts=14)
    # coffee mug? -> metal cup + rag
    cyl('BenchMug', 0.045, 0.10, (-5.62, by + 1.02, bz + 0.05), 'PaintOrange', verts=16)
    torus('BenchMugHandle', 0.032, 0.008, (-5.57, by + 1.02, bz + 0.05), 'PaintOrange', rot=(0, 0, 0), maj=14, mino=6)

    # rolling shop stool near bench
    sx, sy = -4.75, -3.75
    cyl('StoolSeat', 0.19, 0.09, (sx, sy, 0.62), 'PaintRed', verts=20, bev=0.02)
    cyl('StoolColumn', 0.03, 0.46, (sx, sy, 0.36), 'SteelGalv', verts=12)
    for k in range(5):
        a = k * 2 * math.pi / 5
        dx, dy = math.cos(a) * 0.24, math.sin(a) * 0.24
        beam('StoolLeg', (sx, sy, 0.16), (sx + dx, sy + dy, 0.08), 0.035, 0.03, 'SteelGalv', bev=0.004)
        cyl('StoolWheel', 0.035, 0.03, (sx + dx, sy + dy, 0.045), 'RubberBlack', rot=(math.pi / 2, 0, 0), verts=12)
    cyl('StoolRing', 0.16, 0.02, (sx, sy, 0.24), 'SteelGalv', verts=18)


# =============================================================================================
# ROLLING TOOL CHESTS
# =============================================================================================
def build_tool_chest(cx, cy, rot_z, body_mat, width=1.10, depth=0.56, height=1.08):
    # built around local origin, rotated about Z
    def L(x, y, z):
        c, s = math.cos(rot_z), math.sin(rot_z)
        return (cx + x * c - y * s, cy + x * s + y * c, z)
    cube('ChestBody', (depth, width, height - 0.16), L(0, 0, 0.16 + (height - 0.16) * 0.5), body_mat, rot=(0, 0, rot_z), bev=0.018)
    cube('ChestTop', (depth + 0.04, width + 0.04, 0.045), L(0, 0, height + 0.02), 'RubberBlack', rot=(0, 0, rot_z), bev=0.01)
    # drawers on front (+X local)
    nd = 6
    for i in range(nd):
        zc = 0.27 + i * 0.135
        cube('ChestDrawer', (0.025, width - 0.08, 0.105), L(depth / 2 + 0.008, 0, zc), body_mat, rot=(0, 0, rot_z), bev=0.008)
        cube('ChestDrawerTrim', (0.018, width - 0.04, 0.012), L(depth / 2 + 0.022, 0, zc + 0.052), 'SteelGalv', rot=(0, 0, rot_z))
        cube('ChestPull', (0.035, width * 0.72, 0.024), L(depth / 2 + 0.038, 0, zc + 0.02), 'SteelSilver', rot=(0, 0, rot_z), bev=0.006)
    # side handle + casters
    cube('ChestSideHandle', (0.045, 0.035, 0.16), L(0.0, width / 2 + 0.06, height - 0.12), 'SteelSilver', rot=(0, 0, rot_z), bev=0.008)
    for sx in (-1, 1):
        for sy in (-1, 1):
            p = L(sx * (depth / 2 - 0.05), sy * (width / 2 - 0.08), 0.055)
            cyl('ChestCaster', 0.055, 0.04, p, 'RubberBlack', rot=(math.pi / 2, 0, rot_z), verts=14)
            cube('ChestCasterFork', (0.07, 0.08, 0.08), L(sx * (depth / 2 - 0.05), sy * (width / 2 - 0.08), 0.105), 'SteelGalv', rot=(0, 0, rot_z))


def build_chests():
    build_tool_chest(-5.80, -2.55, 0.0, 'PaintRed', width=1.0, depth=0.55, height=1.10)
    build_tool_chest(2.05, -4.75, -math.pi / 2, 'SteelBlue', width=1.15, depth=0.58, height=1.12)
    # orange service cart with drawers + push handle + top tray near the car
    cx, cy, rz = -1.35, 2.72, math.radians(18)
    c, s = math.cos(rz), math.sin(rz)
    def P(x, y, z):
        return (cx + x * c - y * s, cy + x * s + y * c, z)
    cube('CartLower', (0.52, 0.86, 0.06), P(0, 0, 0.20), 'PaintOrange', rot=(0, 0, rz), bev=0.01)
    cube('CartBody', (0.52, 0.86, 0.62), P(0, 0, 0.55), 'PaintOrange', rot=(0, 0, rz), bev=0.018)
    cube('CartTop', (0.56, 0.90, 0.04), P(0, 0, 0.88), 'SteelGalv', rot=(0, 0, rz), bev=0.01)
    for i in range(3):
        zc = 0.36 + i * 0.19
        cube('CartDrawer', (0.025, 0.80, 0.15), P(0.268, 0, zc), 'PaintBlack', rot=(0, 0, rz), bev=0.008)
        cube('CartPull', (0.03, 0.54, 0.024), P(0.288, 0, zc + 0.03), 'SteelSilver', rot=(0, 0, rz), bev=0.005)
    beam('CartHandleL', P(-0.24, 0.42, 0.90), P(-0.34, 0.42, 1.16), 0.028, 0.028, 'SteelGalv', round_=True)
    beam('CartHandleR', P(-0.24, -0.42, 0.90), P(-0.34, -0.42, 1.16), 0.028, 0.028, 'SteelGalv', round_=True)
    beam('CartHandleBar', P(-0.34, -0.44, 1.16), P(-0.34, 0.44, 1.16), 0.032, 0.032, 'RubberBlack', round_=True)
    for sx in (-1, 1):
        for sy in (-1, 1):
            cyl('CartWheel', 0.065, 0.045, P(sx * 0.19, sy * 0.34, 0.065), 'RubberBlack', rot=(math.pi / 2, 0, rz), verts=14)
            cube('CartFork', (0.07, 0.05, 0.06), P(sx * 0.19, sy * 0.34, 0.12), 'SteelGalv', rot=(0, 0, rz))
    # tools on top: oil bottle + wrench + rag
    cyl('CartOilBottle', 0.045, 0.22, P(0.10, -0.25, 1.01), 'PaintBlack', verts=14)
    cyl('CartOilSpout', 0.014, 0.10, P(0.10, -0.25, 1.16), 'PlasticYellow', verts=10, r2=0.005)
    cube('CartWrench', (0.035, 0.40, 0.022), P(-0.12, 0.12, 0.91), 'SteelSilver', rot=(0, 0, rz + 0.15), bev=0.004)
    cube('CartTray', (0.40, 0.62, 0.03), P(0.0, 0.0, 0.905), 'PlasticBlack', rot=(0, 0, rz), bev=0.012)


# =============================================================================================
# TIRE RACK + TIRES (back-left, Y 2.45..5.15, X -6.10..-5.30)
# =============================================================================================
def make_tire(cx, cy, cz, R=0.33, r=0.115, rim_mat='SteelSilver', rot=(0, 0, 0), name='Tire'):
    torus(name, R, r, (cx, cy, cz), 'RubberTire', rot=rot, maj=32, mino=12)
    # rim + hub (axis Z by default; if rotated, rotate the sub parts accordingly)
    cyl(name + 'Rim', R - r * 0.95, r * 1.5, (cx, cy, cz), rim_mat, rot=rot, verts=20)
    cyl(name + 'Hub', R * 0.28, r * 1.65, (cx, cy, cz), 'SteelGalv', rot=rot, verts=12)


def build_tire_rack():
    x0, x1 = -6.15, -5.30
    y0, y1 = 2.50, 5.15
    xc = (x0 + x1) * 0.5
    # 4 posts + shelf beams (levels 0.28, 1.08, 1.88, 2.68, 3.48)
    for px in (x0 + 0.05, x1 - 0.05):
        for py in (y0 + 0.05, (y0 + y1) * 0.5, y1 - 0.05):
            cube('RackPost', (0.065, 0.065, 3.75), (px, py, 1.875), 'SteelBlue', bev=0.006)
    levels = [0.28, 1.08, 1.88, 2.68, 3.48]
    for lz in levels:
        for py in (y0, y1):
            cube('RackBeam', (x1 - x0, 0.05, 0.10), (xc, py, lz), 'SteelBlue', bev=0.006)
        cube('RackBeamMid', (0.05, y1 - y0, 0.09), (xc, (y0 + y1) * 0.5, lz), 'SteelBlue')
        cube('RackDeck', (x1 - x0 - 0.06, y1 - y0 - 0.04, 0.02), (xc, (y0 + y1) * 0.5, lz + 0.055), 'SteelGalv')
    # tires stacked 2 high in 2 columns x 5 levels (back column partially visible)
    for li, lz in enumerate(levels):
        for ci, cy in enumerate((3.55, 4.35)):
            for st in range(2 if li < 4 else 1):
                zc = lz + 0.075 + 0.235 + st * 0.235
                make_tire(xc + (0.03 if (li + ci + st) % 2 else -0.03), cy, zc,
                          R=0.335 if (li + st) % 3 else 0.315, r=0.115)
    # cardboard parts boxes on top level + a few plastic crates
    cube('RackBoxA', (0.50, 0.62, 0.36), (xc, 3.25, 3.70), 'Cardboard', bev=0.012)
    cube('RackBoxB', (0.46, 0.52, 0.30), (xc + 0.02, 3.25, 4.03), 'Cardboard', bev=0.012)
    cube('RackBoxTapeA', (0.505, 0.06, 0.365), (xc, 3.25, 3.70), 'FabricTapeYellow')
    cube('RackCrate', (0.48, 0.55, 0.30), (xc, 4.35, 3.67), 'PlasticBlue', bev=0.018)
    cube('RackCrateLid', (0.52, 0.59, 0.05), (xc, 4.35, 3.84), 'PlasticBlue', bev=0.01)
    # wall-side leaning spare tire + loose tire on floor near rack
    make_tire(-4.95, 4.75, 0.36, R=0.36, r=0.125, rot=(math.pi / 2, 0, 0.4))
    make_tire(-4.70, 3.90, 0.13, R=0.34, r=0.12)


# =============================================================================================
# ENGINE STAND + ENGINE, ENGINE HOIST, FLOOR JACK + STANDS
# =============================================================================================
def build_engine_stand():
    cx, cy = -3.55, 4.35
    # H-frame base + casters
    cube('EngStandBeamA', (1.20, 0.09, 0.09), (cx, cy - 0.42, 0.16), 'PaintOrange', bev=0.01)
    cube('EngStandBeamB', (1.20, 0.09, 0.09), (cx, cy + 0.42, 0.16), 'PaintOrange', bev=0.01)
    cube('EngStandCross', (0.10, 0.94, 0.09), (cx - 0.46, cy, 0.16), 'PaintOrange', bev=0.01)
    for sx in (-0.46, 0.46):
        for sy in (-0.42, 0.42):
            cyl('EngStandCaster', 0.075, 0.05, (cx + sx, cy + sy, 0.08), 'RubberBlack', rot=(math.pi / 2, 0, 0), verts=14)
    # vertical post + diagonal brace + rotating head sleeve
    cube('EngStandPost', (0.10, 0.10, 1.42), (cx - 0.46, cy, 0.90), 'PaintOrange', bev=0.012)
    beam('EngStandBrace', (cx - 0.28, cy, 0.20), (cx - 0.44, cy, 0.95), 0.07, 0.07, 'PaintOrange', bev=0.008)
    cube('EngStandSleeve', (0.17, 0.17, 0.24), (cx - 0.46, cy, 1.52), 'SteelGalv', bev=0.012)
    cyl('EngStandBoss', 0.055, 0.62, (cx - 0.34, cy, 1.52), 'SteelGalv', rot=(0, math.pi / 2, 0), verts=14)
    cyl('EngStandHandle', 0.02, 0.36, (cx - 0.52, cy, 1.52), 'SteelGalv', rot=(0, math.pi / 2, 0), verts=10)
    # engine block: x -3.30..-2.72, y 4.02..4.68, z 1.25..1.85
    ex, ey, ez = -2.98, cy, 1.58
    cube('EngBlock', (0.52, 0.46, 0.44), (ex, ey, ez), 'SteelSilver', bev=0.028)
    cube('EngOilPan', (0.44, 0.34, 0.16), (ex + 0.02, ey, ez - 0.28), 'PaintBlack', bev=0.03)
    cube('EngHeadA', (0.44, 0.17, 0.20), (ex, ey - 0.28, ez + 0.26), 'SteelGalv', bev=0.022)
    cube('EngHeadB', (0.44, 0.17, 0.20), (ex, ey + 0.28, ez + 0.26), 'SteelGalv', bev=0.022)
    cube('EngValveCoverA', (0.46, 0.19, 0.08), (ex, ey - 0.31, ez + 0.40), 'PaintRed', bev=0.02)
    cube('EngValveCoverB', (0.46, 0.19, 0.08), (ex, ey + 0.31, ez + 0.40), 'PaintRed', bev=0.02)
    for k in range(4):
        cyl('EngCoil', 0.032, 0.09, (ex - 0.17 + k * 0.115, ey + 0.31, ez + 0.49), 'PlasticBlack', verts=10)
        beam('EngPlugWire', (ex - 0.17 + k * 0.115, ey + 0.31, ez + 0.53), (ex - 0.22 + k * 0.03, ey + 0.44, ez + 0.52), 0.014, 0.014, 'PlasticRed', round_=True)
    # intake manifold + throttle body + air filter
    cube('EngIntake', (0.42, 0.22, 0.12), (ex, ey, ez + 0.40), 'SteelGalv', bev=0.02)
    cyl('EngThrottle', 0.07, 0.10, (ex + 0.22, ey, ez + 0.42), 'SteelGalv', rot=(0, math.pi / 2, 0), verts=14)
    cyl('EngAirbox', 0.14, 0.12, (ex + 0.32, ey, ez + 0.42), 'PaintBlack', rot=(0, math.pi / 2, 0), verts=18, bev=0.015)
    # front accessory pulleys + belt + alternator + fan
    fx = ex + 0.275
    for (pz, py, pr) in [(ez + 0.10, ey, 0.095), (ez - 0.10, ey, 0.12), (ez + 0.22, ey + 0.12, 0.055), (ez - 0.02, ey - 0.14, 0.065)]:
        cyl('EngPulley', pr, 0.05, (fx, py, pz), 'SteelGalv', rot=(0, math.pi / 2, 0), verts=18)
        cyl('EngPulleyHub', pr * 0.35, 0.06, (fx + 0.008, py, pz), 'SteelSilver', rot=(0, math.pi / 2, 0), verts=10)
    torus('EngBelt', 0.16, 0.014, (fx, ey, ez), 'RubberBlack', rot=(0, math.pi / 2, 0), scale=(1.0, 0.78, 1.0), maj=26, mino=6)
    # exhaust headers (curved tubes approximated with segments)
    for i in range(4):
        yy = ey - 0.18 + i * 0.12
        beam('EngExhaust', (ex - 0.1, yy, ez + 0.18), (ex - 0.28, yy, ez - 0.02), 0.032, 0.032, 'SteelRust', round_=True)
        beam('EngExhaust2', (ex - 0.28, yy, ez - 0.02), (ex - 0.30, ey, ez - 0.26), 0.032, 0.032, 'SteelRust', round_=True)
    cyl('EngCollector', 0.04, 0.38, (ex - 0.30, ey, ez - 0.28), 'SteelRust', rot=(math.pi / 2, 0, 0), verts=12)
    # engine mount arm to stand sleeve
    cube('EngMountArm', (0.34, 0.10, 0.08), (ex - 0.40, ey, ez - 0.1), 'SteelGalv', bev=0.01)
    # crate with removed parts on floor beside stand
    cube('PartsCrateA', (0.62, 0.46, 0.34), (-4.10, 3.45, 0.17), 'PlasticBlue', bev=0.02)
    cube('PartsCrateB', (0.56, 0.42, 0.30), (-4.08, 3.45, 0.49), 'PlasticOrange', bev=0.02)
    cube('PartsCrateLid', (0.60, 0.46, 0.04), (-4.08, 3.45, 0.66), 'PaintBlack', bev=0.01)


def build_engine_hoist():
    # placed front-left bay corner, boom reaching over toward car rear-left
    ox, oy = -1.01, 4.24
    rot = math.radians(-72)
    c, s = math.cos(rot), math.sin(rot)
    def P(x, y, z):
        return (ox + x * c - y * s, oy + x * s + y * c, z)
    # base legs (V shape): two beams from rear cross bar toward front
    for sy in (-1, 1):
        beam('HoistLeg', P(0, sy * 0.38, 0.14), P(-2.10, sy * 0.78, 0.14), 0.10, 0.10, 'PaintOrange', bev=0.012)
        beam('HoistLegMid', P(-1.05, sy * 0.58, 0.14), P(-1.05, sy * 0.30, 0.14), 0.08, 0.08, 'PaintOrange', bev=0.008)
    cube('HoistRearBar', (0.14, 1.05, 0.12), P(0.05, 0, 0.14), 'PaintOrange', rot=(0, 0, rot), bev=0.012)
    # casters
    for (lx, ly) in [(0.04, -0.46), (0.04, 0.46), (-2.02, -0.76), (-2.02, 0.76)]:
        cyl('HoistCaster', 0.10, 0.06, P(lx, ly, 0.10), 'RubberBlack', rot=(math.pi / 2, 0, rot), verts=16)
        cube('HoistCasterFork', (0.12, 0.08, 0.12), P(lx, ly, 0.17), 'SteelGalv', rot=(0, 0, rot), bev=0.008)
    # vertical mast
    cube('HoistMast', (0.14, 0.14, 2.05), P(0.02, 0, 1.15), 'PaintOrange', rot=(0, 0, rot), bev=0.014)
    cube('HoistMastSleeve', (0.18, 0.18, 0.42), P(0.02, 0, 1.90), 'PaintOrange', rot=(0, 0, rot), bev=0.014)
    cube('HoistMastFoot', (0.24, 0.28, 0.22), P(0.02, 0, 0.26), 'SteelBlue', rot=(0, 0, rot), bev=0.012)
    # boom (angled up toward front)
    beam('HoistBoom', P(0.02, 0, 1.78), P(-1.95, 0, 2.48), 0.14, 0.16, 'PaintOrange', bev=0.012)
    beam('HoistBoomReinf', P(0.02, 0, 1.52), P(-1.05, 0, 2.10), 0.09, 0.10, 'SteelBlue', bev=0.01)
    # hydraulic ram
    beam('HoistRamBody', P(0.08, 0, 0.48), P(-0.58, 0, 1.66), 0.14, 0.14, 'SteelGalv', round_=True, verts=18)
    beam('HoistRamRod', P(-0.58, 0, 1.66), P(-1.20, 0, 2.22), 0.07, 0.07, 'SteelSilver', round_=True, verts=16)
    beam('HoistPumpHandle', P(0.06, 0.0, 0.62), P(0.02, 0.34, 0.98), 0.035, 0.035, 'PaintBlack', round_=True)
    # boom end plate + chain + hook
    cube('HoistTip', (0.20, 0.16, 0.18), P(-1.95, 0, 2.42), 'SteelBlue', rot=(0, 0, rot), bev=0.012)
    tx, ty, _ = P(-1.95, 0, 2.32)
    for k in range(9):
        cyl('HoistDropChain', 0.018, 0.10, (tx, ty, 2.26 - k * 0.095), 'SteelGalv', verts=8, rot=(0, math.pi / 2, 0) if k % 2 == 0 else (math.pi / 2, 0, 0))
    torus('HoistDropHook', 0.085, 0.028, (tx, ty, 1.36), 'SteelSilver', rot=(math.pi / 2, 0, 0), maj=20, mino=8)
    cube('HoistDropBlock', (0.16, 0.10, 0.18), (tx, ty, 1.48), 'PaintOrange', bev=0.015)


def build_jacks():
    # low-profile floor jack (orange) behind the car on the right side
    jx, jy, rz = -2.75, -1.65, math.radians(35)
    c, s = math.cos(rz), math.sin(rz)
    def P(x, y, z):
        return (jx + x * c - y * s, jy + x * s + y * c, z)
    cube('JackBody', (0.78, 0.34, 0.13), P(0, 0, 0.14), 'PaintOrange', rot=(0, 0, rz), bev=0.03)
    cube('JackArm', (0.95, 0.15, 0.06), P(-0.06, 0, 0.20), 'PaintOrange', rot=(0, 0, rz), bev=0.02)
    cyl('JackSaddle', 0.075, 0.055, P(-0.53, 0, 0.16), 'RubberBlack', rot=(math.pi / 2, 0, rz), verts=18)
    beam('JackHandle', P(0.30, 0, 0.22), P(0.92, 0, 1.15), 0.04, 0.04, 'SteelGalv', round_=True)
    cyl('JackHandleGrip', 0.035, 0.20, P(0.92, 0, 1.18), 'RubberBlack', verts=12)
    for (wx, wy) in [(-0.25, -0.18), (-0.25, 0.18), (0.25, -0.18), (0.25, 0.18)]:
        cyl('JackWheel', 0.065, 0.05, P(wx, wy, 0.065), 'RubberBlack', rot=(math.pi / 2, 0, rz), verts=14)
    # two jack stands (red/orange) near the bay corner
    for i, (sx, sy) in enumerate([(-2.45, 1.45), (2.35, 1.75)]):
        cube('StandBase', (0.36, 0.36, 0.045), (sx, sy, 0.03), 'PaintRed', bev=0.015)
        cyl('StandPost', 0.045, 0.56, (sx, sy, 0.32), 'SteelGalv', verts=14)
        cube('StandCollar', (0.13, 0.13, 0.10), (sx, sy, 0.34), 'PaintRed', bev=0.015)
        cube('StandSaddle', (0.20, 0.09, 0.07), (sx, sy, 0.62), 'PaintRed', rot=(0, 0, math.radians(30 * (i * 2 - 1))), bev=0.012)


# =============================================================================================
# DRUMS / GAS BOTTLES / COMPRESSOR / FIRE EXTINGUISHER / SMALL WALL PROPS
# =============================================================================================
def build_drums_and_bottles():
    # two oil drums near door right pier (Y -2.45)
    for i, (dx, dy, mc, mcol) in enumerate([(-5.82, -2.35, 'SteelBlue', 'PaintWhite'), (-5.82, -3.02, 'PaintOrange', 'PaintBlack'), (-5.20, -2.68, 'SteelRust', 'PaintWhite')]):
        zc = 0.45
        cyl('Drum', 0.285, 0.88, (dx, dy, zc), mc, verts=22)
        for zr in (0.23, 0.45, 0.67):
            torus('DrumRib', 0.288, 0.015, (dx, dy, zr), mc, maj=24, mino=6)
        cyl('DrumLid', 0.29, 0.035, (dx, dy, 0.90), 'SteelGalv', verts=22, bev=0.008)
        cyl('DrumBung', 0.035, 0.03, (dx + 0.14, dy + 0.10, 0.925), 'SteelGalv', verts=10)
        cyl('DrumLabel', 0.292, 0.18, (dx, dy, 0.55), mcol, verts=22)
    # 3 gas bottles chained near the corner between door and tire rack (Y ~ 2.4? rack starts 2.5, place at back-left corner X=-5.9, Y=5.0)
    for i, (bx, by, mc) in enumerate([(-5.92, 5.02, 'SteelBlue'), (-5.62, 5.08, 'PlasticBlue'), (-5.32, 5.05, 'PaintRed')]):
        cyl('GasBottle', 0.105, 1.38, (bx, by, 0.72), mc, verts=18)
        sphere('GasDome', 0.105, (bx, by, 1.41), mc, scale=(1, 1, 0.6))
        cyl('GasNeck', 0.035, 0.14, (bx, by, 1.52), 'Brass', verts=12)
        cyl('GasValve', 0.022, 0.11, (bx, by, 1.62), 'Brass', verts=10)
        torus('GasValveRing', 0.055, 0.012, (bx, by, 1.60), 'PaintRed' if i == 2 else 'SteelGalv', rot=(math.pi / 2, 0, 0), maj=16, mino=6)
        cyl('GasBoot', 0.075, 0.20, (bx, by, 1.58), mc, verts=16)
    # chain across the bottles
    beam('GasChain', (-6.08, 4.95, 1.05), (-5.20, 4.98, 1.05), 0.018, 0.018, 'SteelGalv', round_=True)
    # small fire extinguisher on right back pier
    fx, fy = -6.08, -2.45
    cyl('ExtBody', 0.075, 0.42, (fx, fy, 0.82), 'PaintRed', verts=18)
    sphere('ExtTop', 0.075, (fx, fy, 1.03), 'PaintRed', scale=(1, 1, 0.45))
    cyl('ExtNeck', 0.025, 0.08, (fx, fy, 1.09), 'SteelGalv', verts=10)
    cube('ExtHandle', (0.035, 0.16, 0.035), (fx + 0.03, fy, 1.14), 'PaintBlack', rot=(0, 0, 0.2), bev=0.005)
    beam('ExtHose', (fx + 0.05, fy, 1.10), (fx + 0.12, fy - 0.08, 0.72), 0.018, 0.018, 'RubberBlack', round_=True)
    cube('ExtBracket', (0.04, 0.16, 0.10), (-6.15, fy, 0.95), 'SteelGalv')


def build_compressor():
    # horizontal tank compressor against right wall around (1.9, -4.82)
    cx, cy = 1.75, -4.80
    cyl('CompTank', 0.28, 1.08, (cx, cy, 0.56), 'SteelBlue', rot=(0, math.pi / 2, 0), verts=22)
    for e in (-0.54, 0.54):
        sphere('CompTankCap', 0.28, (cx + e, cy, 0.56), 'SteelBlue', scale=(0.45, 1, 1))
    # feet + wheels
    cube('CompFootA', (0.08, 0.42, 0.06), (cx + 0.34, cy, 0.28), 'SteelBlue', bev=0.01)
    cube('CompFootB', (0.08, 0.56, 0.06), (cx - 0.34, cy, 0.28), 'SteelBlue', bev=0.01)
    for e in (-0.54, 0.54):
        cyl('CompWheel', 0.14, 0.07, (cx - 0.42 if e < 0 else cx + 0.36, cy, 0.14), 'RubberBlack', rot=(math.pi / 2, 0, 0), verts=18)
        cyl('CompWheelHub', 0.05, 0.08, (cx - 0.42 if e < 0 else cx + 0.36, cy, 0.14), 'SteelGalv', rot=(math.pi / 2, 0, 0), verts=10)
    # motor + pump + belt guard + flywheel on top of tank
    cyl('CompMotor', 0.16, 0.42, (cx - 0.12, cy + 0.02, 0.98), 'PaintBlack', rot=(0, math.pi / 2, 0), verts=20)
    for k in range(5):
        cyl('CompMotorFin', 0.175, 0.02, (cx - 0.29 + k * 0.085, cy + 0.02, 0.98), 'SteelGalv', rot=(0, math.pi / 2, 0), verts=20)
    cyl('CompPump', 0.14, 0.30, (cx + 0.36, cy + 0.02, 0.98), 'PaintOrange', rot=(0, math.pi / 2, 0), verts=18)
    cube('CompPumpHead', (0.26, 0.24, 0.14), (cx + 0.36, cy + 0.02, 1.10), 'PaintOrange', bev=0.02)
    # belt guard (rounded cover) connecting motor and pump
    cube('CompBeltGuard', (0.44, 0.05, 0.24), (cx + 0.12, cy - 0.16, 1.00), 'SteelGalv', bev=0.02)
    torus('CompFlywheel', 0.115, 0.028, (cx + 0.36, cy - 0.13, 1.00), 'SteelGalv', rot=(math.pi / 2, 0, 0), maj=20, mino=7)
    # copper coil pipe + pressure switch + gauge
    for i in range(4):
        torus('CompCopperCoil', 0.16, 0.016, (cx - 0.45, cy + 0.03, 0.92 + i * 0.055), 'Brass', rot=(math.pi / 2, 0, 0), maj=22, mino=6)
    beam('CompPipeA', (cx + 0.25, cy + 0.02, 1.14), (cx + 0.25, cy + 0.30, 1.30), 0.028, 0.028, 'Brass', round_=True)
    beam('CompPipeB', (cx + 0.25, cy + 0.30, 1.30), (cx + 0.10, cy + 0.34, 1.24), 0.028, 0.028, 'Brass', round_=True)
    cyl('CompGauge', 0.075, 0.035, (cx + 0.02, cy - 0.30, 0.95), 'PaintWhite', rot=(math.pi / 2, 0, 0), verts=18)
    cyl('CompGaugeRim', 0.082, 0.02, (cx + 0.02, cy - 0.315, 0.95), 'PaintBlack', rot=(math.pi / 2, 0, 0), verts=18)
    cube('CompGaugeNeedle', (0.012, 0.012, 0.06), (cx + 0.04, cy - 0.345, 0.97), 'PaintRed', rot=(0, 0.5, 0))
    cube('CompSwitch', (0.10, 0.07, 0.12), (cx - 0.32, cy - 0.24, 0.94), 'PaintBlack', bev=0.012)
    # coiled air hose on floor / hook
    for i in range(3):
        torus('CompHoseCoil', 0.20 - i * 0.01, 0.024, (cx + 0.70, cy + 0.22, 0.05 + i * 0.045), 'RubberBlack', scale=(1.0, 1.0, 0.8), maj=24, mino=8)


# =============================================================================================
# WALL DRESSING: wheels on wall, hose reel, posters, clock, electrical panels/conduits, shelf
# =============================================================================================
def build_wall_dressing():
    # --- right wall Y=-5.45 (facing +Y): wheel display rack + air hose reel
    wy = -5.32
    cube('WheelRailTop', (3.4, 0.06, 0.07), (0.55, wy, 2.72), 'SteelBlue', bev=0.006)
    cube('WheelRailBot', (3.4, 0.06, 0.07), (0.55, wy, 0.78), 'SteelBlue', bev=0.006)
    for px in (-1.05, 0.05, 1.15, 2.20):
        cube('WheelPost', (0.06, 0.06, 1.95), (px, wy, 1.75), 'SteelBlue', bev=0.006)
    for i, wx in enumerate([-0.52, 0.60, 1.68]):
        wc = 1.72
        make_tire(wx, wy + 0.18, wc, R=0.34, r=0.095, rot=(math.pi / 2, 0, 0), name='WallWheel')
        # 5-spoke rim on top of tire (facing +Y)
        cyl('WallWheelHub', 0.065, 0.22, (wx, wy + 0.20, wc), 'SteelGalv', rot=(math.pi / 2, 0, 0), verts=14)
        for k in range(5):
            a = k * 2 * math.pi / 5
            beam('WallWheelSpoke', (wx + math.cos(a) * 0.05, wy + 0.20, wc + math.sin(a) * 0.05),
                 (wx + math.cos(a) * 0.22, wy + 0.20, wc + math.sin(a) * 0.22), 0.045, 0.03, 'SteelSilver')
        cube('WheelPeg', (0.035, 0.22, 0.035), (wx, wy + 0.10, wc), 'SteelGalv')
    # wall-mounted hose reel near right wall back
    hx, hy, hz = -1.05, -5.18, 2.55
    cyl('HoseReel', 0.27, 0.20, (hx, hy, hz), 'PaintOrange', rot=(math.pi / 2, 0, 0), verts=24)
    cyl('HoseReelHub', 0.11, 0.22, (hx, hy, hz), 'SteelBlue', rot=(math.pi / 2, 0, 0), verts=16)
    for rr in (0.21, 0.25):
        torus('HoseWrap', rr, 0.026, (hx, hy + 0.02, hz), 'RubberBlack', rot=(math.pi / 2, 0, 0), maj=26, mino=8)
    beam('HoseNozzle', (hx + 0.20, hy + 0.14, hz - 0.10), (hx + 0.32, hy + 0.24, hz - 0.65), 0.03, 0.03, 'RubberBlack', round_=True)
    cyl('HoseNozzleTip', 0.025, 0.12, (hx + 0.32, hy + 0.24, hz - 0.68), 'Brass', verts=10)

    # --- left wall (Y=+5.45): framed posters between windows/down low + wall shelf with bottles & bins
    for i, (px, mc) in enumerate([(-4.7, 'PaintOrange'), (-2.6, 'PaintBlack'), (0.0, 'PaintOrange'), (2.6, 'PaintBlack'), (4.9, 'PaintOrange')]):
        pz = 2.42
        cube('PosterFrame', (1.35, 0.05, 0.86), (px, 5.43, pz), 'PaintBlack', bev=0.01)
        cube('PosterArt', (1.23, 0.025, 0.74), (px, 5.40, pz), 'PaintWhite')
        cube('PosterStripeA', (1.23, 0.015, 0.22), (px, 5.385, pz - 0.06), mc)
        cube('PosterStripeB', (0.42, 0.015, 0.74), (px - 0.40, 5.385, pz), 'PaintBlack')
        cube('PosterStripeC', (0.18, 0.015, 0.74), (px + 0.16, 5.385, pz), mc)
        cube('PosterNum', (0.30, 0.015, 0.16), (px + 0.42, 5.385, pz + 0.20), 'PaintBlack')
        cube('PosterNum2', (0.30, 0.015, 0.08), (px + 0.42, 5.385, pz - 0.16), mc)

    # shelf with plastic bins and bottles along left wall near front
    cube('ShelfBoardA', (2.6, 0.42, 0.045), (3.4, 5.24, 2.05), 'SteelGalv', bev=0.008)
    cube('ShelfBoardB', (2.6, 0.42, 0.045), (3.4, 5.24, 1.45), 'SteelGalv', bev=0.008)
    for bx in (2.15, 4.65):
        beam('ShelfBracket', (bx, 5.45, 1.25), (bx, 5.06, 2.03), 0.04, 0.04, 'SteelBlue')
        beam('ShelfBracket2', (bx, 5.45, 1.95), (bx, 5.06, 2.03), 0.04, 0.04, 'SteelBlue')
    for i in range(4):
        bx = 2.45 + i * 0.56
        cube('ShelfBin', (0.44, 0.34, 0.26), (bx, 5.24, 2.21), 'PlasticBlue' if i % 2 == 0 else 'PlasticGreen', bev=0.016)
        cube('ShelfBinLip', (0.44, 0.035, 0.06), (bx, 5.06, 2.28), 'PlasticBlue' if i % 2 == 0 else 'PlasticGreen')
    for i, mc in enumerate(['PaintRed', 'PlasticYellow', 'PaintBlack', 'SteelGalv', 'PlasticOrange']):
        bx = 2.35 + i * 0.42
        cyl('ShelfBottle', 0.06, 0.24 + (i % 2) * 0.06, (bx, 5.24, 1.62), mc, verts=14)
        cyl('ShelfBottleCap', 0.028, 0.05, (bx, 5.24, 1.76 + (i % 2) * 0.03), 'SteelGalv', verts=10)

    # --- back wall pier right of door (Y -2.55..-2.9): wall clock + breaker panel
    cube('ClockRim', (0.06, 0.50, 0.50), (-6.30, -2.72, 3.25), 'PaintBlack', bev=0.05)
    cyl('ClockFace', 0.215, 0.03, (-6.26, -2.72, 3.25), 'PaintWhite', rot=(0, math.pi / 2, 0), verts=28)
    cube('ClockHandH', (0.015, 0.025, 0.12), (-6.24, -2.70, 3.29), 'PaintBlack', rot=(math.radians(40), 0, 0))
    cube('ClockHandM', (0.015, 0.018, 0.17), (-6.235, -2.745, 3.30), 'PaintOrange', rot=(math.radians(-75), 0, 0))
    # electrical breaker panel on right back pier lower
    cube('BreakerPanel', (0.12, 0.44, 0.62), (-6.26, -3.42, 2.15), 'SteelGalv', bev=0.012)
    cube('BreakerDoor', (0.03, 0.38, 0.55), (-6.19, -3.42, 2.15), 'GarageDoor', bev=0.008)
    cube('BreakerLatch', (0.03, 0.035, 0.10), (-6.17, -3.24, 2.15), 'PaintBlack')
    cube('BreakerLabel', (0.02, 0.20, 0.05), (-6.17, -3.42, 2.36), 'ReflectiveYellow')
    for k in range(3):
        beam('ConduitBack', (-6.20, -3.62 + k * 0.10, 2.46), (-6.20, -3.62 + k * 0.10, 5.15), 0.025, 0.025, 'SteelGalv', round_=True, verts=10)
    # conduits + junction boxes along back pier left
    cube('JBoxL', (0.10, 0.26, 0.20), (-6.25, 3.20, 3.10), 'SteelGalv', bev=0.01)
    for k in range(2):
        beam('ConduitL', (-6.20, 3.14 + k * 0.12, 3.20), (-6.20, 3.14 + k * 0.12, 5.30), 0.025, 0.025, 'SteelGalv', round_=True, verts=10)


# =============================================================================================
# FLOOR FAN / CRATES / SMALL PROPS
# =============================================================================================
def build_floor_clutter():
    # industrial drum fan on wheeled stand near front-left (X 2.3, Y 4.75)
    fx, fy, fz = 2.10, 4.72, 1.05
    torus('FanRing', 0.44, 0.035, (fx, fy, fz), 'PaintOrange', rot=(math.pi / 2, 0, math.radians(-20)), maj=30, mino=10)
    torus('FanRingInner', 0.10, 0.03, (fx, fy, fz), 'SteelBlue', rot=(math.pi / 2, 0, math.radians(-20)), maj=18, mino=8)
    c, s = math.cos(math.radians(-20)), math.sin(math.radians(-20))
    for k in range(5):
        a = k * 2 * math.pi / 5
        # blades radiating in the fan plane (plane normal rotated about Z by -20 from X)
        px = fx + (-math.sin(a) * 0.16) * c
        py = fy - 0.04 + (math.cos(a) * 0.16)
        cube('FanBlade', (0.03, 0.20, 0.11), (fx + (math.cos(a) * 0.24) * c, fy - 0.04 + math.sin(a) * 0.24, fz + 0.02 * k), 'SteelGalv', rot=(a, 0.35, math.radians(-20)), bev=0.01)
    # guard grille bars
    for k in range(4):
        torus('FanGuard', 0.16 + k * 0.085, 0.008, (fx - 0.04 * c, fy - 0.09, fz), 'SteelGalv', rot=(math.pi / 2, 0, math.radians(-20)), maj=26, mino=5)
    beam('FanStand', (fx - 0.05, fy, fz - 0.44), (fx - 0.10, fy, 0.22), 0.07, 0.07, 'SteelBlue', bev=0.008)
    cube('FanBase', (0.52, 0.62, 0.06), (fx - 0.10, fy, 0.10), 'SteelBlue', bev=0.012)
    for sx in (-0.20, 0.20):
        for sy in (-0.24, 0.24):
            cyl('FanCaster', 0.055, 0.04, (fx - 0.10 + sx, fy + sy, 0.055), 'RubberBlack', rot=(0, math.pi / 2, 0), verts=12)

    # cardboard boxes stack near front-right wall
    for i, (bx, by, bz, sx, sy, sz, mc) in enumerate([
        (6.55, -4.55, 0.25, 0.72, 0.62, 0.50, 'Cardboard'),
        (6.52, -4.50, 0.68, 0.58, 0.52, 0.36, 'Cardboard'),
        (6.60, -3.65, 0.32, 0.66, 0.58, 0.64, 'PlasticBlue'),
    ]):
        cube('ClutterCrate', (sx, sy, sz), (bx, by, bz), mc, rot=(0, 0, 0.12 * (i - 1)), bev=0.015)

    # front wall man-door (Y 1.3..2.3, Z 0..2.15) + exit sign + push bar
    cube('ManDoor', (0.07, 0.94, 2.10), (7.42, 1.80, 1.05), 'SteelBlue', bev=0.012)
    cube('ManDoorFrameA', (0.12, 0.07, 2.18), (7.40, 1.31, 1.09), 'PaintBlack')
    cube('ManDoorFrameB', (0.12, 0.07, 2.18), (7.40, 2.29, 1.09), 'PaintBlack')
    cube('ManDoorFrameT', (0.12, 1.05, 0.07), (7.40, 1.80, 2.16), 'PaintBlack')
    cube('ManDoorBar', (0.06, 0.78, 0.06), (7.35, 1.80, 1.05), 'SteelGalv', bev=0.01)
    cube('ManDoorWindow', (0.025, 0.30, 0.46), (7.38, 1.80, 1.62), 'GarageWindow')
    cube('ExitSign', (0.06, 0.46, 0.18), (7.42, 1.80, 2.42), 'GarageGlow', bev=0.01)

    # front wall electrical/air station + fire hose cabinet
    cube('WallCab', (0.24, 0.72, 1.05), (7.35, -2.2, 1.65), 'PaintRed', bev=0.014)
    cube('WallCabDoor', (0.03, 0.64, 0.94), (7.22, -2.2, 1.65), 'GarageDoor', bev=0.008)
    cube('WallCabHandle', (0.04, 0.045, 0.16), (7.19, -1.94, 1.65), 'SteelSilver')
    cube('WallCabLabel', (0.02, 0.36, 0.08), (7.20, -2.2, 1.98), 'ReflectiveYellow')

    # stacked tires leaning on right wall near front
    make_tire(5.35, -4.92, 0.36, R=0.36, r=0.125, rot=(math.pi / 2, 0, 0.3))
    make_tire(6.00, -4.90, 0.36, R=0.36, r=0.125, rot=(math.pi / 2, 0, -0.2))
    # floor broom + dustpan near back door pier
    beam('BroomStick', (-6.05, -2.85, 0.08), (-6.10, -2.78, 1.45), 0.03, 0.03, 'PlasticOrange', round_=True)
    cube('BroomHead', (0.10, 0.36, 0.07), (-6.05, -2.86, 0.06), 'PaintBlack', rot=(0, 0, 0.15), bev=0.01)


# =============================================================================================
# MAIN
# =============================================================================================
def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    build_shell()
    build_door_and_sign()
    build_floor_details()
    build_ceiling()
    build_windows()
    build_workbench()
    build_chests()
    build_tire_rack()
    build_engine_stand()
    build_engine_hoist()
    build_jacks()
    build_drums_and_bottles()
    build_compressor()
    build_wall_dressing()
    build_floor_clutter()

    # join everything
    bpy.ops.object.select_all(action='DESELECT')
    for o in PARTS:
        o.select_set(True)
    bpy.context.view_layer.objects.active = PARTS[0]
    bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = 'SM_Garage_Workshop'
    obj.data.name = 'SM_Garage_Workshop'
    # report bounds
    bb = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    mn = Vector((min(v.x for v in bb), min(v.y for v in bb), min(v.z for v in bb)))
    mx = Vector((max(v.x for v in bb), max(v.y for v in bb), max(v.z for v in bb)))
    tris = sum(len(p.vertices) - 2 for p in obj.data.polygons)
    mats = [m.name for m in obj.data.materials if m]
    print('GARAGE dims=(%.2f,%.2f,%.2f) min=(%.2f,%.2f,%.2f) max=(%.2f,%.2f,%.2f) tris=%d mats=%s' % (
        obj.dimensions.x, obj.dimensions.y, obj.dimensions.z, mn.x, mn.y, mn.z, mx.x, mx.y, mx.z, tris, ','.join(mats)))
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.ops.export_scene.fbx(
        filepath=OUT_FBX,
        use_selection=True,
        global_scale=1.0,
        apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_NONE',
        axis_forward='-Z',
        axis_up='Y',
        object_types={'MESH'},
        mesh_smooth_type='FACE',
        use_mesh_modifiers=True,
        bake_anim=False,
        add_leaf_bones=False,
        path_mode='AUTO',
        embed_textures=False,
    )
    print('GARAGE EXport -> ' + OUT_FBX)


if __name__ == '__main__':
    main()