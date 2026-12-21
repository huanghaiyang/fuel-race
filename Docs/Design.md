# FUEL: AFTERBURN — 设计文档

> 原创致敬版开放世界越野竞速游戏 · Unreal Engine 5.9.0 + Blender 5.2.2
> 灵感来自 2006 年的开放世界越野竞速游戏《Fuel》，所有名称、车辆、地图、资产均为本工程原创，不含原作任何素材。

## 1. 设计目标

| 目标 | 实现方式 |
| --- | --- |
| 开放世界 | 2.6 km × 2.6 km 连续无缝地形 **Prime Ridge**，程序化高度场 + 山墙边界，自由骑模式下全图可达 |
| 极端天气 | 4 种天气状态：CLEAR（金色时刻）/ SANDSTORM / THUNDERSTORM / BLIZZARD，实时插值切换并影响抓地力、能见度、车灯与粒子 |
| 3 场赛事 | CANYON RUSH、STORM CHASE、WHITEOUT，各有独立路线、圈数、金/银/铜标准与奖金 |
| AI 对手 | 每场 3 名 AI 车手，沿赛道自动驾驶，带技能差异与车辆差异 |
| 3 辆车 / 涂装 | DUNE REAPER、RIDGE BREAKER、SAND VIPER，每车 4 种涂装（共 12 种），可在 GARAGE 实时切换预览 |
| 自由探索 + 燃料缓存 | FREE RIDE 模式，全图 12 个 FUEL CACHE 收集点（+250 信用点/个），小地图实时标注 |
| 完整菜单流 | 标题 → 车库 → 赛事选择 → 倒计时 → 比赛 → 结算 → 返回；支持暂停、复位、切换镜头 |

## 2. 世界：Prime Ridge（Event 02 / 03 与自由骑）

- **地形**：`FFuelTerrain::RawHeightCm` 以 FBM / Ridged 噪声叠加 5 个地貌区：
  - 南部沙丘海（波浪起伏的沙丘）；
  - 西部红色峡谷台地（层状地层）；
  - 东部火山盆地 + 火山锥；
  - 北部高山山系（阿尔卑斯段）；
  - 四周环形山墙 + 软边界（越界时回弹）。
- **网格**：300 个地形网格单元（2×2 m 精度近景 + 远景区块），顶点色按区域（沙/红岩/火山灰/雪线）混合。
- **赛道**：Catmull-Rom 样条路线（由控制点表生成），在地形上铺设双车辙带状网格，并带抬升防止 Z-fighting；赛事时只显示当前路线。
- **地标与道具（41 个实例）**：Start Gate（发光门架）、Arch Rocks（拱门岩）、Refuel Station、Observatory（天文台）、Radio Tower、Wind Turbine、Fuel Cache、Flare Pylon、Billboard ×3、Container、Cactus / Pine / DeadTree / Scrub、Rock ×5 等。部分为碰撞体，部分仅装饰。
- **植被/碎石散布**：25 个 InstancedStaticMesh 散布层（仙人掌、松树、灌木、碎石），按区域密度分布。
- **边界**：以山体环墙 + 逻辑硬边界（`FuelConst::PlayHalfCm`）封闭。

## 2A. 世界：西奈沙漠拉力竞速赛（Event 01，第一赛道）

按「西奈沙漠拉力竞速赛 10 赛段效果图」复刻的点对点拉力赛道，位于 Prime Ridge 东侧独立世界（世界坐标原点偏移 `SinaiOriginXCm = 380000`，本地范围 ±2000 m）：

