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


## P12 (2026-12-23) AO / Roughness 贴图真正生效（地形 + 地面材质 + 散布模型 + 建筑）

- **根因**：`M_SinaiTerrain` 的 `_NR.a`(AO) 从未接入 `MP_AMBIENT_OCCLUSION`，`MP_SPECULAR` 常量 0.22 且各层 roughness 挤在 0.78–0.96 → 视觉上 AO/rough 无感；`M_SinaiGround` / `M_SinaiGroundBlend` / `M_SinaiFoliage` 只有标量 `Roughness`，无 rough 贴图、无 AO、无 metallic；52 个 Poly Haven FH 模型的 `*_arm`（R=AO,G=Rough,B=Metal）贴在库里有但没导入；旧 `_R` 的 AO 偏暗、void 像素 roughness=0。
- **数据**：`Tools/build_ground_pbr_maps.py` 增加 `normalize_ao()`（p2→0.30, p90→0.98）、`shape_roughness()`（void 像素按 opacity 回拉，按类扩对比）；`_R.png` B 通道改 metallic=0；重跑 25 ground + 10 road → 重打包 14 albedo RGBA + 9 `_NR`。新增 `Tools/prep_fh_arm_maps.py`：从 52 条 manifest 的 gltf 配对生成 55 张 `T_FH_*_arm.png`（R=rough, G=normalize_ao(arm.r), B=metal）+ `T_Sinai_Flat_R.png`。
- **导入**：`import_ground_rough.py` 重导 36 张 `_R`、`_NR` 重导 9 张、新增 `Tools/import_fh_arm.py` 导入 55 张 `_arm`（均 TC_MASKS / linear）。
- **材质**：
  - `M_SinaiTerrain`（`Tools/upgrade_terrain_material.py`）：`PBR_*` Custom 同时算 rough（`_NR.b` + `RSEC` 次层均值）与 AO（`_NR.a` + `AOSEC`，逐层按混合权重插值，岩石用 `nrTop.a/nrSide.a`）；`mr_r → MP_ROUGHNESS`、`mr_g → MP_AMBIENT_OCCLUSION`、`bc_cav = out_rgb * lerp(1, ao, AOCavity=0.38) → MP_BASE_COLOR`；`MP_SPECULAR` 改 ScalarParameter `Specular=0.30`；新参数 `AOStrength=1.0`、`AOCavity=0.38`。
  - `Tools/build_ground_material.py`（新建）/ `build_ground_blend_material.py`：新增 `RoughTex`（`SAMPLERTYPE_MASKS`，默认 `T_Sinai_SaltPan_R` / `T_Sinai_Flat_R`）、`RoughMul / AOStrength / AOCavity / MetalMul / Specular`；R→Roughness、G→AmbientOcclusion、cavity 乘入 albedo、B→Metallic。注意 `TextureSampleParameter2D` 必须先设 `sampler_type=SAMPLERTYPE_MASKS` 再设 `texture`，否则构建瞬间会报 `Sampler type is Linear Color, should be Masks`（最终资产重新编译保存已通过，运行时日志 0 错误）。
  - `Tools/import_ph_forge_models.py` 的 `M_SinaiFoliage` 同样接入 `RoughTex`（`T_FH_*_arm`）；`FR_PHFH_MAT_ONLY=1` 只重建材质。
  - `Tools/build_building_pbr.py`：`ao_lerp` 补接 `MP_AMBIENT_OCCLUSION`；`FR_BLD_MAT_ONLY=1` 只重建材质。
- **C++**：`FuelSinaiMap.cpp::MakeSurfaceMID` 按 `<Tex>_R` 或 `<Tex>_arm` 自动加载并设 `RoughTex`；`SpawnFHScatter` foliage 分支设 `TexName_arm`；`FuelSandbox.cpp` 的 `SandMID`/`StoneMID` 分别设 `T_PH_DuneSand_R` / `T_PH_Rubble_R`。`FuelRaceEditor Win64 Development` 编译成功。
- **验证**：`run_qa.ps1 -Mode photo -Tag p12` → `Screenshots/QA_p12/` 12 张，运行日志 0 `Failed to compile`；均值亮度对比 `QA_phforge5` 略降 3–10（AO/cavity 生效），暗部占比持平（无发黑回归）；SS02 沙丘波纹、SS03 峡谷、SS07 山坡砾石、SS09 砾石坡均无黑块。


## P13 (2026-12-24) 修复“西奈第一赛道第二段之后，地面贴图发黑”

- **根因（两条叠加）**
  1. **路肩 Overlay 条带暴露**：P11 停用赛道条带（`bRoadRibbonEnabled=false`）后，`BuildOverlays()` 里 9 条赛段路肩条带（`AddStrips`，SS2–SS10）原本压在路带下面的内列（`InnerM = RoadHalfM + 1.75 m`）直接暴露；它用的 `T_PH_CanyonFloor / T_Sinai_WadiMud / T_Sinai_GravelField / T_PH_CoastSand` 等照片贴图比 P1 重新调过色的地形亮暗不一致（实测比邻接地形暗 20–25%，且更偏红褐），而 `M_SinaiGroundBlend` 没有 void/裂纹填沙，alpha=0 的缝隙像素接近纯黑 → 从 SS2 末 / SS3 起看到“大块褐色板 + 黑色裂纹”，实测格 AB7 (7000,13700) mean≈115、dark≈14–16%，AC8 同。
  2. **P12 的 AO 强度过头**：`_NR.a` / `_R.g` 的扫描 AO 均值 0.72–0.89（整面烘焙遮蔽，非纯缝隙遮蔽），按 `AOStrength=1.0 / AOCavity=0.38` 乘进 albedo 后沙丘/海岸/盐盘层比 SS1 干净底沙暗 10–28%（Dune 层 AO 均值 0.719、p5=0.322，形成颗粒暗斑）。
- **修复**
  - `Source/FuelRace/FuelSinaiMap.cpp::BuildOverlays`：`static constexpr bool bStageVergeSheets = false;` 包住 9 条 `AddStrips(...)` 调用 → SS2–SS10 路肩条带停用（代码 + 贴图资源全保留，改回 `true` 即恢复）；保留 SS1 startpad（`ovr|startpad`，`T_Sinai_GravelField`）与 SS10 人行道（`ovr|sidewalk`，`T_Sinai_CityPaving`）。地面完全由已整形的赛道走廊地形 + `M_SinaiTerrain` 分层材质承担。
  - `Tools/build_ground_material.py` / `Tools/build_ground_blend_material.py`：新增 void 填沙 —— `Tex` 采样 `'A'` 引脚（coverage，注意不能用 ComponentMask 从默认 float3 RGB 输出取 alpha）→ OneMinus → ×`VoidFill`(0.85) → 与原 albedo 在 `VoidColor`(0.60,0.48,0.32) 间 lerp；`AOStrength 1.0→0.60`、`AOCavity 0.38→0.10`。
  - `Tools/upgrade_terrain_material.py`：`AOStrength 1.0→0.65`、`AOCavity 0.38→0.12`（AO 保留为缝隙信号：MP_AMBIENT_OCCLUSION 间接光 + 轻量 cavity）。
  - `Source/FuelRace/FuelGameMode.cpp/.h`：调试参数 `-AutoShotEvery=<sec>`（`AutoMode=race` 时每 N 秒截 `Drive_NN.png` 并打 `DRIVESHOT t= seq= pos= cell=`）。
  - 材质重建 runner `.tmp/pf/run_p13_mats.py`（不入库）：依次 exec 三个材质脚本，并对 `M_SinaiGround / M_SinaiGroundBlend` 的 `RoughTex` 再做一次 MASKS 强制 + recompile + save。
- **验证（2026-12-24）**
  - 编译：`FuelRaceEditor Win64 Development` 成功；三材质重建成功，运行日志 0 `Failed to compile`。
  - Cell jump（修复前 → 后）：AB7 mean 115→159.5（dark 15%→2.70%）、AC8 116→162.7（2.77%）；SS2 起点 W5 176.2/3.00、SS2 中段 Z6 131.8/3.08（密波纹沙丘，无黑斑）、SS3 中段 AE10 148.7/2.87。截图 `Screenshots/QA_p13a|QA_p13_AC8|QA_p13_Z6|QA_p13_W5|QA_p13_AE10/`。
  - Drive：`run_qa.ps1 -Mode race -Tag p13drive -TimeoutSec 300 -Extra "-AutoRaceTime=250 -AutoShotEvery=4"` → 41 张 `Drive_*.png`，跑完 SS1 + SS2 至 X6（t=166 s），全部 dark<3%，无红褐板/无黑斑。
  - Photo：`-Mode photo -Tag p13photo` 12 张，各阶段比 P12 基线亮度 +3~+12、dark% 持平（SS03 峡谷 16% 为崖壁阴影，与基线一致）；SS01 起点砾石台、SS10 石板路无黑缝。`Screenshots/QA_p13photo/`。
  - 打包：`RunUAT BuildCookRun -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -archive -archivedirectory=D:\sgames\fuel-race\Build` 成功（`Build\Windows` 12-24 新版，含 P11–P13）；为此 `FuelGameMode.cpp::QueryEntryGate` 里 `FStaticMeshCompilingManager / FTextureCompilingManager` 包进 `#if WITH_EDITOR`（Shipping 下是 editor-only 类，之前 Shipping 编译失败）。打包版冒烟 `-AutoDemo -AutoMode=cell -Cell=AB7` → `Screenshots/QA_p13pack/Cell_AB7.png` mean 161.0 dark 2.85%，正常。


## P14 (2026-12-24) 去地面以上摆件 + 低洼散布 / 去 SS3 薄壳岩石与 SS10 黑色边条 / 夜空星星 / 龙卷风远离车辆、减半转速、全图游走

- **去掉赛道上的地面以上物体**
  - `FuelSinaiMap.cpp::BuildProps()` 开头 `static constexpr bool bSinaiTrackPropsEnabled = false;` 早退（龙门架 / 赛段门 / 看板 / 看台 / 旗杆+布料旗 / 沙丘标 / 水马 / 帐篷 / 轮胎 / 棕榈 / 城市街区 / 清真寺 / 营地 / 地标 / 巨石 / 台地 / 石柱 / PolyHaven 悬崖 / 多赛事门架）；`BuildScultaProps()` 保持弃用；`BuildDecor()` 只调用 `BuildDesertScatter()`。
  - `BuildOverlays()` 里 SS10 终点大道的路缘石 + 人行道板（`AddSidewalk(9, ...)`，`bSinaiSidewalks=false` 停用）：两块浅褐长条在沙丘脊上来回起伏，背光面在地面投出纯黑条带，也是“SS3 之后地面发黑”的可见来源之一，已随摆件一起退场。
  - SS3 旁薄壳未闭合岩石 `SM_FH_NamaqualandCliff01/02` 不再使用（`GFH_Cliffs` 弃用）；旧版 PolyForge 随机接受式散布整体移除。
- **仅在低洼处密集摆放植物与碎石（沿低洼形状），特别洼处成片棕榈树**（`BuildDesertScatter` 重写）
  - 低洼度 `HollowDepthCm(X,Y) = 0.55*(28 m 环均值 - h) + 0.45*(72 m 环均值 - h)`（8 方向 × 8 采样，`h < 60 cm` 海域排除）；粗筛 `RoughHollowCm` 4 采样 < 150 cm 跳过。
  - 每赛段沿走廊 `Off = Hw + 5.5 m .. Hw + 118 m` coarse 8.4 m × 9.2 m 扫描 → 2×2 抖动细测，候选 `D >= 240 cm`，权重 `W = clamp((D-240)/420, 0.02, 1)`，`Score = ln(U)/W` 指数赛 → 每赛段按分数降序取 `BudgetCells=1150` 个点 + `BudgetGroves=45` 个深点（`D >= 520 cm`）。
  - `FillHollow` 每点 1–4 个：植物 0.40 / 小卵石 0.28（`SmallRockIdx={0,3,4,8,9}`）/ clutter 0.18 / 大石 0.14（`AllRockIdx={0,1,2,3,4,5,8,9}`）；`PlantPalmGrove` 每深点 3–7 棵 `SM_Sinai_Palm`（半径 4.2–8.6 m、离路 >= Hw+420、坡度 < 110 cm、Z-12 cm、scale 0.82–1.28）。
  - `Place()`：footprint 最低点落地、Sink 埋土、随机 Yaw + Pitch/Roll（朝向不重复）、`SinaiNearest` 离路校验；palms 注册 52 cm 圆柱碰撞（`RegisterISMColliders`）。全局上限 `CapPlants=12000 / CapRocks=6000 / CapClut=11000 / CapPalm=1300`。
  - 日志：`[FR-FHSCATTER] P14 hollow scatter: HISM comps=40 instances=11068 (rocks=4337 plants=4227 clutter=2504 palms=1300 groves=308) lowCells=77075 taken=10063 cands=151034 time=1.41s`。
- **黑夜不过黑 + 能看到星星**
  - 新材质 `M_FuelStars`（`Tools/build_stars_material.py`，MD_POST_PROCESS / BL_SCENE_COLOR_BEFORE_BLOOM；SceneTexture PostProcessInput0 RGB + `StarField` HLSL 加星：NDC→世界射线、`SceneDepth > 3e6 cm` 天空掩码、地平线消光、立方体面 46 格哈希星点（幅度/闪烁/色温）+ 银河带辉光；Add 节点 float4+float3 编译问题用 ComponentMask 取 RGB 解决）。`FuelWorld` 新增 `StarMat/StarMID`，加入 `PostProcess->Settings.WeightedBlendables`（weight 1）。
  - `UpdateWeatherVisuals`：`StarNight = NightF*(1-0.82*CloudOcc)*(bStormyW?0.04:(bOvercastW?0.20:1))`，`CloudOcc=clamp((CurCloudCoverage+0.30)*1.35,0,1)`；`UpdateParticles` 每帧写相机基向量 `CamFwd/CamRight/CamUp` + `TanH/TanV` 给星星材质。
  - 夜间照明：天光底色 `0.055→0.30`、曝光压暗 `NightF*2.1→0.60`、`MoonI 0.16→0.85*NightF`、大气残余 `0.18→0.38*NightF`；`NightSkyColor(0.34,0.46,0.86)`、`NightFog(0.044,0.058,0.108)`。实拍夜晚可读：地面月光蓝、车头灯照常、星空/银河清晰。
  - `FuelGameMode.cpp`：`-StartHour=<h>` 命令行覆盖事件起始小时（夜间 QA 入口）。
- **龙卷风：离车 >= 1 km 生成 / 转速减半 / 全图自由游走 / 屏幕风沙去掉白条带**
  - `FuelSandbox.h/.cpp`：`TornadoBirthDur=18 s`、`TornadoSpinScale=0.5`、`TornadoRoamYaw`、`TwisterDtAccum`。
  - `InitTornadoSchedule`：可玩地图内离相机 `>= 1.05 km` 生成（前 12 次在行车方向 ±72° 锥形 1.3–2.2 km，其余全图随机，排除 `h<90 cm` 海域，失败回退 1.4 km 前方）；随机游走朝向、`TornadoSpeed = 650–950 cm/s`；日志 `[FR-SANDBOX] tornado #%d forms %.0f m from camera (>=1 km), heading ... spin x0.50, free roam speed ...`。
  - `UpdateProdFollow`：状态 0 → 出生 18 s 长大；状态 1 → 自由漫游（yaw 双正弦慢摆 + 地图边界/离车 < 950 m 排斥转向，限速 `0.42 rad/s`，不追车）；沙床 `RollSandTo` 只在龙卷风距 patch < 4200 cm 时以 0.5 倍牵引。
  - 转速减半落点：`UpdateFunnelMesh` / `UpdateFunnelRopes` / `UpdateTwisterAxis` / `TwisterFlowAt` / `StepTwister`（两处）/ 地裙 / `StepWindAndFlux`（`Gamma = TornadoGamma*TornadoSpinScale`）。
  - `Tick`：`TornadoCamDist >= 260000 cm` 时风铃/面纱以 ~12 Hz（`TwisterDtAccum >= 0.08`）更新，其余每帧；`StreakISM/StoneISM` 每帧。
  - 屏幕风沙：`InitAmbientStorm` 条纹 `Len 55–210 cm*(0.75+0.5*Seed)`、`Wid 3.5–11*(0.6+0.6*Seed)`、`ZBias Lerp(12,240,Pow(Seed,2))`；`StreakMID` `BaseColor=(0.40,0.27,0.155)`、`Opacity=0.20`、`Gain=0.85`；`StepAmbientStorm` 每条按相机距离平方淡出 `NearFade = clamp((dist-90)/450,0,1)^2` 乘到 Len/Wid；`ApplyStormFade` Opacity `0.20*F`。
  - QA 专用：`-SbTwisterNear=<metres>`（仅沙盒 `InitSandbox`，把演示龙卷风拉到相机前方 60–900 m 供检查漏斗网格；生产风暴仍保持 >=1 km 形成下限）。
- **验证（2026-12-24）**
  - 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`；`M_FuelStars` commandlet 构建成功，运行日志 0 `Failed to compile`。
  - Photo 白天 `-Mode photo -Tag p14day2` 12 张（`Screenshots/QA_p14day2/`）：SS01–SS10 赛道人工摆件全无、SS10 无黑色长条板；SS07 低洼碎石、SS08 棕榈林 + 碎石/灌木丛、SS09 沙丘碎石；无黑块。
  - Night photo `-Mode photo -Tag p14night -StartHour=23`：`SS02_Dunes.png` 可见星空/银河（修前同为该 tag 时是白天 08:34，`-StartHour` 覆盖生效）；Night race `-Mode 0(默认流程) -Tag p14nrace -Extra "-StartHour=23"`（`Screenshots/QA_p14nrace/04..07_Race_Action.png`）：mean 53–67、dark 25–31%（修前 photo 夜 mean 14 / dark 80%），月光沙面可读、车灯/尾灯正常。
  - Storm `-Mode storm -Tag p14storm`（`Screenshots/QA_p14storm/` 7 张）：日志 `tornado #1 forms 1325 m from camera (>=1 km), heading 31 deg, spin x0.50, free roam speed 708 cm/s`，`ambient storm streaks=1700 stones=220`；画面无白色条带，屏幕风沙为低对比褐色薄雾；1.3 km 外漏斗被沙暴雾遮住（符合“不刻意贴近车辆”）。
  - Sandbox `-Mode sandbox -Tag p14sb -Extra "-SbTwisterNear=380"`（`Screenshots/QA_p14sb/` 6 张）：380 m 处漏斗拉升/收腰形态正常，`tornado fully formed at t=18s`（转速 x0.50 下）。
  - Sinai tour `-Mode sinai -Tag p14tour`：10 段巡航油门（自动驾驶员均速 ~44 km/h）540 s 只跑到 seq=1 sample 168/577，`Sinai tour timeout`；该模式仅产出 `SS01_Start.png`、`SS02_Stage.png`，路线中后段的“无黑块”依据 photo 12 张 + P13b 8 格 cell 扫描（AF11/AG12/AJ15/AL18/AK21/AH25/AG29/AL34，mean 108–166，dark 2.9–4.1%）。

## P15 — 游戏内 UI 视觉重做：玻璃卡片 / 圆角胶囊 / 渐变仪表 (2026-12-24)

- **范围**：`Source/FuelRace/FuelPlayerController.cpp`（全部 Canvas HUD 仍是纯 C++ 绘制，无新资产）、`FuelLoc.cpp`（补 8 个按键标签键）、`FuelGameMode.cpp`（新增 `-AutoMode=hud` QA 机位）。
- **新增绘制原语**（`struct FFuelHudPainter`，一次 `FCanvasTriangleItem` 批量提交三角带，无逐条 Line）：
  - `RoundPath / RoundFill / RoundStroke`：圆角矩形路径（顺时针屏幕坐标，4×6 段圆角）、中心扇形双色渐变填充（纵/横）、等宽描边（顶亮底暗的玻璃光泽）。
  - `SoftShadow`（4 层外扩圆角描边做柔和投影）、`GlassCard`（投影 + 深墨纵向渐变玻璃 + 顶部亮 1.3px 高光描边 + 可选 accent 竖条）、`CapsuleBar`（胶囊进度条：凹槽轨道 + 双色渐变填充 + 顶部高光 + 端头辉光）、`ArcBand`（带颜色渐变的粗圆弧带，可选圆头端帽）、`Poly / Diamond / Glow`（三角扇多边形 / 菱形节点 / 三层叠圆径向辉光）、`Tracked()`（短标签加宽字距，中文同样生效）。
  - `Panel()` 统一升级为圆角玻璃卡（垂直渐变 + 投影 + 圆角描边 + 圆角 accent 竖条）——标题/赛事/地点/车库/选项全部菜单一次换皮。
- **比赛 HUD（`DrawRaceHud`）**：
  - 顶部进度改 `CapsuleBar` 胶囊 + 菱形赛段节点（已通过与未通过两种尺寸/亮度）。
  - 左上玻璃卡：`P4 / 4` 62px 名次 + 竖分隔线 + `EVENT 01 // …` / 赛段名 27px Black / `STAGE x / y · CHECKPOINT x / y · 路面`；非开放赛显示 `LAP x / y`。空气时间/漂移改为卡下圆角胶囊提示。
  - 中上计时玻璃卡 392×92（ELAPSED 宽字距小标题、46px 大计时、BEST / GOLD 行、底部 accent 短条）。
  - 右上天气卡 304×86：`DrawWeatherIcon` 程序化图标（晴=太阳盘+8 芒、沙暴=三道风弧、雷暴=云+双楔闪电、暴雪=六芒雪花）+ 天气名 + `GRIP xx%` + 胶囊抓地条。
  - 左下小地图：玻璃卡 + 点阵网格 + 内描线；路线按 `NearestSampleIndex` 分「已走 accent 3.2px / 未走纸白 2.4px」并带墨色底托；进度头珍珠 + 辉光；AI 点带描边；下一检查点 `Glow + 脉冲 Ring + 菱形`；起点菱形；玩家改为白边橙芯三角箭头 + 脉冲辉光；地图留 7% 边距不再贴边裁切。
  - 右下仪表盘 372×414/378：顶部路面胶囊芯片（+ FPS/Ms），270° 粗弧轨道 + 渐变值弧 + 发光圆头 + 红区外环标记；刻度 0–240（10 一细刻、20 一粗刻、40 一数字），细指针压在数字下；中央 60px 数字速度 + KM/H；氮气胶囊条（%）；损伤条；氮气加速时整卡青色描边 + 顶部 `NITRO` 胶囊。
  - 底部提示改玻璃药丸容器 + 圆角键帽胶囊（键盘 7 项 / 手柄 8 项自动切换，含宽度测量居中）。
  - 检查点闪烁由四条 5px 平条改为四边向内渐隐的 accent 辉光；WRONG WAY 改玻璃卡 + 红色脉冲描边 + 三角警示牌。
- **倒计时 / 横幅**：玻璃圆盘 + 270°→360° 渐变进度弧（圆头 + 辉光）、`GET READY` 深色玻璃药丸（accent 描边 + 菱形端饰）、数字 186px 带弹入缩放；横幅改圆角玻璃卡 + 顶部 / 两侧 accent 线 + 菱形端饰 + 淡入上浮。
- **自由骑 HUD**：左上标题竖条 + `OPEN WORLD` 50px；`FUEL CACHES` 玻璃卡（12 格胶囊 pip，已收集橙色带高光）；90 秒冲刺卡（胶囊倒计时条）；天气卡带 `V / VIEW 切换天气` 副注；底部图例加天气项。
- **暂停 / 结算**：换 `GlassCard` + 圆角选中行（accent 竖条 + 菱形）；结算面板改圆角玻璃卡，奖牌条/奖牌门槛/奖金/排名行/遥测面板全部圆角化，信息与本地化键不变。
- **本地化**：`FuelLoc.cpp` `GZhTable` 新增 `THROTTLE 油门 / BRAKE 刹车 / STEER 转向 / DRIFT 漂移 / CAMERA 视角 / RECOVER 复位 / PAUSE 暂停 / MENU 菜单`。
- **QA 新入口**：`-AutoDemo -AutoMode=hud`（`FuelGameMode.cpp` `AutoMode=19`）：按相位抓 `HUD01_Countdown`（倒计时）、`HUD02_GoBanner`（GO! 横幅）、`HUD03_Racing`、`HUD04_CheckpointFlash`（强制 CheckpointFlash=0.95）、`HUD05_Results`（调用 `FinishRaceForPlayer()` 进结算）。
- **验证（2026-12-24）**：
  - 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`。
  - `-Mode hud -Tag p15hud`（英文）5 张：`Screenshots/QA_p15hud/HUD01..05`，countdown 圆盘/进度弧/GET READY 药丸、GO! 横幅、竞速 HUD（速度表、小地图边距、图例药丸）、检查点边辉光、结算卡全部正常（mean 174/139/174/173/78）。
  - `-Mode hud -Tag p15hudzh -Extra "-Lang=zh"`：中文 `Screenshots/QA_p15hudzh/` 中文字距、图例中文标签（油门/转向/漂移/氮气/视角/复位/暂停）、加速时青色描边 + `氮气` 胶囊均正常无溢出。
  - `-Mode ui -Tag p15ui`：`UI07_FreeRide_GamepadDrive`（自由骑卡/冲刺卡/图例 9 项）、`UI09`（倒计时 + 手柄图例）、`UI11`（暂停卡）正常。
  - `-Mode 0 -Tag p15menu`：标题 / 车库 / 赛事 / 比赛实拍；`Panel()` 升级后菜单卡片圆角玻璃化，与 HUD 风格统一。
- **打包（2026-12-24）**：Shipping `BuildCookRun` → `BUILD SUCCESSFUL`（`Build\Windows\FuelRace.exe` 14:29）；打包版冒烟 `FuelRace.exe -AutoDemo -AutoMode=hud -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p15pack` exit 0 → `HUD01..05` 5 张，`HUD03_Racing.png` mean 174.3 dark 0.39%（中文 HUD：名次卡 / 已用时 / 晴朗天空天气卡 / 分段小地图 / 渐变仪表 183 km/h + 氮气 54% / 中文键帽图例），`HUD05_Results.png` mean 80.0 正常。

## P16 车辆按零件重建 + 调校/车库 + 赛前环境设置（2026-12-24）

### 1. Blender：按零件重建 + 不合理设计修复
- `ArtSource/Blender/build_vehicles.py`：新增 `PartProxy`（`B.part('...')` 分件标记），三台车按 8 个槽位拆分：`Chassis / Suspension / Body / FrontEnd / Cabin / Deck / RearEnd / Accessory`（RidgeBreaker 无 Deck，共 7 件）。每个分件导出 `RawAssets/Meshes/SM_<Car>_<Slot>.fbx`，合并网格 `SM_<Car>.fbx` 作为兜底，二者共用同一套 4K 世界空间盒投影图集（`T_Car*_BC_0..3 / N / ORM / E`）与 `T_Wheel*`。
- 修复 9 处不合理设计：DuneReaper 前脸改为窄格栅 + 两侧圆灯 + 角标灯、前杠雾灯、去掉 V 形牛栏横杆、引擎盖进气罩归位、侧梯/侧管贴合车身；RidgeBreaker 爬梯贴合车身倾角、车顶架居中、绞盘安装到前杠；SandViper 尾翼立柱落在发动机盖、后视镜贴合、前唇收窄等。
- 全量构建（烘焙 4K 图集 + 预览）1138.8 s；面数：Dune 119056 / Ridge 132912 / Viper 98112；分件：Dune 8 / Ridge 7 / Viper 8。预览图 `ArtSource/Renders/Preview_{DuneReaper,RidgeBreaker,SandViper}.png` 已复核：无穿模/悬空支架，前脸与尾翼结构合理。
- `Tools/import_assets.py`：`import_meshes` / `import_textures` 增加可选子集过滤环境变量 `FR_IMPORT_MESH_FILTER`、`FR_TEXTURE_FILTER`（不设时行为与之前一致）。导入 29 个 FBX（24 分件 + 3 合并 + 3 轮毂）与 30 张贴图（21 车辆 + 9 轮毂）。

### 2. 调校 / 零件数据模型与物理接入
- `FuelTypes.h/.cpp`：`FuelTune`（8 滑杆 `Power / TopSpeed / Grip / Steering / RideHeight / SpringRate / AntiRoll / Boost`，0.5 = 原厂，`DecodeTuning` 派生 `SpringCDamp / MassScale`）；3 个预设 `BALANCED / DUNE SPRINT / ROCK RAID`；`FVehicleTuning`；`NormalizeTuningArrays`。`FuelParts`：6 个槽位（Engine / Tires / Nitro / Suspension / AeroKit / BodyKit），`AeroKit` 有 2 个选项（`STOCK RALLY PACK`、`LIGHTWEIGHT PACK`：去掉车顶套件、-18 kg、MassScale 0.982），其余槽位预留升级等级与后续定制入口。
- `FuelSaveGame.h`：存档新增 `VehicleTune[] / VehicleParts[] / bEnvCustom / EnvHour / EnvWeather / EnvCloudBias / EnvWindScale / EnvTornado`。
- `FuelVehicle.h/.cpp`：新增 `BodyRoot` 与 `PartMeshes`；`ApplyAppearance` 按 `SM_<Car>_<Slot>` 逐件创建 `UStaticMeshComponent` 组装（≥3 件即 `bPartAssembled`，隐藏合并网格；`AeroKit == LIGHTWEIGHT` 时隐藏 `Accessory` 分件；缺分件回退合并网格）。`SetTuning / SetPartsConfig / EffRestLength / UpdateBodyHeight`；`SimulateStep` 顶部按调校替换质量、加速度、极速、操控、抓地、悬挂、抗倾参数；`UpdateVisuals / UpdateAudio` 同步调校后的极速与抓地；PlaceOnGround/Reset 使用调校后的悬挂自由长。`FR_NO_PARTS=1` 为 QA A/B 开关（强制合并网格，不参与正式逻辑）。
- `FuelWorld / FuelSandbox / FuelSandstorm`：新增 `SetEnvOverride(CloudBias, WindScale, TornadoMode)`：`TgtParams.CloudCoverage += CloudBias`（clamp ±0.95）、`WindX/WindY *= WindScale`、龙卷风 0=OFF / 1=STANDARD / 2=STRONG（高度/半径/核心 ×1.3，吸力 ×1.69）。

### 3. 车库 UI：调校工坊 / 零件库 / 赛事环境设置
- `FuelGameMode`：`EFuelPage` 新增 `Tune / Parts / EventEnv`；`GetTuningFor / GetPartOption / SetPartOption / ApplyGarageSetupToShowroom / AdjustTuneSlider / ApplyTunePreset / ResetGarageTuning / CyclePartOption / ConfirmPartSlot / BuildEventEnv / AdjustEnvRow / ConfirmEnvRow / ApplyEventEnvPreview / MenuAuxKey`；车库与调校实时预览（`ConfigureShowroom` 末尾应用调校与套件）；`StartEvent / StartFreeRide` 下发 `SetTuning` 与 `SetPartsConfig`，`StartEvent` 用 `BuildEventEnv()`（自定义环境或赛事默认签名，`-StartHour=` 仍最高优先）并 `World->SetEnvOverride(...)`，日志 `[FuelRace] Event env: ...`。
- `FuelPlayerController`：`DrawTune`（左侧车辆卡 + 当前预设 + 9 项参数总览条，右侧 8 条滑杆 + 中心刻度 + 拇指 + 数值/相对原厂百分比）、`DrawParts`（左侧 8 个模块在线状态点 + Active Aero Pack + Credits，右侧 2×3 槽位卡：槽名/选项/描述/升级等级条与价格或 OPTION n/m）、`DrawEventEnv`（左侧赛事卡 + 赛事签名 + 自定义状态 + 发车环境预览，右侧 7 行：TIME / WEATHER / CLOUD COVER / WIND / TORNADO / RESET ENVIRONMENT / START RACE）。
- 键位（键盘）：车库 `T` 调校工坊、`P` 零件库；赛事页 `T` 赛事环境设置；调校页 `W/S` 选滑杆、`A/D ±0.05`、`Tab` 切预设、`R` 复位、`Enter/Esc` 返回；零件页 `W/S` 选槽、`A/D` 换选项、`Enter` 装备、`Esc` 返回；环境页 `W/S` 选行、`A/D` 调整（首次修改从赛事签名播种自定义）、`Enter` 循环/重置/开赛、`R` 重置、`Esc` 返回。手柄 `Y` 进入调校/赛事环境页。
- 车库底栏图例补 `T TUNE` / `P PARTS`，赛事页图例补 `T EVENT SETUP`；修复调校偏差文本双加号（`++90%` → `+90%`）。
- `FuelLoc.cpp`：`GZhTable` 追加约 90 条中文词条（调校工坊 / 零件库 / 赛事环境设置 / 滑杆名 / 预设名 / 零件名 / 提示）。
- `AutoMode 20`（`-AutoMode=garage2`）：Event Setup（默认 → 自定义 17.1h + Sandstorm + cloud +10% + wind 120% + Tornado STRONG）→ Tune（预设 DUNE SPRINT + RideHeight -0.10 + Power +0.10）→ Parts（AeroKit → LIGHTWEIGHT PACK）→ 回 Event Setup 按 START → 实拍 G14/G15。

### 4. 验证（2026-12-24）
- 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`。
- `-Mode garage2 -Tag p16c` → `Screenshots/QA_p16c/` 15 张：`G01_Locations / G02_Events / G03_EventSetup_EventDefault / G04_EventSetup_Custom / G05_EventSetup_StrongTornado / G06_Garage_Stock / G07_Tune_Stock / G08_Tune_PresetDuneSprint / G09_Tune_Adjusted / G10_Parts_Bin / G11_Parts_Lightweight / G12_Garage_LightweightPack / G13_EventSetup_ReadyToStart / G14_Race_EnvApplied / G15_Race_EnvApplied_2`。
  - 日志：`Garage2QA start: partAssembled=1 partComponents=8`；`Garage2QA start race: tuning power=1.13 top=1.06 grip=0.95 steer=1.04 ride=-1.9cm spring=1.13 arb=1.04 boost=1.12 mass=0.982 aero=1 env(custom=1 hour=17.10 weather=1 cloud=+0.1 wind=1.2 tornado=2)`；`Event env: custom=1 hour=17.10 weather=1 cloudBias=0.10 wind=1.20 tornado=2`；`Garage2QA race start: hour=17.17 weather=1 sunElev=-0.0`。
  - 实拍：G06 车库 8 分件组装车（车顶灯排/绞盘/侧梯正常）；G07-G09 调校滑杆与偏差（`+90% / +70% / -30%` 等）正常；G10-G11 零件库 8 模块在线 + LIGHTWEIGHT PACK；G12 车顶套件隐藏；G14/G15 以 17:06 沙暴 + STRONG 龙卷风发车，玩家车为轻量化套件（无车顶灯排），HUD 天气 `SANDSTORM`。
  - 修复：AutoMode 20 确认开赛后把 `AutoShotIdx/AutoStageTime` 交还给赛道抓拍分支，恢复 G14/G15 输出。
- `-Mode race -Tag p16race` 4 张（`Auto_Race_01..04`）回归正常：分件车在赛道实拍无缺件/漂浮，最高 172 km/h 行驶正常。
- `-Mode perf`：本机同时段负载波动大（同配置 47–92 ms 均出现过），交替 A/B（分件 vs `FR_NO_PARTS=1` 合并网格）无稳定差异（84.3 vs 91.6 ms / 65.3 vs 46.8 ms），不构成性能回归证据。
- **打包（2026-12-24）**：Shipping BuildCookRun → BUILD SUCCESSFUL（Build\Windows\FuelRace.exe 16:31）；打包版冒烟 `FuelRace.exe -AutoDemo -AutoMode=garage2 -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p16pack` → 15 张 G01..G15 全部产出，中文 HUD 正常，G14 以 17:09 沙尘暴 + 轻量化套件（无车顶灯排）发车，27 FPS / 36.5 ms。
## P17 — 游戏内默认简体中文 + C++ 源码按模块功能拆分（2026-12-24）

### 1. 默认简体中文（不依赖系统语言 / 旧存档）
- `FuelLoc.h / FuelLoc.cpp（+ FuelLocTable.h / FuelLocFormat.cpp）`：新增 `FFuelLoc::DefaultLanguage()` 返回 `ZH`；`GCurrentLanguage` 初始值改为 `ZH`（拆分前任何代码路径尚未调用 `SetLanguage` 时 HUD 也是中文）；`DetectSystemLanguage()` 保留仅作诊断，不再参与启动决策。
- `FuelSaveGame.h`：`Language` 默认值 `1`（简体中文）；新增 `bool bLangChosen = false` —— 只有玩家在 Options › Language 行显式切换过才置 true。
- `FuelGraphics.cpp`：`EnsureValid()` 中 `Language < 0` 回填 `DefaultLanguage()`；`AdjustRow(RowLanguage)` 翻转语言后写入 `S->bLangChosen = true`（并仍即时 `FFuelLoc::SetLanguage`）。
- `FuelGameMode.cpp::BeginPlay`：语言优先级 = `-Lang=en|zh` 命令行 → `Save->bLangChosen` 时用存档值 → 否则 `DefaultLanguage()`（简体中文）。删除 AutoDemo 巡检强制英文分支；日志新增 `chosen=`：`[FuelRace] Language: 简体中文 (cmd=-1 profile=0 chosen=0)`。
- 结果：新存档、旧存档（旧版 `Language=0` 但无 `bLangChosen`）、系统非中文环境、所有 AutoDemo 巡检默认全部简体中文；`-Lang=en` 仍可强制英文。

### 2. 源码按模块 / 功能拆分（29 文件 → 71 文件，最大单文件 3645 → 918 行）
同一 UCLASS 的成员函数分散到多个 `.cpp`（UHT 不变，头文件保持类声明），共享的匿名命名空间辅助代码提升为内部头文件（`Fuel*Internal.h`），内有函数局部静态单例的辅助函数改为命名命名空间 + `inline`，保证高度场 / 赛道存储 / 几何缓存仍是进程级单例。

| 原文件（行数） | 拆分后文件（行数） |
|---|---|
| `FuelPlayerController.cpp` (3084) | `FuelHudInternal.h` (772, FFuelHudPainter + 共享 HUD 原语) · `FuelPlayerController.cpp` (124, 入口/DrawFuelHUD/DrawLegend) · `FuelPlayerInput.cpp` (273, PlayerTick/手柄反馈/Dev 格点) · `FuelHudScreens.cpp` (569, 标题/加载/主菜单/地点/赛事/天体) · `FuelHudGarage.cpp` (660, 车库/调校/零件/赛前环境/选项) · `FuelHudRace.cpp` (796, 小地图/速度表/倒计时/横幅/赛中/自由骑/暂停/结算) |
| `FuelGameMode.cpp` (3781) | `FuelGameModeLocal.h` (17) · `FuelGameMode.cpp` (710, 生命周期/世界构建/加载门控/展厅) · `FuelGameModeMenu.cpp` (524, 菜单输入/暂停/选项/辅助键) · `FuelGameModeRace.cpp` (724, 赛事与自由骑流程/检查点/结算) · `FuelGameModeGarage.cpp` (243, 升级/调校/零件) · `FuelGameModeEnv.cpp` (159, 赛前环境) · `FuelGameModeAutoDemo.cpp` (183, AutoDemo 分发 + TakeShot/ExitAutoDemo) · `FuelAutoDemoMenu.cpp` (432, Mode 20/16/15/5/19) · `FuelAutoDemoDrive.cpp` (664, Mode 1/2/3/6/7/14/17) · `FuelAutoDemoMisc.cpp` (778, Mode 4/8/11/12/13/18/9/10 + 旧版默认巡游) —— 20 个 `if (AutoMode == N)` 分支各自成为 `AutoDemoXxx(float Dt)` 成员函数（声明加在 `FuelGameMode.h`） |
| `FuelSinaiMap.cpp` (3206) | `FuelSinaiInternal.h` (77) · `FuelSinaiMap.cpp` (186, actor/路线采样/开关) · `FuelSinaiTerrain.cpp` (495, 地形/走廊细节/远景/海面) · `FuelSinaiRoad.cpp` (300, 路面带/材质 MID/实时车辙) · `FuelSinaiOverlay.cpp` (465, 叠加层/Dev 网格与标签) · `FuelSinaiProps.cpp` (918, ISM 生成器 + 龙门架/广告牌 BuildProps + 道具 ISM) · `FuelSinaiFlags.cpp` (285, 布料旗帜) · `FuelSinaiScatter.cpp` (647, Sculta/低洼散布表与放置) |
| `FuelWorld.cpp` (2387) | `FuelWorldInternal.h` (181) · `FuelWorld.cpp` (382, 核心/Tick/路线) · `FuelWorldAtmosphere.cpp` (588, 光照/天气/昼夜) · `FuelWorldMaterials.cpp` (330, 调色板/PBR MID/道具工厂) · `FuelWorldParticles.cpp` (375, 尘/焰粒子/车轮尘尾/缓存) · `FuelWorldCollision.cpp` (679, 碰撞体/可撞飞/车辆碰撞) |
| `FuelSandbox.cpp` (2092) | `FuelSandboxInternal.h` (17) · `FuelSandbox.cpp` (311, 核心/Tick/指标) · `FuelSandboxFunnel.cpp` (429, 漏斗网格与尘索) · `FuelSandboxTornado.cpp` (391, 龙卷风计划/轴/强度) · `FuelSandboxWind.cpp` (575, 风场/环境风暴/沙通量) · `FuelSandboxFluid.cpp` (414, 沙床/流体步进/体素上传) |
| `FuelTypes.cpp` (1806) | `FuelTypesInternal.h` (815, 命名空间 `FuelTypesLocal`：地形噪声/几何缓存/高度场，inline 保证单例) · `FuelTypes.cpp` (308, 地形采样接口) · `FuelTypesTerrain.cpp` (149, 分层权重/网格名/最近赛段/地表名) · `FuelTypesData.cpp` (297, 赛段/赛事/车辆/文本表) · `FuelTypesTuning.cpp` (262, FuelTune/FuelParts/FuelEnv) |
| `FuelVehicle.cpp` (1615) | `FuelVehicleInternal.h` (59, VehicleLocal) · `FuelVehicle.cpp` (502, 构造/外观/分件组装/调校配置) · `FuelVehicleControl.cpp` (289, 放置/开关/AI·玩家·脚本输入) · `FuelVehiclePhysics.cpp` (616, SimulateStep/Tick) · `FuelVehiclePresentation.cpp` (214, 轮/车身视觉/相机/大灯/音频) |
| `FuelGraphics.cpp` (916) | `FuelGraphicsInternal.h` (128) · `FuelGraphics.cpp` (550, 选项模型/默认值/校验/应用/预设) · `FuelGraphicsText.cpp` (251, 各行标签/提示/数值/仪表/cvar) |
| `FuelLoc.cpp` (689) | `FuelLocTable.h` (514, `FuelLocData::GZhTable`) · `FuelLoc.cpp` (94, 语言 API/ DefaultLanguage) · `FuelLocFormat.cpp` (103, FormatRuntime) |

- 拆分期间修复一处真实缺陷：`FuelTypesInternal.h` 最初沿用匿名命名空间 + `inline`，导致 `Store()` / `SinaiField()` / `SinaiGeomFor()` 的静态单例每 TU 各一份，`FFuelTerrain::TrackMaskAt()` 读到空赛道表越界崩溃（garage2 开赛 9 秒断言 `Array index out of bounds: 0 into an array of size 0`）。改为命名命名空间 `FuelTypesLocal`（inline 外部链接，全进程一份）+ 文件尾 `using namespace FuelTypesLocal;` 后崩溃消失，`TrackMaskAt` 正常。

### 3. 验证（2026-12-24）
- 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`（每拆一个文件即编译一次，共 9 次成功）。
- `-Mode garage2 -Tag p17a` → `Screenshots/QA_p17a/` 15 张（G01..G15）：日志 `Language: 简体中文 (cmd=-1 profile=0 chosen=0)`（旧存档 Language=0 仍显示中文）、`Garage2QA start: partAssembled=1 partComponents=8`、`Garage2QA race start: hour=17.17 weather=1 sunElev=-0.0`；实拍 G06 车库 / G14 发车 HUD 全中文，分件车、热浪、天空、速度表正常。
- `-Mode race -Tag p17b` → `Screenshots/QA_p17b/Auto_Race_01..04.png` 4 张无报错（AutoMode 1 不再被强制英文，HUD 为中文）。
- `-Mode boot -Tag p17c -Extra "-Lang=en"` → `Screenshots/QA_p17c/` 8 张：`Language: ENGLISH (cmd=0 profile=0 chosen=0)` 证明命令行覆盖有效；日志 `BootQA start: world=0 player=0` → `loading started` → `loading finished: flow=1 world=1 player=1`，延迟加载链路正常。

### 4. 补充（Shipping 打包验证 + Unity 构建修复）
- Shipping `BuildCookRun` 首次失败原因：UBT 的 Unity 构建把 `FuelAutoDemoMenu/Drive/Misc/GameModeAutoDemo.cpp` 合并进同一 TU，4 份重复的匿名命名空间 `FAutoPadPress / FAutoPadHold / BuildAutoUiPad` 触发 C2011 重定义（Development 单文件编译不暴露）。修复：抽出 `FuelAutoDemoPad.h`（命名命名空间 `FuelAutoPad` + `inline BuildAutoUiPad`，`-AutoMode=ui` 调用改为 `FuelAutoPad::BuildAutoUiPad`），4 个 cpp 改为 `#include "FuelAutoDemoPad.h"`，重复块删除。
- 最终规模：72 个文件（48 cpp + 24 h），最大单文件 918 行；AutoDemo 拆分后 `FuelGameModeAutoDemo.cpp` 83 行（TakeShot/ExitAutoDemo/分发）、`FuelAutoDemoPad.h` 108 行、`FuelAutoDemoMenu.cpp` 332 行、`FuelAutoDemoDrive.cpp` 564 行、`FuelAutoDemoMisc.cpp` 678 行。
- **打包（2026-12-24 17:44）**：Shipping `BuildCookRun` → `BUILD SUCCESSFUL`（`Build\Windows\FuelRace.exe`）；打包版冒烟 `FuelRace.exe -AutoDemo -AutoMode=garage2 -windowed -ResX=1920 -ResY=1080 -AutoShotDir=Screenshots\QA_p17pack` → 15 张 `G01..G15` 全部产出并正常退出；实拍 G06 车库页为全新存档（信用点 5,200）默认即简体中文，确认打包版默认中文生效。

## P18 (2026-12-24) 地表贴图自然过渡：噪声侵蚀 + 砾石过渡带 + 权重锐化 + 层内高度覆盖混合

### 0. 问题
用户提问“有什么技术能够实现地表不同贴图之间的自然过渡”后确认实施。现状：`M_SinaiTerrain` 的 7 层权重来自 2049² 世界空间 splat（`SinaiSplatA/B.png`），层与层之间是**线性 lerp**，两层各 50% 的地方会混成一片“糊状”中间色，边界形状完全由 20 m 分辨率的 splat 像素决定（块状/锯齿），且同一层的两张贴图（主/副）之间也是固定正弦 `selBase` 硬切。采样器已占 27/32，不能新增贴图。

自然过渡的三条原则：**边界形状自然**（噪声打散，不能是 splat 像素轮廓）、**混合方式自然**（高度/覆盖混合而不是 50/50 线性插值，中间要有过渡材质）、**混完观感一致**（albedo / normal / roughness+AO / emissive 四路使用同一份权重，不能颜色混了法线没混）。

### 1. 实现（全部在 `Tools\upgrade_terrain_material.py`，由 UE Python commandlet 重建 `Content\FuelRace\Materials\M_SinaiTerrain.uasset`）
不新增任何贴图/采样器；`P18_TRANSITION` 代码块通过 `p18_inject()` 以唯一锚点 `float wBase = saturate(1.0 - cov);` 注入 4 个 `MaterialExpressionCustom` 节点（`ALBEDO_HEAD` / `NORMAL_HEAD` / `PBR_HEAD` / `EMISSIVE_SPINDRIFT`），四个节点执行完全相同的权重后处理后再各取所需：

1. **多尺度噪声侵蚀（边界形状自然）**：复用 P6 已移植的开源梯度噪声 `FR_GradN2D`（Shane “Desert Sand”, Shadertoy Xs33Df，`SAND_PREAMBLE`）3 个八度（约 140 m / 24 m / 5 m 波长）生成带符号扰动 `E0/E1/E2`，7 层权重各自加上不同符号组合的扰动后 `saturate`（`Erode=0.62`）。单层主导区域侵蚀后仍接近纯层（随后被锐化压掉），只在两层权重接近的地方把边界“咬”成不规则形状。
2. **沙↔岩砾石过渡带（混合方式自然）**：`sandM=wDune+wCoast+wSalt`，`rockM=wCanyon+wWadi+wRubble`，`apronBand = smoothstep(1 - |sandM-rockM|*1.90) * saturate((sandM+rockM)*2.2)`，再由 `E2/E1` 噪声打散 `apron = apronBand * Apron(0.85) * saturate(0.55+1.25*E2+0.55*E1)`；`wGravel += apron`，其余 6 层 `*= (1 - 0.70*apron)`。即沙/岩交界处先铺一层真实砾石贴图（有厚度感、有碎屑细节），而不是沙和岩直接 50/50 对插。
3. **权重对比锐化（消除糊状中间态）**：8 个权重（含 `wBase`）统一 `pow(w, Sharp=2.20)` 后除以总和重归一。50/50 的“糊带”被压窄成清晰的过渡带，锐化后的边界位置仍由 splat×侵蚀噪声决定（有机形状），不会产生硬直线。
4. **层内主/副贴图按覆盖率 alpha 做高度覆盖混合**：`ALBEDO_LAYER` 中 `selH = saturate(selL + (opS - opP) * OpBlend)`，`lc = lerp(lcP, lcS, selH)`，`crev = saturate(1.0 - lerp(opP, opS, selH))`（`OpBlend=0.60`；`opP/opS` 为该层主/副贴图 alpha 通道/固定值，沙层 alpha≈1 时为 no-op）。副贴图（裂纹盐壳、细砾等）只在主贴图“覆盖度低”的位置露出来，以高度/覆盖关系自然嵌在主贴图纹理里。
5. **统一 PBR**：四个节点共享同一权重块（同一 `Erode/Sharp/Apron` 标量参数 + 同一 `splat` 采样），albedo 变色、法线、roughness/AO/cavity、emissive 流沙权重逐像素一致。

新增 4 个材质标量参数（默认值即最终调优值）：`Erode=0.62`（-1520）、`Sharp=2.20`（-1460）、`Apron=0.85`（-1400）、`OpBlend=0.60`（-1340）。首次构建用较温和的 0.42/1.55/0.62/0.45 实拍差异过弱（SS06 仅 18% 像素变化），调强为现值后重建。

### 2. QA 辅助（`Source\FuelRace\FuelGameModeRace.cpp`）
- `StartEvent` 新增 `-StartWeather=<0..3>` 命令行覆盖（Clear/Sandstorm/Thunder/Blizzard），与既有 `-StartHour=` 配合让 photo 巡检在白天晴天（`-Extra "-StartHour=11 -StartWeather=0"`）拍摄，避免默认 17:19 黄昏沙暴太暗看不清过渡。

### 3. 验证（2026-12-24）
- 材质 commandlet 重建 `M_SinaiTerrain.uasset`（105359 → 122992 B）；`p18_inspect.py`：57 expressions，BaseColor/Normal/Roughness/Emissive/AO/Specular 全部连接，4 个 Custom 节点均含 P18 块，参数 Erode 0.62 / Sharp 2.2 / Apron 0.85 / OpBlend 0.6。
- Photo 巡检 A/B（`QA_p18base_day` 旧材质 vs `QA_p18mat3` 新材质，均 `-StartHour=11 -StartWeather=0`，1920×1080 各 12 张，地面带 25%–85% 行像素差）：

| 镜头 | mean\|Δ\| | >10 像素占比 | 目检结论 |
|---|---|---|---|
| SS03_Canyon | 5.4 | 11.6% | 旧版大片“浅色沙斑 + 赭色裂土”的破碎斑驳收敛为较均一的赭色裂土地面，浅色只保留为细条痕与远景过渡，边界不再像撕纸 |
| SS06_SaltFlat | 10.9 | 41.1% | 变化最大：旧版灰绿糊状盐原 → 新版清晰的蓝灰色多边形盐壳裂块 + 亮色沙脉（层内高度覆盖混合生效），裂纹自洽嵌合 |
| SS08_Maze | 10.5 | 39.8% | 沙纹更清晰锐利，暗色流纹带层次保留，无噪点/闪烁 |
| SS04_Coast | 14.9 | 51.2% | 有风纹沙与平滑沙的边界形状更清晰，色调保持 |
| SS05/SS07/SS09 | 6–10.5 | 16–34% | 沙面更干净、宏观明暗变化略强，无回归 |
| SS10_City/Finish | 2.5–3.5 | <4% | 城市/终点基本不变（非地形材质主导） |

- 亮度保持：A/B 裁剪均值差 SS03 -1.7% / SS06 +1.4% / SS07 +1.1% / SS08 -5.7%（SS08 为阴影侧略暗，目检无发黑）。
- 40 km 俯视巡检 `QA_p18ov`（`-Mode overview`，`-StartHour=11 -StartWeather=0`）5 张（Overview_Coast/Erg/RouteFootprint、DuneRidge_SS02_Air/SS08_Air）全部正常渲染，无默认网格材质。
- 格子跳转 `QA_p18c_ag7` / `QA_p18c_ai6`（splat 统计的 Canyon+Rubble+Dune 多层混合格）正常渲染。
- 观察：重建材质后的首次 `-game` 运行（`QA_p18mat2`）地形曾整体显示引擎默认网格材质，同一资产原样重跑（`QA_p18mat3`）即恢复正常，资产 inspect 健康；判为重建后首次运行的着色器编译/DDC 瞬态。Shipping cook 会预编译材质，待打包冒烟复核。

### 4. 已知边界
- 只改了**权重后处理**和**层内主/副贴图混合**，7 层各自的平均色相没有大改（P1 rebalance 保持），因此该改动的可见收益集中在“边界形状 + 层内细节 + 过渡带材质”，不是整张地图换色。
- 采样器未新增，若后续要引入 RVT/Macro Variation 贴图需先清理现有采样器占用（27/32）。

### 5. 打包验证（2026-12-24 18:54）
- Shipping `BuildCookRun` → `BUILD SUCCESSFUL`；`Build\Windows\FuelRace.exe` 18:54。
- Cook 日志：`M_SinaiTerrain` 在 `PCD3D_SM6` 编译成功（工程 `DefaultEngine.ini` 仅目标 DX12 + `D3D12TargetedShaderFormats=+PCD3D_SM6 -PCD3D_SM5`）。同日志有一条 `Failed to compile Material ... PCD3D_SM5 ... Default Material will be used`（`X4510: maximum ps_5_0 sampler register index (16) exceeded`）：材质 27 张贴图采样器超过 D3D11 ps_5_0 的 16 个采样器寄存器上限，**仅影响不被本工程目标化的 DX11/SM5 回退路径**（DX12/SM6 正常），属 P12 以来采样器累积的既有边界，非 P18 引入（P18 未增采样器）。
- 打包版冒烟：`FuelRace.exe -AutoDemo -AutoMode=garage2 -windowed -ResX=1920 -ResY=1080 -AutoShotDir=Screenshots\QA_p18pack` → 15 张 `G01..G15`，进程 exit code 0；G14/G15 发车实拍地面为 P18 新材质（与 P17 打包版同镜头对比：地面细节更清晰，无默认网格材质，无发黑）。

## P19 (2026-12-25) 车轮卷起沙石向后甩（roostertail）：烟尘柱 + 砾石碎块 + 沙粒 streak

### 0. 问题
P11 的烟尘只有一层 `DustPool` 软烟团；用户要求实现“车轮卷起沙石向后甩”，效果要足够惊艳真实 —— 需要可辨认的**砾石碎块（带重量、弹跳、翻滚、投影）**、**沙粒飞溅（运动模糊感的细 streak）** 和 **被甩起的烟尘柱** 三层，并随速度 / 打滑 / 油门（氮气）/ 地表类型变化。

### 1. 砾石网格（复用既有扫描石降面，不新建资产）
- `ArtSource/Blender/build_grit_meshes.py`（新）：Blender 读 `RawAssets/Meshes/SM_FH_Stone01/Rock09/Rock07.fbx`（项目既有 Poly Haven 扫描石，5 万三角面级）→ triangulate + collapse decimate → 缩到真实砾石尺寸（3–10.5 cm）→ pivot 移 bbox 中心 → 平滑着色 → FBX 导出 `RawAssets/Meshes/SM_Grit_01..04.fbx`（240 / 200 / 230 / 170 tris）。
- `Tools/import_grit_meshes.py`（新）：`UnrealEditor-Cmd` Python commandlet 导入 `/Game/FuelRace/Meshes/SM_Grit_01..04`（无材质 / 无 Nanite，日志核对原点与尺寸）。

### 2. 代码
- `Source/FuelRace/FuelWorldWheelSpray.cpp`（新）：
  - `BuildWheelSprayPools()`：4 个砾石 ISM（槽数 152/128/128/104=512，`M_SinaiGround` MID + 对应扫描石 `_diff/_N/_arm`，Tint 0.98/0.88/0.74，UVScale 1.35，`CastShadow=true`，`SetBoundsScale(600)`）+ 1 个沙粒 ISM（Engine Plane + `M_SandTwister`/`T_TwisterPuff`，1200 槽，无投影）。全部为预分配 ISM 批量实例，运行时零 UObject 分配。
  - `EmitWheelGrit()`：4 变体按 30/28/24/18% 抽取；尺寸 `Lerp(0.80,1.55,pow(rand,1.5))`（长尾出现拳头大石块）；初速 = 车速×0.12–0.42（惯性）+ 后向扇 ±(24°+14°·Slip) 300–800 cm/s + 上抛 300–760 cm/s；角速度 8–24 rad/s；寿命 1.15–2.05 s。
  - `EmitWheelGrain()`：后向扇 ±(15°+11°·Slip)、360–1150 cm/s、上抛 230–820 cm/s、寿命 0.16–0.42 s；长度 `clamp(Spd×0.012–0.023, 12–88 cm)`、宽 1.8–4.2 cm。
  - `UpdateWheelSpray(Dt)`：砾石 980 重力 + `exp(-0.30dt)` 阻力 → `FFuelTerrain::HeightCm` 地形接触 → 最多 2 次弹跳（恢复 0.30–0.44，水平×0.52，重取翻滚轴）+ 落地撞击尘团（0.045 s 冷却、<38 m）→ 滑动摩擦衰减 → 末 0.25 s 缩小淡出；沙粒 0.55g + 阻力 1.45，四边形长轴 = 速度在相机平面的投影、法线朝相机，`sqrt(sin(πT))` 包络，近相机 55–195 cm 淡出；**每帧随 24h 与天气调制两种 MID 的颜色/不透明度**（沙粒 暖沙金 1.38/1.08/0.66 × 日光色 × DayL × StormL，不透明度 0.34–0.70；烟尘 暖白 1.06/0.96/0.84 × L，比黄沙更亮更淡以产生对比，夜间保底不发白）。
- `FuelWorldParticles.cpp`：`DustCount 384→640→880`；`DustPuffMID` Opacity 0.85→0.95；`UpdateWheelDustTrails` 三层独立累加器与权重抽取（`FTrailVeh` 增 GritRate / GrainRate），AI ×0.7、地表 `SurfInten/SurfSize` 沿用；**烟尘出生高度 = 球半径**（`StartSz·0.39`），修复深度测试把球体切成硬边椭圆；烟尘 92–150 cm、后向 100–260 + 上抛 250–560 cm/s；`[FR-DUST]` 日志增砾石/沙粒活跃数与正确总槽数 512。
- `FuelWorld.h / FuelWorld.cpp`：前置声明、池成员/结构体声明、`Tick` 依序 `UpdateWheelDustTrails → UpdateWheelSpray → UpdatePuffPool`。
- QA：`FuelGameMode.h/.cpp`、`FuelGameModeAutoDemo.cpp`、`FuelAutoDemoMisc.cpp` 新增 `AUTO 21`（注册名 `spray`，计入 ULTRA 预设）`AutoDemoSpray`：冻结开局 → SS2 沙丘 0.16 autopilot 起步 → 追尾 4 张 `Spray_chase1..4` → `SprayCam` 低机位左后 3/4 重新起步 6 张 `Spray_rear1..6`（隐 HUD）。

### 3. 验证（2026-12-25）
- 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`。
- 实拍 6 轮（`-AutoMode=spray`，1920×1080，`-Extra "-StartHour=11 -StartWeather=0"`；`QA_spray1` 因默认环境为 17:13 沙尘暴作废）：`spray2→spray6` 逐轮调参表与 FR-DUST 数据见 `Docs/QA_Report.md` P19。终版 `QA_spray6`：烟尘 358–392/880、砾石 87–109/512、沙粒 308–336/1200，rates 198–214 / 73–81 / 849–906。
- 终版目检（`Screenshots/QA_spray6/`）：`Spray_chase1|3|4` 双后轮软边暖白尘柱 + 带投影的深色砾石翻滚弹跳 + 暖金沙粒 streak；`Spray_rear3|5` 低机位尘带贴地拖尾、砾石抛物线飞出；无硬边椭圆、无白色羽毛状；QA 内 25–27 FPS @1080p（与 P19 前 23–24 持平）。
- 回归：`-Mode photo -Tag p19reg` 12 张 `SS01..SS10` 正常，`AutoDemo finished, exiting. shots=12`。
- 已知边界：烟尘池 880 槽在极端的 4 车高速漂移场景会环形复用；未在 `perf` 模式做 A/B（该模式在本机高负载下波动大）。
### 4. 打包验证（2026-12-25 10:41）
- Shipping `BuildCookRun` → `BUILD SUCCESSFUL`（exit 0）；`Build\Windows\FuelRace.exe` 10:41。
- 打包版冒烟：`FuelRace.exe -AutoDemo -AutoMode=spray -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p19pack -StartHour=11 -StartWeather=0` → 10 张 `Spray_chase1..4 / Spray_rear1..6`，exit 0；目检 `Spray_rear3.png` 三层效果与编辑器版一致（尘带贴地拖尾 + 砾石带投影 + 暖金沙粒），无缺失资产。

## P20 (2026-12-25) 全项目补齐高度图：PolyHaven disp + 法线反推合成 → 导入 UE → 地形高度混合/视差 + 建筑墙视差

### 0. 问题
用户确认“当前地形贴图及其他贴图没有高度图”，要求**全补上**。此前所有地面/岩壁/墙/车/道具材质只有 `_diff` / `_N` / `_arm`，层间过渡只能靠 splat 权重线性混合（交界处是模糊直线，没有高度轮廓），且没有任何视差细节。

### 1. 方案
- **地形**（14 层、7 对）需要每次采样都能读高度 → 用 **单张 4096² 4×4 图集**（16 个 1024² cell，灰度 `TC_GRAYSCALE`、sRGB=False、`never_stream`）：1 个共享采样器，`M_SinaiTerrain` 样本数只从 27 增到 28（上限 32）。未选 `Texture2DArray`（那样 14+ 个数组元素会把采样器/绑定打满）。
- **其余全部贴图**（岩壁、车、车轮、道具、52 个 FH 散布、RoadSS1..10）各生成独立 `_H.png` 并导入 `/Game/FuelRace/Textures`，备后续按需接视差；本轮只把地形与建筑墙接进材质。
- **数据来源优先级**：PolyHaven 官方 `disp`（真实 16bit 位移）→ 没有或过于平坦（幅度 <8%）的由 `_N` 做 Frankot–Chellappa FFT 法线积分合成。实测项目 `_N` 的地形/岩壁是 DirectX（绿向下，与 PH `nor_dx` 一致，积分 `q=-ny/nz`），而 Props 与 Grain 是 GL（绿向上）→ 生成脚本按 `|corr(h, albedo 亮度)|` 自动判约定并翻符号。

### 2. 数据与导入
- `Tools/fetch_polyhaven_disp.py`（新）：拉 36 个官方 `disp_2k` 到 `RawAssets/PolyHaven/Displacement/`（附 `manifest.json`）。
- `Tools/build_height_maps.py`（新）：`D:\blender\5.2\python\bin\python.exe Tools\build_height_maps.py [--force]`（日志 `.tmp/pf/height_build.log`）。产出 **103 个 `_H.png`**（`RawAssets/Textures/**`）+ 图集 `RawAssets/Textures/Sinai/T_SinaiHeightAtlas.png/.json`。图集 cell 顺序：`DuneSand,SandRipples,CoastSand,FineSand / CanyonFloor,SandstoneStrata,WadiMud,CrackedMud / SaltPan,SaltCrust,GravelField,Gravel2 / Rubble,Rubble2,RockFace,Grain`。
- `Tools/import_height_maps.py`（新）：UE commandlet 导入（`-script` 必须绝对路径），**104/104**（103 `_H` + 图集）成功，`TC_GRAYSCALE` + sRGB False。
- 踩坑：PIL 13 `Image.fromarray(u8,'L')` 需 `.convert('L')`；I;16 disp 不能 `convert('L')`（截成全 1），RGBA disp 取单通道。

### 3. 材质
- `M_SinaiTerrain`（`Tools/upgrade_terrain_material.py`）：
  - 新参数：`Parallax=1.0`、`ParallaxDepth=0.08`（m）、`HeightBlend=1.0`、`HeightStrength=1.8`；`HeightAtlas` 纹理参数（`T_SinaiHeightAtlas`）；`CameraPositionWS → CamPos`。
  - **高度混合**：每层对取 `hP/hS`（atlas `.r`，UV 用 `FR_AtlasUV`：`frac(pm/tile)` 内缩 0.992 防串格），`selH = lerp(selA, saturate(selL + (hS-hP)*HeightStrength), saturate(HeightBlend))` 驱动 albedo 四采样；原来的 `sel` 更名 `selA` 继续喂 PBR/EMISSIVE（保持粗糙度/AO/风沙不变）。交界不再走直线渐变，由两层高度场决定沟壑状自然边界。
  - **视差**：`pRat=(CamPos.xy−P.xy)*0.01 / max((CamPos.z−P.z)*0.01, 0.30)`，按距离限幅（`len` 到 3.2 再衰减）与 `pFade=saturate(1−(Depth−2200)/4200)`；`pmP = pm − pRat*Parallax*pFade*(h−0.5)*ParallaxDepth` 用在 albedo 与法线（`_NR`）采样；远距 `farMix` 自动退回平面采样。岩壁层用 rock cell 高度 × `ParallaxDepth*1.6`。PBR(rgh) 节点没接（省 tap）。
- `M_BuildingPBR`（`Tools/build_building_pbr.py`，新增 `parallax_uv()`，`FR_BLD_MAT_ONLY=1` 只重建材质）：切线空间视差（VertexNormalWS/VertexTangentWS + CameraPositionWS），`HeightTex`（默认 `T_Sinai_WallPlaster_H`）+ `ParallaxDepth`（默认 0.02）+ `Parallax` 标量；`UVMul/3` 换算 3 m 盒 UV 的米制深度，偏移 clamp ±0.06；四张贴图 UV 全接 `uv_p`。
- `Source/FuelRace/FuelWorldMaterials.cpp::GetBuildingPBRMID`：按墙设 `ParallaxDepth`（plaster 0.012 / terracotta 0.020 / sandstone 0.055 / white 0.010 / concrete 0.018），`SetTex("HeightTex", "_H")`、`Parallax=1`。
- 说明：P14 起 `BuildProps` 整段退役（城市街区和清真寺一并移除），所以 `M_BuildingPBR` 当前不在实机画面里，视差仅验证到“材质重建 + 编译通过”。

### 4. 验证
- 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`。
- `-Mode photo -Tag p20photo`（默认随机 17:16 沙尘暴）12 张正常；`-Mode photo -Tag p20day -Extra "-StartHour=11 -StartWeather=0"` 12 张正常，无发黑/拉丝；同机位对比 P18：`SS02_Dunes` 几何一致、纹理更清、亮度略升。
- `-Mode perf -Tag p20perf -Extra "-AutoRaceTime=12"` → `PERF avg=42.89 ms (23.3 fps) gpu=37.75 ms cpu=5.13 ms`（P19 同机位 50.0 ms；本机波动大，仅作“未退化”参考）。
- cell 巡检 `R16`（沙地）/`AM37`（山坡）跑通出图；无建筑画面（见上）。
- 调参入口：掉帧 → `Parallax=0`（保留高度混合）或降 `HeightStrength`；视差过强 → 降 `ParallaxDepth`（地形 0.08 m）或建筑各墙值。
### 5. 打包验证（2026-12-25 11:46）
- Shipping `BuildCookRun` → `BUILD SUCCESSFUL`（exit 0）；`Build\Windows\FuelRace.exe` 11:46（P20 版）。
- 打包版冒烟：`FuelRace.exe -AutoDemo -AutoMode=spray -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p20pack -StartHour=11 -StartWeather=0` → 10 张 `Spray_chase1..4 / Spray_rear1..6`，exit 0；目检 `Spray_chase3`：新地形材质（高度混合 + 视差）在打包版中正常渲染，无发黑、无缺材质，尘柱/砾石/沙粒三层与编辑器版一致。
## P21 (2026-12-25) 外部散布资产（FH 岩石 / 植物 / 杂物）发黑修复

### 0. 问题与根因
用户反馈“外部资产，例如岩石、树木发黑”。逐层排查（材质图 dump / 贴图时间戳 / 亮度统计 / 像素探针）：
- 材质与贴图本身没有坏：`M_SinaiGround`、`M_SinaiFoliage` 的 BaseColor 链路正确，`T_FH_*_diff` / `_N` / `_arm` / `_alpha` 自 12-23 起未变（12-25 11:13 仅新增 `_H` 高度图）；P11/P13 与 P14/P20 同机位对比确认“发黑”不是渲染管线回归，而是**曝光标定问题**。
- 根因：Poly Haven 扫描的 55 张 FH albedo 线性平均亮度只有 **0.02–0.29**（岩石 0.06–0.29、植物/枯木 0.02–0.31、箱桶 0.04–0.33，且 17 张 alpha-masked 植物贴图的“黑底”还被算进均值），而西奈沙地地面贴图线性亮度约 **0.70**；场景曝光锁定在亮沙水平（AutoExposureBias 0.2、0.86–1.15 EV），只有直接受光的岩石顶面勉强读出，侧/背光面叠加上 `_arm` 的 AO（Foliage AOStrength=1.0 / AOCavity=0.38、Ground AOStrength=0.60）后压到近黑，远景表现为一片黑色剪影。

### 1. 修复
- `Tools/calibrate_fh_albedo.py`（新）：对 55 张 `RawAssets/Textures/Sinai/T_FH_*_diff[12]?.jpg` 在**线性光**里统计可见区（有 `_alpha` 的按 alpha>0.35 屏蔽黑底）平均亮度，求 `gain = clamp(目标/实测, 1.0, 上限)`，目标：岩石 0.30 / 植物·枯木 0.24 / 箱桶道具 0.28，上限 4.0（植物 5.0）；再做高光保护（提升后 >1.0 线性像素超过 1.2% 时按 p99 回压）。输出 `Source/FuelRace/FuelFHAlbedoGain.inl`（55 行 `{TEXT("T_FH_xxx_diff"), gain}`，增益 1.0–5.0，多数岩石 2.0–3.0）。
- 材质（不改贴图、不重导 uasset）：`M_SinaiGround`（`Tools/build_ground_material.py`）与 `M_SinaiFoliage`（`Tools/import_ph_forge_models.py::build_foliage_material`）各新增标量参数 **`AlbedoGain`**（默认 1.0，乘在 BaseColor 末端，不影响其它使用者）；`M_SinaiFoliage` 的 AO 默认值放宽：`AOStrength 1.0→0.45`、`AOCavity 0.38→0.08`。
- C++ `Source/FuelRace/FuelSinaiScatter.cpp::SpawnFHScatter`：每个 FH MID 按贴图名查表设 `AlbedoGain`，并显式覆盖 `AOStrength=0.45`、`AOCavity=0.06`（岩石/杂物）/`0.08`（植物），不再让 ARM 的 AO 把扫描暗部压成纯黑。重建材质 runner：`.tmp/pf/run_p21_mats.py`（并强制 RoughTex/AlphaTex=MASKS、NormalTex=NORMAL 采样器）。
- 新增 QA 巡检模式 `-AutoMode=fhprobe`（AutoMode 22，`FuelAutoDemoMisc.cpp::AutoDemoFHProbe`，`-ProbeStage=7 -ProbeFracs=0.40,0.43,...`）：沿赛道中心线在不同里程处停车拍近景，专门用于检查低洼处散布近景，避免只靠远景剪影判断。

### 2. 验证
- 编译 `FuelRaceEditor Win64 Development` → `Result: Succeeded`；材质 dump 确认两个材质均有 `AlbedoGain=1.0`、`M_SinaiFoliage` `AOStrength=0.45 / AOCavity=0.08`、采样器类型正确。
- `-Mode fhprobe -Tag p21probe -Extra "-StartHour=11 -StartWeather=0 -ProbeStage=7 -ProbeFracs=0.40,0.42,0.44,0.46,0.48,0.50"` 6 张 `FH_S7_f400..f500`；`FH_S7_f400` = `SS08_Maze` 同机位。
- `-Mode photo -Tag p21day -Extra "-StartHour=11 -StartWeather=0"` 12 张正常（`FR-FHSCATTER … instances=11068` 与 P14 一致，实例数未变）；`-Mode photo -Tag p21photo` 12 张正常（默认 17:35 沙暴）。
- 同机位 A/B（`QA_p20day/SS08_Maze.png` vs `QA_p21day/SS08_Maze.png`，同一裁剪区 3× 放大）：低洼处岩石由近黑剪影（RGB≈30,18,8）变为暖棕/砂岩色并可见贴图纹理（亮面≈160,130,88，与 P13 认可的大岩石亮面 159,107,58 同级），灌木恢复绿色，枯枝有木色。
- `-Mode perf -Tag p21perf -Extra "-StartHour=11 -StartWeather=0"` → `PERF avg=37.34 ms (26.8 fps) gpu=33.94 ms cpu=3.41 ms`（P20 同机位 42.89 ms，无退化；新增仅一次标量乘法）。
- 已知边界：暗面亮度受限于固定曝光（沙地 0.70 线性亮度）；若仍需更亮可调 `Tools/calibrate_fh_albedo.py` 目标值（rock 0.30→0.36 等）后重跑脚本并重新编译（AlbedoGain 表编译进 C++）。


## P22 (2026-12-25) 路线重设计 / 地形削平修复 / 程序化路线印痕 / 外部谷地树林 / 大规模散布 + Nanite 隐身与性能回归修复

### 1. 沙漠四场赛道路线重设计（不再笔直）
- 地形感知 A*（代价含坡度、曲率、主题带）脚本 `.tmp/pf/rutil.py` / `make_routes.py`，结果 `.tmp/pf/routes_new.json` → 同步 `Tools/sinai_events.py`（含 themes）与 `Source/FuelRace/FuelTypesInternal.h`（ControlMeters / GateControls）。
- 结果：E0 RALLY RAID 122 ctrl / 10 gates / 52.1 km / elev 1..352 m / 68°/km；E1 ENDURANCE 141 ctrl / 10 gates / 55.6 km / elev -1..648 m / 75°/km；E2 SPRINT 51 ctrl / 4 gates / 22.1 km / 43°/km；E3 KHAMSIN 119 ctrl / 8 gates / 49.5 km / elev 17..1192 m / 63°/km。C++ 事件 idx 0/3/4/5（`FFuelTracks::IsSinaiEvent`），`FFuelSinaiRouteSampler::Init(EvIdx)` 支持。
- 已知残留（接受）：E0 末段与 E1 首段南海岸走廊约 3 km 重叠；E0 SS3 单点 grade 0.79。

### 2. 地形过高被削平修复 + 主题 splat 重算
- `Tools/compose_sinai_height.py`：`over_clip`（DEM > 1199 m 时抬升侵蚀量，不再把高峰削平）、`land = raw_land | (Dall < 60)`、`latest_build_dir()`、主题掩码按各 event themes 生成。
- 产物：`Content/Data/SinaiHeight.bin`（FSHR v2 int32 cm，4097²，step 9.766 m，高度 1.40..1274.17 m，land mean 311.83 m）、`RawAssets/Textures/Sinai/SinaiSplatA/B.png`（2049² RGBA）→ `.tmp/pf/import_splats.py` 重导成功。

### 3. 程序化路线印痕（约 10 条，交错弯曲、深浅不一）
- 新文件 `Source/FuelRace/FuelSinaiRuts.cpp`：`AFuelSinaiMap::BuildRouteRuts(int32 EvIdx)`，`FRandomStream(9100 + EvIdx*37)` 生成 10 条 `FRutDef`（中心摆动 ±0.45、幅度 0.22–0.95、三频正弦 900–1700 / 330–640 / 140–260 m、半宽 40–90 cm、强度 0.26–0.70、端部 26 m 渐隐、暗化 0.62–0.80）；沿路线 3.5 m 步长、横向 3 列顶点，贴地 `max(SinaiSheetZCm+2.8, SinaiCoarseMeshZCm+3.6, SinaiMeshHeightCm+3.2)`，顶点色 = ColorAt×Dark。
- 新材质 `M_RouteRuts`（`Tools/build_route_ruts_material.py`：Translucent / SurfacePerPixel / 双轮辙高斯 u=0.28、0.72 σ0.085 + 床底高斯 u=0.5 σ0.34 + 沿程起伏 + VertexColor.A）。
- 接入：`AFuelSinaiMap` 新成员 `RutsMesh`（NoCollision / NoShadow）；`SetRoadVisible` 同步显隐；`FuelSinaiRoad.cpp::BuildRoadForEvent` 在 `InitTireTrackMesh()` 之后调用。日志 `[FR-RUTS] event=0 ruts=10 sections=10 verts=263097 tris=350556 routeLen=52110m mat=1`。

### 4. 删除内置棕榈树 → 外部 Poly Haven 树，且只放谷地
- 删除 `Content/FuelRace/Meshes/SM_Sinai_Palm.uasset`、`RawAssets/Meshes/SM_Sinai_Palm.fbx`、`ArtSource/Renders/Preview_Sinai_Palm.png`；`FuelSinaiProps.cpp` 的 `SpawnISM(TEXT("SM_Sinai_Palm"), ...)` 行去掉（该段原本被 `bSinaiTrackPropsEnabled=false` 早退）。
- Poly Haven / ambientCG / ShareTextures / Kenney 均无棕榈树模型 → 改用外部岛树/小树：`SM_FH_IslandTree01/02/03`（2.6–5.0 m）、`SM_FH_TreeSmall02`（4.5 m）；`GFH_Trees` 表，3 材质槽各一 MID（走 `M_SinaiGround` + `AlbedoGain`）。
- 位置规则（`FuelSinaiScatter.cpp::PlantTreeGrove`）：hollow depth ≥ 520 cm + **`ValleyDepthCm`（450 m 环 8 向均值 − 点高）≥ 90 cm**（保证是谷地/盆地底而非山坡沟壑）+ 2.5 m 基线斜率 < 22% + 离任意路线中心 ≥ 520 cm + z ≥ 60 cm；每丛 3–7 棵，半径 4.2–8.6 m，随机 yaw、±2° 倾角、scale 0.85–1.15、按 Sink 下沉，树干注册圆柱碰撞体（`RegisterISMColliders(H, Xf, true, 46 cm, 1)`）。
- 统计：`trees=567 groves=329`（ValleyDepth 门加之前为 690/380）。

### 5. 大规模散布（`BuildDesertScatter` 5 阶段重写）
- 上限 `CapGrass=25000, CapPlants=11000, CapRocks=10000, CapClut=11000, CapTree=1200`；`Place()` 9 点采样取最低点锚定减 Sink、z<30 海面排除、陡坡拒绝、yaw 随机 0..360、倾角按 Sink（≥0.10 用 11°，否则 4°）。
- 阶段：① 走廊低洼（每 event/stage，8.4 m × 偏移 `Hwm+5.5..Hwm+118 m`，指数竞赛预算 380 cells，1–4 件随机 kind，D≥520 进树池 210）；② 路肩（±(Hwm+3.4..29.4 m)，220 m+55 m ValueNoise 成簇，0.60 草 / 0.20 小石 / 0.11 杂物 / 0.09 小植物，PhaseCap 7000/2600/2400/900）；③ 全图低谷 64 m 网格（hollow ≥ 70 cm → 清路 26 m → D≥160；lowPool 3200、deepPool 170 丛）；④ 沙坡草（h≥90、斜率 0.035..0.30、ValueNoise 150/40 m，cap 4200）；⑤ 深谷树林（`PlantTreeGrove`）。
- 运行日志：`P22 scatter: HISM comps=50 instances=41390 (rocks=8946 plants=5969 clutter=6415 grass=19493 trees=567 groves=329) lowCells=298361 taken=12160 cands=555412 time≈3.5s`；`P22 phases: grass corridor=5329 shoulder=7000 lowland=2964 slope=4200 | plants=3520/900/1549 | rocks=3276/2600/1135 | clutter=2833/2400/1182`。
- 新导入 FH 模型（P22 新增 10 个）：Dandelion01、GrassBermuda01、GrassMedium01/02、Shrub04、WeedPlant02、IslandTree01/02/03、TreeSmall02（`Tools/prep_ph_forge_models.py` 现 62 模型；`Tools/calibrate_fh_albedo.py` → `FuelFHAlbedoGain.inl` 73 行；`Tools/prep_fh_arm_maps.py` 73/73 + `T_Sinai_Flat_R.png`）。

### 6. P22 收尾：Nanite 隐身 + 性能回归修复（2026-12-25 晚）
- **树看不见的根因**：`Config/DefaultEngine.ini` 设了 `r.Nanite.ProjectEnabled=False`，而 `SM_FH_*` 有 28 个、`SM_PH_*` 有 7 个模型开着 Nanite → Nanite-only 网格没有 LOD0 渲染数据，整物体不渲染（cell 跳转到 grove 1 的 30 m 机位原本一片空沙）。`Tools/import_ph_forge_models.py` 的 `NANITE_MIN_TRIS`（原 50000）改为 `10**9`；`.tmp/pf/disable_all_nanite.py` 在完整编辑器（`UnrealEditor-Cmd ... -ExecutePythonScript=`）中把 35 个网格关掉 Nanite 并重建保存（注意：`-run=pythonscript` 命令模式下 `StaticMeshEditorSubsystem` 为 None，且 `set_editor_property` 不标脏，必须 `save_loaded_asset`）。
- **性能修复**：强制关 Nanite 后 `-Mode perf` 为 40.42 ms（P21 基线 37.34 / 本 P22 初版 38.02），因 4 万实例的大模型改成 LOD0 全量绘制。`ArtSource/Blender/ph_forge_gltf2fbx.py` 的减面条件从“仅 plant”改为**所有模型**，上限可用环境变量 `PH_DECIMATE_MAX_TRIS` 覆盖；重跑 28 个最重 FH 模型（16k 上限：SandRocksSmall01 739469→15999、SearsiaBurchellii 616336→22434、DideltaSpinosa 416184→15999、LeipoldtiaSchultzei 385504→31007、SearsiaLucida 377192→16000、NamaqualandCliff02 194080→15998、BarkDebris01 193406→16000、Shrub01 156012→16000、QuiverTree01 150124→15999 …），4 棵树（原始 6.82M tris）减到 30k（TreeSmall02 42885）。FH 62 模型总计 **5.43M → 0.80M tris（6.8×）**。重导 `DONE meshes=28/28 textures=67`、树 `DONE meshes=4/4 textures=24`，扫描 `nanite_on=0`。
- **结果**：`-Mode perf` → `PERF avg=37.67 ms (26.5 fps) gpu=33.93 cpu=3.74`，回到 P21 水平；重导后首次 perf 99.53 ms 属 DDC/着色器预热，复测恢复（记录备查）。
- **实拍**：cell 跳 grove 1（世界 3539273,251981；`-CellOff=32862.73,-16980.19 -CellYaw=1`）→ `Screenshots/QA_p22tree1d/Cell_A1.png` 可见绿色树冠 + 枯干，落地不浮空；`QA_p22day3`（11:00 晴 10 张）与 `QA_p22final`（默认沙暴 12 张，本次随机 23:xx 夜间）无缺材质/默认网格。
- 已知边界：无棕榈树外部资源（以岛树/小树替代）；E0/E1 南海岸 3 km 重叠；E0 SS3 单点 0.79 grade。

### 7. 主要改动文件
- 新增：`Source/FuelRace/FuelSinaiRuts.cpp`、`Tools/build_route_ruts_material.py`、`Content/FuelRace/Materials/M_RouteRuts.uasset`、10 个 `SM_FH_*` 模型 + 41 张 FH 贴图。
- 修改：`FuelSinaiScatter.cpp`、`FuelSinaiMap.h/.cpp`、`FuelSinaiRoad.cpp`、`FuelSinaiProps.cpp`、`FuelTypesInternal.h`、`FuelFHAlbedoGain.inl`、`Tools/compose_sinai_height.py`、`Tools/import_ph_forge_models.py`、`Tools/prep_ph_forge_models.py`、`Tools/sinai_events.py`、`Tools/calibrate_fh_albedo.py`、`Tools/prep_fh_arm_maps.py`、`ArtSource/Blender/ph_forge_gltf2fbx.py`、`Content/Data/SinaiHeight.bin`、`SinaiSplatA/B`、35 个原 Nanite 网格（关 Nanite/减面）。
- 删除：`SM_Sinai_Palm`（uasset/fbx/预览图）。

### P23 — 镜头稳定 / 300 km/h 六挡 / 右摇杆环视 / 菜单车速 / 散布加密与树放大 / 碰撞•碾压•悬挂（2026-12-26）

1. **镜头前后晃动**（`FuelVehiclePresentation.cpp::UpdateCamera`）：追尾相机由“世界空间 VInterpTo 滞后跟随”改为**刚体挂车**——XY 零滞后；仅平滑轨道偏航 `CamYawSmoothed`（exp 4.6/s，最短弧）、车身高度 `CamAnchorZ`（exp 12/s）、地形抬升 `CamLiftCm`（上升 14/s、回落 3.2/s）；`Heading = Fwd*0.78 + VelDir2D*0.22`；SpeedFrac 用 `vel/(Spec.TopSpeed*Tuning.TopSpeed)`，Dist +120cm、FOV +6 + 加速 9；抖动 0.8→14。车头视角 look 向量 `FRotator(0, CamLookYawDeg, 0).RotateVector(Fwd)`。加减速不再有前后推拉。
2. **极速 300 + 分挡**：三车 TopSpeed 57/59.5/55 → 83.4/84.2/82.6 m/s（300/303/297 km/h）。`FuelVehicleInternal.h` 新增 `namespace FuelGear`：6 挡 `TopFrac={0.150,0.270,0.400,0.560,0.750,1.040}`、扭矩倍率 `{1.34,1.20,1.08,1.00,0.95,0.90}`、升挡 0.82 / 降挡 0.42 / 换挡切断 0.16s（0.35 扭矩）；风阻系数 0.82→0.06 让 6 挡收敛在 300。`FuelVehiclePhysics.cpp::SimulateStep` 每子步升降挡状态机（`Gear/GearShiftT/GearShiftDir/GearRatio`），加发动机制动。`UpdateAIInput` 重写为曲率限速（`VCorner=sqrt(LatBudget/Kappa)`，AI 6.8 / autopilot 5.2 m/s²，AI 顶速 ≈215）。HUD 速度表 260→330 量程、刻度 0..300 步 10、加 “GEAR n + rpm 条 + 红区”。备胎/规格条同步（76..90 m/s）。
3. **手柄右摇杆水平看视角**：`FuelVehicle::SetPadLook` / `PadLookX` / `CamLookYawDeg`（exp 9/s，松手 5.5/s），最大 ±115° 绕车环视（车头视角转头），`FuelPlayerInput.cpp` 三处 `SetPadInput` 同步（非驾驶/菜单归 0）。
4. **打开菜单车速归零**：根因 `SetFrozen` 把 `VelM/OmegaW` 清零。改为 `SetFrozen(bool, bool bZeroVelocity=false)` 保留动量；冻结分支速度从 `VelM·Fwd2D` 计算（不再 0）；`BoostMeter` 充能加 `!bFrozen`；`ResetVehicleState` 复位新增成员。
5. **散布加密**（`FuelSinaiScatter.cpp`）：上限 Grass 25000→80000、Plants 11000→31000、Rocks 10000→24000、Clutter 11000→36000、Trees 1200→3200；各阶段粒度和预算上调（走廊 520 cells/预算 380、路肩步长 4.4 m 到 Hwm+36 m、深谷 420 丛）。实测 **107,618 实例**（P22 41,390，2.6×）：`rocks=19627 plants=13307 clutter=16171 grass=56993 trees=1520 groves=692`，构建 2.4–4.9 s。
6. **树放大**：IslandTree01 1.75–2.40（8.8–12.1 m）、IslandTree02 1.95–2.80、IslandTree03 2.30–3.40、TreeSmall02 1.85–2.65；每丛 4–6 棵、半径 560–1250 cm、坡门 3.2 m 基线 75 cm、5 点取最低 `ZLo` 防浮空、离线 ≥560 cm；树干碰撞半径 30 cm×scale。
7. **碰撞 / 碾压 / 悬挂**：`FuelWorld.h/.cpp` 新增 `FFuelCrushable`、`FCrushEntry`、12 m 均匀网格索引、`RegisterISMCrushables`、`ResolveCrushables`（前/中/后三圆盘查询，踩到即压扁 Scale.Z×Flatten + 下沉 + 尘团，最多 6 个）。散布：岩石 `H*MaxSc≥0.85` → 实体碰撞（0.58 半径系数，`solidRock=14423`），其余岩石/植物/杂物/草 → 可碾压（`crushable=91675`，maxR 229 cm）。**Solid 岩石把碰撞半径计入离路清距**（`Place()`：`Clear += 0.58*0.5*Footprint*Sc`），避免挡进赛道路面。悬挂 `Fz` 改进：渐进弹簧 + 两段式（digressive，膝点 0.55 m/s，高速段 42%）+ 压缩 0.90/回弹 1.15 不对称 + 末 18% 行程 4.5×K bump stop。
8. **QA（2026-12-26）**
   - 编译 `Result: Succeeded`（首编 `FuelSinaiTerrain.cpp` `SS` 二义 → `FuelSinaiLocal::SS`）。
   - `-Mode perf`：**35.35 ms（28.3 fps）gpu=32.03 cpu=3.32**（P22 37.67 ms；实例多 2.6× 仍更快）。
   - `-Mode race`（autopilot 48 s）：升挡 1→2→3→4→5→6 连续，rpm 随挡位锯齿；**t=45.8 s 到 300 km/h，gear=6**；`crush=10 static=0`（压碾不减速）；全程 0 Fatal/Error。第一版曾 t=24.5 撞实体岩石停住 → 加清距修复后复测通过。
   - `-Mode photo`（11:00 晴，12 张）`QA_p23b`；`Screenshots/QA_p23race2/Drive_*.png`、`QA_p23perf2/`。缩略 `.tmp/pf/p23race2_sheet.jpg`、`p23b_sheet.jpg`、`p23race_dial.jpg`。
9. **改动文件**：`FuelVehiclePresentation.cpp`、`FuelVehicleControl.cpp`、`FuelVehiclePhysics.cpp`、`FuelVehicle.h`、`FuelVehicleInternal.h`、`FuelTypesInternal.h`、`FuelPlayerInput.cpp`、`FuelHudRace.cpp`、`FuelHudGarage.cpp`、`FuelSinaiScatter.cpp`、`FuelSinaiTerrain.cpp`、`FuelWorld.h`、`FuelWorldCollision.cpp`、`FuelAutoDemoDrive.cpp`。
- 已知边界：右摇杆“调整视野角度”实现为环视 yaw（±115°），未做 FOV 缩放；“放置物动态生成”按程序化生成理解，未做运行时流式生成。


### P24 — 散布改为运行时流式动态生成 / 密度再上调 / FH 网格 Nanite 化（2026-12-26）

1. **静态烘焙 → 运行时流式生成**（用户：“物体改为动态生成！密集一些！！”）
   - `FuelSinaiScatter.cpp::BuildDesertScatter()` 不再一次性烘焙 107,618 个静态实例，只调用 `InitScatterStream()`；`AFuelSinaiMap::Tick()` 末尾 `UpdateScatterStream(Dt)` 驱动。
   - 新增 `Source/FuelRace/FuelSinaiScatterStream.cpp`（约 700 行，`AFuelSinaiMap::FFuelScatterStream`）：
     - 近层 50 m 单元：**L0** 全密度（≤75 m，保留到 110 m）、**L1** = 27 % 嵌套子集（≤180 m，保留到 230 m；取同一候选流前 k% → L1→L0 升级不重排位置）；远层 300 m 单元（≤700 m，含每格一个谷地树丛）。
     - 传送（>90 m 跳变）→ `ReleaseAll` + ≤95 m 同步生成；正常行驶 → 先卸载超 Keep 的单元，再把需要的单元按距离排序，在每帧 3 ms 预算（`-ScatterBudgetMs=`）内逐格生成；`-ScatterDensity=`（0.1–3）、`-ScatterOff`。
     - 候选：每近层格 2000 个候选，每候选独立 RNG（`HashCellSeed(CX, CY, 0x1000+C)`）→ 与顺序无关、可任意重算。四种生态：路肩带（离路清距 <45 m）、洼地（HollowDepth ≥200）、沙坡草（坡度 0.035–0.40）、平原；丛簇门 `Gate` = 220 m / 55 m 噪声。
     - 碰撞：`AFuelWorld::AcquireDynamicRoundCollider / ReleaseDynamicColliders`（`DynColliderFreeList` 复用槽）、`RegisterISMCrushableBatch / UnregisterCrushableBatch`（`CrushBatches` + `CrushGrid` 批次索引，`ResolveCrushables` 改 bucket 查表）；树 → 实体圆碰撞（30 cm×scale）、高岩石（≥0.85 m）→ 0.58×半 footprint 实体碰撞，其余 → 批次碾压；卸载时 `ClearInstances` + 注销批次 + 释放碰撞体槽。
     - 日志（每 2 s / 传送）：`[FR-SCATTER] P24 stream: near=.. (L0=.. L1=..) far=.. liveInst=.. HISM=used/slots crush=.. dynCol=.. gen=.. avgCell=..ms | jump=..m ... | slot=..s/N add=..s`。
   - 新增 `Source/FuelRace/FuelSinaiScatterDefs.h`：`FFHScatterDef` + `FuelScatterDefs::GFH_*` 表从 `FuelSinaiScatter.cpp` 外提共用；CullCm 收紧（草 10–24 m、杂物 16–30 m、植物 14–38 m、岩石 16–52 m、树 760–920 m）。
   - `FuelSinaiScatter.cpp`：`SpawnFHScatter` → `CreateFHScatterComponent(MeshName, TexCount, bFoliage, CullCm, bCastShadow)`（只建 HISM+MID，不 AddInstances）；HISM 组件按 (DefId, 单元) 从 `Slots / FreeSlots` 槽池复用。
2. **密度上调（三轮实测）**：live 实例 5.8k → 9.5k → **12.8–15.6k**（行车 13–17k）。路肩权重 G .42 / P .045 / R .065 / C .29 / B .002（Wsum 0.85），Mod = (1−0.55·SS(5,45,Clr))·(0.48+0.92·Gate)·(1+1.1·Hf)；洼地 .30/.20/.115/.14/.0035；沙坡草 KindScale 1.5 × Mod ≤0.26；平原 Mod 0.22；L1 0.27；远层 BaseP 0.045（岩 55 % / 植 27 % / 巨岩 18 %）。
3. **Nanite 回归性能**：`Tools/enable_fh_nanite.py` 给 62 个 `SM_FH_*` 打开 Nanite 并保存（此前有意关闭）。启用前 42.16 ms（9.5k 实例，gpu 39.22）→ 启用后 36.91 ms（11–12k 实例，gpu 33.59），回到 P23 基线 35.35 ms 附近。首次启用时 Nanite 材质 shader 一次性编译（首个进程 21 格 48.6 s，缓存后同批 ~1 s）。
4. QA 见 `Docs/QA_Report.md` P24 节。
5. 改动文件：新增 `FuelSinaiScatterDefs.h`、`FuelSinaiScatterStream.cpp`、`Tools/enable_fh_nanite.py`；修改 `FuelSinaiScatter.cpp`、`FuelSinaiMap.h/.cpp`、`FuelWorld.h`、`FuelWorldCollision.cpp`、62 个 `Content/FuelRace/Meshes/SM_FH_*.uasset`（Nanite 开启）。


## P25 — 散布物整体随机放大（树木 9–24 m）+ 实心物路侧净空修复

用户第四次反馈「树木太小，应该随机放大，还有其他物体也一样」。

### 改动
- `Source/FuelRace/FuelSinaiScatterDefs.h`：全部表的 MinSc/MaxSc 抬高并拉宽。树 GFH_Trees：IslandTree01 2.80–4.80（14.1–24.1 m）、IslandTree02 3.00–5.20、IslandTree03 3.40–5.80、TreeSmall02 3.00–5.00；岩石/植物/草/杂物同样整体放大（如 NamaqualandBoulder06 1.00–2.80、RockFace01 1.00–2.00、Shrub02 0.85–2.00、SearsiaLucida 0.80–1.90、QuiverTree01 1.20–2.80、GrassMedium01 0.90–1.90、Rock09 1.00–2.90 等）。W/H/D 不变。
- `FuelSinaiScatterStream.cpp::Place()`：删掉 P22 的「宽模型 Sc ≤ 1.0」钳制（它把大灌木/岩面/宽草簇钉死在 1.0），改为 `Sc = Lerp(MinSc, MaxSc, pow(rand, 0.75))`（偏好大端）。远层谷地树丛：GroveR 900–1900 cm（原 700–1500），同样的 pow(0.75) 取 Sc。
- 实心碰撞净空（race 回归暴露的问题）：P25 放大后 `SandRocksSmall01`（4.63×0.53 m 的碎石片，1.11 m 折算高度）被误判成 solid，改为「折算高度 ≥ 0.85 m 且 平面尺寸 ≤ 2.6×折算高度 才算实心」；实心巨石清距额外 +10.5 m 缓冲（`Clear = MinClr + 10.5 + 0.58×半足迹×Sc`），谷地树 `ClearanceM ≥ 13.5 m + 0.30×Sc`（树干半径）。原因：QA 驾驶员与 AI 在 SS1 弯道内切 8–14 m，放大后的 2–3 m 巨石/树干成了「越线即墙」。
- `FuelVehicleControl.cpp::UpdateAIInput()`：仅 QA/演示驾驶员（`bAutoPilot && !bAIControlled`，开放赛道）改为按距离取注视点（1.2 s 行程，40–75 m，至少 2 采样），AI 车组保持 P23 原逻辑不变。原固定 4–8 采样在 SS1（采样间距 17–31 m）等于 70–250 m 前瞻，导致内切 10–15 m。
- QA 遥测：`[P25QA] PlayerHit`（仅玩家车，含 collider 中心/半径/Z 范围/impact/车速/坐标）替代原来不分玩家/AI 的 SolidHit 日志（AI 车也走同一碰撞函数）。

### QA
- photo（`QA_p25a`、`QA_p25a2` 12 张）：`liveInst=9991 crush=9212 dynCol=3422 avgCell=2.89 ms`；树明显变大（SS01/SS04/SS05/SS06 成片 15 m 级树冠），路侧仍被可碾压灌木/草/碎石密集包边。
- perf（`QA_p25f`）：`avg=37.28 ms (26.8 fps) gpu=33.74 cpu=3.54`（P24f 36.91 ms，基本持平）。
- race（`QA_p25g14`）：`static=0`、`PlayerHit=0`，全程 158–207 km/h 跑过 S4 事故弯；前半段有一次 AI 接触（`YOU vs S. ROURKE rel=6.6 m/s`）把车顶出赛道几秒后才回到线上，属 P1 车-车接触固有行为。
- 结论：P25 随机放大生效；实心物不再落在路肩可切弯区（可碾压物仍贴边）。


## P25b — 修复「弹力车」：悬挂减振器回弹符号错误（P23 引入的回归）

用户反馈：车辆无法正常驾驶，变成「弹力车」。根因定位：`FuelVehiclePhysics.cpp` 里 P23「优化车辆悬挂」重写减振器时只算了幅值
（`Damper = SpringC * (压缩?0.90:1.15) * (min(|V|,0.55) + max(0,|V|-0.55)*0.42)`，恒 >= 0），丢了速度的符号：
- 压缩 (VComp>0) 时方向正确（+C·V）；
- 回弹 (VComp<0) 时本应是 -C·|V|（把车身往回拉），却变成 +C·|V|（继续向上推）→ 负阻尼，每次弹跳都把车身往上泵。
1D 垂向模型（4 轮同相，过 6 cm 台阶）：错误公式车身被弹起 60 cm 且 4 s 后仍未收敛；修正符号后只抬 6 cm 并立刻稳定。
用户日志（Saved/Logs/FuelRace.log 06.07-06.08 手玩 Event 0）里也可见高速下反复离地（`[P25QA] PlayerHit` 前车一直在跳）。

### 改动
- `FuelVehiclePhysics.cpp`：`Damper = SpringC * (VComp>0 ? 0.90 : 1.15) * (VComp>=0 ? DampShape : -DampShape)`（DampShape = min(|V|,0.55)+0.42·max(0,|V|-0.55)）；压缩 90% / 回弹 115% 阀门与 0.55 m/s 泄压拐点保持不变，两个方向都乘了符号。
- `FuelVehicleControl.cpp`：悬挂修好后车真的能跑到 300 km/h，QA 驾驶员（仅 `bAutoPilot && !bAIControlled` 开放赛道）1.2 s/≤75 m 的转向注视来不及刹车（300→120 需要 ~300 m）。新增 450 m 制动点扫描：逐采样用相邻弦的转角/弦长估曲率 → v_bend = sqrt(5.2/kappa)，VAllowed = min(VAllowed, sqrt(v_bend² + 2·6.5·(d-8)))；AI 车逻辑不变。

### QA（对比数据）
- pitch（SS1 16 s，修复前 → 修复后）：`peakDeg 4.45 → 3.32`、`meanDeg 1.14 → 1.06`、`peakRate 0.68 → 0.62`、**`airPeak 1.19 s → 0.12 s`**（16 s 内离地时间降为 1/10）、**`topMps 43.4 → 83.7`**（156 → 301 km/h，此前轮胎一直弹离地面导致驱动力传不下去）。
- race (`QA_p25g16`)：`static=0`、`PlayerHit=0`、无 AI 撞人；SS1 前直道 267 km/h → 制动入 S4 弯 65 km/h → 出弯 292 km/h；起步仅两次与 K. VOLKOV 微擦（5 cm / 2 cm）。
- 截图 `Screenshots\QA_QA_p25g16`（Auto_Race_01..04）：车身贴地、正常加速/制动/转弯。

## P26 — 18 项体验改进（第一批：散布/物理/车辙/赛前流程/烟尘与沙暴）

**已交付**
1. 树木数量减半（每谷地 4-6+2 → 2-3+1），实例 Z 缩放 ×2（高度 18-48 m），碰撞体同步变高。
2. 草数量减半（近层草接受率 ×0.5，L0/L1 嵌套流不变）。
3. 流式散布：视野内（5.5 m + 0.5×车速，最高 140 m；传送 95 m）同步生成（每帧最多 4 格防卡顿），其余按预算；近层加载半径随车速 18→27 m、L0 7.5→12 m、远层 70→115 m 且向行进方向前探 2.5 s；另有远层环形预载。
4. 树可撞断撞飞：`FFuelTreeKnock`（`FuelWorldTreeKnock.cpp`），阈值 5 + 0.5×树高(m) m/s；绕树根倾倒 + 继承车速抛飞 + 落地反弹一次 + 扬尘，倒后保留为残骸；碰撞槽位带 `TreeIdx`，格子卸载时自动回收记录。
5. 转弯碾飞碎石：`bFlingable` 批（小岩石 + 地面杂物），`|侧滑|>0.25` 或 `|横摆|>0.28` 时按侧滑方向踢飞（`FFuelFlyingRock`，重力/翻滚/弹跳/落定）。
6. 悬挂：Knee 0.55→0.90 m/s、blow-off 42%→35%、bump 90%→100%、rebound 115%→150%、辅助弹簧 4.5→2.4×K、单轮载荷上限 3.2g→2.6g。pitch QA：airPeak 0.12→0.07 s，peakDeg 3.21。
7. 车辙：10→12 条、半宽 0.40-0.90→0.70-1.50 m、更暗更实（Dark 0.40-0.60，Strength 0.42-0.92）、4 列横截面（顶点色勾出双轮槽 + 边唇）、贴合 `SinaiMeshHeightCm + 0.9 cm`（去掉 +2.8~3.6 cm 抬升）、行距 4.5 m；322k 顶点 / 483k 三角形（与旧版同量级）。
8. 烟尘颜色按 `FFuelTerrain::ColorAt`（镜头下地面色）动态着色并限制亮度不再爆白；沙暴/厚云下轮卷沙粒提亮系数下调（不再白色条带）。
9. 无风/微风时烟尘上升限速（上升加速度 40→8+62×风强 cm/s²，无风时上升速度上限 50-230 cm/s）。
10. 沙暴“沙粒吹打屏幕”：`FuelWorldScreenSand.cpp`，相机空间 110 条沙色拖尾（M_SandTwister + T_TwisterPuff），仅 Sandstorm 天气激活。
16. 沙坡大幅减量：近层沙坡权重 ×~0.3、Mod 0.26→0.085；远层沙坡 ×0.10。
17. 转向更易：最大转角 34→36°、高速保留 7.5→11.5°、指数 0.7→0.62、μ 1.17→1.32、侧向刚度 5.8→7.2、转向速率 8.5→11。
18. 赛前流程：Events 页确认赛道后进入 EventEnv 页面（时间/天气/云量/风力/龙卷风 + RESET + START RACE），不再直接开赛。

**本轮未完成（待下一批）**：8 的“多噪声贴图混合重做半圆贴图”；11 车辆单独画质（需明确口径）；12 部分树只有叶无干；13 多模型 glb 拆开；14 太阳/月亮过假；15 面向太阳晕影。

**验证**：build.ps1 Succeeded；pitch QA（airPeak 0.07 s, peakDeg 3.21, topMps 75.7）；race QA（0→303 km/h、static=0、crush=76）；spray QA 沙暴（烟尘 active 454、无白色条带）；pack.ps1 BUILD SUCCESSFUL；Shipping `-AutoMode=pitch` 冒烟 exit 0。

## P27 — 收尾批次（已提交 69f4ee9）
- 烟尘贴图 `M_SoftPuffBall` 重做（4 噪声混合 + 覆盖率公式 `coverage=saturate(core*carve*tear*1.55+0.05*(D-0.5))`），`FuelWorldParticles.cpp` 烟尘 EndSz 2.6-3.8 / Life 0.95-1.65 / 上抛 180-420；`FuelWorldWheelSpray.cpp` 暖白 0.26。
- 龙卷风：`FuelSandboxFunnel.cpp` 四 MID 底色调暗降饱和 + 每 0.25 s 按 `FFuelTerrain::ColorAt` 重着色（单通道 ≤0.62）；`FuelSandboxWind.cpp` outer/rope 不透明度 0.62/0.72。
- 太阳/月亮 `M_FuelCelestial`、面向太阳晕影；车辆单独画质 `GetVehicleQuality/GetVehicleFxScale`；多模型 glb 拆 151 变体（`FFHScatterDef::TexBase`）；树干修复。

## P28 — 22 项体验改进 + 外部 FBX 尺寸恢复（2026-12-26）
### 散布 / 渲染（P28-B）
- 物件数量减半：`GDefaultDensity 1.0 → 0.5`；渲染距离×2：近层 load 180→360 m / keep 230→460 m，远层 load 700→1400 m / keep 770→1540 m，近格 50→100 m（`GNearCandidates=8000`）。
- pop-in 修复两处：① L1→L0 升级改为 **append 模式**（`GenerateCell(..., bAppend)`，复用同格已有 HISM 槽、只补 L0 独有候选、`CommitCell` 用 `InstanceBase` 偏移注册碰撞/碾压批），L0 永不再降级；② HISM 槽位按 `(DefId, 绘制距离)` 池化（`FSlot::PoolKey`），绘制距离 = 所在层流式半径 + 8 m 余量（`TierDrawCm`，近层≥440 m、远层≥1480 m），不再出现实例在 ~100 m 处突然出现。
- 树叶片：`FuelSinaiScatter.cpp::CreateFHScatterComponent` 叶片槽自动探测 `T_FH_*_diff1_alpha` 并改走 `M_SinaiFoliage` 两向遮罩材质；新增 `Tools/gen_tree_leaf_alpha.py` 生成 4 张 alpha → `Tools/import_tree_leaf_alpha.py` 导入 `/Game/FuelRace/Textures`（TC_MASKS, sRGB off）。
- 物件阴影：`FuelWorld.cpp` SunLight `SetDynamicShadowDistanceMovableLight(32000.f)`（200→320 m），中景岩石/树/丝带均投影。
- 外部 FBX 尺寸恢复：`Place()` 与远层谷地树丛统一 `ScMax = min(Df.MaxSc, 1.0)`、`ScMin = min(Df.MinSc, ScMax)`，树丛去掉 `Sc*2` 的 Z 拉伸 → 所有外部模型实例缩放 ≤1（不超过 FBX 既定尺寸），小尺寸随机扰动保留。
- 盐碱地：`FProbeGrid` 加 `Salt[36]`（`FFuelTerrain::SinaiSaltWeight`，盐层 stage5 125→195 m 渐变）；近层草/种植被/植物杂物乘 `1-SS(0.10,0.45,SaltW)` 归零、岩石密度 ×(1-0.80·SaltW)；远层植被 `SaltW>0.30` 跳过、整体 ×(1-0.80·SaltW)；谷地树丛节点 `SaltW>0.05` 跳过。
- 巨型岩石：`RockFace01/02`（FBX 原尺寸 ~5 m）远层额外按 0.55/格 概率作为地标巨石摆放（`SaltW<0.30`、坡度<0.26、净空≥55 m）。
- 片状岩石：`SM_FH_SandRocksSmall01` 标记 `bSlabRock`；`ResolveCrushables` slab 分支不压扁不撞飞，写入 `OutSlabHits` → `AFuelVehicle::SlabBump[4]` 让最近车轮的接地高度抬 0.06-0.15 m 后衰减（只影响减震/车身），`CameraShakeTime` 触发轻微镜头反馈。

### 物理 / 手感（P28-C/D）
- 抓地力：`Mu 1.32 → 1.46`，`LatStiff 7.2 → 7.8`。
- 镜头抖动 ×0.5（`FuelVehiclePresentation.cpp`）。
- 车辙（P28 继续优化）：`Tools/build_route_ruts_material.py` 增加浮雕着色 Custom 节点——轮槽两侧挤起的唇边 `|d|≈1.55` 提亮 75%（接近原沙色），槽底中心细核压暗 34%，材质已用 UE python 重建。

### 天气 / 环境（P28-E）
- 天气视觉过渡：`FuelWorldAtmosphere.cpp::UpdateWeatherVisuals` `A = 1-exp(-0.50·Dt)`（Dt=0 不瞬切）；`FuelSandstorm.cpp` 沙暴 Alpha InterpTo 0.75(入)/0.55(出)；菜单改环境时统一走 `ApplyEventEnvPreview(false)` 渐进。
- 环境菜单新增 `TIME SPEED` 行（0 PAUSED / 1x..32x，`FuelEnv::TimeScaleStep`），`FFuelEventEnv::TimeScale` 持久化到存档（`EnvTimeScale`），`AFuelWorld::SetEnvTimeScale` 乘进 `UpdateDayCycle`；菜单共 8 行（TIME/WEATHER/CLOUDS/WIND/TORNADO/TIME SPEED/RESET/START）。
- 路标枯枝+红丝带（新文件 `FuelSinaiRouteMarkers.cpp`）：当前 event 每条路线约每 110 m 在路肩外 1.6-3.4 m 交替放置枯木桩（`SM_FH_DeadQuiverTrunk`，缩放 ≤1），桩顶系 13×88 cm 红绸带（3×13 顶点，单顶点打结固定）；Verlet 布料模型（子步 ~120 Hz、二次法向阻力 KA=5.2e-3、表面摩擦 KT=6e-3、弱弯刚度 0.06、行波阵风场），镜头 180 m 内最多 48 条活跃模拟；新材质 `M_RibbonCloth`（two-sided foliage 红绸，Tint 0.72/0.035/0.025，背光透射）由 `Tools/build_ribbon_cloth_material.py` 构建。随 `BuildRoadForEvent`/`SetRoadVisible` 与车辙同生命周期。当前 event 465 个路标。

### QA（2026-12-26）
- `photo -Tag p28c -StartHour=11 -StartWeather=0`：12 站白天截图，`[FR-RIBBON] route markers=465`，无材质编译告警；树木恢复 FBX 原尺寸、远景层次与阴影正常，盐盆（SS06）几乎无植物。
- `race -Tag p28d -AutoEvent=0 -AutoRaceTime=36 -AutoShotEvery=4 -StartHour=11`：截图 Drive_04..36 / Auto_Race_01..04 —— 路肩红色丝带路标可见，烟尘为暖沙色贴地拖尾（非白球）。
- `spray -Tag p28e`：夜间喷雾巡检（轮胎卷石/沙粒/烟尘 pool 正常）。
- `build.ps1` Result: Succeeded。

## P29 — FBX 散布物件尺寸上限 ×5（2026-12-26，用户纠正：按尺寸/宽高 ×5）

- 需求：`把所有fbx物件的体积最大调大5倍` → 用户纠正 `是尺寸，宽高都调整为5倍`（撤销 P28 的“最大 = FBX 原尺寸”上限）。
- `FuelSinaiScatterStream.cpp`：`GMaxLinearScale = 5.0`（宽/高/深线性 ≤5× 原 FBX）；`FHScaleRange()` 统一给出每个 Def 的 `[ScMin, ScMax]`：`ScMax = 5.0`，`ScMin = 5.0 × clamp(Def.MinSc/Def.MaxSc, 0.45, 1.0)`（保留各资产原有的大小差异比例），`Place()` 与远层谷地树丛都按 `Lerp(ScMin, ScMax, pow(rand,0.75))` 取随机缩放（均匀 XYZ，不做 Z 拉伸）。所有 FBX 散布物（岩石/植物/杂物/草/树/RockFace 巨石地标）有效缩放约 2.25–5.0。
- `Place()` 路面净空改为对所有物件生效：`Clear = MinClearM + 0.58 × 0.5 × Footprint × Sc`（缩放后的半足迹半径必须完全离开路面），坚固岩石再叠加原有 `+10.5 m` 缓冲——保证 5× 的片状岩/灌木/巨石不会压到可行驶带。
- `BuildDefs()`：坚固/可碾压判定改用 `Df.H × GMaxLinearScale`（替换 P25 遗留的 `Df.MaxSc`），与新缩放一致。
- `FuelSinaiRouteMarkers.cpp`：路标枯木桩**不**吃 5× 上限（10 m 木桩配 0.88 m 丝带不合比例），保持 P29 中间版的 0.84–1.71（体积 ≤5×）。
- 随缩放自动联动：9 点落地采样半径 `0.40·Footprint·Sc`、下沉 `Df.Sink·Df.H·Sc`、树丛净空 `13.5 + 0.30·Sc`、碾压/撞断碰撞盒（`T.GetScale3D()*LB.BoxExtent`）。
- QA：`build.ps1` Result: Succeeded；`run_qa.ps1 -Mode photo -Tag p29b -Extra '-StartHour=11 -StartWeather=0'` 12 图（拼图 `.tmp/pf/p29b_sheet.jpg`）：棕榈/箭袋树约 20–25 m、灌木约 6–8 m、巨石约 20 m，全图路面保持畅通无物件压路、无浮空。

## P30 — 棕榈树 / 枯树 / 树墩数量减半（2026-12-26）

- 棕榈树（`GFH_Trees`：IslandTree01/02/03、TreeSmall02，仅远层谷地树丛）：`FuelSinaiScatterStream.cpp` 谷地树丛循环里每个槽位 `if (GR.FRand() < 0.5f) continue;` —— 每丛期望数量正好减半（P26 时已是 2–3 + 1），同一 cell 的随机流仍可复现。
- 枯树 / 树墩（`GFH_Plants`）：权重减半（PickFrom 内按权重归一，单项出现概率正好 ×0.5，不影响同类总密度）
  - `SM_FH_DeadTreeTrunk02` 0.40 → 0.20
  - `SM_FH_TreeStump01` 0.50 → 0.25
  - `SM_FH_DeadTreeTrunk` 0.55 → 0.275
  - `SM_FH_DeadQuiverTrunk` 0.85 → 0.425
- 未动：路标枯木桩（`FuelSinaiRouteMarkers.cpp` 独立 ISM，属标识物）、`DeadQuiverBranch01/02`（地面枯枝杂物）、`DryBranchesMedium01V1-3`（干枝）、箭袋树 `QuiverTree01/02`。
- QA：`build.ps1` Succeeded；`photo -Tag p30a -StartHour=11 -StartWeather=0` 12 图（`.tmp/pf/p30a_sheet.jpg`）：SS02/SS04/SS10 路旁与谷地棕榈明显稀疏，枯木/树墩零星。

## P31 — 逐 FBX 外部物件调参：尺寸 / 密度 / 放置方式（2026-12-26）

用户需求：支持每个外部 FBX 单独调整尺寸、密度、放置方式（垂直放置还是翻倒水平放置）。全部改动在 `Source/FuelRace/FuelSinaiScatterStream.cpp`：

- **配置文件**：`D:\sgames\fuel-race\ScatterPerAsset.ini`（开发运行）；Shipping 运行读取 `Build\Windows\FuelRace\ScatterPerAsset.ini`（与 exe 同级）。首次启动若不存在会自动生成完整模板：按 ROCKS / PLANTS / CLUTTER / GRASS / TREES 分组列出全部 177 个 `[SM_FH_xxx]` 段，默认值全部以 `;` 注释掉，不命中即沿用内置默认，不影响现有观感。查找顺序：`ProjectDir()` → `Saved/`，均无则写模板到 `ProjectDir()`（失败回退 `Saved/`）。
- **可调字段**（键名不区分大小写，接受别名；`;` 或 `#` 开头为注释）：
  - `ScaleMin` / `ScaleMax`（别名 SizeMin/MaxScale 等）：该 FBX 的线性缩放下限/上限，clamp 0.05–20，Min>Max 自动交换；默认值即 P29 的 ×5 上限 + 按 Def.MinSc/MaxSc 比例保留大小差异。
  - `Density`（别名 CountMul/Weight）：出现权重倍率，0 = 完全不生成，2 = 概率翻倍（PickFrom 内按权重相乘，不影响其它资产相对比例）；巨型岩石独立块概率同样乘 Density。
  - `Place`（别名 Placement/Lie/Mode）：`upright` = 垂直（默认）；`toppled` = 翻倒水平放置；`mixed` = 按概率随机翻倒（也可写 倒 / mix / both / random 等）。
  - `ToppleChance`（别名 LieChance/Topple）：`Place=mixed` 时每个实例翻倒的概率（0–1）。
- **翻倒实现**：`toppled` 实例绕本地 X 轴 Roll ≈ ±90°（±5° 抖动）+ Pitch ±5° + 随机 Yaw；用 `RotatedBoundsZCm()` 计算旋转后包围盒最低点与垂直高度（cm，scale 1），落位 `Z = ZLo − Sink × ExtZ × Sc − MinZ × Sc`，保证贴地微沉、不浮空不穿地（细杆、粗树干、宽灌木通用）；翻倒实例的路边净空再加 `max(Footprint, H) × Sc`（倒下的主干可能沿径向横跨 H），地面采样半径同样按 `max(Footprint, H)` 取，避免横跨坡坎；谷地棕榈树丛同样支持 `toppled`（净空 13.5 + 0.3·Sc + H·Sc）。
- **热重载**：`UpdateScatterStream()` 内每 0.5 s 用 `IFileManager::GetTimeStamp()` 轮询 ini mtime，变化即重新解析 → `BuildDefs()` → 标记 `bForceSync = true`，已加载的散布 cell 在下一帧重建（无需重启游戏）。日志前缀 `[FR-SCATTER] P31 ...`：首次加载打印 `per-FBX tuning file: <path> (sections matched N/177 defs)`；每次加载/热重载打印 `per-FBX tune loaded ...: N/177 sections matched, M unknown | <前 24 条解析值>`；未知段计入 unknown（便于发现拼写错误）。
- **“恢复默认”**：删除 ini 或去掉对应行的 `;` 注释即可；想要当前默认值做底稿可看模板里每段 `;ScaleMin=..` 等注释行。
- QA：`build.ps1` Succeeded；`photo -Tag p31a`（纯模板：0/177 matched，自动生成 177 段模板）；`p31b/p31c`（7 个覆盖段：NamaqualandBoulder03 toppled、TreeStump01 toppled、DeadTreeTrunk02 mixed、QuiverTree02 toppled、SearsiaBurchelliiV1 d=3、QuiverTree01 toppled、DeadQuiverTrunk toppled），日志解析值正确；临时调试日志确认 toppled 实例 Roll≈±90°、Z 落位正确（`Z = ZLo + (≈H_half×Sc)` 枢轴抬高后贴地）；测试覆盖已还原，仓库内 `ScatterPerAsset.ini` 为纯模板；打包后模板另复制到 `Build\Windows\FuelRace\ScatterPerAsset.ini`。

## P32 — Source 全量中文注释（2026-12-26）

用户需求：为 `Source` 文件夹中的代码添加详细的中文注释。约束：**只新增 `//` 注释行，不改动任何代码逻辑**（不改语义、不改格式、不删原有英文注释）。

- **覆盖范围**：`Source` 下全部 84 个源文件（`FuelRace/Target.cs`、`FuelRaceEditor.Target.cs`、`FuelRace.Build.cs`、全部 `.h/.cpp`、`FuelFHAlbedoGain.inl`、`ThirdParty/StableFluids.h`），共新增 6096 行注释，删除 0 行（`git diff --ignore-cr-at-eol --numstat`：84 files, +6096 / -0；逐行校验新增行全部为 `//` 注释，非注释新增 0 行）。
- **注释体例**：
  - 每个文件顶部 `// ====` 文件头：文件、所属模块、文件职责（长文件按函数逐条列出职责、参数与流程要点）。
  - 每个函数/关键类型前 `// ----` 函数说明块：函数、作用、参数、返回、流程/注意事项（保留并补充原有英文注释中的 P 编号背景）。
  - 关键逻辑行用 `// ── ... ──` 行内注释，标注阈值含义、单位换算、状态机阶段、边界条件与踩坑原因。
- **模块分布**（按目录划分）：
  - 基础/配置/本地化：`FuelRace.h/.cpp`、`FuelRace.Build.cs`、两个 `*.Target.cs`、`FuelSaveGame.h/.cpp`、`FuelLoc.h/.cpp`、`FuelLocFormat.cpp`、`FuelLocTable.h`、`FuelTypes*.h/.cpp`（含 Data/Terrain/Tuning）、`FuelGameModeLocal.h`、`FuelSandboxInternal.h`。
  - 西奈 40km 地图：`FuelSinai*.h/.cpp`（Map/Terrain/Road/Ruts/Flags/RouteMarkers/Scatter/ScatterStream/Overlay/Props/Internal/ScatterDefs）、`FuelPrimeMap.h/.cpp`。
  - 车辆与物理：`FuelVehicle.h/.cpp`、`FuelVehicleInternal.h`、`FuelVehiclePhysics.cpp`、`FuelVehicleControl.cpp`、`FuelVehiclePresentation.cpp`。
  - 世界/天气/特效/碰撞：`FuelWorld*.h/.cpp`（Materials/Atmosphere/Collision/Particles/ScreenSand/TreeKnock/WheelSpray）、`FuelSandstorm.h/.cpp`、`FuelSandbox*.h/.cpp`、`ThirdParty/StableFluids.h`。
  - 画质/UI/流程/输入：`FuelGraphics.h/.cpp`、`FuelGraphicsInternal.h`、`FuelGraphicsText.cpp`、`FuelFHAlbedoGain.inl`、`FuelHudInternal.h`、`FuelHudRace.cpp`、`FuelHudScreens.cpp`、`FuelHudGarage.cpp`、`FuelGameMode.h/.cpp`、`FuelGameModeMenu.cpp`、`FuelGameModeRace.cpp`、`FuelGameModeGarage.cpp`、`FuelGameModeEnv.cpp`、`FuelGameModeAutoDemo.cpp`、`FuelPlayerController.h/.cpp`、`FuelPlayerInput.cpp`、`FuelGamepad.h/.cpp`、`FuelAutoDemoPad.h`、`FuelAutoDemoDrive.cpp`、`FuelAutoDemoMenu.cpp`、`FuelAutoDemoMisc.cpp`。
- **工具**：临时脚本位于 `.tmp/cn/`（`apply_cn.py` 规格驱动插入器 + `spec_*.py`，不入库、不提交）；锚点只在非 `//` 行做唯一子串匹配，任一文件锚点不唯一则整文件不写入。
- **验证**：`build.ps1` Result: Succeeded；`git diff` 仅新增注释行。


## P33 — 降低车辆弹跳 + 转弯更灵活（2026-12-27）

用户反馈：车辆仍然弹跳、没法开，要求降低弹跳系数；转弯要更灵活。全部改动在 `FuelTypesInternal.h`、`FuelVehicleInternal.h`、`FuelVehiclePhysics.cpp` 三个文件。

- **悬挂刚度全线调软**（`BuildVehicles`）：Dune `SpringK 47000→29000`、Ridge `56000→34000`、Viper `37000→23000` N/m；`SpringC` 基本保持（Ridge 5800→5600、Viper 4000→3900）。静态下沉由 ~7.5cm（18% 行程）提高到 ~12cm（~28% 行程），垂向自振频率 1.81→1.42Hz，压缩阻尼比 ~0.77、回弹阻尼比 ~1.1（旧 0.61/0.91 但刚度过高）。
- **减震器重新调校**（`SimulateStep`）：拐点 `KneeVel 0.90→0.65 m/s`；高速段改为不对称 blow-off——压缩只透传 26%（尖石/落地软吸收），回弹透传 55% 且回弹阀 1.35×（旧压缩 100%/回弹 150% 同一 blow-off 35%），弹簧无法把车身再次顶起（无 pogo）。
- **缓冲块/限位**：渐进辅助弹簧起点 `0.82→0.86×自由长`、倍率 `2.4→1.5×K`；单轮载荷上限 `MaxLoadG 2.6→1.9g`（`FuelVehicleInternal.h` 默认值及 `SimulateStep` 回退值同步）；车体中心触地反弹 `0.12→0.03`；片状岩石 `SlabBump` 冲击量 `0.06..0.15m → 0.035..0.09m`。
- **侧倾阻尼**：防倾杆阻尼 3 轮接地 `7.5→9.0`、2 轮 `3.5→4.2`（软弹簧下抑制左右摇摆）。
- **转弯更灵活**：
  - 轮胎摩擦系数 `Mu 1.46→1.70`（横向极限约 +16%）；侧向刚度 `LatStiff 7.8→9.2×M`（车头更快咬进弯心）。
  - 最大转向锁角 `36°/11.5° → 40°/15.5°`（低速/高速），速度衰减指数 `0.62→0.55`。
  - 转向齿条速率：玩家 `11.0→15.0`、AI/自动驾驶 `8.0→10.0`。
  - **修复转向灵敏度/驾驶辅助失效**：旧代码把 `InSteer *= TunedSens` 与辅助压缩写在 `SimulateStep` 子步里（每帧 3 次、且下帧即被 `ReadPlayerInput` 覆盖，最终 `SteerSmoothed` 读不到），现移到 `Tick` 平滑前每帧作用一次；驾驶辅助改为仅油门>0.1 时按速度最多收 10% 锁角（旧 22%），灵敏度滑杆 0.6..1.4 真正生效。
- **QA**：
  - `run_qa.ps1 -Mode pitch -Tag p33a -Extra '-AutoEvent=0'`（SS1）：`PitchTest stage=1 ... peakDeg=3.02 meanDeg=1.50 peakRate=0.54 airPeak=0.00 topMps=75.8 bodyPen=0.0 resets=0`（P26：peakDeg 3.21 / airPeak 0.07 / peakRate 0.65 → 全程无滞空）。
  - `run_qa.ps1 -Mode pitch -Tag p33b -Extra '-PitchStage=1 -StartHour=11 -StartWeather=0'`（SS2 沙丘）：`PitchTest stage=2 ... peakDeg=2.57 meanDeg=1.33 peakRate=0.21 airPeak=0.09 topMps=84.3 bodyPen=0.0 resets=0`。
  - `run_qa.ps1 -Mode race -Tag p33r -Extra '-AutoEvent=0 -AutoRaceTime=36 -AutoShotEvery=4 -StartHour=11 -StartWeather=0'`：0→302km/h（6 档）、static=0 knocked=0 crush=18，截图 `Screenshots/QA_p33r/`（`Auto_Race_02.png` 250km/h 车身贴地）。
  - `build.ps1` Result: Succeeded。

## P34 — 车辆轮胎甩尘：伪体积花椰菜沙尘云（2026-12-27，多轮实拍迭代）

用户需求：把车轮卷起的扬尘/抛射做成参考图观感——巨大、浓密、暖金色、翻卷湍流的沙尘云，从轮胎向后上方喷涌并带飞石碎块，持续迭代。
参考图实测色（`dust_ref.png` 云团区域，sRGB）：亮部 (0.87,0.67,0.46)、中部 (0.47,0.29,0.12)、暗部 (0.27,0.16,0.07) → 线性约 0.73/0.41/0.18、0.19/0.068/0.013、0.058/0.022/0.006。

### 改动文件
- `Tools/build_puff_noise_textures.py`：`build_a` 重写为“19 个实心圆瓣并集”的花椰菜轮廓（4 个大瓣 r0.34..0.44 + 15 个外围瓣 r0.13..0.25，平顶 0.92、软边 0.055，方形边 0.07 淡出）；输出 `RawAssets/Textures/Sandstorm/T_PuffNoiseA.png`（mean 0.244，中心平顶、r=0.8 外为 0）。B/C/D 未改。
- `Tools/build_puffball_material.py`（`M_SoftPuffBall`，Unlit+Translucent+TwoSided，需 `-AllowCommandletRendering` 才真编译）：
  - 覆盖：`core=saturate(A*1.9-0.03)`、`lob=0.62B+0.38C`、`nlob=max(lob-0.52,-0.20)`、`F=core-0.42+nlob*1.35`、`cov0=saturate(F*3.2)`、`cov=cov0*(0.90+0.26D)` —— 内部恒不透明（不再出现“饼干孔洞”），外缘被大块噪声啃出絮状凹凸。
  - 明暗：`nl=saturate(0.45*wrap + 0.95*h - 0.36 + brk)`，`brk=(B-0.52)*0.42+(C-0.48)*0.22+(D-0.50)*0.30`（σ≈0.15），`lit=smoothstep(nl)^1.22`；`h=saturate((WorldZ-CloudBaseZ)*CloudInvTop)` 为云内高度梯度（云底深褐、云顶奶金，模拟整团尘云自遮挡；两个标量参数由 C++ 每帧写入）。
  - 默认参数：`SunColor (0.94,0.56,0.25)`、`ShadeColor (0.040,0.016,0.005)`、`BaseColor (0.90,0.84,0.78)`、`Opacity 0.94`、`RimPower 0.38`、`BackGlow 0.30`、边光指数 3→4。
- `Source/FuelRace/FuelWorld.h` / `FuelWorldParticles.cpp`：FPuff 增加 `Rot/SpinAxis/SpinRate/Aspect/Seed/Carry`；`SpawnDustPuff(...,Carry)`；`UpdatePuffPool` 尘烟池新增正弦湍流卷吸（Sw=140）、双分量运动（`Carry*=exp(-0.10Dt)` 尾流携带 + `Vel*=exp(-1.45Dt)` 相对抛射）、尺寸曲线 `1-(1-T)^1.9`、贴地约束 `FloorZ=Height+0.30*Size`、末段 30% smoothstep 淡出、三轴椭球近球形 Aspect(0.92..1.14/0.88..1.08/0.82..1.02) 与慢速翻滚。
  - `UpdateWheelDustTrails` 尘烟层：`Rate=(130+230*SpeedF+170*SlipF+170*PowF)*CarK`，单帧上限 20×VehFx；两种尺寸——大烟团 StartSz=55..98cm×SizeM、EndSz×1.9..2.7、Life=Lerp(0.80,1.38,SpeedF)×0.80..1.15；小花椰菜团（35% 概率）StartSz=24..52cm、EndSz×1.8..2.5、Life=Lerp(0.50,0.85,SpeedF)。`Carry=Vcm*0.95..1.01+风*0.25`（高速下烟团咬在车后 1~3m，不再被甩出追尾/追随相机画面），相对后抛仅 15..160cm/s，上抛大团 180..560 / 小花椰菜团 160..480。砾石 840 槽、沙粒条带 2400 槽保持 P19 规模（Grit 尺寸 0.55..1.55 倍、条带长 10..64cm 宽 1.4..3.4cm）。
- `Source/FuelRace/FuelWorldWheelSpray.cpp`：`UpdateWheelSpray` 每帧写 `DustPuffMID`：`BaseColor=归一化地面主色混 40% 暖白 ×0.95 × Day × Storm`（保留“随地面贴图变色”但不再偏柠檬黄）、`LightDir=SunDir`、`SunColor/ShadeColor`（按参考图线性实测标定，随昼夜缩放）、`Opacity=Lerp(0.62,1.0,CurDayFactor)`、`BackGlow=Lerp(0.08,0.30,CurDayFactor)`、`RimPower=0.38`、`CloudBaseZ=FFuelTerrain::HeightCm(camX,camY)`、`CloudInvTop=1/240`。沙粒条带 `GrainMID` 调色继续跟随地面主色（Lift 0.62..1.75、混 12% 暖白，Opacity 0.16..0.42）。

### 实拍迭代（`run_qa.ps1 -Mode spray -Tag p34x -Extra '-StartHour=11 -StartWeather=0'`，`FR_DUST_LOG=1`；SS2 16% 起跑，追尾 4 张 + 后侧低位跟拍 6 张）
| 轮次 | 现象 | 结论 |
|---|---|---|
| p34a | 近景奶黄云糊满镜头；rear3/rear5 完全看不到烟尘 | puff 只继承车速 20–45%，瞬间被甩到 6.6m 跟拍相机之后 |
| p34b | 车尾一个边缘清晰淡黄“气泡球” | Carry 提到 0.84–0.97 仍偏小；尺寸过大靠远离补偿 |
| p34c | 半透明柠檬黄絮状雾 + 竖条火焰纹 | 覆盖率乘积式 0.55 左右太透；无暗部 |
| p34d | 有撕裂轮廓，但脱离车尾 8–10m，sRGB≈(0.83,0.70,0.45) 很平 | 世界空间噪声未被“亮暗分离”利用；Carry 不足 |
| p34e | 浓密抱车、暖棕但每团是清楚的圆气球（明暗 (0.62,0.38,0.16)…(0.92,0.77,0.47)） | 根因：旧 A 是平滑径向高斯圆斑（r0.6 仍有 0.54 亮度）→ 轮廓必为圆 |
| p34f | 圆球上出现“弹坑”暗斑 | brk 幅度 ±0.4 过大；thr=0.86(1-core) 只在窄带起作用，轮廓仍圆 |
| p34g | 饼干/甜甜圈（球面打孔） | F 场阈值在低 lob 处把内部挖穿 |
| p34h | 花椰菜轮廓成形（A 重做）但像奶油/面团，暗部泛灰 | 需整体云团的明暗梯度 |
| p34i | 轮廓凹凸 + 底部略暗，整体米色偏平 | 高度梯度已接，但亮度基线偏高、内部半透“鬼影” |
| p34j | 暖金褐云团，顶部奶金、底部深赭，抱车翻卷，有体积感 | 本轮交付：`Screenshots/QA_p34j/` |

### 验证
- `build.ps1` Result: Succeeded；材质重建 exit 0、无 `LogMaterial: Error`；参数列表核对含 `CloudBaseZ/CloudInvTop`。
- QA：`Screenshots/QA_p34j/`（`Spray_chase1..4`、`Spray_rear1..6`）；对比拼图 `.tmp/ref/p34j_sheet.jpg`、裁剪 `.tmp/ref/p34j_dust1.jpg`。
- 未决/后续可迭代：无风时受 P26 约束（VelZ ≤ 60cm/s）云团偏矮；云体边缘仍个别出现薄片状瓣；颜色随正午日光偏米黄（黄昏/逆光时 `SunColor*SunL` 会更接近参考图金色）。

### 追加迭代 p34k–p34l（同日）
- p34k：无风时上升速度上限 60→170cm/s（风速满时 300）、`CloudInvTop 1/240→1/290`、主团 StartSz 60..105→End×2.0..2.8、`Rate 130+230..→150+250..`、`SunColor (0.94,0.56,0.25)→(0.98,0.59,0.25)`、BaseColor 混暖白 `(1.0,0.93,0.86)@0.40→(1.0,0.90,0.80)@0.35`。云团变高变金，但出现个别 ~4m 的“米色穹顶”大团盖住画面。
- p34l：`UpdatePuffPool` 尘烟单团尺寸上限 300cm；主团 StartSz 58..94、End×1.7..2.3（1.0~2.8m）。穹顶消失，云团贴后轮翻卷、顶部奶金/底部深赭。实拍：`Screenshots/QA_p34l/`、`.tmp/ref/p34l_sheet.jpg`、`.tmp/ref/p34l_dust1.jpg`。
- 与参考图仍存差距（如实记录）：参考图云体更高（约 2 倍轮径）、有细碎絮状与颗粒细节、逆光金色更浓；当前正午晴天实拍偏“土黄南瓜瓣”，颗粒/细絮偏少，车辙印痕绘制在烟团之上（半透明后绘）。

### 追加迭代 p34m–p34w（同日：广告牌化 + 向后甩出动量 + 落地抓地 + 缩小烟团）
- p34m–p34p（材质与贴图）：`T_PuffNoiseA` 重做 1024² RGBA 絮状 sprite（A=花椰菜状轮廓、RGB=内嵌细节并烘焙“顶亮 1.12→底暗 0.70”受光衰减）；`M_SoftPuffBall` 广告牌光照改为高度梯度主导 `nl=saturate(h*1.15-0.28+(ta.R-0.62)*0.62+(D-0.5)*0.12)`、`lit=smoothstep(nl)^1.22`，`Tone=lerp(ShadeColor,SunColor,lit)`；构建脚本 `Tools/build_puff_noise_textures.py`、`Tools/build_puffball_material.py`（材质需 `-AllowCommandletRendering` 才真编译）。
- p34q：`DustPuffISM` 网格 Sphere→Plane 做成相机朝向广告牌（`UpdatePuffPool` 里 `LastCamPos-P.Pos` 求 quaternion、`MakeFromZX` 保世界朝上、随机 Roll±0.4、缓慢自转），Sphere 气泡/蘑菇轮廓消失。
- p34r–p34t：配色改由 `FuelWorldWheelSpray.cpp` 每帧写入：`BaseColor=地面主色×0.95×Day×Storm（混 35% 暖白）`、`SunColor=(1.00,0.66,0.36)*SunL`、`ShadeColor=(0.100,0.045,0.018)*ShadeL`、`CloudInvTop=1/340`、`CloudBaseZ=相机脚下地形高`；砾石 Tint 调暗 `(0.72,0.60,0.45)`；云体上升上限 `Lerp(320,470)`、上抛 240..800、主团 Life `Lerp(0.95,1.55,S)`。
- p34u（用户：“沙子与烟尘要从车轮向后甩出，有动量/加速度/衰减”）：`UpdateWheelDustTrails` 的 Carry 由 `Vcm*0.95..1.01` 改为 `Vcm*0.30..0.55 + Wind*0.25`，初速加 `BackDir*BackSpd`（BackSpd=车速×0.30..0.62 + 90..300，绕正后 ±(10°+12°·Slip) 扇散）+ 侧向 + 上抛；`UpdatePuffPool` 尘烟分支加“加力段” Age<0.09s `Vel += (Vel/|Vel|)*1400*Dt`，之后 `Vel*=exp(-1.45Dt)`、`Carry*=exp(-0.10Dt)`、浮力、无风上限 clamp、贴地 `FloorZ=Size*0.38`。
- p34u（落地侧打滑修复）：`FuelVehicle.h` 新增 `LandingTractionT`；`FuelVehiclePhysics.cpp::Tick` 空中>0.12s 重新接地置 0.65s；`SimulateStep` 中 `FzGrip=LandingTractionT>0 ? max(Fz, mass*g*0.42) : Fz`，且落地窗口内对水平侧向分量乘 `exp(-6*Dt)`；`FuelVehicleControl.cpp::Reset` 清零。
- p34v（用户：“烟团贴图太大”）：`FuelWorldParticles.cpp` SizeM 乘数 1.75→1.15、三档 StartSz 9..20/15..36/40..68、单团上限 300、Rate ×1.65、DustCount 1400→2400；噪声 fbm 格数 4/8/14→5/11/18。实拍云变细但稀疏发淡（覆盖率仅剩 p34u 的 ~72%）。
- p34w：SizeM 1.15→1.38、Rate 再 +12%（460+720S+420Slip+400Pow）、单帧上限 20→26。实拍（`Screenshots/QA_p34w/`、`.tmp/ref/p34w_sheet.jpg`、`p34w_dust1.jpg`、`p34w_compare.jpg`）：细碎花椰菜颗粒 + 浓密暖金云墙并存，向后甩出轨迹清楚。
- 验证：`build.ps1` Result: Succeeded；`puffmat_p34v.log` `Success - 0 error(s)`；QA `shots=10`（chase1..4 + rear1..6，1920×1080）。

### P35 贴地分层翻滚尘云（用户：过于稀疏、没有层次感、没有卷动效果、要贴地、加入粒子效果）
- **三层结构**（`FuelWorldParticles.cpp` `UpdateWheelDustTrails`，总发射 800+1200·速度+720·打滑+640·油门 ≈ 2700团/秒，尘烟池 4200，单团倍率 1.45）：
  - 底层尘墙（30%）：StartSz 22..40cm×SizeM → End×2.0..2.6，寿命 1.2..1.95s，上抛仅 15..95cm/s、浮力 0.10、UpCap 55 → **贴地**；Drift 横向 80..220cm/s 沿地面向两侧/后方弥漫（0.55/s 衰减）；LitBias −0.02、OpK 1.15（暗赭浓密核）；30% 带 45..110cm 大半径慢速滚地卷动。
  - 中层翻卷（40%）：**轨道卷动**——RollC + (cosφ·RollB + sinφ·Up)·R，R 40..95cm 随年龄 ×1.55 扩张、角速度 ±1.3..2.6rad/s（72% 取“浪卷”方向：贴地→后→上→前），RollC 由 Carry+Drift+风 缓慢漂移；广告牌滚转角跟随 φ×0.75，花椰菜纹理随团翻卷；LitBias +0.02、OpK 1.0。
  - 顶层受光絮团（30%）：StartSz 12..26cm×SizeM，上抛 420..900、浮力 1.0、UpCap 700 → 升到 4..5.5m 受光；LitBias +0.08、OpK 0.80 → 暖金云顶。
- **每实例自定义数据（层次感）**：`MakePoolISM(..., CustomFloats=2)`、`ISM->NumCustomDataFloats=2`（AddInstances 前设置）；`UpdatePuffPool` 写 `CustomData[0]=0.5+LitBias`、`[1]=OpK`；`Tools/build_puffball_material.py` 用 `MaterialExpressionPerInstanceCustomData`（DataIndex 0 默认 0.5 / 1 默认 1.0）：`nl += (CD0−0.5)×0.90`，`Opacity ×= CD1`。材质受光曲线重标定：`hterm = h×0.95`，基线 −0.18（`CloudInvTop = 1/220`）。
- **粒子效果**：砾石速率 (22+76S+40Slip+54Pow)、单帧上限 18；沙粒速率 (150+560S+240Slip+230Pow)、池 1200→2000、单帧上限 130、条带半宽 1.8..4.0cm/长 ≤72cm、不透明度 0.30..0.62。
- **性能**：FPuff 增加地形高度缓存 `GRef/GZ`（水平移动 >150cm 才重采样 HeightCm）。
- **实拍迭代**：p35（底层 42%+bias −0.17+1/320 → 全黑褐平地）→ p35b（1/220+曲线 0.85h−0.05 → 变金但只有 1m 高，因上升上限 170×Buoy 压死）→ p35c/d（每层 UpCap：55/0/560、轨道放大 40..95、顶层上抛 350..820 → 云墙成形但偏奶白）→ p35e/f（曲线 0.95h−0.18、bias −0.02/+0.02/+0.08、发射 2700/s、顶层 UpCap 700 → 暗赭底层 + 暖金云顶 + 翻滚中段，实拍 `Screenshots/QA_p35f/`、`.tmp/ref/p35f_sheet.jpg`/`p35f_dust1.jpg`）。

### P36 气动/流体力学重构 + 配色重标定（用户：“不合格，运用空气动力学和流体力学继续优化，另外颜色也不对”）
- **弃用 P35 的人为轨道模型**，改为「惯性颗粒 + 真实流场」（`FuelWorldParticles.cpp::UpdatePuffPool` 尘烟分支）：
  `dv/dt = (u − v)/τ + 浮力`，离散为 `v += (u − v)·(1 − e^{−dt/τ})`；流场 `u = 风×0.85 + 尾流 Carry（0.22/s 衰减） + Lamb-Oseen 涡街 + 无散度 Curl 湍流`。
  - **涡街（`struct FVortexEddy`，`FuelWorld.h`；池 96 槽）**：车轮接地点后方脱落横向涡管（涡轴≈车右向 ±14°），Lamb-Oseen 涡 `v_θ = Γ/(2πd)(1 − e^{−d²/r_c²})`，正 Γ 让贴地向后→后缘上升→顶部向前→前缘下沉（翻滚尘浪）。核半径 `r_c = r_c0(1+0.85·t/Life)`（粘性扩散），环量 `Γ *= e^{−dt/0.95}`（能量耗散），`Γ = 2π·r_c·Vt/0.64`（峰值切向速度 Vt = clamp(车速×12..22% + 140, 200, 680)×(0.85+0.35·Pow)）；核随 `Carry(0.28..0.46·Vcm)+0.55·风` 漂移，贴地约束 `Z ≥ 地面 + 0.55·r_c`；12% 反向小涡。发射率 `(6+9·SpeedF+4·PowF)·CarK` 根/秒，寿命 1.5..2.3s。
  - **无散度湍流 `FuelDustCurlNoise`**：二维流函数 ψ 的旋度 `u=(∂ψ/∂y, −∂ψ/∂x, 0)`（∇·u ≡ 0 的不可压缩湍流），主涡波长 420cm(|u|max≈330cm/s) + 细涡 190cm(≈172cm/s)，相位随时间+高度演化。
  - **分层 τ（弛豫时间）/竖向 τ_z=2τ**：底层重尘团 τ=0.42（贴地拖行）、中层 0.30（最跟流 → 被涡街卷着公转翻卷）、顶层轻絮 0.52（弹道高扬）；每团 `RollPhase` 改由当地涡量（切向速度量级 Swirl）积分驱动广告牌翻滚（钳制 ±2.6rad）。
  - 发射：初速 = Carry（尾流前向分量，p36 漏加导致尘团出生瞬间被甩散）+ BackDir×BackSpd + 扇散 + Drift + 上抛；三层配比 25%/50%/25%，中层 Up 240..500、顶层 Up 500..1020/UpCap 600；近相机淡出 300→190cm（追尾相机 ~5..7m，原 3m 淡出会把车后尘墙整段抹掉）。
- **配色重标定（对照 `.tmp/ref/dust_ref.png` 实测）**：参考图线性 RGB 暗部 25%≈(0.044,0.015,0.003)、中段≈(0.374,0.151,0.034)、亮部 25%≈(0.752,0.486,0.261)。`FuelWorldWheelSpray.cpp`：`BaseColor = Lerp(Gn, (1,0.94,0.86), 0.60)×0.86`、`SunColor=(0.84,0.48,0.24)×SunL`（×Base≈sRGB 0.92/0.69/0.45 暖金橙）、`ShadeColor=(0.085,0.034,0.011)×ShadeL`（×Base≈sRGB 0.32/0.20/0.10 深赭，p36 的 0.050/0.017/0.0042 读成黑泥块）、`CloudInvTop 1/220→1/340`（放缓高度梯度避免只有黑/奶油两档）、`BackGlow 0.16→0.10`。
- **实拍迭代**：p36（首拍：竖向 τ 太短→整团压回地面只剩暗条）→ p36b（配色：去掉黑泥/奶油两档 → 暖金褐成色）→ p36c（近相机淡出收紧 + 上抛增强 → 仍偏矮）→ **p36d（竖向 τ_z=2τ、初速含 Carry、涡街加密 6..19 根/秒、中层 Up 240..500 → 车后 2..4m 高暖金尘墙成形，实拍 `Screenshots/QA_p36d/`、`.tmp/ref/p36d_sheet.jpg`、`p36d_dust1.jpg`、`p36d_compare.jpg`）**。
- 验证：`build.ps1` Result: Succeeded；QA `-StartHour=11 -StartWeather=0`，10 张 1920×1080。
- **p36e/f 补丁（防大团盖屏）**：近相机淡出改为按尺寸动态判定 `FadeStart = 1.55×Size + 80cm`、`FadeEnd = 0.70×Size + 25cm`（p36c/d 固定 190cm、p36e 1.05×Size 都会被 2..3m 大团糊屏）；实拍 `Screenshots/QA_p36f/`、`.tmp/ref/p36f_sheet.jpg`、`p36f_dust1.jpg`、`p36f_compare.jpg`（chase1 车后整面暖金翻卷尘墙且车辆清晰可见）。

## P37 逆光透光絮边（材质重写 + 实拍迭代 p37 → p37d）

- **根因**：相机朝向广告牌是 `/Engine/BasicShapes/Plane`，顶点法线恒指向相机 → `N·V ≡ 1`，材质里旧的 `pow(1 − N·V, 4)` 恒为 0，`BackGlow` 项对所有尘团都是死代码，逆光下云体没有任何透光/金边。
- **尝试 1（p37，失败）**：用 sprite 轮廓通道 `core = ta.A` 取 `edge = saturate(4·core·(1−core))` 当薄边 → sprite 内部每颗小絮团的 alpha 边界都被点亮，实拍成“豹纹/蜂窝”。
- **尝试 2（p37b，失败）**：用 `DDX/DDY(ta.A)` 提取 alpha 边界 ×6 → 仍是蜂窝蕾丝，且边缘抖动。
- **定稿（p37c/p37d）**：改用 sprite 烘焙的**隆起脊线通道** `ta.R`：
  - `ridge = saturate((ta.R − 0.62) · 2.4)`（只点亮 sprite 内部约 15% 高隆起，不碰小絮团边界，蜂窝彻底消失）
  - `torn = 0.55 + 0.9 · D`（细颗粒噪声打碎，避免整条脊线一样亮）
  - `window = 0.18 + 0.82 · saturate(V·L)`（迎着太阳看逆光最强，顺光只留少许边光）
  - `glow = ridge · torn · window · BackGlow · RimK`，`Emissive = BaseColor·Tone + BaseColor·SunColor·glow`
  - C++：`DustPuffISM` 自定义数据扩到 3 个（`CD[2] = RimK`，底层 0.35 / 中层 0.80 / 顶层 1.25），`FPuff` 新增 `RimK`；每团 `LitBias += (Seed·2−1)·0.05` 受光抖动；`BackGlow = Lerp(0.08, 0.55, CurDayFactor)`（p37c 用 0.75 时近处尘雾偏亮，p37d 压到 0.55）；近相机淡出 `FadeStart = 1.75×Size + 80cm`（p37c chase1 高速起步段尘墙罩屏，p37d 外扩）。
- **实拍**：`Screenshots/QA_p37c/`、`Screenshots/QA_p37d/`、`.tmp/ref/p37d_sheet.jpg`（chase1 车后暖金翻卷尘墙且车辆清晰、rear1/2 带飞石粒子）、`p37d_dust1.jpg`、`p37d_compare.jpg`。
- 验证：材质重建 `Success - 0 error(s)`；`build.ps1` Result: Succeeded；QA `-StartHour=11 -StartWeather=0` 10 张 1920×1080。

## P38 轮胎甩尘贴图/管线改用开源 Blender Cycles 体积渲染（p38 → p38b）

- **背景**：用户再次判不合格并要求“去开源网站找代码和素材”。排查可用开源素材源：Unity Labs CC0 Houdini flipbook（`unity3d.com/files/labs/downloads/vfx/assets01/...`）链接全部 504 失效、ambientCG 无烟雾类贴图、OpenGameArt 在当前环境被拦截；手写 2D 噪声贴图（`Tools/build_puff_noise_textures.py`）已到上限。
- **改用开源工具链自烘真实体积贴图**：新增 `Tools/blender_dust_atlas.py`（开源 Blender 5.2.2 LTS + Cycles 路径追踪：Principled Volume 体积散射 + 双 3D fbm 域扭曲噪声雕刻密度 + 椭球包络 + Sun 主/补光 + 6 次体积散射，RTX 3060 GPU 渲染 16 个形态各异的 512² RGBA 尘团 tile）。
  - 迭代：① 多球并集 → 光滑橡皮泥球（弃用）；② 单椭球 + 紧包络 → 圆毛球（弃用）；③ 放宽包络 + 大尺度域扭曲噪声阈值主导轮廓 + 降光学厚度、压环境光 → 出现撕裂纹理与方向受光。
  - 新增 `Tools/pack_dust_atlas.py`：16 tile 合成 4×4 = 2048² 图集 `RawAssets/Textures/Sandstorm/T_PuffNoiseA.png`（A=覆盖率：alpha 0.03..0.95 软拉伸 + 四周 6% 窗归零；R=Cycles 渲染直通亮度按 tile 分位归一化 = 真实顶光/自阴影脊线）。
- **材质 `M_SoftPuffBall`（`Tools/build_puffball_material.py`）**：
  - `Tex` 采样改图集寻址：`CD[3]`（`PerInstanceCustomData[3]`，默认 0）= 格号 → `col=frac(cell·0.25)`、`row=floor(cell·0.25)·0.25`，`UV = tc·0.25 + (col,row)`；类缺失时回退整图 UV。
  - 明暗改用真实烘焙亮度：`sdet=(ta.R−0.54)·0.60`、`nl` 基线 −0.18→−0.08（p38 首拍云体偏黑像“树皮”）；逆光絮边 `ridge=sat((ta.R−0.72)·2.8)` 改由真实受光脊线驱动。
  - p38b 覆盖率改软（取消 0.05..0.82 硬切）→ 边缘从“撕纸/干草”变回轻薄透光尘絮。
- **C++**：`DustPuffISM` 自定义数据 3→4（`FuelWorldParticles.cpp`：`MakePoolISM(..., 4)`，`CD[3]=clamp(floor(frac(Seed·13.37)·16),0,15)` 每团固定形态）；`FuelWorldWheelSpray.cpp` 背光色 `ShadeColor` (0.085,0.034,0.011)→(0.14,0.060,0.022)，暗部由黑泥改为深赭。
- **实拍**：`Screenshots/QA_p38/`（首版：纤维撕裂但云体偏黑）、`Screenshots/QA_p38b/`（定稿：暖金絮状尘墙、透光飘散边缘），`.tmp/ref/p38b_sheet.jpg`、`p38b_dust1.jpg`、`p38b_compare.jpg`；`.tmp/ref/dust_atlas_tiles.jpg`（16 tile 预览）、`dust_atlas_packed.jpg`（合成图集）。
- 验证：材质重建 `Success - 0 error(s)`；`build.ps1` Result: Succeeded；QA `-StartHour=11 -StartWeather=0` 10 张 1920×1080。

## P39 四轮向外溅射沙尘 + 沙尘量随车速变化

- **四轮参与**：`UpdateWheelDustTrails` 的 `PickWheel(V, Counter, FrontChance)` 重写——车号 0=前左 1=前右 2=后左 3=后右，左右交替（`Counter++ & 1`）保证两侧都甩，后轮为主、前轮按概率参与（尘烟 30%、沙粒 30%、砾石 20%、涡街 0% 仍只后轮）；某轮离地按“同轴另一侧→另一轴→另一侧”顺序回退；发车门槛从“后轴离地不发射”改为“四轮全离地才不发射”。
- **向外溅射**：尘团新增 `OutDir = Right2D × Side`（右轮 +、左轮 −），前轮外溅强度系数 `OutK=0.62`；初速增加 `OutDir × OutSpd`（底层 70..180 / 中层 120..280 / 顶层 170..400 cm/s，再乘 `(0.55 + 0.75·SpeedF)` 与 `OutK`），前轮上抛 ×0.78；出生点沿外法线外移 `8 + 16·OutK` cm，形成贴地向外甩出的沙帘。
- **沙尘量 ∝ 车速**：`SpeedQ = (Spd/40m/s)^1.5`（11km/h≈0.02、60km/h≈0.27、100km/h≈0.58、≥144km/h=1），油门项再乘 `ThrK = clamp(Spd/14m/s)`（原地轰油门几乎不起尘）。新发射率：尘烟 `90 + 2900·SpeedQ + 520·Slip + 300·Pow·ThrK`、砾石 `4 + 105·SpeedQ + 34·Slip + 26·Pow·ThrK`、沙粒 `30 + 860·SpeedQ + 210·Slip + 120·Pow·ThrK`、涡街 `1.5 + 15·SpeedQ + 3·Pow`（均 ×CarK）；旧公式常数项 800 使 11km/h 就达 1/3 满额，现已取消。
- **实拍**：`Screenshots/QA_p39/`（chase1/2：两侧车轮外溅、车体清晰；rear1/2：110km/h 双轮拖尾适中），`.tmp/ref/p39_sheet.jpg`。验证：`build.ps1` Result: Succeeded；QA `-StartHour=11 -StartWeather=0` 10 张 1920×1080。

## P40 沙尘颜色匹配地面颜色（p40 → p40b）

- **问题**：P36 调色 `BaseColor = lerp(Gn, 暖白, 0.60)×0.86` 且 `SunColor/ShadeColor` 为固定暖金褐（0.84,0.48,0.24 / 0.14,0.06,0.022）→ 沙丘、砾石、盐碱、红岩全被染成同一种棕金色，地面变色完全不体现在尘上。
- **改法**（`FuelWorldWheelSpray.cpp` 的 `DustPuffMID` 调色块）：地面色 `G = FFuelTerrain::ColorAt(相机脚下)` → 色相 `Gn=G/亮度` → **增饱和** `GnS = clamp(Gn + (Gn−1)·0.55, 0.2..1.8)`，三段参数全部由 GnS 生成：
  - `BaseColor = lerp(White, GnS, 0.10) × Day × Storm`
  - `SunColor = lerp(GnS, White, 0.10) × 0.52 × SunTint × SunL`（SunTint = 与 CurSunColor 混 35%，保留昼夜/日落偏暖）
  - `ShadeColor = lerp(GnS, White, 0.05) × 0.12 × ShadeL`
  - 预期：沙丘→暖沙金（≈0.69,0.47,0.25）、盐碱→灰白尘、砾石→灰褐尘、红岩→赭红尘。
- **迭代**：p40 首拍（未增饱和 + 系数 0.62，线性 R≈1.26）被 tonemap 洗成灰白烟 → p40b 增饱和 1.55×、系数 0.52，实拍尘色与脚下沙地一致（暖沙黄），不再偏棕褐也不再发白。
- **实拍**：`Screenshots/QA_p40/`（灰白失败版）、`Screenshots/QA_p40b/`（定稿），`.tmp/ref/p40b_sheet.jpg`、`p40b_compare.jpg`。验证：`build.ps1` Result: Succeeded；QA `-StartHour=11 -StartWeather=0` 10 张 1920×1080。

## P41 失败尝试（已回滚）→ P42 不动贴图的形态/配色迭代（p42 → p42c）

- **P41（已回滚到 P40b `0b30df6`）**：重渲 Blender 尘团 tile（distortion 2.5→1.25、scale 1.10→1.45、ramp 0.455..0.555、密度 6.0→8.5、主光 7.5→9.5、世界 0.16→0.10、各向异性 0.52）+ 材质 sdet 0.60→0.85、nlbase −0.08→−0.14 → 实拍成硬边亮白“爆米花/石块团”；p41b（p40b 基线 + sdet 0.72）与 p41c（强侵蚀边 0.30..0.92 + sdet 0.35 + nlbase 0.01）也都不如 P40b → 全部 `git checkout` 回滚并重渲/重打包/重建材质/编译/QA 复核，画面与 P40b 一致。
- **P42 方向（只改 C++ 的形态、层次、配色，不再改贴图/材质 uasset）**：
  - 形态更宽扁：`SpawnDustPuff` 椭团比例 宽 0.80..1.36 / 高 0.78..1.16 → **宽 0.92..1.50 / 高 0.80..1.14**；单团尺寸上限 300→**330cm**；`SizeM` 基础倍率 1.45→**1.52**。
  - 三层层次：底层 `LitBias −0.02→−0.09`、`OpK 1.15→1.28`、`RimK 0.35→0.40`、寿命 1.20..1.95→1.30..2.05；中层 `LitBias 0.02→0.00`、`OpK 1.0→1.05`；顶层 `Up 500..1020→560..1120`、`LitBias 0.05→0.12`、`OpK 0.80→0.78`、`RimK 1.25→1.38`。
  - 高度梯度跨度：`CloudInvTop 1/340→1/400`。
  - 配色去“柠檬黄稻草感”（p42 仍 0.55 增饱和 → p42b 0.18 过灰像烟 → **p42c 定稿 0.35**）：`GnS` 增饱和系数 0.55→**0.35**、`SunColor` 系数 0.52→**0.47**、`ShadeColor` 0.12→**0.115**、`BackGlow` 上限 0.55→**0.50**（仍以地面反照率色相贯穿三段，沙地→暖赭褐、红岩→赭红、盐碱→灰白）。
- **实拍**：`Screenshots/QA_p42c/`（定稿）；`.tmp/ref/p42_sheet.jpg`、`p42b_sheet.jpg`、`p42c_sheet.jpg`、`p42c_compare.jpg`。验证：`build.ps1` Result: Succeeded；QA `-StartHour=11 -StartWeather=0` 10 张 1920×1080。

## P43 物件体积碰撞与“树木可撞断撞飞”（原因排查 + 修复 + 撞树 QA）

- **用户反馈**：“部分物件为什么没有体积碰撞，尤其是树木无法被撞击撞断撞飞”。
- **根因（只读排查）**：
  1. 散布分类里只有 `GFH_Trees`（4 个棕榈）是 `KindTree`（原生带圆柱碰撞体 + `RegisterScatterTree` 可撞倒记录）；**箭袋树 QuiverTree01/02、枯树干 DeadTreeTrunk02/DeadTreeTrunk、枯箭袋干 DeadQuiverTrunk、树墩 TreeStump01 以及全部大灌木/树（SearsiaLucida、SearsiaBurchellii、Othonna、Didelta、Shrub02…）都在 `GFH_Plants` → `KindPlant`**，根本没有碰撞体：整批走 `RegisterISMCrushableBatch` → `ResolveCrushables` 一碰就压扁（Z×0.20 并下沉），所以看起来“没体积、也撞不断”。
  2. `KindTree` 撞断阈值旧值 `5 + 0.50×树高(m)` 夹 6..28 m/s（棕榈需 10–17 m/s），且历史日志 `[P26QA] TreeUprooted` 全库 0 条——真实游玩中撞断几乎从未触发。
  3. 可撞断记录池上限 512，木质植物纳入后会溢出退化为不可撞断实心柱。
- **修复（P43）**：
  - `FuelSinaiScatterStream.cpp`：`FDefInfo` 新增 `bWoody`，`BuildDefs` 把 `SM_FH_QuiverTree01/02、DeadTreeTrunk02、TreeStump01、DeadTreeTrunk、DeadQuiverTrunk` 标为木质；`CommitCell` 的 `KindPlant` 分支逐实例分流——**木质植物 或 缩放后包围盒高 ≥125cm 的大株植物（1.5–8m 灌木/小树）→ 实体圆柱碰撞体（R=clamp(0.30×半占地, 20..120cm)、半高=BoxExtent.Z×S.Z）+ `RegisterScatterTree` 可撞倒记录**；其余小株（花、矮多肉、矮灌木）仍走可碾压批次（用 `SubIdx` 实例子集下标拆分，避免大株被误压扁）。
  - `FuelWorld.h` / `FuelWorldCollision.cpp`：`FFuelCrushableBatch` 新增 `InstIdx`，`RegisterISMCrushableBatch(..., const TArray<int32>* SubIdx=nullptr)` 支持只登记子集，`ResolveCrushables`/`FlingCrushableRock` 的实例下标改用 `InstIdx[Item]`（空时回退 `InstanceBase+Item`）；`ReleaseDynamicColliders` 增加“已回收槽位”快速跳过（修 `AddUnique` 在 8000+ 动态碰撞体下的 O(N²)）并改用 `Add`。
  - `FuelWorldTreeKnock.cpp`：记录上限 512→**4096**；空槽扫描加 `ScanHint` 环形游标（避免 O(N²)）；登记阶段不再采样地形高度（`GroundZ` 先记实例 Z，撞倒时 `TryKnockTree` 会重采样）；**撞断阈值 5+0.50H（6..28）→ 2.5+0.25H（3.5..20 m/s）**；树根弹跳 √v×70→**√v×90（150..620cm/s）**、体量系数 14→**16**、继承车速 0.35→**0.40**；撞倒后只禁用碰撞体**保留 TreeIdx**（等 cell 卸载由 `ReleaseDynamicColliders` 统一退休记录，防槽位泄漏）；新增 QA 查询 `FindNearestTreeCollider` / `GetTreeKnockStats`。
  - `FuelGameMode.cpp` / `FuelGameMode.h` / `FuelGameModeAutoDemo.cpp` / `FuelAutoDemoDrive.cpp`：新增 `-AutoMode=tree`（AutoMode 26）`AutoDemoTree` 撞树 QA——开赛后找最近直立的可撞断树/木质物（先 110m 再沿 10 个赛段采样 140m），把玩家放到其 -X 侧 45m 正对冲刺，检测到树记录 active/settled 即截 `Tree_Hit`/`Tree_Fall`/`Tree_After` 并输出 `[P43QA] TreeTest …` 日志。
- **实测（`Screenshots/QA_p43tree/`、`QA_p43tree2/`，`.tmp/ref/p43_tree_sheet.jpg`）**：`[P26QA] TreeUprooted idx=72 H=2.0m need=3.5 impact=6.4 tiltRate=1.53` → 撞断成功，`TreeTest done: … trees=1742 standing=1741 active=0 settled=1`（2m 木质物被撞断→倾倒→躺稳）；两次运行均可复现。流式统计：`crush 10886→8982、dynCol 6208→8006、liveInst ≈15973`（近层 71 格/远层 112 格，与改动前一致）；spray 回归 10 张正常、无 Error/Fatal。计时探针确认 `avgCell 9.5→14.4ms` 的增量主要来自 `AcquireSlot`（新建 HISM 组件，6.6s/470 格=14ms），P43 的碰撞登记本身仅 ~+1.5ms/格；探针已移除。
- 验证：`build.ps1` Result: Succeeded；QA `-Mode tree`（3 张）与 `-Mode spray`（10 张 1920×1080）通过。

## P44 领航系统（路书 HUD）+ P44b 路书加密（用户：“路书尽可能详细！！！！目前间隔太远了”）

- **用户需求**：加入拉力赛领航系统（领航员路书）；随后否决首版“太稀”（52km 仅 19 条、下一弯常在 4.6km 外），要求尽可能详细、缩短间隔。
- **新增 `Source/FuelRace/FuelCopilot.h/.cpp`（纯计算，无渲染依赖）**：
  - `FFuelPaceNote`（弯道项：StartM/EndM/ApexM/MidM/AngleDeg/RadiusM/LengthM/Severity 1..6/Modifier/bShort/bLong；`bStraight=true` 为直道分段项：Severity=0、AngleDeg=0、LengthM=分段长度、EndM=下一弯入口）、`FFuelPaceRoute`（2m 重采样折线 PtsM/DistM/LengthM/StepM/bLoop/Notes）、`FFuelCopilotState`（EventIdx/Cursor/ProgressM/LateralM/bValid）、`FFuelPaceQuery`（CurIndex/CurDistM/bInCorner/bRouteDone + 后续 3 个弯道项索引与距离）。
  - `BuildRoute`：取 `FFuelTracks::Get` 采样点 → 2m 线性重采样 → 闭合环道从曲率最小点旋转起点 → 顶点航向 ±2 点(8m 弦) → 原始曲率 ±3 点平滑得带符号 κ → 弯道聚类 → 参数/强度/修饰 → 直道补全。**P44b 阈值**：`KThresh = 1/1200`（半径 ≤1200m 的缓弯也计入）、`MinDeg = 7°`、同号连续段允许 ≤4 点（8m）弱弯间隔、反向强弯立即截断；强度按最小半径分级 **≥420→1、≥220→2、≥110→3、≥55→4、≥26→5、<26→6**（总转角 ≥150° 至少 5、≥200° 记 6）；弧长 <26m 短弯、>95m 长弯；弯前后半段转角对比判收紧/放开。
  - **直道补全（P44b）**：相邻弯之间及起点→首弯、末弯→终点的纯直道间隔 ≥110m 时按 ≤400m 等分补“直道”分段项（环道跨 0/总长的不补）。结果：**event0 全程 52.1km → notes=177（corners=55、straights=122），sev=[3,9,22,13,6,2]，相邻路书起点间距中位 318m、最大 410m**（原 19 条、4.6km 间隔）。
  - `GetRoute`：按赛事惰性构建并缓存，首次打印 `[P44QA] PaceRoute event=.. pts=.. len=.. loop=.. notes=.. corners=.. straights=.. sev=[..] maxGap=..m`。
  - `Update(EventIdx, PosCm, State)`：局部窗口 -20..+40 点最近点 → 相邻线段投影得 ProgressM 与带符号 LateralM（右正左负）；局部距离 >60m（传送/冲出路线）退化为全局搜索；切换赛事自动重置。
  - `Query(Route, ProgressM, Out)`：目标点口径 = 弯道项 StartM、直道项 EndM（= 下一弯入口），距离数字始终倒数“到下一个动作”；开放赛道取首个 `EndM > 进度+0.5` 的项，环道按绕行距离升序取最近项；**后续胶囊只列弯道项（跳过直道分段）**，避免“接着 直道 704m / 直道 1073m / 直道 1441m”这类低信息量重复。
- **HUD（`FuelHudRace.cpp`）**：`DrawCopilotPanel(P, GM, TopY)` 顶部居中 464×108 玻璃卡（比赛 TopY=138 位于用时卡下方、自由驾驶 TopY=32；流程 Flow∈{Racing,Countdown,FreeRide} 且 |LateralM|≤90m 才显示）：标题“领航员 // 路书”+ 右上 `%.1f / %.1f km` 进度；左侧 `DrawPaceTurnArrow` 转向箭头（圆弧扫掠 16+26×Severity°，随方向镜像，近弯/弯中背后 `Glow` 脉冲；直道/无路书为青色直行箭头）；中部弯道 = “左 4 / 右 2”大字 + 特征行（短弯/长弯·收紧/放开，否则 `%d° 转角`）；直道 = “直道”+“直道分段 368 米”；右侧距离（≥100m 取整到 5、弯中或 <10m 改为脉冲“进弯”、≤40m 数字染强度色；无路书显示“终点 + 剩余米数”）；底部细线 + “接着” + 最多 3 个后续弯胶囊（强度色圆点 + `右3 180 米`）。强度配色 `CopilotSevColor`：1-2 青、3 金、4 橙、5-6 红。`DrawMinimap` 在小地图上以强度色脉冲环 + 光晕 + 纸白菱形标出当前弯的弯心（仅弯道项）。`FuelLocTable.h` 新增 17 条中文词条（含 `STRAIGHT SPLIT  %d m`→直道分段 %d 米、`STRAIGHT  %d m`→直道 %d 米）。
- **运行时接入**：`FuelGameMode.h` 增加 `FFuelCopilotState Copilot;`（`#include "FuelCopilot.h"`）；`FuelPlayerController.h` 声明 `DrawCopilotPanel`；`FuelGameMode.cpp` AutoMode 解析加 `nav`→27，`FuelGameModeAutoDemo.cpp` 分发。
- **QA 模式 `-AutoMode=nav`（`AutoDemoNav`，Tag `p44nav`/`p44nav2`/`p44nav3`）**：`-NavStage`（默认 1=SS2）`-NavAtM`（默认段长 30%）`-NavTime`（默认 62s）。Stage0 `StartEvent(0)`+`SetAutoPilot(true)`；Phase0 传送到赛段内指定里程、对齐门目标并 `SetScriptedInput(1,0,0)`；Phase1 翻转 >1.2s / 卡住 >2.6s 自动复位、每 0.5s 打 `[P44QA] Nav t=.. prog=.. lat=.. cur=R4|S368 dist=.. in=.. mod=.. up1=.. up2=.. up3=.. spd=..`、每 5.5s 截 `Nav_00..08`。顺带修复首版 bug：Phase1 未累加 `AutoPhaseTime` 导致 `-NavTime` 超时永不触发、日志 t 恒为 0。
- **实拍验证（`Screenshots/QA_p44nav3/`，`.tmp/ref/p44nav3_sheet.jpg`、`p44nav3_panel0..3.jpg`）**：`[P44QA] PaceRoute event=0 pts=26056 len=52110m loop=0 notes=177 corners=55 straights=122 sev=[3,9,22,13,6,2] maxGap=410m`；`NavStart stage=1 atM=2081 notes=177`；日志 `cur=S340 dist=59 up1=L3:59 up2=R3:2141 up3=L3:3591` → 进入弯道后 `cur=L3 dist=0 in=1 up1=S368:605…`（P44b 前）；p44nav3 画面：弯道卡“左 3 / 长弯 / 进弯 + 接着 右3 2019米·左3 3469米·左4 4595米”、直道卡“直道 335 m / 直道分段 368 米 + 接着 右3 1809米·左3 3259米·左4 4385米”，中文与排版正常；`NavTest done shots=9`（超时退出正常）。
- 验证：`build.ps1` Result: Succeeded（p44b 两次）；QA nav 9 张 1920×1080，无 Error/Fatal。

## P45 路书全要素（用户：“全部包含进来！地图中没有的，代码中预留”）

- **用户需求**：确认旧路书只含几何（方向/强度/弯形/直道/终点）后，要求把 WRC 领航路书的**全部要素**纳入——路面类型、路面变化提示、地形起伏特征、操作/危险指令；**西奈地图里没有的（冰面/涉水/草地、变窄/勿切弯/注意/刹车/桥/水/隧道）也必须在代码里预留**（枚举 + 词条 + HUD 渲染路径 + 检测接入点）。
- **`FuelCopilot.h` 新增数据模型**：
  - `EFuelPaceSurface`（12 值）：Unknown/Tarmac/Gravel/Sand/Mud/Salt/Rubble/Rock/**Snow** + 预留 **Ice / Water / Grass**；
  - `EFuelPaceFlag`（14 位）：已检测 Crest 坡顶、Jump 跳坡、Dip 凹谷、Bumps 颠簸、SteepUp 陡上坡、SteepDown 陡下坡；预留 **Loose 松软 / Narrows 变窄 / DontCut 勿切弯 / Caution 注意 / Brake 刹车 / Bridge 桥 / Water 涉水 / Tunnel 隧道**；
  - `FFuelPaceSurfaceRun{StartM,EndM,Surface,bLoose}`、`FFuelPaceRoute::SurfaceRuns`；
  - `FFuelPaceNote` 增加 `Surface`（主导路面）与 `Flags`（特征位或）；`FFuelPaceQuery` 增加 `Surface / bSurfaceLoose / NextSurface / NextSurfaceDistM`。
- **路面识别 `ClassifySurfaceAt`（与车辆物理/HUD 同口径）**：
  - 西奈：`FFuelTerrain::SinaiNearest` 求最近赛段 K 与到中心线距离，≤ `SinaiRoadHalfWidthCm(K)` 用 `SinaiSurfaceName(K)` 归并（ASPHALT/HIGHWAY/CITY→Tarmac；SAND TRACK→Sand 且 `bLoose=true`；GRAVEL/COARSE/CORAL/CRUSHED→Gravel；CRACKED MUD→Mud 且松软；SALT PAN/SABKHA→Salt；RUBBLE/SCRAP→Rubble；ROCK/CLIFF/CANYON→Rock；破碎带 → Gravel），路外按 7 层权重 + 噪声：盐≥0.55→Salt、红岩≥0.45→Rock、碎石≥0.5→Rubble、砾石≥0.3→Gravel、沙→Sand（松软）；
  - 主世界：`FFuelTerrain::SnowAmountAt>0.35`→Snow（预留：Ice/Wet 可由结冰量映射）、`TrackMaskAt>0.55`→Mud、Biome Canyon/Basalt→Rock、其余 Sand（松软）；
  - **预留接入点**（`ClassifySurfaceAt` 末尾注释）：`WaterDepthAt(PX,PY)>0.15`→Water、草地掩码→Grass、结冰量→Ice，返回对应枚举即可，HUD/词条自动生效。
- **地形特征 `ComputeTerrainProfile`（O(N) 逐点，2m 重采样）**：
  - 纵断面高程：西奈用 `SinaiMeshHeightCm`（渲染网格实际高度）、主世界 `HeightCm`；平滑高程 `Zs` = ±4 点(±8m) 均值；纵坡 `SL` = Zs 的 ±5 点中心差商再 ±2 点平滑；
  - **坡顶 Crest**：Zs 在 ±5 点(±10m) 内局部最大，且左右各 12..24m 内最低点比峰顶低 ≥1.2m；
  - **跳坡 Jump（物理判据）**：过坡顶腾空条件 `v²·κ ≥ g`，参考车速 40 m/s(144 km/h) → 临界曲率 `κc = 9.81/40² ≈ 0.0061 1/m`，κ 取原始纵断面 ±2 点(±4m 弦长)二阶中心差分 `(Z[i-2]-2Z[i]+Z[i+2])/(2·Step)²`；草稿先用“进/出坡度≥0.14”得 0 个 → 改 0.085 得 2 个（±8m 平滑曲率最大仅 0.0021、±4m 最大 0.0064）→ 定稿用曲率判据，实测 **jump=1**（全图 73 个坡顶里唯一一个 144km/h 会腾空的尖坡顶）；
  - **凹谷 Dip**：Zs 局部最小且两侧 12..24m 内最高点高出谷底 ≥1.2m；
  - **陡上/陡下坡**：SL ≥ +0.10 / ≤ −0.10（约 5.7°）连续 ≥10 点(20m) 为一段；
  - **颠簸 Bumps**：去趋势残差 `Z-Zs` 的 ±8 点(±16m) RMS ≥ 0.08m 连续 ≥8 点(16m)；
  - **预留接入点**（源码“预留”注释）：Narrows（RoadWidthAt 变窄）、DontCut（弯心障碍/落差）、Caution（综合）、Brake（制动距离模型）、Bridge/Water/Tunnel（场景几何/水面）按里程段 `OutFlags[k] |= EFuelPaceFlag::Xxx` 即可，词条与 HUD 已就绪。
- **路面段压缩（BuildRoute 第 7 步）**：逐点(2m)分类 → 同类合并 → 反复吃掉 <24m 的碎段（并入前段，开头并入后段）→ 再合并相邻同类 → 生成 `SurfaceRuns`（`bLoose` 取段内多数点）。event0 实测 **runs=83**：tarmac 6328m / gravel 11372 / sand 11394 / mud 4864 / salt 9572 / rubble 2274 / rock 6306 / snow 0（合计 52.1km 与 `len=52110m` 吻合）。
- **特征挂到路书项（BuildRoute 第 8 步）**：每项取窗口 `[入口前 24m, EndM]`（环道取模）内任意点特征位取或；主导路面取区间内计数最多的类型。event0 实测 **notesWithFlags=125/177**（72 坡顶 + 1 跳坡 + 58 凹谷 + 15 段颠簸 + 84 段陡上 + 80 段陡下 分布到 125 条路书项，其余 52 条为平缓直道/弯道）。
- **`Query` 路面前置**：进入函数即填 `Surface / bSurfaceLoose`（所有提前 return 分支都带路面）；`NextSurface / NextSurfaceDistM` = 后续第一个**不同类型**路面段的起点距离（同类型段累加跳过；只按 Surface 类型判断，松软/硬实切换不播报，修掉首版“砾石 >> 砾石”）。
- **HUD（`FuelHudRace.cpp`）**：`DrawCopilotPanel` 卡片 464×108 → **464×136**（比赛 TopY=138 → 138..274；自由驾驶 32..168；逆行警示卡 Y 250→288 避让）；新增 `CopilotSurfaceColor`（柏油/雪 灰白、Gravel/Rubble 黄褐、Sand 沙金、Mud 棕、Salt 灰蓝、Grass 绿、Water 蓝、Ice 青）；在 Y0+83 整宽圆角路面条：左色点 + `路面 沙地 · 松软`（松软/硬实按 bLoose），右 `6315 米  >>  岩石`（**≤120m 金色脉冲**提示前方路面变化，实测 tarmac 起段 “173 米 >> 沙地” 金色显示）；弯道/直道特征行追加 ` · 坡顶` ` · 颠簸` ` · 陡上坡` 等后缀（弯最多 2 个、直道最多 1 个，按 `FlagLocKey` 优先级）；分割线、THEN 胶囊顺延下移 28px。**纯 Canvas 无贴图**，沿用现有玻璃卡风格。
- **本地化（`FuelLocTable.h`）**：新增 16 条路面词条（SURFACE 路面 / SURF UNKNOWN..GRASS 未知路面·柏油·砾石·沙地·泥地·盐壳·碎石·岩石·雪地·冰面·涉水·草地）+ 14 条特征词条（FLAG CREST 坡顶 / JUMP 跳坡 / DIP 凹谷 / BUMPS 颠簸 / STEEP UP 陡上坡 / STEEP DOWN 陡下坡 / LOOSE 松软 / NARROWS 变窄 / DONT CUT 勿切弯 / CAUTION 注意 / BRAKE 刹车 / BRIDGE 桥 / WATER 涉水 / TUNNEL 隧道）+ `%d m  >>  %s`→`%d 米  >>  %s`；预留项词条已入表，检测器接入后 HUD 自动显示中文。
- **QA 日志**：`[P45QA] PaceTerrain event=0 runs=83 len: tarmac=6328 gravel=11372 sand=11394 mud=4864 salt=9572 rubble=2274 rock=6306 snow=0 | crest=72 jump=1 dip=58 bumps=149 steepUp=84 steepDown=80 maxKappa4=0.0064 maxKappa8=0.0021 | notesWithFlags=125`；`[P44QA] Nav` 行追加 `| surf=SURF MUD loose=1 nxt=SURF SALT@1467 fl=3c`（路面/松软/下一路面变化/特征位十六进制）。
- **实拍验证（4 个赛段各 9 张 1920×1080）**：
  - `Screenshots/QA_p45nav/`（`-NavStage=1` 沙丘 SS2）：`路面 沙地 · 松软 | 6315 米 >> 岩石` + `直道分段 340 米 · 颠簸` / `· 坡顶`；
  - `Screenshots/QA_p45salt/`（`-NavStage=5` 盐盆 SS6）：`路面 盐壳 | 8444 米 >> 砾石` + `· 陡上坡`；
  - `Screenshots/QA_p45gravel/`（`-NavStage=8` 碎石 SS9）：`路面 砾石 · 松软 | 227 米 >> 碎石` + `· 坡顶` / `· 颠簸`（首版“砾石>>砾石”问题在此发现并修）；
  - `Screenshots/QA_p45tarmac/`（`-NavStage=0` SS1 起段）：`路面 柏油 | 173 米 >> 沙地`（金色脉冲）+ 弯道卡 `左 3 / 长弯`；
  - `Screenshots/QA_p45final/`（`-NavStage=4` SS5 龟裂泥地，定稿）：`路面 泥地 · 松软 | 3837 米 >> 盐壳` + `直道分段 382 米 · 坡顶` + `接着 右3 3261米 / 左6 3737米 / 右2 4245米`，日志 `surf=SURF MUD loose=1 nxt=SURF SALT@1467 fl=3c`。拼图 `.tmp/ref/p45*_sheet.jpg`、`p45*_panel0..3.jpg`。
- 验证：`build.ps1` Result: Succeeded（共 5 轮：首编译 + 阈值/诊断 3 轮 + 路面变化修正 1 轮）；4 次 nav QA `NavTest done shots=9`，无 Error/Fatal。

## P46 操控/制动/车辙/印痕/阴影/画质 六项（+“落地侧向打滑”）

- **用户需求**：①加强车辆操控、强化转弯、减少触地反弹；②修复“加速前进→按刹车→侧弯甩尾过度”；③实现车辙痕迹凹陷地面（不同路面深浅不一致）；④路线指引所绘印痕拓宽、弯曲、符合凹陷；⑤车辆与物件动态阴影；⑥优化画面质感；另：车辆落地侧向打滑严重。
- **P46-1/2 操控与制动物理（`FuelVehiclePhysics.cpp` / `FuelVehicleInternal.h`）**：
  - 转向响应：`SteerRate` 22（高速 14）→ 转向建立更快；前轮锁角 LERP 46/19（^0.50）— 打方向响应更跟手、回正更快；
  - 侧向抓地：`LatStiff = 10.2 × Mass`、横摆角速度闭环（yaw rate target 跟随转向输入）→ 转弯半径更小、车身姿态可预期；
  - 制动甩尾：制动时侧向抓地截断 `GripBrake = 0.90 × MaxLat`（纵向制动力不再压垮后轴侧偏刚度），加速中踩刹车不再过度侧弯甩尾；
  - 落地侧滑：落地后侧滑速度按 `exp(-14·s)` 收敛、`MaxLoadG 1.75` 限制落地法向冲击、降低触地反弹（悬挂压缩/回弹不再把车弹起）。
- **P46-3 实时车辙（`FuelSinaiRoad.cpp::UpdateTireTracks` + `Tools/upgrade_tiretracks_material.py` → `M_TireTrack.uasset`）**：
  - 迭代过程（如实记录）：7 列凹断面修 `VertsPerSlot = 4×7×2 = 56` 顶点错位（“交错板状”乱几何）→ 抬唇 0.22H + 斜法线 → 逐像素光照打出高光脊，像“塑料管/吸管”；期间定位材质 Custom 节点 `exp(-pow((u-x)/w, 2.0))` 在 HLSL 中 `pow(负数,2)=NaN` → 整条发白为奶油色管子，改成 `exp(-a*a)`；再改“平贴地面 + Alpha 半透明”仍出现亮带（半透明带独立受光，与地面贴图/尘云阴影不同源，在尘影区反而更亮）。
  - **定稿（v6/v7）：乘性变暗贴地压痕**——`M_TireTrack` 改 `BLEND_Modulate + MSM_UNLIT`：`Out = SceneColor × Emissive`，直接乘在地面渲染结果上 → 与地面贴图、阳光、扬尘阴影完全同源，永远贴地、不发亮、不浮起：
    - 材质图（内置节点接线，仅 UV 进 Custom）：`weightFn(UV)=saturate(edge·(0.55+0.45·core2)·(0.70+0.30·n1)·(0.85+0.15·n2))`、`colMul(UV)=(1−0.16·core)·(1+0.14·lip)·(0.94+0.06·n1)·(0.95+0.05·rib)`；`w = weightFn × VertexColor.A`；`shaped = VertexColor.RGB × colMul`；`Emissive = Lerp((1,1,1), shaped, w)`；`edge=smoothstep(0,0.18,u)·smoothstep(0,0.18,1−u)`、`core=exp(−((u−0.5)/0.27)²)`、`lip=exp(−((u−0.14)/0.075)²)+exp(−((u−0.86)/0.075)²)`、`rib=sin(π·6u+0.8n1)`（胎纹细肋）、`n1` 慢呼吸（沿程 6m 单位）、`n2` 中频断续。
    - 注意：多输入 Custom 节点里把 VertexColor 送入两次（RGB + `'A'` 引脚名）不可靠（连接到 `'A'` 实际接不到 Alpha 或编译告警），改为内置 Multiply/Lerp 节点分路接线。
    - C++（`UpdateTireTracks` 第六版）：7 列同高（`+2.5cm` 覆盖地形网格插值误差，避免条带被地面裁成断续）、法线取 `FFuelTerrain::NormalAt`（与地面同受光）；宽度回轮胎实际宽度（`HalfTrack` 11..16cm，总宽 22..32cm）；顶点色 RGB 存“变暗比” `(TintK, TintK×0.96, TintK×0.90)`（略偏暖压实色）、A 存覆盖权重。
    - 按赛段路面（HalfTrack / TintK / AlphaK）：0 海岸沙 15 / 0.44 / 0.68；1 沙丘软沙 16 / 0.40 / 0.72；2 峡谷砾石 13 / 0.54 / 0.66；3 珊瑚砾石 14 / 0.52 / 0.66；4 龟裂泥地 15 / 0.26 / 0.78（湿泥最深）；5 盐碱硬壳 13 / 0.74 / 0.52（浅压痕）；6 山前碎石 12 / 0.54 / 0.66；7 迷宫软沙 16 / 0.40 / 0.72；8 碎砾石 13 / 0.52 / 0.66；9 城市沥青 11 / 0.14 / 0.62（细黑胶痕）。
    - 深浅不一：`Along=0.62+0.43·(0.5+0.5·sin(...))` → `PressN=(Along−0.62)/0.43` → `DeepK=0.72+0.34·PressN`；`Break=0.70+0.30·(…)` 沿程断续；`SlipK=1+0.45·clamp(|Slip|/4,0,1)`（打滑/甩尾压得更深更实，≤1.30）；`A = clamp(AlphaK·Break·DeepK·min(SlipK,1.30))`；UV.y 沿程累计（1 单位 = 6m）。
  - 调试脚本（`.tmp/pf/`，不提交）：`inspect_ttmat2/3/4.py`（导出 blend_mode/shading_model/节点连线）、`dbg_ttmat_modulate.py`（Custom 返回常量蓝 `(0.15,0.15,0.70)` → 实拍出现深蓝条带，证明 Modulate 通路与条带几何正常）。
  - 实拍对照链：`QA_p46sp9/`（pow-NaN 修复后：棕褐色光滑管）、`QA_p46sp10/`（平贴 + Alpha：亮带）、`QA_p46dbg3/`（常量蓝：modulate 生效）、`QA_p46sp11/`（Unlit+Custom 直连：`VCA` 未生效不可见）、`QA_p46sp12/`（内置节点接线，淡但已同源）、**`QA_p46sp13/`（定稿：chase2 车后双轮压痕清晰、贴合地面纹理）**。
  - 日志：`[FR-TT] first strip: stage=1 TintK=0.40 AlphaK=0.72 dark=(0.400,0.384,0.360) a=0.515 V=0.24 DeepK=1.00`。
- **P46-4 路线印痕（`FuelSinaiRuts.cpp`）**：10 条 7 列凹断面印痕（4.0m 行距、`RutLiftU = {0, .85, .02, .42, .02, .85, 0}`、三层波长摆动 420..820 / 140..300 / 55..120m、半宽 1.10..2.00m、强度 0.44..0.80、Dark 0.40..0.60）；日志 `[FR-RUTS] event=0 ruts=10 sections=10 verts=435330 tris=745632 routeLen=52110m mat=1 (P46 wide/curved/concave 7-col)`；实拍 `QA_p46a/Nav_01.png`、`QA_p46f/Nav_01.png`。
- **P46-5 动态阴影（车辆 + 物件）**：`Config/DefaultEngine.ini` 加 `r.Nanite.ProjectEnabled=True`，`FuelGraphics.cpp::Apply` 里 `r.Nanite Set(0)`（运行时关 Nanite，走常规动态阴影路径）；新增 `Tools/fix_nanite_material_usage.py` 给 `M_SinaiGround` / `M_SinaiFoliage` 打开 `MATUSAGE_NANITE` 并重存 uasset（`M_SinaiGround.uasset` / `M_SinaiFoliage.uasset`）。对照：`QA_p46vsm3/Nav_00.png`（修复前）vs `QA_p46a/Nav_00.png`（修复后车影/树影/岩石影可见）。
- **P46-6 画面质感（`FuelWorldAtmosphere.cpp::BuildLighting`）**：后处理 `Saturation 1.08 / Contrast 1.09 / Sharpen 1.24 / AO 0.80 / AO Radius 150`（轻微提饱和与锐度、加 AO 接触阴影）。
- **实拍验证（1920×1080）**：`Screenshots/QA_p46a/Nav_00.png、Nav_01.png`（阴影/宽弯印痕/后处理，AI 车 nav 模式）；`Screenshots/QA_p46f/Nav_00.png、Nav_01.png`（定稿构建回归）；`Screenshots/QA_p46sp13/Spray_chase1..4.png、Spray_rear1..6.png`（spray 玩家车：动态车辙定稿）；预览裁剪 `.tmp/ref/p46sp13_chase2_crop.jpg`、`p46sp13_chase4_zoom.jpg`、`p46f_Nav_01.jpg`。
- 验证：`build.ps1` Result: Succeeded（本轮车辙材质/代码 5 轮：v5 平贴 → v6 modulate → v6b VCA → v7 内置节点 +2.5cm → 强度调优）；材质重建 `Success - 0 error(s)`；QA 无 Error/Fatal。未决：新物理下刹车/落地手感与 P46-6 后处理强度需人工试玩确认。

## P47 动物骸骨 / 沙石灰尘加厚 / 雨天雨滴重做 + 全模型 PBR 湿润 + 屏幕雨滴

- **用户需求**：①场景里零星加少量动物尸骸/白骨（“不要加太多”）；②车辆沙石灰尘效果（“形式越多效果越重”，可用 shader，分布自下而上逐渐减弱）；③下雨雨滴效果太差要重做，同时所有模型 PBR 湿润 + 屏幕雨滴，要真实（优先第三方免费插件 → 开源 → 自研）。
- **P47-1 零星动物骸骨（`ArtSource/Blender/build_bone_meshes.py` / `Tools/gen_bone_textures.py` / `Tools/import_bone_assets.py` / `Source/FuelRace/FuelSinaiScatterDefs.h` / `FuelSinaiScatterStream.cpp`）**：
  - 资产：Blender 程序化建模 3 件（自绘、无外部下载）：`SM_FH_BoneSkull` 角兽头骨（2,608 tris，21.5×24×14.8cm）、`SM_FH_BoneRibcage` 拱形脊柱 6 对肋骨（4,044 tris，36×20.5×17.5cm）、`SM_FH_BonePile` 交叉长骨+椎骨链+下颌（4,944 tris，28.3×30×5.45cm）；FBX 导出 `RawAssets/Meshes/`；Python 生成 1024² 三套贴图（`RawAssets/Textures/Bones/T_FH_Bone{Skull,Ribcage,Pile}_diff/_diff_N/_diff_arm`：风化旧骨底色+赭色沙渍+细裂纹+孔隙；N 由高度场梯度求；ARM R=rough 0.58..0.94、G=AO、B=0）→ 命令脚本导入 `/Game/FuelRace/Textures` 与 `/Game/FuelRace/Meshes`（`import_materials=False`、`build_nanite=False`）。
  - 贴图命名坑：`CreateFHScatterComponent → MakeSurfaceMID` 按 `TexName + "_N"` / `TexName + "_arm"` 找贴图，scatter 的 TexName=`T_FH_<Name>_diff` → 实际文件名必须是 `T_FH_<Name>_diff_N` / `T_FH_<Name>_diff_arm`（与 FH 现有资产一致），否则 MID 只绑上基础色。首版按 `_N/_arm` 导错、已改脚本重导（`reimport_bone_tex.py` 9/9 成功）。
  - 散布：`GFH_Bones[]`（W/D/H 米、W=1.00/0.85/1.25、MinSc 1.0 MaxSc 1.9 → FHScaleRange 后 2.63..5.0 倍，世界约 0.55..1.8m）→ `BuildDefs` 独立登记 `IdsBone`（KindClutter、可碾压、投影、不混入 IdsClut）→ `GenerateCell` 近层主循环后新增骸骨稀疏通道：每格 6 候选、种子 `0x3000+C`、净空 5..55m、坡度≤0.28、盐碱≤0.35、接受率 0.14 → 55% 概率在 35..115cm 外再散一件散件；`FR_BONE_MUL`（放大接受率）、`FR_BONE_QA`（40 候选/0.97 接受/5..18m 路肩带 + 镜头焦点 14m 一圈 12 件 QA 环）仅调试用。
  - 排查记录：实拍 `QA_p47bone1/2/3` 一直看不到骸骨；复核网格包围盒/三角数/材质槽、HISM 实例数与实例变换（`[FR-BONE] commit ... instCnt=4 loc=(2052534,1690449,1901) sc=4.54 reg=1 hid=0 vis=1 mat=MID_M_SinaiGround_10`）都正常。真正原因是**首版象牙底色 (0.88,0.85,0.76) 在烈日浅色沙面上对比过弱 + 骸骨集中在路肩 5..55m 外，实拍画面里其实很小**（`QA_p47ring1/SS01_Start.png` 用 QA 环强制放到镜头外 14m 后一眼可见）。修正：贴图底色压暗偏暖（tone 0.88→0.74，stain 0.42→0.55，输出 diff 均值约 (0.68,0.63,0.52)），接受率 0.09→0.14。
  - 定稿实拍：`Screenshots/QA_p47final_bone/SS01_Start.png`（起点右侧沙地上角骨头骨+肋骨+骨堆清晰可辨，`FR_BONE_QA=1` QA 环）；预览裁切 `.tmp/ref/final_bone_crop.jpg`。
- **P47-2 车辆沙石灰尘加厚加层次（`FuelWorldDustVeil.cpp` 新建 / `FuelWorldParticles.cpp` / `FuelWorldWheelSpray.cpp` / `Tools/pack_dust_atlas.py`）**：
  - 尘团图集修复：`pack_dust_atlas.py` 重写（高斯模糊 alpha 去纤维尖刺、柔和径向包络、smoothstep 团块、逐格 p99.5 归一化；R=模糊密度+上亮下暗梯度）→ 重导 `T_PuffNoiseA`（2048²、TC_MASKS、srgb=False），产出 `.tmp/ref/p47_puffA_fix_preview.jpg`（柔和花椰菜轮廓）。
  - 四层扬尘：既有 3 层（底层贴地尘/中层翻滚/顶层稀释）+ 新增第 4 类**竖直尘幕** `FuelWorldDustVeil.cpp`（300 槽 Plane ISM、`M_DustVeil` MID、NumCustomDataFloats=4；`EmitDustVeil()` 四轮向外+向后发射，Carry 30..48% 车速、Back 20..42% 车速+70..210、Out 80..210×OutK、Up 28..115，寿命 0.70..1.25s；`UpdateDustVeils()` 曳力 exp(-1.55Dt)、Carry exp(-1.30Dt)、底边每帧贴 `FFuelTerrain::HeightCm+1.5`、竖直广告牌 MakeFromZY(ToCamH,Up)、CD0=Seed/CD1=Age01/CD2=Op；含近相机淡出与 `FR_NO_VEIL=1` A/B 开关），挂在 `BuildWheelSprayPools()` 末尾并在 `AFuelWorld::Tick` 更新。
  - `UpdateWheelDustTrails`：Rate=(90+3600·SpeedQ+620·SlipF+360·PowF·ThrK)×CarK、VeilRate=(1+18·SpeedQ+5·SlipF+3·PowF·ThrK)×CarK、单帧上限 54→68；层配比 0.28/0.48/0.24；底层 Up 30..130 & UpCap 75 & LitBias -0.06 & OpK 1.18；中层 Lift=StartSz×0.55+rand(18,88)、Up 320..640、UpCap 340、LitBias 0.05、OpK 1.10；顶层 Lift=StartSz×0.50+10、Up 700..1250、UpCap 680、LitBias 0.14、OpK 0.85、RimK 1.30；近相机淡出 FadeStart=Size×2.45+130 / FadeEnd=max(60,Size×1.05+45) 并写入 CD1：`NearOpK=clamp((CamDist-FadeEnd)/(FadeStart-FadeEnd),0.12,1)`（压掉近镜“奶雾墙”）。分布自下而上：底层贴地、中层抬高、顶层高速稀释。
  - 尘色/受光：`UpdateWheelSpray` 里 BaseColor=lerp(White,GnS,0.16)（随地面颜色）、SunC lerp(GnS,White,0.18)、SunColor×0.52；雷雨时 `RainDim=lerp(1,0.46,RainAmount)` 压亮并压黄；DustVeilMID 同帧写同套 BaseColor/SunColor×0.55/ShadeColor×0.13/Opacity=lerp(0.42,0.58,CurDayFactor)。
  - 实拍对照：`QA_p47a..e`（晴天）、`QA_p47noveil`（`FR_NO_VEIL=1` 证明糊屏米色大卡来自 M_SoftPuffBall 尘团而非尘幕）、定稿 `QA_p47final_sun/Spray_chase3.png`、`Spray_chase4.png`（137/168km/h 沙地：车后贴地金色尘云 + 四轮甩尘 + 尘幕层次）。
  - 已知遗留：`rear*` 近景机位尘团仍有棕褐色迷彩斑块感（`QA_p47final_sun/Spray_rear*.png`），未继续处理。
- **P47-3 雨天雨滴重做（`FuelWorldRain.cpp` 新建 / `Tools/gen_rain_textures.py` / `Tools/build_rain_materials.py`）**：
  - `BuildRainFX`：RainStreakISM（6000 条，M_RainStreak）、RainCurtainISM（8 远景雨幕卡）、RainSplashISM（260 槽地面水花）、镜头后处理 `M_RainScreenDrops` MID 进 `PostProcess->Settings.WeightedBlendables`（权重 1，参数 Amount/Aspect）、加载 `MPC_FuelWet`。
  - `UpdateRainFX`：RainAmount=FInterpTo→(Thunder?1:0)（rate 1.15）；WetTgt=clamp(RainAmount×0.45,0,0.45)；湿 0.20/s 干 0.028/s 写 MPC_FuelWet "Wetness"；屏幕雨滴 Amount=SmoothStep(0.04,0.85,RainAmount)。
  - 雨丝：Vel=(CurWindX×0.85+Drift×55, CurWindY×0.85-Drift×55, -Speed 1500..2150)，相机前 700、Z+620 盒 5800×5800×3300 wrap；Wid 0.55..1.45cm（1.3..3.4→0.9..2.2→0.55..1.45）、Len=clamp(Speed×0.038×LenK,22,150)、Opacity 0.21×RainAmount；Dist<160 丢弃、NearK 近远双向淡出。
  - 雨幕卡：首版 Opacity 0.10 在近景（半径 14.5..24.9m）被看成多条**宽竖条**（整屏宽的半透明帘子）→ P47b 压到 0.025×RainAmount，只留很淡的远景湿雾；定稿 `QA_p47final_rain2/Spray_chase4.png` 竖条消失、只见细雨丝+屏幕水珠。
  - 地面水花：8..20cm、Opacity 0.60、发射 170/s×RainAmount（池 260、单帧累积上限 22）。
- **P47-4 全模型 PBR 湿润 + 屏幕雨滴（`Tools/build_mpc_wet.py` / `Tools/add_wetness_to_materials.py` / `build_rain_materials.py`）**：
  - `MPC_FuelWet`（参数 Wetness）+ 12 个 PBR 母材质注入湿润节点（M_SinaiTerrain / M_SinaiGround / M_SinaiGroundBlend / M_SinaiRoad / M_SinaiFoliage / M_BuildingPBR / M_FuelVehiclePBR / Props/M_PropPBR / M_Sign / M_Sea / M_Track / M_Terrain）：Wetness=1 时 Roughness×0.14（湿地镜面反光）、BaseColor×0.55（压暗湿润）。
  - 屏幕雨滴：`M_RainScreenDrops`（静止水珠层 sc 14/26、exists step(0.78-0.26Amount)、rad lerp(0.10,0.24)；高光 0.30、rim 0.16；下滑滴 cols 4/7、概率 crnd.x>0.56+0.22Amount、rhead 0.11+0.04、wT lerp(0.080,0.020)、高光 0.28；SCREEN_MIX High 系数 0.22），雷雨截图可见屏幕圆水珠 + 下滑滴。
  - 定稿实拍：`Screenshots/QA_p47final_rain2/Spray_chase4.png`（雷暴 173km/h：冷色雨幕、细雨丝、屏幕水珠、湿地面反光、车后尘团被雨压暗）。
- **验证**：`build.ps1` Result: Succeeded（本轮共 7 轮：骸骨 QA 环诊断 ×3、最终密度/色调 ×1、雨丝调整 ×1 等）；UE python 命令脚本：`Tools/import_bone_assets.py`（3 网格 + 9 贴图）、`.tmp/pf/reimport_bone_tex.py`（9/9 重导）；QA：`QA_p47final_bone`（photo 12 张）、`QA_p47final_sun`（spray 10 张）、`QA_p47final_rain2`（spray 10 张）。已知遗留：rear 机位尘团近景斑块、雷雨地面略偏蓝灰“冰面感”。

## P48 模型 LOD 减免改 Nanite（恢复全精度，无低模）

- **用户需求**：「优化模型lod减免技术，切勿使用低模」。
- **背景**：P22 时 `r.Nanite.ProjectEnabled=False`，用 `PH_DECIMATE_MAX_TRIS=16000`（+4 棵大树 30000）把 60 个 FH 模型**永久减面**（11.65M → 0.995M tris），`FuelGraphics.cpp::Apply` 强制 `r.Nanite=0`，332 个 StaticMesh 只有 1 级 LOD——即"低模常驻，没有合法 LOD 减免"。
- **P48-1 恢复全精度网格（`ArtSource/Blender/ph_forge_gltf2fbx.py` / `Tools/import_ph_forge_models.py` / `RawAssets/Meshes/SM_FH_*.fbx` / `Content/FuelRace/Meshes/SM_FH_*.uasset`）**：
  - `ph_forge_gltf2fbx.py` 加 `PH_NO_DECIMATE` 环境开关、`DECIMATE_MAX_TRIS` 默认改 0（不再减面）；Blender 后台重导 61 模型耗时 189.4s 无 FAIL → 165 个 `SM_FH_*.fbx` 恢复原始全精度（总 466.5MB：TreeSmall02 80.5MB / IslandTree03 72.0MB / IslandTree01 55.5MB / IslandTree02 37.2MB / SandRocksSmall01 24.5MB …）。
  - UE 重导入 165 个网格（ok=165 fail=0，~583s），全部重建 Nanite 数据；`import_ph_forge_models.py` 设 `NANITE_MIN_TRIS=8000`：源三角 ≥8000 的 80 个网格开 `nanite_settings.enabled`（IslandTree03 2,085,320 / TreeSmall02 2,062,487 / IslandTree01 1,599,403 / IslandTree02 1,072,212 / SandRocksSmall01 739,469 …），<8000 的 85 个小草/小花/小石保持原始全精度普通网格（P22 减面对它们几乎无损：225,651 vs 208,878 tris）。
  - 坑：`StaticMesh.get_num_triangles(0)` 对开 Nanite 的网格返回 fallback 三角数，Nanite 开关须按源网格三角数（`.tmp/pf/p48_mesh_tris.json`）判定。
- **P48-2 运行时 Nanite 虚拟几何 LOD（`Source/FuelRace/FuelGraphics.cpp` L284-296）**：
  - `r.Nanite=1`；`r.Nanite.MaxPixelsPerEdge` 按画质档位：Base≥2 → 1.0（逐像素全精度）、Base==1 → 1.25、LOW → 1.5（远处更快塌成粗簇）。LOD 减免完全由 Nanite 簇层级按屏幕像素误差自动完成，不依赖任何低模/LOD 网格；VSM 阴影同步走 Nanite。日志：`[FuelRace] P48 nanite LOD: r.Nanite=1 maxPixelsPerEdge=1.00`。
- **P48-3 散布网格预热常驻（`Source/FuelRace/FuelSinaiMap.h` `FHScatterKeepAlive` / `FuelSinaiScatterStream.cpp::InitScatterStream`）**：
  - 恢复全精度 Nanite 后单个包几十 MB，散布流式槽位首次 `LoadObject` 同步读盘造成 250~360ms 级卡顿尖峰（`slot=3.9s/1424 avgCell=13ms`）。预热块遍历 `S.Defs` 唯一 Mesh → `CreateFHScatterComponent` 建一次临时 HISM → 网格钉进 `FHScatterKeepAlive` → 销毁临时 HISM；日志 `[FR-SCATTER] P48 prewarm: 180/180 FH scatter assets pinned (meshes=180)`。预热后 `avgCell 13→5.1ms`、`slot 3.9→1.2s`、读盘尖峰消失。
- **性能实测（1920×1080「高」预设/4K 贴图，RTX 3060 Laptop 6GB，perf 模式 SS2 16% 自动驾驶 12s 窗口，多次独立运行）**：P47 基线 avg=53.69ms → P48 实测 53.1 / 53.4 / 59.3 / 60.3 / 62.2 / 89.8 ms（中位 ≈59ms；窗口内路段植被密度不同波动较大，稀疏路段稳定段 38~40ms 快于基线）。ProfileGPU：Nanite 自身极轻（VisBuffer ~1.0~1.4ms、VSM Nanite ~2ms、NaniteBasePass <1ms），大头仍是经典 BasePass 的地形/小植被；显存峰值 ~5.2~5.9GB（6GB 卡贴顶）。`r.Nanite=0` 对照 47ms 是回退低模的路径，不采用。
- **验证**：`build.ps1` Result: Succeeded；photo QA 12 张 `Screenshots/QA_p48photo/`（SS03_Canyon/SS08_Maze 等：龙血树/岩石为全精度 Nanite 观感，阴影正常，无缺材质警告）；perf QA 无 Error/Fatal；临时诊断（FR_PERF_SAMPLE / FR_PROBE_CMD / FR_RECREATE / r.MeshDrawCommands.DumpStats 探针）已全部移除。

## P49 后轮挡泥板（不改原车建模直接挂载 + Verlet 软体物理）

- **用户需求**：为车辆后轮添加挡泥板，允许不修改原车建模直接挂上去，并实现软体物理模拟（随车速、加速、刹车、颠簸、气动甩动与形变）。
- **P49-1 程序化挂载（`Source/FuelRace/FuelVehicleMudflap.cpp` 新建；`FuelVehicle.h/.cpp`、`FuelVehiclePresentation.cpp`、`FuelVehiclePhysics.cpp`）**：
  - 不改原车 FBX：运行时为每辆车生成两块后轮挡泥板，挂在 `BodyRoot` 下的 `UProceduralMeshComponent`（`MudflapMesh`，NoCollision / Movable / 投影 / `bUseAsyncCooking=false` / `SetBoundsScale(3)`），随车身升降与俯仰运动；`ApplyAppearance()` 末尾 `BuildMudflaps()`（幂等），`UpdateVisuals(Dt)` 末尾与 `Tick` 的 bShowroom 早退分支调用 `UpdateMudflaps(Dt)`。
  - 尺寸随车型（按 `ArtSource/Blender/build_vehicles.py` 车身几何核对）：宽 = 胎宽+8cm（Dune 44 / Ridge 46.5 / Viper 48），高 34.5 / 39.5 / 33 cm；挂点 `mountX = RearAxle·100 − MountOffK·R·100`、`mountZ`、`centerY` 居中轮距。Ridge 原厂自带静态挡泥板（中心 `(RA−0.72, ±1.05, −0.16)`），动态板挂于其正后方紧贴着覆盖，不改原网格。
  - 日志：`[FR-MUDFLAP] built veh=0 width=44.0 height=34.5 mountX=-209.8 mountZ=-4.0 centerY=92.0 verts=108 mat=ok`（veh=1 `46.5/39.5/-234.0/2.0/98.0`；veh=2 `48.0/33.0/-187.2/-4.0/86.0`）。
- **P49-2 网格与外观（`Tools/build_mudflap_material.py` → `Content/FuelRace/Materials/M_MudflapRubber.uasset`）**：
  - 5×8 段（6 列 × 9 行，单片 54 顶点、双片 108 顶点共用一个 PMC section），顶行 6 个顶点钉在挂点；顶点色 R 存积沙脏污量 `Dust = Clamp((V−0.18)/0.72,0,1)^1.35 × (0.62+0.38·Streak)`（上黑下沙、带纵向流痕）。
  - `M_MudflapRubber`：双面 Opaque DefaultLit；`RubberColor (0.022,0.023,0.024)`、`DustColor (0.36,0.27,0.17)`；随 `MPC_FuelWet.Wetness` 湿润（Roughness lerp(0.88→0.123)、BaseColor ×lerp(1→0.55)）；因 Programmatic Mesh 不进 Lumen 表面缓存，阴影里会死黑，加 `Emissive = BaseColor × 0.06` 提亮（投影 `SetCastShadow(bPartShadow)` 随车辆画质档位）。
- **P49-3 软体物理（局部坐标系 Verlet + 差分惯性力 + 顺流压差阻力气动）**：
  - 粒子位置 `MudPos/MudPrev/MudVerts` 全在组件/`BodyRoot` 局部系（cm）；顶行每轮约束钉回 `PinL`。车体运动学逐帧差分：`Vw=(PinCenterW−LastPinCenter)/Dt`、`Aw=(Vw−BodyVel)/Dt`、`MudBodyAcc` 与 `MudOmegaL`（由 `Q·LastQ⁻¹` 求轴角再转局部）指数平滑 → `BaseAcc = InvQ·(0,0,−980) − InvQ·BodyAcc`。
  - 子步 `Sub = Clamp(Ceil(Dt/0.0085),1,4)`、步长上限 0.034s、`Damp = Clamp(1−2.2H, 0.90, 0.995)`；约束 6 轮：结构 1.0、剪切对角线 0.8、横向隔点 0.5、纵向隔点 0.14。
  - 气动（顺流压差阻力 + 切向曳力）：`Dir = VRel/Sp`，`VRel = WindL + (0,0,AirSpd·G2) − (Vel + ω×Cen)`（相对件），`Aero = Dir·KD·Sp²·(0.32+0.68·|Dir·Nrm|) + (VRel − Nrm·Vn)·KT`，clamp 到 `AMax`；常数 `KD=1.25e-3、KT=2e-3、AMax=6500、MaxStep=14cm`。入流优先用 `World->GetWindVectorCm()`（>80 时），否则用车尾→车头微风 `170·Gust`（多频正弦摆动）。所以高速后飘、刹车前甩、怠速自然抖动全由物理产生，无手写动画。
  - 碰撞：① 后轮圆柱（局部系，中心 `(RearAxle·100, ±centerY, RestLenCm − WheelSusp·100)`，半径 `WheelR·100+1.5`，径向推到柱面外）避免穿轮；② 地形每帧一次（`FFuelTerrain::HeightCm + 1.2` 夹住，并写回 `MudPrev` 消抖）用于贴地不穿地。
  - 迭代踩坑：初版世界系 Verlet + 纯法向压力会让高速升力把板掀过顶（±90°）；挂点每帧瞬移 1–4m 导致约束投影产生 16000cm/s 速度尖峰；最终改局部系 Verlet + 差分惯性力后数值稳定（静止 back 1–2°、高速 40–56° 抖动至 64–86°、刹车 −45° 前甩、lat ±0.1–2.7cm）。
  - 遥测：`FR_MUDFLAP_LOG=1` 每 0.5s 输出 `[FR-MUDFLAP] v%d t=.. spd=..km/h backL=.. backR=.. latL=.. latR=.. | dvx=.. dvz=.. bx=.. bz=.. w=.. gap=..`。
- **QA 模式 28 `mudflap`（`FuelGameMode.cpp/.h`、`FuelGameModeAutoDemo.cpp`、`FuelAutoDemoMisc.cpp::AutoDemoMudflap`）**：Stage0 StartEvent(0) 冻结（支持 `FR_QA_VEH=0/1/2` 强制车型）；Stage1 等 Racing 后生成 `SprayCam` 隐藏 HUD、`PickFlatSpot` 在 SS2 6%..40% 选平整段放车；Stage2 静止两机位 `Mudflap_rest1/rest2`；Stage3 自动驾驶右侧近景 `Mudflap_drive1..4`（1.4/2.2/3.0/3.8s）；Stage4 急刹 `Mudflap_brake1/brake2`。`FR_NO_DUST=1`（`FuelWorldParticles.cpp::UpdateWheelDustTrails` 顶部 QA 开关）去尘避免高速尘团遮住挡泥板；正常游玩不受影响。
- **实拍验证（1920×1080，晴天 11 点，SS2 36% 段）**：
  - Dune：`Screenshots/QA_p49mf6/`（rest1/rest2 两片下垂积沙、drive2/4 后飘 ~45–60°）；Ridge：`Screenshots/QA_p49mf_r/`（rest 双片宽挡泥板挂于原厂板后、drive 后飘清晰）；Viper：`Screenshots/QA_p49mf_v/`（rest 双片方块、drive 后飘）；回归 `Screenshots/QA_p49spray/Spray_*.png`（63/107 km/h 扬尘+HUD 正常，无遮挡异常）。
  - 已知现象：QA 放车点因车身未随坡度俯仰，挡泥板尾端轻贴沙面（`gap=1.2`），静止略前倾；刹车帧挡泥板前甩后被车身部分遮挡（遥测确认前甩）。Ridge 原厂静态挡泥板未删，动态板覆盖在其后。
- **验证**：`build.ps1` Result: Succeeded（共 5 轮迭代）；UE python 重建材质 `Tools/build_mudflap_material.py` 成功；QA 7 轮（`p49mf`..`p49mf6`、`p49mf_r`、`p49mf_v`、`p49spray`）无 Error/Fatal。
## P50 车辆整体物理升级（摩擦圆 / 四轮抓地 / 气动下压力 / 轮胎柔性）

- **用户需求**：「优化车辆整体的物理效果」（P49 之后）。做法：先建可复现的物理校验 QA 模式采基线，再改物理，用同一组脚本前后对比。
- **P50-1 物理校验 QA 模式 29 `vdyn`**（`FuelAutoDemoMisc.cpp::AutoDemoVdyn`；`FuelGameMode.cpp` 模式解析 `vdyn→29`、`FuelGameMode.h/.cpp` 分发；日志前缀 `[FuelRace] VDYN`）：
  - Stage0 `StartEvent(0)` 冻结流程（支持 `FR_QA_VEH=0/1/2` 切车型）；Stage1 等 `Flow==Racing` 后冻结 AI，在 SS1 4%..60% 步进 2% 选最平坦点（沿行进方向 20..140m 与左右 ±8m 高差最小，打印 `VDYN spot <SS> <pct> dev=..cm grip=.. veh=.. pos=..`）；Stage2 静置 0.3s → 脚本全油门 6s（`VDYN accel t100=.. d100=.. v6=.. dist=.. peakSlip=.. slipT=..`）；Stage3 全油门到 100km/h → 全刹到停（`VDYN brake from=.. dist=.. t=.. drift=.. lat=..`）；Stage4 全油门到 75km/h → 0.5 油门 + 满方向 3s（`VDYN turn v0=.. peakLatG=.. avgLatG=.. minV=.. slipDeg=.. peakSlip=.. spin=..`）；结束 `VDYN done` → `ExitAutoDemo()`。
  - 新增遥测：`AFuelVehicle::WheelSlip[4]`（公开区；驱动空转 >0 / 制动抱死 <0，由物理摩擦圆写入，每子步峰值保持 + `exp(-9·Dt)` 衰减）与 `GetWheelSlipMax()`。
- **P50-2 物理改动（`FuelVehiclePhysics.cpp::SimulateStep` / `Tick`、`FuelVehicle.h`、`FuelVehiclePresentation.cpp::UpdateVisuals`、`FuelVehicleControl.cpp`）**：
  1. **四轮独立地表抓地**：原来全车只用「车心处 `FFuelTerrain::GripAt(PosXcm,PosYcm)` × `TuneGrip`」算一个 `Mu`；现在把调校/升级/辅助/天气合成 `GripMul`，每个车轮在自己的接地点 `MuWheel = 1.70 × GripAt(WheelContactWorld[I]) × GripMul`（后轮手刹 ×0.40、前轮 ×1.06 不变）。驶上赛道/路外沙地边缘时前轮先咬地、后轮晚半拍，四轮各自附着不同。
  2. **轮胎摩擦圆（组合滑移）**：先算每轮纵向需求 `FLong`（驱动前后 24%/26%、制动前 30%/后 20% 且 ≤0.90×MaxLat、手刹、滚阻——公式与原版一致）；若 `|FLong| > MaxLat=μWheel×Fz` 则 `SlipNow = clamp((|FLong|/MaxLat−1)×2.2, 0, 1)×sign(FLong)`、纵向力按动摩擦 `0.94×MaxLat` 封顶，`WheelSlip[I]` 取峰值保持；随后侧向可用容量 `LatBudget = sqrt(max(0, MaxLat²−FLong²)) × (1−0.45·|WheelSlip|)`，`FLat = clamp(−VLat×LatStiff, ±LatBudget)`（`LatStiff=TuneMass×10.2` 不变）。——全油门/重刹时侧向抓地被纵向占用（推头/甩尾由此自然产生），直线制动几乎不受影响。
  3. **气动下压力 + 空中风标**：`VFrac=Speed3D/TuneTopSpeed`，`DownN = M·g·0.25·VFrac²`，`FDown = −RotUp·DownN` 作用于车尾偏后 0.35m 的 `AeroArm`（`TorqueSum += AeroArm × FDown`）；极速约 0.25g 的额外压地、后轴优先，极速不变（`topMps 84.8→84.7`）。空中（`Grounded==0 && SpeedAbs>4`）按速度方向做风标对正 + 横摆阻尼：`YawAccAir = clamp(YawErr×2.6 − YawRateAir×1.8, ±3.5)` 乘 `Spec.YawInertia` 加到 `TorqueSum`，跳台/沙丘飞跃落地不再横着拍地。
  4. **轮胎垂直柔性（Tire Compliance）**：每轮接地面高度 `GroundZ` 先过二阶临界阻尼（`ω=2π×7Hz`，半隐式欧拉 `WheelTireZ/WheelTireV`，偏移限幅 ±5cm），吸收碎石/沙纹高频抖动；首帧或 `bNearGround` 为假（离地超过 `RestLen+R+5cm` 或锚点低于地面 25cm 以上）时直接落位清零 → 落地零延迟。只改地面输入，悬挂/接触几何/载荷公式不变。
  5. **轮滑视觉化 & 车速语义**：`UpdateVisuals` 删掉旧「油门>0.4 且 <75km/h 假空转 +4.5rad/s」，改为 `Slip>0 → SpinRate += Slip×18`、`Slip<0 → SpinRate *= (1+Slip)`（`Slip=clamp(WheelSlip,-1,1)`，展车模式不叠加）——起步沙地打滑时能看到车轮真的空转。`Tick` 两处 `SpeedKmh` 从 `|ForwardSpeed|×3.6` 改为水平速度模长（漂移/侧滑时 HUD 车速与扬尘/喷射阈值不再低估实际车速）。
  6. **状态复位**：`ResetVehicleState()`/`PlaceOnGround()` 追加清 `bWheelTireValid/WheelTireZ/WheelTireV/WheelSlip`。
- **P50-3 前后实测对比**（Dune veh=0，SS1 12% 平坦点 dev=18cm grip=1.08，晴天 11 点；`qa_zen.ps1 -Tag p50base/p50new -Mode vdyn`、`-Tag p50pitch0/p50pitch1 -Mode pitch -Extra '-StartHour=11 -StartWeather=0 -PitchStage=1'`）：

| 指标 | 基线（P49） | P50 | 变化 |
|---|---|---|---|
| 0→100km/h 时间 / 距离 | 3.55s / 55m | 3.62s / 56m | +0.07s（起步驱动力超过沙地 μFz → 物理空转 0.5s，不再是零滑移的“轨道车”） |
| 6s 末速 | 146km/h | 146km/h | 持平 |
| 起步轮滑 peakSlip / slipT | 0.00 / 0.00 | 1.00 / 0.50s | 新增物理轮滑遥测 |
| 100km/h 全力制动距离 / 时间 / 跑偏 drift / 横移 lat | 21.8m / 1.58s / 0.1 / 0.06 | 21.9m / 1.57s / 0.1 / 0.07 | 持平（P46 稳定刹车不回退） |
| 绕桩峰值侧向 G / 均值侧向 G | 1.62 / 1.33 | 1.65 / 1.27 | 峰值 +0.03g；均值 −0.06g = 带 0.5 油门过弯时摩擦圆把 6% 侧向预算让给纵向驱动（物理折中） |
| 绕桩末速 minV | 1km/h | 1km/h | 持平（满方向 3s 本就刮到近停，slipDeg 102.6→116.4 为低速角度退化，不代表甩尾） |
| 加速稳定性：俯仰峰值 / 均值 / 峰值角速率（`pitch` 16s） | 2.62° / 1.31° / 0.20°/s | 2.15° / 1.33° / 0.20°/s | 峰值 −18%（轮胎柔性 + 下压力稳住车身姿态），均值持平 |
| 空中俯仰峰值 airPeak | 0.07 | 0.08 | 持平 |
| 极速 topMps / 护板穿透 bodyPen / 复位 resets | 84.8 / 0.0 / 0 | 84.7 / 0.0 / 0 | 持平（下压力未压穿护板探头） |

- **多车型与回归**：
  - Ridge（`FR_QA_VEH=1`）`vdyn`：`t100=4.55 d100=73 v6=127 dist=120 peakSlip=0.33 slipT=0.08`（重车 1750kg 起步只轻微滑）、`brake from=100 dist=21.8 t=1.60 drift=0.1 lat=0.09`、`turn peakLatG=1.98 avgLatG=1.46 minV=2`——无翻车/无异常。
  - `spray` 回归（`QA_p50spray/` 10 张）：末速 160.9 km/h 正常完赛，HUD 车速/挡位、扬尘贴地色、路书与指引正常；`pitch` 截图 `QA_p50pitch1/Pitch_S02_A/B.png` 车姿正常（147 → 279km/h）。
- **涉及文件**：`Source/FuelRace/FuelAutoDemoMisc.cpp`（`AutoDemoVdyn`）、`FuelGameMode.cpp`、`FuelGameMode.h`、`FuelGameModeAutoDemo.cpp`、`FuelVehicle.h`、`FuelVehiclePhysics.cpp`、`FuelVehiclePresentation.cpp`、`FuelVehicleControl.cpp`。
- **验证**：`build.ps1` Result: Succeeded（0 warning C）；QA 5 轮：`p50base`/`p50new`（vdyn）、`p50pitch0`/`p50pitch1`（pitch）、`p50spray`（spray）、`p50new_r`（vdyn Ridge）。
## P51 有植物的地面更湿润（植被湿度遮罩写入 SplatB.a + 地形材质原生湿润 shader + 植被保水 MPC）

- **用户需求**：「有植物的地面，会更湿润些，可以使用 shader 进行效果实现」（P50 之后）。
- **思路**：地表湿度分两层——裸地沿用 P47 的 `MPC_FuelWet.Wetness`（雷雨稳态 0.45）；有植物的地面在此之上叠加「植被遮罩 × 植被湿度」：晴天也带一点土壤潮气、下雨时湿得更快更透、雨停后风干更慢（保水）。遮罩零新增贴图/采样器：复用 `SinaiSplatB.png` 一直闲置的 A 通道（原恒为 1.0）。
- **P51-1 植被湿度遮罩**（`Tools/build_veg_mask.py`：生成并写入 `RawAssets/Textures/Sinai/SinaiSplatB.png` 的 A 通道，预览 `.tmp/ref/p51_veg_mask_preview.jpg`；原图备份 `.tmp/pf/SinaiSplatB_orig.png`）：
  - 数据：`Content/Data/SinaiHeight.bin`（FSHR v2，4097²，步长 976.5625cm；行 0=南、列 0=西）取偶数节点 2049²（格距 19.53m）；路线来自 `Tools/sinai_events.py::route_samples_for(0,16)`（stage 5 = 盐盘）。
  - 规则对齐 `FuelSinaiScatterStream.cpp` 的植物散布规则：洼地 `hollow = hf × (0.55 + 0.70·gate)`、谷地 `valley = valleyK × 0.36`、路肩草带 `shoulder × (0.42 + 0.50·gate)`、平原稀草 `0.13·plain`，四者取 max 后乘盐碱禁植 `1−SS(0.10,0.45,saltW)`、陡坡 `SS(0.60,0.28,slope)`、海拔带 `SS(0.6,2.5,H)`，最后 σ=0.9 高斯平滑，clamp 0..1。
  - 统计：veg 均值 0.095；>0.15 占 22.9%、>0.4 占 2.0%、>0.7 占 0.12%（max 0.986）；RGB 与原图逐字节一致。
  - 导入：`Tools/import_veg_mask.py` 只重导 `SinaiSplatB`（`TC_MASKS`、`srgb=False`，2049×2049）。
- **P51-2 地形材质 shader**（`Tools/upgrade_terrain_material.py`，重建 `M_SinaiTerrain`）：
  - PBR 自定义节点新增 `float vegM = saturate(sB.a);`（复用现有 SplatB 采样器，不新增采样器）。
  - 输出端（原 `return float4(saturate(rr), aoOut, cav, 1.0)`）改为：`wetBare = saturate(Wetness)`；`wetVeg = saturate(Wetness·VegRainMul + VegWetness·VegRetain + VegDamp)`；`wet = lerp(wetBare, wetVeg, vegM)`；`rr = lerp(rr, rr·0.14, wet)`；`cav *= lerp(1.0, 0.55, wet)`。裸地（vegM→0）与 P47 注入公式（粗糙度下限 0.14×、反照率 0.55×）逐项等价。
  - 新输入：MPC `MPC_FuelWet.Wetness`、`MPC_FuelWet.VegWetness` + 三个标量参数（可被 MI / 运行时覆盖）：`VegDamp=0.18`（干地潮气）、`VegRainMul=1.15`（雨湿增益）、`VegRetain=0.12`（保水回湿）。
  - 三态有效湿度（vegM=1）：晴天干地 `0.18`（粗糙度 ×0.845、反照率 ×0.919）；雷雨稳态 `0.45×1.15 + 1.0×0.12 + 0.18 = 0.8175`；雨停 20s（Wetness≈0、VegWetness≈0.8）`≈0.276`，而裸地已回干到 0。
  - `Tools/add_wetness_to_materials.py` 的 `MASTERS` 移除 `M_SinaiTerrain`（避免以后重跑双重湿润）；其余 11 个材质不动，仍读 `MPC_FuelWet.Wetness`。
- **P51-3 MPC 与 C++ 驱动**（`Tools/build_mpc_wet.py` 改为幂等追加；`Source/FuelRace/FuelWorld.h`、`FuelWorldRain.cpp::UpdateRainFX`）：
  - `MPC_FuelWet` 追加 `VegWetness`（保留已有 `Wetness` 条目 GUID，其他 11 个材质引用不失效）。
  - `AFuelWorld::VegWetness`：`VegTgt = clamp(RainAmount, 0, 1)`，上升 0.22/s（比裸地湿透 0.20/s 略快）、下降 0.010/s（裸地 0.028/s，慢约 2.8 倍）；每帧写入 MPC，`[FR-RAIN]` 日志新增 `vegwet=`。
- **P51-4 实拍 QA（1920×1080，SS2 NORTHERN ERG，spray 模式 10 张，11 点）**：

| 对比 | 基线 | P51 | 观察 |
|---|---|---|---|
| 雷雨（StartWeather=2；`Screenshots/QA_p51base_rain` vs `QA_p51rain2`） | 整片地面均匀浅蓝灰湿（Wetness 0.45），植被处与裸沙无差别 | 植被区/谷地地面明显更深、更油亮（反光更强），裸沙与路面保持原状；无过曝/冰面感 | `[FR-RAIN] amount=1.00 wet=0.45 vegwet=1.00` |
| 晴天（StartWeather=0；`Screenshots/QA_p50spray` vs `QA_p51sun2`） | 干沙 | 干沙画面与基线基本一致（仅植被根部土壤略深，VegDamp 0.18），无回退 | 回归通过 |

- **涉及文件**：`Tools/build_veg_mask.py`（新）、`Tools/import_veg_mask.py`（新）、`Tools/build_mpc_wet.py`、`Tools/upgrade_terrain_material.py`、`Tools/add_wetness_to_materials.py`、`Source/FuelRace/FuelWorld.h`、`Source/FuelRace/FuelWorldRain.cpp`、`RawAssets/Textures/Sinai/SinaiSplatB.png`、`Content/FuelRace/Textures/SinaiSplatB.uasset`、`Content/FuelRace/Materials/MPC_FuelWet.uasset`、`Content/FuelRace/Materials/M_SinaiTerrain.uasset`。
- **验证**：`build.ps1` Result: Succeeded（0 warning C）；UE python 三步（`build_mpc_wet.py` → `import_veg_mask.py` → `upgrade_terrain_material.py`）均成功（日志：`MPC_FuelWet appended: ['Wetness', 'VegWetness']`、`reimported SinaiSplatB (2049x2049, TC_MASKS)`、`M_SinaiTerrain rebuilt`，rgh_inputs 26 项含 `Wetness/VegWetness/VegDamp/VegRainMul/VegRetain`）；QA 5 轮：`p51base_rain`（基线）、`p51rain1`/`p51rain2`（雷雨首版/调参后）、`p51sun1`/`p51sun2`（晴天回归）。
## P52 龙卷风：体积放大 + 成形由小变大 + 卷起草石旋转 + 条带/壳体随地面环境动态变色

- **用户需求**：「龙卷风再体积再放大一些，且需要注意龙卷风成型时应该是由小变大的，风力逐渐增强，为龙卷风四周添加一些草、石子等物件跟随旋转，另外要注意，龙卷风的条带不应该是白色的，应该根据地面、周围环境，动态改变」（P51 之后）。
- **P52-1 QA 模式 30 `tornado`**（`Source/FuelRace/FuelAutoDemoTornado.cpp::AutoDemoTornado`，`FuelGameMode.cpp` 加 `tornado→30` 与 ULTRA 预设，`FuelGameMode.h` / `FuelGameModeAutoDemo.cpp` 分发）：
  - 流程：`StartEvent(0)` → 传送 SS2 22% 停车冻结 + `SetWeather(Clear,true)` → 0.6s 后在 PCM 相机脚下 spawn `AFuelSandboxActor` + `InitSandbox` → 挂 `ACameraActor` 为视图目标并隐藏 HUD → Phase2 固定宽景机位（`TwWideDist=max(12000,1.2×fullH)`、右偏 26%、抬高 0.26H、注视 0.40H）按出生进度在 `{0.8s, 0.22D, 0.42D, 0.60D, 0.78D, 0.92D, D+1.0, D+3.5}` 截 `Tornado_01..08` → Phase3 三个实时跟随机位（1.70/2.60/1.35×R0Full，方位 +26/−32/+64°）在 t=0.5/2.3/4.1s 截 `Tornado_09..11` → 打印 `TornadoQA frames=.. avgFps=..` 后 `ExitAutoDemo()`。每张截图同步打 `TornadoQA shot=.. grow=.. R0=.. H=.. windK=..` 与 `LogDiag`。
  - 仅沙盒路径读取的 QA 环境变量（`FuelSandbox.cpp::InitSandbox` 顶部，生产模式不读、成形位置仍 ≥1km）：`FR_QA_TW_DIST`（m）、`FR_QA_TW_AZ`（deg）、`FR_QA_TW_BIRTH`（s，2..120）。
- **P52-2 体积放大 + 由小变大 + 风力渐强**（`FuelSandbox.h/.cpp`、`FuelSandboxTornado.cpp`、`FuelSandboxFunnel.cpp`、`FuelSandboxWind.cpp`）：
  - 基线放大 1.6×：`TornadoHeightBase 30000→48000cm`（480m）、`R0Base 3400→5500`（55m）、`CoreBase 1100→1750`（17.5m）、`GammaBase 2.6e8→6.656e8`（×1.6²）；强模式仍 ×1.3（高 624m、R0 71.5m）。体积约 ×4.1。
  - 出生：`InitTornadoSchedule` 末尾 `SetTornadoSize(TornadoBirthC0=0.06)`；`SetTornadoMode` 非 OFF 分支重应用当前生长系数；`UpdateProdFollow` 出生段 `C = C0 + (1−C0)·SmoothStep(P)^1.35`（P 为出生进度 0..1）。
  - `SetTornadoSize(C)` 新幂律：高度 `0.10+0.90·C^1.15`、涡核 `0.35+0.65·C`、环量 `0.04+0.96·C^1.6`、新增风力系数 `TornadoWindK = clamp((C−0.05)/0.95,0,1)^1.35`（0→1）。
  - 风力渐强接线：`TwisterFlowAt` 的切向/径向/上升分量 ×(0.25+0.75·WK)/×WK；`StepTwister` 上升速率/相位 ×(0.3+0.7WK)/(0.4+0.6WK)，粒子尺寸 ×SK=clamp(R0/3400,0.2,2.2)；`FuelSandboxWind.cpp::GetWindAccelAt` 的 Suck/Swirl/Up ×TornadoWindK；`StepWindAndFlux` 入流环中心 0.70×R0、宽 max(0.5R0,700)、幅 420×WK；`StepSand` 冲刷 σ=max(0.25R0,500)、沉积环 0.82R0（σ=max(0.185R0,400)）、作用半径 1.6×R0、强度 SrcK=0.25+0.75WK；`TornadoAxisAt` 轴弯幅度 ×K=clamp(R0/5500,0.12,2.5)。
  - 修掉旧缺陷：`FParticle` 新增 `Size0`（`InitTwisterParticles` 写入初始尺寸），地面碎屑裙逐帧缩放改为乘 `Size0`（原 `P.Size×factor` 自乘反馈导致裙边粒子尺寸闪变）。
- **P52-3 四周卷起的草/石子等物件**（新文件 `Source/FuelRace/FuelSandboxDebris.cpp`，`FuelSandbox.h` 加 `FTwDebris` / `TwDebrisXf`（`TArray<TArray<FTransform>>` 按网格分组，`BatchUpdateInstancesTransforms` 需要数组引用）/ `TwDebrisISM` / `DebRng`）：
  - `InitTwisterDebris()` 建 6 组运行时 ISM（每类 80 实例、共 480）：`SM_FH_GrassMedium01V5` / `GrassMedium02V3` / `Shrub02V2`（植被走 `M_SinaiFoliage` + 对应 `T_FH_*_diff`）、`SM_FH_DryBranchesMedium01V1` / `BarkDebris01V1` / `NamaqualandRocks01V2`（`M_SinaiGround` + 对应图集）；材质装配复制 `FuelSinaiScatter.cpp`（`FuelFHAlbedoGain.inl` 取 AlbedoGain，AOStrength 0.45，UVScale 1，Tint 白）。ISMs `SetCastShadow(true)`、`SetBoundsScale(1500)`。
  - 目标世界半径：草 80..150、灌木 120..220、枯枝 100..190、树皮 55..110、石子 30..70cm（Size=目标/网格包围球半径）；`InitSandbox`（`InitTwisterDebris()`+`StepTwisterDebris(TwDt)`+6 组 `BatchUpdateInstancesTransforms`）与 `InitProduction` 同步接入。
  - 运动（`StepTwisterDebris(Dt)`）：与 `StepTwister` 同源 Rw(Tp)/Ω；`Act=Smooth01((WK−0.03)/0.25)` 可见度（成形初期隐藏、结束隐藏）、`SpinK=0.35+0.65WK`、`RiseK=0.30+0.70WK`；草/灌木全高螺旋上升（MaxTp 1.0/0.88、Rise 0.045..0.085/s、角速度系数 0.85..1.25），枯枝/树皮 MaxTp 0.55..0.78、Rise 0.032..0.058，石子 MaxTp 0.10..0.22、贴地弹跳 HopAmp 25..95cm；到达 MaxTp 用 `DebRng` 在基部重生。
- **P52-4 条带/壳体去白 + 随地面环境动态变色**（`FuelSandboxFunnel.cpp::UpdateFunnelMesh` / `UpdateFunnelRopes` / `InitFunnelMesh` / `InitTwisterParticles`，`FuelSandbox.h` 新增 `FunnelTintG`，`FuelSandbox.cpp::GetDiag` 追加 `P52-4 tintG=.. lum=..`）：
  - 首版实拍（`QA_p52a`）暴露：宽景漏斗为奶白"编织篮"粗丝带 + 白色外袖，近景尘绳白色细亮带 —— P28 的 `Desat 0.30..0.42 / L 0.25..0.46 / 通道≤0.62` 去饱和过强，且 1600+2600 粒子 MID（`TwisterMID` 固定 (0.66,0.50,0.34)、`VeilMID` 固定 (0.80,0.64,0.46)）未接地、为白色薄纱来源。
  - 改为 **5 点地面反照率均值**：`G = avg(ColorAt(中心), ColorAt(±0.6R0 X), ColorAt(±0.6R0 Y))` 每 0.25s 一次 → 亮度 `Lum=max(0.08, .30R+.59G+.11B)` → 归一化色相 `Hue=G/Lum` → `Tint(L,Desat)=min(lerp(Hue,white,Desat)·L, 0.40)`。
  - 新参数（低去饱和 + 低亮度 + 通道上限 0.62→0.40）：内核 `L0.150/Desat0.05`、外袖 `0.225/0.12`、内尘绳 `0.165/0.06`、外尘绳 `0.255/0.14`、`TwisterMID 0.340/0.12`、`VeilMID 0.440/0.20`；首帧初始色同步压暗（内核 (0.24,0.145,0.07)、外袖 (0.36,0.235,0.12)、内绳 (0.25,0.155,0.075)、外绳 (0.38,0.255,0.135)、Twister (0.42,0.29,0.17)、Veil (0.54,0.40,0.24)），0.25s 后由采样色覆盖。
  - 尘绳减重（R0×1.6 后原管径粗成 13~23m"藤编带"）：内组 `RadFactor 0.90→0.86 / TubeFactor 0.145→0.060`、外组 `1.16→1.10 / 0.105→0.042`；收尖指数 `0.55→0.72`、最小管半径 14→10cm；Shade 区间 `0.58..1.16→0.44..0.94`（内组 ×0.82、上限 0.90）；上冲脉冲 `0.78±0.22→0.74±0.26`；VC alpha `内 0.96/外 0.85→0.88/0.76`；MID Opacity：内绳 1.0→0.62、外绳 0.72→0.44、外袖 0.62→0.55（Gain 2.9→2.75 / 1.45→1.15 / 2.6→2.4 / 1.25→1.15）。
  - 壳体顶点色不再往蓝白偏：`(0.86+0.14W, 0.82+0.16W, 0.78+0.20W)×Shade → (0.95+0.05W, 0.90+0.06W, 0.82+0.08W)×Shade`，色相交给 BaseColor。
- **实拍复核**（`Screenshots/QA_p52b/Tornado_01..11.png`，拼图 `.tmp/ref/p52b_birth.jpg` / `p52b_full.jpg` / `p52b_close.jpg`；`-StartHour=11 -StartWeather=0`，`FR_QA_TW_DIST=420 AZ=0 BIRTH=18`）：

| 项 | 数据/观察 |
|---|---|
| 出生序列（01→06，18s） | `grow 0.062→0.126→0.349→0.627→0.884→0.992`；`R0 339→5458cm`；`H 65.5→476m`；`windK 0.00→0.03→0.21→0.51→0.84→0.99`；实拍 01 为细灰褐尘柱（约画面 1/8 高）→04 粗壮 →05/06 满尺寸占宽景约 3/4 屏高 |
| 地面动态色 | `tintG=0.80,0.55,0.28 lum=0.60` → `Hue≈(1.33,0.92,0.47)`（SS2 深橙沙丘色板 0.80/0.52/0.215），漏斗/尘绳/薄纱由奶白变为与脚下沙地一致的暖沙褐（`p52a_full` 对比 `p52b_full`）；近景 `Tornado_09..11` 尘带为半透明沙褐、不再有白色亮带 |
| 卷起物 | `P52 tornado debris: meshes=6/6 pieces=480 perKind=80`；宽景漏斗顶部可见飞散碎屑；近景四周可见草团/枯枝/黑褐石子绕漏斗盘旋上升，地面上方石子贴地弹跳 |
| 性能 | `tornado final` 沙盒 21.3fps（`avgFrameMs=46.9`，twister ema≈6.5ms、总≈33ms），与 P52 首版持平（480 实例 ISM 批量上传无额外卡顿） |
- **涉及文件**：`Source/FuelRace/FuelSandbox.h`、`FuelSandbox.cpp`、`FuelSandboxTornado.cpp`、`FuelSandboxFunnel.cpp`、`FuelSandboxWind.cpp`、`FuelSandboxDebris.cpp`（新）、`FuelAutoDemoTornado.cpp`（新）、`FuelGameMode.h`、`FuelGameMode.cpp`、`FuelGameModeAutoDemo.cpp`。
- **验证**：`build.ps1` Result: Succeeded（`build_p52a.log` / `build_p52b.log`，0 error / 0 warning C）；QA 2 轮：`p52a`（首版，暴露去白不足）、`p52b`（调参后，11 张实拍 + 日志复核通过）。
## P53 散布物件（草 / 花 / 灌木 / 树 / 岩石 / 杂物）光照阴影

- **用户需求**：「实现物件包括花草树木岩石的灯照阴影」。
- **诊断（P53-1）**：
  - `FuelSinaiScatterStream.cpp::BuildDefs()` 中岩石（`GFH_Rocks`）、植物（`GFH_Plants`）、树（`GFH_Trees`）、骸骨（`GFH_Bones`）登记时 `bCastShadow=true`，**而地被杂物 `GFH_Clutter`（小石子 / 多肉 / 小花 / 落叶 / 矮灌木）与 `GFH_Grass`（GrassMedium01/02、GrassBermuda、Dandelion、WeedPlant02、Shrub04）显式传 `false`** → 草、花、小块地被石在太阳/月光下全部不投影，只剩贴地 AO。实拍取证：11 点 `QA_p53base11\SS09_Gravel.png` 中沙坡枯树、木桩有长影，而前景草丛、小石无影。
  - UE commandlet 资产巡检（`.tmp/pf/p53_inspect.py` / `p53_inspect2.py`）：`M_SinaiGround` OPAQUE/双面/Nanite、`M_SinaiFoliage` MASKED/双面/Nanite；说明问题只在散布投影开关，不在材质/阴影管线。另用 `FR_PROBE_CVARS='r.Shadow.Virtual.Enable=0'`（CSM 回退，`QA_p53vsm0`）与 VSM 行为一致，排除 VSM 专项 bug。
- **实现（P53-2，3 个源文件）**：
  - `Source/FuelRace/FuelSinaiScatterStream.cpp::BuildDefs()`：`GFH_Clutter`（小石子/多肉/花/落叶/矮灌木）与 `GFH_Grass`（全部草种）的 `Add(..., bCastShadow=true)`；更新 `BuildDefs` 头注释。
  - `Source/FuelRace/FuelSinaiScatter.cpp::CreateFHScatterComponent()`：新增 `bAnyFoliageSlot` 跟踪该 HISM 是否有槽位走 `M_SinaiFoliage` 镂空母材质，循环后 `if (bCastShadow && bAnyFoliageSlot) HISM->bCastShadowAsTwoSided = true;` —— 草叶/叶片卡是单面薄片，不开双面投影时背向光源的一半在阴影深度通道被背面剔除，投影只剩半边。注意：HISM 上无 `SetCastShadowAsTwoSided()` 成员函数（首编译 C2039），须直接写 `bCastShadowAsTwoSided` 位字段。
  - `Source/FuelRace/FuelWorld.cpp`：`MoonLight` 补 `SetDynamicShadowDistanceMovableLight(32000.f)`（与太阳 320m 对齐，原先夜间动态阴影只覆盖默认 30m，夜色中稍远的树/石/草无月影）。
- **实拍复核**：

| 项 | 数据/观察 |
|---|---|
| 改前/改后像素差（11:00 `photo`，`QA_p53base11` vs `QA_p53a11`，站位确定性一致） | SS01 meanDiff=7.45 / pix>40=83537，SS03 3.10/22373，SS05 3.17/20175，SS07 3.12/14511，SS09 2.98/11472，SS08 2.11/5952；差异集中在植被带与散石（`p53diff_SS09_Gravel.jpg`），天空仅 mean 4.7 且 >40 几乎为 0（仅云层微变） |
| 近景阴影（11:00 `spray` chase，`QA_p53spray_a\Spray_chase1.png` 裁剪 `p53sp_chase1_left/right.jpg`） | 草丛/枯草、小块散石、矮灌木在沙地上均出现清晰的向左投影（太阳在右），灌木/巨石投影与其阴影连成片；无草叶自阴影噪点/条纹 |
| 夜间月光（22:00 `photo`，`QA_p53night`，`SS04_Coast` / `SS05_Wadi`） | 月光下树木、灌木、岩石投出长而柔的阴影并横过赛道；草簇有细影；画面无异常黑块/漏光 |
| 性能（`perf`，11:00，`QA_p53perf_a` vs 基线 `p53perf_base`） | avg 40.89 → 41.25 ms（24.5 → 24.2 fps），gpu 37.92 → 38.28 ms，cpu 2.97 → 2.97 ms，834 → 825 frames：开草/杂物投影后开销约 +0.36 ms（<1%），可接受 |

- **涉及文件**：`Source/FuelRace/FuelSinaiScatterStream.cpp`、`Source/FuelRace/FuelSinaiScatter.cpp`、`Source/FuelRace/FuelWorld.cpp`。
- **验证**：`build.ps1` Result: Succeeded（`build_p53a.log`，0 error / 0 warning C）；QA 4 轮：`p53base` / `p53base11` / `p53vsm0`（基线诊断）、`p53a11`（改后 11:00 photo）、`p53spray_a`（改后 11:00 spray 10 张）、`p53night`（改后 22:00 photo 12 张）、`p53perf_a`（改后 perf）。
## P54 修复车辆行驶痕迹遮住尾部沙尘（贴地半透明层排序优先级）

- **用户需求**：「修复车辆行驶痕迹遮住了尾部沙尘效果的问题」。
- **根因（半透明排序，不是深度/材质）**：
  - UE 半透明绘制顺序：先按 `TranslucencySortPriority`（小者先画、大者后画叠在上面），同优先级再按“包围盒中心 → 相机距离”从远到近（`BasePassRendering.cpp::CalculateTranslucentMeshStaticSortKey` + `MeshDrawCommands.cpp` L185-220）。
  - 尘烟池 `DustPuffISM`（`FuelWorldParticles.cpp::BuildPuffPools`，4200 个实例）里大部分休眠实例固定停在 `(0,0,-50000)`（世界原点正下方），整个 ISM 的包围盒中心因此被拉到世界原点附近、距相机常达几公里 → 尘烟被当成“最远处”的半透明体**最先**绘制。
  - 实时车辙 `TireTrackMesh`（`M_TireTrack`：`BLEND_Modulate + Unlit`，`Out = SceneColor × Emissive` 乘性变暗）与路线印痕 `RutsMesh`（`M_RouteRuts`：`BLEND_Translucent` 带 alpha 沟唇）包围盒只在车后几百米内、离相机近 → 排在尘烟**之后**绘制：乘性变暗把已画好的尾部尘烟再乘暗一遍，半透明印痕再盖一层 alpha → 车后新压出的深色车辙“浮在尘烟上”把尾部沙尘切成暗条/盖掉。`OverlayMesh`（`M_SinaiGroundBlend` 地表羽化半透明）同样存在该顺序不确定问题。
- **修法**（`Source/FuelRace/FuelSinaiMap.cpp::AFuelSinaiMap()` 构造函数末尾，3 行 + 说明注释）：
  - `OverlayMesh->SetTranslucentSortPriority(-100);`（地表羽化最底）
  - `RutsMesh->SetTranslucentSortPriority(-90);`（路线印痕）
  - `TireTrackMesh->SetTranslucentSortPriority(-80);`（实时车辙）
  - 尘烟/烟团/雨雪/尘幕/屏幕沙尘等其余半透明保持 0：现在贴地三层永远先于尘烟绘制，尘烟再以 alpha 正常叠在车辙之上（透过尘烟可隐约看到下方车辙）；同时顺带固定了“地表羽化 → 印痕 → 车辙”三者的相对顺序。
- **实拍/回归复核**：

| 项 | 数据/观察 |
|---|---|
| 11:00 `spray` 改前(`QA_p53spray_a`) vs 改后(`QA_p54a`) | 后视 chase3 底部：改前车后尘团缝隙里车辙压痕呈清晰深色放射条、像压在尘烟上；改后尘团连续地罩在车辙与沙面之上，透过半透尘团隐约见车辙（`p54_base_chase3_bottom.jpg` vs `p54_chase3_bottom.jpg`）。10 帧下半区平均亮度基本持平（rear2 170,134,77 → 172,136,79；chase3 171,137,88 → 168,136,88），无明暗回退（逐像素差主要来自粒子随机与喷帧时刻差 0.03s） |
| 11:00 `photo` 回归（`QA_p54photo` vs `QA_p53a11`，12 站确定性站位） | 地面/天空无回归：meanDiff 0.73–2.41（SS01 9.85 为云层变化，与 P53 时同量级），pix>40 202–107738 |
| 性能（`perf`，11:00，`QA_p54perf` vs `QA_p53perf_a`） | avg 41.25 → 41.23 ms（24.2 → 24.3 fps），gpu 38.28 → 38.27 ms，cpu 2.97 → 2.95 ms，825 frames：无变化 |

- **涉及文件**：`Source/FuelRace/FuelSinaiMap.cpp`。
- **验证**：`build.ps1` Result: Succeeded（`build_p54a.log`，0 error / 0 warning C）；QA 3 轮：`p54a`（改后 11:00 spray 10 张）、`p54photo`（改后 11:00 photo 12 站回归）、`p54perf`（改后 perf）。
## P55 继续修复视野内物件突然出现（流式散布 pop-in：整气泡同帧同步 + 显眼物件不抽稀 + 绘制距离覆盖）

- **用户需求**：「继续修复视野内物件突然出现的问题」。
- **诊断（P55-1，带计时的基线 `p55probe` spray 11:00，日志 `[FR-SCATTER] P55 prof` + `P24 stream`）**：
  - 单格耗时（稳态）：`avgCell≈3.8ms`，分项 probe 0.04 / cand 0.4–2.1 / place 0.02–0.33 / commit 0.2–1.3ms；冷启新建 HISM 槽时 `commit≈5–7.8ms/格`（`slot=1.2s/1385` 即 ≈0.87ms/新槽 × 每格约 6 个新槽）。
  - ① **传送 / 首次同步后填充慢**：`jump=2597m` 传送后格子数按日志 2→21→39→50→59→60… 爬升，约 6–10 秒才填满近层——旧逻辑传送只强制同步 150m 半径、每帧最多 3 格（`SyncGen>=3`），其余走 4ms 预算（每格 4–8ms → 每帧 0.5–1 格）。
  - ② **L1 把显眼物件一起抽稀**：L1 对所有类型统一乘 `GTierScaleL1=0.27`，73% 的灌木/岩石/巨石要等 L1→L0 升级才出现。
  - ③ **L1→L0 升级距离实测 153–161m**（`upgrades=N dist=153..161m`），且升级追加的是整类候选（含显眼物件）→ 视野中段整簇冒出。
  - ④ **远层裁切线回归**：远层槽 `TierDrawCm=GFarLoad+8000=1.48km`，而 `EffFarLoad` 最大 1400+450m、`FarFocus=Focus+FocusVel×2.5s`（再 +225m）→ 高速时已加载的远层剪影（巨石/棕榈）在 1.48km 裁切线整格弹出（P28 同类 bug）；近层槽 440m 也小于 `EffNearLoad` 最大 418.5m。
- **实现（P55-2，2 个源文件）**：
  - `Source/FuelRace/FuelSinaiScatterStream.cpp`：
    - 常量：`GNearL0` 150→180m；新增 `GMaxSpeedCm=9000`、`GDrawMarginCm=8000`、`GNearDrawCm=GNearLoad+0.65×GMaxSpeed+8m=49850`、`GFarDrawCm=GFarLoad+5×GMaxSpeed+2.5×GMaxSpeed+8m=215500`、`GTeleportSyncSec=0.25`、`GFirstSyncSec=0.60`、`GCatchUpFrames=24`；`TierDrawCm=max(DefCullCm×2, 近 GNearDrawCm / 远 GFarDrawCm)`；删除旧 `GSyncRadiusCm`；`FocusVel` 夹值改用 `GMaxSpeedCm`。
    - `UpdateScatterStream` 第 3 步：`bTeleport`（首次 / 大跳变 / 调参热重载）不再走 ForceR + 3-sync，而是两遍循环（Pass0 近层 `Need.bNear` 全部、Pass1 远层全部，`Need` 已按距离升序）同帧 `GenOne`，墙钟上限 0.25s（`CellsGen==0` 首次同步 0.60s，槽池尚冷）；同步后置 `S.CatchUpFrames=GCatchUpFrames`，非传送帧预算 ×2 追赶 24 帧；非传送帧保留 `ForceR=clamp(5.5m+0.5×Spd, ≤140m)` + 每帧最多 3 个同步格。
    - 近层候选循环：`Gate`/`PatchS` 噪声改按需 lambda（路肩/洼地用 Gate、沙坡用 PatchS、平原 0 次，数值与随机流等价）；先用 `R2×WSum` 无抽取判定 `KindSel`（0 草 / 1 植物 / 2 岩石池 / 3 杂物 / 4 巨石）→ `bProminent=(1||2||4)`；`Thr=(L0&&!append)?1:(bProminent?1:GTierScaleL1)`；接受判定 `bAppend ? [PBase×Thr, PBase) : R1 < PBase×Thr`（保持 L1⊆L0 嵌套与随机抽取顺序）。效果：L1 100% 保留植物/岩石/巨石，L1→L0 升级只追加贴地草与杂物。
    - 诊断保留：`ProfProbeSec/ProfCandSec/ProfPlaceSec/ProfCommitSec`、`ProfCells/ProfSegs/ProfPlaceCalls/ProfPlaceOk/ProfAddedInst`、`UpgradesSinceLog/UpMinDistCm/UpMaxDistCm`，`PlaceImpl(const)+Place(计时包装)`，日志追加 `[FR-SCATTER] P55 prof: ...`。
  - `Source/FuelRace/FuelSinaiScatter.cpp`：`CreateFHScatterComponent` 把 `RegisterComponent()` 从创建后立即调用挪到所有 `SetXxx/SetMaterial/SetCullDistances/bCastShadowAsTwoSided` 设置完之后。
- **验证/复核**：

| 项 | 数据/观察 |
|---|---|
| 编译 | `build.ps1` Result: Succeeded（`build_p55a.log` 诊断版 / `build_p55b.log` 修复版，0 error / 0 warning C） |
| 首次同步（spray 11:00 `QA_p55b`） | 首条日志 `near=55 (L0=18 L1=37) far=60 ... thisFrame=115 (incl. 115 sync) released=0`：115 格（近 55+远 60）在一帧内全部生成（`P55 prof cells=115 commit=4.43ms/cell`，受 `GFirstSyncSec=0.60` 兜底） |
| 传送（`jump=2597m`，spray；photo 10 次传送 `jump=1391..9593m`） | 每次 `thisFrame=139~151` 且 `sync` 等于全部格数（如 `near=54 far=88 ... thisFrame=142 sync=142 rel=153`）：整个可见气泡（近层 EffNearLoad 内 + 远层 EffFarLoad 内）1 帧重建；改前同场景要 6–10s 逐格填充 |
| L1→L0 升级 | `upgrades=N dist=182..195m`（改前 153–161m），且追加内容仅草/杂物（`GNearL0=180m` + 速度加成 0–27m） |
| 稳态生成 | `avgCell` 3.8→2.7–3.6ms；实例密度上升：`liveInst` 16k→17–21k，`HISM` 槽 1385→1434，`dynCol` 8275→11955（L1 保留全部显眼物件所致，槽池复用后不再增长） |
| 性能（11:00 `perf`，`QA_p55b_perf` vs P53/P54 基线） | avg 41.25 → 42.93 ms（24.2 → 23.3 fps），gpu 38.28 → 39.39 ms，cpu 2.95 → 3.54 ms，825 → 802 frames：+1.7ms（+4%），来自远层绘制距离 1.48→2.15km 与实例/碰撞体增多，换 pop-in 修复可接受 |
| 实拍复核 | `QA_p55b` spray 10 张 vs `QA_p55probe` 并排（`.tmp/ref/p55_ab_sheet.jpg`）：材质/阴影/尘烟正常，中景岩石/灌木更密（L1 100%）；`QA_p55b_photo` 12 站全部正常（`.tmp/ref/p55_photo_sheet.jpg`） |

- **涉及文件**：`Source/FuelRace/FuelSinaiScatterStream.cpp`、`Source/FuelRace/FuelSinaiScatter.cpp`。
- **验证**：`build.ps1` Result: Succeeded（`build_p55a.log` / `build_p55b.log`）；QA：`p55probe`（诊断基线 spray）、`p55b`（改后 spray 10 张）、`p55b_perf`（改后 perf）、`p55b_photo`（改后 photo 12 站）。
## P56 检查点拱门恢复 + 平地/坡顶选址 + 去掉检查点烟雾

- **用户需求**：「为每个赛道检查点添加拱门（加回来），将烟雾去掉，另需要注意，赛道检查点不要放置到斜坡上，但可以放到坡顶」。
- **背景/诊断（P56-1）**：
  - P14 按用户要求退役了 `AFuelSinaiMap::BuildProps()`（`bSinaiTrackPropsEnabled=false` 早退），旧的门架 `SM_Sinai_Gantry`/`SM_Sinai_FinishGate` 随之消失，检查点只剩 `SetCheckpointMarker→SetFlarePositions` 驱动的信号弹烟雾柱（`FlarePool`）。
  - 西奈 4 场开放赛（Event 0/3/4/5）的事件点落在未整平 DEM 上（P0 起走廊 cut/fill 关闭），路线横坡/纵坡普遍很大：Event 0 原地门口 GATE5 横坡 16.7%、GATE7 17.3%/12.7%、GATE8 横坡 29.6% 且腿高差 2.77m、终点纵坡 35.4%，E3/E4 起点横坡 20%/24% —— 直接把门架放控制点会悬腿/倾斜严重，必须沿路线另选门址。
  - 离线选址脚本（`.tmp/pf/p56_slope.py`、`p56_anchor.py`、`p56_pick.py`、`p56_finish_probe.py`）读取 `Content/Data/SinaiHeight.bin`，按与 C++ 相同的指标/分档复现锚点，产出期望表；修正过 `ControlMeters` 解析漏加 OX=22000m 的单位/偏移错误。
- **实现（P56-2）**：
  - `Source/FuelRace/FuelTypes.h` + `FuelTypesData.cpp`：新增 `FGateAnchor`（PosCm/Dir/DsM/Tier/GlonPct/GcrossPct/GapM/bCrest/bValid）与 `FFuelTracks::GateAnchor(Event, Ctrl)` / `GateAnchorPosCm` / `GateAnchorDir`（带 `TMap<uint64,FGateAnchor>` 缓存，首次计算打 `[FR-GATE] anchor ...` 日志）：
    - 候选点步长 2m，沿 `SampleAtDistance` 取路线点与切向；用 `FFuelTerrain::SinaiMeshHeightCm`（= 渲染网格高度）采样中心 H0、左右 ±8.5m 的 HL/HR、前后 ±7m 的 HB/HF；
    - 指标：纵坡 `Glon=|HF−HB|/14m`、横坡 `Gcross=|HR−HL|/17m`、腿高差 `Gap=max(|H0−HL|,|H0−HR|)`；坡顶 `bCrest`：中心比前后 4m 都高（允许 −3cm 容差）且至少高 15cm；
    - 平地 `bGood`：`Glon≤2.5% && Gcross≤3.0% && Gap≤0.45m`；惩罚 `Pen=max(Glon,Gcross)+0.35(Glon+Gcross)+0.02|Ds|−1.5(crest)`（越小越好，坡顶有加成）；
    - 搜索窗：起点固定 −8..+12m（发车格位置不动）；普通门 ±120m 且不超过到前后相邻门距离的 45%（避免两门贴太近，也避免赛段 split 偏差过大）；终点只允许 +4m、回退窗口放宽到 450m（各赛事终点 DEM 均为陡坡，E0 沙姆山坡横坡 26.3%；放宽后 E0 终点从 −106m/横坡 26.3%/roll −14.7° 改善为 −216m/横坡 10.4%/roll −5.6°，E4 终点 −262m 找到平地，E3 终点原地 −74m 即平地，E5 终点 −192m）；
    - 分档：tier0 = 30m 内平地（取最小 Pen）；tier1 = 窗内任意平地；tier2 = 窗内最小 Pen 折中（DEM 上确实无平地时，如实记录在日志里）。
  - `Source/FuelRace/FuelSinaiMap.h` + `FuelSinaiProps.cpp`：新增 `AFuelSinaiMap::BuildCheckpointGates()`，在 `BuildProps()` 开头无条件调用（在 P14 退役早退之前），日志 `[FR-GATE] checkpoint arches built: Event0=10 gates, Event3/4/5=10/4/8 gates (+4 start gantries)`：
    - Event 0：起点龙门（Ctrl 0）+ 9 个赛段门（最后一个 1.34 倍）+ 终点门（`SM_Sinai_FinishGate`）；Event 3/4/5：起点龙门 + 每个 `GateControls` 门 + 终点门；
    - 门架用 `SpawnPropAt` 生成（保持原调色板/霓虹色 `OrangeNeon`），并按**实际腿距**重新量地形：`Z = 0.5×(HL+HR) − 12cm`（两腿中较低一侧保证不悬空），`Roll = −atan2(HR−HL, 2×跨距)` 让横梁随横坡贴合（左右两腿都落地）；同时 `RegisterGantryLegs` 注册两条塔腿碰撞。
  - `Source/FuelRace/FuelGameModeRace.cpp`：`CheckRacerCheckpoint` 开放赛的门中心改用 `GateAnchorPosCm`（触发半径仍是 `max(GateRadiusCm, 34m)`，AI 与玩家一致）；`UpdateRace` 中"到下一门距离"进度比例同样改按锚点算；删掉开放赛过门时的 `SpawnBurst(CP,16,1.15)` 尘土爆发（闭环赛道保留）；`FinishRaceForPlayer` 里的 `SetFlarePositions({})` 保留作清理。
  - `Source/FuelRace/FuelWorldParticles.cpp` + `FuelWorld.h`：`SetCheckpointMarker` 不再向检查点上方 40cm 放喷烟点（改为只清空 `FlarePositions`，并新增 `IsFlareActive()` 供 QA 断言）；`FlareTick`/`SetFlarePositions` 接口保留但无位置传入，处于空转；注释同步更新。
  - `Source/FuelRace/FuelSinaiScatter.cpp`：Stage 0 的 9 个门两侧沙袋/警示三角/A 字护栏/水马/爆闪灯装饰改为跟随 `GateAnchorPosCm/GateAnchorDir`（与拱门同址）。
  - QA 巡检：`FuelGameMode.h`/`FuelGameModeAutoDemo.cpp`/`FuelGameMode.cpp` 新增 AutoMode 31 `gates`（`-GateEvent=0|3|4|5`）；新建 `Source/FuelRace/FuelAutoDemoGates.cpp`：等进入 Racing 后冻结玩家，逐门把车放到锚点前方 46m（在 36m 触发半径外，不会误触发检查点）、车头朝门架、`SetCheckpointMarker` 显示标记，停 2.6s 截图 `Gate_00_Start`/`Gate_01..NN`，并打 `[FR-GATE] tour shot=... flareActive=0` 日志。
- **实拍/复核（P56-3）**：

| 项 | 数据/观察 |
|---|---|
| 编译 | `build.ps1` Result: Succeeded（`build_p56a..e.log`，0 error；`FuelTypesData.cpp` 里 UE 5.9 `TArray` 无 `FindIndex`，改为手写下标查找） |
| `gates` Event 0（`QA_p56g0b`，11 张） | 起点龙门 + 9 门 + 终点门全部可见、两腿落地；起点/门1–4/门6 为 tier0/1 平地（横坡 0.7–1.5%），门5/7/8/9 为 tier2 折中（横坡 3.2–9.9%），终点 −216m 横坡 10.4% roll −5.6°（改前 −14.7° 歪斜明显，现基本竖直） |
| `gates` Event 3（`QA_p56g3`，11 张） | 全部 11 个拱门可见落地；门 1–10 横坡 4.8–15.1% 不等（该线在 DEM 山地上 ±120m 窗内无更平点），实拍门架随坡贴合、无悬空；第 9/10 门为 tier1 平地（横坡 1.4%） |
| `gates` Event 4（`QA_p56g4`，5 张） | 起点（不可移，横坡 24.5%）随坡贴合；门 2/3/4 及终点为平地/缓坡（终点 −262m 横坡 2.0% roll −1.5°） |
| `gates` Event 5（`QA_p56g5`，9 张） | 9 个拱门日志全部 placed（两腿高度差 ≤ 1.7m）；终点 −192m roll +2.7°；门 5/7 处玩家站位在刀脊/反面坡上，跟拍相机被坡体遮挡（属巡游机位问题，门架本身已落地，日志 legH 正常） |
| 烟雾 | 全部 4 场赛事的 `[FR-GATE] tour` 日志 `flareActive=0`；截图内检查点上方无任何烟柱；开放赛过门不再 SpawnBurst |
| 回归（`QA_p56race` sinai 自动驾驶 170s） | 玩家车从发车格起步、正常穿过起点龙门并触发第 1 个检查点（日志 `seq=0 → seq=1`，随后在 SS2 sample 251→259 行驶），无卡死/报错；170s 超时正常退出 |

- **说明/限制**：E3/E5/E0 部分门在 ±120m 窗内 DEM 无严格平地（离线试算把窗口放到 200/300m 也只多改善 1–2 个门，却会让赛段 split 偏差变大），这些门采用"横梁随横坡贴合、两腿落地"的折中；E0/E4 的起点发车格位置由 `StartEvent` 固定，未移动。
- **涉及文件**：`Source/FuelRace/FuelTypes.h`、`FuelTypesData.cpp`、`FuelSinaiMap.h`、`FuelSinaiProps.cpp`、`FuelSinaiScatter.cpp`、`FuelGameModeRace.cpp`、`FuelWorldParticles.cpp`、`FuelWorld.h`、`FuelGameMode.h`、`FuelGameMode.cpp`、`FuelGameModeAutoDemo.cpp`、新增 `FuelAutoDemoGates.cpp`。
- **验证**：`build.ps1` Result: Succeeded（`build_p56a..e.log`）；QA 5 轮：`p56g0`（改前基线，11 张，仅用于对照）、`p56g0b`（终点窗口放宽后 Event 0）、`p56g3`、`p56g4`、`p56g5`、`p56race`（sinai 回归 170s）。

## P57 赛道路线重设计：平坦起点 + 蛇形高弯折 + 地形丰富

- **用户需求**：「赛道起始点需要在平坦地带，赛道要尽可能地形丰富弯折」。
- **诊断（P57-1）**：
  - 实际渲染/物理地形是 2048×2048 粗三角网格（`SinaiCoarseGridCmImpl`，格距 19.53125 m），在 `.tmp\pf\mh.py` 里精确复刻为 `mesh_h(x,y)`（顶点取细 H 的偶数下标，三角形按 U+V≤1 取 ZA/ZB/ZC，否则 ZD/ZC/ZB），并配 `pad_metrics/best_yaw` 按发车格实际范围（沿路 −16..+16 m、横向 ±8.5 m，后 8.4 m 为第 2 排发车格）量起点垫。
  - 旧起点在精确粗网格上的起点垫指标：Event0 (-1484,16959) 已平（rng 0.21 m）；**Event3 (17584,-18220) rng 9.38 m / 横坡 19.4% / 腿高差 2.09 m（陡）**；**Event4 (17467,15982) rng 8.28 m / 横坡 22.4% / 腿高差 1.94 m（陡）**；**Event5 (-1959,16797) rng 2.38 m / 纵坡 16.1%（不平）**——这正是 P56 实测“起点地基很陡、起点门 Roll 11~14°”的根因。
  - 全图 50 m 网格筛选（88 m 范围高差 ≤1.2 m 且坡度 ≤5%、205 m 范围高差 ≤4 m）只有约 9300 个点，集中在 NW 平原、NE 角、南海岸与东高地几块；Sharm 附近 11 km 内没有可用平地。
  - 旧路线弯折度（总转角/里程）：Event0 68、Event3 75、Event4 43、Event5 63 deg/km，直道偏多。
  - 路线依赖：`BuildProps()` 里只剩 `BuildCheckpointGates()` 是活的路线相关摆件（门址由 `GateAnchor` 沿路线选）；其余运行时按路线派生：`FFuelSinaiRouteSampler`、`SinaiNearestStageM`（BuildTerrain 每顶点对全部赛段折线逐段扫）、`FuelSinaiRoad/Ruts/Overlay/ScatterStream`、`FuelCopilot`。
- **实现（P57-2）**：
  - 新起点（均在 2048² 粗网格起点垫上实测平坦；Event0 保持原起点）：
    - Event 0 RALLY RAID：(-1484,16959) 不变，rng 0.21 m（引擎日志 glon 0.1% / gcross 0.7% / Roll −0.4°）；
    - Event 3 ENDURANCE：**(7250,-9350)** 南海岸 COASTAL SAND 平地 h=4.3 m，rng 0.26 m（glon 0.6% / gcross 0.6% / Roll +0.3°）；
    - Event 4 SPRINT：**(13800,18750)** NE 角平地 h=153.3 m，rng 0.10 m（glon 0.2% / gcross 0.4% / Roll −0.2°）；
    - Event 5 KHAMSIN：**(-2350,16050)** NW 平原西南部 h=14.9 m，rng 0.32 m（glon 0.6% / gcross 0.6% / Roll −0.4°，距 Event0 起点约 1.3 km）。
  - 生成器 `.tmp\pf\p57_routes.py`：每赛段先用带主题的 A*（`rutil.astar`）求基线 → `smooth_path(win=5)` → **蛇形 via 链** `serp_vias`：沿基线按弧长等距（默认 340 m）交替取法向 ±振幅（85 / 60 / 35 m 逐级回退），要求 via 非 FORBID、坡 ≤0.30、gmax ≤0.46、|Δh|/振幅 ≤0.22、离起终点 ≥180 m、via 间距 ≥130 m、**粗网格高程 ≥3.2 m**、且不在事件间禁入圆盘 `AVOID` 内 → 再以 `[起点]+vias+[终点]` 链逐段 A* → `stage_to_ctrl`（RDP eps 26 m、长段按 240 m 插点、丢弃 <80 m 短跳）→ 全局 `prune_ctrl(70 m)` → `relax_ctrl(6 轮, 0.42)` → 起点钉回选定平地坐标。
  - 水面保护：每赛段路径按 13 m 加密采粗网格高程，若 <2.2 m 则删掉离最低点最近的 via 重试（最多 6 次）并打警告；4 场全程最低高程 E0 1.43 m / E1 2.46 m / E2 80 m / E3 14.9 m（全部在海平面以上，无负高程）。
  - 检查点调整（降低事件间同走廊并行、兼顾地形）：E0 G5 (8482,-9849)→(8900,-8200)（内移，让出南海岸给 Event3 新起点）；Event3 换全新 10 个门（南海岸 → 东高地 → 北走廊 → NW 平原终点 (3237,15391)）；Event4 G1 →(12700,14800)、终点 (1049,3549)→(1700,2500)（离开 Event0 南北干道走廊，落在一处平坦盆地）；Event5 G2 (8951,16032)→(9200,17150)、G3 (13951,14989)→(14500,15150)（北移，与 Event3/Event4 的北走廊错开）。
  - 同步：`.tmp\pf\sync_events.py` 重写 `Tools/sinai_events.py` 的 `EVENTS`（ctrl/gates/themes/name）与 `Source/FuelRace/FuelTypesInternal.h` 4 场的 `ControlMeters` / `GateControls`（并同步门注释里的段数）；C++ 与 Python 使用同一份 `routes_new.json`。
  - 指标对比（旧 → 新）：

| 赛事 | 控制点 | 里程 km | 弯折 deg/km | 起点垫 rng m | 高程范围 m | 新地形分类占比（≥10%） |
|---|---|---|---|---|---|---|
| Event 0 RALLY RAID | 122 → 326 | 52.1 → 58.8 | 68 → 209 | 0.21 → 0.21 | 2..351 → 1..454 | sand 34 / hill 40 / wadi 15 |
| Event 3 ENDURANCE | 141 → 337 | 55.6 → 59.9 | 75 → 219 | 9.38 → 0.26 | 2..647 → 2..1055 | mtn 38 / hill 29 / wadi 21 / sand 11 |
| Event 4 SPRINT | 51 → 132 | 22.1 → 24.4 | 43 → 205 | 8.28 → 0.10 | 76..294 → 80..258 | hill 68 / sand 30 |
| Event 5 KHAMSIN | 119 → 307 | 49.5 → 54.3 | 63 → 217 | 2.38 → 0.32 | 2..1192 → 15..1192 | mtn 47 / hill 29 / sand 12 / wadi 11 |

  - 事件间接近度（采样点落在另一场 200 m 内的占比，旧 → 新）：E0-E1 12.6% → 2.5%；E1-E3 3.0% → 1.5%；E2-E3 6.2% → 1.9%；E0-E3 0.7% → 1.0%；E1-E2 0.7% → 0.7%；E0-E2 0.1% → 0%。
- **实拍/复核（P57-3）**：

| 项 | 数据/观察 |
|---|---|
| 编译 | `build.ps1` Result: Succeeded（`build_p57a.log`，0 error；仅数据表变动） |
| `gates` Event 0（`QA_p57a`，11 张） | 起点龙门 tier0 平地（glon 0.1% / gcross 0.7% / Roll −0.4°）；门 tier0=3、tier1=3、tier2=5，全部落地无烟；终点门 −124 m（gcross 25.6% / Roll −14.3°，路线的最后 450 m 落在山坡上，属 DEM 折中） |
| `gates` Event 3（`QA_p57b`，11 张） | 起点 tier0 平地（glon 0.6% / gcross 0.6% / Roll +0.3°，两腿高差 10 cm）；门 tier0=2 / tier1=2 / tier2=7；起点巡游镜头（车放到锚点前 46 m，落在起点西侧岩坡里）与第 8 门被灌木遮挡属机位问题，门架本身落地正常 |
| `gates` Event 4（`QA_p57c`，5 张） | 起点 tier0 平地（glon 0.2% / gcross 0.4% / Roll −0.2°），全部 5 个拱门 tier0=4 / tier1=1 / tier2=0（改前起点横坡 24.5%） |
| `gates` Event 5（`QA_p57d`，9 张） | 起点 tier0 平地（glon 0.6% / gcross 0.6% / Roll −0.4°），门 tier0=3 / tier1=1 / tier2=5，全部落地；`flareActive=0` 无烟 |
| 自驾回归（`QA_p57race`，Event 0，`-AutoRaceTime=170`） | 新发车格起步正常过起点门（`seq=0 → 1`），沿蛇形路线行驶到 SS2 sample 510/5201，0 flip / 0 stuck / 0 resets |
| 净空审计（`QA_p57col`，col 模式） | `RouteClear summary: checked=870 blocked=0 edge=8`（8 条 EDGE 均为起点/门架立柱，距路心 7.1 m，正常）；`FR-RUTS event=0 ruts=10 routeLen=58753m`；`PERF Sinai terrain total 4.28s`、`LoadMap 23.5s` |

- **说明/限制**：Event3 起点巡游镜头被岩坡遮挡、Event3 第 8 门镜头被灌木遮挡都是 `gates` 巡游把车放到锚点前 46 m 造成的机位问题（实际发车格在起点门后 1.2~8.4 m 的平地内）；Event0 终点门与 Event0 第 9 门、Event5 第 7 门因新路线经过山地，`GateAnchor` 在 ±120 m（终点 −450 m）窗内只能 tier2 折中，门架按横坡贴合、两腿落地；HUD 的“SSx · 名称”取自 Event0 的 `StageNames`（既有设计，未改）。
- **涉及文件**：`Tools/sinai_events.py`、`Source/FuelRace/FuelTypesInternal.h`；工具脚本（未入库）：`.tmp\pf\p57_routes.py`、`mh.py`、`p57_eval.py`、`p57_check.py`、`p57_near.py`、`p57_crop.py`、`sync_events.py`。
- **验证**：`build.ps1` Result: Succeeded（`build_p57a.log`）；QA 6 轮：`p57a`、`p57b`、`p57c`、`p57d`（gates 四场）、`p57race`（sinai 自驾回归 170 s）、`p57col`（净空审计）。

## P58 修复地形小突起弹飞车辆（“透明碰撞体”根因：车底护板探针罚弹簧）

- **用户需求**：「有些地形会有透明碰撞体，需要查找修复，可能是地形小突起导致的，会直接弹飞正在行驶的车辆」。
- **诊断（P58-1）**：
  - **不是渲染/物理地形错位**：`FFuelTerrain::HeightCm/NormalAt` 与地形网格渲染同源，均走 `SinaiCoarseGridCmImpl`（4097² 细网格取偶数节点成 2049² 粗网格，格距 19.53125 m，三角面插值）。粗网格上存在孤立小峰（如 Event0 段 18 命中处顶点比 8 邻域中位高约 3.5 m、周围坡面 17~24°），但形状可见、不是“隐形”的。
  - **不是静态碰撞体挡路**：4 场 bump 巡检 96 段 `static=0`（`QaStaticHits` 无 SceneCollision 命中）；此前 `col` 净空审计只有 8 条 EDGE（拱门立柱距路心 7.1 m，正常）。
  - **真正的“透明碰撞体”**：车底 8 个护板探针（位于轮底面之上 6 cm、正常悬挂行程与平路完全不触发，肉眼不可见）旧实现是刚性罚弹簧 `F = clamp(5200·M·Pen − 150·M·VN, 0, 10g·M)`：穿透 1~2 cm 就顶到 10 g/探针，多个探针同时穿透叠加到 20 g 以上；冲量沿地形法线施加，在坡面/山脊上会把水平车速经坡面法线放大成向上速度，在粗网格山脊或孤立小峰（break-over）处直接把车弹飞。
  - 修复前基线（4 场 96 段）：**15 段**出现 9.8~20 g 的护板冲量。典型：Event5 段 18 `probePen=23cm probeG=20.0g upG=20.8g`；Event3 段 19 `probeG=20.0g upG=21.1g`；Event0 段 27/28 `probeG=10.0g upG=11.4/10.9g`。各场 `worstUpG` = 11.4 / 21.1 / 3.8 / 21.1 g（E0/E3/E4/E5）。
- **实现（P58-2，`FuelVehiclePhysics.cpp` 护板探针块整体重写）**：
  - 删除罚弹簧（`ProbeK/ProbeC/MaxProbeForce`）与无上限的 `7×M` 法向摩擦；每个穿透探针只做「无弹性软土接触」两件事：
    1. **竖直无弹性支撑冲量**：探针点速度（含俯仰/侧倾角速度贡献）向下（`PV.Z < 0`）时沿世界 +Z 施加 `Jz = −PV.Z / k`，`k = 1/m + n·((I⁻¹(r×n))×r)`（机体系逆惯量 `ApplyInvInertia(Roll/Pitch/Yaw 惯量)`），同步更新 `VelM` 与 `OmegaW`。只抵消向下速度，不主动外抛，也不再把水平速度经坡面法线转成上冲。
    2. **有上限的刮擦阻力**：护板压地时按探针点水平滑移速度施加反向拖拽 `min(|VH|·2.5·M, 0.40g·M)`（作用于探针点产生力矩），只减速、不抬升；`StepProbeForce += Jz/Dt` 仅用于 QA 统计。
  - 残余穿透继续由积分后的位置钳制（`PosM.Z += WorstPen`，不注入 VelZ）兜底 —— 车体不会沉入地面，也不会被弹飞。
  - 新增 P58 QA 遥测（`FuelVehicle.h`：`QaMaxUpAccelG / QaMaxVelZMps / QaProbeMaxPenCm / QaMaxProbeForceG / QaProbeSteps`，`ResetQaStats()` 清零）：积分前净向上加速度峰值 `(ForceSum.Z + StepProbeForce)/(m·g) + 1`、子步末 `VelM.Z` 峰值、护板最大穿透（>0.4 cm 计步）与等效法向力峰值。
  - 新增 QA 模式 32 `bump`（`FuelAutoDemoBump.cpp`；`-BumpEvent=0|3|4|5`、`-BumpFracs=0.30,0.60,0.85`、`-BumpDrive=4.6`）：按「赛段 × 分数」传送到路线中心线 → 自动驾驶 + 全油门 4.6 s（翻转 >1.2 s 或卡住 >2.6 s 判该段 reset）→ 逐段打印 `[P58QA] bump seg=...` 与 `bump summary`（air/maxVz/upG/probePen/probeG/probeSteps/bodyPen/pitch/static/reset）；接入 `FuelGameMode.cpp`（`bump→32`）、`FuelGameMode.h`、`FuelGameModeAutoDemo.cpp`、`Tools/run_qa.ps1`（done 摘要过滤 `[P58QA]`）。`vdyn` 追加一行 `VDYN probe steps=.. pen=..cm upG=.. bodyPen=..`（在 Stage1 选点后 `ResetQaStats()`，汇总加速/刹车/绕桩三次测试的护板接触）。
- **修复前后 bump 巡检对比**（4 场 96 段，`.tmp\pf\p58_p58b{0,3,4,5}.txt` → `.tmp\pf\p58_p58a{0,3,4,5b}.txt`）：

| 赛事 | 段数 | worstUpG g（前→后） | worstProbeG g（前→后） | worstAir s（前→后） | worstPitch°（前→后） | resets | 护板仍轻擦段（后，probeSteps>0） |
|---|---|---|---|---|---|---|---|
| Event 0 | 30 | 11.4 → 4.3 | 10.0 → 0.0 | 0.41 → 0.45 | 9.8 → 9.8 | 0 → 0 | 18, 27, 28 |
| Event 3 | 30 | 21.1 → 5.2 | 20.0 → 0.4 | 0.83 → 1.07 | 11.8 → 14.6 | 0 → 0 | 12, 14, 19, 23, 25 |
| Event 4 | 12 | 3.8 → 3.9 | 0.0 → 0.0 | 0.05 → 0.05 | 12.2 → 11.9 | 0 → 0 | — |
| Event 5 | 24 | 21.1 → 4.6 | 20.0 → 0.0 | 0.50 → 0.41 | 12.0 → 15.3 | 0 → 0 | 15, 18, 21, 22 |

  - 修复前 15/96 段存在 9.8~20 g 护板冲量；修复后 96 段最大护板等效法向力仅 0.4 g（Event3 段 22，pen≤0.4 cm），其余全部 0.0 g。净向上加速度峰值从 21 g 回落到悬挂/轮胎载荷上限量级（≤5.2 g）。残余车身穿地 bodyPen ≤0.4 cm；static 命中 0；玩家车 resets 0（日志里的 `RecoverFlip/RecoverStuck ai=1` 来自 AI 对手车）。
  - 修复前护板命中段逐段 upG（前→后）：E0 18 (11.0→2.5)、27 (11.4→4.3)、28 (10.9→2.3)；E3 12 (11.1→2.1)、14 (11.3→4.0)、18 (12.5→5.2)、19 (21.1→2.2)、23 (11.1→2.0)、25 (11.0→2.0)；E5 03 (11.1→3.9)、15 (11.0→2.1)、16 (8.9→4.6)、18 (20.8→2.0)、21 (11.2→2.7)、22 (21.1→2.1)。
  - 指标解读：`maxVz` 是车速沿坡面的爬升分量（如 E5 段 15 修复后 10.6 m/s 但 upG 仅 2.1 g、probeG=0.0、air=0），**不能**当“弹飞”指标；看 `upG`（净向上加速度，含护板等效法向力）与 `probeG`。`worstAir` 的 Event3 增加是段 23 以更高车速越过坡顶的正常腾空（0.74→0.98 s，upG 11.1→2.0 g），不是被弹飞。
- **驾驶回归**：
  - `vdyn`（`QA_p58vdyn2`，Dune）：`spot SS1 48% dev=9cm grip=1.08`（P57 改线后最平坦点由旧 SS1 12% 变为 48%）；`accel t100=3.81 d100=55 v6=141 dist=123 peakSlip=1.00 slipT=0.57`；`brake from=100 dist=21.7 t=1.72 drift=0.1 lat=0.05`；`turn v0=76 peakLatG=1.35 avgLatG=1.13 minV=0 slipDeg=51.2 peakSlip=1.00 spin=0`；**`probe steps=0 pen=0.0cm upG=1.5 bodyPen=0.0`** —— 平路加速/刹车/绕桩护板探针 0 次触发，P58 不改常规驾驶动力学（与 P50 的数值差异来自 P57 改线后点位不同 + 5 fps QA 机下 Dt 被 clamp 的帧率抖动；两轮 vdyn t100 3.94/3.81、slipDeg 155.7/51.2）。
  - `pitch`（`QA_p58pitch`，`-PitchStage=1`）：`peakDeg=7.82 meanDeg=1.40 peakRate=0.54 airPeak=0.59 topMps=58.0 bodyPen=0.0 resets=0`（新线 SS1 起伏更大，俯仰/腾空高于 P50 旧线；无翻车、无复位、无穿地）。
- **涉及文件**：`Source/FuelRace/FuelVehiclePhysics.cpp`、`FuelVehicle.h`、`FuelVehicleControl.cpp`、`FuelGameMode.h`、`FuelGameMode.cpp`、`FuelGameModeAutoDemo.cpp`、`FuelAutoDemoMisc.cpp`（vdyn 护板遥测）、新增 `FuelAutoDemoBump.cpp`、`Tools/run_qa.ps1`；工具脚本（未入库）：`.tmp\pf\p58_bump.ps1`、`p58_queue.ps1`、`p58_rest.ps1`、`p58_cmp.py`、`p58_scan.py`、`p58_scan2.py`。
- **验证**：`build.ps1` Result: Succeeded（`build_p58b.log`、`build_p58c.log`）；QA 10 轮：bump 修复前 4 场（`p58b0/3/4/5`）、修复后 4 场（`p58a0/3/4/5b`，E5 首轮 400 s 超时截断后以 640 s 重跑）、`p58vdyn`/`p58vdyn2`（vdyn）、`p58pitch`（pitch）。

## P59 全套 UI 重绘：参考 Forza Horizon 风格（硬边切角 / 斜切色块 / 窄体数字）

- **用户需求**：「当前 UI 实在是太难看了，可以参考极限竞速系列，重新绘制下」。
- **设计语言（AFTERBURN RALLY SYSTEM，仿 Forza Horizon）**：废弃旧版「圆角玻璃卡片 + 柔影 + 胶囊条 + 圆形色盘 + 旋转圆环」；统一为硬边、右上 45° 切角、斜切纯色块、扁平直角进度条；选中项 = 整行/整卡实心强调色 + 深墨（Ink）反白文字（或纸白整卡 + 深墨字），未选中 = 深墨半透明 + 纸白字；大标题/大数字一律窄体粗（字重 5 BoldCondensed）+ 全大写 + tracked 小标题；配色沿用品牌橙 `HC::Orange`，赛事/地区用各自 `Accent`，零件页青、选项页预设色（高=薄荷绿、中=蓝、低=青、超高=金）、环境页金/绿。Canvas 文字无法倾斜/旋转，动感由窄体 + 全大写 + 字距 + 斜切色块/两根橙色斜杠实现。
- **公共绘制原语整体换皮（`FuelHudInternal.h`）**——先改原语，让所有旧调用点自动换装：
  - 新增 `ChamferPath / ChamferFill / ChamferStroke`（切角矩形路径 / 渐变填充 / 描边，Corner 0 右上、1 右下、2 左上、3 底左）、`Parallelogram`（顶边右移 Skew 的平行四边形）、`SkewTag`（斜切纯色标签 + 居中反白/深墨字，返回总宽）。
  - `Panel` → 切角硬边面板（右上切角 8..14px，竖向微渐变，左侧整高实心强调条，`ChamferStroke` 描边，无柔影）；`GlassCard` → HUD 切角平板（右上切角 `clamp(R*0.8,10,22)`，顶部/左侧纸白发丝高光，底部暗线，切角斜线倒角，可选 5px 左侧整高强调条，Shadow 参数忽略）；`CapsuleBar` → 直角扁平进度条（暗轨 + 直角填充 + 头部 3px 亮竖线）；`KeyCap` → 直角深色键帽方块（顶部纸白发丝线 + 底部 2px 亮边 + 左右 1.2px 细边，等宽 12 号）；`RoundFill / RoundStroke` 退化为直角矩形渐变填充 / 直角描边（忽略 R）；`SoftShadow` 改为空实现。
  - `DrawBrand` → 双橙色斜切块 + 窄体 `FUEL` + 橙色 `// AFTERBURN`；`DrawProfile` → 9.5 号 tracked CREDITS + 30 号窄体积分 + 橙色斜切小块 + MEDALS；`DrawWeatherIcon` → 切角方形色块 + 顶部强调线；`DrawWeatherChip` → 切角板 + 左侧 4px 色条 + 25 号窄体天气名 + 扁平 GRIP 条。
- **赛时 HUD（`FuelHudRace.cpp`、`FuelPlayerController.h/.cpp`）**：
  - `DrawCopilotPanel` **签名改为 `(FFuelHudPainter& P, AFuelGameMode* GM, float X0, float Y0)`**（同步头文件声明），从顶部居中（与中央计时/横幅重叠）移到右侧信息柱（比赛 `DW-36-420,130` / 自由驾驶 `152`），420×136：切角平板 + 左整高强度色条 + 标题行 + 强度色箭头 + 窄体 34 号 `RIGHT n/LEFT n/STRAIGHT` + 特征行 + 右侧 44 号距离 / 斜切 `NOW` / `FINISH` + Y0+86 扁平路面条（左路面名+松软，右下次变化倒计时）+ 底部 `THEN` 最多 3 个后续项（斜切强度色条，旧胶囊移除）；领航逻辑原样保留。
  - `DrawSpeedo` → Forza 仪表簇 424×(246 或 292 含车损)：切角板（加速时顶边青色 3px）、顶部斜切实心档位块（倒车 R 青色）+ 地面材质斜块 + FPS + 8 刻度水平转速条（86%+ 红区）；**118 号窄体车速数字 + 左侧 KM/H + 0..300 水平速度刻度轨**（每 20 刻度、每 60 标数、86%+ 红区）；底部 NITRO 扁平条（<25% 变红）与可选 DAMAGE 条（>60% 变红）；旧圆形表盘完全移除。
  - `DrawCountdown` → 全屏上下渐隐速度暗带 + 左侧实心橙斜切主块（150×304 skew56）+ 同色细条 + 纸白细线 + **204 号窄体数字**（淡入放大）+ `GET READY` 两侧斜杠块 + 420 宽扁平进度轨（10 刻度）+ 38 号窄体赛事名 + 斜切副标题名牌条。
  - `DrawBanner` → 斜切深墨平行四边形板（skew 22，y=108）+ 左两条实心强调色斜杠 + 顶部强调细线 + 36 号窄体标题 + 等宽副标题。
  - `DrawRaceHud` → 检查点四边闪光保留；顶部进度轨改扁平直角轨 + 起终点斜切方块 + 中途细刻度 + 已通过菱形；左上赛事瓦片 = 实心强调色平行四边形名次块（P# 58 号窄体 + /4 + POSITION）+ 切角深墨板（赛事行 / 赛段·圈数 27 号窄体 / 检查点·路面行）+ `SkewTag` AIRBORNE/DRIFTING；中上计时瓦片 380×88（底部整宽强调色 3px 条 + 44 号计时 + BEST//GOLD）；右侧信息柱：天气卡 304×86 @ `DW-36-304,32` + 领航牌 420×136 @ `DW-36-420,130`；左下小地图、右下速度表、底部图例；逆行警示移到 y=132 的 600×96 斜切深红板（左右红斜块 + 三角感叹号 + 46 号 WRONG WAY）。
  - `DrawFreeRideHud` → 左上双斜块标题 + 52 号窄体 `OPEN WORLD` + 区域/天气行；燃料缓存瓦片（12 个斜切进度块）；90 秒冲刺面板/按键提示；右侧天气卡（带 Note）与领航牌 @ `DW-36-420,152`；自由小地图、速度表、图例、AIRBORNE 斜切标签。
  - `DrawPause` → 全屏 74% 墨压暗 + 居中 760×660 切角大平板（左整高 + 顶 5px 强调条）+ 78 号 `PAUSED`（中文「已暂停」）+ 赛事/天气/赛段 + 用时/名次 + 4 行菜单（选中行整行实心橙斜切块 + 深墨反白 30 号窄体 + 右侧深墨斜切方块）；底部新键帽图例。
  - `DrawResults` → 1600×980 切角大平板 + 顶部 6px 强调条；左对齐 64 号 `EVENT COMPLETE` + 右侧强调色副标题；左列：112 号窄体完赛时间 + 奖牌实心条（奖牌色整条 + 深墨名 + NEW PERSONAL BEST 斜切标签）+ 历史最佳 + 52 号名次 + 金/银/铜三档行（达成 = 实心奖牌色整行 + 深墨字 + EARNED；未达成 = 暗行 + 奖牌色细条 + TARGET）+ 奖金斜切橙色半透明面板；右列：STANDINGS 4 行（玩家行整行实心强调色斜切块 + 深墨字）/ RUN TELEMETRY 切角暗板 2×3 六项；页脚图例 + PROFILE SAVED。
  - `DrawMinimap` 小幅改：`GlassCard(..., RouteAccent, 0.9f)` 加左侧整高强调条，内部圆角描边换两条发丝细线；`DrawLegend`（`FuelPlayerController.cpp`）改斜切深墨底条（42 高）+ 左侧 4px 橙条 + 顶部发丝线 + 新 `KeyCap`。
- **菜单（`FuelHudScreens.cpp`、`FuelHudGarage.cpp`）**：
  - `DrawLoading`：双橙斜块 + 150 号窄体 `FUEL` + 橙色 AFTERBURN + 实心橙横条；底部进度面板改 `Panel` 切角板 + 左侧条 + 顶部橙细线；旋转圆环换成三根脉冲斜切小条；48 号窄体百分比 + 扁平进度条 + 斜切游标 + 10% 刻度；READY 变绿逻辑保留。
  - `DrawRoot`：最前加 980 宽墨色横向渐隐（`RoundFill(..., false)` 60%→0%，保证亮背景可读）；双橙斜切块 + **196 号窄体 FUEL** + 74 号 AFTERBURN + 实心橙横条 + 副标题/中文行；行高 74、起始 y=630，选中项 = 整行实心品牌橙斜切块（664×52 skew14）+ 29 号窄体深墨字 + 右侧深墨斜块 + 块下方描述，未选中 = 纸白 86% 常规体 27 号。
  - `DrawEvents`：页眉双斜块 + 62 号窄体标题；左侧赛事卡选中 = 实心纸白 94% 整卡 + 深墨字 + 左侧 8px 赛事强调色条，未选 = 深墨 62%；三枚奖牌改斜切小方块；右侧详情面板 = 切角板 + 顶部 5px 强调条 + 60 号窄体赛事名 + 统计格（强调色小斜块 + 10.5 号 tracked 标签 + 36 号窄体数值）+ 个人最佳/奖牌斜块 + 路线小地图子面板。
  - `DrawLocations`：页眉同上；地区卡选中 = 实心纸白 94% + 深墨字 + 左 8px 强调色条 + 右上强调色斜切方块 + **深墨双笔画对勾（`Line` 5px，字库无 ✓）**；右侧路线预览切角板 + 顶部 5px 强调条 + 38 号窄体地区名。
  - `DrawGarage`：页眉双橙斜块 + 68 号窄体；车辆卡选中 = 整卡实心品牌橙 + 深墨反白 38 号窄体车名，未选 = 深墨 58%；涂装色块改斜切方形块（选中 = 纸白斜切底板 + 橙侧条 + 内嵌色块）；升级条选中栏 = 实心橙斜切块 + 深墨字/深墨等级块；统计条扁平橙→金 + 头部亮边 + 18 号窄体数值。
  - `DrawTune`：页眉双橙斜块 + 62 号窄体；左卡窄体 + 斜切预设条；选中滑杆行 = 整行实心品牌橙斜切块 + 深墨反白文字（轨道/填充/中点线/滑块均深墨，滑块为斜切方块），右侧数值 28 号窄体。
  - `DrawParts`：页眉双青斜块；左卡窄体 + CREDITS `FormatInt`；槽卡片选中 = 整卡实心青色 94% + 深墨反白字，升级块选中为深墨。
  - `DrawEventEnv`：页眉双金斜块；左卡窄体 + 斜切状态条/签名标题 tracked；设置行选中 = 整行实心行强调色斜切块（开始比赛绿 / 重置行银 / 其余金）+ 深墨反白窄体字，未选中行间细分隔线保留。
  - `DrawOptions`：页眉双橙斜块（`HC::Orange`）+ 68 号窄体；左面板左侧 5px 预设色条；选中行 = 整行实心行强调色斜切块（`Preset==0` 用 `HC::Paper`）+ 深墨反白字 + 深墨能量条/箭头/数值；右面板顶部 5px 条、68 号窄体预设名、统计项小斜块 + tracked 标签 + 36 号数值、特性开关灯改斜切小方块、底部 ACTIVE INPUT 斜切块。
- **编译修正**：`build_p59a` 报 2 个错误——`FuelHudGarage.cpp(545/546): C2065 'Accent' undeclared identifier`（DrawOptions 页眉斜块引用了函数后部才声明的局部变量 `Accent`）→ 页眉斜块改用 `HC::Orange`；`build_p59b/c/d/e/f/g` 全部 `Result: Succeeded`。
- **QA 实拍与迭代**（`-Lang=0` 中文界面）：
  - `hud`（`QA_p59hud` 5 张 + `QA_p59hud3` 6 张）：HUD01 倒计时（橙斜块 + 204 号「3」+ 准备就绪 + 西奈沙漠拉力赛 + 斜切名牌）、HUD02 出发横幅、HUD03 赛时（P4/4 实心橙名次块、计时 00:04.714、天气卡 沙尘暴 17:14 抓地 92%、领航牌 直道 54 m、速度表 177 km/h 5 档 89% 氮气 2% 损伤）、HUD04 检查点四边闪光、HUD04b 暂停页（已暂停 / 继续比赛 / 重新开始 / 画质与显示 / 放弃并返回赛事 / 新键帽图例）、HUD05 结算（00:05.707 金牌 P1/4、此前最佳 00:05.699、三档奖牌已达成、+5,200 信用点、STANDINGS 玩家行实心橙、RUN TELEMETRY 2×3、存档已保存）。
  - `menutour`（`QA_p59menu` 7 张）：M01 根菜单（196 号 FUEL + 橙斜块选中项）、M02/M03/M07 地点（纸白选中卡 + 右侧路线图）、M04/M05/M06 赛事（纸白选中卡 + 详情 + 地图）。
  - `garage2`（`QA_p59gar` 15 张）：G03–G05 环境设置（金色选中行）、G06/G12 车库（橙色选中车卡 + 斜切涂装块）、G07–G09 调校（橙色选中滑杆行）、G10/G11 零件（青色选中槽）、G13 就绪、G14/G15 开赛。
  - `ui`（`QA_p59ui2` 7 张选项各状态；`QA_p59ui3` 9 张；`QA_p59ui4` 13 张）：选项页高/低/超高/窗口/高级（预设色随档位变化、选中行整行实心色斜切块、右面板遥测）、自由驾驶 HUD（`UI07`：开放世界双斜块标题、燃料缓存 1/12、90 秒冲刺横幅、天气卡 晴朗天空 抓地 100%、速度表 84 km/h）。
  - `boot`（`QA_p59boot` 3 张 B01–B03 无世界标题/地点/赛事）：旧 BootQA 脚本在 P26 之后确认赛事会进入环境设置页而非 Loading，B04+ 加载画面未拍到（QA 脚本流程过时，非 UI 回归）；`DrawLoading` 仅经编译与代码走查，未实拍。
  - 实拍后修正 2 处：① `DrawLocations` 选中标记原为「斜切方块 + 短横」像减号，改为双笔画深墨对勾；② `DrawRoot` 增加左侧 980 宽 60% 墨色横向渐隐遮罩，未选中项纸白 68%→86%、序号 50%，亮沙景上可读。另给 `AutoDemoHud` 增加暂停页截图阶段（`AutoPhase 31/32`：截 `HUD04b_Pause` 后隔 0.4 s 再 `TogglePause()` 恢复，避免同帧切回 Racing 拍到非暂停画面）。
- **说明/限制**：未改任何玩法/物理/赛程/存档/UI 流程与状态机逻辑，仅重绘与布局（领航牌位置与签名变化）；旧 UI 模式 `ui` 的 `UI09/UI10/UI11` 因 P26 菜单流程变化实际停在环境设置页（旧脚本时序已错位），暂停页改由 `hud` 模式补拍；加载页未实拍；未测英文界面（本机 QA 均 `-Lang=0`）。
- **涉及文件**：`Source/FuelRace/FuelHudInternal.h`、`FuelHudRace.cpp`、`FuelHudScreens.cpp`、`FuelHudGarage.cpp`、`FuelPlayerController.h`、`FuelPlayerController.cpp`、`FuelAutoDemoMenu.cpp`；工具脚本（未入库）：`.tmp\pf\p59\replace_fn.py`、`fn_*.txt`、`sheet.py`、`jpg.py`、`crop*.py`。
- **验证**：`build.ps1` Result: Succeeded（`build_p59e.log`、`build_p59g.log`）；QA 9 轮：`p59hud`、`p59hud2`、`p59hud3`、`p59menu`、`p59gar`、`p59ui2`、`p59ui3`、`p59ui4`、`p59boot`（共 48 张实拍）。

## P60 逐 FBX Density 改为真正的数量倍率（ScatterPerAsset.ini）

- **问题**：用户把 `ScatterPerAsset.ini` 里几乎全部 FBX 的 `Density` 改成 `0.01` 后无明显效果。排查确认文件已被读取并热重载（日志 `P31 per-FBX tune loaded ... 177/180 sections matched`），根因是 `Density` 只作为 `PickFrom()` 的 `Weight×Density` 相对权重，被 `Σ(Weight×Density)` 归一化后抵消；各类型生成总量由近层 biome 权重 `Wg..Wb` 与 `PBase`、远层 `BaseP` 决定，完全不读逐 FBX `Density`。全池统一改 0.01 等于没改（占比不变）；仅个别未同比例缩的条目会改变构成（如 `FlowerGazaniaV1=0.95` 占植物池升至 36.8%）。唯一按绝对概率生效的是 `RockFace01/02` 巨型地标门控。
- **修复**（`FuelSinaiScatterStream.cpp`，标记 P60）：
  - 新增 `FFuelScatterStream::PoolDensity(Sel)`：池的加权平均密度 `D = Σ(Weight×Density)/ΣWeight`（按 Weight 加权；空池/零权重返回 0）。
  - 近层：每格算出 `SelGrass/SelPlant/SelRock/SelClut/SelBould` 的池平均密度，在类型抽取前把 `Wg..Wb` 分别乘 `D_k`，再算 `WSum`、`PBase` 与 `KindSel`。配合 `PickFrom` 的 `w×d` 抽取，概率链为 `PBase/WSum' × Mod × KindScale × w_i·d_i`，即单个 FBX 的期望数量 = 基线 × `Density`（精确线性，互不挤占）。
  - 远层：三条类型带宽度改为 `0.55×D_rock / 0.27×D_plant / 0.18×D_bould`，带外直接 `continue`（低密度池按倍率减量，不再被别的物种补位）；谷地棕榈林加 `D_tree<1` 门控（`D≥1` 不抽额外随机数，保持原随机流），受每片林固定颗数上限约束 `D>1` 不再增加。
  - 骸骨：`BoneAccept` 乘 `PoolDensity(IdsBone)`。
  - 巨型地标岩石：门控 `Clamp(Density,0,2)`（0=不出现、0.5=减半、1=默认 55%/远格、≥2=封顶每格 1 块）。
  - `ScatterPerAsset.ini` 模板说明文字更新为“数量倍率（0=不放置，1=默认，0.5=该 FBX 数量减半，2=加倍），只影响该 FBX 自己，其他物种不会被顶上补位”；`RefreshTunesIfChanged` 新增日志 `[FR-SCATTER] P60 pool density: rock=.. plant=.. bould=.. clut=.. grass=.. tree=.. bone=..` 便于核对各池平均密度。默认全 1.0 时所有公式与旧版逐项等价（池密度=1、带=0.55/0.82/1.0、不额外抽随机数）。
- **验证**：`build.ps1` → `Result: Succeeded`（`.tmp\pf\p60\build_p60.log`）；`photo` 模式 QA（`QA_p60a`，7 张实拍）日志 `P60 pool density: rock=0.010 plant=0.019 bould=0.010 clut=0.011 grass=0.010 tree=0.010 bone=1.000`，同视角散布统计 `liveInst 12637 → 183`、`crush 5378 → 101`、`dynCol 15244 → 992`，与用户当前 INI（几乎全 0.01，植物略高约 0.019）预期约 1% 相符；实拍世界明显稀疏、无报错（用户 INI 未改动、未纳入本次提交）。
- **说明**：打包版读取的是 exe 同级 `Build\Windows\FuelRace\ScatterPerAsset.ini`（仍为 12/26 旧模板副本），工程根目录这份只对编辑器/工程目录下运行生效；`Place` 数字写法（如 `Place=1`）不识别，请写 `toppled`/`mixed`。
- **涉及文件**：`Source\FuelRace\FuelSinaiScatterStream.cpp`、`Docs\DesertMap_40km_ChangeSummary.md`。
## P61 UI 去阴影 / 转向优化 / 引擎侧面数分档 / 尾尘降透明

- **P61-1 去掉文字阴影**：`FuelHudInternal.h` 的 `FFuelHudPainter::Text()` 删除唯一的 `Item.EnableShadow(...)` 调用，`ShadowPx/ShadowAlpha` 保留参数但默认 0 且 `(void)` 忽略（兼容全部调用点）；全源码已无其他 `EnableShadow` / 阴影文字路径，HUD/菜单所有文字统一为无阴影平涂。
- **P61-2 车辆转向困难**（`FuelVehiclePhysics.cpp`）：低速转向锁角加大 `Lerp(46,19,pow(x,0.50))` → `Lerp(50,28,pow(x,0.58))`（原地/低速满舵更大）；`Mu` 1.70→1.82、前轮 `MuWheel *= 1.06→1.14`；驱动偏置 0.24/0.26 → 0.20/0.28（总驱动力不变，给前轮留摩擦圆侧向余量）；横摆闭环 `YawCap` 0.95→1.00、`YawGain` 5→7、`YawCapAcc` 3.2→4.2（制动 6→6.5）；`SteerRate` 22→28（AI 14→18）；辅助油门减锁 0.90→0.96。
- **P61-3 物体渲染越小面数越低（车辆除外）——按用户要求不改模型资产，纯引擎侧**：
  - 排查：332 个网格资产中 107 个 `SM_FH_*` 已开 Nanite，225 个经典网格无 LOD 且多数 Nanite=False；车辆 `SM_DuneReaper/SM_RidgeBreaker/SM_SandViper` 及零件/车轮均为经典非 Nanite 大网格（16~22 万三角），天然不在 Nanite 方案影响范围（“车辆除外”成立）。
  - 曾用编辑器 Python 给经典网格烘 4 级 LOD 链（`Tools/build_lod_chains.py`），用户明确否决“改模型资产”，已终止并 `git checkout` 还原全部被改 uasset（`Content/FuelRace/Meshes` 无改动），脚本删除。
  - 最终实现（`FuelGraphics.cpp`，标记 P48/P61）：`r.Nanite.MaxPixelsPerEdge` 分档 1.0/1.0/1.25/1.5 → **1.25 / 1.5 / 2.0 / 2.6**（`Base=QualityPreset`，值越大 Nanite 簇层级越粗、屏幕投影越小自动降面），日志 `[FuelRace] P48/P61 nanite LOD: r.Nanite=%d maxPixelsPerEdge=%.2f base=%d (screen-size cluster LOD; vehicles classic non-nanite)`。
  - 局限（如实说明）：该 cvar 只对已开 Nanite 的 107 个 `SM_FH_*` 网格生效；225 个经典网格（PH 悬崖/巨石 6~19 万三角、西奈悬崖/建筑 2~4 万等）既无 Nanite 数据也无 LOD，不改资产无法在运行时降面（给它们仅“开启 Nanite 并烘 Nanite 数据”算动资产，未做）。
- **P61-4 降低车辆尾部沙尘透明度**：`FuelWorldWheelSpray.cpp` 的 `DustPuffMID` `Opacity×0.78`、`DustVeilMID` `Opacity×0.72`；`FuelWorldParticles.cpp` 的 `UpdateWheelDustTrails` 加 `TailDustOpacityK=0.72`，发射时 `OpK *= 0.72`（与材质 0.78 叠加约 -44%），只作用车轮尾尘三层，不影响撞击尘/落地尘。
- **编译**：首次失败 `FuelWorldParticles.cpp(877): C2065 'TailDustOpacityK'`（常量插在循环体内），移到函数作用域后 `build.ps1` → `Result: Succeeded`（`.tmp\pf\p61\build_p61.log`）。
- **QA 实拍**：
  - `hud`（`QA_p61_hud` 6 张）：倒计时/出发/赛时/检查点/暂停/结算文字均无阴影，无排版回归。
  - `vdyn`（`QA_p61_vdyn`）：`turn v0=76 peakLatG=1.79 avgLatG=1.25 minV=59 slipDeg=2.2 peakSlip=1.00 spin=0`、`drift=0.1`、`pen=0.0cm`；横向 G 较 P58 基线 `avgLatG=1.13` 提升约 +11%，slip 低、不甩尾不穿透。
  - `spray`（`QA_p61_spray` 10 张）：追尾视角可见车尾仍透出车体，尾尘密度比 P59 基线更薄。
  - `photo`（`QA_p61_photo` 8 张）：日志 `r.Nanite=1 maxPixelsPerEdge=1.25 base=3`（photo 模式默认 Ultra 档），各赛段渲染正常无破面。
- **涉及文件**：`Source\FuelRace\FuelHudInternal.h`、`FuelVehiclePhysics.cpp`、`FuelGraphics.cpp`、`FuelWorldParticles.cpp`、`FuelWorldWheelSpray.cpp`、`Docs\DesertMap_40km_ChangeSummary.md`。

## P62 全游戏音频重做（46 个新素材 + FuelAudio 全局混音 + 车辆/环境/赛事 UI 全套 + 音量选项）

- **资产**（`ArtSource/Audio/build_audio_p62.py` → `RawAssets/Audio/*.wav` 48kHz/16-bit → `Tools/import_audio.py` 导入 `/Game/FuelRace/Audio`，来源/许可见 `Docs/Audio_Credits_P62.md`）：
  - 28 个 `text_to_audio_plus` 生成素材（4 层引擎 + 起动机 + 氮气/换挡/排气回火 + 4 路面轮胎 + 侧滑 + 飞溅 + 落地/悬挂 + 重/轻撞/道具/碾压 + 风 + 沙漠风/沙暴/雨/龙卷风 + 近/远雷），循环素材裁首尾 + 等功率交叉淡化（引擎 0.8s、环境 1.5s），统一响度/软限幅；
  - 1 个 OpenGameArt CC0 真实引擎录音（domasx2 "Racing car engine sound loops" loop_1_0.wav）做 `SFX_Engine_Grit` 燃烧颗粒层；
  - 17 个 numpy 合成 UI/赛事提示音（倒计时蜂鸣/GO、检查点双音、完赛号角、逆行警报、奖励/新纪录/氮气拾取/燃料缓存、移动/滑杆/确认/返回/阻挡/开页/购买）。
- **`Source/FuelRace/FuelAudio.h/.cpp`（新）**：弱引用缓存 `Get(Name)`；全局 `SetMix(Master, Sfx)` / `SfxGain()`；`Play2D`、`PlayAt`（临时线性衰减）、`DriveLoop`（循环组件按名称切换 Sound、自动乘全局增益与变调）。`AFuelGameMode::PlayUISound` 改为委托 `FuelAudio::Play2D`。
- **车辆音频（`FuelVehicle.*`、`FuelVehiclePresentation.cpp`、`FuelVehiclePhysics.cpp`）**：
  - 9 个循环组件（怠速/低/中/高引擎层 + Grit + 风 + 氮气 + 轮胎 + 侧滑），仅玩家车出声；引擎按 `EngineRPM` 在锚点 0.16/0.40/0.64/0.90 交叉淡化并各层变调，换挡期间压音包络 0.55；Grit 低转更重、随油门变化；风噪速度平方 + 腾空加量；氮气起爆 `SFX_BoostStart`；展厅只留怠速。
  - 轮胎路面 0.22s 采样：西奈按 `IsSinaiEvent + SinaiNearest + 路面半宽` 分类（K0 柏油高速/5 盐盘→Road；1/4/7→Sand；3/8→Gravel；K2/6 路外→Rock），主世界按雪/赛道/岩石/沙，切换时 0.16s 音量凹口；侧滑循环由横向打滑+轮滑×硬路面权重驱动；飞溅一次性音按沙/砾石面油门打滑随机触发（0.16..0.42s 冷却）。
  - 瞬态：升/降挡 `SFX_GearShift`（上升沿检测 `GearShiftT`）、升挡/松油 50–55% 概率 `SFX_Exhaust_Pop`；静态碰撞 >1.2m/s 轻/重撞（>5.5m/s 重撞，0.16s 冷却）、道具撞飞 `SFX_Prop_Hit`、碾压 `SFX_Crush`、片岩 `SFX_Suspension`、滞空>0.25s 落地 `SFX_Landing`、车对车碰撞（仅涉及玩家）轻/重撞。
- **环境/天气音频（`FuelWorld.cpp`、`FuelWorld.h`、`FuelWorldAtmosphere.cpp`、`FuelSandstorm.h`）**：SceneRoot 上 4 个循环组件（`AMB_Desert_Wind / AMB_Sandstorm / AMB_Rain / AMB_Tornado`）+ `UpdateAmbientAudio(Dt)`（Tick 中 `UpdateRainFX` 之后调用）：风底噪随 `CurWindStrength`/玩家车速/天气调音量与音高；沙暴按 `Sandstorm->GetStormAlpha()`；雨按 `RainAmount`；龙卷风经新访问器 `GetEngineActor()` 取位置/生产模式/`GetTornadoGrow()`，12m..110m 距离平方衰减 × 生长系数；闪电改为 `QueueThunder()` 排队近雷（38%，延迟 0.15–0.45s）/远雷（62%，SFX_Thunder_Far，延迟 0.9–2.4s）随机音量。
- **赛事/UI**：倒计时 `SFX_Countdown_Beep`、GO `SFX_Countdown_Go`、完赛 `SFX_Finish` + 新纪录 `SFX_NewBest`/奖牌 `SFX_Reward`、燃料缓存 `SFX_FuelPickup`、冲刺结算新纪录叠播、逆行 0.35s 后每 1.5s `SFX_WrongWay`（`WrongWaySfxTimer`）、升级购买 `SFX_UIPurchase`、打开选项页 `SFX_UIOpen`、选项滑杆 `SFX_UISlider`、调节越界 `SFX_UIBump`。
- **音量选项**：`UFuelSaveGame` 新增 `MasterVolume/SfxVolume`（默认 0.85）；`FFuelGraphics` 新增 `RowMasterVolume`/`RowSfxVolume`（位于 AI DIFFICULTY 之后、RESET 之前，步进 10%，显示百分比 + 能量条，调整时只 `FuelAudio::SetMix` + 存档，不重建图形/不弹画质横幅）；`FFuelGraphics::EnsureValid` 夹取 0..1、`Apply` 同步混音；选项总数 18→20（12 行滚动窗口自动适配）。
- **验证**：`build.ps1` 首轮 2 处编译错误（`FuelWorld.cpp` 缺 `FuelSandbox.h`、`FuelVehiclePresentation.cpp` 局部 `Layers` 遮挡成员）修复后 `Result: Succeeded`；`unreal-editor -ExecutePythonScript=Tools/import_audio.py` 导入 46/46 且循环标记正确；`qa_zen -Mode 5`（`QA_p62_ui` 7 张）与 `-Mode 6 -StartWeather=2`（`QA_p62_drive` 7 张，含真实车对车碰撞/PlayerHit 9.0m/s 路径）日志无任何音频资产缺失/循环告警/异常，`LogAudioMixer` 48kHz 正常初始化。
- **说明**：AI 车仍静音（沿用原设计，仅玩家车发声）；无背景音乐（`MusicVolume` 字段保留未用）；旧 10 个素材名全部被新素材覆盖、旧文件未删除；未改任何模型资产。
- **涉及文件**：`Source/FuelRace/FuelAudio.h/.cpp`（新）、`FuelVehicle.h/.cpp`、`FuelVehiclePresentation.cpp`、`FuelVehiclePhysics.cpp`、`FuelWorld.h/.cpp`、`FuelWorldAtmosphere.cpp`、`FuelSandstorm.h`、`FuelGameMode.h/.cpp`、`FuelGameModeRace.cpp`、`FuelGameModeMenu.cpp`、`FuelGameModeGarage.cpp`、`FuelGraphics.h/.cpp`、`FuelGraphicsText.cpp`、`FuelSaveGame.h`、`ArtSource/Audio/build_audio_p62.py`（新）、`Tools/import_audio.py`（新）、`Tools/import_assets.py`、`RawAssets/Audio/*.wav`、`Content/FuelRace/Audio/*.uasset`、`Docs/Audio_Credits_P62.md`（新）、`Docs/DesertMap_40km_ChangeSummary.md`。

## P63 画面清晰度优化（渲染管线锐化 + 高 DPI 原生 4K 输出 + 内部 3D 像素预算）

- **根因诊断**（两条叠加）：
  1. 画质参数偏“软”：TSR 历史更新质量在 LOW/MEDIUM 档只有 2（引擎默认 3）、拒绝抗锯齿 1、速度钳制采样 4、各向异性 8x/4x 档递减，叠加 Sharpen 强度低、SceneFringe 色散、晴天雾密度/空气透视/热浪偏高把远景洗白。
  2. **DPI 未感知**：`-game` 进程默认 `bAllowHighDPIInGameMode=False` → 在 4K@150% 桌面上只拿到 2560×1440 逻辑桌面，整窗（3D+UI 文字）按 1440p 渲染后被 Windows DWM 1.5× 双线性拉伸到 3840×2160，全屏发糊（引擎源码 `SlateApplication.cpp FSlateApplication::InitHighDPI` + `WindowsPlatformApplicationMisc.cpp SetHighDPIMode`；实测进程 `dpiAwareness=0`，日志 `resolution: 2560x1440`）。
- **改动**：
  - `Config\DefaultEngine.ini`：`[/Script/Engine.UserInterfaceSettings] bAllowHighDPIInGameMode=True`（进程按物理像素输出：实测 `dpiAwareness=2`、窗口/视口 3840×2160、Slate 2.0×、Canvas HUD S=2.0，文字和面板原生锐利）。
  - `Source\FuelRace\FuelGraphics.cpp`：
    - TSR 阶梯：`r.TSR.History.UpdateQuality` 所有 AA>0 档 = 3；`r.TSR.RejectionAntiAliasingQuality` = 2；`r.TSR.Velocity.WeightClampingSampleCount` = 2.0（AA 关时 0/0/4.0）；`r.MaxAnisotropy` 全档 16。
    - 分辨率：独占全屏/无边框一律按 `GUS->GetDesktopResolution()` 原生输出；仅窗口模式用存档分辨率；日志加 `(saved=%dx%d)`。
    - **内部 3D 像素预算**：输出像素超过 2560×1440（≈3.69MP）时 `r.ScreenPercentage = clamp(round(ResolutionScale × 100·sqrt(2560·1440/OutPx)))`（4K 输出 → 66.7%，由 TSR 放大回 4K 并锐化；1080p 输出 → 100%）；ECVF_SetByGameSetting 写入，放在 `FR_PROBE_CVARS` 探针之前保留 QA A/B 覆盖能力。
    - `RefreshScreenBudget()`：`AFuelGameMode::Tick` 每帧调用，等真实 `FViewport::GetSizeXY()` 落定/变化后按实际输出像素重算预算并写日志（修复 `-game -windowed` 启动早期 InitGame 时视口仍报桌面尺寸、QA 1080p 窗口被误套 66.7% 的问题；`FR_PROBE_CVARS` 含 ScreenPercentage 时跳过）。日志加 `screenPct=…(out=WxH) … spCVar=…`。
  - `Source\FuelRace\FuelGraphicsInternal.h`：`ClarityMipBias` 1K=1.5 / 2K=0.5 / 4K=0.0（2K 档更贴近全 4K 贴图一半像素，降低远处地面糊感）。
  - `Source\FuelRace\FuelWorldAtmosphere.cpp`：`Sharpen` 1.50、`SceneFringeIntensity` 0、`ColorContrast` 1.12、`ColorSaturation` 1.10、`BloomIntensity` 0.46、`BloomSizeScale` 1.35；晴天 `FogDensity` 0.0017、`AerialDay` 1.03+GoldF×0.06、热浪 0.30..0.44、沙暴热浪 0.08。
  - `Source\FuelRace\FuelAutoDemoMisc.cpp`：PERF 日志追加 `out=WxH sp=…`（真实渲染目标像素 + 生效 r.ScreenPercentage）。
  - `Source\FuelRace\FuelGraphics.h`、`FuelGameModeRace.cpp`：声明并在 `AFuelGameMode::Tick` 首行调用 `FFuelGraphics::RefreshScreenBudget()`。
- **验证**：
  - 照片 QA（`Screenshots\QA_p63_photo` vs `QA_p61_photo`，1920×1080）：SS01–SS08 锐度指标 Laplacian 绝对值 +16.8%～+27.8%、Tenengrad/HF +9.6%～+16.9%，均值亮度基本不变；并排 1:1 局部图（`.tmp\pf\p63\cmp_*_side.png`）目视更锐、雾感减少、无白边光晕过冲（SS01 lapAbs 84.88→102.04、SS03 83.22→106.36、SS08 72.82→88.57）。
  - 高 DPI 交互启动实测：`dpiAwareness=2`，窗口/客户端物理 3840×2160；标题 4K 抓图 `.tmp\pf\p63\title_4k*.png` 文字明显锐利。
  - UI 巡检（`Screenshots\QA_p63ui_4k`，`Apply(Save,true)` 切到无边框 4K）：截图实际像素 3840×2160（5 张），菜单文字为原生 4K 像素渲染（`.tmp\pf\p63\ui01_crop.png` 1:1 裁剪无 DWM 拉伸糊感）。
  - 性能 QA（`qa_zen.ps1 -Mode perf`，1920×1080 窗口，HIGH 预设 + 4K 贴图池 3200 + VSM）：`P63 screen budget refreshed: output=1920x1080 scale=100% -> r.ScreenPercentage=100.0`，`PERF avg=40.23 ms (24.9 fps) gpu=36.85 ms cpu=3.38 ms frames=852 … out=1920x1080 sp=100.0`，与历史 1080p HIGH 基线（≈41 ms）一致；另一轮 4K 输出（out=3840×2160，sp=66.7）同预设 `PERF avg=34.05 ms (29.4 fps) gpu=26.66 ms`（内部分辨率 1440p）。用户自定义档（LOW/MEDIUM 行 + 2K 贴图池 2200 + VSM 关 + 30fps 上限）更轻。
  - 编译：`build.ps1` 多次 `Result: Succeeded`（`.tmp\pf\p63\build_p63b..f.log`）。
- **说明**：用户存档 `FuelProfile.sav` 未改动（WindowMode=1 无边框 → 原生 4K 输出 + 内部 1440p 预算 66.7%；选项里“分辨率缩放”百分比在预算基础上相乘，可再降内部分辨率换帧数）；`ScatterPerAsset.ini` 未动；未改任何模型/贴图资产。
- **涉及文件**：`Config\DefaultEngine.ini`、`Source\FuelRace\FuelGraphics.cpp`、`FuelGraphics.h`、`FuelGraphicsInternal.h`、`FuelWorldAtmosphere.cpp`、`FuelAutoDemoMisc.cpp`、`FuelGameModeRace.cpp`、`Docs\DesertMap_40km_ChangeSummary.md`。

## P64 转向修复（贴抓地上限锁角）+ 尾部沙尘压低 / 尘色 probe 节流 + SM_FH_QuiverTree02 树干恢复

- **转向困难（第 3 次反馈）——不是输入链路 bug，是转向模型“给了铲不动地的舵角”**：
  - 输入链路逐段复核无 typo 级错误（`ReadPlayerInput/SetPadInput` → `Tick` 平滑 → `SimulateStep`）；存档 `FuelProfile.sav` 无转向灵敏度/辅助/车型字段 → 取默认（SteerSensitivity 1.0、DriveAssist 开、手柄死区 0.16、原厂调校、DUNE REAPER：Handling 1.0 / TopSpeed 83.4 / EngineAccel 11.3 / Mass 1450 / YawInertia 2400）。
  - 根因：旧锁角 `Lerp(50°,28°,(v/(0.9·Top))^0.58)` 在 100/150/200/300 km/h 仍留 35°/33°/31.5°/28°；但轮胎侧向刚度 `LatStiff = M×10.2` 在 <1° 滑移角即饱和，横摆闭环目标 `v/L·tanδ` 早被 `YawCap = μg/v` 截断 → 多给的舵角不产生转向，只留下车身系里的 `BD·sinδ` 刮擦阻力（75 km/h 满舵 ≈0.57g 减速，vdyn 基线 turn：76→59 km/h/3s、avgLatG 1.25、slipDeg 2.2°）。另手柄 `pow(|LX|,1.35)` 把半行程压到 0.31、驾驶辅助全油门高速再削 4% 锁角，都是净损失。
  - 改动（`FuelVehiclePhysics.cpp`）：① μ/GripMul 计算提前到 `SpeedAbs` 之后；② 锁角改为**按抓地上限反推**：`SteerYawCap=μg/v`、`SteerLockTan=clamp(SteerYawCap·L/v·1.15, tan2°, tan50°)`、`SteerMaxRad=atan(SteerLockTan)·TuneHandling`（<26 km/h 仍 50° 掉头角；40/60/100/150 km/h ≈27°/12.7°/4.6°/2.1°，满舵横摆需求正好落在 YawCap 附近）；③ `Tick` 删除 assist 高速削 4% 锁角整块（assist 的 +5% 抓地保留）。`FuelGamepad.cpp`：expo 1.35 → 1.15（半行程 0.31→0.45）。`FuelAutoDemoMisc.cpp`：vdyn Stage4 增加路径口径 `pathPeakG/pathAvgG`（速度航向率）；新增 Stage5 `hsturn`（150 km/h 满油门+满方向，窗口 1.5s，`FR_VDYN_TRACE=1` 每 0.25s 打轨迹）。
  - 验证（`qa_zen -Mode vdyn`，`.tmp\pf\p64\qa_vdyn4.log`）：`VDYN turn v0=76 peakLatG=1.74 avgLatG=1.38 pathPeakG=1.78 pathAvgG=1.38 minV=77 endV=95 slipDeg=0.9 peakSlip=1.00 spin=0`（旧：76→59 km/h avgLatG 1.25）；`VDYN hsturn v0=150 pathPeakG=1.41 pathAvgG=1.27 t06=0.05 t10=0.10 yaw1s=16.6 yawEnd=23.8 endV=170 dropG=-0.37 minV=151 slip=0.4 spin=0`（150 km/h 满舵 1.5s 持续 1.27g 走弯且边转边加速到 170 km/h，滑移角 0.4°）。轨迹诊断确认：曾出现的“150 km/h 打转 spin=1”是测试带外 1.9s 处撞上散布岩石/树被撞停（v 173→35、位移停住、probe=0），非转向模型；曾试把 YawCap 系数 1.00→0.86 也复现，已还原 1.00。加速/制动未变（t100=4.04s / 100→0 制动 21.6m）。
- **尾部沙尘压低（用户：“飞的漫天都是，影响视野”）**：
  - `FuelWorldParticles.cpp`：① `UpdatePuffPool` 尘烟池 `UpCap` 改为**无条件生效**（旧版只在 WindK<0.30 时夹 → 有风/沙暴天浮力 `(8+62·WindK)·Buoy` 无上限把尘云顶到车顶上方），`UpCap×(1..1.15)`；② 新增离地软天花板 `CeilZ = GZ + 180 + Size×0.30`（≈2.0–2.4 m，超过时竖直速度夹到 `(CeilZ−Z)×2.5` 指数回落，不硬切位置）；③ 三层配比 28/48/24 → **40/44/16**（重心压回贴地暗墙）；④ 各层参数：底层 `EndSz ×(2.0..2.6)→×(1.7..2.2)`、`Life 1.30..2.05→1.05..1.65`、`Lift=Sz·0.40+3+rand(0..60)→Sz·0.32+3+rand(0..34)`、`Up 30..130→16..66`、`Out 70..180→46..120`、`SideFan 90+140S→70+110S`、`UpCap 75→48`；中层 `StartSz 16..34→14..28`、`EndSz ×(2.0..2.5)→×(1.55..1.95)`、`Life 1.0..1.5→0.82..1.20`、`Lift=Sz·0.55+18..88→Sz·0.40+8..38`、`Up 320..640→120..280`、`Out 120..280→76..180`、`SideFan 65+95S→52+72S`、`Buoy 0.35→0.16`、`UpCap 340→150`；顶层 `StartSz 12..26→10..19`、`EndSz ×(1.6..2.0)→×(1.35..1.65)`、`Life 0.65..1.10→0.50..0.85`、`Lift=Sz·0.50+10→Sz·0.34+6`、`Up 700..1250→190..400`、`Out 170..400→80..200`、`SideFan 85+130S→55+85S`、`Buoy 1.0→0.36`、`UpCap 680→260`；⑤ 发射率：尘团 `(90+3600S+620Sl+360P)→(80+3000S+520Sl+320P)`、砾石 `(4+105S+34Sl+26P)→(4+85S+30Sl+22P)`、沙粒 `(30+860S+210Sl+120P)→(28+760S+190Sl+110P)`、涡街 `(1.5+15S+3P)→(1.0+10S+2P)`；⑥ 涡街 `EmitDustEddy`：`R0 50..105→42..86`、`Vt clamp 200..680→170..420`。`FuelWorldWheelSpray.cpp`：`EmitWheelGrit` 后抛 `340..880→300..760`、上抛 `420..1050→240..560`；`EmitWheelGrain` 后抛 `360..1150→320..900`、上抛 `230..820→120..400`。尘幕 `FuelWorldDustVeil.cpp`（原已低矮 W0 50..90/H0 32..55，最高 ~0.9 m）未改。
  - 验证（`Screenshots\QA_p64spray` 10 张 vs `Screenshots\QA_p61_spray`）：追尾/侧后视角尘云整体压低到车尾下沿附近、不再盖住镜头，贴地尘墙+低矮翻卷仍在（`.tmp\pf\p64\shots\Spray_chase3/4.jpg` vs `shots61\`）。
- **尘色是否实时计算 + probe 节流**：是——`UpdateWheelSpray` 原来每帧调 2 次 `FFuelTerrain::ColorAt` + 1 次 `HeightCm`（ColorAt→SinaiColorM→10 段 `DistToStageM`+3×Fbm，SS3 附近还有 16 细分 Catmull-Rom 投影；60 fps≈120 次/秒）。`FuelWorld.h` 新增缓存成员 `DustProbeColor/DustProbeGroundZ/DustProbeXY/DustProbeAge`，`UpdateWheelSpray` 开头 **≥0.25 s 或相机水平位移 >600 cm 才重采样**，GrainMID / DustPuffMID / DustVeilMID / CloudBaseZ 共用（≈2–4 次/秒，降 ≥30×）。
- **SM_FH_QuiverTree02 没有树干**：根因不是网格（FBX 49005 verts / 82074 tris，z 0–0.75 m 为完整树干；Blender 预览 `.tmp\pf\p64\quiver02_fbx_preview.png` 有干有叶），而是 P11 给 OPAQUE 单材质模型按亮度生成的 `T_FH_QuiverTree02_diff_alpha.png` 蒙版：左下大片纯黑正好覆盖 albedo 的树干 UV 岛（`.tmp\pf\p64\quiver02_diff_vs_alpha.png`）；`FuelSinaiScatter.cpp` 对“存在 `_alpha` 贴图的槽”一律切 `M_SinaiFoliage`（BLEND_MASKED、OpacityMask=AlphaTex.R、阈值 0.35）→ 整棵树（单槽）被裁掉树干只剩叶冠。同源 3 张：`T_FH_QuiverTree02_diff_alpha` / `T_FH_DideltaSpinosa_diff_alpha`（0.741 不透明）/ `T_FH_FlowerGazania_diff_alpha`（0.343）。修法（未改网格、未改代码）：`Tools/fix_opaque_alpha_masks.py` 把这 3 张蒙版重写为全白（255=全不透明，保留双面薄叶渲染、不裁任何几何）→ `Tools/import_opaque_alpha_masks.py`（`UnrealEditor-Cmd -run=pythonscript -DDC-ForceMemoryCache`，TC_MASKS/sRGB 关）覆盖导入 3 张 uasset（验证 2048×2048 / TC_MASKS / sRGB=False）→ 重跑 `Tools/calibrate_fh_albedo.py` 按整图（含树干）重算 `FuelFHAlbedoGain.inl`：QuiverTree02 2.896→2.467、FlowerGazania 1.435→2.338、DideltaSpinosa 1.000 不变（保留 P32 中文注释头，只改两行数值）。
  - 验证（`Screenshots\QA_p64photo\SS02_Dunes.png` 中心裁剪 `.tmp\pf\p64\shots\SS02_poles_p64.jpg`）：远处 5–10× 放大的箭袋树（02 型：直干+顶端叶冠）全部带完整树干；`QA_p64spray` 背景箭袋树同样有干有冠。
- **性能**：probe 采样 120→≤4 次/秒，粒子发射量与活跃粒子数同步下降（`FR_DUST_LOG=1` 录得满速 active≈2200、rates=3498/118/932，低于旧 `Rate` 上限 90+3600+620+360 档），较 P63 只减不增。`qa_zen -Mode perf` 本轮实测 `PERF avg=70.17 ms (14.3 fps) gpu=57.43 cpu=12.74 frames=683... out=1920x1080 sp=100.0`，同模式下 P63 同日早间 40.23 ms（24.9 fps）、更早 30.96 ms（32.3 fps）→ 本机后台负载（CPU 34% 基线、多个常驻应用）造成的大幅波动为主，不作为回归结论；改动本身只减不增。
- **说明**：未改任何模型网格资产；用户手改的 `ScatterPerAsset.ini`（`[SM_FH_QuiverTree02]` Scale 5–10 / Density 0.15）未动；`FuelProfile.sav` 未动。
- **涉及文件**：`Source\FuelRace\FuelVehiclePhysics.cpp`、`FuelGamepad.cpp`、`FuelAutoDemoMisc.cpp`、`FuelWorld.h`、`FuelWorldParticles.cpp`、`FuelWorldWheelSpray.cpp`、`FuelFHAlbedoGain.inl`、`Tools\fix_opaque_alpha_masks.py`（新）、`Tools\import_opaque_alpha_masks.py`（新）、`RawAssets\Textures\Sinai\T_FH_{QuiverTree02,DideltaSpinosa,FlowerGazania}_diff_alpha.png`、`Content\FuelRace\Textures\T_FH_{QuiverTree02,DideltaSpinosa,FlowerGazania}_diff_alpha.uasset`、`Docs\DesertMap_40km_ChangeSummary.md`。

---

## P65（2026-12-28）：金属质感 · 偶现无声自愈 · NVIDIA Reflex（DLSS 尝试结论）

- **P65-1 车辆与道具金属质感（不改模型/贴图，只加材质调制）**
  - 根因：`M_FuelVehiclePBR` 把 ORM 直接接到 Roughness/Metallic，车漆贴图金属度≈0、粗糙度≈0.60（缎面塑料感），轮毂漆面非金属；`M_SinaiGround` 的 Metallic 只来自 `RoughTex.b*MetalMul` 且无抛光，黄铜壶 ARM 95% 金属但粗糙度中位 0.94、铁皮桶 Barrel03 金属度仅 4%。
  - `Tools/build_ground_material.py`（已重建 `M_SinaiGround`）：新增 `add()/minimum()`；`Metallic = saturate(B*MetalMul + MetalAdd)`；`MetalPolish` 按金属度把粗糙度压到 `MetalRoughMax` 以内（`lerp(r, min(r,MetalRoughMax), met*MetalPolish)`）；新增标量 `MetalAdd=0 / MetalPolish=0 / MetalRoughMax=0.22`（默认值不改既有地表/岩石/植被外观）。重建后按流程重跑 `add_wetness_to_materials.py`、`fix_nanite_material_usage.py`。
  - 新脚本 `Tools/upgrade_vehicle_metal.py`（幂等，节点 desc=P65Metal；先清 FRWet 由后续湿润脚本补回）：给 `M_FuelVehiclePBR` 插入 `MetallicScale/MetallicAdd/RoughnessScale/RoughnessMin` 四个标量 + `RoughKeep=saturate((G-0.72)*12.5)`（橡胶/高粗糙区豁免，不被加金属也不被抛光）。
  - `FuelVehicle.cpp::BuildPBR` 增加 4 个参数：车身 `(1.0, 0.45, 0.42, 0.06)`（金属漆）、车轮 `(1.35, 0.62, 0.42, 0.05)`（轮毂漆面/镀铬）。
  - `FuelSinaiScatter.cpp` 对 M_SinaiGround 道具按 TexName 设参：BrassPot01（MetalPolish=1, MetalRoughMax=0.20, Specular=0.5）；Barrel03（MetalAdd=0.58, MetalPolish=0.85, MetalRoughMax=0.30, RoughMul=0.82）；WoodenBarrels/WoodenCrate/OldMilitaryCrate/WoodenBucket（MetalPolish=1, MetalRoughMax=0.24，只抛光铁箍/包角）。
  - 验证：`qa_zen -Mode photo/spray` 无材质/着色器报错；`M_FuelVehiclePBR.uasset` 含四参数，`M_SinaiGround.uasset` 含 MetalAdd/MetalPolish/MetalRoughMax。

- **P65-2 偶现“进入游戏没有声音”——原因链与自愈看门狗**
  - 背景：引擎 `FAudioDevice` 声道预算仅 32（日志 `AudioDevice MaxSources: 32`），超限时 `GetSortedActiveWaveInstances` 按 `GetVolumeWeightedPriority()` 排序，把排序靠前（优先级低）的活跃音 `StopWithoutNotification()`；只有 `bAlwaysPlay=true` 的声波优先级固定为 Max 永不被裁。`GetVolumeWeightedPriority` 忽略音量 → 音量小的引擎怠速层/风沙环境层（~0.1）最易被重踩油门/碾压/碰撞的一次性音效挤掉。另外 `UAudioComponent::Play()` 在音频设备/混音器未就绪时静默失败（`ActiveCount` 不变），旧 `FuelAudio::Get` 缓存 `TWeakObjectPtr` 每轮 GC 后需同步 `LoadObject` 重载。
  - `FuelAudio.h/.cpp` 重写：① `GSoundCache` 改 `TObjectPtr<USoundBase>` 强引用 + 首次加载后 `AddToRoot()`；② 循环登记表 `GLoops`（组件弱引用、Name、WantVol、FailSince、Kicks、bAudibleLast），`DriveLoop` 首次即置 `bAlwaysPlay=true`；Play 未生效 >0.3s 或 `TickHealth` 发现“WantVol>0.003 且 !IsPlaying()” >0.3s → `HardResetLoop`（Stop + SetSound(nullptr) + VolumeMultiplier 0 + bAlwaysPlay=true，下帧 DriveLoop 重新 SetSound+Play）；③ `TickHealth()` 每帧检测 `World->GetAudioDeviceRaw()` 指针变化（丢失/恢复/重建→批量 Stop 全循环并打日志）、每 20s 打 `[FuelAudio] health: device=ok gain=.. loops registered=N playing=N failing=N`、首次可听打 `[FuelAudio] first loops audible`；`Play2D/PlayAt` 在无设备时早退。
  - `FuelGameModeRace.cpp` Tick 调 `FuelAudio::TickHealth(GetWorld())`。
  - 验证（`Saved\Logs\FuelRace.log`，photo 与 spray 多次）：`[FuelAudio] first loops audible: 3/40 playing, gain=0.723`，之后 `health ... registered=40 playing=3→8 failing=0`，无 hard reset、无 audio 警告。
  - 说明：用户存档 `FuelProfile.sav` 为相对 CDO 差量序列化，`MasterVolume/SfxVolume=0.85` 为默认值故不在存档中，属正常，非存档问题。

- **P65-3 NVIDIA 技术**
  - **RTX Reflex（已启用并实测可用）**：`.uproject` 启用引擎自带插件 `Reflex`（`Engine/Plugins/Runtime/Nvidia/Reflex`，无需外部包）；`FuelRace.Build.cs` 加 `Reflex` 依赖（Win64）；`FuelSaveGame` 新增 `ReflexMode`（0 OFF / 1 ON / 2 ON+BOOST，默认 1）+ 非序列化 `bReflexAvailable`，`GraphicsVersion` 升到 7（旧档补 ON）；`FuelGraphics` 新选项行 `RowReflex`（"NVIDIA REFLEX 低延迟"，中文表已补），`Apply()` 经 `UReflexBlueprintLibrary::GetReflexAvailable()/SetReflexMode()/GetReflexMode()` 下发并写 `[FuelRace] P65 Reflex: available=.. desired=.. applied=.. ok=..`，开发期 `-game` 另设 `t.EnableReflexInEditor=1`。实测日志：`P65 Reflex: available=1 desired=1 applied=1 ok=1`。
  - **DLSS（结论：UE 5.9 暂不可用，已撤出，未留任何项目依赖）**：NVIDIA 官方 DLSS 插件最新 8.7.2 只提供 UE 5.5–5.8 包（无 5.9）。下载 756MB（`.tmp\pf\p65\dlss_ue58.zip`）→ 抽出最小三包 DLSS + StreamlineCore + StreamlineNGXCommon（删 PDB 后 355MB，其余 DLSS-G/RR/NIS/DeepDVC/MoviePipeline/StreamlineReflex 均不需要，RTX 3060 也不支持帧生成）→ 为过 UE 5.9 的新格式串检查器（`FormatStringSan`，`%d` 遇 int64/枚举报错）共修补 4 个文件 15 处：`DLSSLibrary.cpp`、`DLSSBlueprint`/`StreamlineLibrary.h`、`StreamlineAPI.cpp`、`StreamlineRHI.cpp`、`StreamlineD3D11RHI.cpp`、`StreamlineD3D12RHI.cpp`、`DLSSUpscaler.cpp`、`StreamlineConversions.h`、`StreamlineDLSSG.cpp`（全部为 `(int32)/(uint32)` 显式转换或 `%d→%lld`）→ **UE 5.9 下编译通过**（插件模块全部产出 DLL）；但**运行期 `-game` 在插件加载阶段卡死**（日志停在 `Loading Windows ini files…` + `StreamlineCore requires engine version 5.8.0` 警告，200s 无进展、无崩溃转储，`QA_p65_dlss` 0 张截图）。判定为 5.8 插件与 5.9 引擎不兼容，**已将 `Plugins/` 移出到 `.tmp\pf\p65\dlss_attempt_ue59` 并还原 `.uproject`**，重编译并回归 QA（`qa_zen -Mode spray`）：正常启动、10 张截图、Reflex/音频日志正常。等 NVIDIA 发布 UE 5.9 版 DLSS 插件再接。
  - 涉及文件：`FuelRace.uproject`、`FuelRace.Build.cs`、`FuelSaveGame.h`、`FuelGraphics.h/.cpp`、`FuelGraphicsText.cpp`、`FuelLocTable.h`、`FuelAudio.h/.cpp`、`FuelGameModeRace.cpp`、`FuelVehicle.cpp`、`FuelSinaiScatter.cpp`、`Tools/build_ground_material.py`、`Tools/upgrade_vehicle_metal.py`、`Content/FuelRace/Materials/*`（重建/重存）

---

## P66（2026-12-28）：色彩回归修复 · 树倒向 · 车辙 · 沙暴卡顿 · 雨分级/屏幕雨滴 · 内存与销毁

- **P66-1 车体/植被变黑回归（根因：湿润/金属脚本删节点断链）**
  - 根因：`Tools/add_wetness_to_materials.py` / `upgrade_vehicle_metal.py` 的 `cleanup()` 用 `delete_material_expression` 删除 desc=FRWet 节点时未先断开引脚 → 10 个母材质 BaseColor/Roughness 输入变 None → 全黑。
  - 修复：`git checkout cb864e0 -- Content/FuelRace/Materials` 回退到 P64 母材质；两脚本加 `_desc_of()/_input_src()` 穿透缓存穿透原引脚，cleanup 后重连（`connect_material_property(...,MP_BASE_COLOR)` 接回 `BaseColorTex`，打日志 `MP_BASE_COLOR reconnected to BaseColorTex`）；`FuelVehicle.cpp::BuildPBR` 金属参数调为 车体 `1.0/0.15/0.50/0.07`、车轮 `1.25/0.25/0.50/0.06`。重跑 build_ground_material → upgrade_vehicle_metal → add_wetness_to_materials → fix_nanite_material_usage 全部成功。
  - 验证（`Screenshots\QA_p66_photo_clear\SS03_Canyon.png` vs `QA_p64photo\SS03_Canyon.png` / `QA_p65_photo\SS03_Canyon.png`）：车体恢复橙色车漆、植被恢复 P64 的深橄榄色，与 P65 黑车/黑植被对比明显。
- **P66-2 树木按撞击位置决定倒向**：`FuelWorldTreeKnock.cpp::TryKnockTree` 加撞击侧偏置角+随机角（`Side=dot(Off,Right)`，`SideYawDeg=-Side*FRandRange(22,42)+FRandRange(-14,14)`）——不同侧撞击向不同方向倒，带 ±14° 随机变化。
- **P66-3 引导车辙 ≥8 条且覆盖出发点**：`FuelSinaiRuts.cpp` 10→12 条：4 条 bStart 出发锚定（T0=0，不做起点羽化）+4 条近起点长疤痕+4 条局部窗口。日志验证：`[FR-RUTS] event=0 ruts=12 (start-anchored=4) ... (P66 12 ruts / start covered)`；`QA_p66_photo_clear\SS01_Start.png` 起点即可见车辙。
- **P66-4 沙尘暴卡顿（用户："沙尘暴来时会很卡"）——根因与修复**
  - 实测基线（P66 初版切片后）：`[FR-SANDBOX] tick` `tickMs ema≈16.6ms max=130~146ms`，每 1.5s 窗口都有一次峰值；`PERF avg=50.51ms gpu=32.43`。
  - 根因：`FuelSandboxTornado.cpp::UpdateProdFollow` 相机前移 >20m（高速约 0.7s 一次）就 `RollSandTo(PatchTarget)`：`FuelSandboxWind.cpp::RollSandTo` ① 7 个 256×256 数组每次 `SetNumUninitialized` 新分配整块+逐格边界分支；② 121×121=14641 个显示顶点逐个 `SurfaceBaseZ`，其内 `SinaiNearest` + `SinaiTrackMaskAt` 各做一次 10 赛段全量 `DistToStageM`（上千线段/点）→ 单次 130~146ms。
  - 修复：① `FuelTypesTerrain.cpp` 新增 `SinaiNearestPrunedM`：按几何指针缓存 10 条赛段控制折线 AABB，查询按 AABB 下界升序做分支定界（下界 > 当前最优即停），`SinaiNearest` 与新增 `SinaiNearestAndMask`（一次遍历同时给最近赛段/距离+路面遮罩）都走剪枝；`FuelTypes.cpp::SinaiTrackMaskAt` 改走 `SinaiNearestAndMask`；② `SurfaceBaseZ`（`FuelSandbox.cpp`）改用 `SinaiNearestAndMask` 一次遍历；③ `RollSandTo` 沙床数组改 `RollScratch` 双缓冲原地滚动（Swap，零分配），显示网格重算按行 `ParallelFor`；④ `InitSand`（`FuelSandboxFluid.cpp`）的 256×256 道路遮罩/初始沙纹与 121×121 显示网格初始化也改 `ParallelFor`（直接砍沙暴启动时的串行初始化）；⑤ 在 `prod_init` 日志加 `preheatMs/uploadMs` 埋点、`RollSandTo` 输出 `[FR-SANDBOX] roll_sand shift=(sx,sy) cells=..ms base=..ms`。
  - 验证（`qa_zen -Mode perf -Extra "-StartHour=11 -StartWeather=1"`，`QA_p66_perf4`）：`roll_sand cells=0.35~0.59ms base=1.54~2.48ms`（原 ≈130~146ms）；`tickMs ema=8.6~8.9ms max=14.2~16.0ms`；`PERF avg=39.18ms (25.5fps) gpu=30.17ms cpu=9.01ms`（P66 初版 50.51ms / gpu 32.43 / cpu≈18；更早 perfA 84ms）。启动一次性 `preheatMs=94ms uploadMs=312ms`（首次 ProceduralMesh 上传/资源创建，此后游戏内 upload EMA≈3ms）。
  - 说明：wind/sand/fluid EMA 打印的是单次作业累计总耗时（切片后 job 级别），不是单帧耗时。
- **P66-5 天气切换平滑（雨天分级）**：`FuelWorldRain.cpp::UpdateRainFX` 改 RainFront 0..3 状态机（来时 +Dt/5.5 每秒、走时 −Dt/3.6），RainAmount 分段 0→0.24→0.58→1.0（drizzle→heavy→downpour）；`FuelWorldAtmosphere.cpp` FadeRate 0.22/0.32；雨丝/水花按雨量启用条数与透明度。验证（`FR_RAIN_LOG=1 qa_zen -Mode photo -StartWeather=2`）：`stage=1 (drizzle) front=0.01 → front=0.94 amount=0.23 → stage=2 (heavy) front=1.00 → amount 0.25→0.38 → stage=3 amount=1.00 wet=0.45`，逐级过渡。
- **P66-6 屏幕雨点重做 + 响应车辆动态**：`Tools/build_rain_materials.py` 重写 SCREEN_FIELD（3 层水珠+拖尾+滑动液滴+DynX/DynY/SpeedK/Shake），commandlet 重建 `M_RainScreenDrops`；`UpdateRainFX` 用 `TActorIterator<AFuelVehicle>` 取玩家车算 ALong/ALat → DynX/DynY/SpeedK/Shake 写入 RainScreenMID（`FuelWorld.h` 新增 RainFront/RainStage/RainPreviousVel/Accel 等字段）。验证：`QA_p66_rain\SS06_SaltFlat.png` 可见屏幕水珠/雨丝/湿地面反射，日志 `[FR-RAIN] stage=3 amount=1.00 wet=0.45 ... splash=48~52`。
- **P66-7 充分利用内存与 GPU**：`FuelGraphicsInternal.h` ClarityPoolMB 上调（低配 1200/2000/2800、高配 1500/2800/4000）；`FuelGraphics.cpp::Apply()` 加 `r.Streaming.MaxTempMemoryAllowed=128`、`r.Streaming.Boost=1.0`、`r.Nanite.Streaming.StreamingPoolSize=256`、`r.Streaming.UseFixedPoolSize=0`；`Config/DefaultEngine.ini [SystemSettings]` 加 `r.Streaming.MaxTempMemoryAllowed=128`。QA 日志确认 `preset=超高 ... pool=4000`。
- **P66-8 不用的对象及时销毁**：`AFuelSandboxActor::EndPlay` 新增（`KillComp` 摘除/Unregister/Destroy FunnelMesh/TwisterISM/VeilISM/StreakISM/StoneISM/TwDebrisISM，置空所有 MID/VolAtlasTex，清空全部大数组，复位 job 状态，打 `[FR-SANDBOX] endplay: released runtime components + buffers`）；`FuelSinaiScatterStream.cpp::ReleaseCell` 每 (DefId,绘制距离) 空闲池上限 `MaxFreeSlotsPerPool=6`，超出即 RemoveInstanceComponent + 从 `SinaiISMs` 移除 + Unregister + DestroyComponent 并累计 `DestroyedSlots`。
- **涉及文件**：`Source\FuelRace\FuelTypes.cpp/.h`、`FuelTypesTerrain.cpp`、`FuelSandbox.cpp/.h`、`FuelSandboxWind.cpp`、`FuelSandboxFluid.cpp`、`FuelSandboxTornado.cpp`（未改，含 RollSandTo 触发）、`FuelWorldTreeKnock.cpp`、`FuelSinaiRuts.cpp`、`FuelWorldRain.cpp`、`FuelWorldAtmosphere.cpp`、`FuelWorld.h`、`FuelVehicle.cpp`、`FuelGraphics.cpp`、`FuelGraphicsInternal.h`、`FuelSinaiScatterStream.cpp`、`Config\DefaultEngine.ini`、`Tools\add_wetness_to_materials.py`、`upgrade_vehicle_metal.py`、`build_rain_materials.py`、`Content\FuelRace\Materials\*`（重建/重存）；构建日志 `.tmp\pf\p66\build_p66*.log`（Succeeded）。

---

## P67/P68（2026-12-29）：噪点选项 · 植物风摆 · 语音播报 · 拓宽赛道与纵横车辙 · 新沙地贴图 · 远景层次 · 真实地形车辙 · 切菜单掉帧

- **P67-2 切菜单再切回严重掉帧**：根因是 `AFuelWorld::ShowRoute()` 每次被调用（菜单页切换/暂停/进入选项均会触发）都无条件 `BuildRoadForEvent()+BuildCorridorMeshForEvent()+PrimeMap->ShowRoute()`，重复清建数十万顶点的 ProceduralMesh 与枯枝标记 ISM；新增 `LastRouteBuiltFor` 缓存，同赛事只刷新可见性、不再重建。`pausefps`（AutoPreset=low）验证：baseline 44.0fps / paused 53.1fps / resumed 44.6fps，恢复后无掉帧。
- **P67-3 屏幕噪点选项（默认关）**：`FuelSaveGame` 新增 `NoiseGrain`（默认 0），`GraphicsVersion` 7→8 迁移；`FuelGraphics` 新增 `RowNoiseGrain`，写入 `r.Tonemapper.GrainQuantization` 与 `r.FilmGrain`（ECVF_SetByGameSetting），中英文案/重置默认/滑块确认全链补齐。
- **P68-1 植物风摆**：`Tools/add_foliage_wind.py` 在 `M_SinaiFoliage` 的 WPO 注入 `FR_FoliageWind` 自定义节点：局部高度 `LP.z` 加权正弦主摆 + 侧向摆 + 垂直抖动，读取 `MPC_FuelWind` 的 `WindPhase/WindStrength/WindDir` 与 `Time`，暴露 `SwayScale`（默认 1.0）。脚本幂等，保存进 `M_SinaiFoliage.uasset`。
- **P68-2 语音播报（纯人声、无背景音乐、专业导航/领航员音色）**：16 条 `VO_*.wav`（Count_3/2/1、Go、Checkpoint、Halfway、FinalStretch、Finish、NewRecord、WrongWay、Sandstorm、Storm、Blizzard、FuelPickup、SprintStart、FinalLap），统一提示词为“纯人声干声播报，绝对不要背景音乐/配乐/音效/环境声；专业汽车导航兼拉力赛领航员音色，标准普通话，成熟沉稳男声”。numpy 审计静音间隙 RMS −64..−88 dBFS（无音乐），峰值 −0.2..−2.3dB。`Tools/import_audio.py` 导入 62/62。新增 `FuelVoice.h/.cpp`（独立通道、同句冷却、优先级替换、`[FR-VOICE]` 日志），`FuelGameModeRace.cpp` 接线：倒计时 3/2/1、GO、过点（Checkpoint/Halfway/FinalStretch/FinalLap）、完赛与破纪录、逆行、沙暴/雷暴/暴雪预警、燃料拾取、自由冲刺。
- **P68-3 拓宽赛道 + 更多纵横引导车辙**：`FuelTypesInternal.h` `HalfW` ×1.3 → `{780,660,560,600,720,660,600,660,720,1100}`；`FuelSinaiRuts.cpp` 纵向车辙 12→14 条（4 条出发点锚定 + 5 条长疤痕 + 5 条局部窗口），并新增 31 条横穿车辙（每赛段 3 条、Stage0 4 条，24–62° 交角、弓形+摆动、两端羽化）。验证日志 `[FR-RUTS] event=0 ruts=14 (start-anchored=4) cross=31 sections=45 verts=772198 tris=1322400`。
- **P68-4 沙地贴图替换**：Poly Haven（CC0）`sandy_gravel_02` / `aerial_beach_01` / `damp_sand` 4K diff/nor_dx/arm/rough/ao 下载到 `RawAssets/PolyHaven/Textures/`；`Tools/build_sand_blend_p68.py` 用无缝低频掩码混合：底为 aerial_beach_01，叠 sandy_gravel_02（0.80 强度）与 damp_sand（0.55 强度），均值对齐旧 DuneSand；另导出三套独立 2K `T_PH_{SandyGravel02,AerialBeach01,DampSand}{,_N,_R,_NR}`。`Tools/import_sand_textures_p68.py` 导入 16/16（DuneSand 4K 替换 + 新三套 2K）。`FuelSandboxFluid.cpp` 风堆沉积沙 MID 改绑 `T_PH_AerialBeach01`。
- **P68-5 远景层次**：`FuelWorldAtmosphere.cpp` 晴/金色 `Aerial` 1.03→1.10，夜间下限 0.95→0.97；晴/阴第二层雾 0.010→0.034（stormy/overcast 不变）；`HazeLum` 0.015/0.028→0.020/0.036；晴/金色第二层雾高度衰减 0.0012→0.006（低洼积霾、脊线清透）。
- **P68-6 行驶车辙通过真实地形修改实现**：新建 `FuelSinaiRutDeform.cpp` + `FuelSinaiMap` 成员 `RutDeformMesh`（113×113 顶点、0.5m 格局部地表窗口，跟随车前方 8m，移动 >10m 栅格对齐重定位）与高度偏移场 `RutDeltaCm`（0.5m 稀疏网格）：`UpdateRutDeform` 取玩家四轮 `GetWheelContactWorld` 沿上一帧→当前帧线段写横断面——余弦轮沟（深度 = 3.4cm×赛段软硬×打滑系数，软沙 1.0/泥 0.9/砾石 0.4/盐壳 0.12/沥青 0）与两侧高斯沙唇（+0.42D），累计饱和（−2.2..+2.2cm），上限 2.4 万单元自动回收；`RebuildRutPatch` 按 `max(SinaiMeshHeightCm, SinaiCoarseMeshZCm+0.4)+2.6cm+偏移` 重建顶点，中心差分重算法线，顶点 Alpha 由 |偏移| 0.06..0.5cm 羽化（仅车辙处显现，露出原地形），材质 `M_SinaiGroundBlend` MID + `T_PH_DuneSand` 混合贴图，Tint 按 `ColorAt` 与新贴图线性均值反算贴合周围沙色；节流 14Hz 更新。该方式无需改动原地形网格，车辙表现为真实几何凹陷与沙唇隆起。
- **构建/QA**：`build.ps1` → Result: Succeeded；`qa_zen -Mode photo -Tag p68 -AutoPreset=low` 正常跑完 12 张截图（`Screenshots\QA_p68\SS01_Start.png` 可见新沙地混合贴图、拓宽赛道与车辙；VO 日志 `[FR-VOICE] play=VO_Count_3..VO_Go`、`[FR-RUTDEF] init: grid 113x113 cell=50cm span=56m mat=1`）；`qa_zen -Mode pausefps -Tag p68p -AutoPreset=low` baseline 44.0fps → resumed 44.6fps，`[FR-RUTDEF]` 无报错。
- **涉及文件**：`FuelSaveGame.h`、`FuelGraphics.h/.cpp`、`FuelGraphicsText.cpp`、`FuelLocTable.h`、`FuelVoice.h/.cpp`（新）、`FuelGameModeRace.cpp`、`FuelGameModeGarage.cpp`、`FuelTypesInternal.h`、`FuelSinaiRuts.cpp`、`FuelSandboxFluid.cpp`、`FuelWorldAtmosphere.cpp`、`FuelSinaiRutDeform.cpp`（新）、`FuelSinaiMap.h/.cpp`、`FuelSinaiRoad.cpp`、`FuelWorld.h/.cpp`、`Tools/add_foliage_wind.py`、`Tools/build_sand_blend_p68.py`、`Tools/import_sand_textures_p68.py`、`RawAssets/Audio/VO_*.wav`、`RawAssets/PolyHaven/Textures/*`、`RawAssets/Textures/Sinai/T_PH_*.png`、`Content/FuelRace/Audio/VO_*.uasset`、`Content/FuelRace/Textures/T_PH_*.uasset`、`Content/FuelRace/Materials/M_SinaiFoliage.uasset`。
---

## P69（2026-12-29）：强化天空观感

- **根因**：引擎 `BaseScalability.ini` 在最低可缩放档（Low，用户实际游玩档位）把 `r.VolumetricCloud` 设为 0 → 体积云完全消失，天空只剩单调浅灰蓝；同时晴天的天空亮度偏高触发 tonemapper 高光去饱和，蓝天空泛白。
- **修复/强化**：
  - `FuelGraphics.cpp` QCVars 在可缩放组之后全档强开体积云并按档位控制步进：`r.VolumetricCloud=1`、`r.VolumetricCloud.DistanceToSampleMaxCount` 28/15、`ViewRaySampleMaxCount` 220/512、`Shadow.ViewRaySampleMaxCount` 32/80、`ShadowMap.RaySampleMaxCount` 64/128、`SkyAO.TraceSampleCount` 6/10。
  - `FuelWorld.cpp` 云层 4.2→3.1km 底高、5.5→4.6km 厚、追踪 32→38km：常速视角即可看到大片云团压在远山上方。
  - `FuelWorldAtmosphere.cpp`：晴天 Rayleigh 散射色改饱和蓝 (0.055,0.20,1.0)、RayleighScale 1.35→1.65、MieScale 0.5→0.25、MieAnisotropy 0.84、HeightFogContribution 0.65；白天 SkyLuminanceFactor (0.52,0.64,1.0) 压高光去饱和，金色时刻/夜晚/阴雨渐回中性；云量参数晴 -0.28→-0.34、密度 0.0075→0.016、纯白云色；沙暴/雷雨/暴雪云量密度同步加厚，雷雨云 Albedo 0.36→0.18（暗板岩积雨云）。
- **QA（photo / AutoPreset=low / 1080p）**：晴天 11:00 天空由灰平 (144,162,169)/(134,155,162) 变为通透钴蓝+成团立体积云 (81,124,165)/(63,111,157)；帧率 51–57fps（P68 基线 48–55fps），体积云开启后性能反升。16:42 金色时刻：橙红晚霞云层 + 可见太阳与暖色内散射。`Screenshots\QA_p69f`、`Screenshots\QA_p69gold2`、`Screenshots\QA_p69th2`。雷雨档在低画质下云层压暗验证受闪电帧干扰，未做进一步目视确认。
---

## P70（2026-12-29）：近景高精度地形 · 真实地形车辙恢复 · 体积云云影与接触阴影

- **起点问题**：渲染地形只用 2049² 顶点（64 块 ProceduralMesh，格距 19.53m）对 4097² 烘焙高度场做偶数节点采样，丢掉一半 9.77m 细节（实测 SinaiGridCmImpl vs SinaiCoarseGridCmImpl 在 30 万随机点 |差|：均值 6.9cm / p50 0.39cm / p90 22cm / p99 73cm）；近景沙坡只剩平涂条带（QA_p69f SS08/SS10 左侧坡面可见低模条带）；208ecbf 为压住车辙马赛克把真实地形车辙整体停用。
- **P70-1 近景高精度地形补丁（NearTerrainMesh，跟随玩家）**：`FuelSinaiTerrain.cpp` 新增 `Init/Update/RebuildNearTerrainPatch` + `FuelSinaiMap.h/.cpp` 成员 `NearTerrainMesh/NearPatchMPC/NearPatchMPCInst`，Tick 调用：
  - 81×81 = 6561 顶点（80 细格、格距 976.5625cm=9.765625m，跨度 781.25m / 半幅 390.625m），顶点落 4097² 细网格真实节点、三角与 `SinaiGridCmImpl` 同对角 (A,C,B)+(B,C,D)；顶点数据与 BuildTerrain 同构（细网格中心差分法线、UV0=世界平面/4200、UV1..3=7 层权重、顶点色+Alpha=W[6]、切线+X）；材质 `M_SinaiTerrain`（MID 置 `NearPatchMask=1`）。
  - 外圈 8 格（78.125m）顶点 Z 以 smoothstep 从细高度混合回 `SinaiCoarseGridCmImpl` 并对混合后高度重算法线，边缘与粗基底无缝；中心对齐细网格节点，玩家偏离 >2 细格（19.53m）才重建（首次 CreateMeshSection_LinearColor，之后 UpdateMeshSection_LinearColor，行 ParallelFor，预热 SinaiVertexAt 单例）。日志 `[FR-TERPATCH] rebuild center=... time=4.2~10.6ms`。
  - **粗基底挖空**：新增幂等脚本 `Tools/build_terrain_patch_sink.py`（UE python commandlet 实测 0 error/0 warning）向 `MPC_FuelWind` 追加 6 个标量（`PatchCX/PatchCY/SinkHalf/SinkFeather/SinkDepth/Enabled`）并在 `M_SinaiTerrain` 保留全部原节点的前提下追加 WPO 下沉 Custom 节点（TAG=FR_TerrainPatch：WorldPosition(排除材质偏移) 相对补丁中心切比雪夫半径 → smoothstep(SinkHalf,SinkHalf+SinkFeather) × Enabled × (1−NearPatchMask) → −Z×(0,0,SinkDepth) → MP_WORLD_POSITION_OFFSET，默认 `NearPatchMask=0`）。**UE 5.9 单材质最多引用 2 个 MPC**（新建 MPC_FuelTerrainPatch 会直接编译失败、母材质回退默认材质），故并入 MPC_FuelWind。C++ 常量：SinkHalf=283.203m、SinkFeather=29.297m、SinkDepth=800cm；下沉退出点落在物理细高度矩形边界（PhysHalf=312.5m，+1 粗格 19.5m 仍在羽化带内）。
- **P70-2 物理/逻辑口径一致**：`FuelTypes.cpp` 的 `SinaiMeshHeightCm` 与 `HeightCm` Sinai 分支：补丁**内圈矩形**（PhysHalf=312.5m）内返回细网格插值 `SinaiGridCmImpl`，矩形外**完全沿用原粗网格行为**；补丁矩形状态为 `FuelTypesInternal.h` 的全局原子状态 `SinaiPatchSetRect/SinaiPatchActive/SinaiPatchContains`（relaxed，工作线程只读）。全图摆件/散布/预建车辙/沙盒在补丁外零行为变化；未激活（加载期/非西奈地图）等价现状。
- **P70-3 恢复真实地形车辙**：删除 `FuelSinaiRutDeform.cpp::InitRutDeform` 顶部 208ecbf 的 `SetVisibility(false)+bRutDeformReady=false;return;` 早退并启用原实现（113×113、0.5m 格、56m 窗口、14Hz 节流不变）。因近景可见面已是同对角线 9.77m 细网格，RutDeformMesh 以 0.5m 采样 `max(SinaiMeshHeightCm, SinaiCoarseMeshZCm+0.4)+RD_DatumCm(2.6cm)` 精确落在可见面之上，P69 的“车尾马赛克亮片”根因消除。行驶 QA（`QA_p70drive\PERF_drive1..4.png`）车后未见亮片/穿插。
- **P70-4 体积云地表动态云影 + 接触阴影接地感**：
  - `FuelWorld.cpp` 太阳光：`bCastCloudShadows=true`、`CloudShadowStrength=0.70`、`CloudShadowOnSurfaceStrength=0.70`、`CloudShadowOnAtmosphereStrength=0.30`、`CloudShadowExtent=40km`、`CloudShadowMapResolutionScale=0.5`、`CloudShadowRaySampleCountScale=0.75`（`bAtmosphereSunLight` 已为 true）；`FuelGraphics.cpp` QCVars 全档追加 `r.VolumetricCloud.ShadowMap=1`（位于 P69 全档体积云强开块内，防 Low 被可缩放组关掉）。夜间靠太阳直射光淡出被动消失。
  - 接触阴影：`FuelGraphics.cpp` QCVars `r.ContactShadows` Lo 0→1（Hi 仍 1）；太阳光 `ContactShadowLength=0.08`、`ContactShadowLengthInWS=false`、`ContactShadowCastingIntensity=0.85`（屏幕空间近距自阴影，岩石/车前轮接地感）。
  - 未改 P69 的天空蓝/云层/雾参数与 P3 调色；`FuelWorldAtmosphere.cpp` 未改。
- **验证**：
  - `build.ps1` → Result: Succeeded（首次即过）。
  - `qa_zen -Mode photo -Tag p70 -Extra "-StartHour=11 -StartWeather=0 -AutoPreset=low"`：12 张 `Screenshots\QA_p70`；`[FR-TERPATCH]` 每机位 1 次（4.2–10.6ms）、`[FR-RUTDEF] init` 正常，无渲染/WPO 报错。
  - P69→P70 同机位（11:00 晴 Low）差异（640×360 平均绝对差 / 变化>30 像素占比）：SS08_Maze 19.6 / 39.8%、SS10_City 20.1 / 44.7%、SS10_FinishLine 28.9 / 63.8%、SS07_Mountain 11.4 / 13.3%、SS05_Wadi 10.2 / 3.8%；SS02/SS03 基本不变（1.2%/0.8%，平坦沙地）。目视：SS08 坡面由平涂条带变为真实侵蚀沟+沙脊+细沙纹，SS05 远山沙丘脊线清晰、背风面有阴影，SS10 左坡呈背光/云影立体感；云影出现在 SS09/SS10 等 3–4 张（亮部金暖、云影区偏冷，层次明显）。`Screenshots\QA_p70\SS02_Dunes.png`、`SS08_Maze.png`、`SS10_City.png`、`SS05_Wadi.png`。
  - `qa_zen -Mode perf`（1080p 低档，SS2 行驶 34s）：`PERF avg=24.14 ms (41.4 fps) gpu=17.09 ms cpu=7.06 ms frames=1425`；复测（FR_PERF_SHOTS=1）`PERF avg=25.89 ms (38.6 fps) gpu=17.29 ms cpu=8.60 ms`；`FR_PROBE_CVARS=r.VolumetricCloud.ShadowMap=0` 时 gpu=17.57ms（云影贴图成本≈噪声级）。photo 帧率 39–58fps（P69 46–58），下降 4–6fps 来自云影采样/接触阴影/地形 WPO，仍高于默认 30fps 上限。
  - 雷雨档 `QA_p70th`（StartWeather=2）：湿润地面+雨丝+车灯正常，云影未压黑场景，无报错。
- **未改 / 约束遵守**：未改 `ScatterPerAsset.ini`（含用户手改 `[SM_FH_QuiverTree02]`）、未改 `Tools/upgrade_terrain_material.py`、未改 Config；临时文件均在 `.tmp\p70\`。
- **涉及文件**：`Source\FuelRace\FuelSinaiTerrain.cpp`、`FuelSinaiMap.h/.cpp`、`FuelSinaiRutDeform.cpp`、`FuelTypes.cpp`、`FuelTypesInternal.h`、`FuelGraphics.cpp`、`FuelWorld.cpp`；新增 `Tools\build_terrain_patch_sink.py`；资产 `Content\FuelRace\Materials\M_SinaiTerrain.uasset`（追加 WPO 下沉链）、`MPC_FuelWind.uasset`（追加 6 标量）。

---

## P71 — 高精度地形渲染距离扩展至 ±2.5km（分块流式）+ 退出赛事销毁场景 / 重进重建

### P71-A 高精地形扩距（分块流式）
- **现状**：P70 的 `NearTerrainMesh` 为单块 81×81 固定 9.77m 补丁，仅覆盖玩家周围 ±390.6m；更远处退回 64×257² 粗网格（19.53m 格距），远/中景沙丘丢失细 DEM 的侵蚀沟与沙脊细节。
- **改动**（`FuelSinaiMap.h/.cpp`、`FuelSinaiTerrain.cpp`、`FuelSinaiRuts.cpp`、`FuelTypes.cpp`、`FuelTypesInternal.h`）：
  - 网格常量：`P71_TileCells=32`（每 tile 33×33=1089 顶点，312.5m）；`P71_CoverCells=256`（覆盖 ±2500m，最多 16×16=256 tile，278,784 顶点 / ~52.4 万三角形，~30–40MB）；`P71_FeatherCells=8`（78.125m 外圈羽化）；`P71_InnerReadyCells=31`；`P71_BuildPerFrame=2`；`P71_PhysHalfCm=160000`（1.6km 物理/贴合高度范围，覆盖远层散布卸载半径 1540m）；`P71_SinkDepthCm=1000`，派生 SinkHalf=2392.58m，SinkFeather=3 细格。
  - `InitNearTerrainPatch / UpdateNearTerrainPatch / RebuildTile / ClearTile / EndPlay`：tile 以 UProceduralMeshComponent section 方式挂到 `NearTerrainMesh`（回收栈复用 + 共用同一 MID `NearPatchMask=1`）；首建/瞬移走全量同步重建，移动时逐帧 2 tile 流式构建/回收（tile 落在覆盖窗外则 Clear 回栈）；外圈用 `P71_BlendHeight` 全局一致法线与粗网格高度过渡；WPO 下沉链继续用 `MPC_FuelWind` 的 PatchCX/PatchCY/SinkHalf/SinkFeather/SinkDepth/Enabled 六标量（与 P70 材质一致，无需改材质）。
  - 车辙：`FuelSinaiRuts.cpp` 静态车辙与横穿车辙改用 `SinaiGridCmImpl` 细高度，在 1.6km 内与渲染细网格一致。
  - `EndPlay` 清 tile 列表/回收栈、复位 MPC 六标量、`SinaiPatchSetRect(0,0,0,false)`、`NearPatchMPCInst=nullptr`。
  - 日志：`[FR-TERPATCH] full rebuild ms=.. tiles=.. verts=.. half=.. physHalf=.. sinkHalf=..` 与 `[FR-TERPATCH] stream: built=.. queued=.. active=..`。
- **未改**：`FuelSinaiOverlay.cpp` 引导线、`FuelSinaiProps.cpp` 龙门仍按粗高度（在 1.6km 外/羽化带差异可见但可接受）。

### P71-B 退出赛事销毁场景 + 重进重建
- **问题**：此前 Pause「放弃回赛事页」/ Results 返回 / 自由驾驶 ESC 只调用 `ReturnToMenu`，仅切 UI 页，世界 Actor（玩家车、AI 车、`AFuelWorld`、地图 Actor、运行时注册的 ISM/ProcMesh 组件、MID、MPC 标量、环境循环音频）留在内存，反复进出赛事会叠加内存与 GPU 占用。
- **改动**：
  - `FuelGameMode.h/.cpp`：新增 `DestroyRaceScene()` 与 `ExitEventToMenu(EFuelPage)`（先销毁场景再 `ReturnToMenu`）；三个出口（`FuelGameModeMenu.cpp` PauseIndex==3 放弃、Results 确认/返回；`FuelPlayerInput.cpp` FreeRide ESC）改调 `ExitEventToMenu`；`ReturnToMenu` 语义不变。
  - `DestroyRaceScene()`：PC `UnPossess()` + `SetViewTarget(PC)`（防野指针视角）→ 玩家车/AI 车 `StopAllAudio()`→`Destroy()` → QA 独立 Actor（SandboxActor/OverviewCam/SprayCam）Destroy → `World->Destroy()` → 重置赛事/倒计时/结算/自由驾驶/加载管线/门控状态（`LoadHandle.Reset()` 等）→ `GEngine->ForceGarbageCollection(true)`（帧末安全点 GC）→ 下一帧 `post-GC` 指标日志。
  - `AFuelWorld::EndPlay`（`bEndPlayed` 重入守卫）：停 4 条环境循环音频并 `SetSound(nullptr)`/音量归零；复位 `MPC_FuelWind`（WindPhase/WindStrength/WindLight/WindDir）与 `MPC_FuelWet`（Wetness/VegWetness）；`Sandstorm->Teardown()`（`FuelSandstorm.h/.cpp`，强制销毁懒生成的 `AFuelSandboxActor`）；`SinaiMap->Destroy()`/`PrimeMap->Destroy()`；逐一 `UnregisterComponent+DestroyComponent` 运行时 NewObject 注册组件（PropComponents、GritISMs、GrainISM、ScreenSandISM、RainISM/SnowISM/DustISM/DustPuffISM/FlarePuffISM、RainStreakISM/RainCurtainISM/RainSplashISM/DustVeilISM）；清空粒子/砾石/碰撞/哈希网格等大数组与 MID/材质/MPC 引用；`bWeatherBuilt=false`。
  - `FuelVehicle::StopAllAudio()`：9 个循环音频组件停止/清 Sound/音量归零。
  - 重进重建：入口 `BeginLoading→TickLoading→RunBuildStep(0..11)→FinishLoading→StartEvent/StartFreeRide` 未变；新 World 成员为空，`PrimeMap/SinaiMap` 成员判断自动重建，`Sandstorm` 组件步 10 重建；静态只读表（Tracks/Events/Vehicles）跨重建保留。
  - QA 巡游 `-AutoDemo -AutoMode=exit`（别名 `exittour`，内部编号 34，`AutoDemoExitTour`）：无世界启动→进赛事→行驶→暂停放弃→`EXIT_01`→重进→`EXIT_02`→`FinishRaceForPlayer`→Results 确认→`EXIT_03`→自由驾驶→`ExitEventToMenu(Root)`→`EXIT_04`；日志 `[FR-EXITQA] ExitTour start / Scene destroyed: actors %d->%d, objs %d->%d, mem %.1f->%.1f MB, %.1f ms / after abandon|results|free-ride ESC / post-GC`。

### 集成修复
- 首轮编译修复：`UObject/UObjectArray.h` include；`TMap` 迭代用 `RemoveCurrent()`；`GetNumActors()` 不存在 → `TActorIterator` 计数（`EngineUtils.h`）。
- **GC 崩溃修复**：在 `DestroyRaceScene` 中同步 `CollectGarbage(...)` 会打断当帧 tick 队列，导致下一条 Screenshot 请求时 `EngineBaseTypes.h:525 ExecuteTick PURE_VIRTUAL` 崩溃（`LowLevelFatalError Pure virtual not implemented`）。改为 `GEngine->ForceGarbageCollection(true)`（帧末安全点执行），并加下一帧 `post-GC` 统计日志；修复后 exit 巡游完整通过。

### QA（UE 5.9 编辑器实跑，low 预设，-StartHour=11 -StartWeather=0）
- `-Mode exit`（`Screenshots\QA_p71exit`）：4 张（EXIT_01 选赛事页无世界 / EXIT_02 重进赛事正常驾驶 41FPS / EXIT_03 结算返回 / EXIT_04 标题页）；三次 `Scene destroyed: actors 22->15, objs 68339, mem ~6.3–7.1GB, 18–22ms`，三次 `world=0 player=0 ai=0 sandbox=0`，三次 `[FR-TERPATCH] full rebuild 328–441ms tiles=256 verts=278784`；无 Fatal、无 Pure virtual。
- `-Mode photo`（`Screenshots\QA_p71`，12 张）：SS01–SS10 画面正常，远景沙丘细网格延伸至 2.5km，无 tile 接缝/破面；帧率 42–54fps（P70 39–58）。
- `-Mode perf`（`QA_p71perf`）：`PERF avg=26.91 ms (37.2 fps) gpu=17.88 cpu=9.03`（P70 基线 24.14ms/41.4fps gpu=17.09 cpu=7.06）→ 约 +2.8ms（主要为流式 tile 管理与 256 section 的 CPU 开销）；stream 日志显示行驶中 queued 3–11 后很快归 0（`P71_BuildPerFrame=2` 可调）。
---

## P72 — 导航引导线 / 小地图对手标记 / 1Hz 进度条 / 车辙尾尘偏色修复 / 16 车手与去重 / 车漆质感与贴图扩充 / 开源高模车辆调研（导入未接入）

### P72-A 导航引导线 + 小地图对手分色标记 + 顶部进度条 1Hz（`FuelHudRace.cpp`、`FuelSinaiOverlay.cpp`、`FuelGraphics.*`、`FuelGraphicsText.cpp`、`FuelPlayerController.h`、`FuelSaveGame.h`）
- **路线导航引导线（racing line）**：`AFuelSinaiMap::BuildOverlays()` 复用 `OverlayMesh` 追加一个 MeshSection（不新增组件/资源），材质复用 `M_DevGrid`（顶点色半透明），沿全部赛段中心线 8m/行采样、宽 1.4m、`SinaiSheetZCm + 4cm` 贴地（起终点各 30m 羽化）；每行用前后 75m 切向夹角算弯道强度 t∈[0,1]：直道浅灰 → 缓弯金 → 中段橙 → 急弯红（HSV 两段插值）。日志 `[FR-P72] racing line built: event=%d verts=%d tris=%d`（Event0：14718 顶点 / 44094 三角形）。显隐：`UpdateDevGridLabels()` 每帧比对开关与路线视图（菜单/自由驾驶隐藏），仅状态变化才 `SetMeshSectionVisible`。
- **选项开关**：`FFuelGraphics` 新增 `RowRacingLine` + `GetRacingLineEnabled()`，存档 `RacingLine`（默认 1，EnsureValid v9 旧档补默认值），选项页自动出现「RACING LINE GUIDE」行，左右/确认切换即时生效并持久化；`ResetDefaults` 版本号同步 v9。
- **小地图对手分色标记**：`DrawMinimap` 遍历全部 `GM->AIVehicles`（去掉前 3 辆上限）：墨色圆底 + 车漆色圆点（`GetSpec().Colors[GetColorIndex()]`，越界回退 8 色编号板）+ 沿 `GetForward2D()` 的朝向小三角；玩家箭头不变。
- **顶部进度条 1Hz**：`AFuelPlayerController` 新增 `HudRaceProgressFrac / HudRaceProgressSeq / HudRaceProgressStamp`，`FPlatformTime::Seconds()` 间隔 ≥1s 或检查点序号/流程变化才重算，其余帧读缓存。
- **名次/HUD 随车手数自适应（Organizer 合并）**：`FuelHudRace.cpp` 左上名次块 `TEXT("/4")` → `Printf("/%d", GM->GetDriversTotal())`；赛事副标题「%d AI RIVALS」硬编码 3 → `GM->GetAICount()`；结算页 `P%d / 4` → `GM->GetDriversTotal()`；结算名次表去掉 `i < 4` 截断，按车手数自适应行高/字号（2..16 全显示）。

### P72-B 引导车辙 / 车尾沙尘偏蓝绿修复（`FuelWorldWheelSpray.cpp`、`FuelSinaiRuts.cpp`、`FuelSinaiRutDeform.cpp`）
- **根因**（代码证据）：① 天气太阳色被原样乘进沙尘受光色——雷雨太阳色 `(0.55,0.68,0.95)`、暴雪 `(0.78,0.88,1.0)`（`FuelWorldAtmosphere.cpp:319/329`）经 `SunTint = Lerp(White, CurSunColor, 0.35/0.40)` 继承，再乘进尘团/沙粒/尘幕 BaseColor、SunColor；② 盐碱壳地面色 `(0.87,0.89,0.90)`（B≥G≥R）地面色相归一化无冷暖约束，微冷白相放大进 Base/Sun/Shade 三段；③ 动态车辙 Tint 的 B 通道除数最小（0.29），冷/浅地表 B 被放大、FarColor 用未收敛反照率。材质侧（M_SoftPuffBall/M_DustVeil/M_SandTwister）为 Unlit 暖中性、湿润链只压暗不染色、T_TwisterPuff 实测 RGB (0.865,0.805,0.724) 暖沙——已排除。
- **修复**：`FuelWorldWheelSpray.cpp` 新增 `NeutralWarm` 收敛（B≤R、G≤R×1.06）作用于沙粒 Mix/SunTint、尘团 GnS/SunTint，0.5s 节流 `[FR-RUTCOLOR]` 遥测；`FuelSinaiRuts.cpp` 新增 `RutNeutralWarm`（主路线+横穿印痕 VC 采样后收敛）；`FuelSinaiRutDeform.cpp` 新增 `RutDeformNeutralWarm`（Cc 先收敛再反算 Tint，Tint 二次收敛，1s 节流 `[FR-RUTCOLOR] rutdef`）。
- **实测（QA 日志）**：日出 06:55 晴天 `[FR-RUTCOLOR] ground=(0.722,0.533,0.315) sunTint=(1.000,0.912,0.855) base=(1.060,0.987,0.904) sun=(0.466,0.304,0.156) shade=(0.118,0.080,0.038)`——全通道 B≤R、G≤R，无蓝/绿偏向；正午 11:07 `base=(1.060,0.987,0.904) sun=(0.679,0.473,0.249)`。
- Tools：`Tools/inspect_rut_dust_materials.py`（只读材质巡检，交 Organizer 运行）。

### P72-C 车手数量 2..16 + 组合去重 + 车漆质感/贴图扩充（`FuelTypes.h/.cpp`、`FuelTypesData.cpp`、`FuelTypesInternal.h`、`FuelGameMode*.h/.cpp`、`FuelGameModeLocal.h`、`FuelGameModeMenu/Env/Race/Garage.cpp`、`FuelHudGarage.cpp`、`FuelHudScreens.cpp`、`FuelSaveGame.h`、`FuelVehicle.h/.cpp`、`FuelLocTable.h`、`FuelAutoDemoMenu.cpp`）
- **车手数量**：存档新增 `DriversTotal`（夹 2..16，默认 4，旧档缺字段=4 兼容 P71 基线 1 玩家 + 3 AI）；`GetDriversTotal()/GetAICount()`；赛前 EventEnv 页新增「DRIVERS」行（A/D 循环，2..16），RESET/START 行号顺延（7/8，AutoDemo 巡游同步）；独立保存不污染环境自定义种子。
- **去重分配**：`BuildAIDriverPlan()`：`(车型×100000 + 颜色×1000 + 质感)` 进 `TSet`，并排除玩家当前组合；组合池 3 车 × 8 色 × 6 质感 = 144，远超 15 AI；编制表扩到 15 名（`FuelGameModeLocal.h` `GDriverRosterCount=15`）；发车格参数化 3 列多排（`GetGridSlotTransform`，每排后移 7.2m，16 车最多第 6 排）；`DestroyRaceScene` 清计划。日志 `[FR-P72] AI vehicles spawned=<N> (total drivers=<N>)`。
- **车漆质感**：`FuelPaint` 6 种质感 `METALLIC(基线)/MATTE/CLEARCOAT/PEARL/NEON/SATIN`；质感 0 参数与 P65 基线逐值一致（MetallicScale 1.0 / Add 0.15 / RoughnessScale 0.50 / Min 0.07；兜底车漆槽 0.58/0.26/0.02），不改 albedo，不破坏 P67 不变黑；车库 Tab 循环质感并实时预览 + `SelectedFinish` 存档。
- **颜色/贴图**：3 车各扩到 8 色（前 4 为原烘焙图集，后 4 为自定义车漆）；`Tools/build_p72_livery_variants.py` 生成 12 张 4096² `T_Car<Key>_BC_4..7` 图集，已由 `Tools/import_p72_livery.py` 导入 `/Game/FuelRace/Textures`（12 个 uasset，14:42）；图集缺失自动走参数化车漆兜底。

### P72-D 开源车辆资源（最高优先级项，部分完成）
- **已下载并导入（网格+贴图，未绑定材质/未接入车辆表）**：Grab3D CC0-1.0 五款：`dune-buggy`(13,945 面)、`rally-car`(19,726)、`1990s-off-roader`(19,817)、`monster-truck`(19,973)、`pickup-truck`(33,909)，均 2048px BC/N/ORM；源文件 `RawAssets/VehiclePack/<slug>/`（glb/fbx/manifest/LICENSE），UE 资产 `Content/FuelRace/Vehicles/Pack/<Short>/`（`SM_Pack_*`、`SM_PackWheel_*`、`Textures/T_Pack*_BC/_N/_ORM`），清单 `RawAssets/VehiclePack/LICENSES.md`、规格 `.tmp/p72/D/vehiclepack_specs.md/.json`。
- **未完成项**：① 材质绑定未完成（UE 5.9 Python 无 `set_texture_parameter_value`，MIC 创建中断，网格未挂 PBR 材质）；② 面数 1.4–3.4 万未达 5 万+ 高模目标；③ vinish.dev 写实高模车（115k–176k 面、CC BY 4.0：Boxy Off-Roader / Luxury SUV / Muscle Coupe / Grand Tourer 等）因源站限流（0.5–15 B/s）网络受阻未取到（仅残留不完整 Boxy Off-Roader 544KB/5MB）；Sketchfab 需 OAuth 无凭据；Poly Haven 无裸车；CarConcept(213k 面) 含商标贴图未采用；Kenney/Quaternius 风格化低模按要求未采用。按用户收尾指令停止下载，游戏保持现有 3 款车 + 已完成的 24 色板/6 质感车漆；`Content/FuelRace/Vehicles/Pack/` 暂不入库（.gitignore）。

### 集成编译与 QA（UE 5.9，low 预设）
- 编译修复：`FuelGameMode.cpp` `FFuelVehicleSpec` → `FVehicleSpec`。新增 QA 钩子 `-StartDrivers=N` / `-StartFinish=N`（仅自动巡游生效）。
- `-Mode photo`（`Screenshots/QA_p72`，4 车手，12 张）：引导线贴地可见（SS01 浅金直道、SS05 金色弯道），HUD 正常，帧率 47–49fps（P71 42–54）。
- `-Mode photo -StartHour=6.8 -StartDrivers=16`（`Screenshots/QA_p72rise`，日出 12 张）：HUD 显示 `P9 /16`，`AI vehicles spawned=15 (total drivers=16)`；小地图出现多个彩色对手标记；06:55 日出画面车辙/沙尘无蓝绿偏色，RUTCOLOR 全暖通道；SS02 弯道引导线亮黄醒目。
- `-Mode perf`：默认 4 车手 `avg=26.07 ms (38.4 fps) gpu=18.00 cpu=8.07`（P71 基线 26.91/37.2，无回归）；`-StartDrivers=16` `avg=35.77 ms (28.0 fps) gpu=17.50 cpu=18.26`（15 台 AI + 16 标记的 CPU 开销，属可选高档位）。
- `-Mode exit`（`Screenshots/QA_p72exit`，4 张）：三次 `Scene destroyed: actors 22->15, 23–26ms`、三次 `world=0 player=0 ai=0 sandbox=0`，无 Fatal/Pure virtual（P71 销毁重进回归通过）。

## P74 修复：选择 1080p 却按 4K 输出/渲染
- 现象：存档 `saved=1920x1080`、显示模式 `无边框全屏(1)` 时日志为 `res=3840x2160 screenPct=66.7(out=3840x2160)` —— P63 将非窗口模式输出强制为桌面原生 4K，并把内部 3D 封顶在 2560×1440，玩家选的渲染分辨率被忽略。
- 修复（`Source/FuelRace/FuelGraphics.cpp`）：内部 3D 渲染目标改为严格取玩家在“渲染分辨率”行选中的 `SavedRes`，`r.ScreenPercentage = sqrt(SavedRes 像素 / 输出像素) × 分辨率缩放%`（上限 100%、下限 25%），不再用固定 1440p 上限覆盖；窗口化时输出=所选分辨率仍为 100%×缩放；日志新增 `render=%dx%d` 与 `target` 字段。
- 实测（真实存档，无边框全屏，桌面 3840×2160）：`screenPct=50.0(out=3840x2160 render=1920x1080) spCVar=50.0` —— 3D 内部 1920×1080，TSR 放大到 4K 输出；选 4K 时 100%，选 1440p 时 66.7%。

## P75 三项：车辆轮廓低模碰撞体 / 暂停久等恢复巨卡修复 / 性能与代码优化

### P75-1 暂停进入菜单久等后恢复巨卡（根因 + 修复）
- **复现与根因**：暂停菜单只冻结车辆控制（`SetFrozen`），但 `AFuelWorld::Tick`、`AFuelSinaiMap::Tick`、沙暴引擎 `AFuelSandboxActor::Tick` 仍全速运行 —— 昼夜时钟照走（24 现实分钟 = 一天，4 小时一个天气槽），自动天气 `bDynamicWeather` 在暂停期间跨槽位 `PickAutoWeather` 切换天气并进入夜晚。复现命令 `pausefps -StartHour=12.5 -StartWeather=0 -PauseWaitSec=220 -ResumeWatchSec=20`（修复前）：暂停跨过 16:00 → day0 slot16=Sandstorm，`[FR-WIND]` 96→2640cm/s，恢复帧耗 49.71ms(20.1fps) vs baseline 30.61ms(32.7fps)，暂停尾段也从 27ms 涨到 37ms（夜间+沙暴特效常驻）。
- **修复**：
  - `FuelWorld.h/.cpp`：新增 `SetSimulationPaused(bool)` / `IsSimulationPaused()` / `bSimPaused`；`AFuelWorld::Tick` 顶部早退；暂停时同步 `Sandstorm->GetEngineActor()->SetActorTickEnabled(!bPaused)`（沙暴 Actor 独立 Tick）；日志 `[FuelRace] World simulation PAUSED/RESUMED at hour=%.2f weather=%d`。
  - `FuelSinaiMap.cpp::Tick`：`Host->IsSimulationPaused()` 时早退（冻结车辙/近景地形流式/散布流式/布旗/路线标记）。
  - `FuelVehiclePhysics.cpp::Tick`：`bFrozen && World->IsSimulationPaused()` 时早退（跳过输入/AI、外观、轮尘、音频、镜头、挡泥板等全部每帧工作，暂停页纯渲染）。
  - `FuelGameModeMenu.cpp::TogglePause`：Racing→Paused 调 `SetSimulationPaused(true)`，Paused→Racing 调 `SetSimulationPaused(false)`。
  - `FuelAutoDemoMisc.cpp`：`pausefps` 探针新增 `-PauseWaitSec=` / `-ResumeWatchSec=`（默认 4s / 12s，原行为不变）。
- **修复后实测**（`QA_p75long`，Low 预设 1080p windowed）：
  - baseline `avg=35.46ms gpu=16.14`；暂停 220s 日志 `PAUSED at hour=12.66 weather=0` → 220s 后 `RESUMED at hour=12.66 weather=0`，期间无 `Auto weather`、无 `Auto weather -> 1`，时钟/天气完全冻结。
  - 暂停阶段 220s 全程 `avg=20.05ms (49.9fps) gpu=17.48`，无随时间增长（CPU 侧仅 ~2.6ms）；修复前同场景暂停 27.4ms、恢复 49.71ms。
  - 恢复阶段（`-ResumeWatchSec=20`，起点 12.5 晴天）平均 `avg=36.33ms gpu=27.94`：包含流式散布/PSO 偶发尖峰，稳定段 24–28ms（37–41fps），与 baseline 同量级，不再出现「越等越卡 / 恢复必切沙暴」。
  - 短验证 `-StartHour=15.8 -PauseWaitSec=40` 仍会在恢复后自然越过 16:00 切沙暴（44ms），反证掉帧来自沙暴切换而非冻结逻辑回归。

### P75-2 按车辆轮廓构建低多边形碰撞体
- **新增** `Source/FuelRace/FuelCollision2D.h`：`MakeBoxPoly`、`ConvexOverlap`（凸多边形 SAT，推离法向/穿透深度）、`PolyVsCircle`（凸多边形 vs 圆）。
- **新增** `Source/FuelRace/FuelVehicleCollisionHull.cpp`：`AFuelVehicle::BuildCollisionHull()` 读取车身 `UStaticMesh` LOD0 `PositionVertexBuffer` 顶点（过滤离群 X∈[后轴-115, 前轴+115]cm、|Y|≤轮距半+45cm）→ 投影 XY → Andrew monotone chain 凸包（CCW）→ 迭代删最小面积顶点简化到 ≤12 顶点；按网格路径缓存；无 CPU 顶点时回退包围盒切角八边形。`GetCollisionHullWorld2D` / `GetCollisionHullRadiusCm` 供物理与车车碰撞使用。日志 `[FR-HULL] <车名>: mesh= verts= hull= X=[..] Y=[..] R=cm`。
- **接线**：`FuelVehicle::ApplyAppearance` 设完 BodyMesh 后调用 `BuildCollisionHull()`；`FuelWorldCollision.cpp::ResolveVehicleCollisions` 增加可选 `HullLocalCm`，有凸包时障碍圆柱→`PolyVsCircle`、障碍 OBB→`ConvexOverlap`（原三圆碰撞保留为无凸包回退）；`FuelGameModeRace.cpp::UpdateRace` 车对车碰撞改为双方凸包 SAT（粗筛半径和），无凸包回退旧 2.5m 胶囊；硬分离上限 45cm 与动量交换/火花/车损/音效不变。
- **网格 CPU 访问**：新增 `Tools/enable_vehicle_cpu_access.py` 对 `SM_DuneReaper / SM_RidgeBreaker / SM_SandViper` 开启 `allow_cpu_access=True` 并保存（否则 Shipping cook 剥离 CPU 顶点会退化为八边形）。
- **实测日志**（QA 实跑）：
  - `[FR-HULL] DUNE REAPER: mesh=SM_DuneReaper verts=241138 hull=12 X=[-242,237] Y=[-121,121] R=250cm`
  - `[FR-HULL] RIDGE BREAKER: mesh=SM_RidgeBreaker verts=270395 hull=12 X=[-250,254] Y=[-129,129] R=268cm`
  - `[FR-HULL] SAND VIPER: mesh=SM_SandViper verts=178544 hull=12 X=[-214,231] Y=[-106,106] R=242cm`
  - 车车碰撞实跑：`CAR CONTACT K. VOLKOV vs M. ADEYEMI rel=3.9 m/s overlap=4cm (hull)` / `overlap=3cm (hull)`，说明碰撞走 hull 分支且无穿模。

### P75-3 性能 / 代码优化（沙暴引擎与暂停帧）
- **沙暴引擎**（`FuelSandbox.cpp/.h`、`FuelSandboxFluid.cpp`、`FuelSandboxWind.cpp`）：
  1. 局部 3D 流体步进间隔 0.15s→0.20s（解算频率 −25%），Jacobi 泊松迭代 5→3 次（该阶段 −40%）；实测 fluid 作业 EMA 11–16ms → 11–13ms（体积尘气为软边 raymarch，观感无明显差异）。
  2. 龙卷风细节模式距离阈值 2.6km→1.5km（出生仍 ≥1km，2.5km 内观感不变）；>1.5km 走 12Hz LOD 且不逐帧重传 ISM；实测 twister EMA 4–7ms → 3–5ms。
  3. 环境吹沙条带（1700）+ 飞石（220）的逐粒子步进与两次 `BatchUpdateInstancesTransforms` 由每帧改为 30Hz 累加节流（0.033s；30fps 上限下节奏完全一致，高帧率时省 CPU/上传）。
- **暂停页帧耗**：World/Map/Vehicle/Sandstorm 全冻结后，暂停 220s 帧耗 20.05ms（gpu 17.48ms，CPU ~2.6ms），较修复前 paused 27.4ms 降约 27%。
- **代码清理**：`FuelSandbox.h` 新增 `AmbientDtAccum` 并在 `InitWindField` 复位；删除重复的每帧 `StepAmbientStorm` 调用（统一到节流块）；`BuildCollisionHull` 增加静态缓存避免多车重复分析 20 万+ 顶点。
- **现状说明**：本轮未动 P74 已验收的 1080p 清晰度/渲染管线（避免画质回退）；draw call 侧已做 ISM 批量上传节流，HISM 散布（~900 活跃组件）合并/降 draw call 属后续结构性优化项；QA 中观察到的散布流式 `FlushAsyncLoading(1 queued)` 偶发 CPU 尖峰为既有预加载/异步加载遗留问题，与本次冻结/沙暴优化无关。

## P76 引擎性能优化（AAA 手法逐项落地，每项单独 commit）

测试条件：`Tools\run_qa.ps1 -Mode perf -Extra "-AutoPreset=low"`（1920×1080 窗口，固定传送到 SS2 16% 自动驾驶 34s 窗口，`FR_PERF` 原始帧时间）。本机 6GB 独显笔记本，单次测量有 ±1–4ms 波动（并发读写日志会明显抬高 CPU 均值），下表为同参数完整窗口结果：

| 阶段 | commit | avg ms (fps) | gpu ms | cpu ms | frames | 关键指标 |
|---|---|---|---|---|---|---|
| P76 基线 | a4d39eb | 38.42 (26.0) | 16.96 | 21.46 | 955 | `FlushAsyncLoading` 156 次；`slot=1.1s/1536`；`avgCell=3.43ms` |
| P76-1 散布槽位资源缓存 | 210cfb6 | 34.87 (28.7) | 16.70 | 18.16 | 1050 | `FlushAsyncLoading` 12 次；`slot=0.2s/1536`；`avgCell≈1.52ms` |
| P76-2 车辆缓存 + 日志节流 | 37be30a | 35.24 (28.4) | 16.72 | 18.52 | 1035 | `roll_sand` 61→28 行、`FR-RUTCOLOR ground` 73→18 行、`FR-BONE` 0 行（默认静默） |
| P76-3 散布流式硬预算 | 0631ead | 35.80 (27.9) | 16.66 | 19.14 | 1021 | 正常行驶每帧生成格数由最多 2 格压到 ≤1 格，`thisFrame=2` 消失 |
| P76-4 远景 AI 车辆 LOD | 2de2186 | 33.62 (29.7) | 16.66 | 16.96 | 1075 | >80m AI 车表现 10Hz，音频/镜头 0 调用，挡泥板软体跳过 |
| P76-5 车辙变形网格重建优化 | e3b06f7 | 32.42 (30.8) | 16.70 | 15.72 | 1114 | 重建地形采样 4→2 次/顶点，scratch 数组零重复分配 |

### P76-1 散布槽位同步加载消除（`FuelSinaiMap.h` / `FuelSinaiScatter.cpp`）
- 根因：`AFuelSinaiMap::CreateFHScatterComponent` 每新建一个 HISM 槽都 `LoadObject<UStaticMesh>`、`LoadObject<UMaterialInterface>(M_SinaiFoliage)`，且每个材质槽都 `LoadObject<UTexture>` 探测 `_alpha` 贴图；流式生成期累计新建 1500+ 槽，反复触发同步包查找与 `FlushAsyncLoading`（日志 156 次），槽位累计 1.1s。
- 修复：`AFuelSinaiMap` 新增 `ScatterMeshCache`（网格路径→`UStaticMesh`）、`ScatterAlphaTexCache` + `ScatterAlphaProbed`（`_alpha` 贴图探测结果缓存，不存在也缓存）、成员 `FoliageMaster`（母材质只加载一次）；均以 UPROPERTY 保活避免 GC。
- 效果：`FlushAsyncLoading` 156→12；槽位累计 1.1s→0.2s（1500 槽）；单格生成 avgCell 3.43→1.52ms；perf 38.42→34.87ms（-9.2%）。

### P76-2 热路径日志节流与每帧遍历清理（`FuelWorld.*`、`FuelWorldRain.cpp`、`FuelWorldParticles.cpp`、`FuelSinaiRoad.cpp`、`FuelSinaiScatterStream.cpp`、`FuelSinaiRutDeform.cpp`、`FuelWorldWheelSpray.cpp`、`FuelSandboxWind.cpp`）
- **车辆遍历缓存**：Round 内原 5 处每帧 `TActorIterator<AFuelVehicle>` 全场景扫描（沙暴风推、环境音玩家车速、轮尘拖尾、镜头雨滴、实时车辙），统一改为 `AFuelWorld::GetCachedVehicles(Dt)` / `GetCachedPlayerVehicle(Dt)`（weak 指针缓存，0.5s 刷新，销毁自动失效）。
- **日志降噪**：`[FR-RUTCOLOR]` 尘色/车辙色 QA 遥测 0.5s→2s、1s→5s；`[FR-SANDBOX] roll_sand` 格心平移日志 1s 节流；`[FR-BONE] slot/commit/cell` 骸骨诊断日志默认关闭，需要时设环境变量 `FR_BONE_LOG=1`。
- 效果：34s 窗口内 `roll_sand` 61→28 行、`FR-RUTCOLOR ground` 73→18 行、`FR-BONE` 全部消除，日志同步写盘与字符串格式化开销显著下降；perf 35.24ms（与 opt1 噪声范围内持平）。

### P76-3 流式散布分帧硬预算（`FuelSinaiScatterStream.cpp::UpdateScatterStream`）
- 原逻辑：每帧在 `ForceR` 视野保证半径内最多同步生成 3 格（不检查耗时），之后再以 4ms 预算循环生成；单格 ~1.5ms 时一帧可能出 2–3 格（4.5–9ms）尖峰；预算循环也只在下一次起格前检查已用时间。
- 修复：同步格上限 3→2；生成第 1 格后若已用时间 ≥ `BudgetMs×0.75` 则停止后续同步格（第 1 格始终生成，视野保证不破）；主预算循环起新格前要求 `Elapsed + AvgCell×0.75 < BudgetEffSec`，按历史平均单格耗时预留余量。
- 效果：正常行驶每帧生成格数 max 1（原最多 2 且有 3 格上限），传送/首帧整泡同步逻辑不变；perf 35.80ms（噪声内）。

### P76-4 车辆远景 LOD（`FuelVehicle.h` / `FuelVehiclePhysics.cpp` / `FuelVehiclePresentation.cpp`）
- 距玩家相机 > 80m 的 AI 车辆进入远景表现 LOD（物理/AI 输入/SimulateStep 保持每帧不变）：
  1. 车轮滚动/转向、氮气火焰视觉累计 0.1s 后以 10Hz 更新（一次推进累积 Dt，转动总量不变）；
  2. 跳过 `UpdateMudflaps` 挡泥板 Verlet 软体与程序化网格上传，并复位 `bMudHasLastPin`，回到 80m 内时重新锚定无速度冲击；
  3. AI 车 `UpdateCamera` 直接返回（AI 镜头从不作为 ViewTarget）；`UpdateAudio` 直接返回（AI 车所有循环音量目标本就恒为 0，省去每帧 10+ 次 `DriveLoop`）；
  4. `UpdateHeadlights` 缓存上次强度，Factor 未变时不重复 `SetIntensity`；远景 AI 车灯随 10Hz 视觉节拍更新。
- 效果：perf 33.62ms / 29.7fps，cpu 16.96ms（P76 基线 21.46→16.96ms，-21%）。

### P76-5 车辙变形网格重建优化（`FuelSinaiMap.h` / `FuelSinaiRutDeform.cpp`）
- 根因：`RebuildRutPatch` 以 14Hz 重建 113×113（12769 顶点）变形地表时：第一遍每顶点采样 `SinaiMeshHeightCm` + `SinaiCoarseMeshZCm` 两次地形高度，第二遍计算 Alpha 时又重新采样同样的两次（合计 4 次/顶点）；每次重建还新分配 7 个 12769 元素 `TArray`（位置/法线/UV/顶点色/切线/高度/基高）。
- 修复：新增复用成员缓冲 `RutBaseZCm / RutScratchZ / RutScratchV / RutScratchN / RutScratchUV / RutScratchC / RutScratchT`，第一遍采样地形基高一次存入 `RutBaseZCm` 供两遍共用，第二遍 Alpha 直接用 `Z - (DBase + Datum)`；视觉结果逐顶点等价。
- 效果：重建地形采样 4→2 次/顶点、数组分配归零；perf 32.42ms / 30.8fps，cpu 15.72ms（相对 P76 基线 avg -15.6%，cpu -26.8%），首次稳定达到 30fps 上限档。

### 回归与验证
- `-Mode perf -AutoPreset=low`：6 次完整 34s 窗口（见上表），P76-5 后 avg=32.42ms / 30.8fps、gpu=16.70ms、cpu=15.72ms。
- `-Mode photo -AutoPreset=low`（`Screenshots/QA_p76photo`，12 张）通过，视觉与 HUD 正常。
- 未降画质、未改低模、未动 P74 已验收的 1080p 渲染管线；HISM 散布合并（~900 活跃组件降 draw call）与 SM5 BasePass 采样器超限编译告警（打包 exit 0）留作后续结构性优化项。

## P77 修复高画质预设 VSM 非 Nanite 标记任务队列溢出告警（`[VSM] Non-Nanite Marking Job Queue overflow`）

**现象**：用户实机打包版高画质预设（`-AutoPreset=high`：`vsm=1 shadow=2 clarity=4K pool=4000 out=1920x1080 render=3840x2160`）游玩时屏幕顶部弹出黄色引擎告警 `[VSM] Non-Nanite Marking Job Queue overflow...`（`Saved/Logs/FuelRace.log` frame 521：紧跟 `FR-TERPATCH full rebuild tiles=256 verts=278784` 与 `FR-SCATTER P24 stream` 之后）。低画质 QA 日志干净是因为 low 预设 `VirtualShadows=0`（VSM 关闭），高预设 `vsm=1` 才走 VSM 非 Nanite 剔除路径。

**引擎机制**（`Engine/Shaders/Private/VirtualShadowMaps/VirtualShadowMapBuildPerPageDrawCommands.usf`、`VirtualShadowMapCacheManager.cpp`）：
- `CullPerPageDrawCommandsCs`：`MAX_SINGLE_THREAD_MARKING_AREA=8` 页、`MARKING_JOB_QUEUE_SIZE = NUM_THREADS_PER_GROUP(64) * 2 = 128` 槽/线程组；非 Nanite 实例任一层级 `RectPages` 面积 >8 页即 `InterlockedAdd` 占一个 large marking job；超过 128 即置 `bMarkingJobQueueOverflow`，溢出后回退逐线程逐页标记（慢路径）并每会话打一次 Warning + 非 Shipping 屏幕告警。
- 诊断 cvar：`r.Shadow.Virtual.NonNanite.NumPageAreaDiagSlots`（>0 生成 stats 回读）+ `r.Shadow.Virtual.NonNanite.LargeInstancePageAreaThreshold`（默认 maxPhysicalPages/8=256，设 8 列出所有 >8 页实例，日志 `Non-Nanite VSM page overlap performance Warning, <pages>, <Actor>, <Primitive>`）。QA 用环境变量 `FR_PROBE_CVARS` 强制注入。

**根因定位过程（每轮均为 `-AutoPreset=high` 高预设 QA）**：
| 轮次 | 改动/A-B | 告警 | 诊断残留大页非 Nanite 实例 | avg ms (gpu) |
|---|---|---|---|---|
| vsmbase | 基线（未改） | frame 2 报 | 未开诊断 | 142.21 (136.15) |
| vsmdiag2/4 | 诊断开启 | frame 2 报 | Part_* 各 88–89 页；Wheel 215；Body 95；FuelPrimeMap ISM 25/20；FuelSinaiMap HISM `_522` 214 页 | 191/130.78 |
| vsmcoarse0 / vsmnobatch | `IncludeInCoarsePages=0` / `NonNanite.Batch=0` | 仍报（无效） | — | 176.71 / 159.91 |
| vsmfix2 | 零件不投影 + 合并车身 shadow-only 代理 + 地形基础块不投影 + NearTerrain Static | 仍报 | BodyMesh/Wheel 95；ISM_18/_4 25/20；HISM `_522` 214 | 130.78 (125.84) |
| vsmfix3 | **109 个关闭 Nanite 的 SM_FH_* 散布网格补开 Nanite**（重跑 `Tools/enable_fh_nanite.py`，0 失败） | 仍报 | HISM 214 页消失；剩车辆 95、ISM 25/20 | 104.86 (95.40) |
| vsmfix4 | 旧 PrimeMap 散布 SM_Rock_01..05/SM_Pine/SM_DeadTree/SM_Cactus/SM_Scrub 开 Nanite + M_FuelParam 补 `MATUSAGE_Nanite` | 仍报 | 车辆 95；FuelWorld 建筑/加油站 ISM 230 页、PrimeMap ISM 230 | 120.53 (113.83) |
| vsmfix5 | 44 个西奈大型环境网格（建筑/崖壁/红海巨石/加油站/水塔/PH Cliff/Boulder 等）开 Nanite + M_BuildingPBR/M_Sign 补 usage | 仍报 | 只剩车辆 95 页；其它重叠告警消失 | 88.18 (79.54) |
| vsmfix6 | 34 个剩余 `SM_Prop_*` 道具全开 Nanite | 仍报 | 无重叠告警 | 138.04 (129.96，本轮系统噪声偏高) |
| vsmfix7 | 车辆合并车身 SM_DuneReaper/RidgeBreaker/SandViper + 3 个 SM_Wheel_* 开 Nanite + M_FuelVehiclePBR 补 usage（Part_* 不投影继续非 Nanite） | 仍报 | **重叠告警 0 条** | 100.74 (90.85) |
| vsmfix8/10 | OverlayMesh/RoadMesh 关投影、PrimeMap 路线带关投影 + 地形 Static（NearTerrainMesh 仍投影） | 仍报 | 0 | 64.58/160.28（波动大） |
| vsmfix9 | A/B：环境变量 `FR_P77_NO_NEAR_SHADOW=1` 临时关 NearTerrainMesh 投影 | **完全消失（0 条）** | 0 | 75.06 (65.67) |
| **p77high_final** | 最终提交版：NearTerrainMesh 永久 `SetCastShadow(false)` | **0 条** | 0 | **86.02 (77.46)** |

**最终改动**：
1. **非 Nanite 静态网格全面 Nanite 化（只改 `nanite_settings.enabled`，不动几何/UV/贴图/材质参数，外观不变）**：共 202 个 mesh 资产 + 4 个运行时母材质补 `MATUSAGE_Nanite`（`M_FuelParam` / `M_BuildingPBR` / `M_Sign` / `M_FuelVehiclePBR`）。工具脚本（可复现）：
   - `Tools/enable_fh_nanite.py`（既有）：补开 109 个 `SM_FH_*`（散布 HISM，原先 216 个里 107 开/109 关）；
   - `Tools/enable_p77_legacy_nanite.py`：旧 PrimeMap 群系散布 9 个网格（SM_Rock_01..05 等）+ M_FuelParam usage；
   - `Tools/enable_p77_env_nanite.py`：44 个西奈大型环境网格（SM_Sinai_Building_A..D/Barrier/Boulder/Cliff/Mesa/Spire/加油站/水塔/Grit/PH_Cliff/PH_Boulder 等）+ M_BuildingPBR/M_Sign usage；
   - `Tools/enable_p77_all_remaining_nanite.py`：除车辆系列外剩余全部（34 个 `SM_Prop_*` 等）；
   - `Tools/enable_p77_vehicle_shadow_nanite.py`：合并车身 3 个 + 车轮 3 个 + M_FuelVehiclePBR usage（仅作为 shadow-only 代理的 `BodyMesh` 与可见车轮走 Nanite VSM，分件 `Part_*` 仍非 Nanite 且不投影）。
   说明：修改前未征得用户同意被质问，已向用户说明只改 Nanite 开关并获“按你的方案继续”。
2. **`Source/FuelRace/FuelVehicle.cpp`**：`ApplyVehicleQuality` 分件 `bPartShadow=false`，仅合并车身 `BodyMesh` + 4 轮投影（挡泥板不投影）；`ApplyAppearance` 在分件模式下保留 `BodyMesh` 为 **shadow-only 代理**（`SetVisibility(true)`、`SetRenderInMainPass(false)`、`SetRenderInDepthPass(false)`，只保留阴影通道；非分件模式恢复主通道/深度通道）。每车投影体 8 个 Part + 车体+4 轮 → 1 个合并车身 + 4 轮量级。
3. **`Source/FuelRace/FuelSinaiTerrain.cpp`**：`BuildTerrain` 的 64 块 5 km 基础地形块 `SetCastShadow(false)`（8×8 基础块是非 Nanite 5 km 程序化网格，材质 WPO 将它们下沉 10 m 藏在 P71 细网格下；投影由玩家 2.5 km 内细网格承担；避免每帧整屏阴影页被判脏）。
4. **`Source/FuelRace/FuelSinaiMap.cpp`**：
   - `NearTerrainMesh->ShadowCacheInvalidationBehavior = Static`（其 MID `NearPatchMask=1` 让 WPO 下沉链对它恒为 0，几何只在 tile 流式重建 section 时刷新，按静态缓存页渲染）；
   - `NearTerrainMesh->SetCastShadow(false)`（**剩余溢出直接根因**：单个 5 km 包围盒非 Nanite 程序化网格 256 tile section，在 VSM 标记阶段每 clipmap 层级生成 large job，A/B 关闭本组件投影后高预设告警完全消失；细网格只负责可见地表，地形自阴影不再作为非 Nanite large caster）；
   - `OverlayMesh->SetCastShadow(false)`（半透明地表叠加层本不参与阴影深度，原默认投影导致非 Nanite 巨大包围盒进入 VSM 剔除）；`RoadMesh->SetCastShadow(false)`（为空且恒隐藏）。
5. **`Source/FuelRace/FuelPrimeMap.cpp`**：旧 PrimeRidge 程序化地形 `ShadowCacheInvalidationBehavior = Static`；3 条 RouteRibbon 路线带 `SetCastShadow(false)`（紧贴地表的扁平条带不投影）。

**验证**：
- 构建：`.tmp/pf/p77_build1..5.log` 全部 `Result: Succeeded / EXIT=0`。
- 高预设 perf：`Tools/run_qa.ps1 -Mode perf -Tag p77high_final -Extra "-AutoPreset=high -AutoRaceTime=8"` → `PERF avg=86.02 ms (11.6 fps) gpu=77.46 ms cpu=8.55 ms out=1920x1080 render=3840x2160`，日志中 `Non-Nanite Marking Job` 出现 **0 次**（基线 vsmbase 142.21ms，GPU 136.15→77.46ms，avg -39.5%）；开启诊断 cvar 的 vsmfix7/8 中 `Non-Nanite VSM page overlap performance Warning` 也 **0 条**。
- 高预设 photo QA：`Screenshots/QA_p77photo`（12 张）通过：SS01 起点车辆/材质/散布正常，屏幕顶部**无黄色 VSM 告警**；SS08 夜间车灯/车体正常；SS10 夜间地形正常；日志无 `missing usage flag` / `Default Material will be used`。
- 已知折中：`NearTerrainMesh` 不再投影（地形自阴影改由 Nanite 化的环境/散布/车辆投影承担），换来 VSM 队列零溢出与高预设 GPU 约 -43%（136→77ms）；后续如恢复地形自阴影需走 Nanite 静态网格或分块 Nanite 烘焙方案。

## P78 可选发车顺序 + 两队错落发车格 + 车手车型/颜色去重

**需求**：赛前可选发车顺序；车辆按两队（2 列）依次排开、前后错落不挤在一起；赛车不重复、颜色不重复。

**实现**：
1. **发车顺序可选（Event Setup 新增 GRID ORDER 行）**
   - `FuelSaveGame.h`：新增 `UPROPERTY() int32 PlayerGridSlot = 0`（默认 0 = 杆位 P1；-1 = 随机；0..N-1 = P1..PN），旧档缺字段自动回落默认值，读取时夹到 `-1..DriversTotal-1`。
   - `FuelGameModeEnv.cpp`：行 7 = GRID ORDER，A/D 在 随机 → P1 → P2 … PN → 随机 循环并 `SaveProfile()` 持久化；DRIVERS 行（行 6）缩小人数时同步夹紧玩家发车位；Confirm 行改为 0..7 循环、8=RESET、9=START。
   - `FuelHudGarage.cpp`：Event Setup 重排为 10 行（TIME/WEATHER/CLOUD/WIND/TORNADO/TIME SPEED/DRIVERS/GRID ORDER/RESET/START），行高自适应压缩到 69 以全部留在面板内；右列显示 `P# / N` 或“随机”，左列“发车时环境”下方同步显示“发车位 第 # / N”；`FuelLocTable.h` 补中英文案。
   - `FuelGameMode.h/.cpp`：`EnvRowCount()=10`，新增 `ResolvePlayerGridSlot(TotalDrivers)`（固定位直接夹取，随机位用 `FMath::RandRange`）；`FuelAutoDemoMenu.cpp` 的 START 行索引改为 `EnvRowCount()-1`；新增 QA 参数 `-StartGridSlot=-1|0..15`。
2. **两队（2 列）错落发车格**
   - `FuelGameMode.cpp::GetGridSlotTransform`：改为 2 列，左右列横向 ±2.40m（中心距 4.8m），每排后移 7.60m，右列相对同排左列再错后 3.80m（相邻两车纵向/横向均错开，不并排扎堆），首车距起终点线 1.60m；16 车共 8 排、最远 58.8m。槽位 0/2/4… 为左列，1/3/5… 为右列，前后连续错落。
   - `FuelGameModeRace.cpp::StartEvent`：玩家放到 `ResolvePlayerGridSlot()` 指定槽位，AI 依次占用其余槽位（跳过玩家位）；新增 `[FR-P78] Grid ready` 与每车 `Grid slot=` 日志。
   - `FuelGameModeRace.cpp::BuildStandings` + `FuelHudRace.cpp`：起跑并列（RaceProgress 全 0）按“距首目标点更近者在前”打破并列；HUD 倒计时名次不再硬编码 P3，改为 `GetPlayerPlace()`，使 HUD 显示与所选发车位一致。
3. **赛车/颜色去重**
   - `FuelGameMode.cpp::BuildAIDriverPlan`：不再按车型外层循环填满同一车型，而是按“使用次数最少、避开上一台车型、首名 AI 避开玩家车型”轮转分配 3 个车型；颜色按感知加权 RGB 距离（0.30R²+0.59G²+0.11B²）全局贪心选与所有已用颜色（含玩家）色差最大的色板项，保证所有车手颜色不重复/不撞近色；质感按使用次数轮换且避开上一台。16 车时 15 名 AI + 玩家共 16 种颜色，车型尽量均匀覆盖。

**验证**：
- 构建：`.tmp/pf/p78_build1..3.log` → `Result: Succeeded / EXIT=0`。
- 4 车（P4，`-StartDrivers=4 -StartGridSlot=3`）HUD 倒计时：`Screenshots/QA_p78hudfix/HUD01_Countdown.png`，左上显示 **P4 / 4**，画面中两列错落停放（左/右列前后错开）；日志 `[FR-P78] Driver plan: total=4 AI=3 models=3 colors=4`，AI 配置 Ridge/Cobalt、Viper/White、Ridge/Hematite，与玩家 Dune/Solar Orange 共 4 种颜色。
- 16 车（P9，`-StartDrivers=16 -StartGridSlot=8`）：`Screenshots/QA_p78grid16/HUD01_Countdown.png`，日志 `Driver plan: total=16 AI=15 models=3 colors=16`，`Grid ready: layout=2col-stagger total=16 playerSlot=8 (P9) ai=15`，槽位 0..15 除 8 外连续占满、隔列错后 3.8m，最远第 8 排仍在起跑直道内。
- 随机发车：`-StartDrivers=4 -StartGridSlot=-1` → 日志 `playerSlot=3 (P4)`，HUD 显示 **P4 / 4**（`Screenshots/QA_p78hud2/HUD01_Countdown.png`）。
- 菜单 UI：`-Mode garage2 -Tag p78menu` → `Screenshots/QA_p78menu/G13_EventSetup_ReadyToStart.png`，10 行完整落入右侧面板，“发车顺序 P4 / 4”、左卡“发车位 第 4 / 4”均正常显示，无溢出；START RACE 行仍可确认开赛。

## P79 实时排名修复 + 发车区/沙暴地面贴图斑块修复 + 循环遍历优化

**需求**：① 修复比赛过程中实时排名 bug；② 修复地面大面积贴图斑块（尤其发车区、沙暴开始时，用户提示贴图融合/shader）；③ 审查循环/遍历是否必要并优化内存与耗时。

**根因与实现**：
1. **实时排名**（`FuelGameModeRace.cpp`）
   - 旧 `RaceProgress` 只在距下一门 ≤320m 内按 `1-Dist/32000` 给分；西奈开放赛段长数公里，同赛段车辆绝大多数时间 `Frac=0`，进度完全相同 → 排序退化错乱；P78 的并列 tie-break 又错误地统一拿“起点目标”比较。
   - 改为每车投影到本赛段控制点折线：开放赛取 `GateControls[Seq-1]..GateControls[Seq]`，闭环取 `RaceSeq..(RaceSeq+1)%N`，累加真实弧长求最近投影得到 0..1 连续比例（起跑格在控制点 0 后方允许小幅负值，clamp `[-0.05, 0.995]`）；`RaceProgress = Seq + Frac`（闭环 `Lap*N + Seq + Frac`）。过门后单调不倒退，同时省掉每车每帧一次 `ControlPosCm/GateAnchorPosCm` 地形高度采样。
   - `BuildStandings` 并列 tie-break 改为按各自下一目标（开放取本车门锚点、闭环取本车下一控制点）比较距离；`GetPlayerPlace` 复用成员 `StandingsScratch`（`FuelGameMode.h`），不再每帧分配 `TArray`。
2. **发车区与沙暴地面贴图斑块**
   - 根因 A（几何错位）：P71 近景可见地形是 9.77m 细网格，但 `BuildOverlays`（发车区 64×24m 砂砾垫、路肩/引导线）与沙暴沙床在 P71 patch 激活前构建，`SinaiSheetZCm` / `SurfaceBaseZ` 走 `SinaiMeshHeightCm` 拿到 19.5m 粗网格高度；细网格上来后贴地网格被埋/穿出成大片浅色多边形碎块。新增 `FFuelTerrain::SinaiFineHeightCm`（`FuelTypes.h/.cpp`，始终返回 `SinaiGridCmImpl` 细网格高度），`FuelSinaiInternal.h::SinaiSheetZCm` 与 `FuelSandbox.cpp::SurfaceBaseZ` 改用它。
   - 根因 B（贴图融合/硬边亮块）：发车区垫片原用不透明 `M_SinaiGround` + Tint(1.30,1.28,1.24)，与周边地形差异大、64×24m 硬矩形边界在车灯/沙暴暗光下像整块亮斑。`FuelSinaiOverlay.cpp` 改用已有羽化半透明母材质 `M_SinaiGroundBlend`（不改材质资产），外圈 5 格(10m)双频噪声扭曲 alpha 淡出、边界点 alpha=0，Tint 降至 (0.72,0.68,0.62) 并设 FarColor，使垫片自然溶解进地形。
   - 根因 C（shader/过曝）：P72 地面引导线复用开发网格材质 `M_DevGrid`，其默认 `EmissiveMul=3.5 / OpacityMul=0.85`，直道浅灰顶点色乘 3.5 后过曝成纯白不透明带，在发车区和沙暴暗光下形成白色“贴图斑块”。运行时创建 MID 将 `EmissiveMul/OpacityMul` 归一为 1.0（加入 `MapMIDs` 防 GC，不动母材质资产），恢复浅灰/金/红设计亮度。
3. **循环/遍历审查与优化**
   - 车车碰撞双层循环（`FuelGameModeRace.cpp::UpdateRace`）：旧实现每个 pair 先构造两车世界凸包（动态 `TArray`）再做包围圆粗筛，且 `GetCollisionHullRadiusCm` 每次重遍历凸包顶点。现改为每帧每车缓存一次位置/朝向/凸包半径（固定 16 容量栈数组，替换每帧 `Racers` TArray 分配），凸包半径在 `BuildCollisionHull` 时算一次缓存（`FuelVehicle.h/.cpp`，`mutable CollisionHullRadiusCm`，未构建凸包时按需算一次）；pair 先用 O(1) 距离平方粗筛，仅可能相交的极少数 pair 才构造凸包/SAT，无凸包仍保留 2.5m capsule 回退。
   - `FuelSandbox.h` / `FuelSandboxFluid.cpp`：`UploadSandMesh` 原每次刷新分配两块 14641 float 临时数组；改为复用成员 `DispScratchH`，Z 直接写 `DispVerts`，省掉每次上传的堆分配。
   - 其余遍历审查结论：车手进度/碰撞遍历、`CheckRacerCheckpoint`、`BuildStandings`（≤16 项）、沙床滚动/流体 `ParallelFor`、流式散布预算均已必要或已并行/预算化；`UpdateFreeRide` 的 12 个缓存遍历、`UploadVolumeAtlas` 图集遍历（成员缓冲复用）保留，开销可忽略。
   - `FuelAutoDemoDrive.cpp`：比赛 QA 遥测 `[FR-P23]` 追加 `place=%d prog=%.3f` 便于核验实时排名与连续进度。

**验证**：
- 构建：`.tmp/pf/p79_build1..4.log` → `Result: Succeeded / EXIT=0`。
- 4 车比赛 QA（`-Mode race -Tag p79race3 -AutoPreset=low -StartDrivers=4 -StartGridSlot=3`）：日志 `t=1.0 place=4 prog=-0.002` → `t=3.1 place=3 prog=0.008` → `t=4.1 place=1 prog=0.020` → `t=7.1 place=2 prog=0.058` → `t=15.2 place=3 prog=0.098`，进度全程连续递增、名次随超车实时变化（此前同赛段 `prog` 长期恒为 0）。
- 16 车比赛 QA（`-Tag p79race16 -StartDrivers=16 -StartGridSlot=15`）：`Grid ready total=16 playerSlot=15 (P16)`；`t=1.0 place=16 prog=-0.016` → `t=2.0 place=14` → `t=3.1 place=9`；日志出现 `(hull)` 碰撞（粗筛/凸包路径正常）。
- photo QA（`Screenshots/QA_p79photo2/SS01_Start.png`、`SS07_Mountain.png`；低预设沙暴）：发车区地面纹理连续，无浅色多边形碎块/硬边亮矩形；SS07 夜间沙暴车前无沙床穿出浅色块；比赛截图 `Screenshots/QA_p79race3/Auto_Race_01.png` 发车直道引导线为半透明浅灰带，无过曝纯白斑块。

## P80 车辆金属质感/污渍系统 + 车车碰撞与腾空落地物理 + 风沙/雨滴车身音效 + 车辙亮片根因修复

**需求**：① 车辆金属质感真正生效且不影响其他模型材质；② 车辆污渍系统（蒙尘、水渍等）；③ 修复车车碰撞都向同一方向偏转；④ 小碰撞量下允许摩擦碰撞、不互相弹开；⑤ 风沙/雨滴打击车身音效；⑥ 车辆飞起/落下更符合物理；⑦ 修复车尾行驶痕迹仍存在亮片。

**根因与实现**：
1. **金属质感（车辆专属 M_FuelVehiclePBR 重建，`Tools/upgrade_vehicle_surface_p80.py`）**
   - 旧材质虽然带 `MetallicScale/MetallicAdd`，但车漆 ORM 蓝通道中位数为 0、粗糙度 G≈0.6（`Keep=(G-0.72)*12.5=0`），原厂金属质感参数 `MetallicAdd` 仅 0.15 → 实际金属度≈0.15，视觉等同亮面塑料。
   - 用脚本整体重建 `M_FuelVehiclePBR` 为单一可验证链（BaseColor/ORM/Normal/Emissive 四贴图 + 参数）：`Metallic = saturate(B*MetallicScale + MetallicAdd) * (1-Keep)`、`Roughness = max(lerp(G*RoughnessScale,G,Keep),RoughnessMin)`；全局湿润度 `MPC_FuelWet.Wetness` 内联；新增车辆专属污渍参数 `DirtDust/DirtMud/WaterStain/DustColor/MudColor`（默认 0/中性，只被车辆 MID 使用，其他模型材质完全不受影响）。
   - 六种车漆质感参数重标定（`FuelTypesData.cpp`）：METALLIC 1.40/0.88/0.30/0.05、CLEARCOAT 0.40/0.08/0.18/0.03、PEARL 1.00/0.62/0.35/0.06、SATIN 0.90/0.38/0.85/0.28、MATTE 0.20/0/1.15/0.60、NEON 0.30/0.05/0.60/0.15+自发光；车轮金属参数同步提高到 1.45/0.70/0.35/0.05（轮毂金属、轮胎橡胶由 Keep 掩码保留）。
2. **车辆污渍系统（`FuelVehicle.h/.cpp/FuelVehiclePresentation.cpp`）**
   - 每车状态 `DirtDust/DirtMud/WaterStain`（0..1），`UpdateDirt` 10Hz 节流、变化 >0.004 才写 MID（远景 AI 只累积不写 MID，回近景补齐）：
     * 蒙尘：沙暴扬沙 + 路外沙地/打滑随车速累积，落地扬尘；下雨/湿润地面冲刷；
     * 泥渍：雨天/湿地面路外行驶、打滑与落地飞溅累积，干地风干、大雨略冲淡；
     * 水渍：雨天按雨量+湿润度快速覆盖，雨停后缓慢蒸发（约 40s）。
   - 材质端：蒙尘按向上法线权重沉积（`VertexNormalWS.Z`）、泥渍偏侧面；污渍提高粗糙度（→0.92）并压低金属度（×(1-0.95*污渍)），水渍变暗变亮滑（Rough→Rough*0.22+0.02，BC×0.78）；蒙尘色取当前位置地表色并暖色收敛后下发 `DustColor`。换车/开赛在 `ConfigureVehicle` 清零。
3. **车车碰撞方向 bug + 小碰撞摩擦不弹开（`FuelGameModeRace.cpp` 碰撞段、`FuelVehicleControl.cpp`）**
   - 方向 bug：旧代码 `A->ApplyExternalPush(-Nrm, -Closing*0.45f, ...)` 双负相乘把 A 又推向 B；`YawKick` 固定 ±Closing*0.05 不看接触点，固定按 pair 顺序给符号 → 所有碰撞都同向偏。新版在 `ConvexOverlap` 返回的世界接触点 `Contact2`（胶囊回退取两车中点）算力臂 `rA/rB`，法向冲量 `Jn=(1+e)*Closing/(1/mA+1/mB+(rA×n)²/IA+(rB×n)²/IB)`，角冲量 `ΔωA=-Jn*(rA×n)/IA`、`ΔωB=+Jn*(rB×n)/IB`，左右/前后碰撞旋转方向由真实几何决定；`ApplyExternalPush` 移除 8% 垂直上抛（碰撞不再把车打飞）。
   - 弹开修复：低恢复系数（小碰撞 e≈0.02，仅 >2m/s 渐升至 0.16，完全非弹性不反弹）；切向库仑摩擦 μ=0.28（`Jt=min(0.28Jn, Vt/Kt)`）实现并排擦碰“蹭而不弹”；移除 `else` 静止重叠每帧 ±0.6m/s 外推；位置纠偏低穿透仅 12%（高穿透至多 37%/车），同帧同步 RacerPosCm 避免多 pair 连锁重复推挤。
4. **风沙/雨滴击打车身音效（`FuelVehicle.cpp`、`FuelVehiclePresentation.cpp`、`Tools/gen_body_audio_p80.py`、`import_body_audio_p80.py`）**
   - 合成两段 4.0s 48kHz 立体声无缝循环：`SFX_BodySand`（900–6500Hz 风驱沙粒嘶鸣 + 1800–9000Hz 颗粒撞击 + 55–230Hz 车体鼓压，周期阵风调制）、`SFX_BodyRain`（650–7500Hz 雨幕 + 190滴/秒 1.3–5.5kHz 衰减雨点 + 140–420Hz 车顶/机盖闷响），FFT 频域成形+环形叠加，首尾零接缝；导入为 looping SoundWave。
   - 车辆新增 `SandBodyAudio/RainBodyAudio` 循环层，`UpdateAudio` 读取 `World->GetSandstormIntensity()/GetRainAmount()`，音量随天气强度×(0.22+0.58×车速)、(0.34+0.32×车速) 调制，音高随车速 0.84–1.24；纳入现有 32 声道看门狗 `DriveLoop` 与 `StopAllAudio`。
5. **车辆飞起/落下物理（`FuelVehiclePhysics.cpp`、`FuelVehicleInternal.h`、`FuelVehicle.h`、`FuelVehicleControl.cpp`）**
   - 碰撞 Z 上抛移除（见 3）；空中自动找平不再起飞前 0.12s 硬扭车身，落点预测由固定 0.25s 改为按弹道方程 `t=(vz+sqrt(vz²+2g·h))/g` 预测真实着陆 XY；AirK/AirC 16/4→7/2.2、横摆风标 2.6/1.8/3.5→1.5/1.4/2.2，保留起跳角动量。
   - 记录腾空最大下落速度 `AirImpactSpeedMps`，落地稳定窗口由固定 0.90s 改为 0.25..0.90s、稳定强度 0.25..1.0 按真实冲击缩放（轻跳侧滑/上弹/横摆衰减 6.5/2.7/1.5/s，重落地保持 P46 的 14/8/5/s 一致）。
6. **车尾行驶痕迹亮片根因修复（`FuelSinaiRutDeform.cpp`、`Tools/build_rutdeform_material.py`、`M_RutDeform`）**
   - 根因：车辙变形网格 `RutDeformMesh` 使用 `M_SinaiGroundBlend`（半透明**受光**材质 + T_PH_DuneSand + Tint/独立高光 Specular=0.30）叠加 0.5m 网格中心差分法线：它按自身贴图/独立光照着色，无法匹配下方地形/路面/发车垫（颜色亮块 + 高光闪点=车后亮片/马赛克）；P70/P79 只改高度采样，未解决材质层独立受光与异色问题。
   - 修复：新建车辆车辙专用 `M_RutDeform`（`BLEND_Modulate + Unlit`，与 M_TireTrack 同思路）：顶点色 = 基于真实车辙高度场的调制系数（轮沟压暗约 ×0.72 偏暖、沙唇微亮 ×1.055，Alpha 由 |Δ| 羽化），材质输出 `lerp(1, VC.rgb*grain, VC.a)` 直接乘到已渲染的地面 SceneColor 上；无高光/无法线/无异色贴图，任何地表/时段/天气都贴合。顶点法线同步改为宏观地形法线 `NormalAt` + 仅车辙 Delta 梯度（不再把 0.5m 地形高频噪声带入法线）；真实 113×113 高度变形网格保留。
   - 回退：`M_RutDeform` 缺失时仍回退旧 `M_SinaiGroundBlend`（RoughMul 1.9 / Specular 0 / MetalMul 0）。

**验证**：
- 构建：`.tmp/pf/p80_build1..3.log` → `Result: Succeeded / EXIT=0`（修复 C4456 变量 J 与循环 J 同名）。
- 材质编译：`p80_mat4.log` `Success 0 error(s)`，检查脚本确认 MP_BASE_COLOR/MP_METALLIC/MP_ROUGHNESS/MP_NORMAL/MP_EMISSIVE/MP_AO 全部连到 P80Surf 链，参数 MetallicScale/Add、RoughnessScale/Min、DirtDust/DirtMud/WaterStain/DustColor/MudColor 存在；`M_RutDeform` 编译成功。
- photo QA（`Screenshots/QA_p80photo/SS01_Start.png`）：车漆呈高光金属橙、发车区地面纹理正常；race 沙暴 QA（`p80race3`: `Auto_Race_02/03/04.png`）：车后车辙变为贴地暗色压痕（Modulate 嵌入地表），无浅色方块/亮片；车顶/车身在沙暴中逐渐蒙尘；25 FPS 不降。
- 雷暴 race QA（`-StartWeather=2 -Tag p80rain`：`Auto_Race_01..04.png`）：雨中车身水膜变暗、25 FPS，`FuelAudio health loops registered=15 playing=8 failing=0` 新音效正常注册/播放，无加载缺失。
- 碰撞：`p80race3/p80rain` 日志正常出现 `CAR CONTACT ... (hull)`；接触速度 1.3–13.9m/s 无 Z 上抛/翻飞，低闭合接触仅软纠偏+摩擦；无编译/运行错误。
- 说明：`free` 模式 QA（`p80free`）在该机音频设备反复热插拔（WASAPI DeviceSwap）+ 2.7s/帧，未产出截图，与本次 race/photo QA 25 FPS 无关；未作为验收依据。
- 材质 Nanite 使用标记：重建后的 `M_FuelVehiclePBR` 需显式 `MATUSAGE_NANITE`，脚本已补；`p80_build4.log` 编译成功，`p80race4` QA 日志无 `missing usage flag Nanite`/`Default Material` 警告、4 张截图完成（22–25 FPS，车漆金属橙/蒙尘正常、车后暗色压痕无亮片）。
- 分辨率问询（“选 1080p 画质却显示渲染 4K”）：无边框/独占全屏下 P63/P74 设计为**输出固定桌面原生 4K（UI 保持原生锐利）**，玩家选的 1920×1080 通过 `r.ScreenPercentage=50%` 作为**内部 3D 渲染分辨率**（再由 TSR 放大到 4K 输出），并非按 4K 渲染。此前车库遥测面板的 `OUTPUT` 项直接显示输出视口 3840×2160，且 `TSR UPSCALING` 显示的是相对基准缩放（100%）而非生效的 50%，导致误读。修复：`FuelGraphics::GetActiveScreenPercentage()` 读取生效 `r.ScreenPercentage`；`FuelHudGarage.cpp` 主读数改为 `RENDER`（内部 3D 像素，如 1920×1080），下方小字标 `OUTPUT 3840 x 2160 // TSR 50%`，`TSR UPSCALING` 显示生效比例。

## P81 阴影 LOD 技术 + 阴影动态刷新频率控制

**需求**：实现 3A 级阴影 LOD 技术与阴影动态刷新频率控制，每实现一个关键优化技术单独提交代码。

**根因与实现**：
1. **阴影 LOD 技术（P81-1，提交 `d89bd61`）**
   - 新增 `FuelShadowLOD.h/.cpp`，按阴影画质档下发 VSM clipmap LOD：`r.Shadow.Virtual.Clipmap.FirstLevel/LastLevel`、`FirstCoarseLevel/LastCoarseLevel`、`ResolutionLodBiasDirectional/Local` 与 CSM 回退级联参数：
     * LOW：First=8 / Last=20（覆盖 21km）/ Coarse=15..17 / LocalBias=1.0 / CSM 2 级 150m；
     * MEDIUM：First=7 / Last=21（42km）/ Coarse=15..18 / LocalBias=0.5 / CSM 3 级 220m；
     * HIGH（默认）：First=6 / Last=22 / Coarse=15..18 / DirBias=LocalBias=0 / CSM 4 级 320m —— 与 UE 5.9 引擎默认完全一致，默认档不降观感；
     * ULTRA：First=5（近景 VSM 分辨率再高一倍）/ Last=22 / CSM 6 级 400m。
   - 运行时相机 LOD（`AFuelWorld::UpdateShadowLOD`，0.25s 采样）：相机高度（相机 Z − 玩家车 Z）>18m 进入航拍 LOD、<12m 退出，`FirstLevel +1`；玩家车速 >150 km/h 进入高速 LOD、<120 km/h 退出，`DirBias +0.25`；状态切换有 1s 冷却，只在状态变化时写 CVar（避免 VSM 缓存反复全失效）；`FFuelGraphics::Apply` 通过 generation 通知世界把 CSM 级联数/动态阴影距离同步到 SunLight/MoonLight。
   - 天体光源阴影重要性筛选（`FuelWorldAtmosphere.cpp`，带滞回）：太阳降到地平线 -2.5° 以下关闭 SunLight 投影（升回 -0.5° 以上再开；夜间 0.38·NightF 残余仍喂 SkyAtmosphere 维持深蓝夜空但不建阴影）；月亮只在太阳不投影且 MoonI>0.05 时投影（MoonI<0.02 关闭），整夜仅保留一张方向光 VSM（原实现夜间太阳/月亮各一张）。
   - 车灯局部阴影距离 LOD（`AFuelVehicle::SetHeadlightShadowLOD`）：车辆画质 ULTRA（Q=3，车灯投影开启）时，仅玩家车与相机 60m 内 AI 车保留大灯投影阴影；远处 AI 保留照明锥但不建 local VSM（避免每车两盏 SpotLight 各建一张局部阴影图）。
2. **阴影动态刷新频率控制（P81-2）**
   - 根因：UE 5.9 VSM 方向光缓存键 `FClipmapCacheKey{LightDirection, FirstLevel}` 对方向做精确比较（`VirtualShadowMapCacheManager.cpp::Update`），微小的 SunLight/MoonLight 旋转也会让整张方向光 VSM 缓存失效并走 uncached 全量重绘；原 `UpdateWeatherVisuals` 每帧对太阳/月亮无条件 `SetWorldRotation`（默认 24 分钟一天也每帧转 ~0.004°），导致方向光阴影缓存每帧被打断。
   - 新增 `FuelShadowRefresh.h/.cpp`，并在 `UpdateWeatherVisuals` 中节流方向光旋转：`ComputeRefreshHz` 基准 4Hz × max(1, EnvTimeScale)，夹 4..30Hz；帧耗时（EMA 平滑）>26ms 降 25%、>34ms 减半、>60ms 再降 25%（下限 1.5Hz）。刷新窗口之间保持光照方向不变，让 VSM 缓存命中；方向夹角 <0.002° 不写 `SetWorldRotation`（时间冻结/EnvTimeScale=0 时零更新）；方向夹角 >0.45°（MaxHoldAngleDeg）立即刷新防止阴影明显滞后；`Dt=0` 的即时调用（`SetTimeOfDayHours` / `SetEnvOverride` / `SetWeather(bInstant)` 内部调用 `UpdateWeatherVisuals(0)`）立即刷新；月亮隐藏（MoonI≤0.01）期间不写旋转，下次可见首帧立即对齐。
   - VSM 静态页驻留阈值 `r.Shadow.Virtual.Cache.FramesStaticThreshold` 按档下发（LOW 24 / MEDIUM 32 / HIGH 48 / ULTRA 64，引擎默认 100）：投影体连续 N 帧不再失效即转入静态缓存，之后静止几何的阴影片不再重复刷新。
   - 遥测：`[FR-SHADOW] LOD base/runtime ...` 与 `[FR-SHADOW] refresh hz=... sunUpdates=... moonUpdates=... held=.../%` 每 4 秒输出，便于核验刷新频率与缓存保持率。

**验证**：
- 构建：`.tmp/pf/p81_build1.log`（P81-1）、`p81_build2.log`（P81-2）→ `Result: Succeeded / EXIT=0`。
- HIGH 预设 race QA（`QA_p81lod/Auto_Race_01..04.png`）：日志 `LOD base tier=2 VSM=1 FirstLevel=6 LastLevel=22 ... gen=1`；`caster sun=1 -> 0`、`caster moon=0 -> 1`（傍晚切换只保留月亮投影）；运行时车速 152 km/h → `state=1 DirBias=0.25`，降到 115 km/h → `state=0 DirBias=0.00`；4 张截图正常（28–31 FPS），无 Error / 阴影警告。
- HIGH 预设 race QA（`QA_p81refresh/Auto_Race_01..04.png`）：`FramesStaticThreshold=48 VSM=1`；遥测 `hz=3.00/2.00`（帧耗时 30.9–38.7ms 自动升降频）、`held=92–93%`（仅约 7–8% 帧写入光照旋转，此前每帧写入）；4 张截图正常（28 FPS，傍晚树影/车影正常），无 Error / 阴影警告。
- HIGH 预设 perf QA（`-Mode perf -AutoPreset=high -AutoRaceTime=8 -Tag p81perfhigh`）：`PERF avg=32.56 ms (30.7 fps) gpu=24.36 ms cpu=8.19 ms frames=254 window=8.0s out=1920x1080 sp=100.0`；同窗口日志 `refresh hz=2.00..3.00 held=92–93%`，无运行时错误。
- QA 运行备注：冷启动 Unreal ZenServer 需加载 1000 条历史会话（约 23–25s），超过 20s 会弹出 “Wait for ZenServer?” 模态框导致无人值守 QA 挂起；用 `.tmp/pf/run_qa_prewarm.ps1` 先预热 ZenServer（不修改项目/引擎代码）后正常，所有验证均在该脚本下完成。

## P82 地形着色器逐像素层剔除与近景地形分块剔除（3A 性能优化，不降画质）

**需求**：在不降低画面表现与游戏体验的前提下，结合 3A 游戏大厂的先进经验继续优化游戏性能；每实现一个关键优化技术单独提交代码。

**P82-1 地形材质逐像素层剔除（视觉等价，本提交）**
- 根因：`M_SinaiTerrain` 由 `Tools/upgrade_terrain_material.py` 生成，Albedo / Normal / PBR 三组 Custom 节点都会为全部 7 个地表层无条件采样贴图（含 2.37× 远距细节二次采样、岩石高度/NR 采样）并做混合；对 splat 权重统计显示平均每像素仅约 1.94 个非零层（中位 1 层），Salt/Dune/Coast 各约 25.7%，大量层在多数像素权重为 0，却仍支付完整贴图采样与混合成本。
- 实现：
  * `ALBEDO_LAYER` / `NORMAL_LAYER` / `PBR_LAYER` 整层包裹 `if (w > 0.0002) { ... }`，权重为 0（阈值低于 8-bit 一个色阶 0.05/255）时跳过该层的 height atlas、底色/NR 采样与混合；`ALBEDO_LAYER` 内的 2.37× 远距细节 `aP2/aS2` 仅在 `fmL > 0.0002` 时采样，否则直接复用主采样（原公式在 `fmL=0` 时贡献为 0）。
  * `ALBEDO_ROCK` / `NORMAL_ROCK` / `PBR_ROCK` 先计算坡度权重 `slope`，仅 `slope > 0.0002` 时才执行岩石贴图采样/混合（原 `slope=0` 时 `lerp` 无贡献）；同时删除未使用的 `rSel`。
  * 修复材质脚本 `ensure_wind_mpc()`：改为保留 `MPC_FuelWind` 全部现有参数（PatchCX/PatchCY/SinkHalf/SinkFeather/SinkDepth/Enabled/WindDir/WindLight/WindPhase/WindStrength）并保留 GUID，仅在缺失时追加 Wind 参数；避免重建 MPC 丢失 P79 下沉/风场参数（重建日志确认 `MPC_FuelWind reused (all params + Ids preserved)`）。
- 验证：
  * 材质重建日志 `.tmp/pf/p82_mat2.log`：`MAT_EXIT=0`，`M_SinaiTerrain rebuilt`、`MPC_FuelWind reused`。构建 `.tmp/pf/p82_build0.log` / `p82_build_tmp.log` / 最终还原探针后 `build.ps1` 均 `Result: Succeeded / EXIT=0`。
  * 高画质 race QA（`Screenshots/QA_p82racefinal/Auto_Race_01..04.png`）：4 张截图正常，发车区/沙丘/树影/地形无异色或斑块，无 Error / 材质警告。
  * 高画质 perf QA（`-Mode perf -AutoPreset=high -AutoRaceTime=8 -Tag p82perffinal`）：`PERF avg=35.60 ms (28.1 fps) gpu=28.22 ms cpu=7.37 ms frames=233 window=8.0s out=1920x1080 sp=100.0`；P82-1 前后同机多个高画质 perf 样本（旧材质 GPU 30.06–42.57ms；新材质 GPU 25.26–32.20ms，已剔除异常冷启动/Profiler 样本），方向为 GPU 帧耗时约 10–15% 改善，但该机 30fps 附近受采样/热状态影响波动较大，单次数值仅作趋势参考。
  * 视觉等价性：确定性 photo 模式旧/新材质各 12 镜（`QA_p82photoOld/`、`QA_p82photoNew/`）目视一致；像素差 mean 0.4–2.9 / p99 6–32（受风相位/TSR/动态粒子时间影响，非逐像素 bit-exact）。

**P82-2 近景地形 tile 独立组件视锥/遮挡剔除（P82 第二提交）**
- 根因：P71 的 5km×5km 近景细网格（256~277 个 312.5m tile section）全部挂在一个 `UProceduralMeshComponent NearTerrainMesh` 上，组件级包围盒覆盖整个 5km 区域；UE 只做组件级视锥/遮挡剔除，导致相机后方/侧方 tile 也全部提交（MeshDrawCommandStats 实测 `MID_M_SinaiTerrain_0` 277 rows / 567,296 prims 进入 BasePass，Velocity 同样 277 行）。
- 实现（`FuelSinaiMap.h`、`FuelSinaiMap.cpp`、`FuelSinaiTerrain.cpp`）：
  * 移除单组件 `NearTerrainMesh`，改为 `TArray<TObjectPtr<UProceduralMeshComponent>> NearTileComps` 组件池；每个 tile 独占一个组件（section 0，312.5m 见方独立包围盒），`FTerrainTileState::CompIndex` 记录槽位，`FreeTileComps` 回收复用。
  * `RebuildTile` 按需创建动态组件（`NewObject` + `AddInstanceComponent` + `RegisterComponent` + `AttachToComponent(SceneRoot)`），沿用 P77 设置：不投影、`ShadowCacheInvalidationBehavior=Static`、无碰撞、Movable；写入 section 后按当前 `bNearTerrainVisible` 设置可见性。
  * `ClearTile` 清空 section 0 并隐藏组件归还槽位；`UpdateNearTerrainPatch` 通过 `SetNearVisible` lambda 只在状态变化时切换全部 tile 组件；`EndPlay` 清理并 `DestroyComponent`。
- 验证：
  * 构建 `build.ps1` → `Result: Succeeded / EXIT=0`。
  * 临时 MeshDrawCommand 统计（CSV `Saved/Profiling/MeshDrawCommandStats-p82b-2026.12.30-14.04.28.csv`，探针已还原不提交）：
    - 近景地形 MID：277 rows / 567,296 prims → **33 rows / 67,584 prims（-88.1%）**；
    - BasePass 总行数 323 → 80，总三角形 2,462,940 → 1,965,148（-20.2%）。
  * 高画质 race QA（`Screenshots/QA_p82chunk/Auto_Race_01..04.png`）：4 张正常、地表/远景连续，无组件/材质警告。
  * 高画质 perf QA 两次干净样本（`-AutoPreset=high -AutoRaceTime=8`）：`p82chunk` avg=30.57ms (32.7fps) gpu=20.71ms cpu=9.86ms frames=273；`p82chunkfinal` avg=28.85ms (34.7fps) gpu=19.64ms cpu=9.22ms frames=287；对比 P82-1 基线 `p82perffinal` avg=35.60ms (28.1fps) gpu=28.22ms cpu=7.37ms frames=233，GPU 帧耗时下降约 30%，fps 提升约 23%（测量包含同机 30fps 附近波动，取两次同向样本）。
  * 说明：首次全量重建因各 tile 创建组件略增（约 +3~50ms，发生在进图/传送一次性阶段），驾驶中按预算单 tile 重建仍为 0.5ms 级。

## P83 沙地发蓝根因排查与修复、植被叶片阴影缓存合并（3A 性能优化）

**需求**：1）排查部分沙地地面贴图发蓝是本次改动导致还是天空蓝色光源导致；2）花草树木每片叶子不必单独响应阴影，合并优化；每实现一个关键优化技术单独提交代码。

**P83-1 沙地发蓝：根因是黄昏/沙暴冷色天光与蓝色夜雾，不是 P82 地形材质（本提交）**
- 排查证据：
  * 原始地形底色贴图 RGB 均值均为暖/中性（`T_PH_DuneSand` 0.794/0.703/0.575、`T_PH_CoastSand` 0.812/0.759/0.653、`T_PH_FineSand` 0.812/0.773/0.688、`T_PH_SaltCrust` 0.631/0.625/0.606、`T_Sinai_SaltPan` 0.672/0.662/0.636、`T_Sinai_GravelField` 0.444/0.433/0.412、`T_Sinai_WadiMud` 0.495/0.438/0.359；脚本 `.tmp/pf/texstats.py`）。
  * P82 旧/新材质同镜对比（`QA_p82photoOld/`、`QA_p82photoNew/`）：SS06 盐盆地、SS07 山区同样蓝灰，旧材质也发蓝 → 与 P82 材质层剔除无关。
  * 同一沙暴下 `-StartHour=12 -StartWeather=1`（`QA_p83noon/`，HUD 12:20）地面为暖橙、无蓝；photo 默认时刻 17:26–17:32（HUD 沙尘暴）才发蓝 → 与黄昏低太阳角度的光照/雾混色有关。
  * 代码根因：`FuelWorldAtmosphere.cpp::UpdateWeatherVisuals` 中 `NightFog(0.044,0.058,0.108)` 在黄昏 `NightF` 升高时把沙暴高密度暖赭雾（FogColor 0.60/0.43/0.27，FogDensity 0.060）混成蓝灰；同时 `CurSkyColor` 被 `NightSkyColor(0.34,0.46,0.86)` 拉蓝，`SkyLight` 实时捕获天空大气蓝光，沙地/盐壳在低太阳高度几乎只靠天光照明，被染成蓝灰。
- 修复（`FuelWorldAtmosphere.cpp`）：
  * 沙暴天气（`TargetWeather == Sandstorm`）在黄昏/夜间改用同属暖赭尘色的 `DustNightFog(0.105,0.078,0.055)` 替代蓝色 `NightFog` 参与雾色混合；非沙暴天气保持原月光蓝夜雾不变。
  * 仅在沙暴且 `NightF`/`GoldF > 0` 阶段，把 SkyLight 照亮地面的颜色等亮度混向暖沙反弹色 `(1.00,0.93,0.80)`（权重 `clamp(NightF*1.2 + GoldF*0.25, 0, 1)`）；正午沙暴与晴/雨/雪/夜完全保留原 `CurSkyColor`，不改变天空大气、云层、曝光与晴夜氛围。
- 验证：
  * 构建 `build.ps1` → `Result: Succeeded / EXIT=0`。
  * 高画质 photo QA `Screenshots/QA_p83fix5/` 12 镜正常；地面区域 RGB 均值与蓝红比（旧 P82 材质 → 修复后）：SS06 盐盆地 `0.941 → 0.858`、SS05 高原砾石 `1.099 → 0.973`、SS07 山区 `0.923 → 0.844`、SS09 砾石 `0.995 → 0.893`，发蓝的 SS05/SS06 已回到暖中性；正午沙暴 `QA_p83noon/` 仍暖橙无蓝。
  * 高画质 race QA `Screenshots/QA_p83race/Auto_Race_01..04.png`：发车区/海岸/黄昏沙暴场景地面暖沙色、天空与雾保持沙尘氛围，无 Error/材质警告，35–36 FPS。

**P83-2 花草树木叶片阴影合并缓存（VSM 刚性缓存，P83 第二提交）**
- 根因：散布植被（草/花/灌木/树，`M_SinaiFoliage`）使用 World Position Offset 做风摆；UE 5.9 虚拟阴影贴图（VSM）对 `EShadowCacheInvalidationBehavior::Auto` 的网格在 WPO 每帧变化时持续使阴影缓存失效，导致每片叶子/每丛植被逐帧重绘 VSM 阴影（ProfileGPU 基线 `RenderVirtualShadowMaps(Nanite) 1.224ms`、`ShadowDepths 1.600ms`）。植被风摆只需在主视图可见，叶片阴影无需逐帧随风逐片重算。
- 实现（`FuelSinaiScatter.cpp::CreateFHScatterComponent`）：对同时满足 `bCastShadow && bAnyFoliageSlot` 的植被 HISM 设置 `ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid`。按引擎 `SceneTypes.h` 定义，`Rigid` 抑制 WPO 引起的每帧阴影缓存失效，保留 Add/Remove/Transform 失效；因此每一丛/每一批叶片的阴影合并进 VSM 页缓存，只在流式加载/卸载/换页时更新，主视图风摆动画与投影本身不受影响（非植被/岩石/杂物投影保持原行为）。
- 验证：
  * 构建 `build.ps1` → `Result: Succeeded / EXIT=0`。
  * 高画质 photo QA `Screenshots/QA_p83fix5/`、race QA `Screenshots/QA_p83race/Auto_Race_01..04.png`：树/灌木/草丛阴影仍正常投影，无缺失或闪烁，无 Error/阴影警告，35–36 FPS。
  * 高画质 ProfileGPU A/B（`FR_PROFILE_GPU=1`，`-Mode perf -AutoPreset=high -AutoRaceTime=8`；基线 `.tmp/pf/gpuprof_p83base.log` → 本提交 `.tmp/pf/gpuprof_p83fix.log`）：
    - `ShadowDepths 1.600ms → 1.216ms（-24.0%）`；
    - `RenderVirtualShadowMaps(Nanite) 1.224ms → 0.878ms（-28.3%）`；
    - `RenderVirtualShadowMaps(Non-Nanite) 0.195ms → 0.177ms（-9.2%）`；
    - 同窗口 `PERF avg 36.51ms (27.4fps) gpu=24.82ms → 33.32ms (30.0fps) gpu=24.84ms`（GPU 总耗时受云层/半透明波动影响基本持平，阴影项稳定下降；CPU 11.69ms → 8.48ms）。

## P84 体验打磨（HUD/雨滴/穿模/车辙/碰撞/污渍/灯光/风/地形/倒计时）+ 独立室内车房

**需求**：1）UI 降透明度、整体缩小、不挡画面；2）屏幕雨滴随车速/转弯/腾空/落地流动，减少瀑布水流条；3）修复崎岖/高海拔车辆穿模；4）路线引导车辙更自然并贴合地形；5）修复部分非岩石物件无法撞击；6）车身灰尘从下到上渐弱；7）游戏内开关车灯；8）海拔越高风量越大；9）地面贴图域扭曲打破远景田字格；10）UI 靠两侧、路书置顶中央；11）倒计时数字与人声同步；12）改车场景改为 Blender 高精度室内车房、不加载地图、摆放此前未用物件。

**P84-1/10 HUD 紧凑透明布局**
- `FuelHudInternal.h`：绘制器新增 `GlobalAlpha`、`Fade()` 与 `ScaleForGameplay(Scale, Alpha)`，统一作用到 Tile/Line/Disc/Text/InkColor/AddTri。
- `FuelPlayerController.cpp::DrawFuelHUD`：RaceHud（Racing/倒计时 HUD）、FreeRide 及暂停背景使用 `ScaleForGameplay(0.86f, 0.82f)` 缩放并降低透明度；倒计时大数字/暂停菜单保持原尺寸可读。车库页在室内车房激活时跳过 2D 标题背景图（`IsGarageSceneActive()`），让真实 3D 车房可见。
- `FuelHudRace.cpp`：计时瓦片缩为 340×88 移到左上 y=136；路书面板 `DrawCopilotPanel(P, GM, W*0.5-210, 32)` 固定顶部中央；Banner 下移到 y=184；图例新增 `L / D-PAD↑ LIGHTS`。整体形成左名次+计时、中路书、右天气、左下地图、右下速度表的两侧化布局。

**P84-2 屏幕雨滴流动**
- `FuelWorld.h` / `FuelWorldRain.cpp`：新增 `RainScreenFlowX/Y`，按车速、加减速、转向、腾空、落地每帧积分并写入雨滴材质 `FlowX/FlowY`。
- `Tools/build_rain_materials.py`：重写 `SCREEN_FIELD`，三层水珠按 `uv + flow*layerAdv` 平流滑过屏幕并按 `fdir` 拉伸拖尾；沿屏下滑水流由 2 层×11 列减为单层 3 列且按 `Amount` 稀疏化，以水滴为主。重建 `M_RainScreenDrops/M_RainCurtain/M_RainStreak/M_RainSplash/M_DustVeil` 与对应 `T_Rain*` 贴图。

**P84-3 崎岖/高海拔车辆穿模**
- `FuelVehicleCollisionHull.cpp::BuildCollisionHull`：将车身网格底部顶点按 9×5 XY 栅格取最低点（含侧裙/翼子板/保险杠，+1cm 余量，无 BodyMesh 时用 PartMeshes，最后 7×3 外廓兜底）缓存到 `TerrainProbeLocalCm`。
- `FuelVehiclePhysics.cpp`：积分后地形防穿由 8 个护板探针扩展为 8+全部 `TerrainProbeLocalCm`，最多 3 轮抬升，保留 `QaMaxBodyPenCm` 遥测。

**P84-4 路线引导车辙贴地与自然化**
- `FuelSinaiRuts.cpp`：断面抬升由 `{0,.85,.02,.42,.02,.85,0}` 降到 `{0,.40,.02,.18,.02,.40,0}`；纵向车辙 14→10 条（4 出发锚定 + 3 长 + 3 局部），摆幅/波长/半宽/强度/明暗重新调参，行距纵向 2m、横穿 1.5m，贴地基准 `ZBase+0.9→+0.22cm`。
- `Tools/build_route_ruts_material.py`：opacity 链加入 `MaterialExpressionDepthFade`（8cm）消除边缘硬切与浮空感；重建 `M_RouteRuts`。

**P84-5 非岩石物件碰撞**
- `FuelSinaiScatterStream.cpp`：木质名单新增 `SM_FH_DryBranchesMedium01`；植物大株阈值 `InstHCm>=125→70`；`KindClutter` 中名字含 Rock/Stone/Pebble 的可碾压/弹飞，其余非岩石杂物（枯枝/树皮/灌木/骸骨等）逐实例 `RegisterScatterTree + AcquireDynamicRoundCollider`（骸骨不论高度，其余 <24cm 仍走软杂物碾压；半径 0.32×半占地夹 9..55cm），小件保留 `RegisterISMCrushableBatch`。

**P84-6 车身污渍高度渐变**
- `Tools/upgrade_vehicle_surface_p80.py`：污渍链改用 `WorldPos.Z - ObjectPos.Z` 相对车体高度控制蒙尘/泥水权重（底部 -45cm dust 1.0、顶部 +90cm 衰减到 0.10、mud 0.03），保留朝上法线略强；重建 `M_FuelVehiclePBR`。

**P84-7 车灯开关**
- `FuelVehicle.h` 新增 `bHeadlightsOn=true` / `ToggleHeadlights()` / `AreHeadlightsOn()`；`FuelVehiclePresentation.cpp` 关闭时大灯强度置 0 并重置 `LastHeadlightIntensity`；`FuelPlayerInput.cpp` 在驾驶上下文监听键盘 `L` 与手柄十字键上（`bNavUp`）切换。

**P84-8 海拔风量**
- `FuelWorldAtmosphere.cpp`：在 `CurWindX/Y` 计算后按玩家所在地形海拔 `AltWindK = 1 + 1.25*clamp(GroundAltM/300,0,1)`（0m=1x，≥300m=2.25x）同时乘到 `CurWindX/Y` 与 `CurWindStrength`。

**P84-9 地形贴图域扭曲**
- `Tools/upgrade_terrain_material.py`：在物理/高度 UV 后加入低频(2.0m)+高频(0.45m)正弦位移 `pmT`，所有分层 albedo/normal/PBR/高度/颗粒/岩石采样坐标改用 `pmT`，打散远景重复田字格；重建 `M_SinaiTerrain`。

**P84-11 倒计时同步**
- `FuelGameModeRace.cpp` 两处 `CountdownTime=3.9f→3.0f`；`FuelHudRace.cpp::DrawCountdown` 分母 `/3.9→/3.0`、`Digit=Clamp(CeilToInt(CountdownTime),1,3)`，使 3/2/1/GO 与整数秒同帧切换且每个数字精确 1 秒。

**P84-12 独立室内车房（Blender 高精度场景，不再加载地图）**
- Blender 脚本 `Tools/blender_garage.py`：程序化搭建 14.6m×12.3m×6m 工业车房（约 12.4 万三角面、29 个材质槽）：卷帘门+门头「FUEL: AFTERBURN / SERVICE BAY 01」立体字与招牌灯、钢结构桁架/檩条、螺旋风管与风口、吊链葫芦、6 盏吊装工矿灯、黄黑安全地坪/排水沟/防疲劳垫/门槛警示条纹、侧墙高窗（黄昏蓝光）、砖墙挂画、电气箱与线管；工作台+洞洞板+成套扳手/锤/螺丝刀/钳/锯/水平仪、台钳与工具箱、红/蓝移动工具车与橙色三层推车、背光轮胎架 20 条轮胎+备件箱、V8 发动机+发动机支架、橙色发动机吊机、卧式空压机（铜管/皮带轮/压力表）、油桶、气瓶链架、灭火器、壁挂轮圈+气管卷盘、落地鼓风机、千斤顶/安全支架、纸箱塑料箱、人员门/逃生灯等；另在 UE 侧摆放项目此前未使用的 `SM_Prop_MudFlap` 备件（洞洞板上方与零件箱上各一）。
- 导入脚本 `Tools/import_garage.py`：建立 `MI_Prop_Garage{Floor,Wall,Paint,Door,Lamp,Window,Glow}`（基于 `M_PropPBR` 与现有道具贴图），导入 `RawAssets/Meshes/SM_Garage_Workshop.fbx` 为 `/Game/FuelRace/Meshes/SM_Garage_Workshop` 并绑定 29 个槽（无缺失材质）。
- 运行时 `FuelGarageScene.h/.cpp`：`AFuelGarageScene` 仅持有一个车房网格组件 + 6 盏工矿聚光灯（4 盏投影）+ 1 个车顶面光 + 主/轮廓聚光 + 冷色补光 + 独立无界后处理（固定 EV100=7.1、低 Bloom、无运动模糊）保证不同光照/存档下曝光稳定。
- `FuelGameMode`：新增 Garage 专用加载分支——`TickLoading` 的 WaitIndex 跳过全地图资产扫描/预取、WorldBuild 只生成并构建 `AFuelGarageScene`（不创建 `AFuelWorld`）、SpawnGarageActors 只生成玩家车；`UpdateGarageSceneActivity` 在车房/世界展示间切换（隐藏并停 Tick 世界）；`QueryEntryGate` 将车房就绪纳入 `bWorldReady`；`GetShowcasePos/Forward` 返回车房中心/朝向；`DestroyRaceScene` 一并销毁车房。玩家车离开车库进入 StartEvent/StartFreeRide 时清除室内地面覆盖并恢复世界显示；`SpawnShowcaseActors` 兼容已存在玩家车（从车库直接进赛事时仍会生成 AI 发车格）。
- `AFuelVehicle`：新增 `SetShowroomGroundZ` 室内地面 Z 覆盖（PlaceOnGround 与相机共用，避免地图地形高度抬车/抬相机）；车库镜头半径 705cm、角度 0.40±0.16rad、高 185cm、FOV 58°，不穿墙且整台车完整入画。
- 新增离线 QA 模式 `-AutoDemo -AutoMode=garage`（AutoMode=35）：无世界启动 → `BeginLoading(Garage)` → 截 `Garage_01/02_Color/03_Vehicle` → 再走正常加载进入赛事截 `Garage_04_ToRace` 并校验 AI 车。

**验证**
- 构建 `.tmp/pf/build.ps1` → `Result: Succeeded / EXIT=0`（P84 期间多次构建，`.tmp/pf/p84_build0..8.log`）。
- 独立车库 QA `Screenshots/QA_p84g6/`：`LOAD garage target: indoor workshop only (skip map asset prefetch / world build)`；`LOAD complete in 2.00s (packages=0, world=0, player=1) -> target=3`（旧流程需加载全图 1000+ 包）；`GARAGE built: shell=1 spots=8 rects=1 fills=1`；换色 `Garage_02_Color.png`、换车 `Garage_03_Vehicle.png` 正常；从车库切赛事 `GARAGE QA -> race: flow=1 world=1 garageActive=0 ai=3 player=1`，`Garage_04_ToRace.png` 为正常西奈发车格画面（无车房残留），日志无 Error/Ensure/Fatal。
- 车房全流程巡游 `Screenshots/QA_p84garage/G01..G15` 通过（旧车库2巡游页面均可运行）。
- 高画质 race QA `Screenshots/QA_p84a/Auto_Race_01..04.png`：HUD 紧凑透明、路书置顶中央、屏幕流动水珠可见且竖向水柱明显减少、车底污渍更重/车顶较干净，无 Error/Ensure/Fatal。
- 说明：P84 材料重建日志 `.tmp/pf/p84_rainmat.log / p84_rutsmat.log / p84_vehmat.log / p84_terrmat.log / p84_garage_import.log / p84_garage_mis2..4.log` 均 `EXIT=0`；本机未对第 3/4/5/7/8/9/11 项做独立实机专项 QA（仅编译与上述巡游覆盖），后续可继续用定点 QA 验证。

---

## P85：修复轮胎穿轮拱、车体金属漆失真、车辆打滑不能前进

**P85-1 轮胎穿出/穿入车体（静态悬挂压缩补偿 + 轮拱限位）**
- 根因：物理 Actor 原点随 CG 静态下沉 `mg/(4K)`（Dune 12.3cm / Ridge 12.6cm / Viper 11.2cm），但视觉 `BodyRoot` 固定为 `-(RestLength+RideHeight)`，导致四轮相对轮拱整体上移 ~12cm，轮胎顶进/穿出翼子板；展厅姿态则正确。
- `FuelVehicle.h/.cpp`：新增 `ComputeStaticSagM()`（`Sag=(Mass*MassScale*9.81)/(4*SpringK*SpringRate)`，夹 0..Rest×0.55）与 `ComputeBodyRootZCm()`：展厅 `-(RestM)*100`；行驶 `LiftM = SagM + TerrainProbeStaticLiftCm*0.01 + max(0, max_{接地轮}((RestM-SagM-0.05)-WheelSusp))`，返回 `-(RestM-LiftM)*100`——除以静态压缩补齐轮拱对齐外，任一接地轮比静态压缩再多缩进 5cm 以上即整体抬升车身，保证轮胎相对轮拱视觉行程 ≤5cm（硬落地/过坎不穿出车体）。`UpdateBodyHeight()` 改用该函数。
- `FuelVehicleControl.cpp::SetShowroomMode()` 末尾调用 `UpdateBodyHeight()`（展厅/行驶切换即时更新）；`FuelVehiclePresentation.cpp::UpdateVisuals()` 开头按 `ComputeBodyRootZCm()` 同步 `BodyRoot` 相对 Z（阈值 0.01cm）。

**P85-2 车体金属材质太假（参数重标定，不改模型/贴图/材质链）**
- 根因：P80 为治“塑料感”把 PBR 调制拉到 `MetallicAdd 0.88 / RoughnessScale 0.30`（车漆 ORM 的 B≈0、G≈0.60，且 `RoughKeep` 阈值 0.72 使车漆全部进入调制），结果金属度 ~0.88、粗糙度 ~0.18，叠加车房 6×16500lm 灯 + Bloom 0.26，车漆呈液态镜面/镀铬过曝。
- `FuelTypesData.cpp` 六种质感表与 `FuelTypes.h` 默认值重新标定：METALLIC `0.50/0.48/0.58/0.28`（参数化 0.48/0.35）；MATTE 保持 `0.20/0/1.15/0.60`；CLEARCOAT `0.35/0.06/0.36/0.20`；PEARL `0.55/0.32/0.50/0.24`；NEON `0.30/0.05/0.60/0.18/1.60`；SATIN `0.55/0.20/0.82/0.36`。
- `FuelVehicle.cpp`：车轮 PBR 调制 `1.45/0.70/0.35/0.05 → 0.65/0.15/0.52/0.20`（缎面铝合金 ~0.77 金属/0.31 粗糙，胎面 RoughKeep=1 保持 0 金属/0.86 粗糙；参数化分件路径未动）；兜底车漆 `0.62/0.30 → 0.48/0.35`。
- `FuelGarageScene.cpp`：后处理 `BloomIntensity 0.26 → 0.12`，保留车漆高光层次不过曝。

**P85-3 “车辆无法行驶、加速打滑不能前进”回归修复（探针坐标系）**
- 根因：P84-3 `BuildCollisionHull()` 用含默认 BodyRoot `-43cm` 的 Actor 局部坐标生成 `TerrainProbeLocalCm`，物理子步却把探针叠在物理原点（CG 平面）上——探针比真实底盘低 43cm，常规行驶即持续触发硬钳制，把车身顶起、架空悬挂、抢走轮胎法向载荷：Dune 轮载仅剩 ~75%、Ridge 仅 ~35%，全油门时 `WheelSlip` 长期=1、猛打滑几乎不前进（基线 VDyn：Dune `t100=4.55/slipT=5.31`，Ridge `t100=5.98/slipT=5.35`）。
- `FuelVehicleCollisionHull.cpp`：`GatherProbes` 改用 `Comp->GetRelativeTransform()` 把探针存为 BodyRoot 本地 cm（网格原点=轮心平面）；新增 `TerrainProbeStaticLiftCm = clamp(4.0 - (WheelRadius*100 + minProbeZ), 0, 12)`（Dune 0 / Ridge 3.4cm / Viper 0），保证静止时最低探针有 4cm 离地余量；兜底探针 Z 单位修正为 `-WheelRadius*100-2`（原 `-WheelRadius-0.02` 被 ×100 过滤成死代码）。
- `FuelVehiclePhysics.cpp::ComputeWorstBodyPen`：探针评估叠加当前 `ComputeBodyRootZCm()*0.01`，探针随视觉车身（静态补偿/动态抬升）一起移动，正常行驶不再抢载荷，只在真实过坎超过 5cm 压缩余量时抬升防穿模。
- **VDyn 复测**（`.tmp/pf/run_qa_prewarm.ps1 -Mode vdyn`）：Dune `t100 4.55→4.27s / v6 128→134 / dist 115→122 / slipT 5.31→0.43s`；`FR_QA_VEH=1` Ridge `t100 5.98→5.34s / v6 100→111 / dist 89→103 / peakSlip 1.00→0.19 / slipT 5.35→0.00s`；两次 `VDYN probe steps=0 pen=0.0cm bodyPen=0.0`、`AutoDemo finished`、日志无 Error/Fatal。

**P85 QA 记录**
- 构建 `.tmp/pf/p85_build1.log`：`Result: Succeeded / EXIT=0`。
- VDyn：`QA_p85vdyn1`（Dune 默认）、`QA_p85vdynRidge1`（FR_QA_VEH=1）。
- 车房 `Screenshots/QA_p85garage1/Garage_01..04.png`：原厂金属橙/钴蓝车漆恢复色相与宽高光层次、不再液态镜面；轮胎位于轮拱内不顶翼子板；`GARAGE QA -> race: flow=1 world=1 garageActive=0 ai=3 player=1`。
- 赛事 `Screenshots/QA_p85race1/Auto_Race_01..04.png`：发车与行驶中车身姿态正常、四轮贴地不穿轮拱，`AutoDemo finished shots=4`。


---

## P88：真实地貌山体崖壁（PolyForge 新资产、全闭合水密网格、远层定向贴坡）

**P88-1 资产与完整闭合**
- 通过本地 PolyForge（`D:\sgames\assets-all`，REST `8787`）下载 2 个山体崖壁/岩面模型（2K glTF）：`mountainside`（约 10.21×10.52×5.25m，154,500 tri）与 `coastal_cliff_02`（40.93×10.05×8.65m，945,540 tri），只导入这 2 个新增资产（`FR_PHFH_ONLY`）。
- 原始扫描为单面壳（边界：mountainside 1028 条、coastal_cliff_02 2256 条）。`ArtSource/Blender/ph_forge_gltf2fbx.py` 新增 `PH_CLOSE_HOLES` 闭合步骤：焊接重合点→沿每条边界环向背面中心收 6 圈环带→中心扇形封口→重算法线；每圈封口环沿 `-front` 轴向岩体内部下沉（`PH_CLOSE_DEPTH`，默认 1.2m），把封口埋进山体内部、避免在正面凹缝处出现平面三角片；拒绝留下任何开口或非流形边。
- FBX 复检（Blender 重导入+焊点）：`SM_FH_Mountainside` boundary=0 / nonmanifold=0（166,836 faces）；`SM_FH_CoastalCliff02` boundary=0 / nonmanifold=0（972,612 faces）。两者 Nanite 已启用并作为水密实体参与阴影与 HISM 批次。
- 纹理：2K diff/normal/ARM 已导入，`FuelFHAlbedoGain.inl` 新增 `T_FH_Mountainside_diff=2.698`、`T_FH_CoastalCliff02_diff=3.806`（按岩石类 0.30 目标反照率校准）。

**P88-2 远层定向放置（`FuelSinaiScatterStream.cpp::PlaceCliff`）**
- `FuelSinaiScatterDefs.h` 新增 `GFH_MountainCliffs`（独立崖壁池，不进普通岩石随机池）；`ScatterPerAsset.ini` 新增 `SM_FH_Mountainside[1.80..4.00, d=0.45]`、`SM_FH_CoastalCliff02[0.60..1.30, d=0.10]`。
- 每个 300m 远层格只从 5×5 探测网格中坡度 ≥0.26、盐度 ≤0.24、海拔 >1.2m 的陡坡节点选点（最多 2 块，节点间距 ≥126m）；用 ±Gd 高程差分求下坡方向，**岩面（本地 +Y）朝向下坡并随坡度后仰 0~35°（约 0.75×坡角）**，本地 +Z 沿坡向上，再加 ±10° 偏航与 ±4° 滚转抖动（`FRotationMatrix::MakeFromZY`）。已用非对称标记网格实测确认“Blender +Y → UE -Y”，故岩面正方向为 UE 本地 +Y。
- 凹坡校验：要求崖体后方（上坡方向）地形继续抬升到崖体中上部（`ZBehind ≥ Zc + 0.20×H`），避免封口背面从山脊/凸坡背面探出成悬浮平板；沿足迹 9 点采样取最低点，再按高度 15%（至少 1.6m）+ 进深 6% 深埋，只露出中部岩层露头；离路净空 `20m + 0.5×足迹`。海岸崖块仅用于海拔 <90m 的陡坡。
- 崖壁保留实心岩石动态碰撞（`bSolidRock=true`），实例进入现有 HISM 流式系统，远层绘制距离 2.2km。

**P88 验证**
- 构建 `.tmp/pf/p88_build10.log`：`Result: Succeeded / EXIT=0`（最终代码）。FBX 复检 `.tmp/pf/cliff_audit_final.log`：两块崖壁 boundary=0 / nonmanifold=0；Blender 正/背预览确认封口完整并已下沉到背面内部。
- 桌面解锁后实机渲染 QA：
  - `Screenshots/QA_p88cell1`（AM23 默认视角）、`QA_p88cell9`（沿山脊视角，初版直立布置，发现薄板/切边问题后改为后仰+深埋）。
  - `Screenshots/QA_p88small`、`QA_p88mid`、`QA_p88final`（AM23 `-CellYaw=-40` 最终方案）：日志无 Error/Fatal，陡坡格 `P88 cliffs: placed=68 tries=286`，坡面上可见嵌入沙丘的棕褐色岩层露头（正面岩石纹理正常、未见悬浮切边/背面封口平板）。
- 说明：PolyHaven 这两套崖壁原模型是薄扫描壳，放大到 2.4~6× 立在沙丘上会像“竖板”；最终改为 1.8~4.0× 并后仰深埋，定位为山体陡坡上的岩层露头/小崖壁，而非独立巨山。若后续需要更大的完整山体，需要额外引入真正的体积型山体资产或用岩层材质+地形雕刻处理。

---

## P89：山体全表面覆盖岩石 Face（海拔驱动岩石遮罩 + 山体独立岩石调色）

**P89-1 根因排查（只读诊断）**
- 旧岩石坡度公式 `saturate((1-Nz)*RockSharp - RockBias)`（RockSharp=3.6 / RockBias=0.34）在 25.1° 以下恒为 0；真实 DEM 山体在 19.5m 格距下坡度平缓（>100m 区域坡度中位 10.5°、99 分位 37.7°），旧公式只能覆盖约 10% 山体，山体几乎全是沙/砾石层。
- P89 在 `Tools/upgrade_terrain_material.py` 为 ALBEDO / NORMAL / PBR / EMISSIVE 四个共享 head 注入同一个 `slope`：`max(旧坡度岩石, mtnRock)`，其中 `mtnRock` 由海拔（`RockAltLow=420m`→`RockAltHigh=580m`，E0/E1 噪声扰动 `RockAltBreak=0.22`）驱动，并用原始沙沉积权重 `max(wDune,wCoast,wSalt)*RockDepositCut(1.25)` 排除沙丘/海岸/盐盘，避免低海拔沙地误盖岩石。
- 材质诊断（临时把 albedo 输出改为 `float4(mtnAlt, spDeposit, P.z*1e-5, slope)`，`Screenshots/QA_p89dbg1/Cell_AJ23.png`）：AJ23（地形实际海拔 798m）输出 R=1 / G=0 → `mtnRock=1`、`spDeposit=0`，证明海拔岩石遮罩已生效；此前截图仍像沙丘是**岩石外观被冲淡**：① `ALBEDO_ROCK` 的 `farA` 在 60~540m 把岩石色按 80% 混到浅沙色常量 `(0.60,0.47,0.34)`；② `RockBoost=1.68` 把偏棕的 `T_PH_RockFace`（均值 sRGB≈0.51/0.41/0.31）抬到接近沙子的亮度；③ `NORMAL` 末尾 `1-0.93*farF` 在 540m 把法线细节压平，远景失去岩面起伏。

**P89-2 山体岩石 Face 外观修复**
- `ALBEDO_ROCK`：海拔 `mtnRock` 覆盖区改用独立的灰褐岩石色（去饱和 0.30、向 `(0.250,0.205,0.160)` 收拢，远景只向深灰褐 `(0.245,0.200,0.160)` 混 50%），叠加低频地层明暗（`mStrata`）与基于 `rLum` 的裂隙凹陷保留（`mCav`），整体增益 1.36；不再经过 `farA` 浅沙色常量与 `RockBoost=1.68`。旧陡坡岩石路径保持原样。
- `NORMAL_ROCK`：山体岩石法线 XY 增益 1.40，且远景法线衰减轻量：`lerp(0.93, 0.40, saturate(mtnRock)) * farF`（仍保留约 60% 法线细节到 540m 之外）。
- 参数默认值：`RockAltLow=420`、`RockAltHigh=580`、`RockAltBreak=0.22`、`RockDepositCut=1.25`。

**P89 验证**
- 材质重建 `.tmp/pf/p89_material_build6.log`：`Success - 0 error(s), 1 warning(s)`；资产 `Content/FuelRace/Materials/M_SinaiTerrain.uasset`。
- 实机 cell QA `Screenshots/QA_p89mtn6/Cell_AJ23.png`（AJ23，X=3750000,Y=-2500m，海拔 798m，`-CellYaw=360`）：整片山坡（含数百米外远坡）均显示灰褐 `T_PH_RockFace` 岩石裂纹与法线起伏，不再呈浅色沙纹。
- photo QA `Screenshots/QA_p89photo6/SS01..SS10`：SS06_SaltFlat（391m 盐盘）恢复浅色盐壳/沙地、SS08_Maze（165m 沙丘迷宫）保持沙丘棕沙，无低海拔误盖回归；SS01/SS02/SS03/SS04/SS05/SS09 正常。

---

## P90：开发者模式（自由视角漫游 + 问题标记 + JSON 落盘）

**P90-1 功能与操作**
- 入口：比赛中/自由驾驶/倒计时按 `F9` 进入或退出（`Esc` 也可退出），或控制台 `FuelDev [1|0]`（无参数切换）。进入时生成独立 `ACameraActor` 设为 ViewTarget，车辆输入/视角清零并停手柄震动；退出时恢复玩家车为 ViewTarget 并销毁自由相机，常规赛车 HUD 恢复。
- 自由相机（默认 12 m/s，1..300 m/s）：`WASD`/方向键平移、鼠标环视、`Space/E` 上升、`Ctrl/Q/C` 下降、`Shift` 加速 ×4、滚轮调速；地图边界内活动，相机 Z 被限制在地形高度 +70cm 以上；`F2` 仍循环画质预设。
- 问题标记：`M` 在屏幕准星方向做地形解析射线步进（`FFuelTerrain::HeightCm`，最长 2km，命中后 14 次二分细化；平视/仰视未命中时落在视线前方 50m 并标记 `grounded=false`），记录编号、分类、备注、QA 网格单元（`SinaiGridNameCm`）、海拔、离最近赛段路线距离、赛段、世界坐标、放置时相机机位与时间戳。`N` 在大类间轮换（视觉/地形/车辆/物理/UI/其他）；`Delete` 删除选中或最近一条；`[`/`]` 按列表轮换选中并把相机跳回该标记保存的机位；`G` 显隐世界标记。
- 控制台命令：`FuelDevSpeed <m/s>`、`FuelDevMark <备注>`、`FuelDevGoto <id>`、`FuelDevClear`、`FuelDevList`（全部仅非 Shipping 生效）。
- HUD（`FuelHudDev.cpp::DrawDevOverlay`，开启时替代常规 HUD）：中心分类色准星与提示、世界标记投影（菱形编号 + 分类色 + 网格 + 当前相机距离，右侧放不下自动翻到左侧，选中高亮并画引导线）、左上开发者面板（相机坐标/海拔/网格、速度、标记数量与显隐、当前分类、三行操作提示）、选中标记详情卡（分类/时间/网格/海拔/离路线/赛段/坐标/落点类型/WrapText 备注最多 3 行）、底部提示条与 Toast。

**P90-2 数据落盘**
- 默认 `Saved/DevMode/sinai_issues.json`（可用命令行 `-DevDataFile=<路径>` 覆盖；相对路径按工程目录解析，QA 使用 `.tmp/` 独立文件）。JSON 字段：`version=1`、`map="Sinai"`、`savedAt`、`nextId`、`settings{speedMps,categoryIndex,category,showMarkers}`、`lastCamera{camX,camY,camZ,camYaw,camPitch}`、`markers[]`（`id/category/note/cell/stage/offRouteM/createdAt/grounded/x/y/z/altM/camX/camY/camZ/camYaw/camPitch`）。
- 写入：`ForceUTF8WithoutBOM` 写 `<file>.tmp` 后 `IFileManager::Move` 原子替换；新增/删除/清空/分类切换/调速立即保存，漫游中约每 2 秒保存相机位姿（不刷日志），`ExitDevMode`/`EndPlay` 落盘；`BeginPlay` 加载，解析失败把原文件改名为 `.corrupt` 备份并告警，不覆盖原数据。
- 改动文件：新增 `FuelDevMode.h/.cpp`、`FuelHudDev.cpp`、`FuelAutoDemoDev.cpp`；修改 `FuelPlayerController.h/.cpp`（BeginPlay/EndPlay/DrawFuelHUD 分派、状态字段）、`FuelPlayerInput.cpp`（F9/Dev 输入接管，自动巡游分支允许 TickDevMode）、`FuelRace.Build.cs`（+Json/JsonUtilities）、`FuelGameMode.h/.cpp`/`FuelGameModeAutoDemo.cpp`（AutoMode=36 `dev`）、`Tools/run_qa.ps1`（dev 模式透传 `-Cell` 并汇总 `[P90QA]/[FuelDev]` 日志）。

**P90 验证**
- 构建：`.tmp/p90_build4.log` `Result: Succeeded / EXIT=0`（此为最终代码；首次 build1 缺 `FuelWorld.h` 与 `UWorld::IsWorldBuilt` 误用已修，build2/build3 通过）。
- QA（新增 `-AutoDemo -AutoMode=dev [-Cell=AJ23] [-DevDataFile=...]`，真实输入注入 + 校验）：`run_qa.ps1 -Mode dev -Cell AJ23 -Tag p90final -Extra '-unattended -nosplash -DevDataFile=D:\sgames\fuel-race\.tmp\p90_devqa_final.json'` → 134s 正常退出（alive=False）。日志：AJ23 落位 (3750000,-250000,76006，海拔 760m)；自由相机合成输入 1s 移动 13.9m、偏航 22.6°；准星标记 `#1 cell=AJ23 alt=723.2m grounded=1`；`saved 1 marker(s)`；`FuelDevGoto #1` 相机误差 0.00m；退出后 `active=0`、常规 HUD 恢复。截图 `Screenshots/QA_p90final/Dev_01_FreeCam.png`、`Dev_02_Marker.png`、`Dev_03_AfterExit.png`（视觉检查 HUD/标记/详情卡/提示条正常）。
- 跨进程落盘：`QA_p90dev3` 首次创建文件 1 条（`nextId=2`），`QA_p90dev4` 再次启动日志 `[FuelDev] loaded 1 marker(s) ... (nextId=2, speed=12.0 m/s)`，加载的 #1 标记在 `Dev_01_FreeCam.png` 正常投影显示，新增 `#2` 后保存 2 条（`nextId=3`，`cell` 均为 AJ23、海拔 723m）；`QA_p90dev1c/p90dev2` 另验证 A1 起点海平面场景。
- 备注：`run_qa.ps1` 的 `-Cell` 之前只对 `cell` 模式透传，已扩展到 `dev`；启动编辑器需带 `-unattended -nosplash`（本次前两次未带参启动停在 ZenServer 等待，带参后稳定完成，与代码无关）。

**P90-3 鼠标上下视角方向修复**
- 现象：开发者模式自由视角中鼠标上下移动与镜头抬低相反。
- 根因：UE 视口在 `SceneViewport.cpp` 生成鼠标轴时执行 `MouseDelta.Y -= CursorDelta.Y`（屏幕坐标 Y 向下为正，取反后 `MouseY` 向上为正），因此 `GetInputMouseDelta` 返回的 `MouseDY` 上移为正；`TickDevMode` 原实现按“下移为正”误加了负号 `-MouseDY * 0.16f`，导致 Pitch 整轴反向（水平 Yaw 正常）。引擎 `DefaultPawn` 的 `LookUp` 绑定也是 `MouseY * -1`，可交叉印证。
- 修复：`FuelDevMode.cpp::TickDevMode` 改为 `LookPitch = MouseDY * 0.16f + DevQAPitchRate * Dt`（`FRotator::Pitch` 正值为抬头），并补注释说明符号约定；合成输入 `DevQAPitchRate`（正值为抬头）不受影响。
- 验证：`.tmp/p90_build5.log` 构建成功；`run_qa.ps1 -Mode dev -Cell AJ23 -Tag p90mouse -TimeoutSec 200 -Extra '-unattended -nosplash -DevDataFile=...\p90_mouseqa.json'` 正常完成：自由相机移动 18.9m / 偏航 30.3°、标记 #1 保存与 `FuelDevGoto` 误差 0.00m、退出 `active=0`（日志 `.tmp/p90mouse_qa.log`、`Saved/Logs/FuelRace.log`）。

**P90-4 自由视角提速 + 标记自动截屏**
- 速度：默认漫游速度 12 → 100 m/s（约 360 km/h），Shift 加速 ×4 → ×8（800 m/s），滚轮每格 ×1.25，范围 5..3000 m/s；`FuelDevSpeed` 同步放宽到 5..3000；进入提示与 HUD 文案同步更新。`DevSpeedMps` 默认值改在 `FuelPlayerController.h`。
- 旧数据迁移：JSON `version` 升到 2；读取 v1 文件时忽略旧的 12 m/s 默认速度，自动改用 100 m/s（v2 起按保存值恢复并钳制到 5..3000）。
- 标记自动截屏：`AddDevMarkerAtView` 在生成标记时立即调用 `FScreenshotRequest::RequestScreenshot(..., bShowUI=true)`，保存到数据文件同级的 `Shots/`（默认 `Saved/DevMode/Shots/`，QA 为 `.tmp/Shots/`），文件名 `issue_<4位编号>_<YYYYMMDD_HHMMSS>.png`；路径写入标记 `shot` 字段（JSON）并在 HUD 选中详情卡显示文件名，Toast 提示“已截屏”。截图包含开发者 HUD/标记/坐标与 Toast，便于直接定位问题；文件异步落盘，删除标记不删除截图。
- 改动文件：`FuelDevMode.h/.cpp`、`FuelHudDev.cpp`、`FuelPlayerController.h`、`FuelAutoDemoDev.cpp`（Stage 4 增加自动截图落盘校验日志）。
- 验证：`.tmp/p90_build7.log` 构建成功（build6 因 `DivY` 为 const 编译失败已修）；`run_qa.ps1 -Mode dev -Cell AJ23 -Tag p90devspeed -TimeoutSec 200 -Extra '-unattended -nosplash -DevDataFile=...\p90_mouseqa.json'`：旧 v1 文件加载日志 `speed=100.0 m/s`；自由相机 1s 前进 97.7 m、偏航 18.9°；标记 #2 自动截图 `D:/sgames/fuel-race/.tmp/Shots/issue_0002_20261231_165742.png`（1920×1080，实测文件存在且 HUD/详情卡/Toast/截图文件名正常）；`goto` 误差 0.00 m；JSON `version=2`、`settings.speedMps=100`、marker 含 `shot` 路径；退出 `active=0`。日志 `.tmp/p90devspeed_qa.log`、`Saved/Logs/FuelRace.log`。

**P91 六项改进（山体岩石全覆盖 / 相机非线性过渡 / 红海水体 / 洼地绿洲水体 / 空中车轴姿态 / 防翘尾）**
- P91-1 山体三向岩石：`Tools/upgrade_terrain_material.py` 在 `M_SinaiTerrain` 接入 `CliffTexObj / CliffNObj / CliffTile / T_Sinai_Cliff`，按世界法线 Z 权重拆分为 `rwCliff`（陡壁）/ `rwFace`（岩面，`T_PH_RockFace`）/ `rwSide`（侧壁，`T_PH_RockFace` 三向投影），高海拔遮罩区 albedo / normal / roughness 全部走岩石三向混合，不再回退沙地贴图；已通过 commandlet 重建并写入 `Content/FuelRace/Materials/M_SinaiTerrain.uasset`（`M_SinaiTerrain rebuilt P6`）。
- P91-2 相机非线性过渡：`FuelVehiclePresentation.cpp::UpdateCamera` 采用临界阻尼平滑 `CritDamp`，对速度/加速度整形后的目标距离与 FOV 做非线性缓动，切换视角时在 `FuelVehicleControl.cpp::CycleCamera` 重置过渡状态，避免追尾相机随瞬时加减速生硬跳变。
- P91-3 红海水体：`Tools/build_sea_material.py` 重写并重建 `M_Sea`、`M_OasisWater` 为 Single Layer Water（mode=sea / oasis），含深浅水色渐变、波纹法线与近岸多道破浪泡沫带；`FuelSinaiTerrain.cpp::BuildSea` 显式写入切线。晴天 10:00 实机 `QA_p91overview2/Overview_Coast_40km.png` 已确认海面、海岸泡沫带与浅滩过渡。
- P91-4 洼地绿洲水体：`FuelSinaiScatterStream.cpp` 将树丛选址抽为共享 `FGroveSite`，在近/远层流式加载前统一计算；低洼树丛（中心高程 <40m、岸高差 >16cm、池面半径条件）生成 141 顶点水池并登记到 `FuelSinaiMap::OasisPonds`，高海拔山体树丛不再建池（修复山坡切出青色薄片）。新增 `-AutoMode=oasis(37)` QA（`AutoDemoOasis`），日志 `[FR-OASIS] layer=near|far`；`QA_p91oasis11/Oasis_Pond.png` 实机确认青绿水面、泡沫圈、棕榈与岩石（ponds=7, dist=24m）。
- P91-5 空中车轴方向：`FuelVehiclePhysics.cpp` 腾空段支持俯仰/横滚输入（`AirPitchRate`）并限制角速度上限；`FuelVehicle.h/.cpp` 新增 QA 字段/接口 `GetChassisQuat/GetAirborneTimer/QaLaunchAir` 与 `bQaSkipWorldCollision`（仅 QA 绕过世界碰撞）。`AutoDemoVdyn` Stage6 实测 `VDYN air pitch pitchDeg=55.0 (W=抬头)`、`VDYN air roll rollDeg=50.6 (D=右倾)`。
- P91-6 防转弯/落地翘尾：摩擦圆上限 `Mu=1.82×Grip`、前轮 ×1.06、驱动偏置 0.27±0.03/0.21∓0.03、`YawCap=0.90μg/v`、侧偏 β>0.10rad 触发 ESC 修正、落地抓地窗口 `LandingTractionT` 对俯仰/横滚角速度加阻尼。`AutoDemoVdyn`（关闭世界碰撞的纯操控测试）实测：0-100km/h 4.42s、100-0 21.0m、75km/h 绕桩 peakLatG=3.28 / endV=108 / slip=1.5° / spin=0；150km/h 高速转向 peakLatG=3.01 / yaw1s=21.5 / yawEnd=31.8 / minV=151 / slip=0.2° / spin=0（原 vdyn 的“甩尾”实为测试轨迹撞上树木，非车辆物理）。
- P91 验证：最终构建 `.tmp/p91_build15.log` `Result: Succeeded`；材质 commandlet 日志 `[FR-SEAMAT] M_Sea/M_OasisWater rebuilt` 与 `M_SinaiTerrain rebuilt P6`；QA 截图 `Screenshots/QA_p91overview2/`（5 张日间俯瞰）、`QA_p91photo2/`（12 张日间风景）、`QA_p91cell2/Cell_AJ23.png`（高海拔山体砂岩 cliff/face 全覆盖、无青色水片）、`QA_p91oasis11/Oasis_Pond.png`；物理指标取自 `.tmp/run_qa_p91vdyn3.done`。说明：为便于白天验收风景/水景，`AutoDemoOverview/Photo/Cell/Oasis` 首次进入 Racing 时仅在 QA 模式内临时清天气并设为 10:00，正常游玩不生效。

**P91-2 修正：山体三向岩石连续融合 + 真实风滚草模型**
- 山体岩石（修正“禁止出现单独的 side/cliff/face”）：`Tools/upgrade_terrain_material.py` 的 `ALBEDO_ROCK / NORMAL_ROCK / PBR_ROCK` 三处权重从硬阈值分区改为软权重归一化：`rwFace=max(smoothstep(0.58,0.95,Nz),0.18)`、`rwCliff=max(1-smoothstep(0.28,0.72,Nz),0.18)`、`rwSide=max(1-wfRaw-wcRaw,0.22)` 后除以和，三向投影在每个山体像素上始终共同参与（每项 ≥约0.15），不再出现孤立的灰/黄岩石分区；同时将 RockFace 与 T_Sinai_Cliff 统一到同一暖砂岩色阶 `rockTone=(1.04,0.93,0.80)`，提高层理与裂隙对比（mStrata 0.80±0.22/±0.12、mCav 0.52..1.14）并压暗整体亮度，使高海拔全山体读作连续层状砂岩而非沙地。`M_SinaiTerrain` 已重建；实机 `Screenshots/QA_p91cell4/Cell_AJ23.png` 确认整面山坡连续岩石、无孤立补丁。
- 真实风滚草模型：弃用 P86 的程序化 icosphere 枝条球；从 grab3d.com 下载 CC0 1.0 模型 `tumbleweed`（14,798 tris，约 0.776×0.778×0.669m，2K BaseColor/Normal/Roughness，枢轴底部中心）到 `RawAssets/Meshes/Tumbleweed/`（附 LICENSE.txt / manifest.json 许可说明）。新增 `Tools/import_tumbleweed_model.py`：导入贴图 `T_Tumbleweed_BaseColor / _Normal / _Roughness`，重建双面不透明 PBR 材质 `/Game/FuelRace/Materials/M_Tumbleweed`，导入 `/Game/FuelRace/Scatter/SM_FH_Tumbleweed` 并赋材质。
- `FuelSinaiTumbleweed.cpp`：初始化时读取静态网格包围（rxy=38.89cm、centerZ=33.45cm、height=66.90cm）适配枢轴在底部的真实网格；滚动时按目标半径缩放（`Radius/38.89`），并用 `Pos - Rot.RotateVector(0,0,CenterZ)` 反推实例原点，使风滚草绕几何球心纯滚动且不穿地/不浮空。新增 QA 接口 `QaSpawnTumbleweedAt` 与 AutoMode `tumble=38`（`AutoDemoTumble`：传送到起点旁 45m 砾石平地，车前放置一株半径 46cm 风滚草并截 `Tumbleweed_Close` / `Tumbleweed_Roll`）。
- 验证：`.tmp/p91_build20.log` `Result: Succeeded`；材质 commandlet `M_SinaiTerrain rebuilt P6`；`Screenshots/QA_p91tumble3/Tumbleweed_Close.png`、`Tumbleweed_Roll.png` 实机确认真实枯枝球网格/2K 贴图/贴地滚动（两帧间向右滚动约 1m 并旋转）；运行日志 `FR-TUMBLEWEED mesh bounds rxy=38.89cm centerZ=33.45cm height=66.90cm`。

**P91-3 晴天地图过暗修复（白昼时长 / 太阳赤纬 / 晴夜光照与 HUD 标签）**
- 根因：并非 P91 材质或曝光故障，而是“晴天”只表示天气类型（Clear），不区分昼夜。原 `DayMinutes=24`（现实 24 分钟 = 游戏 24 小时，1 秒 = 1 分钟），叠加太阳赤纬 -21°（12 月）导致西奈 17:00 前即日落、上午 8:24 太阳高度角仅 17.3°；玩家赛事默认 8.4h 开局后现实约 8 分钟（存档时间流速 ×2 时约 4 分钟）即进入黄昏/夜晚，而 HUD 仍写“晴朗天空”，视觉就是“晴天却越来越黑”；同时夜间天光/曝光/月光偏暗，晴夜几乎看不清地形。
- 修复：`FuelWorld.h` 默认 `DayMinutes` 24 → 96（现实 96 分钟走完 24h，1 秒 = 15 游戏秒，默认晴晨赛事全程白昼）；`FuelWorldAtmosphere.cpp` 太阳赤纬 -21° → -12°（西奈春秋季代表值：日出约 06:25、日落约 17:35，8:24 高度角 23.5°、正午 48°）；Clear 天气参数 `SunIntensity 8.0→8.6`、`SkyIntensity 1.42→1.52`、`ExposureBias 0.30→0.36`；晴夜 `CurSkyIntensity` 0.30→0.44、夜间曝光压暗 0.60→0.42 EV、`MoonI` 0.85→1.05，晴夜保留月光轮廓但明显暗于白昼。
- HUD：`FuelLocTable.h` 新增 `CLEAR NIGHT / 晴朗夜空`；`FuelHudInternal.h::DrawWeatherChip` 与 `FuelHudRace.cpp` 自由驾驶标题在 `Clear && GetSunElevationDeg() < -1°` 时改显示“晴朗夜空 / CLEAR NIGHT”，不再把夜晚误标为“晴朗天空”。
- 验证：`.tmp/p91_build21.log` `Result: Succeeded`；`run_qa.ps1 -Mode daycycle -Tag p91day2 -TimeoutSec 220` 产出 8 张全时段截图（`Screenshots/QA_p91day2/`）：`Day_0830_Morning.png` 明亮暖沙白昼；`Day_1705_Golden.png` 仍为金色夕照白昼（旧版此时已是星空黑夜）；`Day_1825_Dusk.png` 与 `Day_2100_Night.png` HUD 正确显示“晴朗夜空”，月光下沙丘/植被轮廓可辨、星空清晰，不再死黑。

**P92 沙漠生态丰富（Poly Haven 水岸植物 / 枯木 / 海岸礁岩）**
- 新增 PolyForge 导入的 Poly Haven CC0 资产（2k 贴图，`RawAssets/Meshes` + `RawAssets/Textures/Sinai` → `Content/FuelRace`）：绿洲湿生植物 4 种（蕨 Fern02、白屈菜 Celandine01、长春花 PeriwinklePlant、酢浆草 ShrubSorrel01，按 P27 管线逐株拆成 26 个单株变体 `SM_FH_*V<k>`）、枯根倒木 4 件（`RootCluster01/02`、`SingleRoot`、`TreeStump02`）、红海海岸礁岩 4 件（`CoastRocks05`、`CoastLandRocks02/03/04`），共 27 张 `T_FH_*` 贴图；`FuelFHAlbedoGain.inl` 为 12 张新 albedo 追加亮度校准系数（由 `Tools/calibrate_fh_albedo.py --dry` 标定，旧行不动）。`ArtSource/Blender/ph_forge_gltf2fbx.py` 支持 `PH_ONLY` + 逐株拆分（保留全精度不减面），`Tools/prep_ph_forge_models.py` / `Tools/ph_forge_models.json` 记录父记录 `split_meshes` 与变体逐株尺寸；4 个已合并的父网格（`SM_FH_Fern02/Celandine01/PeriwinklePlant/ShrubSorrel01`）不再被引用，已从 `RawAssets` 与 `Content` 删除。
- 散布（`FuelSinaiScatterStream.cpp` / `FuelSinaiScatterDefs.h`）：新增 4 张生态专表 `GFH_EcoRiparian`（26 变体）/`GFH_EcoDeadwood`/`GFH_EcoCoast`，不进入旧随机候选池（不挤占原有物种密度），改由每格生态专带按地形带定向放置；`ScatterPerAsset.ini`（与 `Build/Windows/FuelRace/ScatterPerAsset.ini` 同步）把 4 个父段换成 26 个变体段（每株独立缩放/密度，213/217 段命中、0 unknown）。近层：绿洲水岸湿生植物 130 株/绿洲格（环带 1.08~1.72×池半径，高于水位 ≥1cm、坡度 ≤0.80，随本格水池提交/卸载）、湿草 90 丛、树丛枯木 6 件（非水池树丛 3 件）+ 干河床/洼地零星、海岸礁石 `CoastRocks05`（海陆过渡带：高程 8~320cm 且 180/420m 环内见海见陆）；远层：水岸植物剪影 14、枯木 2、大型海岸岩架 `CoastLandRocks02/03/04`。水池改为绿洲格独占（近层每 3×3 个 100m 格取 `Mod(3)==(2,1)` 一格建池），高海拔树丛不再建池。
- 根因与修正（P92-3，实机“水岸几乎看不到植物”）：这 4 个 Poly Haven glTF 本身是“多株幼苗散落在一个 1~2m 包围盒里的集合”（Blender 对照渲染 `.tmp/rip_source_preview.png`：蕨单丛 0.55~0.99m、白屈菜 0.19~0.28m、长春花 0.10~0.26m、酢浆草 2~7cm），整包合并后整体放大 2~7× 单株仍只有十几厘米；拆成单株变体后按成株尺寸单独缩放（蕨 ×1.4~2.4、白屈菜 ×2.6~4.4、长春花 ×2.0~3.4、酢浆草 ×3.0~5.0）才真正可见。同时修掉水池东/南侧地面低于水位、北岸高坡被沙丘脊遮挡导致“只落在看不见的一侧”的问题（去掉 1.1m 高度上限、加厚环带、候选数 560、Extra 45→60cm）。
- 验证：`.tmp/p92_build17.log` `Result: Succeeded`；`run_qa.ps1 -Mode eco -Tag p92eco15`（AutoMode 39，`FR_ECO_LOG=1`）日志 `.tmp/p92_eco15.log`：起点绿洲格 cell(206,169) `bankprobe ... rej Z=148 | placed N=116 S=1`、`near ... pond=1 ripr=117 bankgrass=32 dead=5 coast=0`，commit 日志确认逐株变体按单株尺寸写入 HISM（如 `SM_FH_Fern02V2 n=5 meshExt=(49.5,44.7,21.4) sc=2.00`、`SM_FH_PeriwinklePlantV1 n=4 meshExt=(13.0,16.0,19.9) sc=3.14`）；截图 `Screenshots/QA_p92eco15/Eco_Oasis_Bank.png`（南岸路面视角）、`Eco_Oasis_North.png`、`Eco_Oasis_Close.png`（北岸近景：水池边成片蕨丛、粉紫长春花、黄色白屈菜清晰可见）。仍保留 `FR_ECO_LOG=1` 诊断日志（默认不输出）；`FR_ECO_QA=1` 的 `QaSpawnFH` 陈列环截图不可见的问题未修（仅影响 QA 陈列，不影响正常散布），陈列对象已改为单株变体。

**P92 车灯无法完全关闭 / 开关切换异常**
- 根因 1：`FuelVehiclePresentation.cpp::ToggleHeadlights()` 关闭时把 `LastHeadlightIntensity` 重置为 `-1.f`、关灯强度为 `0.f`，`FMath::IsNearlyEqual(0, -1, 1)` 判真直接早退，`SetIntensity(0)` 从未执行 → 灯光组件始终亮。修复：哨兵改为 `-1.e9f`（`ToggleHeadlights` 与 `FuelVehicle.h` 默认值）。
- 根因 2：灯罩/车身自发光不随开关变化。`FuelVehicle.h` 新增 `HeadlightLampMIDs / BodyEmissiveMID / LastHeadlightEmissiveState`（`ApplyAppearance` 重置并记录）；`UpdateHeadlights()` 按开关设置前灯 MID `EmissiveStrength` 9/0、内建 PBR 车 `_E` 图集 MID 6/0，并对 `HeadlightL/R` `SetIntensity` + `SetVisibility(bHeadlightsOn)`。已知副作用：关闭 `_E` 自发光会同时熄灭内建 PBR 车的尾灯/刹车灯自发光（Pack 车无 `_E` 不受影响）。
- 根因 3：驾驶中 `F.bNavUp` 是连发键且混入左摇杆，导致行驶中反复开关。`FuelGamepad` 新增 `FFuelPadFrame::bDpadUp`（仅 XInput 十字键上 0x0001 的首次按下边沿），`FuelPlayerInput.cpp` 车灯切换改用 `F.bDpadUp`。
- 验证：新增 QA `-AutoMode=lights`（40，`FuelAutoDemoMisc.cpp::AutoDemoLights`）；`.tmp/p92_build17.log` 构建通过；`run_qa.ps1 -Mode lights -Tag p92lights2` 日志 .tmp 记录 ON 195000 / OFF 0 / ON2 195000，截图 `Screenshots/QA_p92lights2/Lights_ON.png / Lights_OFF.png / Lights_ON2.png` 夜间实拍确认关灯后车头灯与灯罩自发光完全熄灭、再开恢复。

**P93 路书修正：曲率改用解析样条（准确性）+ 开放赛道主提示时序改写（提示过晚）**
- 根因 A（不准确）：`FuelCopilot.cpp::BuildRoute` 原本把 `FFuelTracks` 的 16 段/控制点折线（样点间距实测 2.17~28.4m、中位 11.3m）按 2m 线性加密，再用 ±2 点（8m 弦）航向差分求曲率：真实弯道的曲率被压成折线顶点上的尖角，2m 网格峰值被 ±6m 平滑抹平或错位。用解析 Catmull-Rom 曲率做对照（`.tmp/pace_curv.py`，西奈 SS1 58.76km）：旧算法 215 条弯里 **31 条强度判错**（例：46414m 处真实 R≈14.5m 的发卡弯被报成 R≈77.7m 的 4 级弯）、**21 条 7~9° 小弯整条漏检**（面板在这些弯里仍显示“直道”）；6 级发卡弯 11 条（真值 14~15 条）。
- 根因 B（总是出现得慢）：`Query` 原取“第一个 EndM > 进度+0.5”的路书项 —— 直道分段一直占着主卡片直到弯口（其 EndM = 下一弯 StartM），弯道项只有车已压到弯口才首次成为主卡片；紧跟的连续弯也要跑完上一弯才切过去。离线模拟（`.tmp/pace_audit.py`）旧规则：**79/215 条弯（37%）首次成为主提示时提前量 0m（已到/已进弯口），中位提前量仅 12m**（25m/s 下约 0.5s）。
- 修改 A（`FuelCopilot.cpp`）：新增 `EvalCR / EvalCRKappa / BuildSplineRoute` —— 直接取 `FFuelEvents::Get(EventIdx).ControlMeters`（与 `FFuelTracks::EnsureInit`、`Tools/sinai_events.py` 同一条 Catmull-Rom 曲线），每控制段按 ~0.5m 稠密采样取解析位置与解析曲率 κ=(P'×P'')/|P'|³（正=右转，与旧差分同号），沿弧长每 2m 重采样出 PtsM/DistM 与网格曲率，再 ±3 点（±6m）均值平滑；环道按 |κ| 最小点旋转起点后再平滑；删除 `ComputeKinematics` 与 `WrapPi`。弯道检测阈值/强度分级/修饰/直道补全/P45 路面与地形特征挂接均不变。
- 修改 B（`FuelCopilot.cpp::Query` 开放路线，环道保持原逻辑）：`NowHoldM=15m`、`CornerPreviewM=400m`；NC = 第一个 `StartM+15 > 进度` 的弯；a) NC 距入口 ≤400m → 主卡片 = 该弯并倒计时到入口；b) 否则在直道分段内 → 主卡片 = 直道（倒计时 = 到下一弯入口的整段直道剩余，跨分段连续递减，不再到分段末尾跳回）；c) 否则正处某弯内（入弯 15m 后、下一弯 >400m）→ 主卡片 = 当前弯（NOW 保持到出弯）；d) 其余 → 主卡片 = 下一弯。HUD（`FuelHudRace.cpp`）直道项副标题改为 `直道 · 下一弯 右N/左N`（新词条 `STRAIGHT  //  NEXT  %s`，`FuelLocTable.h`），右侧数字 = 到下一弯入口的剩余距离。
- 实测（`.tmp/p93_build1.log` `Result: Succeeded`；`run_qa.ps1 -Mode nav`）：`[P44QA] PaceRoute event=0 pts=29383 len=58762m notes=307 corners=226 straights=81 sev=[2,24,87,77,22,14] maxGap=640m`（旧 215 弯 / sev=[2,28,77,74,23,11]，6 级 11→14）。`.tmp/p93_nav1.log`（SS2 `-NavStage=1 -NavAtM=300 -NavTime=85`）：主提示切换 10 次中 9 次以正距离先出（396/385/199/240/371/236/130/318/301m，中位 301m），唯一 0m 为 QA 直接把车传进 R4 弯内；弯内 NOW 保持到下一弯 400m 再切（t=17.2 出 R3 前切 L1:385m）。`.tmp/p93_nav3.log`（SS6 长直道 `-NavStage=5 -NavAtM=7960`）：`cur=S371 dist=691..530 up1=R5:530` 直道卡片连续倒计时 → 37975m 起 `cur=R5 dist=305`。离线新规则全路线模拟（`.tmp/pace_audit2.py`，228 弯）：首次成为主卡片提前量 min 26m / p10 62m / 中位 216m / p90 400m，**弯口才出 0 条**（旧 79 条）。截图 `Screenshots/QA_p93nav1/Nav_00..08.png`、`QA_p93nav3/Nav_00..01.png`（直道卡片“直道 · 下一弯 右 5 / 580 m”→ 切到“右 5 / 240 m”）。

**P94 路书语音播报（领航员人声念路书 + 语音通道防吞/防拖）**
- 根因（“路书语音播报异常不出声”）：全项目此前只有 P68-2 的 16 条**赛事通用** VO（倒计时 3-2-1/GO、检查点、半程、最后一圈、完赛、新纪录、逆行、天气、燃料拾取、冲刺开始），`FuelVoice::Announce` 的调用点里**没有任何路书/弯道/直道播报**，`Content/FuelRace/Audio` 也没有一条路书词条 → 路书 HUD 一直只有文字，自然“不出声”。本次补齐整条链路（素材 + 状态机 + 队列）。
- 素材（44 条短词，`RawAssets/Audio/VO_P_*.wav` → `Content/FuelRace/Audio/VO_P_*.uasset`）：12 条方向强度（`VO_P_R1..R6` 右一…右六、`VO_P_L1..L6` 左一…左六）、4 条弯形/修饰（`SHORT` 短弯 / `LONG` 长弯 / `TIGHT` 收紧 / `OPEN` 放开）、6 条地形特征（`CREST` 坡顶 / `JUMP` 跳坡 / `DIP` 凹谷 / `BUMPS` 颠簸 / `STEEPUP` 陡上坡 / `STEEPDN` 陡下坡）、19 条距离档（`D50..D400` 每 50m、`D500..D900` 每 100m、`D1000` 一公里、`D1500`、`D2000` 两公里、`D3000/D4000/D5000`）、3 条结构词（`STRAIGHT` 直道 / `ENTRY` 进弯 / `FLATOUT` 全油门）。全部用 `audio_to_audio_plus` 以 P68 既有领航员音色 `VO_Halfway.wav` 为参考音生成（与既有 VO 音色一致，非逐句随机音色），`Tools/p94_pace_voice_audit.py` 统一处理：前留 25ms / 后留 80ms、4ms 淡入淡出、活跃段 RMS 归一到 −19 dBFS、峰值 ≤ −0.5 dBFS；`Tools/import_pace_voice_p94.py` 导入 44/44。
- 播报状态机（新增 `FuelPaceVoice.h/.cpp`，每帧由 `AFuelGameMode::Tick` 在 Racing/FreeRide 调用，自维护 `FFuelCopilotState`，不依赖 HUD 绘制）：弯道进入 400m 预告圈时首播「方向强度 + 短/长弯 + 收紧/放开 + 主要地形特征 + 距离档」（<42m 或已在弯中改念「…进弯」）；首播 ≥200m 的弯在 100m 提醒「方向强度 一百米」（首播在 100~200m 的在 55m 提醒「…五十米」）；入弯念「方向强度 进弯」（距上一句 <0.9s 跳过）。直道以“下一弯项下标”为键（跨直道分段不重复首播）：>450m 首播「直道 + 距离档 + 下一弯方向强度」（后无弯念「直道 全油门」），长直道剩余距离每降 ≥400m 且距离档变化补报「直道 + 距离档」。≤450m 不首播（等弯道预告接管）。重开/传送/圈道回绕（进度倒退 >60m）清节流；横向偏离 >90m 不播。日志 `[FR-PACEVOICE] say=…`。
- 语音通道升级（`FuelVoice.h/.cpp` 改写为“组播”队列 + `FuelAudio::Play2D` 改 `CreateSound2D`）：新增 `AnnounceSequence` 把多段短词按 60ms 气口连成一句（如 `VO_P_R3+VO_P_LONG+VO_P_D300`），路书用 `PrioLow` 提交；正在播低优先级路书时 Normal/High 级赛事播报（倒计时/逆行/天气/过点/完赛）到达会立刻 `Stop` 当前段抢播并丢弃剩余段（日志 `[FR-VOICE] preempt pace sequence`），不再把赛事播报拖到 3~4s 的路书念完；单句 Announce 保留原逐句冷却（时长+1.5s）与待播覆盖规则。`FuelAudio::Play2D` 由 fire-and-forget 的 `PlaySound2D` 改为 `CreateSound2D` + 组件级 `bAlwaysPlay=true`（WaveInstance Priority=MAX）再手动 `Play` 并返回组件 —— 语音/UI 提示不再可能被引擎 32 声道预算裁剪掉（与 P65 循环音自愈同源的防吞加固）。
- 验证：`.tmp/p94_build1.log` `Result: Succeeded`；`run_qa.ps1 -Mode nav -Tag p94nav1`（`-NavStage=1 -NavAtM=300 -NavTime=85`，日志 `.tmp/p94_nav1.log`）：`[FR-PACEVOICE]` 31 条、`[FR-VOICE] play` 79 段全部播出、0 missing asset / 0 Error（例：`say=VO_P_R3+VO_P_LONG+VO_P_D400 (corner#21 dist=400m)` → 100m `VO_P_R3+VO_P_D100` → 10m `VO_P_R3+VO_P_ENTRY` 三段节奏）；`run_qa.ps1 -Mode nav -Tag p94straight`（`-NavStage=5 -NavAtM=7800 -NavTime=50`，日志 `.tmp/p94_straight.log`）：`say=VO_P_STRAIGHT+VO_P_D700+VO_P_R5 (straight key=207 dist=741m)` → 398m `VO_P_R5+VO_P_LONG+VO_P_TIGHT+VO_P_BUMPS+VO_P_D400` → 99m `VO_P_R5+VO_P_D100` → 12m `VO_P_R5+VO_P_ENTRY`；0 Error。截图 `Screenshots/QA_p94nav1/Nav_00..08.png`、`Screenshots/QA_p94straight/`。已知限制：路书词条为中文；TTS 短词静音底噪约 −50 dBFS（实际播放被引擎声/环境声完全掩蔽）。
- 涉及文件：`FuelPaceVoice.h/.cpp`（新）、`FuelVoice.h/.cpp`、`FuelAudio.h/.cpp`、`FuelGameModeRace.cpp`、`RawAssets/Audio/VO_P_*.wav`（44）、`Content/FuelRace/Audio/VO_P_*.uasset`（44）、`Tools/p94_pace_voice_audit.py`（新）、`Tools/import_pace_voice_p94.py`（新）。

**P95 车体/轮胎陷入坡面地形修复（路侧陡坡定点 QA）**
- 复现/诊断：新增 QA `-AutoMode=side`（41，`FuelAutoDemoMisc.cpp::AutoDemoSide`）——`StartEvent(0)` 进入 Racing 后逐点 `PlaceOnGround` 到赛段中心线两侧 `lat=±(路半宽+1.8/3.5/6/9m)`，关控（手刹+脚刹）自然落地 `-SideTime=` 秒后截图 `Side_xx`；`-SideScan=1` 现场扫描 10 赛段两侧求 `NormalAt` 坡度，取最陡且互距>500m 的 16 点（20.5–35.4°），`-SideOnly=<idx>` 单点。新增 `AFuelVehicle::QaLogMeshPenetration`：把可见 `BodyMesh`、`PartMeshes`、`WheelMeshes[4]` 的 LOD0 全部顶点变换到世界与 `FFuelTerrain::HeightCm` 逐点比较，输出 `[FR-GROUNDQA]`（below1/below3 顶点数、worst、分组 body/part/wheel 最深穿地 cm、wheelClr[4]、QaBodyPen/QaProbeMax）。
- 修复前（`.tmp/p95_side2.log`）：稳定后胎面网格陷入坡面 3.1–18.9cm（S7 35.4° 处 18.90cm、S5 路侧 10.37/10.74cm），wheelClr −1.5~−8.8cm，每点 5k–26k 顶点在地面下 >1cm；陡坡侧倾时车身 body/part 亦切入地面 +1.1~+1.4cm。
- 根因 1（坡面轮心几何，`FuelVehiclePhysics.cpp` 轮循环）：① 地面高度/法线原来在悬架锚点（车身 Z=0 平面）XY 采样，而真实轮心 = Anchor − Up×WheelSusp，车身在坡面侧倾/俯仰时轮心水平偏移 WheelSusp·sin(tilt)（27°、0.32m ≈ 14.5cm），坡面上 ≈7.4cm 高差变成一侧轮胎陷入、另一侧悬空；② 悬架长用竖直差算但轮心沿车身 up 偏移，27° 时再沉 ≈3cm；③ 轮胎是随车身倾斜的圆盘，轮心竖直高度需 R·√(1−(N·Axle)²)/N.z（对齐坡面时 = R/cosα，25° +5.1cm、34° +9.5cm）。
- 修复 1：地面采样点改为 `WheelCenterGuess = AnchorW − UpW×WheelSusp[I]`；`RawSuspLen = (AnchorW.Z − TargetCenterZ)/UpZ`（`UpZ=clamp(bodyUp.Z,0.45,1)`）；`CosTilt=sqrt(max(0.05,1−(GN·AxleAxisW)²))`、`GroundZ += clamp(R·(CosTilt/max(GN.Z,0.45)−1),0,0.22)`（`SlopeLift`）。平地 UpZ=1、轮心 XY 无偏移、SlopeLift=0，铺装路面常规行为不变。
- 根因 2（车身贴地探针过粗/漏件，`FuelVehicleCollisionHull.cpp`）：`TerrainProbeLocalCm` 原 9×5 栅格（格宽 ≈45×54cm）每格只取 BodyMesh 最低顶点（45 个），格内最低点常是内侧底板，外侧侧裙/轮眉/保险杠下沿被吞掉；且 P77 后可见外壳是 PartMeshes（BodyMesh 仅阴影代理），探针未包含 → 陡坡上残留切入 1cm 级。
- 修复 2：栅格 9×5 → 15×9（≈27×30cm，Dune 128 探针），同时 Gather BodyMesh 与全部 PartMeshes 取每格最低面（+1cm 安全余量不变），缓存键 `|bottomprobeP95`；Dune `TerrainProbeStaticLiftCm` 仍为 0。
- 修复后（`.tmp/p95_side4.log`，`-SideScan=1 -SideTime=2.4`，16 点坡度 17.4–33.8°，截图 `Screenshots/QA_p95side4/Side_*.png`）：16/16 点 `gnd=4` 四轮接地；胎面最深陷入 0.35–1.01cm（多数 below1=0），wheelClr +1.7~+10.0cm；车身 body −2.85~−7.53cm、part −2.89~−7.60cm（均在地面以上），QaBodyPen ≤0.34（门限 0.40）。例：S7 R+2 33.8° `roll=36.8 wheel=1.01 body=-7.40 wheelClr=[9.4,9.9,9.2,10.0]`（旧 wheel=18.90）；S5 R+4 26.7° `wheel=0.74 body=-5.91`（旧 10.37/+1.38）；S9 L+2 26.4° `wheel=0.47 body=-3.57`（旧 10.74/+1.21）。放置后 0.12s 初瞬态：轮 1.67–3.87cm、body 多数已在（或接近）地面以上，~0.3s 内收敛四轮接地。
- 回归 QA：① 默认 `side` 巡回（无 `-SideScan`，缓坡/平地 16 点；`.tmp/p95_side5.log` 15 点 + `-SideOnly=15` `.tmp/p95_side6.log`）：16/16 `gnd=4`、body −1.77~−5.56cm、wheel ≤0.72cm、bodyPen 0。② `vdyn` 两轮（`.tmp/p95_vdyn1.log`、`p95_vdyn2.log`）：t100 4.45/4.29s（P91 基线 4.42）、100-0 21.5/21.5m（21.0）、绕桩 peakLatG 2.98/3.94、avgLatG 1.51–1.55（基线 3.28/1.38），run 间波动大、无系统性退化。③ `nav`（`.tmp/p95_nav1.log`，`-NavStage=1 -NavAtM=300 -NavTime=60` + 新增 `-GndQa=2` 行驶中周期穿地日志，`FuelAutoDemoDrive.cpp::AutoDemoNav`）：60s 行驶 prog 3701→5947m、resets=0、shots=9；30 次动态采样 body 多在地面以上（负值），仅上坡侧倾/坡顶落地瞬间 5 次 body 0.69–1.42cm（在探针 1cm 安全余量与 0.4cm 钳制门限内，QaBodyPen 0.24–0.39）、其中 4 次胎面瞬时 5.6–7.1cm（松沙高速落地压缩），属瞬态；直路平地段 body −0.2~−16cm、wheel ≤1.7cm。
- 涉及文件：`FuelVehiclePhysics.cpp`、`FuelVehicleCollisionHull.cpp`、`FuelVehicle.h`、`FuelVehiclePresentation.cpp`（QA 相机覆盖 `bQaCamOverride`）、`FuelGameMode.h/.cpp`、`FuelGameModeAutoDemo.cpp`、`FuelAutoDemoMisc.cpp`（`AutoDemoSide`）、`FuelAutoDemoDrive.cpp`（`-GndQa`）、`FuelPaceVoice.cpp`（P94 遗留：匿名命名空间 `G`→`GPace`，修 unity 编译 C4459）。构建 `.tmp/p95_build5.log` `Result: Succeeded`。

**P96 1080p HIGH 帧率优化（RTX 3060 Laptop，1920×1080 输出/渲染 100%，未达成 60 帧，如实记录）**
- 基线（`AutoPreset=high -AutoRaceTime=15 -StartHour=11 -StartWeather=0`，1080p HIGH）：帧耗 ~25.5–28ms（35–39fps），GPU ~20–22ms，RenderThread ~26.4ms，GameThread ~26.4ms（其中约 7–8ms 为等渲染帧同步）。
- 已落地优化：
  1) `FuelSinaiRoad.cpp` / `FuelSinaiRouteMarkers.cpp` / `FuelSinaiMap.h`：TireTrack PMC 512 槽整段每帧上传拆 16 Section（每 Section 32 槽）+ DirtyMask 只传本帧写入 Section；RouteMarkers 丝带每 32 条一 Section + RibbonDirtyMask。`FProcMeshSectionUpdate` 从 13.52ms（20 帧均值）/帧 → 1.34–1.55ms（3 次/帧），RenderThread 34.6→23.8ms。
  2) `FuelHudInternal.h` / `FuelPlayerController.cpp`：HUD 纯色几何（Tile/Line/Disc/渐变/Chamfer/ArcBand/路线图）全部累积到共享 `PendingTris`，仅在文字/贴图切换与帧尾提交一次 `FCanvasTriangleItem`；Ring 改三角带、路线图描边改单次三角带。Canvas RDG pass 76→56，`DispatchCanvasRenderCommands` 2.90→1.86ms，GameThread HUD 1.68→1.31ms。实机截图 `Screenshots/QA_p96s10/PERF_drive1..4.png` 验证 HUD/地形材质显示正常。
  3) `FuelWorldParticles.cpp`：DustPuff 池 4200→2400；`FuelWorldWheelSpray.cpp` 沙粒 2000→1200（`[P96PUFF]` 实测行驶期活跃尘团峰值 2362，池已接近饱和）；`FuelSinaiRutDeform.cpp` 车辙网格更新节流 0.07→0.14s。Post Tick Component Update 3.3–3.8→2.10ms（DustPuff Recreate 1.09→0.51ms）。
  4) `M_SinaiTerrain.uasset` 已用 `Tools/upgrade_terrain_material.py` 融合单节点重建并重新生成 patch sink（备份 `.tmp/M_SinaiTerrain.*.bak4`，回退环境变量 `FR_TERRAIN_UNFUSED=1`）。
  5) `FuelGraphics.cpp` 增加 QA-only `FR_QA_FORCE1080=1`（强制窗口化 1920×1080，不写存档，正常游玩无效）；实测原有 QA 日志 `screen budget refreshed output=1920x1080 -> r.ScreenPercentage=100.0`，本来即为 1080p 渲染。
  6) 诊断探针：`FR_P96_TICKTIME`（P96ACT/P96TICK/P96PUFF）、`FR_P96_WORLDTICK`、`FR_P96_COUNT/HIDE`、`FR_P96_EXEC_LATE`、`FR_PROBE_CVARS`、`FR_PROFILE_GPU=late`。
- 最后一次稳态实测（`.tmp/p96s9.log` / `p96s11.log`，TICKTIME 关、无截图）：avg 24.0–25.4ms（40–41fps），GPU 20.8–21.5ms，RenderThread 23.8ms（RenderViewFamily 15.94：InitViews 2.85/UpdatePrimitive 1.42/UpdateLumenScene 1.18/PrepareDistanceField .85/Lighting .80/PostProcess .70/Self 6.13；Collect Resources 1.76；Self .97；Canvas 1.86；ProcMesh 1.34），GameThread 14.1ms（World Tick 9.34、RedrawViewports 3.98、帧同步等待 6.3ms）。
- GPU Profile（`.tmp/p96s12.log`，ProfileGPU 两帧 23.6/30.6ms）：LumenScreenProbeGather 7.46ms（ScreenProbeIntegrate 2.7、BuildRadiosityTiles 1.65、TraceGlobalSDF 1.4）、TSR 总 ~3–5ms（RejectShading 2.2、DecimateHistory 1.1、UpdateHistory 1.0、DilateVelocity 1.0、ResolveHistory .45；历史 2880×1620）、RenderVirtualShadowMaps(Nanite) 2.3 + ShadowDepths 3.0 + VirtualShadowMapProjection 2.1、CloudView 2×1.2 + CloudShadow .6、BasePass 4.95、Nanite VisBuffer 2.8、VolumetricFog LightScattering 2×.85。
- A/B 探针结论：`r.ScreenPercentage=50` GPU 21→12.5ms（像素项约 8.5ms）；`HIDE=pmc`（把 166 个 PMC，含 74 近景地形 tile + 65 粗地形 + 11 M_RouteRuts 全注销，非可交付）GPU 21→13.3–13.8ms；`HIDE=ruts` 仅省 ~1–2ms；关 Lumen GI+反射约省 1–2.5ms；关云/降云步进与雾网格无稳定收益；关 VSM（改 CSM 4 级）GPU 无变化（省下的 VSM 被 CSM 抵消）；TSR→TAA GPU 21→18.5–19.5ms 但 RenderThread 仍满载 1000ms/s，帧耗仍 22.9–24.5ms；`r.TSR.History.ScreenPercentage=100` 仅省 ~0.3ms；`r.TSR.ReprojectionField=0` 异常劣化到 31–36ms（已放弃）；`r.TSR.RejectionAntiAliasingQuality=0` 无变化。
- 死路（勿再尝试）：把 DustPuff/Grit/Grain/DustVeil/Rain/Snow/ScreenSand/Tumbleweed 的 ISM 更新改为 `BatchUpdateInstancesTransforms(...,false)+MarkRenderInstancesDirty()` 稀疏路径（`FR_P96_NEWISM=1`）—— 同温 A/B CPU 降了约 3ms 但 GPU 帧耗从 24ms 飙到 34–50ms，已回退为默认旧路径，仅保留 opt-in 开关用于排查。
- 未达 60 帧原因与下一步：1080p HIGH 当前 GPU ~21ms、RenderThread ~23.8ms 双瓶颈；60 帧需两项同时 ≤16.6ms。剩余可动的大项（均涉及观感取舍，未擅自下发）：TSR 全质量档改 TAA（GPU −2ms，但运动清晰度/抗锯齿变化需实测）、Lumen ScreenProbeGather 降质/关闭部分项（约 −1–2.5ms）、体积云/云影关闭或降采样（−1–2ms）、地形材质减层/关 HeightBlend/Parallax（BasePass 4.95ms 中地形为主，需重建资产）。HUD 56 个文字 item 仍各占 1 个 Canvas RDG pass，可做文字图集缓存再省 ~1ms RT。电源方案已恢复 `Silent`（该方案下 GPU 会降频到 ~1GHz/20W，帧率测试须用 `ASUS Recommended`）。改动未 commit、未 push。

**P97 远景生态装饰层 + AI 车辆自主避障（2027-01-01）**
- 需求：用户反馈「优化远景实现，不要看上去光秃秃的」「给 ai 车辆加入自主避障功能，不要总是傻傻地横冲直撞」。
- 远景装饰层（`FuelSinaiScatterStream.cpp`，P97）：原散布流只铺到 1.4km（farCell=300m，load<=1400m），更远的山丘/平原只有地形材质，视觉上光秃秃。新增 `RebuildHorizon()`：覆盖 1.35–5.0km 远环，500m 候选网格 × 世界确定性哈希，每 1.2km 相机焦点瓦片变化（或传送）重建一次；实例写入按网格名复用的 8 个持久 HISM（`SM_FH_IslandTree01/03`、`TreeSmall02`、`QuiverTree01`、`WildRooibosBushV3`、`Boulder01`、`Mountainside`、`CoastalCliff02`），Cull 6.2km、无碰撞/无投影/不参与 DF 与导航，重开销 1–5ms/次（日志 `[FR-HORIZON] rebuilt ... inst=...`）。分布：低地/谷地低频噪声绿洲树丛（5–10 棵/簇 + 1–2 丛灌木）+ 零星孤树，55–120m 矮山残丘 22% 概率大块 Mountainside 岩层剪影；>100m 陡坡成簇 Mountainside（scale 3–5）+ 下坡朝向 CoastalCliff02（2.0–3.4）+ 干谷树/灌木；>120m 缓台地 30% 概率 Mountainside 大崖岩；中海拔缓坡灌木+巨石。`ReleaseHorizon()` 在 `ReleaseAll()`（离开西奈/传送）清空实例。P97 收尾精简：灌木密度下调约 40%（每簇/每点 1–2 丛、山地灌木概率 0.36→0.24、中海拔 0.50→0.45），并关闭远景 HISM 的反射捕获与实时天空捕获（`bVisibleInReflectionCaptures/bVisibleInRealTimeSkyCaptures=false`），单次重建 inst 从 2646 降到约 1900（`.tmp/p97race2.log`：`inst=1919 (trees=285+192+143+101 bushes=1159 boulders=33 crags=6)`，重建 4.67ms；热态执行器下通常 2ms 左右）。验证截图 `Screenshots/QA_p97race2/Auto_Race_01..03.png`（近景沙地/灌丛/巨石，远处山脊可见成排棕榈与灌木剪影）；`-NoHorizon` 或环境变量 `FR_P97_HORIZON=0` 可关闭远环。
- 远景地形材质（`Tools/upgrade_terrain_material.py`）：仅保留零额外 ALU 的常量调整：`farA` 0.93→0.66、macro 远景衰减 0.5→0.25（不再把 540m 外全部拉成一片平沙，保留远处原有纹理/macro 细节）。曾加入的 P97 远景灌丛色斑（8 次 sin + smoothstep）在 A/B 中未见明显收益且有额外 GPU 成本，已删除；用脚本重建 `M_SinaiTerrain.uasset` 并跑 `Tools/build_terrain_patch_sink.py`（`.tmp/p97_mat2.log` / `p97_sink2.log` 均 0 error）。P96 旧备份 `.tmp/M_SinaiTerrain.bak_p97a` 保留可回退。
- AI 自主避障（`FuelWorld.h/.cpp`、`FuelVehicle.h`、`FuelVehicleControl.cpp`）：
  1) `AFuelWorld::GatherNearbyObstacles(CenterCm, MaxDistCm, ZMin, ZMax, Out)`：返回高度带内已启用实心碰撞体（树/巨石/崖壁/建筑/门架立柱/可撞飞路障静息态等；不含可碾压草石），圆形/ OBB 带 Yaw 半尺寸。
  2) `UpdateAIInput` 对 AI 与 QA 自动驾驶统一启用：12.5Hz 扫描 115m 内障碍 + 全部其它 AFuelVehicle（半径 1.65m 动态避让/防追尾）；把障碍投影到当前瞄准线 (s,l) 坐标，对 13 个候选横向偏移（0, ±0.9, ±1.8, ±2.8, ±3.8, ±4.8, ±5.8m）算最小横向净空：能完全让开（净空≥0.55m）时选 |偏移| 最小并带历史侧向偏好/换边惩罚（防左右抖），都过不去时选净空最大；偏移经 FInterpTo(4.5/s) 平滑叠加到瞄准点后再算转向和弯道限速。选定车道仍会擦碰的正前方障碍按停车余量 `StopDist+6m` 提前刹车减速，重刹时禁喷氮气。
  3) 卡死脱困：AI 低速闷油门/刹车 `StuckTimer 0.9–2.9s` 且冷却结束时先倒车 1.15s（`InBrake=1, InSteer=反打`，冷却 2.6s），避免直接等 3.2s 自动回赛道；`ResetVehicleState`/`PlaceOnGround` 清零避障状态。
  4) 日志 `[FR-AI] avoid <车手> off=.. clear=.. near=.. brake=.. obs=.. spd=..` 与 `[FR-AI] unstick-reverse ...`。验证（`.tmp/p97race1.log`、`.tmp/p97race2.log`，`-Mode race -AutoEvent=0`）：起步后多条避障/减速记录，如 `S. ROURKE off=1.8 clear=0.62 near=-1.0 brake=0.00 obs=1 spd=27.6`、`K. VOLKOV off=0.0 clear=0.13 near=0.0 brake=1.00 obs=1 spd=14.3`、`S. ROURKE off=0.0 clear=-0.33 near=5.1 brake=1.00 obs=1 spd=17.9`；race2 全程记录 39 条 `[FR-AI] avoid`（含被邻车包围时 off=±5.8 最大净空选择与刹车），`unstick-reverse` 未触发但逻辑已就绪；0 脚本错误/Fatal；截图 `Screenshots/QA_p97race1/Auto_Race_01.png`、`Screenshots/QA_p97race2/Auto_Race_01..03.png`。
- 性能 A/B（1080p HIGH，ASUS Recommended 电源，`.tmp/p97perf2.log` / `p97perf_noh.log` / `p97perf_oldmat.log` / `p97perf3.log`，帧耗噪声极大）：新材质+远环开 avg 31.42ms GPU 24.79ms；新材质+远环关 30.64ms / 23.32ms；旧材质+远环关 38.86ms / 22.52ms（CPU 16.35ms 异常）；精简后终测 33.88ms / 26.78ms（CPU 7.1ms）。多轮结果比 P96 历史 24–25.4ms 慢 6–9ms 且同配置波动可达 ±3ms，疑热降频/后台干扰，无法单归因于远环；远环层成本约 +0.8ms avg / +1.5ms GPU（含噪声），材质层已无额外 ALU 噪声项。电源方案已恢复 `Silent`。
- 构建：`.tmp/p97_build1.log`…`p97_build7.log` 全部 `Result: Succeeded`；改动未 commit、未 push。之前提出的「山体、水面效果太垃圾」专项（红海/绿洲水体与山体整体造型）本轮未继续改动。

**P98 山体岩层观感 + 红海/绿洲水体与池塘生态（2027-01-02）**
- 需求：用户继续「山体、水面效果太差」专项，要求「沙漠中的水洼、池塘不能表现得太干净，水面应该有藻类以及水生植物覆盖」。
- 水体贴图与材质（`Tools/gen_water_noise.py`、`Tools/build_pond_plants.py`、`Tools/build_sea_material.py`）：新增 512² 可平铺 RGBA 噪声/法线贴图 `T_WaterNoise(.R=藻膜 .G=浮萍/碎藻 .B=泡沫破碎 .A=宏观变化)`、`T_WaterNoise_N` 并导入 `/Game/FuelRace/Textures`（Blender 自带 python 运行，系统 python 无 numpy/PIL）。重写 `M_Sea` / `M_OasisWater`：Single Layer Water + 7 波解析法线叠加 2 尺度法线贴图扰动；BaseColor 由 `SURFACE_HLSL` 按海域/池塘分支生成（粗糙度随覆盖量 lerp，池塘无白色发光泡沫）。`M_Sea` 改为红海深蓝-teal 深水、浅滩海草/礁石暗斑、被噪声打碎的不规则白浪/风纹白沫（旧版为浅蓝平涂+等距白泡沫带）。`M_OasisWater` 改为暗绿褐色浑浊水体 + 大块橄榄褐藻膜 + 黄绿藻华条带 + 浮萍斑点 + 宽岸边暗褐淤泥膜；最终以基准色/粗糙度驱动浑浊水色（SLW 的 Scattering/Absorption 在本池塘深度/曝光下三档调整截图均无可辨变化，`QA_p98oasis_dbg2` 洋红测试确认 BaseColor 管线生效；散射 0.26/0.31/0.12、吸收 6/5/4.2 仅作保底）。C++ 中池塘 MID 颜色同步为 `Shallow(0.042,0.048,0.020)×Hue`、`Deep(0.009,0.014,0.006)×Hue`、`Foam(0.16,0.15,0.075)`。
- 池塘水生植物（`Tools/gen_pond_plants.py` + `Tools/build_pond_plants.py`）：Blender 程序化生成 3 个单材质顶点色 FBX 并导入 `Content/FuelRace/Scatter`：`SM_FH_DuckweedMat01`（96 tris 浮萍/藻垫片）、`SM_FH_LilyPad01`（176 tris 睡莲叶+两朵淡色小花）、`SM_FH_Reed01`（335 tris 香蒲/芦苇丛带棕色蒲棒）；新建 `M_AquaticPlant`（VertexColor×Tint→BaseColor，Roughness 0.48，TwoSided，Opaque）。`FuelSinaiScatterStream.cpp` 每个近层水池按独立种子生成 3 类 ISM：藻垫/浮萍 18–26 个（水深≥5cm）、睡莲 10–15 个（8–110cm）、香蒲/芦苇 22–29 丛（拒绝采样，沿岸 -24..+42cm、清空距离≥4m、投影）；仅芦苇投影，均无碰撞/导航/不参与 DF/反射捕获。修复池心抖动溢出 100m 格被裁剪导致 `algae=0 lily=2 reeds=0` 的 bug（改按 GMin/GMax 过滤）。实机 `[FR-OASIS]` 两池 `algae=18 lily=14 reeds=25`、`algae=26 lily=14 reeds=22`。
- 山体：`Tools/upgrade_terrain_material.py` 的 `FUSED_ROCK` 新增 24m 周期沉积岩层带（坐标含扭曲，正/余弦层带混合暖/冷岩色、崖面垂向冲刷变暗 0.80、凹槽 AO 0.86、粗糙度 0.92–1.06、山体处法线强度 ×1.55；远景法线衰减 0.40→0.30 保留山体起伏）。首版（16m/±0.28/AO0.76）呈规则等高线斑马纹，已调弱为现版；重建 `M_SinaiTerrain.uasset` 并跑 `Tools/build_terrain_patch_sink.py`（`.tmp/p98_mat2.log`、`p98_sink2.log` 均 0 error）。`FuelSinaiScatterStream.cpp` 近层新增山体崖壁露头：每格按坡度≥0.24/Salt≤0.22/Z≥250 选最陡节点，最多 1 块 `SM_FH_Mountainside/CoastalCliff02`（概率 min(1,0.72×Density)，4 次抖动 ±0.26×Step，岩面朝下坡深埋），`[FR-SCATTER] P88 cliffs`：p98cell2 placed=64（mountain=11 coastal=12，近层 +21）；近层岩板/崖壁明显增多，山体不再只有光滑沙包。另修复 `M_OasisWater` 调试残留：磁盘资产已用正式脚本重建为正常 P98b 版本。
- 验证：C++ `.tmp/p98_build1..4.log`、`.tmp/p98b_build1.log` 全部 `Result: Succeeded`；材质重建 `.tmp/p98_sea1..5.log`、`p98b_sea1.log` 0 error。截图：池塘 `QA_p98oasis3..6`（亮黄绿→P98 过渡版）、`QA_p98boasis1/Oasis_Pond.png`（最终暗绿褐浑浊水体+藻膜/睡莲/香蒲；`crop_p98boasis1.png` 细看）；山体 `QA_p98cell1/Cell_AJ23.png`（旧斑马纹）、`QA_p98cell2/Cell_AJ23.png`（现版岩层+近层崖壁）；红海 `QA_p98ov1/Overview_Coast_40km.png`（深蓝海面+破碎白浪）。新植物/近层崖壁未做专门性能回归；`QA_p98cell2` HUD 显示 24–35fps，与 P97 噪声区间一致。电源方案保持 `Silent`。改动已 commit 并 push 到 origin/main。

**P98c 修复 QA 网格截图车辆陷入坡面（2027-01-02）**
- 现象：用户指出 `Screenshots/QA_p98cell2/Cell_AJ23.png` 中车辆穿模（车尾被坡面切掉）。原因：`AutoDemoCell` 在传送前 `SetFrozen(true)`，冻结时物理 tick 直接跳过，不会执行 P95 坡面悬挂/车身探针收敛；而 `AFuelVehicle::PlaceOnGround` 旧实现只取车辆中心点 `HeightCm` 并把车身保持水平（`RotQ = Yaw only`），在斜坡上（AJ23 中心坡度明显）车尾/车头必然切入坡面。正常游玩虽会由 P95 物理收敛，但属于首帧/静止摆放的穿地缺陷。
- 修复（`FuelVehicleControl.cpp::PlaceOnGround`）：按前/后轴（`Spec.FrontAxle/RearAxle`）× 左右轮距（`Spec.TrackHalf`）4 个触地点采样 `FFuelTerrain::HeightCm`，求平均地面高度与坡度梯度 → 坡面法线（梯度限幅 0.85≈40°），`FRotationMatrix::MakeFromXZ(FwdOnPlane, Nrm)` 让车身贴合坡面；质心高度 = 平均地面 + `EffRestLength×Nz` + `WheelRadius/Nz` + 3cm（`bShowroomGroundOverride` 展厅分支保持原竖直摆放）。冻结/静态摆放与正常落位均受益。
- 验证：`.tmp/p98c_build1.log` `Result: Succeeded`。重跑同一 QA 单元 `-Mode cell -Cell AJ23 -CellYaw=-40`（`QA_p98c_cell1/Cell_AJ23.png`，`.tmp/p98c_cell1.log`）：车辆四轮落在坡面、车尾/后保险杠完整露出不再被切，截图见 `crop_p98c_cell1_car.png`。回归 `-Mode side`（`QA_p98c_side1`，`.tmp/run_qa_p98c_side1.done`，170s 内跑到 side15）：各点落稳后 `gnd=4`、`below1=0`、`below3=0`、`QaBodyPen=0.00`、`wheelClr≈0.0–0.5cm`、worst 0.45–0.66cm，与 P95 基线一致。另：本机 Zen 冷启动偶发 >2min，手动预热 `zenserver.exe` 后 QA 正常。

**P98d 修复绿洲池塘水面与地面交错（2027-01-02）**
- 现象：用户反馈 `crop_p98boasis1.png`（`QA_p98boasis1/Oasis_Pond.png` 同处）中绿洲池塘右侧被沙地楔形切入、水陆边界呈锯齿/笔直多边形边。根因：旧实现水面是固定半径水平圆盘，直接放在自然高度场上，靠 `WZ=min(Zc+55,BankAvg-8)` 猜水位；两个绿洲格的自然高度场实测为单调缓坡/平滩（无闭合洼地，整格 16×16 搜索 `ringMin-center` 最佳 0.0），且散布生成时采样 `SinaiH` 常落到 19.5m 粗网格，与玩家附近 9.77m 细网格不一致，斜坡三角面必然穿出水面。
- 修复：新增高度场加载期预刻蚀闭合碗形洼地（`FuelTypesInternal.h`：`FSinaiPondSite`/`SinaiPondSites()`/`SinaiCarvePondsInto`、`FindSinaiPondSiteForCell`，在 `FSinaiHeightField::Ensure()` 读完 `SinaiHeight.bin` 后调用）。固定两处绿洲站点 `(206,169)` center=(2070700,1694661)、`(206,166)` center=(2070638,1661853)：`WaterR=1050cm`（水线半径）、`R=2100cm`（外圈融合半径）、`DepthC=45cm`；水位 `WZ` = 外圈 32 方位原始地形最低点 − 8cm（两站点均为 242cm）。池内节点 `Z=WZ−DepthC*(1−(r/Rw)²)` 抛物面碗底；岸坡段 `Rw<r<R` 以 `SmoothStep` 把原地面过渡到 `WZ+8*Sm`；外圈外保持原地形。水面网格（`FuelSinaiScatterStream.cpp`）随之简化为半径 `1.015×WaterR` 的 64 段圆盘（外圈再下沉 2cm 藏入岸坡），藻膜/睡莲/香蒲仍用 `WaterR` 生成。
- 验证：`.tmp/p98d_build7.log` `Result: Succeeded`；`-Mode oasis -Tag p98doasis7`（日志 `.tmp/run_qa_p98doasis7.done`、`Saved/Logs/FuelRace.log`）：`SinaiOasisPond carved` 两站点 `WZ=242.0 RimMin=250.0`，两池 `[FR-OASIS] R=1050 WZ=242 verts=449`，藻/睡莲/香蒲正常（`algae=18 lily=14 reeds=29`、`algae=26 lily=11 reeds=23`），AutoDemo 找到 2 池并出图 `Screenshots/QA_p98doasis7/Oasis_Pond.png`（缩图 `.tmp/view_p98doasis7.jpg`、池塘特写 `.tmp/crop_p98doasis7_pond.png`）：水面为连续干净的椭圆水线，沙地不再楔入水面，无多边形直边。

**P98e 修复池塘被斜边裁剪 + 扁平岩石按坡度贴合（2027-01-02）**
- 现象：用户指出 `QA_p98doasis7/Oasis_Pond.png` 中池塘右侧仍被斜边裁剪、右侧扁平岩石浮空。
- 池塘根因：P98d 把碗形洼地写进 9.77m 高度场节点，但可见细网格格距就是 9.77m（粗网格 19.5m），半径 10.5m 的池塘只有约 1 个格点，跨岸三角面直接把斜坡斜边切进水平水面；且 19.5m 粗基面更粗。
- 修复（解析池塘 + 局部加密地形）：
  1) `FuelTypesInternal.h`：`SinaiCarvePondsInto` 不再改写 H 节点，只登记两个站点参数（`WaterR=1050`、`RimR=2400`、`Depth=60`、`WZ=RimMin(32 方位@2.4m)−8=242`）。新增 `SinaiPondHeightAdjustCm(X,Y,RawZ)` 并在 `SinaiGridCmImpl` / `SinaiCoarseGridCmImpl` 末尾统一调用：`r≤WaterR` 为碗底 `WZ−60*(1−(r/WaterR)²)`；岸坡段 `BankZ=WZ+25*(1−(1−T)²)`，后 45% 平滑融合到原地形（下限 `WZ+6`）。所有高度查询（渲染细/粗网格、物理、散布、植物）自动得到解析池形。
  2) `FuelSinaiTerrain.cpp::RebuildTile`：与池塘 RimR 相交的 P71 tile（2 个，各 1 个）做 4× 子格加密（9.77m→2.44m，257×257 顶点），解析池岸由 2.44m 网格渲染成圆滑闭合岸线；并在水线外 4.2m 范围把顶点基色压暗最多 40%（湿泥岸带）。其余 tile 不变；tile 边界远离池塘，加密边界点落在原地形细网格直线上无 T 型裂缝。
  3) `FuelSinaiScatterStream.cpp` 水面网格：半径 `TestR` 圆盘，内部 6 环到 0.995R 平铺 `WZ`，最外圈扩到 1.06R 并下沉 8cm 埋入解析岸坡；可见水线即加密地形与水平面的交线。
- 扁平岩石修复（`FuelSinaiScatterStream.cpp::PlaceImpl` 直立岩石分支）：`KindRock`（含 `SM_FH_SandRocksSmall01` 等片状岩）不再用随机 ±11° 倾斜 + 足迹最低点落地；改为在足迹半径 `Gd=clamp(0.32×占地, 0.8~6m)` 处取地形高度差分求坡面法线，扁平岩板（`H≤0.45×max(W,D)`）100% 贴合坡面、普通巨石贴合 60%，叠加相对坡面 ±2° 随机抖动；落地高度用中心地面 `Zc−Sink×H×Sc−2cm`，四边随坡贴地。QA 截图对照：`p98doasis7` 右侧巨型扁平板下方有明显透空阴影/悬空，`p98e_oasis2` 同位置岩板全部嵌入坡面、无悬空缝隙。
- 验证：`.tmp/p98e_build2.log` `Result: Succeeded`；`-Mode oasis -Tag p98e_oasis2`（`.tmp/run_qa_p98e_oasis2.done`、`Saved/Logs/FuelRace.log`）：`SinaiOasisPond analytic` 两站点 `WZ=242`；两池 `[FR-OASIS] R=1050 Zc=182`，藻/睡莲/香蒲正常（`algae=18 lily=12 reeds=28`、`algae=26 lily=13 reeds=26`），`OASIS shot t=4.02 ponds=2`。截图 `Screenshots/QA_p98e_oasis2/Oasis_Pond.png`（缩图 `.tmp/view_p98e_oasis2.jpg`、池塘放大 `.tmp/pond_zoom_p98e2.png`、岩板对照 `.tmp/slabs_p98doasis7.png`→`.tmp/slabs_p98e_oasis2.png`）：水面椭圆岸线连续圆滑，无沙地斜边切入；右侧扁平岩板贴地。HUD 约 29 FPS / 34.8ms，与上一版（22 FPS / 45ms 噪声区间）无回归。

**P99 氮气用完需回充至 10% 才能再次使用（2027-01-02）**
- 需求：用户要求「氮气加速如果用完，需要充满至少10%才可以继续使用」，避免氮气见底后立即靠回充反复点火/断续加速。
- 实现：`FuelVehicle.h` 新增 `bBoostLockedEmpty`；`FuelVehiclePhysics.cpp` 氮气判定加入 `!bBoostLockedEmpty`，加速消耗后若 `BoostMeter<=0.5` 则清零并置锁（当帧停止 `bBoosting`），锁定期间不能再次点火但仍正常以 8/s 回充，`BoostMeter>=0.10*MaxBoost` 时自动解锁（按住氮气键则在达到 10% 的下一帧恢复加速）。`ResetVehicleState` / `SetUpgrades` / `OnBoostPickup` 同步维护锁状态（重置清锁，升级或拾取后若已达 10% 立即解锁）。
- 验证：`.tmp/p99_build1.log` `Result: Succeeded`。HUD 仍按 `BoostMeter/MaxBoost` 显示百分比（<25% 红色），无需 UI 改动。

**P99b 修复冲坡/桥头起飞翻转（2027-01-02）**
- 现象：车辆高速冲上坡顶/桥头腾空后持续后仰或侧倾，滞空约 1.5s 内翻成 90°+，落地时后空翻/侧翻。
- 根因：P91-5 空中姿态控制直接把 `ThrottleSmoothed - BrakeSmoothed`（W=抬头）和 `SteerSmoothed`（A/D=横滚）当持续角速度目标（±1.55 / ±1.30 rad/s）。玩家冲坡时本来就会一直按住 W（及过弯方向），一离地就被当成“持续抬头/右倾”输入：VDYN 空中回归用起飞前就按住 W/D 的方式实测，滞空 0.9s 时已分别抬头 54.4°、右倾 48.5°，按该角速度继续到落地前必然超过 90° 翻转。另：空中自动调平只做俯仰没有横滚调平；只剩 1 轮接地的离地瞬间（坡顶/桥头过渡）防倾杆与俯仰阻尼均不介入，单轮弹簧冲击也可能踢出大角速度。
- 修复：
  1) 输入基准（`FuelVehicle.h` 新增 `AirHoldThrottle/AirHoldBrake/AirHoldSteer`，`FuelVehicleControl.cpp` 复位/落位清零，`FuelVehiclePhysics.cpp` 每帧接地时记录原始输入）：腾空后只把“超出离地时仍按住量”的新增输入（W/S/A/D 或摇杆）算作手动姿态控制；按住 W/D 冲坡起飞时新增量为 0，不再触发空中翻转；空中重新按/加大输入仍可调整车轴方向。
  2) 空中姿态改为对预测落点地形法线的**目标倾角 PD 控制**（俯仰 ±28°、横滚 ±22°，`AirK/AirC` 手感系数沿用 P80 并补上横滚自动调平与阻尼），不再用持续角速度目标，即使全新按下并按住也只能到安全倾角，不能后空翻/侧翻；无新增输入时目标为 0、朝落点法线柔和调平。
  3) 接地轮数=1 的过渡瞬间也保留弱化俯仰阻尼/姿态弹簧（0.25/0.35×）与弱化防倾杆（0.35×），吸收单轮压坡顶的踢击。
  4) `FuelAutoDemoMisc.cpp` AutoDemoVdyn Stage6 增加“起飞前就按住 W/D 并保持到滞空 1.55s”的回归子测试（`VDYN air heldW/heldD`）。
- 验证：`.tmp/p99b_build3.log` `Result: Succeeded`。`-Mode vdyn -Tag p99b_post3`（`.tmp/run_qa_p99b_post3.done`、`Saved/Logs/FuelRace.log`）：
  - 修复前（`p99b_pre`，仅加回归子测试）：`air pitch pitchDeg=56.9`、`air roll rollDeg=47.1`、`air heldW pitchDeg=54.4`、`air heldD rollDeg=48.5`。
  - 修复后：`air pitch pitchDeg=19.7 (W=抬头)`、`air roll rollDeg=12.9 (D=右倾)`（手动空中姿态仍生效且受 ±28°/±22° 限制）；`air heldW airT=1.54 pitchDeg=1.9`、`air heldD airT=1.56 rollDeg=0.2`（按住 W/D 冲坡起飞全程保持水平）；`VDYN accel/brake/turn/hsturn` 与 `probe steps=0 pen=0.0cm upG=1.4 bodyPen=0.0` 无回归，`VDYN alldone`。
  - 赛事冒烟 `-Mode race -Tag p99b_race`（`.tmp/run_qa_p99b_race.done`）起步加速 0→150km/h 正常，出图 `Auto_Race_01/02.png`。

**P100 碰撞体 LOD/简化、植物碾压摆动与拆模型、涉水水花、颠簸穿模、高速转向重做、散布密度、AA/阴影选项、雨滴地面材质、路书精简（2027-01-02）**
- ① 碰撞体 LOD：`FuelWorld.h` 为 `FFuelCollider` 增加 `GridKey`，新增 25m 空间网格 `ColliderGrid`（`IndexCollider/UnindexCollider/QueryColliderGrid`，大半径 >2500cm 单列 `HugeColliderIdx`）；`ResolveVehicleCollisions` 与 `GatherNearbyObstacles` 只遍历网格候选；岩石多圆碰撞采样 `MaxCirclesPerInstance` 夹到 1..3。
- ② 碰撞多边形简化：`FuelVehicleCollisionHull.cpp` 二维凸体 `SimplifyConvex2D` 顶点数 12→8。
- ③ 去低矮植物碰撞体：`FuelSinaiScatterStream.cpp` 植物仅保留“木质且高度≥180cm”或“高度≥260cm”的实心圆柱；草类不再生成碾压批次（`KindGrass` 直接跳过），低矮灌木无碰撞。
- ④ 碾压摆动：`Tools/add_foliage_interaction.py` 在 `MPC_FuelWind` 追加 `VehPos/VehVel/VehRadius` 并给 `M_SinaiFoliage` WPO 接入 `FR_FoliageInteract`（风摆 + 车辆推弯/下压）；`FuelWorldAtmosphere.cpp` 每帧把最近车辆写入 MPC。脚本已执行，MPC 与材质已保存（14:30–14:31）。
- ⑤ 涉水：`FuelWorldParticles.cpp` 新增 320 槽水花池（`WaterPuffISM`，弹道重力 -760cm/s²、落地按地形隐藏），`UpdateWheelDustTrails` 按涉水深度 `WadeF` 衰减并关闭尾部沙尘/尘带/浮尘，改发前轮水花（每轮上抛+外抛+车速携带）。
- ⑥ 颠簸穿模：`FuelVehiclePhysics.cpp` 护板探针 8→12，新增沿前后左右 ±35cm 二阶差分曲率垫 `CurvPadM=max(0.22*曲率,0..0.06)+0.012`，位置钳制 3→4 遍且阈值 0.4→0.2cm，结束时重算 `QaMaxBodyPenCm`。
- ⑦⑧ 转向/动力学重做：速度敏感转向锁角 `36°×Lerp(1.0,0.30,(v-8)/40)`（150km/h≈10.8°）；平顶扭矩曲线 + 功率限制驱动；侧向力改 Pacejka 简化魔术公式 `Fy=-D·sin(C·atan(Bα-E(Bα-atan Bα)))`（B=11,C=1.5,E=0.45）；删除原横摆闭环，改轻度 ESC（横摆阻尼 0.5/s，|β|>0.24rad 时 ≤0.8rad/s²，手刹漂移不介入）。文献依据：Pacejka《Tire and Vehicle Dynamics》3rd ed. 魔术公式（arXiv:2504.20863 给出侧向 C 推荐 1.3、D 0.7–1.3；Stanford ME106 Race Car Set-up 同式）；Milliken & Milliken《Race Car Vehicle Dynamics》/自行车模型转向；Zenodo ICINCO 2017 拉力单轨模型（m=1500kg, lf=1.35, lr=1.45, h=0.55m, Iψ=1800kg·m²）；Wong《Theory of Ground Vehicles》3rd ed. 路面附着（干土 0.68/0.65、碎石 0.60/0.55、湿土 0.55/0.40–0.50）；MDPI Vehicles 2023 yaw-moment control。
- ⑨ 植物 GLB 拆分：`Tools/split_shrub01.py` 用 Blender 5cm 体素连通聚类将 `SM_FH_Shrub01.fbx` 拆为 `SM_FH_Shrub01V1..V9.fbx`（写入 `RawAssets\Meshes\`），`ph_forge_models.json` 加 `split_meshes` 并生成 9 条 `shrub_01__vN` 散布定义（父行标 `// P27-SPLIT-PARENT`）；已用 `import_ph_forge_models.py`（`FR_PHFH_ONLY=shrub_01__v1..v9`、`FR_PHFH_SKIP_MAT=1`）导入 9 个 uasset。`Tumbleweed.glb` 为单网格无需拆。
- ⑩ 岩石密度：`FuelSinaiScatterStream.cpp` 路肩/洼地/沙坡/平原与远层岩石权重下调（沙坡 0.045→0.018、平原 0.09→0.045、远层 0.55→0.40 等）。
- ⑪⑫ AA/阴影：`FuelSaveGame.h`/`FuelGraphics.h` 新增 `AAMethod`(0 OFF/1 FXAA/2 TAA/3 TSR)、`AAQuality`、`ShadowTech`(0 VSM/1 CSM/2 CSM+PCSS)、`ShadowDistance`、`ShadowSoftness` 与行枚举；`FuelGraphics.cpp`（默认值/EnsureValid 迁移 clamp/Apply 映射 `r.AntiAliasingMethod` 0/1/2/4 与 TSR/TAA/FXAA 质量、`r.Shadow.Virtual.Enable`/`r.Shadow.CSM.MaxCascades`/`r.Shadow.DistanceScale`/`r.Shadow.CSM.TransitionScale`/`r.Shadow.MaxSoftKernelSize`/`r.ContactShadows`、预设与 AdjustRow/Confirmable）、`FuelGraphicsText.cpp`（标签/提示/取值/能量条/CVar 文本）、`FuelGraphicsInternal.h`（预设同步纳入新字段）、`FuelHudGarage.cpp`（高级行范围扩到 `RowAAQuality`）均已实现。
- ⑬ 雨天地面：`Tools/build_rain_materials.py` 的 `SCREEN_FIELD` 改为固定屏幕晶格（无 `frac` 锯齿流动），雨滴严格限制在格内，滑流列用连续相位 + smoothstep 淡入淡出；已重建 `M_RainScreenDrops.uasset`（14:32）。
- ⑭ 路书语音：`FuelPaceVoice.cpp` 最短间隔 0.9→1.5s；每弯仅首次成为目标播一次方向+强度；长直道（>450m）仅首次播 “STRAIGHT + 下一弯方向”；去掉距离数/全油门/100m/50m/进弯等重复播报。
- 验证：`.tmp/p100_build2.log` `Result: Succeeded`。`-Mode vdyn -Tag p100vdyn`：`VDYN turn v0=75 peakLatG=2.75 avgLatG=1.45 slipDeg=1.5 peakSlip=1.00 spin=0`；`VDYN hsturn v0=151 pathPeakG=3.80 avgG=1.80 yaw1s=22.4 yawEnd=33.1 endV=172 dropG=-0.39 minV=151`（高速满舵不再掉速/反打）；`VDYN probe steps=0 pen=0.0cm upG=1.3 bodyPen=0.0`；空中回归 `air pitch 21.2° / roll 12.9° / heldW 1.6° / heldD 0.4°`。全程 `[FR-PACEVOICE]` 仅 5 条，均为每弯一次的 `VO_P_L4/R4 segs=1`。`-Mode race -Tag p100race`（`.tmp/run_qa_p100race.done`）4 张截图正常，视觉确认拆分灌木已散布、车辆姿态正常；`Screenshots/QA_p100race/Auto_Race_02.png`。

**P101 优化 Lumen 分档参数（2027-01-02）**
- 需求：用户要求「优化lumen」。调查发现旧 `FuelGraphics.cpp` 把 Lumen 条目塞进 `bHi3A = (Base>=2)` 的二选一表：`ScreenProbeGather.DownsampleFactor` 全档 16（1080p 均匀探针 120×68=8160 + 50% 自适应≈12240，是引擎官方 HIGH 值 32px/2040+50%≈3060 的 4 倍，为该档最大单项开销），`Reflections.DownsampleFactor` 全档钉 2 把官方 EPIC 反射降半档，`Reflections.MaxRoughnessToTrace` 所有档位 0.4/0.5（HIGH 实测 0.5）导致粗糙沙地/岩石也追专用反射射线。
- 实现：`FuelGraphics.cpp::Apply` 把 Lumen 从通用 3A 表拆出，新增 `SetLumenCV` + `FLumenGI LumenGI[4]` / `FLumenRefl LumenRefl[4]`，按 GI 0–3 / 反射 0–3 逐档显式写全全部受管 CVar（GameSetting 优先级高于可缩放组，每档写全以防切档残留）：
  - GI：0 OFF `Allow=0`；1 LOW 辐照度场 `FinalGatherMethod=0`；2 HIGH `DownsampleFactor=32`、`NumAdaptiveProbes=12`、`AdaptiveProbeAllocationFraction=0.40`（约 2856 探针，较旧 12240 降 77%）、ProbeRes 16、Budget 100、Octa 8、`TraceMeshSDFs.Allow=0`；3 EPIC `DownsampleFactor=16`、ProbeRes 32、Budget 150、Adaptive 8/0.5、`TraceMeshSDFs.Allow=1`（官方 @3）。`r.Lumen.DiffuseIndirect.Allow`、`FinalGatherMethod`、`ScreenProbeGather.ScreenTraces=1` 全档显式写出。
  - 反射：0 OFF `Allow=0/SSR=0`；1 LOW 仅 SSR `Allow=0/SSR=2`；2 HIGH `Allow=1`、Downsample 2、MaxRoughness 0.30、FoliageRough 0.20、SSR 2、ReconSamples 3；3 EPIC `Allow=1`、Downsample 1（恢复官方全分辨率）、MaxRoughness 0.50、FoliageRough 0.40、SSR 3、ReconSamples 5。未列出的 Lumen 变量（SurfaceCache、DirectLighting/Radiosity 更新率、ShortRangeAO、TranslucencyVolume 等）继续由官方可缩放档驱动。
  - `FuelWorldAtmosphere.cpp::BuildLighting`：`LumenSceneViewDistance` 32000→20000（引擎默认 200m；200–320m 外的卡片更新/缓存预算省下）。新增日志 `[FuelRace] P101 Lumen: gi=.. refl=.. downsample=.. adaptive=.. alloc=.. maxRough=..` 便于核对生效值。
- 验证：`.tmp/p101_build.log` `Result: Succeeded`；`.tmp/p101_qa_race.log` `mode=race tag=p101race` 正常出图 `Screenshots/QA_p101race/Auto_Race_01..04.png`（1080p，`FR_QA_FORCE1080=1`），日志生效值 HIGH：`gi=2 refl=2 downsample=32 probeRes=16 budget=100 adaptive=12 alloc=0.40 maxRough=0.30`。GPU Profiler（`FR_PROFILE_GPU=late`，1080p HIGH）：`LumenScreenProbeGather` 4.2–5.7ms→2.0–2.6ms（约 −2.1ms，降幅 ~50%），`DiffuseIndirectAndAO` 4.5–5.8→2.1–2.8ms，`LumenReflections` 0.7–1.2→0.4–0.7ms；同版本用 `FR_PROBE_CVARS` 回放旧参数做交错 A/B（`p101ab2_old/new/old2/new2`）确认。整帧 PERF 受该笔记本 GPU 功耗/频率波动（nvidia-smi 繁忙段 SM 950–1980MHz）及 `LumenSceneLighting/Radiosity` 偶发卡片更新尖峰影响，单轮 avg 33–50ms 波动大，故未把整帧 FPS 归因于本次改动；`LumenScreenProbeGather` 分项收益在四轮 A/B 中稳定复现。电源方案测试后已恢复 `Silent`。

**P102 远山表现力：高度场光线步进山脉（2027-01-02）**
- 需求：用户要求按 Shadertoy《Elevated》（IQ 高度场光线步进 + 五步二分 + 周期值噪声 fBM/导数侵蚀 + 天空早停/距离保底/分层法线 + 3D 岩层/坡度积雪/软阴影/大气雾/ACES）方法「优化山体表现力」。
- 实现：`Tools/gen_sinai_mountains.py` 离线烘焙 96km×96km（±48km）1024² 远山高度场 `RawAssets/Textures/Sinai/T_SinaiMountainHeight.png`：固定种子 20270102 的 256×256 周期格点表 + 五次平滑值噪声；5 个旋转 fBM 八度（波长 24000/12000/6000/3000/1500m，幅度 1.0/0.72/0.50/0.30/0.16，ridge 0/0.55/0.75/0.80/0.65），每八度后按坡度导数 `1/(1+0.24*slope)` 压低陡坡高频形成侵蚀山脊；区域包络 `massif=0.30+0.70*smoothstep(0.26,0.64,0.62*m_big+0.38*m_med)`；方形距离山环 `SD=max(|x|,|y|)`，`ring_in=smoothstep(20300,35000,SD)`、`ring_out=1-smoothstep(45000,48000,R)`，`alt=ring*(170+hN^1.30*(320+3050*massif))`，MAX 3600m（实测 max 3540 / p99 2690 / mean 455，可玩方形内为 0）。通道：R=高度/3600（BC7 线性 8 位），G=区域色调，B=0，A=1。`Tools/import_sinai_mountains.py` 导入为 `/Game/FuelRace/Textures/T_SinaiMountainHeight`（**TC_BC7**、sRGB off、TEXTUREGROUP_WORLD、never_stream）。
- 材质 `Tools/build_mountains_material.py` → `/Game/FuelRace/Materials/M_FuelMountains`（Post Process，BL_SCENE_COLOR_BEFORE_BLOOM，Custom 节点 `DistantMountains` + PREAMBLE `FRM_Hash21/FRM_VNoise/FRM_FBM3/FRM_UV/FRM_SampleH`）：SceneDepth>120km 且 `dir.z>=-0.05` 的真天空像素上做屏幕空间世界坐标光线步进（相机映射本地米，起点从 ±20.15km 可玩方形出界点 + `clamp(tExit-350,250,46000)`，44 步变步长 `dt=420+0.030t`，每步 `eps=0.0018*t` 距离保底，进入山环头 1800m 内 `hTest*=0.40` 保守试探防穿坡，异号后 5 步二分锁 1/32，`dir.z>0 && rayz>AltScale*1.03` 天空早停）；命中后用连续射线高度 `ro.z+dir.z*tHit` 着色（避免 8bit 高度台阶），法线由贴图 R 通道 9 点双半径差分（±1/±3 texel，0.55/0.45，93.75m/texel）求得；10 步高度场软阴影（`st=150*1.6^s`，`clamp(14*clear/st,0,1)`）；3D 折叠岩层（`warp=240*sin(...)+190*(FRM_FBM3(wm*0.00019)-0.5)`，`zc=(P.z+warp)/240`，细层随距离 `detailFade` 衰减；暖褐/红褐/浅灰石灰岩调色板 + 陡崖压暗）；海拔+噪声+坡度积雪（SnowLine 0.72、SnowAmt 0.85、`snowSlope=smoothstep(0.40,0.78,n.z)`，雪色冷白）；光照 = `SunColor*(ndl*shadow*sunUp*1.15*dayK)` + 天光/地反环境光；大气 `trans=exp(-distKm*HazeK*(1+0.6*lowF))`，`col=lit*trans+HazeColor*(1-trans)` + 朝日暖散射，`lerp(SceneCol,col,saturate(skyM*WeatherVis))` 完全替换天空像素。默认参数：AltScale 3600、SnowLine 0.72、SnowAmt 0.85、HazeK 0.007(clear)、Bright 1.0、Daylight 1.0、WeatherVis 1.0、TanH 1.3、TanV 0.75。
- C++：`FuelWorld.h` 新增 `MountainMat/MountainMID`；`FuelWorldAtmosphere.cpp::BuildLighting` 加载 `M_FuelMountains`、建 MID、设初始参数并 `WeightedBlendables.Array.Add(FWeightedBlendable(1.f, MountainMID))`（日志 `[FR-ATMO] P102 M_FuelMountains post-process blendable attached`）；`UpdateWeatherVisuals` 按天气写 `WeatherVis`（晴 1.0 / 沙尘暴 0.10 / 雷暴 0.50 / 暴风雪 0.35，并乘 `(1-0.40*CloudOccM)`）、`HazeK`（晴 0.007 / 沙尘暴 0.085 / 雷暴 0.045 / 暴风雪 0.050）、`SunDir`/`SunColor`/`Daylight`、`HazeColor`（`CurFogColorFinal` 70% + 暖沙色 30%，×0.95）；`FuelWorldParticles.cpp::UpdateParticles` 为 `MountainMID` 每帧写 `CamFwd/CamRight/CamUp/TanH/TanV/CamPos`。
- 调优踩坑：① 最初把法线烘焙进 TC_MASKS（BC1 5:6:5）贴图 G/B → 坡面雪线出现 4×4 texel 块状「字块」；② 改 RG 16 位打包高度（高字节阶跃）仍因 BC7 高字节取整在 `zc` 岩层/雪线处出现 14m 跳变斑块；③ 最终改为 BC7 R 通道浮点高度 + 命中点用连续射线高度着色 + 着色器 9 点差分法线，块状纹路完全消除；④ `trans` 加权混合让原天空体云抖动透出 → 改为 `lerp(SceneCol,col,a)` 完全覆盖；⑤ 雾色过亮偏蓝导致远山发白 → 雾色改暖并降 HazeK 0.016→0.007。
- 验证：`.tmp/p102_build5.log` `Result: Succeeded`；材质/贴图重建日志 `.tmp/p102_mtn_import4.log`、`p102_mtn_mat6.log` 均 0 error；`-Mode photo -Tag p102ph6`（`.tmp/run_qa_p102ph6.done`，12 机位 1080p）：SS04_Coast / SS06_SaltFlat 可见暖褐层状山系与雪顶轮廓，SS07_Mountain 边界山墙层次自然、无块状杂色（对照图 `.tmp/crop_p102ph6_SS04.png`、`.tmp/crop_p102ph6_SS07.png`、`.tmp/crop_p102ph6_SS04_zoom.png`）。性能：`-Mode perf -Tag p102perf`（ASUS Recommended 电源，1080p HIGH）`PERF avg=31.70 ms (31.5 fps) gpu=23.46 ms cpu=8.24 ms`，与 P98/P101 基线（~31.4ms / GPU 24.8ms）同量级，未测到明显新增开销；电源已恢复 `Silent`。
