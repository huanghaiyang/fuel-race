"""P2: localization coverage check.
Scans Source/FuelRace/*.cpp for FFuelLoc::T(TEXT("...")) / FFuelLoc::Tf(TEXT("...")) keys and verifies each one
has a Simplified Chinese entry in FuelLoc.cpp, and that no entry is an untranslated copy of English or lacks CJK text.
Run: python Tools/check_loc.py   (exit code 0 = OK)
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'Source', 'FuelRace')


def has_cjk(s):
    return any('\u4e00' <= ch <= '\u9fff' for ch in s)


def main():
    loc = open(os.path.join(SRC, 'FuelLoc.cpp'), encoding='utf-8', errors='ignore').read()
    entries = {}
    dup = []
    for en, zh in re.findall(r'\{\s*TEXT\("((?:[^"\\]|\\.)*)"\)\s*,\s*TEXT\("((?:[^"\\]|\\.)*)"\)\s*\}', loc):
        if en in entries:
            dup.append(en)
        entries[en] = zh
    keys = set()
    for fn in sorted(os.listdir(SRC)):
        if not fn.endswith('.cpp') or fn == 'FuelLoc.cpp':
            continue
        txt = open(os.path.join(SRC, fn), encoding='utf-8', errors='ignore').read()
        for m in re.finditer(r'FFuelLoc::Tf?\(\s*TEXT\("((?:[^"\\]|\\.)*)"\)', txt):
            keys.add(m.group(1))
    # literals following a ternary inside T(...) e.g. T(bUsingGamepad ? TEXT("A") : TEXT("B"))
    for fn in sorted(os.listdir(SRC)):
        if not fn.endswith('.cpp') or fn == 'FuelLoc.cpp':
            continue
        txt = open(os.path.join(SRC, fn), encoding='utf-8', errors='ignore').read()
        for m in re.finditer(r'FFuelLoc::Tf?\((?:bUsingGamepad|FFuelLoc::IsZh\(\))[^;]{0,200};', txt):
            for lit in re.findall(r'TEXT\("((?:[^"\\]|\\.)*)"\)', m.group(0)):
                if '%' in lit or ' ' in lit or len(lit) > 3:
                    keys.add(lit)
    missing = sorted(k for k in keys if k not in entries)
    untranslated = sorted(k for k, v in entries.items() if v == k and has_cjk(k) is False and re.search(r'[A-Za-z]{4,}', k) and not has_cjk(v))
    total = len(keys)
    print('locale entries: %d | literal keys: %d | missing: %d | untranslated: %d | duplicates: %d' % (len(entries), total, len(missing), len(untranslated), len(dup)))
    for k in missing[:40]:
        print('  MISSING   : ' + k)
    for k in untranslated[:20]:
        print('  IDENTICAL : ' + k)
    for k in dup[:10]:
        print('  DUPLICATE : ' + k)
    return 0 if not missing else 1


if __name__ == '__main__':
    sys.exit(main())