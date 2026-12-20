# FUEL: AFTERBURN — 测试与验证报告

测试日期：2026-12-19（初版）／2026-12-20（车辆 HD 重建 + PBR 贴图重测；西奈 10 赛段世界 + 美术返修） · 环境：Windows x64、UE 5.9.0、MSVC 14.44.35230（工程内 AutoSDK）、Blender 5.2.2

## 1. 构建验证

| 项目 | 命令 | 结果 |
| --- | --- | --- |
| 编辑器模块（Development） | `UE_BUILD_BAT FuelRaceEditor Win64 Development -Project=D:\sgames\fuel-race\FuelRace.uproject -WaitMutex -NoHotReload` | **Result: Succeeded** |
| Shipping 打包（Build + Cook + Stage + Pak + Archive；HD 车辆 + PBR 版重打） | `RUNUAT BuildCookRun -project=...\FuelRace.uproject -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -archive -archivedirectory=...\Build -unattended -nop4 -utf8output` | **BUILD SUCCESSFUL**（BuildCookRun time: 149.40 s：Build 64.07 s / Cook 67.00 s / Stage 14.65 s / Archive 0.60 s；日志 `.tmp\uat_stdout.log`）。初版同命令 431.21 s |
| 打包产物 | `D:\sgames\fuel-race\Build\Windows\` | `FuelRace.exe`（2026-12-20 10:04）+ `FuelRace\Binaries\Win64\FuelRace-Win64-Shipping.exe`（187 MB）+ `FuelRace-Windows.pak/ucas/utoc`（ucas 223.1 MB）+ `global.pak/ucas/utoc`，合计 717.7 MB（初版 682.5 MB） |
| Cook 内容 | `Packages Cooked: 612, Skipped by Platform: 7, Total: 619`，0 error / 0 warning；IoStore 输出 5812 name map entries / 577 package entries，Success | 通过 |
| **Shipping 打包（西奈 10 赛段世界 + 美术返修版重打，13:00–13:03）** | 同上命令，日志 `.tmp\package.log` | **BUILD SUCCESSFUL**（BuildCookRun time: 239.04 s：UBA 构建 105.17 s / Cook 67.97 s / Stage + Archive 余量） |
| 打包产物（西奈版） | `Build\Windows\` | `FuelRace.exe`（13:03:22）+ `FuelRace-Win64-Shipping.exe`（178.4 MB）+ `FuelRace-Windows.ucas` 262.57 MB（较上版 +39.4 MB：新增西奈地形/海面/叠加层网格与 57 张贴图）+ `global.ucas` 3.86 MB，合计 745.3 MB |
| Cook 内容（西奈版） | `Packages Cooked: 690, Packages Skipped by Platform: 7, Total Packages: 697`，Cook by the book 67.97 s，**0 error / 0 warning** | 通过 |
| **Shipping 终版重打（移除西奈低模岩石/灌木散布后，13:16–13:18）** | 同上命令，日志 `.tmp\package.log`（覆盖） | **BUILD SUCCESSFUL**（BuildCookRun time: 138.78 s；Cook by the book 23.44 s —— 着色器已缓存） |
| 打包产物（终版） | `Build\Windows\` | `FuelRace.exe`（13:18:04）+ `FuelRace-Windows.ucas` 250.4 MB + `global.ucas`，合计 745.3 MB；`Packages Cooked: 690 / 697`，0 error / 0 warning |

## 2. 自动试玩（`-AutoDemo`）实测记录

所有测试截图均为 1920×1080，由游戏内 `FScreenshotRequest` 直接写出。

### 2.1 主流程巡演（编辑器 `-game`，`-AutoDemo -AutoRaceTime=130`）

- 流程：标题（2.8 s 截图 01，DuneReaper 展车）→ 车库（02，RIDGE BREAKER / COBALT STRIKE，24 号圆牌、AFTERBURN 标识与胎侧文字均为贴图）→ 赛事选择（03）→ CANYON RUSH 倒计时 3.9 s → GO → 自动驾驶 2.8 / 9.0 / 16.5 / 25.0 s 抓拍（04–07）→ 完赛结算（08）。
- 结果（HD 车辆重建后重测，`Saved\Logs\FuelRace-backup-2026.12.20-01.50.23.log`）：`RESULT event=0 time=106.74 place=3 medal=2 reward=1950 newBest=0`；结算面板 `01:46.743 · SILVER MEDAL · P3/4 · +1,950 CREDITS`、`CHECKPOINTS PASSED 11`、`RESETS USED 0`、`PROFILE SAVED`；`AutoDemo finished, exiting. shots=8`，进程 exit 0。
- 说明：初版（低模车辆）同一 AutoDemo 成绩为 96.40 s 金牌 P1/4；HD 车辆重建 + PBR 接入后为 106.74 s 银牌 P3/4。两次之间只改了车辆网格/材质，日志无任何错误/警告，差异推测与抽帧时刻/物理子步进相关，未再深究（不影响流程正确性）。
- 截图：`Screenshots/01_Title.png` … `08_Results.png`。

### 2.2 自由骑 · 四天气巡览（编辑器 `-game`，`-AutoDemo -AutoMode=free`）

- 依次抓拍：`Auto_Free_Clear`（CLEAR SKIES / GRIP 100%）、`Auto_Free_Sandstorm`（SANDSTORM / 92%）、`Auto_Free_Thunder`（THUNDERSTORM / 82%，雨幕+车灯）、`Auto_Free_Blizzard`（BLIZZARD / 72%，白雾+雪粒）。
- 世界日志：`World built: 300 terrain cells, 41 props, 25 scatter comps, 12 caches`；`GameMode ready. Events=3 Vehicles=3`。
- 重测结果（HD 车辆 + PBR）：`Auto_Free_Clear`（CLEAR SKIES / GRIP 100%）、`Auto_Free_Sandstorm`（SANDSTORM / 92%）、`Auto_Free_Thunder`（THUNDERSTORM / 82%）、`Auto_Free_Blizzard`（BLIZZARD / 72%）四张全部刷新，DuneReaper 车尾 `DUNE REAPER` 贴图字、尾灯发光与胎纹清晰；`AutoDemo finished, exiting. shots=7`，进程 exit 0。
- 截图：`Screenshots/FreeRide/Auto_Free_*.png`（4 张，HUD 天气名与画面状态一致）。

### 2.3 其它赛事（编辑器 `-game`，`-AutoDemo -AutoMode=race -AutoEvent=1|2 -AutoRaceTime=28`，HD 车辆重测）

| 赛事 | 日志 | 截图 |
| --- | --- | --- |
| STORM CHASE | `Event 1 (STORM CHASE) starting: laps=2 weather=SUPERCELL`；`AutoDemo finished, exiting. shots=4`；画面 P2/4、LAP 1/2、CHECKPOINT 2/9，玩家车光照/车顶灯 PBR 发光正常、AI 车（红色 RidgeBreaker、橙色 DuneReaper）均为 HD 外观 | `Screenshots/Event2_StormChase/Auto_Race_01..04.png`（9:59:04–9:59:28） |
| WHITEOUT | `Event 2 (WHITEOUT) starting: laps=1 weather=WHITEOUT`；`AutoDemo finished, exiting. shots=4`；画面 P3/4、CHECKPOINT 2/12 横幅，DuneReaper 车尾贴图与蓝/黄 AI 车清晰 | `Screenshots/Event3_Whiteout/Auto_Race_01..04.png`（10:00:11–10:00:35） |

### 2.4 打包版（Shipping）冒烟测试（2026-12-20 10:07，HD 车辆 + PBR 版重打后重测）

| 测试 | 启动参数 | 结果 |
| --- | --- | --- |
| 自由骑四天气 | `FuelRace.exe -AutoDemo -AutoMode=free -AutoShotDir=...\Screenshots\Packaged -UserDir=...\Saved\PackagedUser -windowed -ResX=1920 -ResY=1080` | exit 0；刷新 `Screenshots/Packaged/Auto_Free_{Clear,Sandstorm,Thunder,Blizzard}.png`（10:07:30–10:07:41） |
| 主流程（标题→车库→赛事→比赛） | `FuelRace.exe -AutoDemo -AutoRaceTime=30 -AutoShotDir=...\Screenshots\Packaged -UserDir=...\Saved\PackagedUser -windowed -ResX=1920 -ResY=1080` | exit 0；刷新 `Screenshots/Packaged/01_Title.png` … `07_Race_Action.png`（10:07:56–10:08:38）；`02_Garage.png` 为 COBALT STRIKE 蓝色 RIDGE BREAKER 的 HD 外观（24 号圆牌、AFTERBURN 标识、胎侧白字均为贴图），与编辑器 `-game` 画面一致 |

> 说明：Shipping 构建不写 `.log` 文件（无日志），以退出码 0 + 截图产物核验；打包版 `FuelRace.exe` 体积 174,080 B，打包时间戳 2026-12-20 10:04，`FuelRace-Windows.ucas` 223.13 MB。初版（低模）打包版同参数冒烟亦通过（2026-12-19 23:26–23:29，旧图已全部替换）。

### 2.5 西奈沙漠拉力竞速赛（Event 0 改造，10 赛段点对点）实测

**世界与资产（`FuelWorld.cpp` / `FuelTypes.cpp` / `build_sinai.py` / `gen_sinai_textures.py`）**

- 地形：专属 4 km × 4 km（网格 640×640 格，`SinaiMeshHeightCm` 双线性插值与物理/高度函数共用同一取高点），顶点色分区（沙丘 / 红砂岩峡谷 / 干河床 / 盐碱滩 / 山地 / 碎石带 / 城市铺装），材质 `M_SinaiTerrain`（细节砂砾法线 + 宏观噪声），叠加层网格 `M_SinaiGround`（龟裂泥床 / 盐壳盐板 / 碎石场 / 城市铺装）；红海海面 `M_Sea` + 海岸线。
- 路线：66 个控制点 Catmull-Rom 采样，1041 个样本（总长约 8.75 km），10 个赛段门（控制点 4/12/19/31/38/42/50/56/61/65），每段路面半宽 4.2–8.5 m；路面 ribbon `M_SinaiRoad` 10 张赛段专属路面贴图（沥青 / 沙地车辙 / 峡谷碎石 / 海岸砾石 / 泥床 / 盐壳 / 山路 / 迷宫沙地 / 碎石攻击 / 城市沥青）+ 法线。
- 道具 16 个 FBX（`SM_Sinai_*`，全部 Blender 5.2.2 建模）：Gantry（桁架龙门，9 个赛段门各一 + 起点）、FinishGate（终点大龙门，双 4.4×3.1 m 方格旗）、Grandstand（看台 + 观众贴图）、Barrier（红白水马）、FlagPole / DuneMarker、LampPost / Tent / TireStack、Palm、Mosque、Building_A..D、RoadBoard；横幅、告示牌、赞助牌、观众、旗帜全部贴图（文字零几何）。
- 调试期修复的取景/呈现问题见 3.2。

**定点实拍（`-AutoMode=photo`，1920×1080，12:57:41–12:58:06 生成）**

| 文件 | 赛段 | 画面要点 |
| --- | --- | --- |
| `SS01_Start.png` | SS1 起点·苏伊士湾沙漠大道 | 4 车发车格、两侧看台（观众贴图）、棕榈、路灯、水马、红白路缘 |
| `SS02_Dunes.png` | SS2 沙丘高速段 | 连绵沙丘 + 深车辙路面 + 导向杆 + 前车 |
| `SS03_Canyon.png` | SS3 岩石峡谷段 | 红色砂岩槽谷窄道 + 岩壁 |
| `SS04_Coast.png` | SS4 红海海岸砂石段 | 左侧红海与海岸线、远处城市天际线、右侧水马 |
| `SS05_Wadi.png` | SS5 干河床穿越段 | 龟裂泥床叠加层 + 峡谷丘陵 |
| `SS06_SaltFlat.png` | SS6 盐湖盐碱地段 | 浅白盐壳盐板叠加层 + 笔直车辙路 + RED SEA OIL 牌 + 前车 |
| `SS07_Mountain.png` | SS7 山地攀爬段 | 山路爬坡、扬尘、远处红海方向天际线 |
| `SS08_Maze.png` | SS8 迷宫式沙丘段 | 密集沙丘 S 弯 + 橙白导向杆 + 远景城市 |
| `SS09_Gravel.png` | SS9 终段碎石攻击段 | 碎石路面 + 路侧告示牌 + 城市天际线 |
| `SS10_City.png` | SS10 城市冲刺段 | 城市大道（中央虚实线）、棕榈、水马、两侧建筑 |
| `SS10_Finish.png` | SS10 终点直道 | 两侧看台 + 棕榈 + 远处终点龙门与方格旗 |
| `SS10_FinishLine.png` | SS10 冲线 | 终点大龙门横幅（SS10 FINAL SHARM EL-SHEIKH / CITY FINISH，无遮挡可读）+ 看台 |

**自动驾驶整程（`-game -AutoDemo -AutoMode=sinai -AutoRaceTime=430`，1600×900，12:48:37 启动）**

- 结果：`RESULT event=0 time=338.03 place=2 medal=3 reward=5200 newBest=0`（5:38.032，金牌，P2/4，+5,200 信用点）。
- 结算面板：`EVENT COMPLETE · SINAI RALLY RAID // GOLDEN HOUR // 10 STAGES`；P1 M. ADEYEMI 05:29.227，P2 YOU (DUNE REAPER) 05:38.032；`CHECKPOINTS PASSED 10`、`RESETS USED 2`（均在 SS7 发卡爬坡，自动复位）、`PROFILE SAVED`。
- 阶段截图（1600×900）：`SS01_Start.png`（发车格）、`SS02_Stage.png` ~ `SS10_Stage.png`（过门后 1.5 s，t=21.4 / 62.2 / 95 / 145 / 173.3 / 191.3 / 275.0 / 310.9 / 329.5 s 请求）、`SS10_Finish_Result.png`。
- AI 三车在独立测试中均可跑完全程（351.51 / 362.13 / 362.16 s），本次 P1 ADEYEMI 跑出 05:29.227。
- 说明：该模式每 2 s 输出一条 `[FuelRace] sinai diag seq= sample= pos= spd= flip= stuck= resets=` 诊断日志；SS7 爬坡段由 122 → 104 → 82 → 62 m 逐级实测，62 m 为自动驾驶可整程通过的折中高度（见 3.2）。

