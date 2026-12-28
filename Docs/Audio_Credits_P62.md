# P62 音频素材来源与许可（Audio Credits）

本文件记录 `RawAssets/Audio/*.wav`（48 kHz / 16-bit PCM）全部 46 个音频素材的来源、许可与二次处理方式；
统一后处理脚本为 `ArtSource/Audio/build_audio_p62.py`（可重复执行，输入位于 `.tmp/pf/p62/`）。

## 1. 工具生成（text_to_audio_plus，一次性生成、无版权限制）

| 最终资产 | 生成源 | 生成链接 |
|---|---|---|
| SFX_Engine_Idle | gen_idle.wav | https://aka.doubaocdn.com/s/qHgYiiz6ZU |
| SFX_Engine_Low / SFX_Engine | gen_low.wav | https://aka.doubaocdn.com/s/VQGYpADAau |
| SFX_Engine_Mid | gen_mid.wav | https://aka.doubaocdn.com/s/TiGvOqn8kA |
| SFX_Engine_High | gen_high.wav | https://aka.doubaocdn.com/s/2WIIWUMk0E |
| SFX_Engine_Start | gen_start.wav | https://aka.doubaocdn.com/s/2VGLUFcvEM |
| SFX_Boost | gen_boost.wav | https://aka.doubaocdn.com/s/UphnLuJOED |
| SFX_BoostStart | gen_booststart.wav | https://aka.doubaocdn.com/s/f6PokGqW1j |
| SFX_GearShift | gen_gearshift.wav | https://aka.doubaocdn.com/s/jcmcZdhQyC |
| SFX_Exhaust_Pop | gen_exhaustpop.wav | https://aka.doubaocdn.com/s/DcACVIV3GJ |
| SFX_Tire_Sand | gen_tire_sand.wav | https://aka.doubaocdn.com/s/krn0AtitY0 |
| SFX_Tire_Gravel | gen_tire_gravel.wav | https://aka.doubaocdn.com/s/BTD5gUVIqB |
| SFX_Tire_Road | gen_tire_road.wav | https://aka.doubaocdn.com/s/tlQQFfRFii |
| SFX_Tire_Rock | gen_tire_rock.wav | https://aka.doubaocdn.com/s/TgDwVeBzxl |
| SFX_Skid | gen_skid.wav | https://aka.doubaocdn.com/s/rFD5xUD91O |
| SFX_Gravel_Spray | gen_spray.wav | https://aka.doubaocdn.com/s/LTFiaGazJi |
| SFX_Landing | gen_landing.wav | https://aka.doubaocdn.com/s/CbVPOlkSMX |
| SFX_Suspension | gen_suspension.wav | https://aka.doubaocdn.com/s/NdHeS7EzAM |
| SFX_Collision_Heavy | gen_collision_heavy.wav | https://aka.doubaocdn.com/s/VHQEDhuX9v |
| SFX_Collision_Light | gen_collision_light.wav | https://aka.doubaocdn.com/s/QI6UVvsP4N |
| SFX_Prop_Hit | gen_prop_hit.wav | https://aka.doubaocdn.com/s/I80Uf45MIN |
| SFX_Crush | gen_crush.wav | https://aka.doubaocdn.com/s/dUlIV5UNUA |
| SFX_Wind | gen_wind_fast.wav | https://aka.doubaocdn.com/s/D4xkJPD9Kp |
| AMB_Desert_Wind | gen_amb_desert.wav | https://aka.doubaocdn.com/s/0r8RrCjUIA |
| AMB_Sandstorm | gen_amb_sandstorm.wav | https://aka.doubaocdn.com/s/NmeqKIAFIL |
| AMB_Rain | gen_amb_rain.wav | https://aka.doubaocdn.com/s/W9BgXxmjdz |
| AMB_Tornado | gen_amb_tornado.wav | https://aka.doubaocdn.com/s/YL2hUVu0Na |
| SFX_Thunder | gen_thunder_close.wav | https://aka.doubaocdn.com/s/vLTM5I2DqZ |
| SFX_Thunder_Far | gen_thunder_far.wav | https://aka.doubaocdn.com/s/lFdNVyFuka |

