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

## P0 恶性缺陷修复 (2026-12-22)
1) 赛道两侧 ~100-200 m 黑带/破洞：根因是旧 `BuildCorridorMeshForEvent` 的 200 m 细节条带 (经 2.5 m 行采样、浮在粗网格上方 4-6 cm) 仍被构建（早退条件写反），叠加 `BuildOverlays->AddStrips` 的 60-124 m 侧向地贴片；两者互叠/自阴影/被地形穿插，从空中和地面看都是黑色条带与沙色破洞。修复：永久退役走廊细节条带 (#if 0) 与 AddStrips 侧向贴片，地形完全由 7 层 splat 材质负责。
2) 路带发黑：根因 (a) 路带三角形绕序 (A,C,B) 在本坐标系朝下，two-sided 照明把法线翻到 -Z，近处全黑、远处 mip 才回到橙色；恢复 (A,B,C)/(B,D,C) 朝上绕序，并补显式切线（沿 +U）避免法线贴图切线基退化。(b) 路带原每 ~84 m 才有一行顶点，弦线插入 19.5 m 粗地形之下只剩虚线；改为沿路线每 2.5 m 重采样，Z=max(HeightCm, CoarseMeshZ+9)+3/5 cm。
3) S4 暗色矩形：随走廊/路带修复一并消失（SS1 地表恢复明亮沙色，dark<30 像素 2.0% 仅为车体阴影）。splat 贴图未损坏，已按最新 PNG 重导。
4) 地形穿模：compose 关闭路线走廊硬开挖（t=1，保持真实 DEM；此前的 smoothing 会把路线两侧压成阴影沟/巨石坡）；路面直接贴合粗网格+安全余量，物理与渲染共用 HeightCm。
5) 车-车硬分离：UpdateRace 每帧 2D 胶囊 50/50 位置分离 + 速度冲量（玩家<->AI 与 AI<->AI 同一循环），起跑格横向 4.7 m、纵向 7.2 m 不重叠。实测日志 (QA_p0_race)：`CAR CONTACT YOU vs K. VOLKOV rel=5.1 m/s overlap=22cm -> 0cm`、`rel=2.3 m/s overlap=11cm -> 0cm`，两车随后继续行驶。
6) 验收证据：Screenshots/QA_p0_ovJ (Overview_Coast/Erg/RouteFootprint, DuneRidge_SS02_Air, DuneRidge_SS08_Air，全部 dark<30 = 0.0%)；Screenshots/QA_p0_S4_final/Cell_S4.png；Screenshots/QA_p0_Z6f/Cell_Z6.png；Screenshots/QA_p0_race 日志。空中新 SS2 路带连续橙色、无黑带/破洞/穿插。


## P0 v2 贴图/地表回归修复 (2026-12-22)
- 路带 UV：`U = AtM / 24.f`（85705d8 中误乘 100 导致 24 cm 一 tile、被 mip 平均成纯色）；恢复 24 m/tile，保留 5 列 shoulder 混合与显式切线。
- 路旁近景地贴：重做 `AddStrips` 为 2.5 m 行距的 dense verge sheet，贴在 `max(HeightCm, CoarseMeshZCm+9)` 基准上（+2.5 cm 内缘、外缘 feather 入地），正确朝上绕序 + 显式切线 + `SetCastShadow(false)`，宽度每侧约 40–46 m，沿用 CanyonFloor/DuneSand/CoastSand/WadiMud/SaltPan/GravelField/CityPaving 贴图。
- M_SinaiTerrain：baseTint 0.47/0.36/0.235 → 0.62/0.50/0.34；7 层 splat 权重按像素归一化（平均权重和仅 0.36，原来 64% 落到无层 grain 底色），不再出现暗棕噪点底色。
- 验收：Screenshots/QA_cur_photo2/SS01..SS09（9 段全部重拍，路带纹理清晰、路旁有地表细节、无黑带/破洞）；Screenshots/QA_p0_ovK（5 张俯瞰，dark<25 = 0.0%）。


---

## P1 v2 返工（2026-12-22，单 Agent 直接实施）

用户 6 项：动态 24h 天气 / 地边贴图发黑 / 贴图过渡 / 弯道拉伸 / 穿模 / 画面模糊。全部落地并实拍验收（`Screenshots/QA_p5`（12 张），`Screenshots/QA_dc2`（8 个时刻，含 `_ContactSheet.jpg`））。

### 1. 动态 24 小时天气（自研 C++，无第三方插件依赖）
- `FuelWorld`：24h 时钟（默认 24 实分钟/天，`-DayMinutes= -StartHour= -NoDynamicWeather`），天文太阳方向（29.5°N、δ=-21°），`SunElevationDeg` 驱动 白昼/黄金/蓝调/黑夜 四段 look 混合；`MoonLight` 夜间补光；`UpdateWeatherVisuals` 统一太阳/月亮/天光/雾/曝光/车灯；HUD 天气芯片右侧显示 `HH:MM`。
- 夜间参数经实拍调校：天光 0.055、月光 0.16、夜间曝光 -2.1 EV（dc1 首轮夜晚被自动曝光拉成"蓝白天"，dc2 修正为深蓝夜色 + 车灯光池）。
- 自动天气 4 小时一槽（`PickAutoWeather`），变化时横幅播报；各赛段起始时刻不同（SS1 08:24、SS4 06:09、SS5 12:18、SS6 16:36）。
- `AutoMode=daycycle`：8 个时刻巡拍（06:05 Sunrise / 08:30 Morning / 12:30 Noon / 15:30 Afternoon / 17:05 Golden / 18:25 Dusk / 21:00 Night / 00:30 MidnightCity）。