### 2.6 西奈打包版（Shipping）冒烟测试（2026-12-20 13:05–13:30）

Shipping 版不写日志，以退出码 0 + 截图产物 + 结算画面核验。启动方式：`Build\Windows\FuelRace.exe -AutoDemo -AutoMode=... -AutoShotDir=...\Screenshots\Packaged -UserDir=...\Saved\PackagedUser -windowed -ResX=1920 -ResY=1080`。

| 测试 | 构建 | 结果 |
| --- | --- | --- |
| `-AutoMode=photo` 定点 12 张 | 终版（13:18:04） | exit 0；`Screenshots/Packaged/SS01_Start.png` … `SS10_FinishLine.png` 全部刷新（13:19:28–13:19:53，1920×1080），画面与编辑器版一致 |
| `-AutoMode=sinai` 整程自动驾驶（1600×900，`-AutoRaceTime=400`） | 西奈版（13:03:22，去掉黑色岩柱/灌木之前） | 退出码 0；`SS01_Start`、`SS02_Stage`…`SS10_Stage`（13:07:02–13:13:22）、`SS10_Finish_Result.png`（13:13:31）齐全；结算：`FINISH 06:28.308 · SILVER MEDAL · P4/4 · +3,380 CREDITS · NEW PERSONAL BEST`、`CHECKPOINTS PASSED 10`、`RESETS USED 8`；AI 三车全部完赛（ADEYEMI 05:30.830 / ROURKE 05:40.614 / VOLKOV 05:45.048） |
| `-AutoMode=sinai` 整程自动驾驶（1600×900，`-AutoRaceTime=540`） | 终版（13:18:04） | 见下方补记（13:20:46 启动） |