- **地形（v7，Gaea 侵蚀山体 + 合成烘焙高度场）**：`Content/Data/SinaiHeight.bin`（`FSHR` v1，1025×1025 int16 厘米节点，步长 3.90625 m，2.1 MB，打包经 `+DirectoriesToAlwaysStageAsUFS=(Path="Data")` 随包）是唯一地形真值；C++ `FFuelTerrain::SinaiMeshHeightCm / HeightCm / RawHeightCm` 统一对该网格做三角插值（行 0 = 南 `ly=−2000`、列 0 = 西 `lx=−2000`）。离线管线：`Tools/gaea/build_sinai_terrain.py` 生成 Gaea 2.3 工程（MountainRange→Erosion2 侵蚀山体，1024² PNG16 高程）→ `Tools/gaea/compose_sinai_height.py`（约 30 s）用 Python 合成烘焙：Gaea 侵蚀山体按「沿路线 26–205 m 清障走廊 + 230 m 渐起」遮罩铺在走廊之外（并避开盐湖/城市/海岸/海面）；叠加 10 赛段地貌（海岸剖面与海床 −7.5 m、SS3 峡谷槽底/台缘、SS5 旱河床、SS6 盐湖 2 m、SS7 山脊 46 m + 肩部 24 m + 崖脊 27 m、SS8 非对称 barchan 风成沙丘 11.5 m/92 m 波长、SS9 碎石台地、SS10 城市台地 4 m、地图边缘山墙）；最后沿路线做走廊整形（路缘外 1.2 m 起 24 m 渐隐，走廊内高度 100% 等于沿线平滑高程 `Zroute`，最大误差 0.0000 m），保证路面顺滑且**路线上没有任何地形凸起/山体**。实测高度 −7.50…277.68 m；10 赛段沿线最大纵坡 0.5%–26.8%（SS7 26.8%、SS8 21.4%，其余 ≤15.9%）。`SinaiTerrainCells = 1024`（3.906 m 网格）ProceduralMesh **1025² 顶点 / 2.10 M 三角形**；**顶点色分区着色**（`SinaiColorM` 同前：暖金沙底、浅滩、亮金 SS2 沙丘、红砂岩层状峡谷壁、珊瑚砾海岸、龟裂泥床、近白盐滩（0.87/0.89/0.90）、条带山岩、金色迷宫沙丘、灰碎石台地、城市铺装基面、内部山块层状红岩），材质 `M_SinaiTerrain`（VertexColor × **无缝** `T_Sinai_Grain` 22 m 世界平铺砂砾颗粒 × 0.27 倍低频 macro 变化断重复 + 无缝 `T_Sinai_Grain_N` 法线，Rough 0.92，TwoSided）。`T_Sinai_Grain(_N)` 由 `Tools/build_ph_textures.py` v7 / `Tools/fix_grain_seamless.py` 半幅偏移 + 边界余弦交叉混合做成周期贴图并由无缝高度重导法线，修复旧 16 m 非周期贴图在沙丘上的棋盘格接缝。
- **红海**：`SinaiSeaMesh` + `M_Sea`（z=0 海平面，半透明深青蓝水面 + 法线波纹）。
- **道路带**：`BuildSinaiRoad` 沿 16 步 Catmull-Rom 实曲线采样铺设（路宽取各段半宽 4.2–8.5 m），Z 贴合 `SinaiMeshHeightCm + 4 cm`（中间 +3 cm 路拱）防穿插；按赛段切换 10 套路材质 MID（`M_SinaiRoad`：Tex+NormalTex，公路沥青/沙地车辙/峡谷碎石/海岸砾石/泥床/盐壳/山路/沙丘/碎石/城市沥青）。
- **地面叠加层**：`BuildSinaiOverlays` 以左右两条 3 列带（内列压路缘外 25 cm、外列探出 55 cm，按网格高度贴地并对路面高程钳制 δZ ∈ [−10 m, +16 m]、半宽上限 74 m，防止急弯处横向偏移爬上地图边缘山墙拉出“巨幕”）铺 Poly Haven 实拍纹理 `T_PH_DuneSand / T_PH_CoastSand / T_PH_CanyonFloor / T_Sinai_WadiMud / T_Sinai_SaltPan / T_Sinai_GravelField / T_Sinai_CityPaving`，带 `_N` 法线浮雕；起点为沥青发车垫。
- **高精度砂岩崖体模块（Blender 高度场网格，box 投影 UV → `M_SinaiGround` + `T_Sinai_Cliff / T_Sinai_Cliff_N` 平铺 PBR）**：`SM_Sinai_Cliff_A`（58×24×36 m，21.4k 顶点 / 42.2k 三角形，6 层地层台阶）、`SM_Sinai_Cliff_B`（48×20×29 m，35.2k tri）、`SM_Sinai_Mesa`（54×42×27 m 平顶桌山，28.8k tri）、`SM_Sinai_Spire`（15×13×30 m 风蚀蘑菇石柱，18.4k tri）、`SM_Sinai_Boulder_A/B`（圆顶层状砂岩巨石，各 8.2k tri）。`SpawnSinaiTexturedISM` 批量实例化：SS3 峡谷两侧沿槽缘每 21 m 一块（外倾 ±33 m，每 4 块一块 mesa 外移 ±46 m，嵌入地形 40% 高度）形成 42–56 m 高连续层状崖壁；SS7 山坡 12 石柱 + 5 崖块 + 4 桌山；SS5/SS9/SS2 远景 9+10+4 桌山与石柱；全部旧 `SM_Rock_01..05` 平滑巨石停止散布（散射巨石改用 `SM_Sinai_Boulder_A/B`）。
- **Poly Haven CC0 实拍资产（v5 引入 / v6 升级 4K，替代自绘/自建岩体与地面贴图）**：`Tools/fetch_polyhaven.py` 从 polyhaven.com API 下载 13 套 2K+4K 贴图 + 7 个扫描模型（namaqualand_cliff_01/02、namaqualand_boulder_02..06）；`Tools/build_ph_textures.py`（v6，TILE=4096、道路 4096×2048）用 PIL 调色/合成 → `RawAssets/Textures/Sinai/T_PH_*`（4K diff+normal）与覆盖 `T_Sinai_*` 平铺图 + 10 套 4K 道路条带；`Tools/import_assets.py` 导入（`M_SinaiGround` 新增 `UVScale` 参数；SM_PH_* 勾选 Nanite）；地形 UV 24 m/张（`X/1600,Y/1600`），叠加层重复米数同步放大（SS2/SS7 DuneSand 24 m、SS4 CoastSand 24 m、SS9 CityPaving 4 m）→ `SM_PH_Cliff01(8.3×4.4×5.0 m) / Cliff02(20.2×6.6×7.2 m，长轴=本地 X) / Boulder1..5`。`BuildSinaiProps` 的 `PHCliff/PHBoulders` 布置：SS3 槽底两侧 `Lat≈±22 m`、`Sc 2.6–3.2`、步距 46 m 错位立 20 块 Cliff02（18–23 m 高 × 52–65 m 长）+ 台缘 34–46 m 一排 14 块 Cliff02 + 10 块 Cliff01，SS5/SS4/SS2/SS9 各 4–8 块扫描崖作远景；8 个赛段共 82 块扫描巨石（Boulder1..5 = 18/18/14/11/18 实例）。
- **22 个 Blender 高精度道具（`SM_Sinai_*`，见 AssetPipeline）**：Gantry（钢桁架龙门，横幅挂在桁架**前脸**不遮字）、FinishGate（18 m 大跨终点门 + 双 4.4 m 方格旗 + 灯条）、Grandstand（观众斜板 + RED SEA OIL 挡板）、Barrier（红白水马）、FlagPole（拉力旗）、DuneMarker（橙色导向杆）、LampPost（LED 路灯）、Tent（帐篷）、TireStack（轮胎堆）、Palm（棕榈）、Building_A–D（沙姆城市建筑群）、Mosque（清真寺圆顶 + 宣礼塔）、RoadBoard（路侧告示/赞助牌）、Cliff_A/B、Mesa、Spire、Boulder_A/B。所有横幅 / 路牌 / 看台人群 / 方格旗图案均为贴图（`M_Sign`），文字非几何。
- **氛围**：Clear（晴空：太阳 7.6 / 暖白 `(1,0.92,0.82)` / 仰角 33°；`SkyAtmosphere` 的 Mie/Rayleigh 缩放改为以地球默认值 0.003996 / 0.0331 为底再乘天气系数 — 修复此前把系数直接当作绝对散射强度导致 40–125 倍过厚大气、整屏橙雾的问题；体积雾密度 0.0024、雾色 `(0.66,0.73,0.84)`），HUD 显示 `STAGE n / 10` 与赛段名（`SS1 · GULF OF SUEZ START` … `SS10 · SHARM EL-SHEIKH FINISH`），检查点计数与进度。

