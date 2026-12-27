"""P46: 给 M_SinaiGround / M_SinaiFoliage 补上 Nanite 材质用途标记并重存。

背景：r.Nanite.ProjectEnabled=True 之后，开着 Nanite 的 SM_FH_* 散布网格（岩石/植物/树）
引用了这两个材质母版（运行时按 MID 覆盖参数）。母版缺 MATUSAGE_Nanite 时引擎日志会报
"missing usage flag Nanite! Default Material will be used in game." 并回退默认材质，
所以必须把 usage flag 补上并保存。

运行：
  UnrealEditor-Cmd.exe FuelRace.uproject -run=pythonscript -script=Tools/fix_nanite_material_usage.py -unattended -nosplash
"""
import unreal

BASE = '/Game/FuelRace/Materials'
MATS = ['M_SinaiGround', 'M_SinaiFoliage']


def log(s):
    unreal.log('[FR-NANITEUSAGE] ' + str(s))


def main():
    mel = unreal.MaterialEditingLibrary
    ok = 0
    for n in MATS:
        path = BASE + '/' + n
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if not mat:
            log('MISSING ' + path)
            continue
        try:
            # 设置前先看是否已带该标记
            has_flag = False
            try:
                has_flag = bool(mel.get_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE))
            except Exception:
                has_flag = False
            if not has_flag:
                mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE)
            # 重新编译并保存
            try:
                mel.recompile_material(mat)
            except Exception:
                pass
            saved = unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)
            log('OK %s had=%s saved=%s' % (n, has_flag, saved))
            ok += 1
        except Exception as e:
            log('FAIL %s: %s' % (n, e))
    log('=== done ok=%d ===' % ok)


main()