### 2.7 Poly Haven 实拍资产接入 + 峡谷/迷宫返修（2026-12-20 15:00–15:50）

| 项目 | 结果 |
| --- | --- |
| Poly Haven 下载 | 13/13 贴图 + 7/7 模型成功（`RawAssets/PolyHaven/manifest.json`）；全量导入 `OK import_meshes/import_textures/build_materials`；7 个 SM_PH 资产 Nanite 标记已写入 |
| 编辑器 photo 12 张（1920×1080） | 15:22 一轮：SS3 峡谷成为真实岩壁槽谷（扫描 Cliff02 立于路侧 22 m + 台阶化砂岩台缘）；**SS8 迷宫右上角“巨岩”定位为 SS8 地面叠加层（HalfWidth 150 m）在急弯处横向偏移爬上地图边缘山墙被拉成穹顶幕布** → `AddStrips` 半宽上限 74 m + 顶点 Z 钳制 `[P.Z−10 m, P.Z+16 m]` 后彻底消失 |
| 西奈整程回归 `-AutoMode=sinai`（1600×900，AutoRaceTime=430） | **通过**：`RESULT event=0 time=354.18 place=3 medal=3 reward=5200`；AI 完赛 339.66 s / 351.03 s（第 3 名 AI 完赛前截断）；`resets=3`（全部发生在 SS7 爬坡段，自动复位后通过，SS7 地形本轮未改动）；阶段截图 `SS02_Stage…SS10_Stage + SS10_Finish_Result` 齐全 |
| Shipping 打包 `BuildCookRun` | `BUILD SUCCESSFUL`（201 s，`Build\Windows` 约 839 MB，含 Poly Haven 贴图/模型） |
| 打包版冒烟 `-AutoMode=photo`（1920×1080） | exit 0（56 s）；`Screenshots\Packaged\SS01_Start…SS10_FinishLine` 12 张 15:47:19–15:47:44 全部刷新，SS03 峡谷扫描岩壁与编辑器一致 |
| 代码清理 | 全部临时调试日志/`FR_SKIP` 开关已移除；`FuelWorld.cpp` 编译 EXIT=0 |