后处理：44.1 kHz 立体声 → 48 kHz、按 RMS 包络裁首尾淡入淡出、循环素材尾/头等功率交叉淡化（车辆/引擎 0.8s，环境 1.5s，氮气 0.4s 等）、
去直流、响度归一（循环 RMS≈0.15–0.20，一次性音效峰值 0.82–0.94，tanh 软限幅）。

## 2. 开源录音（CC0 1.0 Public Domain）

| 最终资产 | 源文件 | 作者 / 出处 | 处理 |
|---|---|---|---|
| SFX_Engine_Grit | loop_1_0.wav | domasx2，《Racing car engine sound loops》，OpenGameArt（CC0）https://opengameart.org/content/racing-car-engine-sound-loops | 真实汽车引擎录音截段 0.62s，重采样 48 kHz、首尾 0.08s 交叉淡化 + 响度归一，按转速 0.72–1.5 倍变调叠加到 4 层生成引擎声上，提供真实燃烧颗粒质感 |

候选但未采用（未进入 RawAssets / Content）：OpenGameArt rubberduck《75 CC0 breaking / falling / hit SFX》（CC0，https://opengameart.org/content/75-cc0-breaking-falling-hit-sfx）——
75 个 OGG 已下载到 `.tmp/pf/p62/dl/breaking/`，因最终碰撞/碾压音采用工具生成素材（与整体质感更统一），本版未使用。

## 3. 合成音效（本仓库脚本 numpy 合成，无第三方素材）

由 `ArtSource/Audio/build_audio_p62.py` 的 `build_synth()` 生成（正弦/谐波 + 指数包络 + 带通噪声 + 简易梳状混响 + 软限幅）：

- 菜单 UI：SFX_UIMove、SFX_UISlider、SFX_UIConfirm、SFX_UIBack、SFX_UIBump、SFX_UIOpen、SFX_UIPurchase
- 赛事提示：SFX_Countdown_Beep、SFX_Countdown_Go、SFX_Checkpoint、SFX_Finish、SFX_WrongWay、SFX_Reward、SFX_NewBest、SFX_BoostPickup、SFX_FuelPickup

## 4. 资产清单（46 个，导入到 /Game/FuelRace/Audio）

- 循环（Import 后 looping=True，17 个）：SFX_Engine（兼容旧名）、SFX_Engine_Idle/Low/Mid/High/Grit、SFX_Wind、SFX_Boost、SFX_Skid、SFX_Tire_Sand/Gravel/Road/Rock、AMB_Desert_Wind、AMB_Sandstorm、AMB_Rain、AMB_Tornado
- 一次性（29 个）：SFX_Engine_Start、SFX_BoostStart、SFX_GearShift、SFX_Exhaust_Pop、SFX_Gravel_Spray、SFX_Landing、SFX_Suspension、SFX_Collision_Heavy、SFX_Collision_Light、SFX_Prop_Hit、SFX_Crush、SFX_Thunder、SFX_Thunder_Far、SFX_Countdown_Beep、SFX_Countdown_Go、SFX_Checkpoint、SFX_Finish、SFX_WrongWay、SFX_Reward、SFX_NewBest、SFX_BoostPickup、SFX_FuelPickup、SFX_UIMove、SFX_UISlider、SFX_UIConfirm、SFX_UIBack、SFX_UIBump、SFX_UIOpen、SFX_UIPurchase

导入命令（编辑器可执行 Python）：

```
UnrealEditor.exe D:\sgames\fuel-race\FuelRace.uproject -ExecutePythonScript=D:/sgames/fuel-race/Tools/import_audio.py -unattended -nosplash
```