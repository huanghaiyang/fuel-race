# FUEL: AFTERBURN — 资产清单与生产管线

所有游戏资产（模型、贴图、材质、音频）均由本工程脚本在本地程序化生成，**未使用任何第三方付费/免费素材包**（Fab 免费素材评估见第 6 节），也未从原作《Fuel》提取任何资源。

## 1. 生产流程总览

```
ArtSource/Blender/*.py   ──(Blender 5.2.2 --background --python)──►  RawAssets/
   build_vehicles.py  → RawAssets/Meshes/SM_{DuneReaper,RidgeBreaker,SandViper,Wheel_Dune,Wheel_Ridge,Wheel_Viper}.fbx
                        （FR_BAKE=1 同时烘焙 PBR 贴图集到 RawAssets/Textures/Vehicles 与 Textures/Wheels）
   render_vehicle_previews.py → ArtSource/Renders/Preview_{DuneReaper,DuneReaper_Rear,RidgeBreaker,SandViper}.png（装轮 Cycles 美化图；Preview_Wheels.png 由主脚本生成）
   build_world.py     → RawAssets/Meshes/SM_{Rock_01..05,Cactus,Pine,DeadTree,Scrub,Arch_01,Container,Observatory,RadioTower,WindTurbine,Refuel,StartGate,FlarePylon,FuelCache,Billboard_01..03}.fbx
   gen_textures.py    → RawAssets/Textures/T_{TerrainDetail,TrackDetail,Noise}.png   (numpy + 自写 PNG 编码)
   gen_sinai_textures.py → RawAssets/Textures/Sinai/T_Sinai_*.png（57 张：路面/地面/横幅/路牌/人群/旗帜 + 14 张 `_N` 法线 + Grain/Flat）
   build_sinai.py     → RawAssets/Meshes/SM_Sinai_*.fbx（16 个道具）+ ArtSource/Renders/Preview_Sinai_*.png（6 张）+ ArtSource/Blender/Sinai.blend
   gen_audio.py       → RawAssets/Audio/SFX_*.wav                                    (numpy + wave)
                                   │
Tools/import_assets.py             ▼ (UnrealEditor-Cmd -run=pythonscript)
   FBX → /Game/FuelRace/Meshes/*   (Interchange 导入，米→厘米 ×100，X 前向 / Y 右向 / Z 上向，含 UVMap 通道)
   PNG → /Game/FuelRace/Textures/* （按后缀区分 sRGB / 法线压缩：_BC sRGB，_N TC_NORMALMAP，_ORM/_E/西奈图与 `_N` 均按后缀处理）
   材质 → /Game/FuelRace/Materials/{M_FuelParam, M_FuelVehiclePBR, M_FuelParticle, M_Terrain, M_Track,
            M_SinaiRoad, M_SinaiGround, M_SinaiTerrain, M_Sign, M_Sea}
   WAV → /Game/FuelRace/Audio/*    (Engine/Wind/Boost 设置 looping)
   地图 → /Game/FuelRace/Maps/PrimeRidge
                                   │
Source/FuelRace/*.cpp              ▼ (UE 5.9 C++ 运行时加载 /Game/FuelRace/...)
   车辆：按车型/涂装载入 PBR 贴图集 → M_FuelVehiclePBR 的 MID（全槽统一），缺失时回退按槽名逐槽上色
   西奈：M_SinaiTerrain（顶点色×砂砾颗粒×macro+法线）、M_SinaiRoad/M_SinaiGround（按赛段 Tex+NormalTex MID）、M_Sign（横幅/路牌/人群/旗帜贴图 MID）、M_Sea（红海）
   其余：按槽名创建 M_FuelParam 动态材质实例（MID）、程序化组装地形/赛道/粒子/天气/地标实例
```

- 西奈资产重建顺序（改贴图/FBX 后）：`& $env:BLENDER_PY ArtSource\Blender\gen_sinai_textures.py`（约 40 s）→ `& $env:BLENDER -b --python ArtSource\Blender\build_sinai.py`（约 2–3 min，16 FBX + 6 预览 + 存 Sinai.blend）→ `& $env:UE_EDITOR_CMD D:\sgames\fuel-race\FuelRace.uproject -run=pythonscript -script=D:\sgames\fuel-race\Tools\import_assets.py -unattended -nosplash -nopause -nosound -log`（约 5–6 min，幂等）→ 重编 C++（如改了代码）→ 实拍 `-AutoDemo -AutoMode=photo`（12 张定点图）/ `-AutoMode=sinai`（整程自动驾驶）。