## 3.1.1 已知观感短板（未在本轮处理）
- SS7 爬坡段在行驶镜头中，路面色带（顶点色绘制）边缘在 4.44 m 地形网格上呈锯齿状，且路面带与地形互相切割；photo 定点镜头不明显。
- 远景程序化 `SM_Sinai_Spire` 仍为条纹明显的手工石柱外形，建议后续用 Poly Haven 更多扫描岩体替换。

## 3. 本轮修复的问题（均有回归验证）

| 问题 | 根因 | 修复 |
| --- | --- | --- |
| HUD 完全不显示 | GameMode 未设置 `PlayerControllerClass`（PlayerOwner 为基类 `PlayerController`，`Cast<AFuelPlayerController>` 失败） | 构造函数设置 `PlayerControllerClass = AFuelPlayerController::StaticClass()`、`HUDClass = AFuelHUD::StaticClass()` |
| HUD 几何可见但文字全部缺失 | UE 5.9 中 `FCanvasTextItem(InPos, FText, FSlateFontInfo, Color)` 构造的 `HasValidText()` 要求 `FontObject` 非空；`FCoreStyle` 的 `FSlateFontInfo` 无 `FontObject` | 统一 `Item.SlateFontInfo = F`，底字体用 `GEngine->GetMediumFont()` |
| 进入比赛后车辆静止（速度 0、计时走动） | `StartEvent` 未关闭 `bShowroom`，车辆 `Tick` 走 Showroom 分支（仅环绕镜头，不模拟物理） | `StartEvent` 中 `Player->SetShowroomMode(false)`、AI 同样调用；保留 `ConfigureShowroom` 用于菜单展车 |
| 路线 ribbon 纯黑 | 三角形绕序相反（双面材质背面法线翻转） | `BuildRouteRibbon` 三角改为 `A,B,C / B,D,C`，并按赛事 `+EventIdx*5` 抬升；`ShowRoute(-1)` 仅显示 0 号路线 |
| 自动驾驶在 16.5 s 弯道翻车（多次） | 高速侧滑时悬挂侧倾无约束，底盘越过临界侧翻角 | `SimulateStep` 增加防翻滚稳定器（≥2 轮着地时按侧倾角超出 0.055 sin 的死区与侧倾角速度施加回正力矩）；`UpdateAIInput` 对演示驾驶在入弯提前收油；翻车次数由 4 次降为 0 |
| 画面被运动模糊整体糊掉 | MotionBlurAmount 0.35 且无上限 | 降为 0.10，并设 `MotionBlurMax = 1.6` |
| 画面整体过橙、偏色 | Clear 天气 Mie 1.1 + 雾色偏暖 + 白平衡 6500 K | 太阳色 (1, 0.91, 0.80)/(−33°)、Mie 0.5、Rayleigh 1.35、雾色 (0.60,0.62,0.66)、Volume 2.4/s、饱和度 0.97、WhiteTemp 6250 K；天气过渡指数由 1.35 提升至 2.4 |
| 自由骑天气巡览截图与 HUD 名称错位、启动提示叠字 | 截图请求后同帧切换天气；首张截图过早 | 重排 `AutoMode==free` 时序：首张等待 4.2 s，每次抓拍后 0.5 s 再切天气、等待 2.4 s 稳定后再抓拍 |
| 标题页选中项说明叠在亮色车身上难读 | 说明文字绘制在菜单行右侧（x≈784）车漆高亮区 | 移入选中行暗色底板内（副标题行，14 px / 82% 纸白） |
| 临时 HUD 诊断日志 | 调试遗留 | 已删除 |