### 10 赛段规划（控制点 0–65，门控点 `{4,12,19,31,38,42,50,56,61,65}`，实曲线长）

| 赛段 | 名称 | 控制点 | 实长 m | 地貌与看点 |
| --- | --- | --- | --- | --- |
| SS1 | GULF OF SUEZ START | 0–3 | 704 | 公路式沥青大道高速起跑：龙门、双侧看台人群、红白水马、路灯、棕榈、帐篷、4 车发车格 |
| SS2 | HIGH-SPEED DUNES | 4–11 | 1364 | 深橙连绵沙丘 + 飞坡，沙地车辙路、橙色导向杆 |
| SS3 | ROCK CANYON | 12–18 | 1012 | 红砂岩槽谷：24 m 平坦碎石槽底（Poly Haven cracked_red_ground 贴图）+ 贴路侧 22 m 起的 Poly Haven 扫描岩壁（Cliff02 19 块，18–23 m 高）+ 台缘 12–19 m 层状砂岩台阶，碎石路、轮胎堆 |
| SS4 | RED SEA COAST | 19–30 | 1615 | 贴海岸线砂石弯道，红白水马、岩块，远景红海海面与沙姆天际线 |
| SS5 | DRY RIVERBED | 31–37 | 821 | 干涸宽河床：Poly Haven mud_cracked 龟裂泥床 + 法线浮雕，两侧土堤，14 块 PH 扫描巨石 + 4 块 PH 崖 |
| SS6 | SALT FLAT | 38–41 | 521 | 近白盐壳盐滩 + 龟裂盐板，笔直车辙路、告示牌阵列 |
| SS7 | MOUNTAIN CLIMB | 42–49 | 958 | 46 m 山脊（sin^1.35 拱形 + Shoulder 24 m + Crags 27 m），连续陡坡（最大纵坡 26.8%，爬升 45.5 m），8 块山地告示牌，俯瞰红海 |
| SS8 | DUNE MAZE | 50–55 | 664 | 密集小沙丘波浪 + S 形急弯，路线选择 |
| SS9 | GRAVEL ATTACK | 56–60 | 645 | 灰碎石台地 + Poly Haven rocks_ground/rubble 叠加层 + 14 块 PH 扫描巨石 + 赞助商告示牌阵 + 远景城市天际线 |
| SS10 | SHARM EL-SHEIKH FINISH | 61–65 | 441 | 城市大道：铺装路面、双侧看台、路灯、棕榈、NITRO COLA / GRIP TYRES 塔牌、18 m 方格旗终点龙门 |

## 3. 车辆与驾驶物理

自研轻量车辆物理（`AFuelVehicle::SimulateStep`，每帧 3 次子步进）：

- 4 轮独立弹簧/阻尼悬挂（沿地面法线），接触点高度直接采样地形高度场；
- 轮胎侧向力：线性侧偏刚度 + 摩擦圆（`Mu = 1.17 × 地表抓地 × 天气抓地 × 车辆 Grip`），手刹时后轮摩擦 ×0.40 触发漂移；
- 纵向：发动机推力包络（随速度衰减）+ 氮气推力 + 制动/倒车 + 滚动阻力 + 空气阻力；
- 刚体：线速度/角速度积分，车身坐标系惯性张量（Roll/Pitch/Yaw），角阻尼；
- 防翻滚稳定器：≥2 轮着地时按侧倾角与侧倾角速度施加柔和回正力矩（死区 0.055 sin），高速侧滑不再轻易翻车；
- **俯仰稳定（v4 第三轮）**：`VehicleLocal::FPitchFixParams` + `PitchFix()`（`FuelVehicle.cpp`）——着地（≥2 轮）只施加纯俯仰阻尼力矩 `τ = RightAxis·(−PitchRate·GainC·I·(Grounded≥3?1:0.5))`，默认 `GainC=10`、刚度项 `GainK=0`（刚度项符号写反会越推越高，最终关闭）；单轮最大载荷钳制 `MaxLoadG=3.2g`；腾空（0 轮着地）朝预测落点地面法线自动调平 `τ = RightAxis·((PitchExcess·AirK − PitchRate·AirC)·I)`，默认 `AirK=16 / AirC=4`。可选地面预滤波与角速度限速代码保留但默认关闭（`bFilter=false`、`RateCap=0`）。全部参数可被命令行覆盖：`-NoPitchFix -PitchK= -PitchC= -PitchDead= -PitchAirK= -PitchAirC= -PitchLoadG= -PitchCap= -PitchFilter=1`。量化效果：SS7 山地峰值俯仰 44.97°→22.82°、SS2 14.78°→12.56°、SS5 8.08°→7.42°、SS9 6.61°→6.04°，四段 0 复位（见 `Docs/QA_Report.md` §3.4）。
- **8 探针底盘护板 / 地形防穿透（v7 第四轮）**：`AFuelVehicle::SimulateStep` 在车底 8 个探针（前/后轴外 0.62 m 各 1、前/后轴外 0.30 m × 侧缘 `TrackHalf+0.03` 各 2、车身中部侧缘 2；局部 Z = `−WheelRadius+0.06 m`）采样解析地形高度：① 速度层——法向弹簧阻尼（`ProbeK=Mass·5200`、`ProbeC=Mass·150`，单探针上限 10 g）+ 切向刮擦摩擦 `Mass·7`；② 位置层——积分与转向后再次检查 8 探针（最多 2 轮），只要探针低于地表就把车身整体上抬至贴地、清掉向下速度并衰减角速度（抬起后仍受中心最小离地 0.34 m 约束）。`QaMaxBodyPenCm` 记录每步钳制后的残余穿透，`pitch/hit` 日志输出为 `bodyPen=`。全速飞坡、沙丘前倾落地、侧滑入坡时车体不再沉入地形（SS8 沙丘高速段实测 40.4 cm → 0.4 cm）。
- **车辆碰撞（v4 第三轮）**：`AFuelWorld::ResolveVehicleCollisions` 每个物理子步对车体与全部 `FFuelCollider`（盒 / 圆柱）求交：静态物把车推出并削减速度（`FFuelVehicleHit.bStaticHit`），可撞飞小件（`FFuelKnockable`，724 个）调用 `KnockProp` 赋予线速度/角速度并逐帧积分翻滚（`UpdateKnockables`），`StartEvent` / `StartFreeRide` 时 `ResetKnockables` 复位；`ImpactMps` 驱动撞击音效/震动/扬尘。
- 辅助：`ResetPlayerToTrack`（R 键复位到最近赛道采样点/自由骑回正）、卡死/翻车计时自动提示。