- 固定工具链入口：`Tools/Env.ps1`（把 TEMP/TMP/PIP_CACHE/UE DDC/Blender 用户目录/Python 缓存全部重定向到工程内目录，**不向 C 盘写入任何资源或临时文件**；并导出 `UE_EDITOR_CMD`、`UE_BUILD_BAT`、`RUNUAT`、`BLENDER`、`BLENDER_PY`、`UE_SDKS_ROOT`）。
- 重跑命令（PowerShell）：
  - 车辆（完整：建模 + 烘焙 30 张 PBR 贴图 + Cycles 预览，约 21 min）：`& $env:BLENDER --background --python ArtSource\Blender\build_vehicles.py`；仅几何 + FBX 导出（约 40–80 s）：`$env:FR_BAKE='0'; $env:FR_RENDER='0'; & $env:BLENDER --background --python ArtSource\Blender\build_vehicles.py`；装轮美化图（约 4 min）：`& $env:BLENDER --background --python ArtSource\Blender\render_vehicle_previews.py`。
  - 世界：`& $env:BLENDER --background --python ArtSource\Blender\build_world.py`（约 142 s）；贴图/音频用 `& $env:BLENDER_PY ArtSource\Blender\gen_textures.py` / `gen_audio.py`。
  - 导入：`& $env:UE_EDITOR_CMD D:\sgames\fuel-race\FuelRace.uproject -run=pythonscript -script=D:\sgames\fuel-race\Tools\import_assets.py -unattended -nosplash -nopause -nosound -log`（约 3–4 min，幂等；**不要加 `-AllowCommandletRendering`**）。校验脚本：`Tools\verify_vehicle_assets.py`（打印 6 个车辆网格尺寸/槽位、9 张抽样贴图属性、M_FuelVehiclePBR 的 6 路引脚接线）。

## 2. 3D 模型（43 个 FBX → `/Game/FuelRace/Meshes/`：27 基础 + 16 西奈）

### 2.1 车辆（6 个，高精度硬表面 + 烘焙 PBR 贴图集）

`ArtSource/Blender/build_vehicles.py` + `fr_lib.py`（`Builder(hd=True)` 高清模式：倒角 3–4 段、圆管 ≥16 边 + Catmull-Rom 路径重采样、圆柱 ≥32 边、车削 ≥84 段、`ring_loft_hd` 车身截面 32–56 点环）+ `vehicle_textures.py`（盒投影 UV + numpy 软光栅 PBR 烘焙）。

| 资产 | 说明 | 多边形数（Blender faces） | 顶点数 | 尺寸（UE 内，米） |
| --- | --- | --- | --- | --- |
| SM_DuneReaper | 橙色 Baja 奖杯卡车（双排座皮卡体、防滚架、车顶 6 联灯排、双天线、绞盘、备胎、双绞牙减震） | 119,856 | 104,362 | 4.79 × 2.44 × 2.68 |
| SM_RidgeBreaker | 拉力四驱 4×4（硬顶越野车体、行李架+梯子、探照灯组、后挂备胎） | 134,370 | 116,118 | 5.03 × 2.58 × 3.02 |
| SM_SandViper | 中置引擎沙地 Buggy（管阵车身、多片尾翼、外露引擎+排气、外露绞牙） | 97,472 | 83,760 | 4.46 × 2.12 × 1.64 |
| SM_Wheel_Dune | 越野轮：30 排交错胎块 + 中央肋块、18 颗防脱圈螺栓、6 分叉辐条、钻孔刹车盘、双面轮毂 | 22,260 | 21,012 | 0.93 × 0.36 × 0.93 |
| SM_Wheel_Ridge | 32 排胎块、20 颗防脱圈螺栓、8 辐、双面轮毂 | 23,666 | 22,356 | 1.01 × 0.39 × 1.01 |
| SM_Wheel_Viper | 26 排胎块、16 颗防脱圈螺栓、10 辐、双面轮毂 | 21,544 | 20,260 | 0.89 × 0.41 × 0.89 |