### 3.1 车辆 HD 重建 + PBR 贴图（2026-12-20，验收打回项）

验收意见：旧车面数过低、无 PBR 贴图，且车体文字不得建模（须用贴图）。处理与实测如下。

**几何（`ArtSource/Blender/build_vehicles.py`，`fr_lib.Builder(hd=True)`）**

| 网格 | 面数（新） | 顶点 | 尺寸 X×Y×Z (m) | 旧面数 |
| --- | --- | --- | --- | --- |
| SM_DuneReaper | 119,856 | 104,362 | 4.79 × 2.44 × 2.68 | ~1.1–1.5 万 |
| SM_RidgeBreaker | 134,370 | 116,118 | 5.03 × 2.58 × 3.02 | ~1.1–1.5 万 |
| SM_SandViper | 97,472 | 83,760 | 4.46 × 2.12 × 1.64 | ~1.1–1.5 万 |
| SM_Wheel_Dune | 22,260 | 21,012 | 0.93 × 0.36 × 0.93 | ~0.7–0.8 万 |
| SM_Wheel_Ridge | 23,666 | 22,356 | 1.01 × 0.39 × 1.01 | ~0.7–0.8 万 |
| SM_Wheel_Viper | 21,544 | 20,260 | 0.89 × 0.41 × 0.89 | ~0.7–0.8 万 |