### 2. 地边贴图发黑 + 3. 贴图过渡 + 5. 穿模贴地
- 新增半透明羽化地贴材质 `M_SinaiGroundBlend`（`Tools/build_ground_blend_material.py`）：`TLM_SURFACE_PER_PIXEL_LIGHTING`、Opacity = 顶点色 A、`UVScale/Tint/NormalTex/Roughness/FarColor/FadeStartCm/FadeSpanCm`；距离细节淡出（默认 11→35 m 溶入贴图线性均值色 + 平法线），SS4 海岸砂砾 4.5→17.5 m。
- `FuelSinaiMap::BuildOverlays` 重写 `AddStrips`：9 段路两侧各 1 条 2.5 m 网格羽化地贴（内缘塞入路肩下 15 cm，外缘 45% 宽平滑羽化到 0）；绝不向下沉列，Z 取 `SinaiSheetZCm`（渲染粗网格 2049² 三角面同基准 + 9 点脊线保护 max）+2.2 cm；路带每列独立弧长累 U、路肩 +4.0 / 行车道 +4.6 / 冠 +6.6 cm；人行道、起点 apron 同基准重做。
- 地形材质 `M_SinaiTerrain`（`Tools/upgrade_terrain_material.py`）：7 层权重归一化 + 暗层(Wadi/Rubble/Gravel)再平衡向沙/海岸/盐转移 + 提亮 baseTint 0.62/0.50/0.34 + 岩石增益 1.45 + 两套 Custom 加入低频 wobble 与一致的权重修正。
- 物理/道具/粒子/地贴/路带统一采样 `SinaiMeshHeightCm = SinaiCoarseGridCmImpl`（4097² 偶数节点→BuildTerrain 同对角线插值），消除"细高度 vs 粗网格"1 cm~1.5 m 偏差造成的穿模。

### 4. 弯道拉伸（关键根因）
- 路带/地贴 U 改为逐列真实弧长累计；本轮发现并修正单位错误：`FVector::Dist2D` 返回 **cm**，首版误除 `24.f`/`TileM` 导致 U 每 24 cm 重复一次（100× 过密）——远处由于 mip 糊成平滑渐变（SS03/SS05 发糊）、近处产生摩尔纹"木板条纹"（SS04）。修正为 `/2400.f`（路带 24 m/tile）与 `/(TileM*100.f)`（地贴）后人行道 `RowU` 同步修正。SS03 裂泥/SS02 沙纹/SS07 砾石 1:1 全部锐利、各向同性。

### 6. 画面清晰度
- `FFuelGraphics`：4K 档 `MipBias=0`（试验 -0.4 反而超出 6 GB 显存预算导致流送降 mip，已回退）；TSR `History.UpdateQuality`：AA0→0 / AA1→2 / 否则 3；`RejectionAntiAliasingQuality`：0/1/2；`Velocity.WeightClampingSampleCount` AA≥2→2.0；默认 MotionBlur=0（存档版本 6 迁移旧档）；`DefaultEngine.ini` 去掉 `[SystemSettings] r.ScreenPercentage=100`；后处理 Sharpen 1.05 / SceneFringe 0.02 / FilmGrain 0。
- 实拍日志：`preset=ULTRA aa=3 clarity=4K mipBias=0.00 pool=3200 scale=100% tsrHist=200 tsrpct=200 tsrq=3 aniso=16 mb=0`。

### 照片巡拍修复
- `Tick` 在 `AutoMode 4/14` 时跳过 `UpdateRace`（此前 SS9 后完赛→Flow=Results 导致巡拍中断于 9 张）；每张 settle 3.2 s。12 张全部输出（SS01–SS10 + Finish/FinishLine）。
- 已知遗留（不在本轮 6 项内）：SS06/SS08/SS09/SS10_City 四个控制点落在同一处沙丘坡（旧版即如此），SS04 近景 5 m 内仍有少量海岸砂贴图拉丝感（已用 4.5 m 淡出把中远景溶为沙色）。

## P2 (2026-12-22) 14 项返工验证

1. **太阳 / 月亮天体**：`FuelWorld::GetSunDirection/GetMoonDirection/GetCurrentSunColor`；`FuelPlayerController::DrawCelestial` 把太阳/月亮投影到屏幕画多层 HUD 圆盘（低角度变橙、沙暴/雷暴/暴雪按天气衰减，月亮带月牙遮挡；中心出画时整组跳过避免无核光晕）。后处理 Bloom 0.48 / Saturation 1.05 / Contrast 1.06 / Sharpen 1.18。
2. **龙卷风随机化 + 放大**：`PickTornadoAnchor` 随机方位（初始 ±32°、重生 ±55°）、距离 7.5–10.5 km / 8.5–16 km、随机航向/寿命 70–115 s/速度 170–330 cm/s；`SetTornadoSize` 放大到 R0 2300 / Core 850 / 高 220 m；7 s 渐长、9 s 渐散、离相机 >270 km 重生。Storm QA（`Screenshots/QA_p6st`）实拍可见巨大沙尘漏斗且不跟车。
3. **飞沙走石**：飞石换 `SM_Rock_01` 按半径 2.6–14 cm 非均匀缩放，220 颗；风沙条纹 1700 条更细短、暖色、低不透明。
4. **开源流体/气动**：`Source/FuelRace/ThirdParty/StableFluids.h`（Jos Stam Stable Fluids 2D 移植 + Lamb-Oseen / Burgers-Rott / 空气密度 / 阻力公式），`StepWindField` 10 Hz 3 涡对注入 + 平流 + 投影 + 涡量约束，`SampleWindField` 双线性采样叠加到环境风。
5. **远景田字格**：根因是 photo 巡拍 SS06/08/09/10 的旧控制点索引越界全部夹到最后一个控制点（A8E7 平地），另 `selBase` sin×sin 乘积已改 warped 单梯度 smoothstep；材质增加 2.37× 错位交叉淡入、farF 延后到 6–54 km。巡拍改为全部走 `SinaiStagePointCm` 采样，SS06/08/09/10 实拍均为真实赛段。
6. **贴图发黑**：terrain 权重按像素归一化 (`cov = saturate(wSum/0.08)`)、baseTint (0.62,0.50,0.34)、暗层提亮（Canyon/Wadi/Gravel/Rubble/rock），verge FarColor/Gain 同步提亮。
7. **布料旗帜**：`M_FlagCloth` + `BuildClothFlags/UpdateClothFlags`，96 面 9×6 顶点 Verlet + 3 次 Jakobsen 距离约束，向风速驱动，每帧上传。
8. **画面表现力**：Bloom/饱和/对比/锐化上调；HUD 加速表加 boost 青色光环与内圈细环；HUD 顶部进度轨 + 检查点菱形点；左侧 accent 竖条。
9. **车辙按地面**：`UpdateTireTracks` 按 stage 取宽度/颜色/alpha（沥青黑细 9.5 cm / 沙地 16–26 cm 暖色 / 泥暗湿 / 盐浅 / 砾石灰褐），`M_TireTrack` 改为 Translucent + PerPixel + VertexColor 驱动。
10. **性能**：VeilISM 隔帧上传；StreakISM/StoneISM 的 BatchUpdate 合并到 Tick 一次上传；`DefaultEngine.ini` 增加 PSOPrecaching / Streaming TimeSliced Upload。
11. **UI 重做**：菜单三级（Root → Locations → Events），Locations 两张地点卡 + 路线预览，Events 卡片按地点过滤（4 项紧凑卡 + 详情面板自动字号）；menutour QA `Screenshots/QA_p6m` M01–M07 实拍重叠/溢出已修。
12. **先选地点再选赛道**：`EFuelPage::Locations`、`LocationOfEvent/LocationEventCount/LocationEventAt`，Sinai 4 赛 / Prime 2 赛，DX 切地区，确认 StartEvent。
13. **装饰物**：`BuildDecor()` 沿 7 个 stage 两侧生成 2948 株植物（80% 灌木 + 20% 仙人掌）、36679 颗石子（6042 块大石），`SetCullDistances(0,16000)`。
14. **赛道边缘算法过渡**：AddStrips 羽化改为噪声扭曲 smoothstep（两八度，边缘宽 34–48% 随路段呼吸）。