- 三车合计 35.2 万面车身 + 6.7 万面车轮（旧版为 1.1–1.5 万面车身 / 0.7–0.8 万面车轮的着色建模）。
- **车体文字/徽标一律贴图，绝不做几何**：`DUNE REAPER / 07 / BAJA TROPHY TRUCK / AFTERBURN`、`RIDGE BREAKER / 24 / AFTERBURN`、`SAND VIPER / 31 / AFTERBURN`、轮胎侧壁 `AFTERBURN / 4X4 / 35X12.50 R15 / GRIP-X M/T` 等全部由 `vehicle_textures.py` 的 PIL 图层绘入 BaseColor 图集；导出 FBX 不含任何 `decal` 材质槽或文字几何。
- 车身槽位：Dune `trim, chrome, black, paint, headlight, tail, secondary, glass, cage, rubber, rim, accent`（12）；Ridge `trim, chrome, black, paint, glass, secondary, cage, rubber, headlight, tail, rim, accent`（12）；Viper `cage, paint, trim, chrome, carbon, black, headlight, glass, secondary, tail, accent`（11）；车轮 `rubber, rim, brake, chrome, black, trim`（6）。
- 原点位于轮心平面（z=0），+X 为车头方向，轮轴沿 Y；FBX 携带 `UVMap`（按面法线主轴投影到 5 视图 / 6 视图图集，与烘焙光栅化使用同一套有符号投影，所以左右两侧/车头车尾各自独立、文字从车外看不镜像）。
- 导出前 `fr_lib.Builder.finalize()` 统一做：外法线重算 → 多边形（n-gon）耳切三角化 → 删除零面积三角形（旧版轮毂环盖在 UE Interchange 里会报 `Bad MeshDescription`）→ 清理孤立点边。
- 运行时 `AFuelVehicle::ApplyAppearance()` 根据 `Spec.BodyAsset / WheelAsset` 自动识别车型与涂装序号（0–3），为车身与 4 个车轮创建 `M_FuelVehiclePBR` 的 MID 并套到全部材质槽；任何贴图缺失时回退到旧版按槽名逐槽上色的 `M_FuelParam` 逻辑。

#### PBR 贴图集（Blender 内程序化烘焙，numpy + PIL）

| 资产 | 文件（`RawAssets/Textures/…`） | 分辨率 | 内容 |
| --- | --- | --- | --- |
| 车身涂装 | `Vehicles/T_Car{DuneReaper,RidgeBreaker,SandViper}_BC_{0..3}.png` | 4096² × 12 张 | 每车 4 套涂装（SOLAR ORANGE/ION CYAN/ACID LIME/GHOST WHITE；HEMATITE RED/COBALT STRIKE/OBSIDIAN/SANDSTORM；SIGNAL YELLOW/PLASMA MAGENTA/TOXIC TEAL/WHITEOUT）：车漆/碳纤维斜纹/金属拉丝/玻璃/橡胶颗粒/涂装拉花与全部文字、尘土与轴部喷溅风化、深度 cavity AO 压暗 |
| 车身共享 | `Vehicles/T_Car*_N.png` / `_ORM.png` / `_E.png` | 2048² × 9 张 | 切线空间法线（高度场 Sobel）、ORM（R=AO, G=Roughness, B=Metallic）、自发光（头灯/尾灯/日行灯，UE 侧 ×6 强度） |
| 车轮 | `Wheels/T_Wheel{Dune,Ridge,Viper}_{BC,N,ORM}.png` | 1024² × 9 张 | 6 视图立方体图集：胎侧文字、胎面颗粒、轮辋拉丝、钻孔刹车盘沟槽、螺栓/防脱圈、胎侧尘土 |

- 贴图通道约定：`_BC` sRGB；`_N` Linear + `TC_NORMALMAP`；`_ORM` / `_E` Linear（`srgb=False`）。全部由 `Tools/import_assets.py` 导入到 `/Game/FuelRace/Textures/`。

### 2.2 世界地标与道具（21 个）

| 类别 | 资产 |
| --- | --- |
| 岩石地貌 | SM_Rock_01 ~ SM_Rock_05、SM_Arch_01（拱门岩） |
| 植被 | SM_Cactus、SM_Pine、SM_DeadTree、SM_Scrub |
| 人工地标 | SM_StartGate（赛事起终点门架，发光条）、SM_Refuel（加油/维修站）、SM_Observatory（天文台）、SM_RadioTower（信号塔）、SM_WindTurbine（风力发电机）、SM_Container（集装箱） |
| 赛事/收集物 | SM_FlarePylon（检查点信号柱）、SM_FuelCache（燃料缓存罐）、SM_Billboard_01 ~ 03（地标广告牌，含自绘文字图案） |

### 2.3 预览渲染