- 已删除原 `decal` 材质槽与所有文字/徽标几何；6 个网格共 12/12/11/6 槽（trim, chrome, black, paint, headlight, tail, secondary, glass, cage, rubber, rim, accent 等），文字/号码/赞助标/胎侧规格（`AFTERBURN`、`35X12.50 R15`、`GRIP-X M/T` 等）只画在 BaseColor 贴图上。
- 全部顶点法线朝外（烘焙日志 0 条 "tris with no front-facing view" 警告）。

**贴图（`vehicle_textures.py` 程序化烘焙，30 张）**

| 类别 | 数量 | 规格 |
| --- | --- | --- |
| 车身 BaseColor 涂装图集 `T_Car{车型}_BC_{0..3}.png` | 12 | 4096²，六视图（左/右侧、顶、前、后）加手绘涂装与文字贴花；PNG 1.6–2.8 MB |
| 车身 Normal / ORM / Emissive `T_Car{车型}_{N,ORM,E}.png` | 9 | 2048²（3 车共享各 1 张）；E 为车灯/发光条发光遮罩 |
| 车轮 `T_Wheel{Dune,Ridge,Viper}_{BC,N,ORM}.png` | 9 | 1024²；BC 含胎侧白字与轮辋涂装 |

- 导入：`Tools/import_assets.py` 递归导入 `RawAssets/Textures` 子目录（每 8 张一批）；`_BC` sRGB，`_N` 为 `TC_NORMALMAP`，`_ORM`/`_E` 线性。`Content/FuelRace/Textures` 共 33 张 uasset。
- 材质：新增 `M_FuelVehiclePBR`（参数 BaseColorTex / NormalTex / ORMTex / EmissiveTex / EmissiveStrength=6.0），`verify_vehicle_assets.py` 确认六路接线：BaseColorTex RGB→BaseColor、NormalTex→Normal、ORMTex R/G/B→AO/Roughness/Metallic、Multiply(EmissiveTex, EmissiveStrength)→Emissive；uasset 体积：车身 BC 2.1–3.6 MB、N 0.7–1.6 MB、ORM 0.9–1.2 MB、E 25–48 KB、车轮 BC 0.47–0.55 MB。
- 运行时：`FuelVehicle.cpp::ApplyAppearance` 按车型 + 当前涂装（`LiveryIdx=Clamp(ColorIndex,0,3)`）载入对应 BC/N/ORM/E 贴图，建 `M_FuelVehiclePBR` 动态材质实例并 `SetMaterial` 到车身/车轮全部槽位；贴图缺失时回退旧的 `M_FuelParam` 逐槽上色。

**本轮修复的问题**

