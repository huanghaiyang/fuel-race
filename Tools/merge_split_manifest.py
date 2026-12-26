"""P27 (item 13): merge the multi-specimen glb split results into Tools/ph_forge_models.json.

Reads  .tmp/pf/convert_report.json  (written by ArtSource/Blender/ph_forge_gltf2fbx.py; split parents look like
                                     {id, split: True, n, splits: [{mesh, dims_blender_xyz_m, tris, materials, ...}]})
        Tools/ph_forge_models.json  (the UE import manifest)
Writes Tools/ph_forge_models.json   (idempotent):
  * parent rec gets "split_meshes": ["SM_FH_<Name>V1", ...]  -> import_ph_forge_models.py skips the old welded mesh
  * one extra rec per specimen variant:
        id      = <parent id>__v<k>
        mesh    = SM_FH_<Name>V<k>
        split_of= <parent id>
        texs    = []               (variants re-use the parent atlas: T_FH_<Parent>_diff / _N / _arm / _alpha)
        tex_count / alpha_map / alpha_tex / mats / kind  copied from the parent

Run: python -I Tools/merge_split_manifest.py
"""
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')
REPORT = os.path.join(ROOT, '.tmp', 'pf', 'convert_report.json')


def main():
    man = json.load(open(MANIFEST, 'r', encoding='utf-8'))
    rep = json.load(open(REPORT, 'r', encoding='utf-8'))
    by_id = {r['id']: r for r in man}

    # drop previous variant recs (idempotent re-run)
    base = [r for r in man if not r.get('split_of')]
    for r in base:
        r.pop('split_meshes', None)

    added = 0
    parents = 0
    for rr in rep:
        if not rr.get('split'):
            continue
        pid = rr['id']
        p = by_id.get(pid)
        if not p or p.get('kind') == 'item':
            continue
        base.remove(p)
        splits = rr.get('splits') or []
        vnames = []
        new_recs = []
        for k, s in enumerate(splits, 1):
            d = s['dims_blender_xyz_m']  # [X width, Y depth, Z height] metres
            vnames.append(s['mesh'])
            vr = {
                'id': '%s__v%d' % (pid, k),
                'res': p.get('res', '2k'),
                'kind': p['kind'],
                'mesh': s['mesh'],
                'split_of': pid,
                'tex': p['tex'],
                'tex_count': p.get('tex_count', 1),
                'texs': [],
                'mats': p.get('mats', []),
                'tris': s['tris'],
                'width_m': round(d[0], 3),
                'height_m': round(d[2], 3),
                'depth_m': round(d[1], 3),
                'alpha_modes': p.get('alpha_modes', []),
                'alpha_map': p.get('alpha_map', False),
                'alpha_tex': p.get('alpha_tex', ''),
                'gltf': p.get('gltf', ''),
                'src_node': s.get('src_node', ''),
            }
            new_recs.append(vr)
        p['split_meshes'] = vnames
        base.append(p)
        base.extend(new_recs)
        parents += 1
        added += len(new_recs)
        print('SPLIT %-26s -> %d variants (parent mesh %s skipped on import)' % (pid, len(new_recs), p['mesh']))

    json.dump(base, open(MANIFEST, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print('merged: parents=%d variants=%d total recs=%d' % (parents, added, len(base)))


if __name__ == '__main__':
    main()