`ArtSource/Renders/Preview_*.png` 共 19 张（Blender Cycles 预览）：车辆 5 张为带 PBR 贴图集的装轮美化图 —— DuneReaper（前 3/4）、DuneReaper_Rear（后 3/4）、RidgeBreaker、SandViper、Wheels（三轮列阵，胎侧文字）；世界 8 张 —— PropsLineup、Rocks、ArchRocks、StartGate、Refuel、Observatory、TowerTurbine、Billboard01；西奈 6 张 —— `Preview_Sinai_{Gantry,FinishGate,Grandstand,SmallProps,Palm,City}.png`。

### 2.4 西奈沙漠拉力道具（16 个 FBX，`build_sinai.py` / `fr_lib.py`）

| 资产 | 说明 |
| --- | --- |
| SM_Sinai_Gantry | 钢桁架龙门（双格构塔 + 箱式桁架 + 灯条/射灯 + 计时灯 + 塔身赞助牌 + 顶部拉力旗）：标准跨 8.5 m / 净高 7.0 m、横幅 14.4 × 3.6 m；**横幅面板挂在桁架前脸（−X 侧）**，正面文字不被桁架遮挡；变体 0 = 起点 SS1，1..8 = SS2..SS9 |
| SM_Sinai_FinishGate | 终点大龙门（跨 11 m / 净高 7.5 m、横幅 18 × 4.6 m、双 4.4 × 3.1 m 方格旗、霓虹灯带、塔身赞助牌） |
| SM_Sinai_Grandstand | 看台（钢架顶棚 + 斜向观众人群板 `signcrowd` 贴图 + RED SEA OIL 围挡） |
| SM_Sinai_Barrier | 红白斜纹水马护栏（`signstripe`） |
| SM_Sinai_FlagPole / DuneMarker | 拉力旗杆（`signflag`）／沙丘导向杆（橙白反光筒） |
| SM_Sinai_LampPost / Tent / TireStack | LED 路灯／赛事帐篷／轮胎堆 |
| SM_Sinai_Palm | 棕榈树（羽状叶 + 树干 + 椰果） |
| SM_Sinai_Mosque | 清真寺（圆顶 + 宣礼塔） |
| SM_Sinai_Building_A..D | 沙姆城市建筑 4 款（窗格发光贴图 `M_Sign` 或参数材质） |
| SM_Sinai_RoadBoard | 路侧告示/赞助牌（朝 −X，贴图由 `M_Sign` 变体切换：`signboard` / `signsponsor`） |

### 2.5 西奈贴图（57 张，`gen_sinai_textures.py` → `RawAssets/Textures/Sinai/`）

| 类别 | 文件 | 内容 |
| --- | --- | --- |
| 路面 | `T_Sinai_RoadSS1..SS10` + `_N`（SS2..9 等） | 沥青（起终点）、沙地车辙、峡谷碎石、海岸砾石、干河床泥、盐壳、山路碎石、迷宫沙地、碎石攻击、城市沥青；配 4.5 强度 Sobel 法线 |
| 地面叠加 | `T_Sinai_{WadiMud,SaltPan,GravelField,CityPaving}` + `_N` | 龟裂泥床（法线 20）、盐壳盐板（16）、碎石场（14，2700 颗石子 1.8–8.5 px 半径）、城市铺装（9） |
| 地形 | `T_Sinai_Grain` + `_N`、`T_Sinai_Flat_N` | 砂砾颗粒（均值 0.798 / std 0.098）+ 法线 4.2；单位法线占位 |
| 横幅 | `T_Sinai_Banner_SS1..SS10` | 龙门横幅（SS10 = "SS10 FINAL SHARM EL-SHEIKH / CITY FINISH"），方向正常（非镜像） |
| 牌面 | `T_Sinai_Board_SS1..SS10`、`T_Sinai_Sponsor_*` | 赛段告示牌与赞助商牌（RED SEA OIL / NITRO COLA / GRIP TYRES / TURBINE / AFTERBURN …） |
| 看台/旗帜 | `T_Sinai_Crowd`、`T_Sinai_CheckFlag`、`T_Sinai_Barrier`、`T_Sinai_Flag` | 成排观众（UV 沿面板本地轴，斜板不斜切）、方格旗、红白斜纹、拉力旗 |
| 法线 | `T_Sinai_*_N` × 14 | DirectX 约定（nx=−dx, ny=−dy），导入为 `TC_NORMALMAP` |