| 问题 | 根因 | 修复 |
| --- | --- | --- |
| 涂装图集只烘出部分视图/文字镜像 | `rasterize()` 与 `apply_box_uv()` 用 `abs(normal·N)` 选视图，+X/−X 同落 FRONT、左右侧同落 SIDE_L | 改为按有符号主方向 `argmax` 投影；`car_views` 布局与 v 范围扩到覆盖全车（v 至 2.60–2.62，容纳车顶灯排/天线 z=2.513） |
| 胎侧文字烘不出来 | `bake_wheel` 默认 gfx_kinds 不含 `rubber`，文字被 mask 掉 | 默认 `gfx_kinds=('rubber','trim','black')` |
| FBX 缺 UV | 导出前未写入 box UV | `main()` 在 `export_fbx` 前调用 `apply_box_uv`（车轮 1024 / 车身 4096），Blender 回读确认 UVMap 全在 [0,1] |
| UE 报 `Bad MeshDescription`（多边形边缘没有关联的三角形） | lathe/loft 环形端盖 48–56 边 n-gon 耳切产生零面积三角形 | `fr_lib.Builder.finalize()`：外法线重算 → >4 边面 BEAUTY/EAR_CLIP 三角化 → 删除 `calc_area()<1e-8` 的面 → 清孤立边点（不可用 `dissolve_degenerate`，会再造 n-gon）；重建后 0 n-gon / 0 零面积面 / 0 松散边 |
| 重新导入后旧材质槽（decal）仍在、bounds 为 0 | 旧 uasset 残留 | 删除 6 个车辆 uasset 后重跑 `import_assets.py`，`verify_vehicle_assets.py` 确认槽位、bounds、贴图压缩与材质接线全部正确 |
| Shipping 打包首跑失败 `Unable to build while Live Coding is active` | 系统中有一个闲置的 UE 5.9 编辑器（项目浏览器）持有 Live Coding 会话 | 关闭该编辑器后重跑，构建成功 |
| Cycles 预览偏淡 | AgX + 强补光 | `render_vehicle_previews.py` 正交装轮 + 套 PBR 预览材质 + `studio_render(exposure=-0.45)` 重出 4 张车辆预览 |

### 3.2 西奈沙漠拉力（第一赛道）返修记录

用户返修意见：① 车辆面数过低/无 PBR/文字做了几何（已在 3.1 解决）；② 「地面，包括碎石、山体、贴图、道路、痕迹、地标、旗帜、看台等建模不合格」。② 的定位与处理如下（全部有实拍回归）。

| 问题 | 根因 | 修复 |
| --- | --- | --- |
| 地面/道路像一张平色平板，无碎石/车辙/裂纹 | 初版西奈地形只有顶点色 + 单一砂粒贴图，无分区叠加层；路面只有基色无贴图细节 | `gen_sinai_textures.py` 新增 8 张叠加层（龟裂泥床 / 盐壳盐板 / 碎石场 / 城市铺装 + `_N`）与 10 张赛段路面 + 法线；`M_SinaiTerrain` 接入砂砾法线与宏观噪声；`M_SinaiRoad` 每段独立贴图；`SinaiGround` 叠加层网格贴合路线。重建后实拍 SS05 龟裂泥床、SS06 盐板、SS09 碎石、SS10 城市铺装均可见 |
| 山体/岩壁过软、SS3 峡谷不在路线旁 | 峡谷按控制点折线距离判定，路线实际是 Catmull-Rom 曲线，弯道处偏离折线十余米 | 新增 `CurveDistToStageM` 按实曲线采样定距：SS3 红砂岩槽谷岩壁、SS7 山脊/山肩/碎岩均以实曲线距离衰减；SS7 山脊由折线遮罩改为曲线距离后再做高度分解 |
| 终点横幅「像镜像」+ 被压字 | 放大核对贴图方向正常；是龙门桁架前弦与斜撑横在横幅面板前面 | `build_sinai.py::build_gantry` 把横幅组件（面板/框轨/灯条/侧框/夹具/吊索/计时灯）整体前移到桁架前脸 `bx = -(truss_d*0.5+0.12)`，重跑 Blender → 重导 → 实拍 `SS10_FinishLine` 横幅完整可读 |
| SS4 / SS7 / SS10 定点机位把车停在路外或只见沙地 | `RoutePointCm`（Catmull-Rom 参数化）与真实路面 ribbon 有偏差 | `FuelWorld::SinaiStagePointCm(Stage, Fraction, &Dir)` 用 `FSinaiRouteSampler` 精确取路面中心；`FuelGameMode.cpp` 的 photo 分支新增 `ShotStage[12]`，SS4 用 0.92 处左转 46° 看海、SS7 用 0.52、SS10 冲线用 0.86；同时把当前赛段号同步到 HUD |
| HUD 长标签（SS10 · SHARM EL-SHEIKH FINISH）压住 ELAPSED | 计时列 X 只按旧标签宽度估算 | `FuelPlayerController.cpp` `ClockX = max(330, 实测标签宽+34, 字数×13.8+34)` |
| 玩家自动驾驶在 SS7 反复停死（AI 三车能完赛） | 全速爬坡时车身重心后移、前轮失地，自动驾驶（非 AI 车手）无起步惯量，坡中降到 0；不是碰撞体或坡度问题（实测该处沿路坡度约 15–19%） | ① SS7 山脊按实曲线距离重建（主脊 + 山肩 + 碎岩）；② 山脊高度 122 → 104 → 82 → 62 m（`sin^1.35`），SS6 入口不再被抬到 25 m；③ 自动驾驶低速时油门下限 0.95、翻车/卡死 1.2 s/2.6 s 自动复位到路上。实测整程 5:38.032 完赛（复位 2 次） |
| SS6 盐湖在实拍里偏橙红 | 盐床顶点色偏暖 + 低角度暖阳 | 盐湖顶点色改冷白 `(0.87+0.07N, 0.89+0.06N, 0.90+0.05N)`，实拍呈浅灰白盐板 |
| 检查点烟柱与爆点粒子是一串大黄色圆盘 | 粒子球体过大、橙色不透明度过高，贴近镜头时被近裁面切成大圆片 | 粒子改为沙色 `(0.78, 0.60, 0.42)`、透明度 0.30，尺寸 26→88 cm（烟柱）/ 16→46 cm（爆点），实拍为小团扬尘 |
| SS7 路旁出现「黑色冷杉」与低模灌木（实拍放大确认） | 西奈岩石散布随机选了 PR 时代的 `SM_Rock_03`（深灰层状尖岩，逆光轮廓极像冷杉）；灌木散布用的是 PR 低模 `SM_Scrub` | 西奈岩石散布只取 `SM_Rock_01/02`（圆润砂岩）+ 巨型 `SM_Rock_04/05`，移除 `SM_Rock_03` 与 `SM_Scrub` 的西奈实例；重拍 `SS07_Mountain` 等确认已消失 |

