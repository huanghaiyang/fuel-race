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

## 2. 世界：Prime Ridge

- **地形**：`FFuelTerrain::RawHeightCm` 以 FBM / Ridged 噪声叠加 5 个地貌区：
  - 南部沙丘海（波浪起伏的沙丘）；
  - 西部红色峡谷台地（层状地层）；
  - 东部火山盆地 + 火山锥；
  - 北部高山山系（阿尔卑斯段）；
  - 四周环形山墙 + 软边界（越界时回弹）。
- **网格**：300 个地形网格单元（2×2 m 精度近景 + 远景区块），顶点色按区域（沙/红岩/火山灰/雪线）混合。
- **赛道**：3 条闭合 Catmull-Rom 样条路线（由控制点表生成），在地形上铺设 `M_Track` 双车辙带状网格，并带抬升防止 Z-fighting；赛事时只显示当前路线。
- **地标与道具（41 个实例）**：Start Gate（发光门架）、Arch Rocks（拱门岩）、Refuel Station、Observatory（天文台）、Radio Tower、Wind Turbine、Fuel Cache、Flare Pylon、Billboard ×3、Container、Cactus / Pine / DeadTree / Scrub、Rock ×5 等。部分为碰撞体，部分仅装饰。
- **植被/碎石散布**：25 个 InstancedStaticMesh 散布层（仙人掌、松树、灌木、碎石），按区域密度分布。
- **边界**：以山体环墙 + 逻辑硬边界（`FuelConst::PlayHalfCm`）封闭。

## 3. 车辆与驾驶物理

自研轻量车辆物理（`AFuelVehicle::SimulateStep`，每帧 3 次子步进）：

- 4 轮独立弹簧/阻尼悬挂（沿地面法线），接触点高度直接采样地形高度场；
- 轮胎侧向力：线性侧偏刚度 + 摩擦圆（`Mu = 1.17 × 地表抓地 × 天气抓地 × 车辆 Grip`），手刹时后轮摩擦 ×0.40 触发漂移；
- 纵向：发动机推力包络（随速度衰减）+ 氮气推力 + 制动/倒车 + 滚动阻力 + 空气阻力；
- 刚体：线速度/角速度积分，车身坐标系惯性张量（Roll/Pitch/Yaw），角阻尼；
- 防翻滚稳定器：≥2 轮着地时按侧倾角与侧倾角速度施加柔和回正力矩（死区 0.055 sin），高速侧滑不再轻易翻车；
- 辅助：`ResetPlayerToTrack`（R 键复位到最近赛道采样点/自由骑回正）、卡死/翻车计时自动提示。

### 车辆数据（`FFuelVehicles::BuildVehicles`）

| 车辆 | 定位 | 质量 kg | 引擎加速 | 氮气加速 | 极速 m/s (km/h) | 操控 / 抓地 | 氮气容量 | 涂装 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| DUNE REAPER | BAJA TROPHY TRUCK | 1450 | 11.3 | 7.4 | 57.0 (205) | 1.00 / 1.04 | 100 | SOLAR ORANGE / ION CYAN / ACID LIME / GHOST WHITE |
| RIDGE BREAKER | RALLY RAID 4X4 | 1750 | 10.2 | 6.8 | 59.5 (214) | 0.88 / 1.12 | 110 | HEMATITE RED / COBALT STRIKE / OBSIDIAN / SANDSTORM |
| SAND VIPER | MID-ENGINE DUNE BUGGY | 1050 | 12.8 | 8.5 | 55.0 (198) | 1.14 / 0.98 | 88 | SIGNAL YELLOW / PLASMA MAGENTA / TOXIC TEAL / WHITEOUT |

- 氮气：SHIFT 触发，消耗 BoostMeter（23/s），回充 8/s，过检查点额外回充；HUD 环形表盘右下显示氮气百分比。
- 车身模型由 `BodyMesh` + 4 个 `WheelMeshes` + 氮气火焰网格组成。车身与车轮均为 Blender 高精度硬表面模型（车身 9.7–13.4 万面、车轮 2.1–2.4 万面），带全套 PBR 贴图集：每车 4096² BaseColor 涂装图集（4 套涂装各占一个 UV 区域）、2048² Normal/ORM/Emissive 图集，车轮 1024² BaseColor/Normal/ORM 图集。
- 外观渲染：`ApplyAppearance` 为车身/车轮各创建一个 `M_FuelVehiclePBR` 动态材质实例（贴图驱动：BaseColor、ORM 通道 R/G/B → AO/Roughness/Metallic、Normal、Emissive×6），按车型 + 当前涂装选择对应贴图；所有材质槽统一使用该实例。贴图缺失时回退为按槽名（paint/glass/headlight/tail/rubber/chrome/accent/trim…）的 `M_FuelParam` 逐槽上色。
- 车体上的全部文字与徽标（车名、赛车号码、AFTERBURN 标识、赞助条、轮胎侧壁规格等）只以贴图形式绘制在 BaseColor 图集中，模型几何不含任何文字。
- 3 套相机：Chase（默认追尾）、Hood/Far（C 键循环）以及车库/结算 Showroom 环绕相机。

## 4. 赛事

| # | 赛事 | 副标题 / 地貌 | 天气 | 圈数 | 检查点 | 距离 | 金 / 银 / 铜 | 奖金（金） |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | CANYON RUSH | SOUTHERN DUNES // RED MESA | GOLDEN HOUR (Clear) | 1 | 10 | 2.54 km | 01:44 / 02:00 / 02:20 | 3,000 |
| 2 | STORM CHASE | BLACK BASIN // 2 LAP CIRCUIT | SUPERCELL (Thunder) | 2 | 9 | 2.03 km | 02:08 / 02:28 / 02:54 | 4,200 |
| 3 | WHITEOUT | ALPINE PASS // BLIZZARD | WHITEOUT (Blizzard) | 1 | 12 | 2.98 km | 02:32 / 02:56 / 03:25 | 5,600 |

