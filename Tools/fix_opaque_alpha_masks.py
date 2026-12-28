"""P64: 修复 3 个 OPAQUE 单材质模型被“按亮度抠图”误伤的不透明蒙版（SM_FH_QuiverTree02 没有树干的根因）。

背景：P11 首版导入时给所有植物贴图按亮度生成了一张 `_alpha` 蒙版（暗像素=透明）。但 Poly Haven 的
`quiver_tree_02` / `didelta_spinosa` / `flower_gazania` 的材质本来都是 OPAQUE（Tools/ph_forge_models.json:
alpha_map=false、alpha_modes=["OPAQUE"]，glTF 的 doubleSided=true 只是薄片叶子要双面渲染，不需要镂空）。
按亮度抠图把这些不透明模型的深色区域（箭袋树的树干 UV 岛、花的深色叶/茎）当成“黑底”挖掉了：
P28 起 `CreateFHScatterComponent` 对“存在 _alpha 贴图”的槽一律走带 alpha 裁剪的 M_SinaiFoliage，
于是 QuiverTree02 整棵（单槽）都被裁剪 → 只剩顶上一团叶子、没有树干（树干 UV 区在蒙版里是纯黑）。

修法：这 3 张蒙版重写为全白（255 = 全不透明）——模型继续走双面镂空母材质（保住 doubleSided 的薄叶双面渲染），
但 OpacityMask 恒为 1，不再裁掉任何几何。重新导入 UE 用 Tools/import_opaque_alpha_masks.py。
之后要重跑 Tools/calibrate_fh_albedo.py 让 AlbedoGain 按完整贴图（含树干）重算。

Run: python Tools/fix_opaque_alpha_masks.py
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXDIR = os.path.join(ROOT, 'RawAssets', 'Textures', 'Sinai')
# 3 个 OPAQUE 单材质模型（manifest alpha_map=false）却带着旧亮度抠图蒙版的贴图
NAMES = [
    'T_FH_QuiverTree02_diff_alpha',
    'T_FH_DideltaSpinosa_diff_alpha',
    'T_FH_FlowerGazania_diff_alpha',
]


def main():
    for name in NAMES:
        dst = os.path.join(TEXDIR, name + '.png')
        im = Image.open(dst).convert('L')
        w, h = im.size
        arr = np.full((h, w), 255, dtype=np.uint8)
        Image.fromarray(arr, mode='L').save(dst)
        print('%-40s %dx%d -> 全白不透明蒙版' % (name, w, h))


if __name__ == '__main__':
    main()