### 车辆数据（`FFuelVehicles::BuildVehicles`）

| 车辆 | 定位 | 质量 kg | 引擎加速 | 氮气加速 | 极速 m/s (km/h) | 操控 / 抓地 | 氮气容量 | 涂装 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| DUNE REAPER | BAJA TROPHY TRUCK | 1450 | 11.3 | 7.4 | 57.0 (205) | 1.00 / 1.04 | 100 | SOLAR ORANGE / ION CYAN / ACID LIME / GHOST WHITE |
| RIDGE BREAKER | RALLY RAID 4X4 | 1750 | 10.2 | 6.8 | 59.5 (214) | 0.88 / 1.12 | 110 | HEMATITE RED / COBALT STRIKE / OBSIDIAN / SANDSTORM |
| SAND VIPER | MID-ENGINE DUNE BUGGY | 1050 | 12.8 | 8.5 | 55.0 (198) | 1.14 / 0.98 | 88 | SIGNAL YELLOW / PLASMA MAGENTA / TOXIC TEAL / WHITEOUT |

- 氮气：SHIFT 触发，消耗 BoostMeter（23/s），回充 8/s，过检查点额外回充；HUD 环形表盘右下显示氮气百分比。
- 车身模型由 `BodyMesh` + 4 个 `WheelMeshes` + 氮气火焰网格组成。车身与车轮均为 Blender 高精度硬表面模型（车身 9.7–13.4 万面、车轮 2.1–2.4 万面），带全套 PBR 贴图集：每车 4096² BaseColor 涂装图集（4 套涂装各占一个 UV 区域）、4096² Normal/ORM + 2048² Emissive 图集，车轮 2048² BaseColor/Normal/ORM 图集（v6 4K 升级）。
- 外观渲染：`ApplyAppearance` 为车身/车轮各创建一个 `M_FuelVehiclePBR` 动态材质实例（贴图驱动：BaseColor、ORM 通道 R/G/B → AO/Roughness/Metallic、Normal、Emissive×6），按车型 + 当前涂装选择对应贴图；所有材质槽统一使用该实例。贴图缺失时回退为按槽名（paint/glass/headlight/tail/rubber/chrome/accent/trim…）的 `M_FuelParam` 逐槽上色。
- 车体上的全部文字与徽标（车名、赛车号码、AFTERBURN 标识、赞助条、轮胎侧壁规格等）只以贴图形式绘制在 BaseColor 图集中，模型几何不含任何文字。
- 3 套相机：Chase（默认追尾）、Hood/Far（C 键循环）以及车库/结算 Showroom 环绕相机。

## 4. 赛事

| # | 赛事 | 副标题 / 地貌 | 天气 | 圈数 | 检查点 | 距离 | 金 / 银 / 铜 | 奖金（金） |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | **SINAI RALLY RAID** | GULF OF SUEZ // SHARM EL-SHEIKH // 10 STAGES（西奈 10 赛段点对点拉力） | GOLDEN HOUR (Clear) | 1（开放路线） | 10 段（门控点 4/12/19/31/38/42/50/56/61/65，门半径 36 m） | ≈8.75 km | 06:25 / 07:05 / 08:00 | 5,200 |
| 2 | STORM CHASE | BLACK BASIN // 2 LAP CIRCUIT | SUPERCELL (Thunder) | 2 | 9 | 2.03 km | 02:08 / 02:28 / 02:54 | 4,200 |
| 3 | WHITEOUT | ALPINE PASS // BLIZZARD | WHITEOUT (Blizzard) | 1 | 12 | 2.98 km | 02:32 / 02:56 / 03:25 | 5,600 |

- 开放路线（`bOpen = true`）：`FFuelTracks` 以 `Total = (N-1)×16+1` 采样 Catmull-Rom 实曲线，Z 经 3 轮 11-tap 滑动平均；不闭环，进度按「已通过的门序号 `RaceSeq` + 分段距离」推进；通过每道门 = 完成一个赛段（`STAGE n/10` 横幅 + 计时分段）。
- 发车：4 车 2×2 发车格（AI1 / AI2 / PLAYER / AI3），3-2-1-GO 倒计时（3.9 s），GO 时解锁油门并播放横幅与音效。
- 检查点：按序通过控制点，HUD 显示 `CHECKPOINT n / N` 推进、屏幕横幅（+BOOST 回充）、场景内门架/信号灯/火焰标记下一个检查点；逆行提示 WRONG WAY。
- 进度/名次：`RaceProgress = RaceLap × N + RaceSeq + 距离系数`，实时排出 P1–P4。
- 结算：用时、奖牌（金/银/铜）、名次、各车手名次表、奖金与信用点余额、检查点通过数、复位次数、天气、路面、是否新纪录；保存个人最佳成绩与奖牌。
- AI：3 名车手 `K. VOLKOV`（技能 0.915，DUNE REAPER）、`M. ADEYEMI`（1.025，SAND VIPER）、`S. ROURKE`（0.975，RIDGE BREAKER）；由 `UpdateAIInput` 纯追踪（Pure Pursuit）前视点 + 弯道降速 + 氮气相位逻辑驾驶。

## 5. 天气系统（`AFuelWorld`）

`MakeWeatherParams` 为每种天气定义：太阳强度/颜色/角度、天光强度/颜色、雾密度/颜色/衰减、天空大气 Mie/Rayleigh 系数、曝光补偿、车灯系数、抓地系数、风力向量。