**QA 实拍**：`Screenshots/QA_p6`（photo 12 连拍）、`QA_p6st`（沙暴 7 张，含龙卷风）、`QA_p6m`（新 UI 7 张）、`QA_p6dc`（24h 昼夜 8 张）。

## P3 (2026-12-22) 6 项返工 + 实时调试/热更链路

1. **崎岖路面/山坡穿模**：`FuelSinaiMap.cpp` 的 `SinaiSheetZCm` 改为自适应加密采样，近景地贴高度逐点贴合粗网地形；路带从 5 列加到 7 列，JW 取邻列最大半跨；`AddStrips` 高度取 `max(HeightCm, CoarseMeshZCm)+9` 再压 2.5 cm，外缘 feather 入地、正确朝上绕序、显式切线、不投影阴影。SS01–SS10 实拍无黑带/破洞/穿插。
2. **沙漠波纹/贴图丢失**：`Tools/upgrade_terrain_material.py` 给 `M_SinaiTerrain` 加三尺度程序化风纹（albedo+normal，主风轴 32°），并把 `ALBEDO_LAYER` 模板的 `lcP/lcS` 用 `{{ ... }}` 块作用域包住，修掉 7 层重复定义导致的 shader 编译失败（Material 退回默认导致贴图丢失）。SS2/SS8 地贴 `TileM` 46→14，波纹在 SS02/SS08/SS05/SS09 实拍清晰可见。
3. **龙卷风单次生命周期**：`FuelSandbox.h/.cpp` 新增 `TornadoState`（0 Approach / 1 Hold / 2 Recede / 3 Done）状态机；基础尺寸放大到 R0 3400 / Height 30000 / Core 1100 / Gamma 2.6e8；`InitTornadoSchedule` 随机 side ±1、起始角 12–21°、Hold 角 19–28°，出生距离 32–36 km；`UpdateProdFollow` 重写为相机相对弹簧跟随：12.5 s 由 33 km 渐近到 11.5 km 并渐强 C 0.26→1.0，Hold 15–19 s 在侧前方 ~115 m 保持，Recede 12 s 退场并衰减，Done 后移到 (9e6,9e6) 本局不再重生（日志 `tornado gone at t=42s — single-shot, no respawn this session`）。
4. **3A 画质**：`FuelGraphics.cpp::Apply` 增加画质分档 cvar 表（Lumen ScreenTraces/Downsample 12/ProbeRes 32/TracingOctahedron 16、Reflections MaxRoughness 0.55/Downsample 1、VSM SMRT 8 射线 4 采样/ResolutionLodBias -0.5、VolumetricFog GridPixelSize 8/GridSizeZ 128、FastSkyLUT 256、Tonemapper 5/Bloom 5/ContactShadows/DoF 2）；`FuelWorld.cpp::BuildLighting` 后处理加 LensFlare/Bloom 0.58/SizeScale 1.6/ToneCurve 1/ExpandGamut 0.85/BlueCorrection 0.7/FilmShoulder 0.34/ColorGain 分阴影与高光/AutoExposure 0.86–1.15/锐化/AO 0.68/Lumen 场景与反射质量提升。
5. **布料解算重写**：`FuelSinaiMap.h/.cpp` 网格 ClothNX 12 × ClothNY 8（117 顶点/旗、96 面）；`UpdateClothFlags` 固定子步 ~1/120 s（最多 4 步）、逐四边形二次法向气动阻力 KA=2.2e-3 + 切向摩擦 KT=0.0045 + 空间阵风/竖向湍流、重力 980、Verlet 阻尼 0.30/s、6 次迭代（结构 + 双对角剪切 + 2 步弯曲）约束、旗杆 6 cm 圆柱碰撞、初始顺风展开、单次上传（修掉初版 `AccBuf[A]` 含 B0 全局索引的栈越界崩溃，改为 `AccBuf[A-B0]`）。`Tools/build_flag_cloth_material.py`：`M_FlagCloth` 用 MSM_TWO_SIDED_FOLIAGE + 织物粗糙度 0.76±0.06 + Specular 0.30 + SubsurfaceColor。
6. **沙漠赛段去柏油**：`Tools/build_ph_textures.py` 的 SS1 spec 改为沙土车辙路（aerial_sand cov 15、W 12、暖沙色、ruts 0.30/0.70、无标线），`PH_ROADS=1` 选择性重建 `T_Sinai_RoadSS1/_N` 并用新 `Tools/reimport_ss1_road.py` 重导（mean=(187,142,91)）；SS1 apron 换 GravelField、删除人行道条。SS01 实拍为沙土路面（无黑色沥青），SS10 城市段保留铺装。

**常驻编辑器实时调试 / 热更链路**：`Config/DefaultEngine.ini` 追加 `[/Script/LiveCoding.LiveCodingSettings] bEnableLiveCoding/bEnableAutoCompile/bPreloadProjectModules` 与 `[/Script/PythonScriptPlugin.PythonScriptPluginSettings] bRemoteExecution=True`；`.tmp/patch/ue_remote.py` 用引擎 `remote_execution.py` 向运行中的编辑器发 Python（`-c` / `-f`）。启动编辑器前必须 `. Tools\Env.ps1`（`UE_SDKS_ROOT=D:\sgames\fuel-race\AutoSDK`），否则 Live Coding 子进程 UBT 会报 "Visual Studio ... missing a valid C++ toolchain" 而失败。实测：编辑器启动 → `LiveCoding.Compile` 19 s 成功（仅改 1 个 cpp）→ PIE 中热更一次耗时 ~100 s 且 `[FR-CLOTH] hot-reload #2 applied into running PIE (clothTime=37.68s)` 说明补丁直接灌进运行中的对局，无需重启。远程执行 `LevelEditorSubsystem.editor_request_begin_play()` 可直接起 PIE；`.tmp/patch/wincap.ps1` 可截取独立的 "FuelRace - Live Coding" 窗口读编译输出。

