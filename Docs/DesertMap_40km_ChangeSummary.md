# 西奈沙漠 40 km × 40 km 大地图与多地表层扩展 — 变更说明与验证记录

日期：2026-12-22 · 工程：`D:\sgames\fuel-race`（UE 5.9 C++，基线提交 `43a0c24`）

## 1. 目标与结果概览

| 目标 | 结果 |
| --- | --- |
| 地形由 4 km×4 km 扩至 **40 km×40 km** | `SinaiHalfCm=2000000`（±20 km），`SinaiTerrainCells=2048`（2049² 顶点，≈19.53 m 网格），8×8 分块（每块 257²）。原 10 段赛道与 100 m QA 网格坐标保持不变，整张 40 km 方形东移（`SinaiOriginXCm 380000→2200000`）避免与 Prime Ridge 重叠 |
| 增加地表贴图层与变化 | 权重化 7 层地表：Dune / Coast / Canyon / Wadi / Salt / Gravel / Rubble，全部 albedo + normal；叠加基底风纹颗粒与坡度岩层双投影、三尺度宏观色差与远距高频衰减 |
| 沙漠原始观感 | 40 km 沙海（NE 内陆）、红海陆棚 + 9 km 浅海渐变、外缘暗色岩质山墙、向 ±90 km 延伸的地平线沙地裙边；12 格全赛段实拍复核 |
| 美术监督 | 设立独立子 Agent「美术监督：西奈沙漠视觉验收」，产出章程/评分表/基线台账/终审报告：`Docs/ArtSupervision_40km.md` |

## 2. 关键实现

### 2.1 尺度与地图代码
- `Source/FuelRace/FuelTypes.h`：`SinaiHalfCm 200000→2000000`、`SinaiPlayHalfCm 197000→1990000`、`SinaiTerrainCells 1024→2048`、`SinaiThresholdXCm` 仍为 160000；新增 7 层权重声明 `SinaiLayerWeightsAt(float X, float Y, float OutW[7])`。
- `Source/FuelRace/FuelTypes.cpp`：7 层权重按距路线距离、Fbm 噪声、海拔生成——0 Dune、1 Coast、2 Canyon、3 Wadi、4 Salt、5 Gravel、6 Rubble；远景沙海/砾石/碎石裙坡；总权重 >0.97 归一。`SinaiColorM` 边墙移至世界边 17–19.7 km，近路线岩石 + 远山 `H>72..145 m` FarRock，避免 40 km 沙海被染成岩石。
- `Source/FuelRace/FuelSinaiMap.h/.cpp`：8×8 地形分块；UV0 保留世界平面 `X/4200,Y/4200` 作非退化切线基准，权重打包到 UV1=(Dune,Coast)、UV2=(Canyon,Wadi)、UV3=(Salt,Gravel)、VertexColor.A=Rubble；顶点色 RGB 来自 `SinaiColorAt`；每顶点显式 `FProcMeshTangent(FVector(1,0,0),false)`，`CreateMeshSection_LinearColor` 传入 4 套 UV。
- `FuelSinaiMap` 新增 `HorizonLandMesh` / `BuildHorizonLand()`：从 40 km 边界向外至 ±90 km 的 4 条粗网格，内边界取高度场精确值无缝，外边界 30–60 m 沙丘起伏，SW 海域 −25 m 由海面覆盖；无碰撞、不投影阴影，复用 `M_SinaiTerrain`（权重 0 + 少量 Dune 0.36），消除高空看到浮空方形地图硬边。
- 海面：`BuildSea` 网格 64→512（≈78 m），浅海陆棚 1.8 km→约 9 km，外环 14 km→140 km；外环三角形置于 z=−4 cm 并**先于**内层陆棚加入，避免半透明深海色在绘制顺序上覆盖青绿浅海。`SeaColor` 深海 (0.005,0.055,0.175)、浅海 (0.02,0.46,0.48)。
- QA/调试：`FuelGameMode.cpp/.h` 修复 `-CellOff` 解析（`FParse::Value(..., false)`），新增 `-AutoMode=overview`（AutoMode 13，`OverviewCam` 自由相机、HUD 关闭）连续拍 `Overview_Coast_40km` / `Overview_Erg_40km` / `Overview_RouteFootprint_40km`。