| 天气 | 太阳 | 天光 | 雾密度 / 颜色 | 抓地 | 效果 |
| --- | --- | --- | --- | --- | --- |
| Clear（GOLDEN HOUR） | 7.6 / (1, 0.91, 0.80) / pitch −33° | 1.2 / 冷蓝 | 0.0065 / (0.60, 0.62, 0.66) | 1.00 | Mie 0.5、Rayleigh 1.35，金色时刻暖色斜阳 |
| Sandstorm | 4.6 / 暖橙 | 1.0 / 橙 | 0.115 / (0.74, 0.40, 0.18) | 0.92 | 浓沙尘雾、飘尘粒子带（DustISM）、车灯 0.85 |
| Thunder | 1.5 / 冷蓝 | 0.85 / 蓝灰 | 0.042 / (0.115, 0.145, 0.185) | 0.82 | 暗云、雨丝粒子（RainISM）、随机闪电（3–7.5 s 间隔，伴随雷声）、车灯 1.0 |
| Blizzard | 2.4 / 冰蓝 | 1.75 / 蓝白 | 0.09 / (0.66, 0.77, 0.90) | 0.72 | 暴雪白雾、雪粒（SnowISM）、车灯 1.0 |

- 切换速度：`1 − exp(−2.4·dt)` 指数插值（≈1.2 s 基本到位）；自由骑按 V 循环：Clear → Sandstorm → Thunder → Blizzard。
- 天气同时驱动：`GetWeatherGrip`（物理侧使用）、`GetHeadlightFactor`（车灯与 HUD）、`GetWindVectorCm`（粒子风向）、HUD 天气名与抓地百分比。
- 大气/后处理：SkyAtmosphere + 实时捕获 SkyLight + ExponentialHeightFog（Volumetric Fog）+ 无边界 PostProcess（v6 清晰度调优：Bloom 0.32、Vignette 0.26（恶劣天气 0.34）、FilmSlope 0.9、饱和度 0.97、对比度 1.03、MotionBlur 0.05 / Max 0.8%、SceneFringe 0.06、`bOverride_Sharpen=true; Sharpen=0.5f`、WhiteTemp 6250 K）。

## 6. 开放世界（Free Ride）

- 入口：标题菜单 `FREE RIDE // OPEN WORLD`。
- 天气：V 键即时循环 4 种天气；C 切镜头；R 复位；Esc 返回标题。
- 燃料缓存：全图 12 个 `SM_FuelCache` 收集点（黄色发光罐体 + 灯光），进入 25 m 半径自动收集：
  - 每个 +250 信用点、播放确认音效、粒子爆发、横幅 `FUEL CACHE SECURED  //  CACHE n / 12`；
  - 集齐 12 个显示 `ALL 12 CACHES SECURED // PRIME RIDGE COMPLETE`；
  - 已收集状态写入存档（位掩码），并同步到小地图（已收集的图标消失）与世界（隐藏网格）。
- 小地图：实时显示赛道轮廓、玩家定位与朝向、12 个缓存位置、检查点。

## 7. 存档（`UFuelSaveGame`）

- 槽名：`FuelProfile`（正常游戏）/ `FuelProfile_Auto`（自动试玩隔离）；保存于 `Saved/SaveGames/`。
- 字段：信用点、奖牌数组（3 场）、最佳时间数组（3 场）、已收集缓存位掩码、当前车辆、当前涂装、**界面语言**（`Language`：-1 跟随系统 / 0 English / 1 简体中文）；**画质与显示（18 个 UPROPERTY，`GraphicsVersion=4`）**：`QualityPreset`（0 LOW / 1 MEDIUM / 2 HIGH / 3 ULTRA / 4 CUSTOM）、`BaseQuality`（光照/反射/抗锯齿/贴图/植被/着色/地形的公共档）、`ShadowQuality`、`ViewDistanceQuality`、`EffectsQuality`、`PostProcessQuality`、**`TextureClarity`（0 1K / 1 2K / 2 4K，默认 4K，v6 新增）**、`ResolutionScale`（50–100%）、`MotionBlur`、`ResolutionIndex`、`WindowMode`（0 全屏独占 / 1 无边框桌面 / 2 窗口）、`VSync`、`FrameRateLimit`、**`GIQuality`（0–3，0=关闭 Lumen 全局光照）**、**`ReflectionQuality`（0–3，0=关闭 Lumen 反射）**、**`VirtualShadows`（0/1，0=关闭虚拟阴影贴图回退 CSM）**、**`AntiAliasingQuality`（0–3，0=关闭抗锯齿 TSR）**、`GraphicsVersion`（`< 1` 旧存档自动升级为 HIGH 默认并回写；`< 2` 自动补写 `Language = 系统语言` 并回写；`< 3` 自动补写 `TextureClarity = 2 (4K)` 并回写；`< 4` 从 `BaseQuality` 继承四项高级渲染字段并回写）。
- 触发保存：完赛结算、收集缓存、车库确认（Enter）、退出自由骑、**画质选项任一行改动（即时保存与生效）**、**语言行切换（即时保存并立即重绘全部界面）**。

## 8. 界面（HUD）

全部使用 `AFuelHUD::DrawHUD → AFuelPlayerController::DrawFuelHUD` 的自绘 Canvas 矢量风格 UI（`FFuelHudPainter`：Tile / Line / Disc / Ring / Panel / Text / GradHorizontal / GradVertical），1920×1080 设计分辨率等比缩放，支持中文回退字体。