- 文字全部为 `PIL.ImageDraw` 画入贴图，无任何文字几何。`fr_lib.finalize()` 的 `sign*` 面板 UV：`vax = n × u` 归一并在 `vax.z < 0` 时取反（垂直面板等价世界 Z 向上），使斜置面板 UV 不被斜切。
- 西奈材质（`Tools/import_assets.py`）：`M_SinaiRoad`（Tex + NormalTex，Rough/Spec 参数）、`M_SinaiGround`（叠加层，Tex + NormalTex 默认 SaltPan_N）、`M_SinaiTerrain`（VertexColor × T_Sinai_Grain × macro(0.55+0.42·TexMacro) + Grain_N，Rough 0.92，Spec 0.22，TwoSided）、`M_Sign`（Unlit/自发光牌面与旗帜）、`M_Sea`（红海）。

## 3. 贴图（90 张 → `/Game/FuelRace/Textures/`：世界 3 + 车辆 30 + 西奈 57）

世界贴图（3 张，`RawAssets/Textures/` 根目录）：

| 贴图 | 分辨率 | 用途 | 生成方式 |
| --- | --- | --- | --- |
| T_TerrainDetail.png | 1024² | 地形细节（`M_Terrain`）：`VertexColor × Saturate(Tex×0.85+0.50)` | FFT 可平铺噪声（numpy） |
| T_TrackDetail.png | 1024² | 赛道路面（`M_Track`）：双车辙位于 V≈0.315 / 0.685，`Saturate(Tex×1.55) × Tint`，双面 | FFT 可平铺噪声 + 车辙压痕 |
| T_Noise.png | 512² | 通用噪声（粒子/辅助） | FFT 噪声 |

车辆 PBR 贴图（30 张，`RawAssets/Textures/Vehicles/` 与 `Wheels/`，详见 2.1 节）：12 张 4096² 车身 BaseColor（3 车 × 4 涂装）+ 9 张 2048² 共享 Normal/ORM/Emissive + 9 张 1024² 车轮 BaseColor/Normal/ORM。导入时按后缀设置采样属性：`_BC` sRGB + `TC_DEFAULT`；`_N` 非 sRGB + `TC_NORMALMAP`；`_ORM` / `_E` 非 sRGB + `TC_DEFAULT`（Linear）。

## 4. 材质（5 个 → `/Game/FuelRace/Materials/`）

| 材质 | 类型 | 关键参数 / 逻辑 |
| --- | --- | --- |
| M_FuelVehiclePBR | 贴图驱动 PBR（车辆专用） | `BaseColorTex`→BaseColor；`ORMTex` 的 R→AO、G→Roughness、B→Metallic；`NormalTex`→Normal；`EmissiveTex × EmissiveStrength(6.0)`→Emissive。车辆运行时为车身/车轮各建一个 MID（按车型+涂装选贴图）并套到全部槽 |
| M_FuelParam | 参数化不透明 PBR | BaseColor、Metallic、Roughness、EmissiveColor、EmissiveStrength；用于道具/岩石/植被等世界资产，以及车辆在贴图缺失时的回退上色 |
| M_FuelParticle | Unlit + Translucent + TwoSided | 粒子/光柱/烟雾/雨雪条（`M_FuelParticle`） |
| M_Terrain | 顶点色 × 细节贴图 | `VertexColor × Saturate(T_TerrainDetail × 0.85 + 0.50)`（Prime Ridge） |
| M_Track | 车辙贴图 × Tint | `Saturate(T_TrackDetail × 1.55) × Tint`，TwoSided，路面带状网格（Prime Ridge） |
| M_SinaiTerrain | 顶点色 × 砂砾颗粒 + 法线 | `VertexColor × Tex × Boost(1.25) × macro(0.55+0.42×TexMacro)` + `NormalTex`(Grain_N)，Rough 0.92，Spec 0.22，TwoSided |
| M_SinaiRoad | 路面色带（参数化） | `Tex`（按赛段 MID 切换）+ `NormalTex`（`_N`，缺省 Flat_N），Rough/Spec 参数，TwoSided |
| M_SinaiGround | 路外叠加地面层 | 同 M_SinaiRoad 结构，默认 `NormalTex = SaltPan_N`，用于 WadiMud/SaltPan/GravelField/CityPaving 叠加带 |
| M_Sign | 牌面/横幅/旗帜/人群 | 贴图自发光（Emissive 驱动），按变体切 MID 贴图，TwoSided 面板 |
| M_Sea | 红海海面 | 深青蓝半透明水面 + 波纹法线 |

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
- 因此本作选择自建高精度资产：Blender 脚本参数化建模（倒角/修改器/细节件），全部以米制尺寸导出 FBX；车辆为本轮重建的超高面硬表面模型（车身 9.7–13.4 万面、车轮 2.2–2.4 万面）+ 30 张内程序化烘焙 PBR 贴图（见 2.1 节），车体全部文字/徽标均绘制在贴图上，不含任何文字/徽标几何。若后续需要替换，可直接把 Fab 的 FBX/glTF 资源按相同命名放入 `RawAssets/Meshes/` 并重跑 `Tools/import_assets.py`（材质槽名保持一致即可自动套用涂装逻辑；车辆贴图路径命名需匹配 `T_Car<车型>_BC_<涂装>` / `_N` / `_ORM` / `_E` 与 `T_Wheel<车型>_{BC,N,ORM}`）。