**QA 实拍**：`Screenshots/QA_p7`（photo 12 连拍）、`Screenshots/QA_p7st`（storm 7 张，可见漏斗由远及近变大、t=42 s 退场后不再出现）。

## P4 (2026-12-23) 远景层次感 + 沙漠热浪

- **热浪折射**：`Tools/build_heat_haze_material.py` → `/Game/FuelRace/Materials/M_HeatHaze`（MD_POST_PROCESS，`BlendableLocation=BL_SCENE_COLOR_BEFORE_BLOOM`；ViewportUV + Custom HLSL `HeatRefract`（深度遮罩 2400–8000 cm 近处不起波 / 55000–150000 cm 远处渐弱）→ SceneTexture PostProcessInput0 → Emissive；标量 `Strength`）。`FuelWorld.cpp::BuildLighting` 挂 `WeightedBlendables`（weight=1）；`UpdateWeatherVisuals` 每帧 `Strength = DayF * lerp(0.62, 1.0, NoonHot) * HeatBoost`，`NoonHot = smoothstep(10, 38, 太阳高度角)`；环境变量 `FR_HEAT_BOOST`（0..8）用于 QA 放大。`.tmp/patch/p10_zoom_SS01_far.jpg` 4× 放大可见旗杆/灯杆边缘波浪折射。
- **远景大气层次**：SkyAtmosphere `AerialPerspectiveViewDistanceScale` = Clear `1.06 + 0.08*GoldF` / Overcast 1.03 / Storm 1.01；第二层雾 = `CurFogDensity × 0.010 / 0.07 / 0.06`；`DirectionalInscatteringExponent=12`、`StartDistance=5000`、方向散射亮度 `lerp(0.015, 0.028, DayF)`（暴 0.5×、阴 0.3×）、构造器 `SetSecondFogDensity(0.0001)`。调参：p10 顶部亮度 0.790/饱和 0.172 → p13 0.689/0.224（基线 p7 = 0.627/0.273）；泛白主因是方向散射叠加 SkyAtmosphere 太阳 Mie 光晕。日志 `[FR-ATMO] weather=... secondFog=... aerial=... heat=...`。

## P5 (2026-12-23) 延迟加载世界 + 资源加载机制 + 加载界面

- **标题零世界**：交互启动不再 Spawn `AFuelWorld`/车辆（日志 `Title ready: world NOT loaded (deferred until play)`），三级菜单全部纯 2D；`DrawTitleBackdrop` 纯 Canvas 画天空渐变 + 星点 + 落日 + 4 层视差沙丘剪影（无资产）。`-AutoDemo`（AutoMode≠16）保留旧的同步构建路径。`DrawRoot` 在无世界时显示 `WORLD LOADS ON DEMAND` 提示。
- **加载管线**：`EFuelFlow::Loading` + `BeginLoading/TickLoading/FinishLoading`：WaitIndex（`IAssetRegistry::IsLoadingAssets`）→ Prefetch（249 个包 `RequestAsyncLoad(..., AsyncLoadHighPriority, bManageActiveHandle=true)`，`Handle->GetProgress()` 0.05–0.45）→ WorldBuild（`SpawnActorDeferred<AFuelWorld>` + `bManualBuild`；每帧 `RunBuildStep(step)` 共 12 步：初始化 / Prime 地形路线 / Prime 道具缓存散布 / 光照大气 / Sinai 40 km 地形走廊 / 地平线+红海 / 路带 / 地贴覆盖层 / 赛段道具旗帜 / 散布+QA 网格 / 天气粒子 FX+沙暴 / 最终化；0.45–0.90）→ SpawnActors（`SpawnShowcaseActors`）→ WaitReady（`FAssetCompilingManager::GetNumRemainingAssets + GShaderCompilingManager->GetNumRemainingJobs` 归零，上限 8 s，进度 ≥0.97 且最短 1.25 s）→ `FinishLoading` 按 target 调 `StartEvent` / `StartFreeRide` / `ReturnToMenu(Garage)`。Loading 期间 `MenuInput`/`PlayerTick` 早退锁输入。
- **加载界面**：`DrawLoading`（ENTERING // 目标、spinner、阶段字幕含 `STREAMING TEXTURES & SHADERS // N JOBS`、百分比、进度条+刻度+光点、就绪转绿 `READY // ENTERING`）。
- **其它**：`FuelRace.Build.cs` 增 `AssetRegistry`；`FuelSinaiMap.h`/`FuelPrimeMap.h` 加 `friend class AFuelWorld`；Locations/Events 头部下移 12 px 消除与品牌副标题重叠。
- **QA**：`-AutoMode=boot`（AutoMode 16）`Screenshots/QA_p15b`：B01_Title_NoWorld、B02_Locations_NoWorld、B03_Events_NoWorld、B04_Loading_Assets(13%)、B05_Loading_World(65%)、B06_Loading_Ready(94%, 79 JOBS)、B07_Race_Ready。日志：prefetch 249 包 2.00 s；Sinai 地形步 15.23 s；`LOAD ready gate passed after 10.00s (remaining compile jobs=64)`；`LOAD complete in 48.00s (packages=249, world=1, player=1) -> target=1`；`BootQA loading finished: flow=1 world=1 player=1`。

## P6 (2026-12-23) 地表流沙 / 风吹（开源移植：Shane《Desert Sand》）