- **标题**：FUEL / AFTERBURN 标识、副标题、5 项主菜单（EVENTS // CAREER、FREE RIDE // OPEN WORLD、GARAGE // VEHICLES & PAINT、OPTIONS // GRAPHICS & DISPLAY、QUIT TO DESKTOP）+ 选中项说明、信用点/奖牌、按键提示。
- **车库**：3 张车辆卡片（名称、定位、简介、已得奖牌）、涂装选择（4 色板）、右侧车辆性能面板（引擎/氮气/极速/抓地/操控 条形图）、实时旋转展车。
- **赛事选择**：左侧 3 张赛事卡片（副标题、圈数/距离、金标、最佳成绩），右侧详情面板（描述、距离、圈数、金标、奖金、个人最佳、奖牌）与 SVG 风格路线图（标号检查点 + START / FINISH）、选中路线在 3D 世界中高亮显示。
- **比赛 HUD**：名次 Pn/4、LAP n/N、LAP TIME、总计时、BEST / GOLD 目标、CHECKPOINT n/N、DRIFTING / BOOST / WRONG WAY / AIRBORNE 状态标签、天气与抓地、小地图（含检查点与玩家朝向）、圆形速度表（0–240，指针 + 氮气环 + 路面名 + 氮气 %）、倒计时大字、GO! 与检查点横幅、底部按键提示（随当前输入设备切换键帽 / Xbox 字形）。
- **暂停**：RESUME EVENT / RESTART EVENT / GRAPHICS & DISPLAY / ABANDON TO EVENTS 菜单；可从暂停直接打开选项页（带暗底），返回后回到暂停。
- **选项（OPTIONS // GRAPHICS & DISPLAY，`FFuelGraphics`）**：左列 **18 行**设置，固定显示 12 行滚动窗口（`OptionsScroll` 由 W/S / D-Pad 驱动，标题行 `第 x–y 项 // 共 18 项` + 上下箭头 + 滚动条）：01 QUALITY PRESET、02 RESOLUTION SCALE、03 SHADOWS、04 VIEW DISTANCE、05 EFFECTS、06 POST PROCESSING、**07 TEXTURE CLARITY（1K / 2K / 4K）**、08 MOTION BLUR、09 RENDER RESOLUTION、10 DISPLAY MODE、11 VERTICAL SYNC、12 FRAME RATE LIMIT、13 LANGUAGE、**14 LUMEN GI（关/低/中/高/极致）**、**15 LUMEN REFLECTIONS（关/低/中/高/极致）**、**16 VIRTUAL SHADOW MAPS（关/开）**、**17 ANTI-ALIASING (TSR)（关/低/中/高/极致）**、18 RESET TO DEFAULTS；右列「ACTIVE RENDER FEATURES」10 项 + 「ENGINE STATE」8 个引擎 cvar 实时读数（`r.Lumen.DiffuseIndirect.Allow` / `r.Lumen.Reflections.Allow` / `r.SSR.Quality` / `r.Shadow.Virtual.Enable` / `r.AntiAliasingMethod` / `r.TSR.History.ScreenPercentage` / `r.TSR.History.UpdateQuality` / `r.MaxAnisotropy`）。预设 LOW/MEDIUM/HIGH/ULTRA 一键改全部档位（高级四项随基础档位 0/1/2/3 映射）；单独改 03–06 **或 14–17 任一行** 自动回算为 CUSTOM（`SyncPresetFromRows`）；`ResetDefaults` 恢复 HIGH + 四项高级渲染全开 + 4K + 100% 缩放 + 原生无边框 + 垂直同步开。任何改动即时调用 `UGameUserSettings`（`ApplyNonResolutionSettings` / `ApplyResolutionSettings`）与下列 cvar 生效并写入存档。
  - 分辨率缩放步进 50/60/70/80/90/100%（`r.ScreenPercentage`）；阴影/视距/特效/后处理档位 LOW…EPIC；**贴图清晰度 1K / 2K / 4K：`r.MipMapLODBias`（1K→2、2K→1、4K→0）、`r.Streaming.PoolSize`（1K 1200/800、2K 2200/1400、4K 3200/1800 MB 随 `BaseQuality`）、`r.MaxAnisotropy`（Base≥2→16、1→8、0→4）、`r.Streaming.MipBias=0`**；动态模糊开关（`r.MotionBlurQuality`）；分辨率 1280×720 / 1600×900 / 1920×1080 / 2560×1440 / 3440×1440 / 3840×2160；显示模式 FULLSCREEN EXCLUSIVE / BORDERLESS / WINDOWED；垂直同步开关；帧率上限 30/60/120/144/240/UNLIMITED。
  - **高级渲染项 cvar（`FFuelGraphics::Apply`，全部 `ECVF_SetByGameSetting`）**：`r.Lumen.DiffuseIndirect.Allow`（GI>0 → 1，否则 0）、`r.Lumen.Reflections.Allow`（反射≥2 → 1）、`r.SSR.Quality`（0/2/2/3）、`r.Shadow.Virtual.Enable`（0/1）、`r.AntiAliasingMethod`（抗锯齿 0 → 0 关闭；1–3 → 4 TSR）、`r.TSR.History.UpdateQuality`（=抗锯齿档 0–3）、`r.TSR.RejectionAntiAliasingQuality`（0/1/2）、`r.TSR.History.ScreenPercentage`（`TSRHistoryPercent(AA)`：0/1→100、2→150、3→200）、`r.MaxAnisotropy`、`r.MipMapLODBias`、`r.Streaming.PoolSize`、`r.Streaming.MipBias`。**注意**：`Config/DefaultEngine.ini` 的 `[/Script/Engine.RendererSettings]`（`ECVF_SetByProjectSetting 0x04`）与 `[SystemSettings]`（`ECVF_SetBySystemSettingsIni 0x05`）优先级都高于 `ECVF_SetByGameSetting (0x03)`，会把同名的 `r.Shadow.Virtual.Enable / r.AntiAliasingMethod / r.DefaultFeature.AntiAliasing / r.MaxAnisotropy / r.Streaming.PoolSize / r.Streaming.MipBias` 覆盖回固定值——因此这 6 个 cvar 已从 ini 中移除，全部由 `FFuelGraphics::Apply` 在运行时接管；UE 5.9 已无 `r.PostProcessAAQuality`，改用 `r.TSR.History.UpdateQuality / r.TSR.RejectionAntiAliasingQuality`。`Apply` 结束时输出 `Graphics applied: … | live: ssgi= sslr= ssr= vsm= aam= tsrq= tsrpct= aniso= poolMB= mb=` 实时回读日志。
  - 贴图清晰度只改变运行时采样上限，不替换贴图资产：4K/2K/1K 原图全部保留（旧 1K/2K 归档于 `RawAssets/LegacyTextures_1K2K/`），默认 4K；命令行 `-TextureClarity=1k|2k|4k` 供自动试玩强制档位。
  - 游戏内任意界面按 `F2` 可快速循环画质预设（LOW→MEDIUM→HIGH→ULTRA）并即时保存。
- **输入设备自适应**：HUD 底部图例（`DrawLegend`）与各处按键提示按 `bUsingGamepad` 在键盘键帽（`W/S`、`ENTER`、`ESC`、`SPACE` 等）与 Xbox 手柄字形（`D-PAD`、`A`、`B`、`RT`、`LS`、`X` 等）之间即时切换；右下角 ACTIVE INPUT 指示同样随设备变化。
- **结算**：EVENT COMPLETE 面板（大号用时、奖牌横幅、名次、金银铜标准、4 车最终排名表、奖金与余额、RUN TELEMETRY 遥测面板、PROFILE SAVED 提示）。

