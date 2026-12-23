"""Scan PolyForge-downloaded Poly Haven glTF models: dims / tris / materials / alpha modes.
Run: D:\\ProgramData\\anaconda3\\python.exe -I Tools/scan_ph_forge_gltf.py
Writes .tmp/pf/model_scan.json + prints a table.
"""
import json, os, glob, sys

LIB = r'D:\sgames\assets-all\library\polyhaven\models'
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), '.tmp', 'pf', 'model_scan.json')

def mat4_bbox(g):
    """Accessor min/max is in mesh-local space; node transforms may scale/rotate. Use accessor min/max of POSITION
    combined with node matrix translation/scale (Poly Haven models are usually identity-ish)."""
    out = []
    for n in g.get('nodes', []):
        if 'mesh' not in n:
            continue
        m = n.get('matrix')
        s = n.get('scale', [1, 1, 1])
        t = n.get('translation', [0, 0, 0])
        r = n.get('rotation', [0, 0, 0, 1])
        mesh = g['meshes'][n['mesh']]
        for p in mesh['primitives']:
            acc = g['accessors'][p['attributes']['POSITION']]
            mn, mx = acc.get('min'), acc.get('max')
            if not mn:
                continue
            # assume no rotation for bbox extents (report approx)
            out.append((mn, mx, s, t, n.get('name', ''), mesh.get('name', '')))
    return out

rows = []
for gf in sorted(glob.glob(os.path.join(LIB, '*', '*_gltf', '*.gltf'))):
    aid = os.path.basename(os.path.dirname(os.path.dirname(gf)))
    if aid == 'ArmChair_01':
        continue
    g = json.load(open(gf, 'r', encoding='utf-8'))
    tris = 0
    verts = 0
    bmin = [1e9] * 3
    bmax = [-1e9] * 3
    for m in g.get('meshes', []):
        for p in m['primitives']:
            pos = g['accessors'][p['attributes']['POSITION']]
            verts += pos['count']
            if 'indices' in p:
                tris += g['accessors'][p['indices']]['count'] // 3
            else:
                tris += pos['count'] // 3
            if pos.get('min') and pos.get('max'):
                for k in range(3):
                    bmin[k] = min(bmin[k], pos['min'][k])
                    bmax[k] = max(bmax[k], pos['max'][k])
    mats = []
    for m in g.get('materials', []):
        mats.append({'name': m.get('name', ''), 'alphaMode': m.get('alphaMode', 'OPAQUE'),
                     'doubleSided': m.get('doubleSided', False),
                     'alphaCutoff': m.get('alphaCutoff'),
                     'hasBaseTex': 'baseColorTexture' in m.get('pbrMetallicRoughness', {})})
    imgs = [os.path.basename(i.get('uri', '')) for i in g.get('images', [])]
    nodes = [n.get('name', '') for n in g.get('nodes', []) if 'mesh' in n]
    # glTF is Y-up, metres: width X, height Y, depth Z
    dims = [round(bmax[k] - bmin[k], 3) for k in range(3)]
    rows.append({'id': aid, 'gltf': os.path.basename(gf), 'nodes': nodes, 'mesh_objs': len(nodes),
                 'tris': tris, 'verts': verts, 'dims_gltf_XYZ_m': dims, 'bmin': bmin, 'bmax': bmax,
                 'materials': mats, 'images': imgs,
                 'has_alpha': any(m['alphaMode'] != 'OPAQUE' for m in mats),
                 'double_sided': any(m['doubleSided'] for m in mats)})

os.makedirs(os.path.dirname(OUT), exist_ok=True)
json.dump(rows, open(OUT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('%-30s %4s %8s %-24s %-22s %-6s %-5s %s' % ('id', 'objs', 'tris', 'dims XxYxZ (m)', 'alpha', '2side', 'mats', 'images'))
for r in rows:
    print('%-30s %4d %8d %-24s %-22s %-6s %-5s %s' % (
        r['id'], r['mesh_objs'], r['tris'],
        '%.2f x %.2f x %.2f' % tuple(r['dims_gltf_XYZ_m']),
        ','.join(sorted(set(m['alphaMode'] for m in r['materials']))),
        str(r['double_sided']), len(r['materials']), ','.join(r['images'])[:70]))
print('TOTAL', len(rows))