### 2.2 高度场（`Content/Data/SinaiHeight.bin`）
- 生成器 `Tools/gaea/compose_sinai_height.py` 重写为 40 km 合成器：2049² int16 cm（`FSHR` v1，step 1953.125 cm，8,396,818 bytes）。
- Gaea `dbg_ero_Out.png`（`D:\GaeaWork\Builds\dbg1\001\`，ERO_LO/HI 3513/12391）全图采样形成 40 km 山脉；NE 陆地区域新增 900–1700 m 波长远景沙海；SW 半图为红海陆棚；外缘 16.8–19.7 km 暗色岩质山墙；保留 10 阶段地形身份。
- 沿海与 SS4 加陆地高度下限钳制（防止低于 z=0 被海面覆盖）；路线走廊按 19.5 m 网格加宽压平（半宽 +18 m 全平，过渡到 +58 m），走廊内节点 `max |H−Ztarget|=0.0000 m`。
- 最终统计：高度 −20.00..286.17 m，mean 44.41 m；below sea 49.6%，land>60 m 48.4%，land>120 m 17.1%；SS4 z 1.4..13.2 m、SS7 29.1..72.5 m、最大坡度 26.9%。高度上限受 int16 cm 约 327 m 限制，初版 350.29 m 已下调至 286.17 m 防截顶。
- 预览：`.tmp/gaea_test/final_hillshade_40km.png`。

### 2.3 地形材质 `M_SinaiTerrain`（`Tools/upgrade_terrain_material.py`）
- 基底层 `T_Sinai_Grain`：42 m tile + 三尺度宏观（210 m / 1.56 km / 5.46 km），风纹 + 深度衰减。
- 7 个照片层 albedo + normal：Dune `T_PH_DuneSand`、Coast `T_PH_CoastSand`、Canyon `T_PH_CanyonFloor`、Wadi `T_Sinai_WadiMud`、Salt `T_Sinai_SaltPan`、Gravel `T_Sinai_GravelField`、Rubble `T_PH_Rubble`；每层按亮度均值归一后由 VertexColor 着色。
- 坡度岩层 `T_PH_RockFace` 双投影（XY 与 (X+Y,Z)）。albedo 与 normal 共用权重。`farF=(Depth−6000)/55000` 时高频 albedo 衰减 94%，normal 淡到 (0,0,1)，消除 40 km 俯视的规则网格纹；`MP_NORMAL` 输出必须为编码值 `n*0.5+0.5`（若直接接解码法线，背光面会纯黑）。
- 默认参数：Boost 1.25、RockBoost 2.55、RockTile 3600、RockSharp 5.5、RockBias 0.82、RippleStrength 0.075、RoughSand 0.92、RoughRock 0.80。
- 复用工程既有 9 套 albedo/normal（含各自 `_N`），未新导入外部贴图。

### 2.4 海面材质 `M_Sea`（`Tools/build_sea_material.py`）
- Roughness 0.05→0.18、Emissive 0.10→0.16、Opacity 0.90→0.93，使 40 km 俯视呈青绿陆棚而非镜面灰天。

## 3. 构建与自动验证

| 项目 | 命令 / 路径 | 结果 |
| --- | --- | --- |
| C++ 编译 | `Build.bat FuelRaceEditor Win64 Development -Project=D:\sgames\fuel-race\FuelRace.uproject -WaitMutex` | **Succeeded**（含最终海面绘制顺序修改后重编） |
| 地形材质重建 | `Tools/upgrade_terrain_material.py`（`-run=pythonscript … -AllowCommandletRendering`） | 无 HLSL 错误，已重写 `Content/FuelRace/Materials/M_SinaiTerrain.uasset` |
| 海面材质重建 | `Tools/build_sea_material.py`（同上） | 无 HLSL 错误，已重写 `Content/FuelRace/Materials/M_Sea.uasset` |
| 高度场合成 | `Tools/gaea/compose_sinai_height.py` | 成功，日志 `.tmp/compose40.log` |
| 12 格全程 photo | `Tools\run_qa.ps1 -Mode photo -Tag d40_photo` | elapsed=119 s，12 张全部产出 |
| 定点单格 | `-Mode cell -Cell L1|G9|N7|Q17 -Tag d40_*` | 89/86/83/82 s，全部成功 |
| 40 km overview | `-Mode overview -Tag d40_overview` | 100 s，3 张产出 |

说明：本轮未重新打包 Shipping（任务约束明确不打包）；未跑完整 `-AutoMode=sinai` 整程回归（12 格 photo 已覆盖全部 10 赛段画面）。

## 4. 截图证据

- 全程 12 格：`Screenshots/QA_d40_photo/SS01_Start.png`、`SS02_Dunes.png`、`SS03_Canyon.png`、`SS04_Coast.png`、`SS05_Wadi.png`、`SS06_SaltFlat.png`、`SS07_Mountain.png`、`SS08_Maze.png`、`SS09_Gravel.png`、`SS10_City.png`、`SS10_Finish.png`、`SS10_FinishLine.png`（联络表 `.tmp/qa_small/photo_sheet0.jpg` / `photo_sheet1.jpg`）。
- 定点最终版：`Screenshots/QA_d40_L1/Cell_L1.png`、`QA_d40_G9/Cell_G9.png`、`QA_d40_N7/Cell_N7.png`、`QA_d40_Q17/Cell_Q17.png`。
- 40 km 俯视：`Screenshots/QA_d40_overview/Overview_Coast_40km.png`、`Overview_Erg_40km.png`、`Overview_RouteFootprint_40km.png`。

## 5. 美术监督

- 子 Agent：`美术监督：西奈沙漠视觉验收`，报告 `Docs/ArtSupervision_40km.md`：包含章程、Top 8 验收项、基线逐条台账（含基线硬失败 G-1 背光死黑、G-4 沙尘粒子圆片轮廓）与 40 km 终审结论/证据路径。终审结论见该文档（最终版）。

## 6. 已知限制与后续

- 高度场为 int16 厘米精度，最大 ±327 m；若未来需要更高山体需改格式。
- 40 km 俯视时远距高频细节按设计衰减为宏观色块；近景（<1 km）层理与风纹由 7 层+基底承担。
- 整程 `-AutoMode=sinai` 自动驾驶回归与 Shipping 打包留待后续需要时执行。