### 8A. 中文本地化（`FuelLoc.h/.cpp`，`FFuelLoc`）

- **范围**：全部可见界面文案——标题/主菜单、车库、赛事、选项（含 18 行标签/提示/数值/遥测/预设描述）、暂停、结算、比赛 HUD、自由骑 HUD、横幅（`ShowBanner`）、倒计时（3-2-1-GO）、按键图例、天气名、赛段名（SS1–SS10）、生物群系名、路面名、车辆名/定位/描述、涂装色名、AI 车手名保留原样。
- **实现**：游戏全部 UI 为 Canvas 自绘（非 FText / .po 框架），因此采用轻量翻译层 `FFuelLoc`：`FuelLoc.cpp` 内置约 350 条「英文原文 → 简体中文」对照表（`TMap<FStringView, const TCHAR*>` 惰性构建）；`T(const TCHAR*/const FString&)` 查表，未命中回退英文；`Tf(fmt, args...)` 先翻译模板再用自带 `FormatRuntime`（`%d %s %u %c %x` 与 `%[width][.precision]f`、`%%`）格式化——UE 5.9 的 `FString::Printf` 带编译期格式串检查，运行期模板无法传入。数据层（`FuelTypes.cpp` 的 `StageName / BiomeName / SinaiSurfaceName / WeatherName`，`FuelVehicle.cpp` 的 `SurfaceName`）在 getter 内部调用 `T()`，数据字面量保持英文，因此切语言即时生效且无需重启。
- **语言来源优先级**：命令行 `-Lang=en|zh`（也接受 `en-US / english / zh-CN / zh-Hans / chinese / cn / 中文`）> 未给出 `-Lang` 时：自动巡演 `-AutoMode=race|free|sinai|photo` 固定 English（保证回归截图与上一轮逐像素可比；需要中文实拍时显式带 `-Lang=zh`，如 `-AutoMode=sinai -Lang=zh`）> 存档 `Language`（0 EN / 1 ZH / -1 跟随系统）> 系统语言。系统语言判定：先看 `FInternationalization` 当前 culture 是否 `zh*`（编辑器 `-game` / 带 `-culture` 启动）；打包 Shipping 不带 `-culture` 时 UE 默认 culture 恒为 `en`，因此在 Windows 上再回退到系统显示语言 `GetUserDefaultUILanguage()`，主语言为 `LANG_CHINESE` 即判中文（本机中文 Windows 的 Shipping 包首次启动即中文）。启动时写日志 `[FuelRace] Language: <名称> (cmd=< -1|0|1> profile=<0|1>)`。新档创建时 `EnsureValid` 走 `GraphicsVersion < 2` 升级分支，把 `DetectSystemLanguage()` 的结果写入 `Language` 并保存。
- **切换与持久化**：选项第 13 行「语言 / LANGUAGE」左右切换即时调用 `FFuelLoc::SetLanguage`，HUD 每帧重新取文案，同帧生效；选择写入存档 `Language` 并立即 `SaveProfile()`。
- **中文排版**：`WrapText` 重写为 CJK 感知——CJK 字符（`>= U+2E80`）可逐字断行、拉丁词按空格断行、常见标点不落行首、超长词硬断；含计数的模板按 `FFuelLoc::IsZh()` 分支使用中/英各自语序（「10 赛段 · 8.75 公里 · 金牌 06:25.000」/「2 圈 · 2.03 公里 · 金牌 02:08.000」/「3 名 AI 对手」/「每过一个检查点氮气回满」）。中文字形走 Slate 默认字体的 CJK 回退，编辑器 `-game` 与 Shipping 打包版均可正常渲染（已由截图为证）。
- **不译项**：品牌 `FUEL / AFTERBURN / FUEL: AFTERBURN`、按键名（`W/S/A/D/ENTER/ESC/RT/LT/LS/RB/START/D-PAD/VIEW…`）、引擎控制台变量名（`r.ScreenPercentage` 等）与 AI 车手姓名。

## 9. 音频

- 10 个程序化生成的 WAV（numpy 合成，44.1 kHz / 16-bit）：
  - 循环：SFX_Engine（随转速变调/变音量）、SFX_Wind（随速度变化）、SFX_Boost（氮气时淡入）；
  - 一次性：SFX_Thunder（闪电）、SFX_Checkpoint、SFX_Finish、SFX_UIMove、SFX_UIConfirm、SFX_UIBack、SFX_UIBump（倒计时/提示）。

## 10. 输入

键鼠与 Xbox 手柄（XInput）可随时混用：`AFuelPlayerController` 每帧轮询键鼠并读取 `FFuelGamepad` 的当帧快照，哪个设备在动就把 `bUsingGamepad` 切到哪个（日志 `Active input device -> KEYBOARD / GAMEPAD (XINPUT)`），界面图例与提示随之切换。

| 场景 | 键盘 | Xbox 手柄 |
| --- | --- | --- |
| 菜单通用 | `W`/`S` 或 `↑`/`↓` 导航，`A`/`D` 或 `←`/`→` 调整（车库切换车辆/涂装），`Enter` 确认，`Esc` 返回 | D-Pad 或左摇杆导航/调整（按住连发：首 0.36 s，之后每 0.10 s 一格），`A` 确认，`B` 返回，`Start` 在暂停页（或从暂停进入的选项页）等同于返回/继续 |
| 比赛 / 自由骑驾驶 | `W`/`↑` 油门，`S`/`↓` 刹车/倒车，`A`/`D` 或 `←`/`→` 转向，`Space` 手刹漂移，`Shift` 氮气，`C` 切换镜头，`R` 复位，`Esc` 暂停（自由骑为返回主菜单） | `RT` 油门（0–1 模拟量），`LT` 刹车/倒车（0–1），`LS` 转向（左摇杆 X 轴，0.14 死区 + 1.35 幂曲线），`A` 手刹漂移，`X` 或 `RB` 氮气，`Y` 或 `LB` 切换镜头，`B` 复位到赛道，`Start` 暂停/返回主菜单 |
| 自由骑天气 | `V` 切换天气 | `VIEW`（Back）或 `RB` 切换天气 |
| 全局 | `F2` 快速循环画质预设 LOW→MEDIUM→HIGH→ULTRA | 无（在 OPTIONS 页调整） |
| 语言切换 | OPTIONS 第 12 行「语言」按 `A`/`D`（或 `←`/`→`）即时切换 English ⇄ 简体中文 | 同左，`D-PAD L/R`。也可命令行 `-Lang=en|zh` 指定；未指定时跟随存档或系统语言 |

