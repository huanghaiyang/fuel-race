# FUEL: AFTERBURN — 资产清单与生产管线

所有游戏资产（模型、贴图、材质、音频）均由本工程脚本在本地程序化生成，**未使用任何第三方付费/免费素材包**，也未从原作《Fuel》提取任何资源。

## 1. 生产流程总览

```
ArtSource/Blender/*.py   ──(Blender 5.2.2 --background --python)──►  RawAssets/
   build_vehicles.py  → RawAssets/Meshes/SM_{DuneReaper,RidgeBreaker,SandViper,Wheel_Dune,Wheel_Ridge,Wheel_Viper}.fbx
   build_world.py     → RawAssets/Meshes/SM_{Rock_01..05,Cactus,Pine,DeadTree,Scrub,Arch_01,Container,Observatory,RadioTower,WindTurbine,Refuel,StartGate,FlarePylon,FuelCache,Billboard_01..03}.fbx
   gen_textures.py    → RawAssets/Textures/T_{TerrainDetail,TrackDetail,Noise}.png   (numpy + 自写 PNG 编码)
   gen_audio.py       → RawAssets/Audio/SFX_*.wav                                    (numpy + wave)
                                   │
Tools/import_assets.py             ▼ (UnrealEditor-Cmd -run=pythonscript)
   FBX → /Game/FuelRace/Meshes/*   (Interchange 导入，米→厘米 ×100，X 前向 / Y 右向 / Z 上向)
   PNG → /Game/FuelRace/Textures/*
   材质 → /Game/FuelRace/Materials/{M_FuelParam, M_FuelParticle, M_Terrain, M_Track}
   WAV → /Game/FuelRace/Audio/*    (Engine/Wind/Boost 设置 looping)
   地图 → /Game/FuelRace/Maps/PrimeRidge
                                   │
Source/FuelRace/*.cpp              ▼ (UE 5.9 C++ 运行时加载 /Game/FuelRace/...)
   运行时按槽名创建动态材质实例（MID）上色、程序化组装地形/赛道/粒子/天气/地标实例
```

- 固定工具链入口：`Tools/Env.ps1`（把 TEMP/TMP/PIP_CACHE/UE DDC/Blender 用户目录/Python 缓存全部重定向到工程内目录，**不向 C 盘写入任何资源或临时文件**；并导出 `UE_EDITOR_CMD`、`UE_BUILD_BAT`、`RUNUAT`、`BLENDER`、`BLENDER_PY`、`UE_SDKS_ROOT`）。
- 重跑命令（PowerShell）：
  - 资产生成：`& $env:BLENDER --background --python ArtSource\Blender\build_vehicles.py`（约 105 s）、`build_world.py`（约 142 s）；贴图/音频用 `& $env:BLENDER_PY ArtSource\Blender\gen_textures.py` / `gen_audio.py`。
  - 导入：`& $env:UE_EDITOR_CMD D:\sgames\fuel-race\FuelRace.uproject -run=pythonscript -script=Tools\import_assets.py -unattended -nosplash -nopause -nosound -log`（约 47–107 s，幂等；不要加 `-AllowCommandletRendering`）。

## 2. 3D 模型（27 个 FBX → `/Game/FuelRace/Meshes/`）

### 2.1 车辆（6 个，高精度硬表面建模，含倒角、分缝、灯组、进气、防滚架/备胎/尾翼等细节）

| 资产 | 说明 | 关键尺寸（UE 内，米） |
| --- | --- | --- |
| SM_DuneReaper | 橙色 Baja 奖杯卡车（双排座皮卡体、防滚架、车顶灯排、天线、备胎架） | 4.60 × 2.44 × 2.65 |
| SM_RidgeBreaker | 拉力四驱 4×4（硬顶越野车体、行李架、探照灯组、外挂备胎） | 约 4.7 × 2.2 × 2.3 |
| SM_SandViper | 中置引擎沙地 Buggy（管阵车身、大尾翼、外露引擎） | 约 4.3 × 2.1 × 1.9 |
| SM_Wheel_Dune / SM_Wheel_Ridge / SM_Wheel_Viper | 对应车型的越野轮（带胎纹块、轮辋、辐条、轮毂），轴心在原点，轴沿 Y | 直径 0.92–1.00 |

- 车身模型：厘米级导入，原点位于轮心平面（z=0），+X 为车头方向，轮轴沿 Y；每车 4 个车轮独立网格组件 + 氮气火焰网格 + 车灯发光材质槽。
- 材质槽（导入后名称小写）：`paint, trim, chrome, glass, headlight, tail, rubber, accent, decal, under, black, carbon, cage` 等；`AFuelVehicle::ApplyAppearance` 按槽名创建 MID 并赋予车漆/涂装色、玻璃、灯、橡胶、金属等参数。
- 涂装配色由 `M_FuelParam` 参数（BaseColor / Metallic / Roughness / EmissiveColor / EmissiveStrength）驱动，无需额外贴图。

### 2.2 世界地标与道具（21 个）

| 类别 | 资产 |
| --- | --- |
| 岩石地貌 | SM_Rock_01 ~ SM_Rock_05、SM_Arch_01（拱门岩） |
| 植被 | SM_Cactus、SM_Pine、SM_DeadTree、SM_Scrub |
| 人工地标 | SM_StartGate（赛事起终点门架，发光条）、SM_Refuel（加油/维修站）、SM_Observatory（天文台）、SM_RadioTower（信号塔）、SM_WindTurbine（风力发电机）、SM_Container（集装箱） |
| 赛事/收集物 | SM_FlarePylon（检查点信号柱）、SM_FuelCache（燃料缓存罐）、SM_Billboard_01 ~ 03（地标广告牌，含自绘文字图案） |