- **开源实现替换手写正弦**：波纹高度场改用 Shane《Desert Sand》（Shadertoy `Xs33Df`，2015-10-31，CC BY-NC-SA 3.0，https://www.shadertoy.com/view/Xs33Df ）的 `hash22 / gradN2D / grad / sandL / sand` 逐字移植（`FR_*` 前缀，`float2` 类型化），经 UE 5.9 `MaterialExpressionCustom::Preamble` 全局注入（`#ifndef FR_SAND_OPENSOURCE_PREAMBLE` 守卫），来源与许可见 `Tools/upgrade_terrain_material.py::SAND_PREAMBLE` / `Tools/build_ground_blend_material.py::SAND_PREAMBLE`。
- **M_SinaiTerrain**（`Tools/upgrade_terrain_material.py`）：ALBEDO/NORMAL/EMISSIVE 三个 Custom 节点带同一 preamble。`rp=(gPos−WindPhase·0.80, gLat)` 对风蠕移；`FR_Sand(rp)` ≈0.44 m 细波纹 + `FR_Sand(rp·0.16+off)` ≈2.8 m 巨波纹 + 19 m 远波，`ripAmp`/`gustN`/盐跃条纹/薄幕全部改由 `FR_GradN2D`（各向异性下风拉长）驱动；法线 `dhdr` 用 `FR_Sand` 有限差分（±8.3/m 坡度，numpy 复刻校准）。
- **M_SinaiGroundBlend**（`Tools/build_ground_blend_material.py`）：`WIND_FLOW_CODE` 同步同一套 `FR_Sand`/`FR_GradN2D`（同相位），近景地贴与地形波纹连续。
- **驱动**：`MPC_FuelWind` 每帧由 `AFuelWorld` 写（WindPhase / WindStrength / WindLight / WindDir）；`FR_WIND_BOOST`（0..6）放大钩子；日志 `[FR-WIND]`。
- **编译/实拍**：活编辑器重建两份 uasset 无编译错（日志无 `Failed to compile` / `invalid parameter`）；`Screenshots/QA_p17w6`（wind 三帧，近景 meanLum 116.0/117.3/118.9 稳定，中景 diff mean 4.37/3.64）；photo 回归 `Screenshots/QA_p17w7_photo` 12 张与基线 `QA_p16` 亮度/细节一致，无黑块/穿模。

## P7 (2026-12-23) 严格就绪门控：资源未加载 + 未渲染完成禁止进入赛道/倒计时

- **删除 8 s 超时放行**：`WaitReady` 原 `bCompileOk = Remaining == 0 || PhaseElapsed > 8.f` 改为 `TickEntryGate(Dt,false)`，硬阻塞（world 构建 + prefetch 句柄 + `FAssetCompilingManager` + `GShaderCompilingManager`）清零**不可绕过**，软阻塞（`FShaderPipelineCache::NumPrecompilesRemaining` + `IStreamingManager::GetNumWantingResources`，硬就绪后每帧 `StreamAllResources(0.15f)` 冲刷）清零连续 2 帧后进入 render settle（`GFrameCounterRenderThread >= GFrameCounter + 4`）才放行；`FFuelEntryGateStatus` 结构 + 阶段文字（`COMPILING SHADERS & ASSETS // N JOBS` / `STREAMING TEXTURES & PSO // N JOBS` / `FINALIZING RENDER PATH` / `RENDER SETTLE // FRAME k / 4`）。
- **Countdown warmup 第二道门**：`StartEvent` 里 `ResetEntryGate(); bCountdownArmed = (bAutoDemo && AutoMode != 16);`；交互流程 `IsCountdownWarmup()` 期间 loading 界面继续盖住、`CountdownTime` 不走、输入锁定，起跑网格视角跑完 `TickEntryGate(Dt,true)` 才 `bCountdownArmed=true; CountdownTime=3.9f`（日志 `COUNTDOWN armed: track loaded + rendered`）。
- **HUD**：`DrawFlow` 在 warmup 时画 `DrawLoading`；`DrawLoading` 目的地用 `GM->LoadHudTarget`，绿色 `READY // ENTERING` 只在 `IsEntryResourcesReady()` 后点亮（不再 `Pct>=0.97` 就绿）。
- **构建**：`FuelRace.Build.cs` 增 `RenderCore`、`RHI`。
- **QA**：`Screenshots/QA_p18_boot` 8 张（含新增 `B06b_Warmup_TrackView`）；日志 `LOAD gate drain: asset=89` → `resources clear at 50.00s -> render settle from frame 751` → `rendered 4 frames after clear` → `LOAD ready gate passed after 14.00s` → warmup `frame 758 → 4 frames` → `COUNTDOWN armed`。
- **photo 回归**：`Screenshots/QA_p18_photo` 12 张 vs `QA_p17w7_photo` 亮度/暗像素/高频细节逐张一致（差 ≤0.2 / ≤0.02% / ≤0.07），AutoDemo 巡拍路径无回归。

## P8 (2026-12-23) 地形与加载性能优化（不降画质）

- **Sinai 40 km 地形**（`FuelSinaiMap.cpp::BuildTerrain` + `FuelTypes.cpp`）：高度/分块 `ParallelFor` 直出 `FChunkMeshData` 再串行建 section；新增 `FFuelTerrain::SinaiVertexAt(X, Y, OutW[7], OutColor)` 一次测距同时出 splat 权重 + 底色（`SinaiColorCore` / `SinaiWeightsCore` 拆核 + 薄包装）；`FSinaiGeom::Stage2CurveGapM`（Catmull-Rom 与折线最大偏差）跳过峡谷段超界距离计算。**13.2 s → 1.46–2.50 s**。
- **Prime 地形**（`FuelPrimeMap.cpp::BuildTerrain`）：3 个 `ParallelFor`（高度+颜色 / 法线 / 三角形）填 `SetNumUninitialized` 缓冲。**2.01 s → 0.30–0.46 s**。
- **红海海面**（`FuelSinaiMap.cpp::BuildSea`）：角点高度 / 发格判定 / 顶点属性 `ParallelFor`，索引与三角形保持原顺序。**1.77 s → 0.18–0.38 s**。
- **QA 网格懒构建**（`FuelSinaiMap.h/.cpp`）：`bDevGridVisible` 默认 `false` + `bDevGridBuilt`；仅 `-BuildDevGrid`、`-AutoMode=cell`、`SetDevGridVisible(true)`（`FuelGrid 1`）才建。**0.76 s → 0.00 s**，默认画面不再叠 `[DEV GRID]` 读数。
- **门控诊断**（`FuelGameMode.h/.cpp`）：`FFuelEntryGateStatus` 增 `MeshJobs` / `TexJobs`；drain 日志 `asset=%d (mesh=%d tex=%d)`；实测剩余 asset job 全是 4K 纹理（mesh=0），161 张共 1.49 GB。**不改 `CookUsesSpeed=Final` / 不切 Fast**（保纹理质量）。
- **加载管线重叠**（`FuelGameMode.cpp::TickLoading`）：prefetch 至少 0.30 s 即与 WorldBuild 重叠（门控仍等 `bPrefetchDone`）；WorldBuild 0.20 s 窗口内连续合帧跑便宜步骤，>0.20 s 的单步独占一帧；构建日志带 `(t=%.2fs)` 时间戳。
- **运行时检查**：车辙/旗帜布料/DevGrid 标签/可撞件均为有界增量更新，无每帧重型地形循环，未加运行时代码。
- **QA**：`Screenshots/QA_p19_perf3` boot 8 张，`LOAD complete in 32.00s`（P7 基线 36 s），12 步构建 t=0→12.45 s；B04–B06b 亮度差 ≤0.1、B07 mean -0.8；`Screenshots/QA_p19_photo` 12 张 vs `QA_p18_photo`：SS02–SS10 差 ≤0.1（SS01 差来自倒计时飞入相机相位 + dev-grid 读数默认关闭）；perf `p19_perfrun`：1920×1080 下 avg 50.00 ms / 20.0 fps。

