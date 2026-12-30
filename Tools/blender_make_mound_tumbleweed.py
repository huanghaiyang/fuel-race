"""P86: procedurally author SM_FH_SandMound + SM_FH_Tumbleweed (FBX) and T_FH_SandMound diffuse/normal PNGs.
Run: D:\\blender\\blender.exe -b --python Tools/blender_make_mound_tumbleweed.py -- <out_fbx_dir> <out_tex_dir>
  * SM_FH_SandMound: 2.0m diameter x 0.24m dome (bottom-centre pivot, base at z=0), 32 segments x 10 rings, smooth normals.
  * SM_FH_Tumbleweed: ~1.0m diameter tangled twig ball (centre pivot), ico-sphere wireframe tubes + random chords, tan-brown.
  * T_FH_SandMound_diff/_N: 512px procedural sand grain tile (noise albedo + height-derived normal).
"""
import bpy, bmesh, math, os, sys, random
import numpy as np

argv = sys.argv
args = argv[argv.index('--') + 1:] if '--' in argv else ['.', '.']
out_fbx = os.path.abspath(args[0]); out_tex = os.path.abspath(args[1])
os.makedirs(out_fbx, exist_ok=True); os.makedirs(out_tex, exist_ok=True)


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_mat(name, color):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get('Principled BSDF')
    if bsdf:
        bsdf.inputs['Base Color'].default_value = (color[0], color[1], color[2], 1.0)
        if 'Roughness' in bsdf.inputs: bsdf.inputs['Roughness'].default_value = 0.92
    return m


def export_fbx(obj, path):
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, global_scale=1.0,
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_NONE',
                             axis_forward='-Y', axis_up='Z', mesh_smooth_type='FACE',
                             use_mesh_modifiers=True, add_leaf_bones=False)


def build_mound():
    reset()
    segs, rings = 40, 12
    rng = random.Random(8611)
    verts, faces, uvs = [], [], []
    # rings 1..rings: r goes 1.0 -> 0.0 (pole), z profile dome; add bottom cap ring at z=-0.015
    for ri in range(rings):
        r = 1.0 - ri / rings
        # mound profile: steep-ish skirt, soft rounded top
        h = 0.235 * (math.cos(r * math.pi * 0.5) ** 1.25) if r < 1.0 else 0.0
        for si in range(segs):
            a = 2 * math.pi * si / segs
            # irregular wind-blown outline: radius noise + slight asymmetry
            rn = 1.0 + 0.055 * math.sin(a * 3.0 + 0.7) + 0.035 * math.sin(a * 5.0 + 2.1) * r
            x = math.cos(a) * r * rn
            y = math.sin(a) * r * rn
            zr = h * (1.0 + 0.10 * math.sin(a * 4.0 + 1.3) * r)
            if ri == 0:
                zr = -0.012
            verts.append((x, y, zr))
            uvs.append((x * 0.5 + 0.5, y * 0.5 + 0.5))
    # center pole top
    top = len(verts); verts.append((0.0, 0.0, 0.235)); uvs.append((0.5, 0.5))
    for ri in range(rings - 1):
        for si in range(segs):
            a = ri * segs + si; b = ri * segs + (si + 1) % segs
            c = (ri + 1) * segs + si; d = (ri + 1) * segs + (si + 1) % segs
            faces.append((a, b, d, c))
    last = (rings - 1) * segs
    for si in range(segs):
        faces.append((last + si, last + (si + 1) % segs, top))
    me = bpy.data.meshes.new('SM_FH_SandMound')
    me.from_pydata(verts, [], faces)
    me.update()
    uvl = me.uv_layers.new(name='UVMap')
    for poly in me.polygons:
        for li in poly.loop_indices:
            uvl.data[li].uv = uvs[me.loops[li].vertex_index]
    ob = bpy.data.objects.new('SM_FH_SandMound', me)
    bpy.context.collection.objects.link(ob)
    ob.data.materials.append(make_mat('M_SandMound', (0.70, 0.55, 0.36)))
    for p in me.polygons: p.use_smooth = True
    export_fbx(ob, os.path.join(out_fbx, 'SM_FH_SandMound.fbx'))
    print('MOUND done verts=%d faces=%d' % (len(verts), len(faces)))


def add_tube(verts, faces, p0, p1, rad, sides=4):
    ax = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
    ln = math.sqrt(ax[0] ** 2 + ax[1] ** 2 + ax[2] ** 2)
    if ln < 1e-6: return
    ax = (ax[0] / ln, ax[1] / ln, ax[2] / ln)
    # arbitrary perpendicular
    ref = (0.0, 0.0, 1.0) if abs(ax[2]) < 0.9 else (1.0, 0.0, 0.0)
    u = (ax[1] * ref[2] - ax[2] * ref[1], ax[2] * ref[0] - ax[0] * ref[2], ax[0] * ref[1] - ax[1] * ref[0])
    ul = math.sqrt(u[0] ** 2 + u[1] ** 2 + u[2] ** 2)
    u = (u[0] / ul, u[1] / ul, u[2] / ul)
    v = (ax[1] * u[2] - ax[2] * u[1], ax[2] * u[0] - ax[0] * u[2], ax[0] * u[1] - ax[1] * u[0])
    base = len(verts)
    for p in (p0, p1):
        for k in range(sides):
            a = 2 * math.pi * k / sides
            verts.append((p[0] + (u[0] * math.cos(a) + v[0] * math.sin(a)) * rad,
                          p[1] + (u[1] * math.cos(a) + v[1] * math.sin(a)) * rad,
                          p[2] + (u[2] * math.cos(a) + v[2] * math.sin(a)) * rad))
    for k in range(sides):
        a = base + k; b = base + (k + 1) % sides
        faces.append((a, b, base + sides + (k + 1) % sides, base + sides + k))


