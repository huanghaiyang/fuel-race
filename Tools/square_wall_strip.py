"""Some Poly Haven wall sets ship as a 4:1 strip (e.g. beige_wall_002: 2048x512 = 3.0 m x 0.75 m physical tile).
The building meshes use a square 3 m box-UV grid, so stack the strip 4x vertically into a square 2048x2048 tile
(iso-texel density, no material-side UV hack needed).

Run:  blender.exe --background --python Tools/square_wall_strip.py
Idempotent: images that are already square are skipped; raw pixels go through a Non-Color image so nothing is gamma-shifted.
"""
import os
import bpy
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX_DIR = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')
STRIP_IDS = ['beige_wall_002']


def square_strip(path):
    img = bpy.data.images.load(path)
    img.colorspace_settings.name = 'Non-Color'
    w, h = img.size
    if h * 4 != w:
        bpy.data.images.remove(img)
        return False
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    px = buf.reshape(h, w, 4)           # Blender rows are bottom-up; tiling vertically is order independent
    sq = np.tile(px, (4, 1, 1))          # 4 * h == w -> square w x w
    out = bpy.data.images.new('sq_tmp', w, w, alpha=False, float_buffer=False)
    out.colorspace_settings.name = 'Non-Color'
    out.pixels.foreach_set(sq.reshape(-1))
    out.file_format = 'JPEG'
    out.filepath_raw = path
    out.save()
    bpy.data.images.remove(out)
    bpy.data.images.remove(img)
    print('[FuelRace] strip -> square: %s (%dx%d)' % (os.path.basename(path), w, w))
    return True


def main():
    for tid in STRIP_IDS:
        for suffix in ('diff', 'nor_dx', 'rough', 'ao'):
            fp = os.path.join(TEX_DIR, '%s_%s_2k.jpg' % (tid, suffix))
            if os.path.exists(fp):
                square_strip(fp)


if __name__ == '__main__':
    main()