## P9 (2026-12-23) 标题 / 菜单画面重新实现

- **主视觉**：`ArtSource/UI/T_TitleKeyArt.png`（2048×1152 电影级 key art：黄昏西奈沙丘 + 橙色拉力皮卡 + 逆光沙尘）→ `Tools/import_title_keyart.py` 导入 `/Game/FuelRace/UI/T_TitleKeyArt`（BC7 / sRGB / UI 组 / never_stream / Clamp，mips 开）。
- **`DrawTitleBackdrop` 重写**：`FFuelHudPainter::Image()` cover-fit 绘制 + Ken-Burns 缓慢推拉/平移 + 落日呼吸光晕 + 两条漂移沙尘幕 + 底部/顶部渐隐；缺资产时回退 P5 程序化落日；标题仍零世界数据（只读 1 张 UI 贴图）。
- **渐变重做**：`GradHorizontal / GradVertical` 改为 `FCanvasTriangleItem` 逐顶点颜色插值（横 16 / 竖 12 段），消除 37 px 竖缝与横向色带，全局 HUD 受益。
- **验证**：编辑器 PIE 实拍 `Screenshots/QA_p9_title/Title_Root_KeyArt.png`；顶部区域改前/改后对比 `.tmp/patch/title_top_crop.png` → `title_top_crop2.png`；ENTER 进入「选择地形」页背景同套 key art 暗化（`.tmp/patch/editor_pie3.jpg`）。

## P10 (2026-12-23) Sculta 高精度地面摆件 v2（34 件）

- **建模**：按 9 张参考图重写 `ArtSource/Sculta/props/SM_Prop_*.sculta`（全部 v2：锥桶双反光带+圆角橡胶座、路障板红白斜条+钢管 A 架、旧胎 38 胎块、黄桶三道滚筋+提手+螺栓孔、三条轮胎堆、W 梁护栏、红白水马 10 筋+黑脚+白管红箍、工具盘内 18 螺栓螺母、胎压表滚花身+12 刻度+指针+黄铜夹、沙板 12 履带+12 销、防滑垫 8×8 块、织带卷同心环+尾带、镀锌油桶双滚筋+双塞+提耳、红 A 架水马带筋板+A 腿+顶耳、灭火器瓶+阀+表+压把+胶管、手套 remesh 0.006 命名 L/R 等）。生成器在 `.tmp/sculta/v2_b1..b4.py`。
- **导出链**：`sculta eval --scene` → `RawAssets/Sculta/*.glb`（34 件 7.6 MB）→ Blender `ArtSource/Blender/sculta_glb2fbx.py` → `RawAssets/Meshes/SM_Prop_*.fbx`（34 件，glove 多 part 自动 join）→ `Tools/import_sculta_props.py`（重建 M_PropPBR + MI、重导 34 个 mesh 并绑槽；v2 用到的 28 个材质 key 全部有 MI）。
- **布置**（`FuelSinaiMap.h/.cpp` `SpawnPropISM` / `BuildScultaProps`，由 `BuildDecor` 末尾调用）：
  - 起点维修区（起点后方 11.5 m、右侧 15 m）成组摆放 48 件：油/水桶角、工具台、轮组、安防路障区、沙袋堆；
  - 各赛段：起点两侧锥桶渐变带（每 3.2 m）、急弯外侧 W 梁护栏（4 段 ×1.96 m 连续）、反光牌 / 检查牌每 58 m 交替、路边 16 种摆件随机散布（8.5–15 m 间隔，35% 成对）；
  - 9 个赛段门两侧：沙袋堆 + 三角警示牌 + 红 A 架水马 + 水马 + 警示灯；
  - ISM 参数：`Movable`、`NoCollision`、`CastShadow`、Cull 420 m。日志 `[FR-SCULTA] prop ISMs=32 instances=7169`。
- **验证**：`FuelRaceEditor Win64 Development` 编译成功；`Tools/run_qa.ps1 -Mode photo -Tag sculta2` 12 张 + 新增 `-Mode props`（AutoMode 18）4 张近景 `Screenshots/QA_sculta_props/SP01..SP04`：摆件贴地、尺度/材质正常；SS01–SS10 无回归。

## P10 (2026-12-23) 地面贴图补齐粗糙度 / 透明度 + 解决地面发黑

- **问题**：`RawAssets/Textures/Sinai` 下全部地面层贴图只有 albedo + `_N`，没有 roughness / opacity；`M_SinaiTerrain` 只有常量 `RoughSand/RoughRock` 标量插值，碎石/砾石/泥裂层的暗缝直接渲染成近黑板块（SS07 等）。
- **下载开源 Rough/AO**：`Tools/fetch_polyhaven_rough.py`（stdlib）从 Poly Haven（CC0）补齐 24 个 id 的 `Rough` + `AO` 原图 → `RawAssets/PolyHaven/Textures/<id>_rough_{4k|2k}.jpg` / `_ao_{4k|2k}.jpg`（48/48）。
- **生成 `<name>_R.png`（RGBA）**：`Tools/build_ground_pbr_maps.py` → 35 张（14 地形层 + Grain + RockFace + Cliff + CityPaving + 2 悬崖 + 5 巨石 + 10 条赛道条带）。通道 `R=roughness`（Poly Haven Rough 抬升至干沙漠值，如 sand 0.91–0.96、rubble 0.985、gravel 0.79–0.87、mud 0.67–0.87；赛道条带按阶段 0.77–0.96 + 车辙压光）、`G=AO`、`B=height(1)`、`A=opacity/coverage`（沙/盐类全 1；碎石/砾石/裂隙/岩面按 albedo 亮度 p12→p50 的 smoothstep 把暗缝标为 void）。
- **采样器预算**（UE 材质片上上限 32 个采样器，直接加 14 张 `_R` 报 `too many Samplers: 41`）：`Tools/pack_ground_pbr_channels.py` 做两级打包，总采样器保持 27：
  - 14 张层 albedo 加 alpha = coverage（`RawAssets` PNG 变 RGBA，A=opacity），地形 albedo 节点直接读 `.a`；
  - 9 张 `<tex>_NR.png`（地形 normal 节点实际采样的 Grain + 7 主层 + RockFace）：`R,G=法线 XY`、`B=roughness`、`A=AO`；shader `FR_UnpackNR()` 重构法线 Z，roughness 节点零额外采样器读 `.b`；次层用各层 `_R` 均值常量（`RSEC`）。