### 6.1 Poly Haven CC0 实拍资产管线（2026-12-20，v5）

- 来源：<https://polyhaven.com/>（全部 CC0）。`Tools/fetch_polyhaven.py` 走官方 API `https://api.polyhaven.com/files/<id>` 拉取 2K `diff` + `nor_dx` JPG（贴图 13 套）与 FBX + 贴图（模型 7 个：`namaqualand_cliff_01/02`、`namaqualand_boulder_02..06`），落盘 `RawAssets/PolyHaven/`（含 `manifest.json`）。
- 贴图：`Tools/build_ph_textures.py`（Blender 自带 python + PIL/numpy）按实拍覆盖米数调色/压缩对比后输出 1024² 平铺图（`T_Sinai_Grain/Cliff/WadiMud/SaltPan/GravelField/CityPaving` + `_N`，Coverage：aerial_sand 15 m、cliff_side 1.83 m、mud_cracked_dry_03 1.5 m 等）、2K 叠加层（`T_PH_DuneSand / CoastSand / CanyonFloor / RockFace / Rubble`）与 10 套 2048×1024 道路条带 `T_Sinai_RoadSS1..10`（+SS2..9 `_N`），并拷贝模型 FBX 为 `RawAssets/Meshes/SM_PH_Cliff01/Cliff02/Boulder1..5`（含 2K `T_PH_*_diff/_N`）。
- 导入：`Tools/import_assets.py`（`M_SinaiGround` 增加 `UVScale` 标量；`SM_PH_*` 设 `build_nanite=True`；支持 `FR_IMPORT_ONLY` 只跑指定步骤）；`Tools/enable_nanite.py` 对 7 个 SM_PH 资产写 `nanite_settings.enabled` 并保存。
- 布置：`AFuelWorld::BuildSinaiProps` 中 `PHCliff(...)` / `PHBoulders(...)` 按赛道里程-横向偏移（米）实例化进 `SinaiISMs` ISM（材质 `MakeSinaiSurfaceMID("T_PH_<model>_diff")` 自动匹配 `_N`）。

## 7. 目录约定

| 目录 | 内容 |
| --- | --- |
| `ArtSource/Blender/` | Blender 生成脚本（`fr_lib.py`、`build_vehicles.py`、`vehicle_textures.py`、`render_vehicle_previews.py`、`build_world.py`、`gen_textures.py`、`gen_audio.py`）+ `Vehicles.blend` / `World.blend` 源文件 |
| `ArtSource/Renders/` | Blender Cycles 预览渲染（13 张；车辆 5 张为带 PBR 贴图的装轮美化图：DuneReaper / DuneReaper_Rear / RidgeBreaker / SandViper / Wheels） |
| `RawAssets/{Meshes,Textures,Audio}/` | 导入前的原始资产：FBX 27、PNG 33（世界 3 + 车辆 30）、WAV 10 |
| `Content/FuelRace/` | 已导入的 UE 资产（Meshes 27、Textures 33、Materials 5、Audio 10、Maps/PrimeRidge） |
| `Tools/` | `Env.ps1`（环境变量与工具路径）、`import_assets.py`（导入/材质/地图）、`verify_vehicle_assets.py`（车辆资产校验）、`ue_test.py` |
| `Screenshots/` | 自动试玩截图（主流程 01–08、FreeRide 四天气、Event2 风暴、Event3 暴雪、Packaged 打包版冒烟） |
| `Build/` | 打包后的 Windows Shipping 版本 |
| `Docs/` | 设计文档、资产管线、QA 报告 |
| `.tmp/` | 构建/运行日志（临时文件，全部在 D 盘工程内） |