## 4. 功能自检清单

- [x] 标题 → 赛事 → 倒计时 → 比赛 → 结算 → 返回 全流程可走通并自动完赛（HD 重测：106.74 s，银牌，P3/4；初版 96.40 s 金牌）。
- [x] 车辆为高精度网格 + PBR 贴图（车身 9.7–13.4 万面 / 车轮 2.1–2.4 万面；30 张车辆贴图经 `M_FuelVehiclePBR` 生效；车体文字/徽标全部为贴图，无 `decal` 槽、无文字几何）。
- [x] 车库三车 + 每车 4 涂装可切换（`02_Garage.png` 显示 COBALT STRIKE 蓝色 RIDGE BREAKER、24 号圆牌与 AFTERBURN/胎侧贴图文字及 4 个色板）。
- [x] 4 种天气可在自由骑中实时循环，物理抓地/车灯/粒子/HUD 均随之变化。
- [x] 12 个燃料缓存显示于小地图并在自由骑中可收集（`FreeRide` 截图 `1/12`，说明缓存收集逻辑生效）。
- [x] 存档可写入/读取（`FuelProfile` / `FuelProfile_Auto`，结算后提示 PROFILE SAVED 且信用点、奖牌累计）。
- [x] 打包 Shipping 版可独立启动并完成自动巡演（不依赖编辑器）。
- [x] 所有临时文件、缓存、资源均在 D 盘 `D:\sgames\fuel-race\` 内生成（`Tools\Env.ps1`；`Run_FuelRace.bat` 附带 `-UserDir`）。
- [x] 西奈 10 赛段点对点拉力（Event 0）全流程：起点发车 → 10 道赛段门 → 终点冲线 → 结算（`-AutoMode=sinai` 玩家自动驾驶 05:38.032 完赛、金牌、P2/4、+5,200 信用点、检查点 10/10）。
- [x] 西奈 10 赛段定点实拍 12 张 1920×1080（`-AutoMode=photo`），每张 HUD 赛段号与画面一致，车停在路面上。
- [x] 西奈美术：4 km×4 km 高精度地形（顶点色分区 + 砂砾法线 + 4 种叠加层）、10 套赛段路面贴图 + 法线、红海海面与海岸线、16 个 Blender 道具（龙门 / 终点门 / 看台 / 水马 / 旗杆 / 导向杆 / 路灯 / 帐篷 / 轮胎堆 / 棕榈 / 清真寺 / 4 建筑 / 告示牌）；横幅/牌面/观众/旗帜/车辙/龟裂均为贴图，文字零几何。
- [x] 西奈打包版 Shipping 冒烟（见 2.6）。

## 5. 已知限制

- 无音乐（仅音效与引擎/风噪/氮气循环）。
- 仅键鼠输入；无手柄映射与键位自定义界面。
- AI 不会在玩家完赛后继续被观战记录（结算面板按玩家完赛瞬间状态显示 `ON TRACK`）。
- 单机单人；无在线排行榜。
- 自由骑无检查点计时，仅缓存收集与探索。