- 发车：4 车 2×2 发车格（AI1 / AI2 / PLAYER / AI3），3-2-1-GO 倒计时（3.9 s），GO 时解锁油门并播放横幅与音效。
- 检查点：按序通过控制点，HUD 显示 `CHECKPOINT n / N` 推进、屏幕横幅（+BOOST 回充）、场景内加油门架/信号灯/火焰标记下一个检查点；逆行提示 WRONG WAY。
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
- 大气/后处理：SkyAtmosphere + 实时捕获 SkyLight + ExponentialHeightFog（Volumetric Fog）+ 无边界 PostProcess（Bloom 0.4、Vignette 0.3/0.34、FilmSlope 0.9、饱和度 0.97、对比度 1.03、MotionBlur 0.10 / Max 1.6%、WhiteTemp 6250 K）。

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
- 字段：信用点、奖牌数组（3 场）、最佳时间数组（3 场）、已收集缓存位掩码、当前车辆、当前涂装。
- 触发保存：完赛结算、收集缓存、车库确认（Enter）、退出自由骑。

## 8. 界面（HUD）

全部使用 `AFuelHUD::DrawHUD → AFuelPlayerController::DrawFuelHUD` 的自绘 Canvas 矢量风格 UI（`FFuelHudPainter`：Tile / Line / Disc / Ring / Panel / Text / GradHorizontal / GradVertical），1920×1080 设计分辨率等比缩放，支持中文回退字体。

- **标题**：FUEL / AFTERBURN 标识、副标题、4 项主菜单（EVENTS // CAREER、FREE RIDE // OPEN WORLD、GARAGE // VEHICLES & PAINT、QUIT TO DESKTOP）+ 选中项说明、信用点/奖牌、按键提示。
- **车库**：3 张车辆卡片（名称、定位、简介、已得奖牌）、涂装选择（4 色板）、右侧车辆性能面板（引擎/氮气/极速/抓地/操控 条形图）、实时旋转展车。
- **赛事选择**：左侧 3 张赛事卡片（副标题、圈数/距离、金标、最佳成绩），右侧详情面板（描述、距离、圈数、金标、奖金、个人最佳、奖牌）与 SVG 风格路线图（标号检查点 + START / FINISH）、选中路线在 3D 世界中高亮显示。
- **比赛 HUD**：名次 Pn/4、LAP n/N、LAP TIME、总计时、BEST / GOLD 目标、CHECKPOINT n/N、DRIFTING / BOOST / WRONG WAY / AIRBORNE 状态标签、天气与抓地、小地图（含检查点与玩家朝向）、圆形速度表（0–240，指针 + 氮气环 + 路面名 + 氮气 %）、倒计时大字、GO! 与检查点横幅、底部按键提示。
- **暂停**：RESUME / RESTART / QUIT TO EVENTS 菜单。
- **结算**：EVENT COMPLETE 面板（大号用时、奖牌横幅、名次、金银铜标准、4 车最终排名表、奖金与余额、RUN TELEMETRY 遥测面板、PROFILE SAVED 提示）。

## 9. 音频

- 10 个程序化生成的 WAV（numpy 合成，44.1 kHz / 16-bit）：
  - 循环：SFX_Engine（随转速变调/变音量）、SFX_Wind（随速度变化）、SFX_Boost（氮气时淡入）；
  - 一次性：SFX_Thunder（闪电）、SFX_Checkpoint、SFX_Finish、SFX_UIMove、SFX_UIConfirm、SFX_UIBack、SFX_UIBump（倒计时/提示）。

## 10. 输入

| 场景 | 按键 |
| --- | --- |
| 菜单通用 | W/S 或 ↑/↓ 导航，A/D 或 ←/→ 调整（车库切换车辆/涂装），Enter 确认，Esc 返回 |
| 比赛 | W/↑ 油门，S/↓ 刹车/倒车，A/D 或 ←/→ 转向，Space 手刹漂移，Shift 氮气，C 切换镜头，R 复位到赛道，Esc 暂停 |
| 自由骑 | 同比赛驾驶键；V 切换天气；C 切镜头；R 复位；Esc 返回主菜单 |

## 11. 代码结构（`Source/FuelRace/`，纯 C++，无蓝图）

| 文件 | 职责 |
| --- | --- |
| `FuelTypes.h/.cpp` | 常量、枚举、车辆/赛事定义（`FFuelVehicles`、`FFuelEvents`）、地形高度场与法线（`FFuelTerrain`）、赛道样条采样（`FFuelTracks`）、文字/名称映射 |
| `FuelWorld.h/.cpp` | `AFuelWorld`：地形网格与顶点色、赛道 ribbon、灯光/大气/雾/后处理、41 个地标道具、缓存、Instanced 散布、天气系统、粒子（沙尘/雨/雪/尾焰/烟尘）、检查点标记与光柱、闪电 |
| `FuelVehicle.h/.cpp` | `AFuelVehicle`：车辆物理、外观涂装、轮胎/悬挂视觉、摄像机、音频、氮气火焰、AI/自动驾驶输入、复位 |
| `FuelGameMode.h/.cpp` | `AFuelGameMode`：状态机（Menu/Countdown/Racing/Paused/Results/FreeRide）、赛事流程、检查点/名次、结算、存档、UI 音效、`-AutoDemo` 自动巡演 |
| `FuelPlayerController.h/.cpp` | `AFuelPlayerController` 输入处理 + `AFuelHUD` + `FFuelHudPainter` 全部界面绘制 |
| `FuelSaveGame.h/.cpp` | 存档对象 |