### 2.3 预览渲染

`ArtSource/Renders/Preview_*.png` 共 12 张（Blender Cycles 预览）：DuneReaper、RidgeBreaker、SandViper、Wheels、PropsLineup、Rocks、ArchRocks、StartGate、Refuel、Observatory、TowerTurbine、Billboard01。

## 3. 贴图（3 张 → `/Game/FuelRace/Textures/`）

| 贴图 | 分辨率 | 用途 | 生成方式 |
| --- | --- | --- | --- |
| T_TerrainDetail.png | 1024² | 地形细节（`M_Terrain`）：`VertexColor × Saturate(Tex×0.85+0.50)` | FFT 可平铺噪声（numpy） |
| T_TrackDetail.png | 1024² | 赛道路面（`M_Track`）：双车辙位于 V≈0.315 / 0.685，`Saturate(Tex×1.55) × Tint`，双面 | FFT 可平铺噪声 + 车辙压痕 |
| T_Noise.png | 512² | 通用噪声（粒子/辅助） | FFT 噪声 |

## 4. 材质（4 个 → `/Game/FuelRace/Materials/`）

| 材质 | 类型 | 关键参数 / 逻辑 |
| --- | --- | --- |
| M_FuelParam | 参数化不透明 PBR | BaseColor、Metallic、Roughness、EmissiveColor、EmissiveStrength；用于车辆、道具、岩石、植被等所有顶点色/纯色资产（库存主材质） |
| M_FuelParticle | Unlit + Translucent + TwoSided | 粒子/光柱/烟雾/雨雪条（`M_FuelParticle`） |
| M_Terrain | 顶点色 × 细节贴图 | `VertexColor × Saturate(T_TerrainDetail × 0.85 + 0.50)` |
| M_Track | 车辙贴图 × Tint | `Saturate(T_TrackDetail × 1.55) × Tint`，TwoSided，路面带状网格 |

> 说明：在无渲染器的命令行导入环境中 `recompile_material` 会失败，`import_assets.py` 用 `try/except` 忽略并在保存时由运行时/编辑器惰性编译着色器。

## 5. 音频（10 个 WAV → `/Game/FuelRace/Audio/`）

44.1 kHz / 16-bit / 单声道，numpy 合成，wave 写盘：

| 资源 | 时长 | 说明 |
| --- | --- | --- |
| SFX_Engine | 2 s | 引擎循环（运行时随转速变调、随油门变音量） |
| SFX_Wind | 4 s | 风噪循环（随速度平方增长） |
| SFX_Boost | 2 s | 氮气循环（加速时淡入） |
| SFX_Thunder | 4.2 s | 雷声（闪电触发，2D 播放） |
| SFX_Checkpoint | 短 | 过检查点 |
| SFX_Finish | 短 | GO / 完赛 |
| SFX_UIMove / SFX_UIConfirm / SFX_UIBack / SFX_UIBump | 短 | 菜单移动 / 确认 / 返回 / 倒计时提示音 |

## 6. 关于 Fab 免费素材

- 需求方允许从 Fab 商城下载免费 3D 资源，仅商城没有的才用 Blender 建模，且 Blender 建模必须高精度。
- 已检查本机 Fab 库缓存（`D:\unreal objects\VaultCache`，7 个内容包：Destruction System、Midgardr、Modular Fantasy House、PlantsPack、Polar SciFi facility、SciFi Mega…、FabLibrary）：均为奇幻/北欧/科幻题材的二进制 `.uasset` 内容包，与本作「沙漠—红岩—火山—雪山越野」主题和自研 C++ 程序化世界（高度场地形、运行时拼接路线、参数化材质槽）不兼容，且无法满足"不得低模 / 高精度"与无版权风险要求。
- 因此本作选择自建高精度资产：Blender 脚本参数化建模（倒角/修改器/细节件），全部以米制尺寸导出 FBX；车辆为多材质槽硬表面高模。若后续需要替换，可直接把 Fab 的 FBX/glTF 资源按相同命名放入 `RawAssets/Meshes/` 并重跑 `Tools/import_assets.py`（材质槽名保持一致即可自动套用涂装逻辑）。

## 7. 目录约定

| 目录 | 内容 |
| --- | --- |
| `ArtSource/Blender/` | Blender 生成脚本 + `Vehicles.blend` / `World.blend` 源文件 |
| `ArtSource/Renders/` | Blender Cycles 预览渲染（12 张） |
| `RawAssets/{Meshes,Textures,Audio}/` | 导入前的原始 FBX / PNG / WAV |
| `Content/FuelRace/` | 已导入的 UE 资产（Meshes 27、Textures 3、Materials 4、Audio 10、Maps/PrimeRidge） |
| `Tools/` | `Env.ps1`（环境变量与工具路径）、`import_assets.py`（导入/材质/地图）、`ue_test.py` |
| `Screenshots/` | 自动试玩截图（主流程 01–08、FreeRide 四天气、Event2 风暴、Event3 暴雪） |
| `Build/` | 打包后的 Windows Shipping 版本 |
| `Docs/` | 设计文档、资产管线、QA 报告 |
| `.tmp/` | 构建/运行日志（临时文件，全部在 D 盘工程内） |