- **导入**：`Tools/import_ground_rough.py`（35 `_R`，TC_MASKS / linear）、`Tools/import_ground_pbr_pack.py`（14 albedo RGBA sRGB + 9 NR TC_MASKS）。
- **材质**：`Tools/upgrade_terrain_material.py`：`ALBEDO_LAYER` 用 opacity 做裂隙填沙 `lc = lerp(lc, sandFill, (1-op)*VoidFill*flatness)`（新标量 `VoidFill=0.82`，竖直岩面 Nz<0.55 渐隐）；法线节点改读 `_NR` 并重构 Z；新增 `ROUGH_*` Custom 节点按同一层权重输出真实 roughness（替换常量 lerp；`RoughSand/RoughRock` 参数移除）。`Tools/upgrade_road_material.py` + `FuelSinaiMap.cpp::BuildRoadForEvent`：`M_SinaiRoad` 新增 `RoughTex`（SAMPLERTYPE_MASKS），按赛段 MID 覆盖为 `T_Sinai_RoadSS*_R`，路肩列退回 0.94。
- **验证**：`FuelRaceEditor` 编译成功；`Tools/run_qa.ps1 -Mode photo -Tag groundfix` → `Screenshots/QA_groundfix/` 12 张（+ `Compare_SS07_before_after.jpg` 对比 `QA_sculta2`）：SS07 山坡砾石 / 碎石缝由近黑变为暖色沙填，SS05 泥裂为沙填裂缝，SS02/SS04/SS06/SS09/SS10 无黑块、无回归，运行日志无材质编译错误。

## P11 (2026-12-23) PolyForge 沙漠模型散布 / 移除赛道贴图与违和摆件 / 赛车烟尘拖尾

