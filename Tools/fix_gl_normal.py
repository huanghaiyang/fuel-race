"""Convert Poly Haven OpenGL normal maps (*_nor_gl_<res>.jpg) to the DirectX convention UE expects
(flip the green channel) and write them as *_nor_dx_<res>.jpg next to the source.

Run:  blender.exe --background --python Tools/fix_gl_normal.py
Stdlib + numpy (bundled with Blender); pixels are read/written raw through a Non-Color image so the
JPEG is never gamma-converted.
"""
import glob
import os
import bpy
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX_DIR = os.path.join(ROOT, 'RawAssets', 'PolyHaven', 'Textures')


def convert(src, dst):
    img = bpy.data.images.load(src)
    img.colorspace_settings.name = 'Non-Color'
    w, h = img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    px = buf.reshape(-1, 4)
    px[:, 1] = 1.0 - px[:, 1]          # green channel flip: OpenGL (+Y up) -> DirectX (+Y down)
    out = bpy.data.images.new('dx_tmp', w, h, alpha=False, float_buffer=False)
    out.colorspace_settings.name = 'Non-Color'
    out.pixels.foreach_set(px.reshape(-1))
    out.file_format = 'JPEG'
    out.filepath_raw = dst
    out.save()
    bpy.data.images.remove(out)
    bpy.data.images.remove(img)
    print('[FuelRace] nor_gl -> nor_dx: %s (%dx%d)' % (os.path.basename(dst), w, h))


def main():
    for src in sorted(glob.glob(os.path.join(TEX_DIR, '*_nor_gl_2k.jpg'))):
        dst = src.replace('_nor_gl_2k.jpg', '_nor_dx_2k.jpg')
        if os.path.exists(dst) and os.path.getsize(dst) > 1024:
            continue
        convert(src, dst)


if __name__ == '__main__':
    main()