def build_tumbleweed():
    reset()
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=2, radius=0.50)
    bm.verts.ensure_lookup_table()
    rng = random.Random(8642)
    # jitter vertices on sphere shell
    for v in bm.verts:
        p = v.co
        n = p.normalized() if p.length > 1e-6 else p
        r = 0.50 * rng.uniform(0.90, 1.10)
        v.co = n * r
    edges = [(e.verts[0].co.copy(), e.verts[1].co.copy()) for e in bm.edges]
    bm.free()
    verts, faces = [], []
    for a, b in edges:
        add_tube(verts, faces, tuple(a), tuple(b), rng.uniform(0.0055, 0.0085), sides=4)
    # extra random chords/arcs through the ball (dense tangle like a dried Russian thistle)
    for _ in range(55):
        # pick two random points near the shell, connect with a slightly bowed 2-segment twig
        def rp():
            z = rng.uniform(-0.92, 0.92); a = rng.uniform(0, 2 * math.pi); rr = math.sqrt(max(0.0, 1 - z * z)) * 0.50 * rng.uniform(0.55, 1.03)
            return (math.cos(a) * rr, math.sin(a) * rr, z * 0.50)
        q0, q1 = rp(), rp()
        mid = ((q0[0] + q1[0]) * 0.5 + rng.uniform(-0.12, 0.12),
               (q0[1] + q1[1]) * 0.5 + rng.uniform(-0.12, 0.12),
               (q0[2] + q1[2]) * 0.5 + rng.uniform(-0.12, 0.12))
        rad = rng.uniform(0.0045, 0.0070)
        add_tube(verts, faces, q0, mid, rad, sides=4)
        add_tube(verts, faces, mid, q1, rad * 0.85, sides=4)
    me = bpy.data.meshes.new('SM_FH_Tumbleweed')
    me.from_pydata(verts, [], faces)
    me.update()
    ob = bpy.data.objects.new('SM_FH_Tumbleweed', me)
    bpy.context.collection.objects.link(ob)
    ob.data.materials.append(make_mat('M_Tumbleweed', (0.36, 0.27, 0.15)))
    for p in me.polygons: p.use_smooth = True
    export_fbx(ob, os.path.join(out_fbx, 'SM_FH_Tumbleweed.fbx'))
    print('TUMBLEWEED done verts=%d faces=%d' % (len(verts), len(faces)))


def save_png(path, arr):
    # arr HxWx3 float 0..1 -> 8-bit PNG via Blender image API (sRGB)
    h, w, _ = arr.shape
    img = bpy.data.images.new('tmp', width=w, height=h, alpha=True)
    rgba = np.ones((h, w, 4), dtype=np.float32)
    rgba[:, :, :3] = np.clip(arr, 0, 1)
    img.pixels.foreach_set(rgba.ravel())
    img.filepath_raw = path
    img.file_format = 'PNG'
    img.save()
    bpy.data.images.remove(img)


def gen_sand_tex():
    n = 512
    rng = np.random.default_rng(8613)
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / n
    # layered value noise by upsampled random grids
    def noise(cells, seed):
        r = np.random.default_rng(seed)
        g = r.random((cells + 1, cells + 1)).astype(np.float32)
        gx = xx * cells; gy = yy * cells
        x0 = gx.astype(int); y0 = gy.astype(int)
        fx = gx - x0; fy = gy - y0
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy)
        a = g[y0, x0]; b = g[y0, x0 + 1]; c = g[y0 + 1, x0]; d = g[y0 + 1, x0 + 1]
        return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy
    # tileable-ish: use wrapped coords by blending; simple multi-scale noise is fine for subtle grain
    hgt = (0.45 * noise(8, 1) + 0.30 * noise(24, 2) + 0.18 * noise(64, 3) + 0.07 * noise(160, 4))
    ripple = 0.5 + 0.5 * np.sin((xx * 14.0 + 0.55 * np.sin(yy * 7.0)) * 2 * math.pi)
    hgt = np.clip(0.72 * hgt + 0.28 * ripple, 0, 1)
    base = np.array([0.74, 0.59, 0.40], dtype=np.float32)
    dark = np.array([0.52, 0.39, 0.25], dtype=np.float32)
    k = (hgt - 0.5)[:, :, None] * 0.9 + 0.5
    col = np.clip(dark[None, None, :] * (1 - k) + base[None, None, :] * k, 0, 1)
    save_png(os.path.join(out_tex, 'T_FH_SandMound_diff.png'), col)
    # normal from height gradient
    dx = np.roll(hgt, -1, axis=1) - np.roll(hgt, 1, axis=1)
    dy = np.roll(hgt, -1, axis=0) - np.roll(hgt, 1, axis=0)
    strength = 5.0
    nx = -dx * strength; ny = -dy * strength; nz = np.ones_like(hgt)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz)
    nrm = np.stack([nx / ln * 0.5 + 0.5, ny / ln * 0.5 + 0.5, nz / ln * 0.5 + 0.5], axis=-1)
    save_png(os.path.join(out_tex, 'T_FH_SandMound_N.png'), nrm)
    print('SAND TEX done')


build_mound()
build_tumbleweed()
gen_sand_tex()
print('ALL ASSETS DONE ->', out_fbx, out_tex)