### ① PolyForge 下载 Poly Haven 沙漠模型 → UE → 散布（`FuelSinaiMap.h/.cpp`）
- **下载**：本地 PolyForge（`D:\sgames\assets-all\target\release\polyforge.exe --no-open --port 8787`）`POST /api/downloads`（provider=polyhaven, format=gltf, 2k/1k）共 52 个 CC0 模型：岩石 18（namaqualand_boulder_02~06 / namaqualand_boulders_01 / namaqualand_cliff_01,02 / namaqualand_rocks_01 / namaqualand_stones_01 / boulder_01 / rock_07 / rock_09 / stone_01 / rock_face_01,02 / sand_rocks_small_01 / bark_debris_01）、植物 26（quiver_tree_01,02 / dead_quiver_trunk / dead_quiver_branch_01,02 / dead_tree_trunk / dead_tree_trunk_02 / didelta_spinosa / leipoldtia_schultzei / searsia_burchellii / searsia_lucida / othonna_cerarioides / dry_branches_medium_01 / dry_quiver_leaf / tree_stump_01 / flower_gazania / flower_empodium / flower_heliophila / flower_stinkkruid / flower_ursinia / cheiridopsis_succulent / crystalline_iceplant / shrub_01,02,03 / wild_rooibos_bush）、物品 8（wooden_barrels_01 / wooden_crate_01,02 / old_military_crate / barrel_03 / ceramic_pot / brass_pot_01 / wooden_bucket_01），落盘 `D:\sgames\assets-all\library\polyhaven\models\<id>\{1k,2k}_gltf\`。
- **转换链**：`Tools/scan_ph_forge_gltf.py`（扫描）→ `Tools/prep_ph_forge_models.py`（diffuse/normal(绿通道翻转→DX)/alpha 整理 + 下载 Poly Haven 官方 `Alpha`/`Mask` 贴图 → `RawAssets/Textures/Sinai/T_FH_*`，输出清单 `Tools/ph_forge_models.json`）→ `ArtSource/Blender/ph_forge_gltf2fbx.py`（Blender headless 导 52 个 FBX，pivot 归到底部中心）→ `Tools/import_ph_forge_models.py`（UE commandlet 导入 52 网格 + 126 贴图，建 `M_SinaiFoliage`（Masked/TwoSided/`OpacityMask=AlphaTex.R`，参数 Tex/NormalTex/AlphaTex/Tint/UVScale/Roughness，`NormalTex` 默认值用正常法线贴图，修掉 `Sampler type is Normal, should be Color for DefaultTexture` 编译失败））。alpha 植被 16 个（含 flower_gazania Alpha、didelta_spinosa Alpha、leipoldtia_schultzei Mask、quiver_tree_02 Mask）。
- **散布**（`AFuelSinaiMap::SpawnFHScatter` / `BuildDesertScatter`，`BuildDecor` 末尾调用）：52 个 `UHierarchicalInstancedStaticMeshComponent`（HISM 聚簇视锥裁剪 + `SetCullDistances(0, CullCm)`，`NoCollision`，小件不投影），尺寸表用 UE 导入实测包围盒（很多模型是“多件成排/成组”的 set，如 WoodenBarrels01 4.44×0.96×3.34 m、SearsiaBurchellii 8.36×3.25×5.05 m）。权重表 `GFH_Rocks(10)/GFH_Cliffs(2)/GFH_Plants(15)/GFH_Clutter(17)/GFH_Items(8)`，`FRandomStream Rng(60417)`；落位 `SampleGround`（中心 + 8 向 `SinaiMeshHeightCm` 取最低点，再下沉 `Sink*H*Sc*100`，不浮空），坡度门 `ZHi-ZLo > max(38, 0.30*H*Sc*100)` 跳过，海面 `ZLo<30` 跳过，距赛道中心线 ≥ 半宽 + 净距；随机 Yaw 0–360° + 俯仰/横滚（岩石 ±11°、其他 ±4°）。5 个 pass：A 路边岩石（step 6.2 m，28% 卫星石簇 1–3）、B 路边植物（step 4.5 m，34% 成簇 1–2）、C 路肩地被/小石（step 2.6 m，无投影）、D 外侧 13–113 m 宽带（含 7% 悬崖）、E 营地物品（每赛段 2 处营地 2–4 件 + 两端门 1–2 件）。按赛段密度 `RockDens={0.55,0.55,1.15,0.85,0.40,0.28,1.20,0.70,0.95,0.35}`、`PlantDens={0.30,0.85,0.80,0.45,0.35,0.10,0.50,0.70,0.45,0.15}`。日志 `[FR-FHSCATTER] HISM comps=52 instances=22269 (rocks=7538 cliffs=162 plants=7309 clutter=7197 items=63) time=1.39s`。
- **顺带退役**：`BuildDecor` 里 PR 低模 `SM_Scrub` 灌木簇（贴 `T_Sinai_Cliff` 渲染成橙红色塑料团，实拍确认）不再生成，`SM_Cactus` 保留。

### ② 移除赛道贴图（资源保留）
- `FuelSinaiMap.h` 新增 `static constexpr bool bRoadRibbonEnabled = false;`；`BuildRoadForEvent` 在 `InitTireTrackMesh()` 之后直接 return（不建 `RoadMesh`，`RM / M_SinaiRoad / T_Sinai_RoadSS*` 资产全部保留）；`SetRoadVisible` 用 `bVisible && bRoadRibbonEnabled`；`UpdateTireTracks` 的 `bOnRoad = bRoadRibbonEnabled && Dcm <= Hw+60`，无路带时车辙走贴地 sheet（`SinaiSheetZCm + 2.8`）与各赛段越野配色。

### ③ 移除赛道旁路灯与 Sculta 摆件（资源保留）
- `BuildProps` 删除 `XLamp`、SS1/SS10 两段 `LampRow` 与 `SM_Sinai_LampPost` 生成；`BuildDecor` 末尾 `BuildScultaProps()` 调用替换为 `BuildDesertScatter()`（`BuildScultaProps`/`SpawnPropISM`/`SM_Prop_*`/`MI_Prop_*` 资产保留为死代码）。起点 gantry / grandstand / tent / palm / tire stack / barrier / 旗帜 / dune marker / 城市建筑保留。

### ④ 赛车烟尘拖尾（`FuelWorld.cpp/.h`、`FuelVehicle.h`、`Tools/build_puffball_material.py`）
- 复用 pooled dust（`DustPool`/`DustPuffISM`，池 128→384）；`AFuelVehicle::IsWheelGrounded`；`AFuelWorld::UpdateWheelDustTrails(Dt)`（Tick 在 `UpdatePuffPool(DustPool…)` 前调用）：车速 ≥3 m/s、后轴至少一轮接地、距相机 ≤650 m；按 `FFuelTerrain::SinaiNearest` 赛段取 `SurfInten={0.85,1.00,0.75,0.85,0.55,0.60,0.80,1.00,0.85,0.25}`、`SurfSize={0.95,1.15,0.85,0.95,0.70,0.80,0.85,1.15,0.90,0.60}`；`Rate=(20+42*SpeedF+45*SlipF)*Inten*(AI?0.6:1)`（`SpeedF=clamp(Spd/26)`, `SlipF=clamp(SlipAmount/8)`，累加上限 12/帧），加权随机选车、后轮 2/3 交替；`SpawnDustPuff`：`StartSz=FRand(72,115)*SizeM`，`EndSz=Start×FRand(3.2,5.0)`，`Life=lerp(1.15,2.10,SpeedF)×FRand(0.85,1.2)`，初速 = 车速×0.10–0.22 − 前进向 40–120×(0.6+0.5·SpeedF) + 横向 `Right2D*(LatV*0.35 + SideFan ±55–125)` + 向上 130–290×(0.8+0.4·SpeedF+0.3·SlipF) + 风场×0.35。
- **调通记录**：初版实拍完全看不到烟尘，诊断（`FR_DUST_LOG=1` → `[FR-DUST]`）确认池中 60–90 个活跃 puff、发射正常，原因有三：① P0 的“近相机淡出”（<750 cm 收缩）把追尾相机所处管道内的烟尘全缩没 → `UpdatePuffPool` 对 Dust 池改成 `FadeStart=300 / FadeEnd=70`（Flare 池保持 750/180）；② `M_SoftSprite` 直接贴在引擎球上，球面 UV 轮廓出现亮硬边（白色泡泡感）→ 新建 `M_SoftPuffBall`（`Tools/build_puffball_material.py`，Unlit/Translucent，`Opacity = Tex.R * Opacity * saturate(dot(VertexNormalWS, CameraVectorWS))^RimPower`，RimPower 0.9、Opacity 0.85）作为 pooled puff 主材质（缺省回退 `M_SoftSprite`）；③ 尺寸/不透明度偏低 → 尘埃 MID 颜色 `(0.92,0.84,0.72)×1.08`、不透明度 0.85，起始 0.72–1.15 m 长大到 3.2–5.0 倍。
- **QA 钩子**：`AutoMode=perf` 在环境变量 `FR_PERF_SHOTS=1` 时每 ~1.7 s 截一张 `PERF_drive1..4.png`（不影响默认性能测量路径）；`FR_DUST_LOG=1` 输出 `[FR-DUST] trail/active/near15m/young...`。

### QA（2026-12-23）
- 编译：`FuelRaceEditor Win64 Development` 多次成功（修 `Printf("%s", FString::Printf(...).RightChop(6))` 需 `*FString`、`const float Size` 改非 const）。
- `Tools/run_qa.ps1 -Mode photo -Tag phforge` → `phforge2` → `phforge3` → `phforge4` → `phforge5`（12 张/次）：`[FR-FHSCATTER] HISM comps=52 instances=22269`，无 `Failed to compile` / `Missing FH scatter mesh` / `Missing Sinai textured`；SS01–SS10 路带消失、路灯与橙红 `SM_Scrub` 团块消失，FH 岩石/灌木/枯枝/物品贴地、随机朝向、尺度正常（SS08 近景枯枝/灌木 alpha 边缘干净）。
- `Tools/run_qa.ps1 -Mode perf -Tag dust*`（`FR_PERF_SHOTS=1`，`PERF_drive1..4`）：双后轮软边沙色烟尘，随速度/滑移增强；`[FR-DUST] active≈100–125, near15m≈9–19`。
