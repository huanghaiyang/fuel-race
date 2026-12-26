"""P27 (item 13): rewrite the scatter catalogue rows in Source/FuelRace/FuelSinaiScatterDefs.h so every
multi-specimen glb that was split by ArtSource/Blender/ph_forge_gltf2fbx.py (+ Tools/merge_split_manifest.py)
contributes one table row per variant (SM_FH_<Name>V<k>) instead of a single welded mega-mesh row.

Rules
  * W/H/D   <- variant bbox from Tools/ph_forge_models.json (width_m / height_m / depth_m)
  * Weight  <- parent Weight / N
  * MinSc / MaxSc <- parent range * boost,  boost = clamp(parent_H / variant_H, 1, 4)  -> a small specimen is
               scaled up to the world stature the parent row intended, large specimens keep the parent range
  * Sink / CullCm / TexCount / bFoliage copied from the parent row
  * TexBase = TEXT("T_FH_<ParentShort>_diff")  (variant FBX re-uses the parent atlas: _diff / _N / _arm / _alpha)

The original parent row is kept as a commented line (`// P27-SPLIT-PARENT {...}`) right above the variant block,
which makes the script idempotent: a re-run re-parses that line and rewrites the block.
Run: python -I Tools/gen_split_scatter_defs.py
"""
import json
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, 'Tools', 'ph_forge_models.json')
HEADER = os.path.join(ROOT, 'Source', 'FuelRace', 'FuelSinaiScatterDefs.h')

ROW_BODY = (
    r'\{\s*TEXT\("(?P<mesh>SM_FH_[A-Za-z0-9]+)"\),\s*'
    r'(?P<W>[-\d.]+)f,\s*(?P<H>[-\d.]+)f,\s*(?P<D>[-\d.]+)f,\s*'
    r'(?P<Weight>[-\d.]+)f,\s*(?P<MinSc>[-\d.]+)f,\s*(?P<MaxSc>[-\d.]+)f,\s*'
    r'(?P<Sink>[-\d.]+)f,\s*(?P<Cull>[-\d.]+)f,\s*(?P<TexCount>\d+),\s*(?P<Fol>true|false)\s*'
    r'(?:,\s*TEXT\("[^"]*"\)\s*)?\}\s*(?P<tail>,.*)?$'
)
ROW_RE = re.compile(r'^(?P<ind>\s*)(?P<body>' + ROW_BODY + r')')
CMT_RE = re.compile(r'^(?P<ind>\s*)//\s*P27-SPLIT-PARENT\s+(?P<body>' + ROW_BODY + r')')
PARENT_TAG = '// P27-SPLIT-PARENT '


def variant_lines(ind, m, vs):
    p = float
    pH = p(m.group('H'))
    pMin, pMax = p(m.group('MinSc')), p(m.group('MaxSc'))
    cull, sink = p(m.group('Cull')), p(m.group('Sink'))
    tex_count, fol = int(m.group('TexCount')), m.group('Fol')
    mesh = m.group('mesh')
    parent_short = mesh[6:]
    tex_base = 'T_FH_%s_diff' % parent_short
    n = max(1, len(vs))
    outp = []
    for v in vs:
        vh = max(1e-3, v['height_m'])
        boost = max(1.0, min(4.0, pH / vh))
        outp.append('%s{ TEXT("%s"), %.2ff, %.2ff, %.2ff, %.4ff, %.2ff, %.2ff, %.2ff, %.1ff, %d, %s, TEXT("%s") },' % (
            ind, v['mesh'], v['width_m'], v['height_m'], v['depth_m'],
            p(m.group('Weight')) / n, pMin * boost, pMax * boost, sink, cull, tex_count, fol, tex_base))
    return outp


def main():
    man = json.load(open(MANIFEST, 'r', encoding='utf-8'))
    parents = {r['mesh']: r for r in man if r.get('split_meshes')}
    variants_of = {}
    for r in man:
        if r.get('split_of'):
            for pm in parents.values():
                if pm['id'] == r['split_of']:
                    variants_of.setdefault(pm['mesh'], []).append(r)
    variant_meshes = set(r['mesh'] for rs in variants_of.values() for r in rs)

    lines = open(HEADER, 'r', encoding='utf-8').read().split('\n')
    out = []
    done = set()
    i = 0
    total_v = 0
    while i < len(lines):
        ln = lines[i]
        m = CMT_RE.match(ln.strip()) if ln.lstrip().startswith('//') else None
        if m:
            mesh = m.group('mesh')
            if mesh in parents:
                ind = re.match(r'^[ \t]*', ln).group(0)
                vs = variants_of[mesh]
                out.append('%s%s%s' % (ind, PARENT_TAG, m.group('body').rstrip().rstrip(',')))
                out.extend(variant_lines(ind, m, vs))
                done.add(mesh)
                total_v += len(vs)
            i += 1
            # skip the previously generated variant block + the old header comment
            while i < len(lines):
                s = lines[i].strip()
                if s.startswith('// P27:') and 'single-specimen variants' in s:
                    i += 1
                    continue
                m2 = ROW_RE.match(lines[i])
                if m2 and m2.group('mesh') in variant_meshes:
                    i += 1
                    continue
                break
            continue
        m = ROW_RE.match(ln)
        if m and m.group('mesh') in parents:
            mesh = m.group('mesh')
            ind = m.group('ind')
            vs = variants_of[mesh]
            out.append('%s%s%s' % (ind, PARENT_TAG, m.group('body').rstrip().rstrip(',')))
            out.extend(variant_lines(ind, m, vs))
            done.add(mesh)
            total_v += len(vs)
            i += 1
            continue
        out.append(ln)
        i += 1

    open(HEADER, 'w', encoding='utf-8').write('\n'.join(out))
    missing = [pm for pm in parents if pm not in done]
    print('expanded %d parents -> %d variant rows; parents not found in header: %s' % (len(done), total_v, missing))


if __name__ == '__main__':
    main()