- **XInput 层（`FuelGamepad.h/.cpp`）**：不链接导入库，运行时 `GetDllHandle` 依次尝试 `xinput1_4.dll → xinput1_3.dll → xinput9_1_0.dll` 取 `XInputGetState / XInputSetState`；`FFuelPadRaw`（原始按钮/扳机/摇杆）→ `FFuelGamepad::ProcessRaw` 归一化为 `FFuelPadFrame`（`bA/bB/bX/bY/bLB/bRB/bStart/bBack/bLS/bRS`、`bNavUp/Down/Left/Right`、`Steer/Throttle/Brake`、`bDriftHeld/bBoostHeld`、`RightX/Y`）。扳机死区 40（原始 0–255 映射到 0–1）；摇杆死区 0.14（左摇杆导航阈值 0.55）。
- **驾驶输入合并（`AFuelVehicle::SetPadInput` + `ReadPlayerInput`）**：`Throttle = max(键盘, RT)`、`Brake = max(键盘, LT)`、`Steer = |PadSteer|>0.001 ? PadSteer : 键盘转向`、手刹/氮气为键盘与手柄的或；自动驾驶（`-AutoDemo` 整程）仍走 `UpdateAIInput`，不受手柄影响。
- **震动反馈（`UpdatePadFeedback` → `FFuelGamepad::SetRumble`）**：随车速的路感低频震动 + 氮气高频震动持续混音，离地/落地撞击/过检查点叠加脉冲并按指数衰减；菜单、暂停与倒计时阶段 `StopRumble`。
- **虚拟手柄（QA）**：`FFuelGamepad::SetVirtual(true)` 时忽略真实 `XInputGetState`，由 `AFuelGameMode::AutoPadRaw` 按时间线注入原始 `FFuelPadRaw`，`-AutoDemo -AutoMode=ui` 全程只走虚拟手柄并经过与真实手柄完全相同的 `ProcessRaw → SetPadInput / 菜单分派 / 震动` 路径。

## 11. 代码结构（`Source/FuelRace/`，纯 C++，无蓝图）

| 文件 | 职责 |
| --- | --- |
| `FuelTypes.h/.cpp` | 常量、枚举、车辆/赛事定义（`FFuelVehicles`、`FFuelEvents`）、地形高度场与法线（`FFuelTerrain`）、赛道样条采样（`FFuelTracks`）、文字/名称映射 |
| `FuelWorld.h/.cpp` | `AFuelWorld`：地形网格与顶点色、赛道 ribbon、灯光/大气/雾/后处理、41 个地标道具、缓存、Instanced 散布、天气系统、粒子（沙尘/雨/雪/尾焰/烟尘）、检查点标记与光柱、闪电；**碰撞体注册（`FFuelCollider`/`FFuelKnockable`，`RegisterISMColliders / RegisterISMKnockables / RegisterGantryLegs / RegisterBillboardPosts / RegisterRockISM / NudgeRocksClearOfRoute`）与 `ResolveVehicleCollisions / KnockProp / UpdateKnockables / ResetKnockables`；QA：`SinaiStageLengthM / LogCollidersNear / LogRouteClearance / CountKnockedProps`** |
| `FuelVehicle.h/.cpp` | `AFuelVehicle`：车辆物理（4 轮悬挂 + **俯仰阻尼/腾空自动调平 `FPitchFixParams / PitchFix`** + 碰撞响应 `FFuelVehicleHit`）、外观涂装、轮胎/悬挂视觉、摄像机、音频、氮气火焰、AI/自动驾驶输入、油门/刹车/转向/手刹/氮气输入合并（`SetPadInput`）、复位；QA 遥测 `QaPitchPeakDeg / QaPitchSumDeg / QaPitchRatePeak / QaAirTimePeak / QaTopSpeedMps / Resets` |
| `FuelGameMode.h/.cpp` | `AFuelGameMode`：状态机（Menu/Countdown/Racing/Paused/Results/FreeRide）、赛事流程、检查点/名次、结算、存档、UI 音效、画质设置应用与 `CycleQualityPreset`、选项滚动 `OptionsScroll`、`-AutoDemo` 自动巡演（`ui` 虚拟手柄巡演 13 张 / `photo` / `sinai` / `pitch` / `hit` / `col`） |
| `FuelPlayerController.h/.cpp` | `AFuelPlayerController` 键鼠 + 手柄输入分派、设备切换、震动反馈 + `AFuelHUD` + `FFuelHudPainter` 全部界面绘制（含 OPTIONS 页） |
| `FuelGraphics.h/.cpp` | 画质/显示选项（18 行）：`ResetDefaults / EnsureValid / Apply / CyclePreset / AdjustRow / Row*`（行文案与读数）、预设/档位/分辨率名称表；高级渲染四项 `RowGI(13) / RowReflections(14) / RowVirtualShadows(15) / RowAntiAliasing(16)` + `RowReset(17)`；`Apply` 写入 Lumen GI/反射、SSR、VSM、AntiAliasingMethod、TSR 质量/历史百分比、各向异性、mip bias、流送池并打印 `live:` 实时回读 |
| `FuelGamepad.h/.cpp` | XInput 动态加载与轮询、`FFuelPadRaw → FFuelPadFrame` 映射（死区、幂曲线、连发）、震动输出、虚拟手柄注入开关 |
| `FuelLoc.h/.cpp` | 中英文本地化：约 350 条对照表、`T / Tf / FormatRuntime`、`GetLanguage / SetLanguage / IsZh`、系统语言检测与 `-Lang=` 解析 |
| `FuelSaveGame.h/.cpp` | 存档对象（含画质/显示字段、`Language` 与 `GraphicsVersion`） |