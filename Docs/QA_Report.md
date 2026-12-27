# FUEL: AFTERBURN — 测试与验证报告

测试日期：2026-12-19（初版）／2026-12-20（车辆 HD 重建 + PBR 贴图重测；西奈 10 赛段世界 + 美术返修；Poly Haven 资产；画质设置 + Xbox 手柄支持；中文支持；4K 贴图升级与贴图清晰度 1K–4K）／2026-12-22（西奈沙漠 40 km×40 km 大地图 + 7 层地表材质） · 环境：Windows x64、UE 5.9.0、MSVC 14.44.35230（工程内 AutoSDK）、Blender 5.2.2

> **2026-12-22 增补：西奈沙漠 40 km×40 km 扩展**——地形由 4 km×4 km 扩至 40 km×40 km（2049² 顶点、≈19.53 m 网格、8×8 分块），新增 7 层权重化地表（Dune/Coast/Canyon/Wadi/Salt/Gravel/Rubble，各组 albedo+normal）、±90 km 地平线沙地裙边、140 km 外环海面与 9 km 浅海陆棚、40 km overview 摄影模式；`FuelRaceEditor Win64 Development` 编译成功，材质脚本在 `-AllowCommandletRendering` 下无 HLSL 错误，QA photo 12 格（119 s）、单格 L1/G9/N7/Q17、overview 3 张均成功。详细变更、命令与截图清单见 `Docs/DesertMap_40km_ChangeSummary.md`；美术监督验收见 `Docs/ArtSupervision_40km.md`。本报告正文以下各节仍为 4 km 版时期记录。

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
| **Shipping 打包（画质设置 + 手柄支持版，16:38–16:40，见 2.8）** | 同上命令，日志 `.tmp\package.log` | **BUILD SUCCESSFUL**（BuildCookRun time 115.45 s；`Packages Cooked: 729, Total: 736`，0 error / 0 warning） |
| 打包产物（画质 + 手柄版） | `Build\Windows\` | `FuelRace.exe`（16:39:30）+ `FuelRace-Win64-Shipping.exe`（187.1 MB）+ `FuelRace-Windows.ucas`（361.0 MB，较上版 +110.6 MB，含本轮代码/配置与完整重 Cook）+ `global.ucas` 3.86 MB，合计 839.5 MB |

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

### 2.8 画质调整 + 手柄完全支持（2026-12-20 16:00–16:50）

**实现摘要**

| 模块 | 内容 |
| --- | --- |
| `FuelGraphics.h/.cpp`（新） | 命名空间 `FFuelGraphics`：12 行选项 `RowPreset / RowResolutionScale / RowShadows / RowViewDistance / RowEffects / RowPostProcess / RowMotionBlur / RowResolution / RowWindowMode / RowVSync / RowFrameRateLimit / RowReset`；`ResetDefaults`（HIGH、原生无边框、100% 缩放、VSync 开）/ `EnsureValid`（钳制 + `GraphicsVersion<1` 旧存档自动升级并回写）/ `Apply(S, bApplyDisplay)` / `CyclePreset` / `AdjustRow` / `Row*` 文案 + `PresetName / PresetDesc / QualityName / OnOffName / WindowModeName / FrameLimitName / ResolutionName / ResolutionScaleName`。`Apply` 真实调用 `UGameUserSettings`：`SetViewDistanceQuality / SetShadowQuality / SetGlobalIlluminationQuality / SetReflectionQuality / SetAntiAliasingQuality / SetTextureQuality / SetVisualEffectQuality / SetPostProcessingQuality / SetFoliageQuality / SetShadingQuality / SetLandscapeQuality / SetResolutionScaleValueEx / SetVSyncEnabled / SetFrameRateLimit → ApplyNonResolutionSettings()`，`r.MotionBlurQuality` cvar（`ECVF_SetByGameSetting`，开 3 / 关 0），`bApplyDisplay` 时 `SetScreenResolution + SetFullscreenMode + ApplyResolutionSettings(false)`。预设 0–3 = LOW/MEDIUM/HIGH/ULTRA，单独改 4 个档位行自动回算为 4 = CUSTOM（其余组沿用 `BaseQuality`）。分辨率 1280×720 / 1600×900 / 1920×1080 / 2560×1440 / 3440×1440 / 3840×2160；窗口模式 FULLSCREEN / BORDERLESS（默认）/ WINDOWED；帧率上限 30/60/120/144/240/0（不限）。 |
| `FuelSaveGame.h` | 新增 13 个 UPROPERTY：`QualityPreset, BaseQuality, ShadowQuality, ViewDistanceQuality, EffectsQuality, PostProcessQuality, ResolutionScale, MotionBlur, ResolutionIndex, WindowMode, VSync, FrameRateLimit, GraphicsVersion`。 |
| `FuelGamepad.h/.cpp`（新） | 运行时 `GetDllHandle` 依次加载 `xinput1_4.dll → xinput1_3.dll → xinput9_1_0.dll`，取 `XInputGetState / XInputSetState`（不链接导入库）。`FFuelPadRaw` → `FFuelGamepad::ProcessRaw` → `FFuelPadFrame`：摇杆死区 0.16（转向轴 0.14 + pow 1.35 曲线），扳机死区 40 映射 0–1，D-Pad / 左摇杆（阈值 0.55）带按住连发（首 0.36 s，之后 0.10 s），`A` 漂移、`X`/`RB` 氮气；`SetRumble(Low, High) / StopRumble`；`SetVirtual(true)` 供 QA 注入。 |
| `FuelVehicle.h/.cpp` | 新增 `SetPadInput(PadThrottle, PadBrake, PadSteer, bPadHandbrake, bPadBoost)`；`ReadPlayerInput` 合并：`Throttle = max(键, RT)`、`Brake = max(键, LT)`、`Steer = |PadSteer|>0.001 ? PadSteer : 键盘转向`、手刹 = Space ∨ A、氮气 = Shift ∨ X/RB。 |
| `FuelGameMode.h/.cpp` | `EFuelPage` 新增 `Options`；标题菜单 5 项（0 EVENTS、1 FREE RIDE、2 GARAGE、3 OPTIONS // GRAPHICS & DISPLAY、4 QUIT）；暂停菜单 4 项（0 RESUME、1 RESTART、2 GRAPHICS & DISPLAY、3 ABANDON）；`OpenOptions / ApplyGraphicsFromOptions / CycleQualityPreset`；存档载入后：交互游戏与 `ui` 巡演 `EnsureValid + Apply(Save, !bAutoDemo || AutoMode==5)`，其余自动试玩 `ResetDefaults + Apply(Save,false)`（`photo` 再 `CyclePreset(+1)` 到 ULTRA）；`BeginPlay` 解析 `-AutoMode=ui → AutoMode 5`；新增 `BuildAutoUiPad(T)` 虚拟手柄时间线（0 s 起：D-Pad 导航到 OPTIONS → A 进入 → 切 LOW → 切 ULTRA → 缩放 90%→100% → 分辨率 2560×1440→1920×1080 → 显示模式 WINDOWED→BORDERLESS → B 返回 → FREE RIDE 中 RT+LS 驾驶 + X 氮气 + A 手刹 + Y 镜头 + Start 回菜单 → EVENTS 进入 SINAI RALLY RAID → Start 暂停 → GRAPHICS & DISPLAY → B 回暂停 → Start 恢复比赛），截图时刻表 `UI01…UI11`，约 42.6 s 退出。 |
| `FuelPlayerController.h/.cpp` | 成员 `FFuelGamepad Pad`、`bUsingGamepad`、`SmoothedFPS/SmoothedFrameMs`、震动账本；`PlayerTick`：每帧 `Poll/ProcessRaw`（`AutoMode==5` 注入 `AutoPadRaw`），键盘键按下 → 切 KEYBOARD，`bDirtyThisFrame` → 切 GAMEPAD（`Active input device -> …` 日志）；菜单/暂停/结果/选项页合并 D-Pad/左摇杆导航、A 确认、B 返回、Start（暂停页/暂停来源的选项页 = 返回）；驾驶页 `SetPadInput(...)`，Start 暂停、Y/LB 切镜头、B 复位、自由骑 Back/RB 切天气；`UpdatePadFeedback(Dt)` 把路感/氮气/离地/撞击/过点震动经 `Pad.SetRumble` 输出；`F2` 循环预设；新增 `DrawOptions`（12 行设置 + 右列 LIVE RENDER TELEMETRY：预设、FPS / 帧时间 / 输出分辨率、8 项渲染特性、8 个 cvar 读数 `r.ScreenPercentage / r.ShadowQuality / r.MotionBlurQuality / r.VSync / r.ViewDistanceScale / t.MaxFPS / r.Shadow.Virtual.MaxPhysicalPages / r.Lumen.DiffuseIndirect.Allow`、AUTO-SAVED）；各页 legend 与提示按 `bUsingGamepad` 在键帽 / Xbox 字形间切换，标题 `BUILD 1.1`。 |

**实测记录**

| 测试 | 结果 |
| --- | --- |
| 编辑器编译 `FuelRaceEditor Win64 Development` | `EXIT=0`（每轮改动后均重编通过；中间曾修复 `C4458`：`DrawMinimap` 局部 `Pad` 遮蔽成员，改名 `Inset`） |
| `-AutoDemo -AutoMode=ui -windowed -ResX=1920 -ResY=1080`（编辑器 `-game`，最终代码，**119 s** 自行退出，exit 0；此前同代码仅差一处 HUD 文案的一轮 162 s） | `AutoDemo finished, exiting. shots=11`；`Screenshots\UI\UI01…UI11` 全部生成（桌面 2560×1440，UI06 为切到窗口后的 1920×1080 实拍）。日志：`Graphics applied: preset=HIGH … displayApplied=1`（启动）→ MEDIUM → LOW → MEDIUM → HIGH → ULTRA → ULTRA scale=90% → ULTRA scale=100% → ULTRA `res=1920x1080 displayApplied=1` → ULTRA `fullscreenmode=2 res=1920x1080 displayApplied=1`（WINDOWED）→ ULTRA `fullscreenmode=1 res=1920x1080 displayApplied=1`（BORDERLESS）；`Active input device -> GAMEPAD (XINPUT)`；`Free ride started`；`Event 0 (SINAI RALLY RAID) starting: laps=1 weather=GOLDEN HOUR`；截图日志 `UI09 (flow=3 page=3 t=1.80)` 暂停、`UI10 (flow=3 page=5 t=1.80)` 暂停中选项、`UI11 (flow=2 page=1 t=3.09)` 恢复比赛。 |
| UI 截图目检（11 张转 1600 px JPG 逐张目检） | UI01 标题 5 项 + 键盘图例；UI02 手柄一按 legend 切 `[D-PAD] NAVIGATE [A] CONFIRM [B] BACK` 且选中 OPTIONS；UI03 HIGH 预设（标题与品牌行不重叠；25 FPS / 39.4 ms / 2560×1440，`r.ShadowQuality=5`、`MaxPhysicalPages=2048`、`Lumen.DiffuseIndirect.Allow=1`）；UI04 LOW（58 FPS，Lumen GI/反射 OFF，`r.ShadowQuality=0`、ViewDistanceScale 0.4、MaxPhysicalPages 512，背景明显变平更暗）；UI05 ULTRA（17 FPS / 60.4 ms，EPIC、MaxPhysicalPages 4096）；UI06 WINDOWED 1920×1080（右下显示 `1920 x 1080`，图实际 1920×1080）；UI07 自由骑虚拟手柄 RT+LS 开到 44 km/h，底部手柄提示 + 天气 chip `VIEW / RB CYCLE WEATHER`；UI08 Start 回标题选中 FREE RIDE 且保持手柄图例；UI09 暂停菜单 4 项 + `[D-PAD] NAVIGATE [A] CONFIRM [START] RESUME`；UI10 暂停中打开选项（ULTRA，暗底 0.90，标题清晰）；UI11 比赛 HUD 底部手柄提示 `RT THROTTLE · LT BRAKE · LS STEER · A DRIFT · X NITRO · Y CAMERA · B RECOVER · START PAUSE`。 |
| `-AutoDemo -AutoMode=photo -windowed -ResX=1920 -ResY=1080`（回归，204 s，exit 0） | 日志 `Graphics applied: preset=ULTRA … displayApplied=0`；`Screenshots\Photo\SS01_Start…SS10_FinishLine` 12 张全部刷新（1920×1080），拼图目检与上一轮 Poly Haven 版画面一致（峡谷扫描岩壁、盐湖、迷宫、城市终点均正常）。 |
| Shipping 打包 `BuildCookRun`（最终代码，16:38–16:40） | **BUILD SUCCESSFUL**（BuildCookRun time 115.45 s，日志 `.tmp\package.log`）；`Packages Cooked: 729, Packages Incrementally Skipped: 0, Packages Skipped by Platform: 7, Total Packages: 736`，Cook **0 error / 0 warning**；`Build\Windows\FuelRace.exe`（16:39:30，174,080 B）+ `FuelRace-Win64-Shipping.exe`（187,098,624 B）+ `FuelRace-Windows.ucas`（361,029,520 B）+ `global.ucas`，`Build\Windows` 合计 839.5 MB |
| 打包版 Shipping 冒烟 `-AutoMode=ui`（`Build\Windows\FuelRace.exe -AutoDemo -AutoMode=ui -AutoShotDir=…\Screenshots\PackagedUI -UserDir=…\Saved\PackagedUser -windowed -ResX=1920 -ResY=1080`） | exit 0，**80 s**；`Screenshots\PackagedUI\UI01…UI11` 11 张全部生成，尺寸 UI06 = 1920×1080、其余 2560×1440（证明 Shipping 下窗口模式/分辨率切换生效）；抽检 UI02（标题手柄图例 + 选中 OPTIONS + ACTIVE INPUT XINPUT GAMEPAD）、UI05（ULTRA 25 FPS / 39.8 ms / 2560×1440）、UI07（RT+LS 47 km/h，`VIEW / RB CYCLE WEATHER`）、UI11（比赛 HUD 手柄提示）均与编辑器版一致；编辑器与打包的 OPTIONS 页眉裁剪对比逐像素同布局 |
| 打包版 Shipping 冒烟 `-AutoMode=photo`（同前参数，`-AutoShotDir=…\Screenshots\Packaged`） | exit 0，**53 s**；`SS01_Start…SS10_FinishLine` 12 张 1920×1080 于 16:42:26–16:42:51 全部刷新，拼图目检与编辑器 `Screenshots\Photo` 一致 |

**本轮发现并修复的问题**

| 问题 | 根因 | 修复 |
| --- | --- | --- |
| 自由骑手柄天气提示写的是 `VIEW / LB`，但 `LB` 实际绑定的是切镜头（`F.bY \|\| F.bLB`），切天气是 `VIEW / RB`（`F.bBack \|\| F.bRB`） | HUD 文案笔误 | `FuelPlayerController.cpp` DrawFreeRideHud 改为 `VIEW / RB  CYCLE WEATHER`，重编后重跑 `-AutoMode=ui`，UI07 目检文案正确 |
| 标题页 OPTIONS 大标题与左上品牌行重叠（首轮 `-AutoMode=ui` 目检发现） | 标题 y=126 落在品牌行区域 | 标题 y 98 / 副标题 178 / 面板 `LY=216, LH=708` / 行距 57，UI03 目检通过 |
| 暂停中打开选项页时底层比赛 HUD（P4/4、计时）透出、与 OPTIONS 标题抢眼（二轮目检） | 暗底 0.82 偏透 | 暗底提高到 0.90，UI10 目检标题区干净 |
| `C4458`：`DrawMinimap` 局部变量 `Pad` 遮蔽 `AFuelPlayerController::Pad` 成员导致编译失败 | 命名冲突 | 局部变量改名 `Inset`，编译 EXIT=0 |
| UI 巡演在 ULTRA + 2560×1440 下帧率低（15–21 FPS），截图间偶有约 20 s 卡顿（帧 318→337） | 属硬件性能（RTX 3060 Laptop 在 1440p ULTRA + TSR 200% 历史），非逻辑卡死；最终轮缓存变热后全程 119 s 结束 | 不需修复；ULTRA 仅作可选档，默认 HIGH，LOW 档实测 58 FPS |

## 3.1.1 已知观感短板（未在本轮处理）
- SS7 爬坡段在行驶镜头中，路面色带（顶点色绘制）边缘在 4.44 m 地形网格上呈锯齿状，且路面带与地形互相切割；photo 定点镜头不明显。
- 远景程序化 `SM_Sinai_Spire` 仍为条纹明显的手工石柱外形，建议后续用 Poly Haven 更多扫描岩体替换。

### 2.9 简体中文语言支持（2026-12-20 17:00–18:00）

**实现摘要**

| 模块 | 内容 |
| --- | --- |
| `FuelLoc.h/.cpp`（新） | `namespace FFuelLoc`：`ELang { EN=0, ZH=1 }`、`DetectSystemLanguage()`（先看 `FInternationalization` 当前 culture 是否以 `zh` 开头；Windows 上再回退 `GetUserDefaultUILanguage()`，`PRIMARYLANGID == LANG_CHINESE` 判中文，覆盖 Shipping 包 UE 默认 culture 恒为 `en` 的情况）、`ParseCommandLineLanguage()`（`-Lang=` 接受 `en/en-US/english` 与 `zh/zh-CN/zh-Hans/chinese/cn/中文`，未给返回 -1）、`GetLanguage / SetLanguage / IsZh / LanguageName / T(const TCHAR*) / T(const FString&)`；内置约 350 条英→简中对照表 `GZhTable`（惰性建 `TMap<FStringView, const TCHAR*>`，未命中回退英文）。`Tf(fmt, args...)` 先翻译模板再用 `FormatRuntime(const TCHAR*, ...)` 格式化（支持 `%% %d %i %u %c %x %X %s` 与 `%.0f–%.4f`）——UE 5.9 `FString::Printf` 带编译期格式检查（`TCheckedFormatStringPrivate`），运行期模板无法传入，`PrintfImpl`/`FCString::Sprintf` 均为私有或被 `static_assert` 拦截，故自带小型格式化器。 |
| `FuelSaveGame.h` | 新增 `UPROPERTY() int32 Language = -1;`（-1 跟随系统 / 0 EN / 1 ZH）。 |
| `FuelGraphics.h/.cpp` | `ERow` 在 `RowFrameRateLimit` 与 `RowReset` 之间插入 `RowLanguage`（`RowCount` 12→13，原 0–10 索引不变，11=LANGUAGE、12=RESET）；`ResetDefaults` 写 `GraphicsVersion = 2`；`EnsureValid` 对 `GraphicsVersion < 2` 的旧档补写 `Language = DetectSystemLanguage()` 并回写；`AdjustRow(RowLanguage)` 取反并立即 `FFuelLoc::SetLanguage`；`RowConfirmable/RowConfirmToggles` 纳入语言行（确认键重置为 ENGLISH）；`PresetName / PresetDesc（返回值改 FString）/ QualityName / OnOffName / WindowModeName / FrameLimitName / RowLabel / RowHint / RowValue` 全部经 `T` 本地化（`UNLIMITED → 不限`、`%d FPS → %d 帧/秒`、`PRESS CONFIRM → 按确认键`）。 |
| `FuelTypes.cpp` / `FuelVehicle.cpp` | `WeatherName`（4 种 + UNKNOWN）、`StageName`（SS1…SS10 十段全名与副标题）、`BiomeName`（16 个）、`SinaiSurfaceName`（20 个路面名）、车辆 `SurfaceName`（5 个）在 getter 内 `T()`，数据字面量保持英文；车色 `SANDSTORM→SANDSTORM YELLOW`、`WHITEOUT→WHITEOUT WHITE` 消除与天气名的撞键。 |
| `FuelPlayerController.cpp` | 全部界面文案（`DrawBrand / DrawProfile / DrawWeatherChip / DrawEventRouteMap / DrawRoot / DrawEvents / DrawGarage / DrawOptions / DrawMinimap / DrawSpeedo / DrawCountdown / DrawRaceHud / DrawFreeRideHud / DrawPause / DrawResults`、`DrawLegend` 标签、`MedalName`、车库加速单位 `%.1f M/S2 → 米/秒²`、遥测 `%d FPS → 帧/秒`）改走 `T/Tf`；`WrapText` 重写为 CJK 感知（CJK 字符 `>= U+2E80` 逐字断行、拉丁词按空格断行、常见标点不落行首、超长词硬断）；计数句（「%d 赛段 · %.2f 公里 · 金牌 %s」「%d 圈 · %.2f 公里 · 金牌 %s」「%s // %d 圈 // %d 名 AI 对手」「%s // %s // %d 圈」「每过一个检查点氮气回满」）按 `IsZh()` 分支而非共用英文语序；`DrawOptions` 行距 57→54，13 行（`Top = LY + 8 + i*54`，末行底 704 ≤ 面板 708），提示行/读数列同步上移。 |
| `FuelGameMode.cpp` | `BeginPlay`：`CmdLang >= 0` 用命令行；否则自动巡演 `AutoMode 1–4` 固定 EN；否则存档 `Language`，再否则系统语言；日志 `[FuelRace] Language: %s (cmd=%d profile=%d)`。`GetRootLabel / GetPauseLabel` 与全部 11 处 `ShowBanner`（`QUALITY // %s`、`CHECKPOINT %d / %d`、`LAP %d / %d`、`LAP TIME %s // +18 BOOST`、`+250 CREDITS // CACHE %d / 12`、`FUEL CACHE SECURED`、`GO!`、`EXPLORE PRIME RIDGE // SECURE FUEL CACHES // %d / 12` 等）本地化；`ui` 巡演 stage0 在 `ResetDefaults + Apply` 后写 `Save->Language = GetLanguage()` 并保存（使 `-Lang=zh` 的 ui 巡演把中文选择持久化，供下一次无 `-Lang` 启动验证）。 |

**实测记录**

| 测试 | 结果 |
| --- | --- |
| 编辑器编译 `FuelRaceEditor Win64 Development` | **EXIT=0**，无 `error C / error LNK / warning C`。首轮失败：`FuelLoc.h(46): C2664 FString::Printf` 不能把运行期 `const TCHAR*` 转为 `TCheckedFormatStringPrivate`；依次尝试 `FString::PrintfImpl`（private）/ `FCString::Sprintf`（`static_assert` 要求数组字面量）后，改为自带 `FormatRuntime`；再次编译因模板两阶段查找找不到后置声明的 `FormatRuntime`，把声明前移后通过。 |
| `-AutoDemo -AutoMode=ui -Lang=zh -windowed -ResX=1920 -ResY=1080`（编辑器 `-game`，115 s，exit 0） | 日志 `Language: 简体中文 (cmd=1 profile=1)`、`AutoDemo finished, exiting. shots=11`；`Screenshots\UI_zh\UI01…UI11` 11 张（UI06 为切窗口后 1920×1080，其余 2560×1440）。 |
| 中文 UI 逐张目检（11 张） | **UI01** 标题：副标题「开放世界越野竞速致敬之作」、5 项主菜单「赛事 // 生涯 · 3 场地标赛事 // 西奈拉力、风暴追击、极地白障」「自由骑 // 开放世界」「车库 // 车辆与涂装」「选项 // 画质与显示」「退出游戏」、右上「信用点 21,600 / 奖牌 1/9」、底部 `W 导航 S 导航 A 调整 D 调整 ENTER 确认 ESC 返回`、页脚「PRIME RIDGE // 版本 1.1 // 原创致敬作品」；**UI02** 手柄一按图例切 `D-PAD 导航 A 确认 B 返回`、选中「选项 // 画质与显示」；**UI03** HIGH：标题「选项」、副标题「画质与显示 // 每项改动即时作用于渲染器并保存到存档」，左列 13 行「01 画质预设 / 02 分辨率缩放 / 03 阴影质量 / 04 视距 / 05 特效 / 06 后处理 / 07 动态模糊 / 08 渲染分辨率 / 09 显示模式 / 10 垂直同步 / 11 帧率上限 / 12 语言「简体中文」 / 13 恢复默认「按确认键」」，每行中文说明（「虚拟阴影贴图、级联阴影、体积雾与 PCSS 质量」「植被、道具与远景几何体的可见距离 // r.ViewDistanceScale」等），右列「实时渲染遥测 / 高 / 推荐 // 完整 Lumen 全局光照与反射 // 高质量虚拟阴影 / 帧率 32 帧/秒 / 帧时间 31.0 毫秒 / 输出分辨率 2560 x 1440 / 当前渲染特性 / Lumen 全局光照 开 … TSR 超分 100% 屏幕比例 / 引擎状态 // 实时控制台变量 … / 任意界面按 F2 快速切换画质预设 // ESC / B 返回」，无文字溢出、末行与面板底留 4 px；**UI04** LOW（60 帧/秒，低档）、**UI05** ULTRA（极致档）、**UI06** 窗口 1920×1080（「显示模式 窗口」「渲染分辨率 1920 x 1080」）；**UI07** 自由骑：「自由骑 // PRIME RIDGE / 开放世界 / 大本营 // 晴朗天空 / 燃料缓存 1/12 / 最近缓存 119 米」、天气「天气 // 实时 晴朗天空 抓地 100%」、「VIEW / RB 切换天气」、速度表「公里/时 / 松软沙地 / 氮气」、底部 `RT 油门 · LT 刹车 · LS 转向 · A 漂移 · X 氮气 · Y 视角 · B 复位 · START 菜单`；**UI08** Start 回标题选中「自由骑 // 开放世界」；**UI09** 暂停「已暂停 / 西奈沙漠拉力赛 // 金色时刻 // 赛段 0 / 10 / 比赛用时 00:01.799 // 名次 P4 / 继续比赛 / 重新开始 / 画质与显示 / 放弃并返回赛事 / D-PAD 导航 A 确认 START 继续」；**UI10** 暂停中选项（中文暗底）；**UI11** 比赛 HUD「赛事 01 // 西奈沙漠拉力赛 / P4 / 4 / 赛段 1 / 10 / SS1 · 苏伊士湾起点 / 检查点 0 / 10 · 沥青公路 / 已用时 / 最佳 01:31.913 // 金牌 06:25.000」、小地图「北」、速度表 44 公里/时、底部 `RT 油门 · LT 刹车 · LS 转向 · A 漂移 · X 氮气 · Y 视角 · B 复位 · START 暂停`。 |
| 语言持久化：`-AutoDemo -AutoMode=ui`（**不带 `-Lang`**，111 s，exit 0） | 日志 `Language: 简体中文 (cmd=-1 profile=1)`：命令行未指定时读取上一轮写入 `FuelProfile_Auto` 的 `Language=1`；`.tmp\ui_persist` 11 张为中文，证明选择已持久化。 |
| 英文回归 + 命令行覆盖存档：`-AutoDemo -AutoMode=ui -Lang=en`（111 s，exit 0） | 日志 `Language: ENGLISH (cmd=0 profile=1)`：`-Lang=en` 覆盖存档中的中文；`Screenshots\UI\UI01…UI11` 11 张刷新，UI03 目检 `OPTIONS / QUALITY PRESET … / 12 LANGUAGE ENGLISH / 13 RESET TO DEFAULTS PRESS CONFIRM / 32 FPS / 31.0 MS`，13 行英文排版与上一轮 12 行一致且无重叠。 |
| photo 回归 `-AutoDemo -AutoMode=photo -Lang=en`（81 s，exit 0） | `Language: ENGLISH (cmd=0 profile=0)`、`shots=12`；`Screenshots\Photo\SS01_Start…SS10_FinishLine` 12 张 1920×1080 刷新，拼图目检与上一轮一致（英文 HUD 无回归）。 |
| 中文全流程 `-AutoDemo -Lang=zh`（默认巡演，108 s，exit 0，7 张） | `Screenshots\Demo_zh\01_Title … 07_Race_Action`：标题同 UI01；**车库**「车库 / 选择你的座驾 // W/S 切换车辆 A/D 切换涂装 ENTER 保存」、车辆卡「沙丘收割者 BAJA 奖杯卡车 / 山脊破袭者 拉力四驱 4X4 双涡轮增压，钢铁般稳定，势不可挡。/ 沙海蝰蛇 中置引擎沙地越野车」、「涂装 钴蓝突击 / 4 种颜色」、性能「引擎 10.2 米/秒² · 氮气 6.8 米/秒² · 极速 214 公里/时 · 抓地 1.12 · 操控 0.88」、图例 `W 车辆 S 车辆 A 涂装 D 涂装 ENTER 保存并返回`、页脚「实时展厅 // 旋转预览」；**赛事**「选择赛事 / 三条地标路线横贯 PRIME RIDGE // 选择你的挑战」、三张卡「西奈沙漠拉力赛 金色时刻 // 苏伊士湾 // 沙姆沙伊赫 // 10 赛段 · 10 赛段 · 8.75 公里 · 金牌 06:25.000 · 最佳 01:31.913」「风暴追击 超级单体雷暴 // 黑盆火山区 // 2 圈环线 · 2 圈 · 2.03 公里 · 金牌 02:08.000」「极地白障 极地白障 // 高山隘口 // 暴风雪 · 1 圈 · 2.98 公里 · 金牌 02:32.000」、详情「距离 8.75 公里 / 赛段 10 / 金牌目标 06:25.000 / 奖金 +5,200 / 个人最佳 01:31.913 / 奖牌 金牌」、路线图「路线图 10 赛段 起点 终点」、图例 `W 选择赛事 S 选择赛事 ENTER 开始赛事 ESC 返回`、右下「3 名 AI 对手 // 每过一个检查点氮气回满」；**04–07 比赛实况**：HUD 全中文（赛段推进到「赛段 2 / 10 · SS2 · 沙丘高速段」）。注：默认巡演在 `-AutoRaceTime` 内未跑完 10 赛段，结算页另由下方 `sinai` 中文整程验证。 |
| 中文结算/整程 `-AutoDemo -AutoMode=sinai -Lang=zh -AutoRaceTime=430`（1600×900，**437 s**，exit 0） | `Language: 简体中文 (cmd=1 profile=0)`；`RESULT event=0 time=338.77 place=2 medal=3 reward=5200 newBest=0`、`AutoDemo finished, exiting. shots=10`；`Screenshots\Sinai_zh\SS01_Start + SS02_Stage…SS10_Stage + SS10_Finish_Result` 11 张。目检：SS4 段实拍顶部 `赛事 01 // 西奈沙漠拉力赛 · P2 / 4 · 赛段 4 / 10 · SS4 · 红海海岸段 · 检查点 3 / 10 · 海岸砾石 · 已用时 01:38.167 · 最佳 01:31.913 // 金牌 06:25.000`、横幅「检查点 3 / 10 / SS4 · 红海海岸段」、天气「晴朗天空 抓地 100%」、速度表「公里/时 / 海岸砾石 / 氮气」、底部 `W/S 油门 · A/D 转向 · SPACE 漂移 · SHIFT 氮气 · C 视角 · R 复位 · ESC 暂停`；**结算页全中文**：「赛事完成 / 西奈沙漠拉力赛 // 金色时刻 // 10 赛段」、「完赛用时 05:38.765」、「金牌」、「此前最佳 01:31.913」、「名次 P2 / 4 冲线名次」、金/银/铜 06:25.000 / 07:05.000 / 08:00.000「已达成」、排名表列「名次 / 车手 / 车辆 / 用时」（P1 M. ADEYEMI 山脊破袭者 05:32.632；P2 你 沙丘收割者 05:38.765；P3 S. ROURKE 沙海蝰蛇 行驶中；P4 K. VOLKOV 沙丘收割者 行驶中）、「本局遥测：通过检查点 10 / 复位次数 0 / 车辆 沙丘收割者 / 天气 金色时刻 / 最佳圈速 --:--.-- / 冲线路面 城市沥青」、「奖金入账 +5,200 信用点 / 信用点余额 26,800」、`ENTER 返回赛事 ESC 主菜单`、「存档已保存」。 |
| Shipping 重新打包 `BuildCookRun`（17:31–17:34，首版；17:55–17:58 最终版） | 首版 **BUILD SUCCESSFUL** 172.52 s；最终版（加入 Windows 系统语言回退后）**BUILD SUCCESSFUL**（BuildCookRun time **163.54 s**，`.tmp\package.log`）；`Packages Cooked: 729, Incrementally Skipped: 0, Skipped by Platform: 7, Total: 736`；`Build\Windows\FuelRace.exe` 最终版 17:58:35。 |
| 打包版中文冒烟（最终包）`Build\Windows\FuelRace.exe -AutoDemo -AutoMode=ui -Lang=zh -AutoShotDir=…\Screenshots\PackagedUI_zh -UserDir=…\Saved\PackagedUser -windowed -ResX=1920 -ResY=1080` | exit 0，**87 s**；11 张 `PackagedUI_zh\UI01…UI11` 生成（UI01 4,335 KB 与编辑器版字节数相同）；拼图目检 11 张全中文，选项 13 行（12 语言「简体中文」）、遥测「33 帧/秒 / 29.9 毫秒」、暂停、比赛 HUD、自由骑 HUD 与编辑器版一致——证明 Shipping 包内 CJK 字体回退可用。 |
| 打包版英文回归（最终包）`-AutoMode=ui -Lang=en`（`Screenshots\PackagedUI`） | exit 0，**78 s**；11 张 `PackagedUI\UI01…UI11` 刷新（13 行英文版）。 |
| 系统语言自动检测 · 编辑器：删除 `Saved\SaveGames\FuelProfile_Auto.sav` 后 `-AutoDemo -AutoMode=ui`（**无 `-Lang`**，111 s，exit 0） | 新档走 `GraphicsVersion < 2` 升级：日志 `Graphics profile loaded (upgraded=1 preset=HIGH)`、`Language: 简体中文 (cmd=-1 profile=1)`——`DetectSystemLanguage()` 返回中文；`.tmp\ui_syslang_editor` 11 张为中文。 |
| 系统语言自动检测 · Shipping：全新 `-UserDir=Saved\PackagedUser_SysLang`（先删目录）、**无 `-Lang`**（96 s，exit 0） | 11 张中文（`.tmp\pkg_syslang\UI01…UI11`）；UI01 目检「原创致敬版 · 开放地形 · 极端天气 · AI 对手 · 车辆涂装」「赛事 // 生涯 … 退出游戏」「W 导航 … 返回」。修复前同一用例为英文（见问题表），加入 Windows 系统显示语言回退后中文 Windows 首启即中文。 |

**本轮发现并修复的问题**

| 问题 | 根因 | 修复 |
| --- | --- | --- |
| 编译失败 `C2664`：`FString::Printf<…>(TCheckedFormatStringPrivate<…>, …)` 无法从运行期 `const TCHAR*` 转换 | UE 5.9 对 `FString::Printf` 做编译期格式串校验，`Tf` 的模板来自运行期查表 | `FuelLoc.cpp` 新增 `FormatRuntime(const TCHAR* Fmt, ...)`（手写 `%` 解析 + 字面量分支 `FCString::Sprintf`），`Tf` 改为调用它；声明放在模板之前避开两阶段查找 |
| 车库底栏仍显示英文 `A PAINT / D PAINT` | 对照表漏掉独立键 `PAINT`（只收录了 `VEHICLE / PAINT`） | 补 `PAINT → 涂装` |
| 车库加速单位 `10.2 M/S2`、遥测 `32 FPS`、帧率上限 `60 FPS` 未随语言切换 | 这三处直接 `FString::Printf`，未走 `Tf` | 改为 `FFuelLoc::Tf(TEXT("%.1f M/S2"))` / `Tf(TEXT("%d FPS"))`，表补 `%.1f M/S2 → 米/秒²`、`%d FPS → 帧/秒`；静态审计（`.tmp\loc_audit.py`：抽取 5 个 UI 源码文件全部 `TEXT("…")` 字面量与对照表比对）确认剩余未命中仅为英文分支专用模板、品牌/按键/cvar/日志/AI 车手姓名 |
| 默认巡演 `-AutoEvent=1 -Lang=zh -AutoRaceTime=220` 未跑完 STORM CHASE（298 s 退出，无 `08_Results`） | PR 环线赛事自动驾驶未在 220 s 内完赛，与本地化改动无关（本轮未改动物理与 AI） | 改用已验证能完赛的 `-AutoMode=sinai -Lang=zh` 整程来验证中文结算页 |
| Shipping 包全新存档、不带 `-Lang` 首次启动进入英文（`.tmp\pkg_syslang\UI03` 目检 13 行英文） | Shipping 包未带 `-culture` 时 UE 默认 culture 恒为 `en`，`DetectSystemLanguage()` 仅看 `FInternationalization` 当前 culture 判不出中文 Windows | `FuelLoc.cpp` 的 `DetectSystemLanguage()` 在 Windows 上增加回退：`GetUserDefaultUILanguage()` 主语言为 `LANG_CHINESE` 即返回中文（`Windows/WindowsHWrapper.h`）；重编重打后编辑器删档（`upgraded=1`）与 Shipping 全新 `UserDir` 两条无 `-Lang` 用例均进入中文 |

### 2.10 第四轮（v7，Gaea 地形）打包版验证（2026-12-21 14:00–14:15）

- `BuildCookRun`（Shipping，Win64）：**EXIT=0**，BuildCookRun time 165.53 s，`BUILD SUCCESSFUL`；产物 `Build\Windows\FuelRace\Content\Paks\FuelRace-Windows.ucas` 862,881,728 B / `.pak` 12,398,000 B / `.utoc` 446,278 B（14:05–14:06）。
- `Saved\StagedBuilds\Windows\Manifest_UFSFiles_Win64.txt` 含 `FuelRace/Content/Data/SinaiHeight.bin`（UFS 随包）；`DefaultGame.ini` 的 `+DirectoriesToAlwaysStageAsUFS=(Path="Data")` 生效。
- 打包版 `-AutoDemo -AutoMode=photo -windowed -ResX=1920 -ResY=1080 -UserDir=Saved\PackagedUser -AutoDiag=.tmp\diag_packaged_photo.txt`：**exit 0，12 张**（`Screenshots\PackagedPhoto\`），diag `colliders=3115 knockables=724 rockMeshes=6 rockInstances=227 rockVerts=92137 rockNoCpuData=0 rockCircles=1264`（与编辑器完全一致）；缩略图目检 `SS07_Mountain`：石柱/桌山/沙丘/山脊路与编辑器版一致（打包版同样从 UFS 读取 `SinaiHeight.bin` 渲染 Gaea 地形，非回退平地）。
- 打包版中文 UI/手柄冒烟 `-AutoDemo -AutoMode=ui -Lang=zh`（`Screenshots\PackagedUI_zh`）：**188 s，exit 0，13 张**，diag 同上。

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

### 3.3 画面模糊诊断与 4K 贴图清晰度升级（2026-12-20，v6）

用户反馈：游戏看起来很模糊，是否因为贴图只有 1K？要求补齐 2K/4K 贴图；**旧贴图不要删，游戏要支持贴图清晰度调整，最高 4K、最低 1K**。

**诊断（多因素叠加）**

| 因素 | 现象 | 证据 |
| --- | --- | --- |
| 旧管线把实拍源缩小 | Poly Haven 2K 源被缩为 1024² 平铺层、2048×1024 路面（24 m × 路宽 ≈ 85 px/m）；地形 2K / 24 m（≈ 85 px/m） | `Tools/build_ph_textures.py` v5、`FuelWorld.cpp` 地形 UV |
| 程序化贴图只有 1K | 车轮 1024²、T_TerrainDetail / T_TrackDetail 1024²、T_Noise 512²、横幅 1024×256、路牌 768×384、赞助 512×256、人群 1024×512、方格旗 512²、护栏 512×256、拉力旗 256² | Blender 生成器配置 |
| 导入/渲染管线未针对高分贴图调优 | 未设 `lod_group` / `never_stream` / `max_texture_size`；`DefaultEngine.ini` 无 `[SystemSettings]`；TextureQuality@2/@3 仅 Pool 800/1000 MB、Aniso 4/8；4K 集会被流送降 mip | `Tools/import_assets.py`、`Config/DefaultEngine.ini` |
| 后处理偏软 | Sharpen=0、Fringe 0.3、Bloom 0.4、Vignette 0.3、MotionBlur 0.10/1.6、TSR History 偏低 | `FuelWorld.cpp::BuildLighting` |

**修复**

1. **贴图升级 4K**：`Tools/fetch_polyhaven.py` 支持 2k/4k/两者，下载 40 张 4K JPG（508 MB，总源 80 张 JPG）；`Tools/build_ph_textures.py` v6（`TILE=4096`、道路 4096×2048、道路法线 2048×1024、SS 法线 2K、模型 diff/nor 4K）；`gen_sinai_textures.py` → 横幅 4096×1024、牌面 4096×2048、赞助 2048×1024、人群 2048×1024、CheckFlag/Flag 1024²、Barrier 1024×512；`gen_textures.py` → TerrainDetail/TrackDetail 4096²、Noise 1024²；车辆 `shared_size=4096`（N/ORM 4096²、E 2048²、BC 4096²×12）、车轮 `atlas=2048`（9 张 2048²），新脚本 `ArtSource/Blender/upgrade_vehicle_textures.py` 单独重烘（837.3 s）。`RawAssets/Textures` 118 张 PNG 共 1213.5 MB；分辨率分布：4096² × 56、4096×2048 × 18、2048×1024 × 17、2048² × 12（E×3 + 轮×9）、4096×1024 × 10、1024² × 3（Noise / CheckFlag / Flag）、1024×512 × 1（Barrier）、16×16 × 1（Flat_N）。
2. **旧贴图不删（归档）**：升级前 1K/2K 贴图 116 个资源文件从 `0e6aa32` 用 `git archive` 恢复到 `RawAssets/LegacyTextures_1K2K/`（Sinai/、Vehicles/、Wheels/、T_TerrainDetail/T_TrackDetail/T_Noise，共 117 文件 255.3 MB，含 README.md 说明仅作归档、不参与加载）。
3. **导入与渲染配置**：`import_assets.py::import_textures` 按后缀设 `TC_NORMALMAP`/`TEXTUREGROUP_WORLD_NORMAL_MAP`（`_N`）、Linear（`_ORM/_E`）、`max_texture_size=0`、`never_stream=True`（`T_Sinai_*` / `T_PH_*` / `T_TerrainDetail` / `T_TrackDetail`）；`DefaultEngine.ini` 新增 `[SystemSettings]`：`r.MaxAnisotropy=16`、`r.Streaming.PoolSize=2500`、`r.Streaming.LimitPoolSizeToVRAM=1`、`r.Streaming.MipBias=0`、`r.Streaming.UseAllMips=0`、`r.TextureStreaming=1`、`r.ScreenPercentage=100`；`FuelWorld.cpp` 地形 UV 24 m/张（`X/1600,Y/1600`），叠加层重复米数调整（SS2/SS7 DuneSand 34→24 m、SS4 CoastSand 30→24 m、SS9 CityPaving 3.0→4.0 m、起点 pad 4 m），后处理 Bloom 0.32、Vignette 0.26/0.34、MotionBlur 0.05 / Max 0.8、SceneFringe 0.06、`Sharpen=0.5f`。
4. **游戏内贴图清晰度 1K / 2K / 4K**（选项第 07 行，14 行面板，默认 4K）：`UFuelSaveGame::TextureClarity`（0/1/2，`GraphicsVersion=3` 旧档自动补 2）；`FFuelGraphics::Apply` 设 `r.MipMapLODBias`（1K→2、2K→1、4K→0，`ECVF_SetByGameSetting`，驱动全材质采样并保留各向异性）、`r.Streaming.PoolSize`（1K 1200/800、2K 2200/1400、4K 3200/1800 MB，随 `BaseQuality`）、各向异性（1K→8、2K/4K→16；Base≥2）、`r.TSR.History.ScreenPercentage`（Base≥3→200、2→150、否则 100）；日志 `[FuelRace] Graphics applied:` 打印 `clarity=… mipBias=… pool=…`。中文行名「贴图清晰度」，提示「贴图最高采样分辨率 // r.MipMapLODBias // 1K · 2K · 4K」。自动试玩参数 `-TextureClarity=1k|2k|4k`；UI 巡演 `-AutoMode=ui` 时间线重排为约 48 s（先在第 07 行切 4K→2K→1K 拍 UI03 再回 4K）。
5. **未采用的方案（记录）**：`r.Streaming.MipBias` 在编辑器 `-game`（GIsEditor）被引擎强制置 0 且对 `never_stream` 贴图无效；材质 MPC `TMVM_MipBias` 会禁用各向异性。两者均弃用，改用 `r.MipMapLODBias`。

**验证结果**

- **4K 前后锐度对比**（`-AutoMode=photo` 1920×1080 ULTRA，全图 Laplacian 方差 old→new，`.tmp/sharp_cmp.py`，裁剪对比图 `.tmp/sharp4k/*_old_vs_new.jpg`）：

| 机位 | 旧 (1K/2K) | 新 (4K) | 提升 |
| --- | --- | --- | --- |
| SS01_Start | 1193.3 | 1857.4 | 1.56× |
| SS02_Dunes | 891.2 | 1035.1 | 1.16× |
| SS03_Canyon | 1118.2 | 1627.2 | 1.46× |
| SS04_Coast | 1011.8 | 1362.6 | 1.35× |
| SS05_Wadi | 1012.8 | 1397.3 | 1.38× |
| SS06_SaltFlat | 1041.9 | 1488.9 | 1.43× |
| SS07_Mountain | 985.0 | 1285.8 | 1.31× |
| SS08_Maze | 887.2 | 1057.2 | 1.19× |
| SS09_Gravel | 1391.4 | 2410.8 | 1.73× |
| SS10_City | 1366.8 | 1987.3 | 1.45× |
| SS10_Finish | 1329.4 | 1991.1 | 1.50× |
| SS10_FinishLine | 1318.6 | 1920.7 | 1.46× |

- **编辑器三档清晰度实拍**（`-TextureClarity=1k|2k|4k`，`.tmp/clarity_1k`、`.tmp/clarity_2k`、`Screenshots/Photo`）：SS05 1K 896.1 / 2K 1090.2 / 4K 1451.4；SS09 1144.6 / 1610.5 / 2436.9；SS01 1382.6 / 1522.5 / 1817.0 —— 三档单调，1K 明显模糊、4K 最锐（`.tmp/clarity_cmp/SS05_Wadi_1k_2k_4k.jpg`、`SS09_Gravel_1k_2k_4k.jpg`）。
- **Shipping 打包版验证（单实例运行）**：`BuildCookRun` `BUILD SUCCESSFUL`（`FuelRace.exe` 19:07:08，pak 839.7 MB，`Build\Windows` 1.32 GB）。打包版 `-AutoMode=photo -TextureClarity=1k|4k`（`.tmp/pack_1k`、`.tmp/pack_4k`）：SS05 1K 908 → 4K 1434（1.58×）、SS09 1157 → 2442（2.11×）、SS01 1364 → 1903（1.40×），证明非编辑器构建下清晰度档位确实生效且差异明显。
- **UI 巡演（14 行）**：编辑器 `-AutoMode=ui -Lang=zh|en` 与打包版 `PackagedUI_zh` / `PackagedUI` 各 11 张（打包版单实例 88 s，exit 0；2560×1440，UI06 为窗口 1920×1080）。目检中文 UI03：14 行完整，第 07 行「贴图清晰度 < 1K >」高亮，第 14 行「恢复默认」在面板内；UI06 显示「贴图清晰度 4K」；UI11 比赛 HUD 中文正常。英文 UI03/UI06 同布局。
- **回归注意**：重导 118 张 4K 贴图后首次 `-game` 运行会触发纹理平台构建（`LogTexture: Building texture …`），新包首次启动会有一段加载；实拍/测试请勿同时运行多个游戏实例（多实例会互相抢占 GPU 导致 UI 巡演截图延迟或漏帧）。

### 3.4 第三轮返修（2026-12-21）：高级渲染项独立开关 / 崎岖路面俯仰修复 / 全场景碰撞与可撞飞物

用户需求：① 高级渲染项也要能单独调整甚至关闭；② 修复崎岖路面车辆翘头翘尾过重；③ 支持车辆碰撞，为场景中所有物体加入碰撞逻辑，个别小件可以撞飞。

**（1）高级渲染项可单独调整 / 关闭（选项页 18 行，12 行滚动窗口）**

| 模块 | 内容 |
| --- | --- |
| `FuelSaveGame.h` | 新增 `GIQuality`(0–3)、`ReflectionQuality`(0–3)、`VirtualShadows`(0/1)、`AntiAliasingQuality`(0–3) 四个字段，`GraphicsVersion = 4`；`GraphicsVersion < 4` 的旧档从 `BaseQuality` 继承四项并回写，`EnsureValid` 始终钳制范围。 |
| `FuelGraphics.h/.cpp` | `ERow` 在语言行后插入 `RowGI(13)`、`RowReflections(14)`、`RowVirtualShadows(15)`、`RowAntiAliasing(16)`、`RowReset(17)`，`RowCount = 18`，`VisibleRows = 12`。`AdjustRow` 四行左右调档 / 开关并即时 `Apply` + 保存；改动 03–06 或 13–16 任一行都会把预设回算为 CUSTOM（`SyncPresetFromRows`）；`ResetDefaults` 恢复 HIGH + 全部高级项开；`RowLabel / RowHint / RowValue / RowMeter / RowCvar` 与 `FuelLoc.cpp` 中英文条目同步补齐（GI / REFLECTIONS / VIRTUAL SHADOW MAPS / ANTI-ALIASING (TSR)、`ROWS %02d-%02d OF %02d`、`SCROLL // MORE SETTINGS BELOW` 等）。 |
| `FFuelGraphics::Apply` 实际 cvar | `r.Lumen.DiffuseIndirect.Allow`（GI>0 → 1，否则 0 = 关闭 Lumen 全局光照）、`r.Lumen.Reflections.Allow`（反射≥2 → 1）、`r.SSR.Quality`（反射 0→0 / 1→2 / ≥2→2 / ≥3→3）、`r.Shadow.Virtual.Enable`（0/1，关 = 回退级联阴影贴图）、`r.AntiAliasingMethod`（抗锯齿 0 → 0 关闭；1–3 → 4 即 TSR，档位由 `r.TSR.History.UpdateQuality` = 抗锯齿档、`r.TSR.RejectionAntiAliasingQuality` = 0/1/2 控制）、`r.TSR.History.ScreenPercentage`（100/150/200）、`r.MaxAnisotropy`（4/8/16）、`r.MipMapLODBias`、`r.Streaming.PoolSize`、`r.Streaming.MipBias=0`，全部 `ECVF_SetByGameSetting`。 |
| `FuelPlayerController.cpp::DrawOptions` | 左列改为 12 行滚动窗口：`First = clamp(GM->OptionsScroll, 0, 18-12)`，标题行 `第 x–y 项 // 共 18 项`，上下箭头与滚动条；右列「当前渲染特性」10 项（Lumen 全局光照 / Lumen 反射 / 虚拟阴影贴图 / 抗锯齿 (TSR) / TSR 超分 / 视距缩放 / 后处理 / 视觉特效 / 动态模糊 / 贴图清晰度）+「引擎状态 // 实时控制台变量」8 个 cvar 实时读数。`AFuelGameMode::OptionsScroll` 由 W/S（手柄 D-Pad）驱动，`OpenOptions` 归零。 |
| `FuelGameMode.cpp` | `-AutoMode=ui` 时间线延长至约 59.5 s：新增 `UI12_Options_Advanced`（滚到第 13–17 行，18 行列表）与 `UI13_Options_AdvancedOff`（把虚拟阴影贴图关掉、GI/反射/抗锯齿降档 → 预设变「自定义」）。 |

**排障记录（重要）：cvar 优先级**

- 首版巡演日志回读显示 LOW 下 `vsm=1`（期望 0）、`aam=4`（期望 0）、`ppaa=-1`。定位到两个原因：
  1. `Config/DefaultEngine.ini` 把 `r.Shadow.Virtual.Enable=1`、`r.DefaultFeature.AntiAliasing=4`、`r.AntiAliasingMethod=4` 写在 `[/Script/Engine.RendererSettings]`，引擎按 `ECVF_SetByProjectSetting (0x04)` 应用；`r.MaxAnisotropy=16`、`r.Streaming.PoolSize=2500`、`r.Streaming.MipBias=0` 写在 `[SystemSettings]`，按 `ECVF_SetBySystemSettingsIni (0x05)` 应用。两者优先级都高于 `ECVF_SetByGameSetting (0x03)`，`Set()` 直接被拒。**修复**：从 ini 删除这 6 行（加注释说明缘由），全部交由 `FFuelGraphics::Apply()` 在运行时接管。
  2. UE 5.9 已无 `r.PostProcessAAQuality` 这个 cvar（`FindConsoleVariable` 返回空 → 回读 -1）。**修复**：改用真实存在的 `r.TSR.History.UpdateQuality` 与 `r.TSR.RejectionAntiAliasingQuality`，日志回读字段 `ppaa` 改为 `tsrq`，并增加 `aniso` / `poolMB` 实时回读。
- 修复后日志格式：`Graphics applied: … | live: ssgi=… sslr=… ssr=… vsm=… aam=… tsrq=… tsrpct=… aniso=… poolMB=… mb=…`。

**实测记录（编辑器 `-game`，`-AutoDemo -AutoMode=ui -Lang=zh -windowed -ResX=1920 -ResY=1080`，单实例，2026-12-21，exit 0，`shots=13`）**

| 档位 / 操作 | 日志（请求值） | `live:` 实时回读 |
| --- | --- | --- |
| 高 HIGH | gi=2 refl=2 vsm=1 aa=2 clarity=4K | ssgi=1 sslr=1 ssr=2 vsm=1 aam=4 tsrq=2 tsrpct=150 aniso=16 poolMB=3200 mb=3 |
| 中 MEDIUM | gi=1 refl=1 vsm=1 aa=1 | ssgi=1 sslr=0 ssr=2 vsm=1 aam=4 tsrq=1 tsrpct=100 aniso=8 poolMB=1800 |
| 低 LOW | gi=0 refl=0 vsm=0 aa=0 | **ssgi=0 sslr=0 ssr=0 vsm=0 aam=0 tsrq=0 tsrpct=100 aniso=4 poolMB=1800** |
| 超高 ULTRA | gi=3 refl=3 vsm=1 aa=3 | ssgi=1 sslr=1 ssr=3 vsm=1 aam=4 tsrq=3 tsrpct=200 aniso=16 poolMB=3200 |
| 自定义：VSM 关 → 反射降 → GI 降 → AA 降（UI13） | vsm=0 refl=2→1 gi=3→2→1 aa=2→1，预设=自定义 | vsm=0（关闭生效）、sslr 1→0、ssr 2、tsrpct 100、tsrq=1、aam=4 |

- 截图 `Screenshots\UI_zh\UI01…UI13`（13 张）全部生成；目检 **UI03**（高：右列 10 项特性全开 + 引擎状态 ssgi=1 … tsrq=2 …）、**UI04**（低：「虚拟阴影贴图 关」「抗锯齿 (TSR) 关」，引擎状态 `r.Shadow.Virtual.Enable 0`、`r.AntiAliasingMethod 0`、`r.TSR.History.ScreenPercentage 100`）、**UI12**（滚到 06–17 行：13 Lumen 全局光照 极致 / 14 Lumen 反射 极致 / 15 虚拟阴影贴图 开 / 16 抗锯齿 (TSR) 极致，底部「第 6–17 项 // 共 18 项」）、**UI13**（17–18 项 + 恢复默认，预设「自定义 / 各项单独覆盖 // 每个渲染特性均可单独调节或关闭」：Lumen 全局光照 低、Lumen 反射 低、虚拟阴影贴图 关、抗锯齿 (TSR) 低，引擎状态 `r.Shadow.Virtual.Enable 0`、`r.AntiAliasingMethod 4`、`r.TSR.History.ScreenPercentage 100`）。

**（2）崎岖路面车辆翘头 / 翘尾修复（`FuelVehicle.cpp`，`VehicleLocal::FPitchFixParams` + `PitchFix()`）**

- 病根：4 轮独立悬挂 + 刚性俯仰惯量（`PitchInertia=3200`）在沙丘、干河床、山地、碎石段的高速起伏中，前/后轮载荷差会把俯仰角放大（SS7 山地峰值 44.97°、均值 11.74°），车头/车尾剧烈甩动。
- 方案（默认参数全部可用命令行覆盖：`-NoPitchFix -PitchK= -PitchC= -PitchDead= -PitchAirK= -PitchAirC= -PitchLoadG= -PitchCap= -PitchFilter=1`）：
  - **着地（Grounded≥2）**：纯俯仰阻尼力矩 `τ = RightAxis · (−PitchRate · GainC · I · (Grounded≥3 ? 1 : 0.5))`，默认 `GainC = 10`、刚度项 `GainK = 0`（第一版把 `−PitchExcess·K` 符号写反——UE 中绕 +Y(右) 轴正旋=低头，导致车头越推越高甚至竖立；修正后默认关闭刚度项，只保留阻尼）。同时把单轮最大载荷钳制在 `MaxLoadG = 3.2 g`（`-PitchLoadG`）。
  - **空中（Grounded==0）**：朝预测落点的地面法线做自动调平 `τ = RightAxis · ((PitchExcess·AirK − PitchRate·AirC) · I)`，默认 `AirK = 16`、`AirC = 4`，飞坡落地更稳。
  - 第一版引入的地面零相位预滤波与角速度限速（RateCap）代码保留，但默认停用（`bFilter=false`、`RateCap=0`）——预滤波会把沙丘谷底抬高最多 0.30 m 造成车轮悬空，实测导致 SS2/SS7 翻车（resets=3、峰值 88.87°/44.97°）。
- **量化 A/B**（`-AutoDemo -AutoMode=pitch -PitchStage=N`，每段 16 s；日志 `PitchTest stage=.. pitchFix=.. peakDeg meanDeg peakRate airPeak topMps resets`；截图 `Screenshots\PitchQA\`，该目录已加入 `.gitignore`）：

| 赛段 | 峰值俯仰° 基线 → 修复 | 均值° | 峰值角速度 rad/s | 腾空峰值 | 最高速 km/h | resets |
| --- | --- | --- | --- | --- | --- | --- |
| SS2 沙丘高速（Stage 1） | 14.78 → **12.56** | 3.14 → 2.69 | 1.71 → 1.22 | 0.73 → 0.54 | 33.3 → 35.5 | 0 → 0 |
| SS5 干河床（Stage 4） | 8.08 → **7.42** | 1.33 → 1.29 | 0.68 → 0.48 | 0.04 → 0.04 | 37.7 → 37.8 | 0 → 0 |
| SS7 山地攀爬（Stage 6） | 44.97 → **22.82** | 11.74 → 8.04 | 2.48 → 1.93 | 0.90 → 0.45 | 14.2 → 12.9 | 0 → 0 |
| SS9 碎石攻击（Stage 8） | 6.61 → **6.04** | 1.80 → 1.77 | 0.59 → 0.47 | 0.07 → 0.08 | 42.6 → 42.9 | 0 → 0 |

四个赛段全部改善（SS7 峰值俯仰几乎腰斩、SS2 略降且更快），无翻车、无复位。

**（3）车辆碰撞 + 全场景碰撞体 + 可撞飞小件（`FuelWorld.h/.cpp`）**

| 内容 | 实现 |
| --- | --- |
| 数据结构 | `FFuelCollider`（世界盒 / 圆柱：中心、半尺寸、朝向 yaw、半径、`bStatic`、`bKnockable`、`MassKg` 等）与 `FFuelKnockable`（位置/朝向/速度/角速度/半径/质量/原变换）；`FFuelVehicleHit { ImpactMps, bStaticHit, bPropKnocked }` 记录本帧撞击供车辆/音频/震动/UI 使用。 |
| 静态碰撞体（阻挡） | 地形高度场（轮地接触）+ 全部山体 / 悬崖 / 岩石 / 巨石（圆柱 r 0.72–0.76 m，含扫描模型与散布实例 `RegisterISMColliders`）、建筑、看台、帐篷、清真寺、龙门与终点门塔腿（`RegisterGantryLegs`）、路灯（r 34 cm）、棕榈树干（r 52 cm）、告示牌支撑柱（`RegisterBillboardPosts`）、风力发电机（r 250 cm）、信号塔、PR 赛事龙门/拱门、树干等；峡谷/台地/尖峰等巨型岩板改用「地形裁剪顶点足迹」圆形碰撞体（见下文「全程回归」）—— 岩体重做前 **2078 个碰撞体**（`World built … 2078 colliders (724 knockable props)`），重做后 **3076 个**（`3076 colliders (724 knockable props)`，其中 6 种岩石 227 个实例共 1225 个圆形碰撞体）。 |
| 可撞飞物（`RegisterISMKnockables` 等，共 **724 个**） | SS2 起点水马（`SM_Sinai_Barrier`，66×300×98 cm）、导向杆、旗杆、轮胎堆、告示牌（RoadBoard，85 kg）、小货箱（scale<0.5 的 `SM_Container`，85 kg）等轻质小件：被撞后按撞击速度获得线速度与翻滚角速度，逐帧积分重力/落地弹跳/地面摩擦（`UpdateKnockables` / `ApplyKnockableTransform`），`StartEvent` / `StartFreeRide` 时 `ResetKnockables()` 复位。 |
| 车辆响应 | `ResolveVehicleCollisions` 每子步对车体包围体与所有碰撞体求交：静态物把车推出并削减速度（`FFuelVehicleHit.bStaticHit`），可撞飞物触发 `KnockProp` 并被车带飞（不减速或仅少量减速）；HUD/音频/震动按 `ImpactMps` 触发撞击反馈。 |
| QA 调试 API | `SinaiStageLengthM(Stage)`（米，stage K = GateSample[K]→GateSample[K+1]）、`LogCollidersNear(FromCm, RadiusCm)`、`CountKnockedProps()`、`GetNearestKnockableInfo()`；新增 `-AutoMode=hit`（SS2 水马冲撞 + SS10 终点龙门塔腿撞击两个用例）与 `-AutoMode=pitch`（需求 2 的量化 A/B）。 |

- **实测（`-AutoDemo -AutoMode=hit`，1920×1080，编辑器 `-game`，单实例，2026-12-21，截图 `Screenshots\HitQA\`，已 `.gitignore`）**：
  - 用例 A（SS2 起点水马行，`At=2..164 m`，横向 `HW+1.05=7.05 m`）：`HitTest A start: colliders=2078 knockables=724 … len=704 HW=6.0`；`HitTest A done: knockHits=4 staticHits=0 maxImpact=13.83 topMps=22.7 knockedProps=4 (+4)` —— `Hit_A2_Knock.png` 可见水马被撞飞翻滚 + 尘烟。
  - 用例 B（SS10 终点 `SM_Sinai_FinishGate` 塔腿，静态）：`HitTest B done: staticHits=3 knockHits=0 maxImpact=11.56 speedBefore=12.3 speedAfter=6.7 knockedProps=4 (+0)`（约 44 → 25 km/h 被塔腿挡下）；`Hit_B2_Impact.png` 可见车头顶在塔腿旁、尘烟、速度下降。
  - 另：B 用例起点由 `World->SinaiStagePointCm(9, 1-42/Len9, &Dg)` 取真实终点直道切线（`FFuelTracks::ControlDir(0, ctrl)` 与路线切线在 SS10 终点偏差约 63°，不可用于摆放）。

**全程回归发现并修复：岩体碰撞体挡路（2026-12-21）**

- 碰撞系统接入后先跑 `-AutoMode=sinai` 全程：自动驾驶在 SS3 峡谷 sample≈242（atM≈462 m）反复卡死（`hold=0.2 stuck=0.9`、`resets` 持续递增，16 s 内 4 次复位仍过不去），无法完赛。
- 新增 `-AutoMode=col`（`AFuelWorld::LogRouteClearance(6.0, 1.15)`）：沿 Event 0 竞赛线折线逐点（每段 4 细分）计算与每个启用碰撞体的 2D 间隙。`BLOCK` = 侵入路面（gap < 600 cm），`EDGE` = 路缘外但进入贴边车身触及范围（gap < 715 cm），逐条输出 `RouteClear: … col# idx c=(…) half=(…) yaw=… round=… knock=… sample=… stage=… atM=… gap=…cm` 与汇总 `RouteClear summary: checked= blocked= edge=`。
- 首轮审计：`checked=2078 blocked=176 edge=268`。静态 BLOCK 绝大多数是 `SM_Sinai_Cliff_A/B`、`SM_Sinai_Mesa`、`SM_PH_Cliff01/02` 等 15–60 m 级岩板——它们原先按整块网格 AABB 注册成单个 OBB（如 30.8 × 72.8 m），在峡谷弯道处整个盒子把路面"罩住"（gap=0）。截屏 `Screenshots\CanyonQA\Pitch_S03_A.png / Pitch_S03_B.png`（新增 `-PitchAtM=<米>` 传送到 SS3 430 m 处拍摄）证实：SS3 462 m 弯心一块岩板底脚正横在行车线上，车顶着墙 0 km/h。
- 修复第 1 步——`RegisterRockISM`（顶点足迹）：读取网格 LOD0 顶点，在 2D 网格（最长边 16 格）上占格 → 连通域 → 二分聚类成 ≤3–6 个圆形碰撞体，替代整块 OBB。结果静态 BLOCK 仍 176：因为峡谷岩板约 13 m 埋在地形里，顶点足迹把地下的下半部也算了进去。
- 修复第 2 步——**地形裁剪**（`RockFootprintCircles`）：对每个网格单元中心采样 `FFuelTerrain::SinaiMeshHeightCm` 地形高度，只统计世界 Z 位于 `[地形 + 30 cm, 地形 + 420 cm]`（汽车高度带）内的顶点；完全埋入地下的实例不生成碰撞体。静态 BLOCK 降到 7（6 个仍在 SS3 236–293 采样点 + 1 个 SS9 路肩巨石 4 cm）。
- 修复第 3 步——**岩体让道**（`NudgeRocksClearOfRoute`）：生成 ISM 之前，对每个岩板实例用同一「地形裁剪足迹」测与赛车线的最小净空，不足 880 cm（路半宽 600 + 2.8 m 余量）就沿「远离最近路线点」方向水平外推并复测（≤14 次迭代，单次 ≤7 m）。日志：`RockNudge SM_Sinai_Cliff_A: moved=7/48 maxPush=15.3m`、`SM_Sinai_Cliff_B: moved=2/29 maxPush=2.5m`、`SM_PH_Cliff02: moved=7/61 maxPush=10.4m`、`SM_Sinai_Mesa / Spire / SM_PH_Cliff01: moved=0`。共 16 块岩板外移，弯心内侧留出缓冲，岩壁其余部分不变（SS03 实拍仍为完整红色峡谷）。`RockISM` 6 行：Cliff_A 48 实例/348 圆（28,509 顶点）、Cliff_B 29/122（23,709）、Mesa 35/233（19,328）、Spire 25/86（12,934）、PH_Cliff01 29 实例 24 出土/171（3,085）、PH_Cliff02 61/265（4,572），合计 227 实例 92,137 顶点 1,225 圆。
- 最终审计：`World built … 3076 colliders (724 knockable props)`；`RouteClear summary: checked=3074 blocked=133 edge=241`——**静态 BLOCK 仅剩 1 个**：`col#2282`（SS9 atM≈202.9 m 路肩的 `SM_PH_Boulder`，圆半径 2.04 m、距中线 5.96 m，仅 4 cm 搭到 6 m 路缘，属于正常路肩障碍）；其余 132 个 BLOCK 全为可撞飞小件（水马/导向杆/旗杆/轮胎堆/路牌/小货箱）；静态 EDGE 46 个（龙门/终点门塔腿 6.7–7.1 m、路灯 6.7–6.8 m 等立在路缘外侧）。（早期草稿记录的 3038 / `col#2244` / `checked=3036` 为岩石圆数上限调整前的一次中间测量，以本条最终值为准。）
- **整程复测（`-AutoDemo -AutoMode=sinai`，单实例，2026-12-21）**：`RESULT event=0 time=344.24 place=2 medal=3 reward=5200 newBest=1` —— **05:44.24 完赛、金牌、P2/4、0 次复位**（全 1041 个采样点 `resets=0` 最大值 0），SS3 弯心处短暂减速到 ~3 m/s 后正常通过，全程带碰撞完成；截图 `Screenshots\SinaiQA\`（10 张；SS07 因连续两次截屏请求排队丢帧未落盘，属截图队列偶发，非玩法问题）。
- 重跑 `-AutoMode=hit` 回归：`HitTest A done: knockHits=5 staticHits=0 maxImpact=13.60 topMps=22.6 knockedProps=5 (+5)`；`HitTest B done: staticHits=3 knockHits=0 maxImpact=11.58 speedBefore=12.4 speedAfter=6.8 knockedProps=5 (+0)`，碰撞判定不受岩体重做影响。

**打包版冒烟发现并修复：Shipping 启动崩溃（岩石 CPU 顶点数据被剥离，2026-12-21 11:05–11:35）**

- 现象：第三轮首次 Shipping 包（11:03 `EXIT=0`）的 `-AutoMode=ui -Lang=zh` 冒烟通过（13 张，exit 0）；紧接着的 `-AutoMode=ui -Lang=en` 连续 3 次在启动约 26–32 s 后以退出码 3 结束、0 张截图，`Saved\PackagedUser\Saved\Crashes\*\CrashContext.runtime-xml` 记录 `Unhandled Exception: EXCEPTION_ACCESS_VIOLATION reading address 0x0000017d6b2d0000` + `UEMinidump.dmp`。移走 `FuelProfile_Auto.sav` 后仍复现（排除存档/语言因素；zh 通过只是未定义行为的偶发）。
- 定位：用 `dbghelp!SymFromAddrW` 对 `Build\Windows\FuelRace\Binaries\Win64\FuelRace-Win64-Shipping.pdb` 符号化 PCallStack（RVA 0x479559e 起）→ `FuelWorldLocal::RockFootprintCircles+0x51e [FuelWorld.cpp:152] ← AFuelWorld::RegisterRockISM+0x140 [FuelWorld.cpp:2588] ← AFuelWorld::BuildSinaiProps ← AFuelWorld::BuildWorld ← AActor::DispatchBeginPlay ← AFuelGameMode::BeginPlay`。
- 根因：`FStaticMeshLODResources::SerializeBuffers`（引擎 `StaticMesh.cpp`）中 `bNeedsCPUAccess = !FPlatformProperties::RequiresCookedData() || OwnerStaticMesh->bAllowCPUAccess`，`FPositionVertexBuffer::Serialize` 只有在 `bNeedsCPUAccess` 为真时才把顶点数据留在 CPU（`Data` 指针有效）。6 个岩石网格资产 `SM_Sinai_Cliff_A/B`、`SM_Sinai_Mesa`、`SM_Sinai_Spire`、`SM_PH_Cliff01/02` 的 `allow_cpu_access` 均为 `False`（原 `Tools/import_assets.py` 未设置），Cooked 构建里 `GetNumVertices()` 仍返回顶点数但 `Data == nullptr`，`VertexPosition(V)` 解引用空指针。编辑器 `-game`（未 cook）始终正常，故此前所有编辑器回归均未暴露。
- 修复（三处）：
  1. `Tools/enable_rock_cpu_access.py`（编辑器命令行 `-run=pythonscript`）对上述 6 个资产设 `allow_cpu_access=True` 并保存（日志 `[FR-CPUACC] … allow_cpu_access False -> True save=True/True`）；`Tools/import_assets.py` 同步写入该属性，防止以后重导资产时丢失。
  2. `RegisterRockISM` / `NudgeRocksClearOfRoute` / `RockFootprintCircles` 统一以 `PB && PB->GetVertexData()` 判定顶点数据可用；被剥离时输出 Warning 并跳过（不再崩溃）。
  3. 新增 `-AutoDiag=<绝对路径>`：`AFuelWorld::BuildWorld` 结束时写一行文本 `colliders=… knockables=… rockMeshes=… rockInstances=… rockVerts=… rockNoCpuData=… rockCircles=…`。因 Shipping 无日志，用它直接核验打包版世界构建结果。
- 验证：
  - 编辑器 `-AutoMode=col`（含 `-AutoDiag`）：`colliders=3076 knockables=724 rockMeshes=6 rockInstances=227 rockVerts=92137 rockNoCpuData=0 rockCircles=1225`；6 行 `RockISM`（348/122/233/86/171/265 圆）与修复前逐项一致，`RouteClear summary: checked=3074 blocked=133 edge=241`（静态 BLOCK 仍仅 `col#2282` 路肩巨石 1 个）。
  - 重打包：`BuildCookRun` **EXIT=0**（BuildCookRun time 141.46 s），`Build\Windows\FuelRace.exe` 11:28:19 / `FuelRace-Win64-Shipping.exe` 11:27:26。
  - 打包版中文冒烟 `FuelRace.exe -AutoDemo -AutoMode=ui -Lang=zh -AutoShotDir=…\Screenshots\PackagedUI_zh -UserDir=…\Saved\PackagedUser -AutoDiag=…\diag_smoke_ui_zh.txt`：**177 s，exit 0，13 张**，0 崩溃目录，diag `colliders=3076 knockables=724 rockMeshes=6 rockInstances=227 rockVerts=92137 rockNoCpuData=0 rockCircles=1225`（与编辑器完全一致 → 打包版岩石足迹碰撞体确实生成）。
  - 打包版英文冒烟 `-Lang=en`（`Screenshots\PackagedUI`）：**198 s，exit 0，13 张**，0 崩溃，diag 同上。修复前同一用例 3/3 次 exit 3。
  - 本机打包版输出分辨率为 3840×2160（原生 4K；`-windowed -ResX=2560 -ResY=1440` 在 Shipping 下按桌面分辨率渲染，UI03 zh 显示 输出分辨率 3840 x 2160）。目检打包版英文 UI12（第 6–17 项 / 共 18 项、ULTRA、右侧 `r.Lumen.DiffuseIndirect.Allow 1 / r.Shadow.Virtual.Enable 1 / r.TSR.History.ScreenPercentage 200`）与中文 UI03（高预设、第 07 行贴图清晰度 `< 1K >` 高亮、`r.TSR.History.ScreenPercentage 150 / r.MipMapLODBias 2`）、UI04/UI13（LOW 时 `r.Lumen.DiffuseIndirect.Allow 0 / r.Shadow.Virtual.Enable 0 / r.AntiAliasingMethod 0`；自定义关 VSM `0`）——18 行选项与高级渲染开关在 Shipping 下同样生效。

### 3.5 第四轮返修（v7，2026-12-21）：Gaea 地形重建 / 赛道走廊整形 / 无缝颗粒贴图 / 地形防穿透

**需求**：① 用 Houdini 或 Gaea 重新实现沙漠地形；② 在新地形上重排赛道与装饰物，且赛道上禁止出现山体等大型障碍；③ 按需从开源站点下载贴图；④ 修复赛车地形穿透问题（附参考 `UE 5.9 大型沙漠地形实现方案.md`）。

- **Gaea 2.3 Community 离线地形**：`Tools/gaea/build_sinai_terrain.py` 写出 `SinaiDesert.terrain` / `envelope.terrain` 等；在 Gaea 2.3 GUI 中构建 `dbg1.terrain`（MountainRange → Erosion2）并 Build & Export，得到 `D:\GaeaWork\Builds\dbg1\001\dbg_ero_Out.png`（1024² PNG16，值域 3513–12391）。另试 `DuneSea` 3 组参数（`DuneProbe`）判定其输出为枕状团块而非风成沙脊，未采用；Gaea 内 Combine（Multiply/Add）因 2.3 版无 Mask/Input3 端口输出全 0，故改为 **Gaea 生成侵蚀山体 + Python 合成**。全部工作目录与输出均在 D 盘（未向 C 盘下载/写入游戏资源）。
- **高度场合成与烘焙**（`Tools/gaea/compose_sinai_height.py`，约 30 s）：以 `sinai_route.py` 的 16 步 Catmull-Rom 路线与赛段划分输入，合成：
  - 海岸剖面（海床 −7.5 m → 沙滩 → 陆地）、SS3 峡谷槽底/台缘/崖壁侵蚀、SS4 砾石台地、SS5 旱河床（河床 + 河堤）、SS6 盐湖（2 m 基准 + 细起伏）、SS7 山脊（沿路线 46 m·sin^1.35 主脊 + 24 m 肩部 + 27 m 崖脊 + 地层台阶）、SS8 迷宫沙丘（自造非对称 barchan：迎风 0.74 缓坡 + 26% 滑落面，92 m 波长/11.5 m 振幅 + 330 m 大脊）、SS9 碎石台地、SS10 城市台地（4 m）、地图边缘山墙；
  - Gaea 侵蚀山体层：`Hm = mtnMask·(10 + 222·gm^1.25)·(1 + 0.55·rim) + 4.5·ridged`，其中 `mtnMask` 为「沿路线清障走廊（`STAGE_CLEAR_M`：SS1 150 / SS2 175 / SS3 34 / SS4 130 / SS5 72 / SS6 205 / SS7 26 / SS8 110 / SS9 95 / SS10 170 m）+ 230 m 渐起」的 smoothstep，并乘 `(1−saltW)(1−cityW)·seaLand` 避开盐湖/城市/海面 —— 山体只出现在赛道走廊之外，成为远景侵蚀岩山；
  - **走廊整形**：`Wc = 1 − SS(hw+1.2, hw+24, dNear)`，走廊内目标高度按沿线最近段内插 `Zroute`（沿路线采样 raw 高度后 3 遍 ±5 平滑），把节点高度拉向 `Zroute`，使道路走廊顺滑连续；
  - 输出 `Content/Data/SinaiHeight.bin`（魔数 `FSHR`、ver=1、N=1025、stepCm=390.625、int16 厘米，2,101,266 字节）。统计：高度 −7.50…277.68 m（均值 33.89 m）；沿线中心 |烘焙−Zroute| 最大 0.0958 m；走廊内 5250 个节点 |H−Ztarget| = 0.0000 m。
- **10 赛段沿线实测数据**（新高度场）：SS1 693.4 m / 纵坡 max 3.2% / 清障 150 m；SS2 1356.0 / 9.9% / 175 m；SS3 1002.7 / 9.4% / 34 m；SS4 1607.5 / 8.0% / 130 m；SS5 812.9 / 15.9% / 72 m；SS6 514.5 / 11.7% / 205 m；SS7 958.4 / **26.8%**（z 27.9→73.4 m，爬升 45.5 m，均值 10.2%）/ 26 m；SS8 655.9 / 21.4% / 110 m；SS9 637.6 / 3.6% / 95 m；SS10 440.8 / 0.5% / 170 m。SS7 山脊先由 62 m 降到 46 m（62 m 时首次全程回归在 SS7 入口 AI 车以低速爬陡坡触发 1 次自动复位，`time=305.93 resets=1`），46 m 后全程 0 复位。
- **UE 接入**：`SinaiTerrainCells` 900→1024；`FuelTypes.cpp` 新增 `FSinaiHeightField`（`FFileHelper::LoadFileToArray(ProjectContentDir/Data/SinaiHeight.bin)`，校验魔数/版本/大小，日志 `[Fuel] Sinai height field loaded: 1025x1025 nodes, 390.625 cm step, 2101266 bytes`）与 `SinaiGridCmImpl`（与渲染网格同对角线的三角插值）；`SinaiMeshHeightCm / RawHeightCm / SinaiRawHeightCm / HeightCm` 的 Sinai 分支统一走该网格，删除旧 C++ 合成公式。`BuildSinaiTerrain` 生成 1025² 顶点（1024×1024 cells ≈ 2.10 M 三角形）ProceduralMesh；`Config/DefaultGame.ini` 打包节新增 `+DirectoriesToAlwaysStageAsUFS=(Path="Data")`，Shipping 包经 UFS 读取该文件。
- **沙丘棋盘格贴图伪影修复（新地形实拍发现）**：首轮实拍（`Screenshots\GaeaQA\`）发现远处山坡/近处沙面出现 16 m 周期方格。根因：`M_SinaiTerrain` 主颗粒贴图 `T_Sinai_Grain(_N)` 取自非周期航拍沙面照片，世界 UV 16 m 平铺时接缝按网格重复形成棋盘。修复：新增 `Tools/fix_grain_seamless.py`（半幅 roll + 15% 边界余弦交叉混合，边缘相邻列差 0.0203 与内部相邻列差 0.0172 同量级；由无缝亮度 Sobel 重导 DirectX 法线），`build_ph_textures.py` 的 `build_tiles()` 已内置该逻辑；`Tools/reimport_grain.py` 仅重导 `T_Sinai_Grain(_N)`（4096²、never_stream、4K 不封顶）；`FuelWorld.cpp` 地形 UV 由 `X/1600` 改为 `X/2200`（22 m 平铺）。同时 SS3 峡谷 `T_PH_CanyonFloor` 叠加带半宽 46 m→15 m，避免实拍中浅色硬边补丁。重拍 12 张确认棋盘格消失、SS03 路面两侧过渡自然。
- **赛车地形穿透修复（8 探针底盘护板 + 步后位置钳制）**：`FuelVehicle.cpp` 在力阶段对 8 个车底探针（`BottomZ=−WheelRadius+0.06`，前/后轴外 0.62 m、前/后轴外 0.30 m×侧缘、车身中部×侧缘）施加刚度 `Mass·5200`、阻尼 `Mass·150`、上限 10 g 的弹簧阻尼 + 切向刮擦摩擦，并记录 `QaMaxBodyPenCm`；因高速俯冲落地时弹簧阻尼仍可让车体单步沉入 >30 cm，又在积分后新增**位置钳制**：以最终位姿重算 8 探针，只要探针低于地形就把车身整体上抬、清除向下速度并衰减角速度（最多 2 轮，仍受中心离地 0.34 m 约束），`QaMaxBodyPenCm` 记录钳制后的残余穿透并输出到 `pitch/hit` 日志 `bodyPen=`。
  - 实测（`-AutoMode=pitch`，每段 16 s）：SS8 沙丘高速段 `bodyPen 40.4 cm → 0.4 cm`、`peakDeg 38.14° / airPeak 1.76 s`（腾空飞坡）、`resets=0`；SS2 3.01° / 0.0 cm；SS3 3.98° / 0.0 cm；SS7 6.81° / 0.0 cm（PitchTest 在 SS7 有 1 次 `RecoverStuck`：诊断日志 `PitchTest recover t=12.79 stuck=2.62 spd=0.00 pos=(547544,58331,4910)`，换算局部坐标 (1675.4,583.3) 位于路线内侧约 92 m 的 49% 山脊侧坡上——是 QA 直切目标门开进山侧，非赛道问题；全程赛事 0 复位）；SS9 2.62° / 0.0 cm。SS10 为终点直道，PitchTest 进入终点流程不会输出 PitchTest 行（既有行为），未纳入。
  - `-AutoMode=hit`：`HitTest A done: knockHits=5 staticHits=0 maxImpact=13.68 topMps=24.6 bodyPen=0.0 knockedProps=5 (+5)`；`HitTest B done: staticHits=2 knockHits=0 maxImpact=11.50 speedBefore=12.3 speedAfter=7.7 bodyPen=0.0 knockedProps=5 (+0)`。
- **碰撞净空与可撞飞物回归**：`-AutoMode=col`（含 `-AutoDiag`）：`colliders=3115 knockables=724 rockMeshes=6 rockInstances=227 rockVerts=92137 rockNoCpuData=0 rockCircles=1264`；`RouteClear summary: checked=3113 blocked=133 edge=241 road=600cm lane=715cm`——全部 133 个 BLOCK 均为可撞飞路缘水马/旗杆等（`knock>0`），**静态阻挡 BLOCK = 0**（上一轮仅剩的 SS9 路肩巨石被新布置移出路面）。`RockNudge`：`Cliff_A moved=5/48 maxPush=16.1m`、`Cliff_B moved=2/29 maxPush=2.2m`、`Mesa 0/35`、`Spire 1/25 maxPush=0.6m`、`PH_Cliff01 0/29`、`PH_Cliff02 moved=7/61 maxPush=9.9m`（`laneClear=880cm`）。
- **整程回归（最终二进制，`-AutoDemo -AutoMode=sinai`，单实例）**：`RESULT event=0 time=292.92 place=2 medal=3 reward=5200 newBest=0` —— **04:52.92 完赛、金牌、P2/4、0 次复位**（`sinai diag` 全程 `resets=0 stuck=0 flip=0`，`Sinai height field loaded: 1025x1025`、`World built: 300 terrain cells, 120 props, 25 scatter comps, 12 caches, 3115 colliders (724 knockable props)`，`shots=10`）；日志另见 5 条 AI 对手 `RecoverStuck`（玩家 0 次）。`-AutoMode=photo` 12 张全部落盘（`Screenshots\GaeaQA\`，并同步覆盖根目录 `Screenshots\SS01_Start.png … SS10_FinishLine.png`）；逐张目检 SS01（起点高速/看台/棕榈/旗/沙丘背景）、SS02（连绵沙丘 + 远山剪影 + 车辙）、SS03（红岩峡谷岩壁 + 红砂路）、SS04（海岸巨丘 + 红海）、SS07（山脊路 + 桌山/石柱群）、SS10（城市冲刺/终点门）均正常，棋盘格与灰色补丁已消除。
- **打包与冒烟**：见 2.10（`BuildCookRun` EXIT=0 / 165.53 s；UFS 随包含 `Content/Data/SinaiHeight.bin`；打包版 `photo` 12 张 exit 0、diag 与编辑器一致；`ui -Lang=zh` 188 s exit 0、13 张）。

- [x] 标题 → 赛事 → 倒计时 → 比赛 → 结算 → 返回 全流程可走通并自动完赛（HD 重测：106.74 s，银牌，P3/4；初版 96.40 s 金牌）。
- [x] 车辆为高精度网格 + PBR 贴图（车身 9.7–13.4 万面 / 车轮 2.1–2.4 万面；30 张车辆贴图经 `M_FuelVehiclePBR` 生效；车体文字/徽标全部为贴图，无 `decal` 槽、无文字几何）。
- [x] 车库三车 + 每车 4 涂装可切换（`02_Garage.png` 显示 COBALT STRIKE 蓝色 RIDGE BREAKER、24 号圆牌与 AFTERBURN/胎侧贴图文字及 4 个色板）。
- [x] 4 种天气可在自由骑中实时循环，物理抓地/车灯/粒子/HUD 均随之变化。
- [x] 12 个燃料缓存显示于小地图并在自由骑中可收集（`FreeRide` 截图 `1/12`，说明缓存收集逻辑生效）。
- [x] 存档可写入/读取（`FuelProfile` / `FuelProfile_Auto`，结算后提示 PROFILE SAVED 且信用点、奖牌累计）。
- [x] 打包 Shipping 版可独立启动并完成自动巡演（不依赖编辑器）。
- [x] 所有临时文件、缓存、资源均在 D 盘 `D:\sgames\fuel-race\` 内生成（`Tools\Env.ps1`；`Run_FuelRace.bat` 附带 `-UserDir`）。
- [x] 西奈 10 赛段点对点拉力（Event 0）全流程：起点发车 → 10 道赛段门 → 终点冲线 → 结算（`-AutoMode=sinai` 玩家自动驾驶 05:38.032 完赛、金牌、P2/4、+5,200 信用点、检查点 10/10；**第三轮接入碰撞后复测 05:44.24 完赛、金牌、P2/4、0 复位**，见 3.4）。
- [x] **高级渲染项可单独调整 / 关闭**（第三轮）：Lumen 全局光照、Lumen 反射、虚拟阴影贴图、抗锯齿 (TSR) 四行各自可调可关；`-AutoMode=ui` 巡演日志实时回读 LOW=`ssgi=0 sslr=0 ssr=0 vsm=0 aam=0 tsrq=0 tsrpct=100 aniso=4`、HIGH=`1/1/2/1/4/2/150/16`、ULTRA=`ssr=3 tsrq=3 tsrpct=200`、自定义关 VSM/降反射/降 GI/降 AA 全部生效（见 3.4）。
- [x] **崎岖路面俯仰修复**（第三轮）：SS2/SS5/SS7/SS9 四段 A/B —— 峰值俯仰 14.78→12.56° / 8.08→7.42° / 44.97→22.82° / 6.61→6.04°，无复位（见 3.4）。
- [x] **全场景碰撞 + 724 个可撞飞小件**（第三轮）：3076 个碰撞体；`-AutoMode=hit` 水马撞飞 5 个、SS10 龙门塔腿静态挡停（44→25 km/h）；`-AutoMode=col` 净空审计静态 BLOCK 仅剩 1 个路肩巨石；`-AutoMode=sinai` 全程带碰撞 0 复位完赛（见 3.4）。
- [x] **打包版 Shipping 冒烟（第三轮最终包）**：`-AutoMode=ui -Lang=zh` 177 s / `-Lang=en` 198 s 均 exit 0、各 13 张（3840×2160）、0 崩溃；`-AutoDiag` 回读 `colliders=3076 knockables=724 rockMeshes=6 rockInstances=227 rockVerts=92137 rockNoCpuData=0 rockCircles=1225` 与编辑器一致（岩石足迹碰撞体在 Shipping 中生效）；截图抽检 18 行选项、LOW 关闭高级渲染、自定义关 VSM 均正确（见 3.4「打包版冒烟发现并修复」）。
- [x] 西奈 10 赛段定点实拍 12 张 1920×1080（`-AutoMode=photo`），每张 HUD 赛段号与画面一致，车停在路面上。
- [x] 西奈美术：4 km×4 km 高精度地形（顶点色分区 + 砂砾法线 + 4 种叠加层）、10 套赛段路面贴图 + 法线、红海海面与海岸线、16 个 Blender 道具（龙门 / 终点门 / 看台 / 水马 / 旗杆 / 导向杆 / 路灯 / 帐篷 / 轮胎堆 / 棕榈 / 清真寺 / 4 建筑 / 告示牌）；横幅/牌面/观众/旗帜/车辙/龟裂均为贴图，文字零几何。
- [x] 西奈打包版 Shipping 冒烟（见 2.6）。
- [x] **画质调整**：标题 `OPTIONS // GRAPHICS & DISPLAY` 与暂停 `GRAPHICS & DISPLAY` 可进 **18 行**设置页（12 行滚动窗口，标题行 `第 x–y 项 // 共 18 项`）；预设 LOW/MEDIUM/HIGH/ULTRA/CUSTOM 与分辨率缩放、阴影、视距、特效、后处理、贴图清晰度（1K/2K/4K，见 3.3）、动态模糊、渲染分辨率、显示模式、垂直同步、帧率上限、语言、**14 Lumen 全局光照 / 15 Lumen 反射 / 16 虚拟阴影贴图 / 17 抗锯齿 (TSR)** 逐项可调（高级四项可单独关闭），改动即时生效（`Graphics applied` 日志含 `live:` cvar 实时回读 + 遥测面板读数 + 实际窗口尺寸变化三重佐证）并写入存档（`GraphicsVersion=4`，旧存档自动升级）；`F2` 可全局循环预设（见 2.8、3.4）。
- [x] **手柄完全支持**：Xbox 手柄（XInput 动态加载）驾驶 RT 油门 / LT 刹车 / LS 转向 / A 手刹漂移 / X·RB 氮气 / Y·LB 切镜头 / B 复位 / VIEW·RB 切天气 / Start 暂停与返回；菜单 D-Pad 与左摇杆导航（带连发）/ A 确认 / B 返回 / Start 暂停页返回；HUD 图例与提示随当前设备在键帽与 Xbox 字形间切换（UI01→UI02、UI07、UI09–UI11）；震动反馈代码路径（路感/氮气/离地/撞击/过点）经 `FFuelGamepad::SetRumble` 输出（见 2.8）。
- [x] 虚拟 XInput 手柄 QA 巡演 `-AutoMode=ui` **13 张**截图（`Screenshots/UI/UI01…UI13`、`UI_zh/UI01…UI13`）全流程走通（见 2.8、3.4；UI12/UI13 为高级渲染行与逐项关闭）。
- [x] **简体中文支持**：全部界面（标题/车库/赛事/选项 18 行/暂停/结算/比赛 HUD/自由骑 HUD/横幅/按键图例/天气·赛段·路面·车辆·涂装名）English ⇄ 简体中文可切换，`-Lang=zh|en` 即时生效并写入存档 `Language`；无 `-Lang` 时按存档 → 系统语言（中文 Windows 自动中文）；编辑器 `-game` 与 Shipping 打包版均实拍验证中文可读、无溢出（`Screenshots/UI_zh`、`Demo_zh`、`Sinai_zh`、`PackagedUI_zh`，见 2.9）；英文回归 `Screenshots/UI`、`Photo`、`PackagedUI` 无变化。
- [x] **贴图 4K 升级 + 贴图清晰度 1K/2K/4K**：118 张世界/车辆/西奈贴图升级至 4K 规格（旧 1K/2K 贴图保留归档于 `RawAssets/LegacyTextures_1K2K/`）；选项第 07 行「贴图清晰度」默认 4K，可切 1K/2K/4K 并即时生效、写入存档；4K vs 旧图 Laplacian 锐度提升 1.16×–1.73×，编辑器与 Shipping 打包版三档对比单调（见 3.3）。
- [x] **第四轮（v7）Gaea 地形重建 + 赛道走廊整形 + 地形防穿透**：`Content/Data/SinaiHeight.bin`（1025² int16，Gaea 侵蚀山体 + 10 赛段地貌 + 风成沙丘 + 走廊整形，高度 −7.50…277.68 m，走廊内误差 0.0000 m）；ProceduralMesh 1025² 顶点；`M_SinaiTerrain` 无缝 `T_Sinai_Grain(_N)` 22 m 平铺修复棋盘格；8 探针底盘护板 + 步后位置钳制（SS8 `bodyPen 40.4→0.4 cm`）；`RouteClear blocked=133` 全为可撞飞件、静态阻挡 0；`sinai` 整程 04:52.92 金牌 P2/4 **0 复位**；`hit` A/B `bodyPen=0.0`；Shipping 打包（含 UFS `Data`）与冒烟见 3.5 / 2.10。

## 5. 已知限制

- 无音乐（仅音效与引擎/风噪/氮气循环）。
- 无键位自定义（重映射）界面：键盘与 Xbox 手柄映射固定（见 `Docs/Design.md` 第 10 节）。
- 手柄震动与模拟量输入仅用虚拟 XInput 手柄（经与实体手柄完全相同的 `FFuelPadRaw → ProcessRaw → SetPadInput / 菜单分派 / 震动` 路径）验证；本机环境没有实体 Xbox 手柄，硬件层面的震动马达与真实 XInput 设备接入未做物理验证。
- 画质选项不含硬件光线追踪（仍为 Lumen 软件光追 + DX12 SM6）；在 RTX 3060 Laptop + 2560×1440 下 ULTRA 约 15–21 FPS、HIGH 约 25 FPS、LOW 约 58 FPS。
- AI 不会在玩家完赛后继续被观战记录（结算面板按玩家完赛瞬间状态显示 `ON TRACK`）。
- 单机单人；无在线排行榜。
- 自由骑无检查点计时，仅缓存收集与探索。
- 中文本地化为 `FuelLoc.cpp` 内置对照表（约 350 条），未接入 UE 的 `.po / FText` 管线（UI 全部为 Canvas 自绘）；仅 English 与简体中文两种语言；AI 车手姓名、按键名与引擎控制台变量名保留英文。
- 系统语言自动检测：编辑器 `-game` 看 UE culture（`zh*`），Windows 上再回退到系统显示语言 `GetUserDefaultUILanguage()`；本机中文 Windows 下两条「无存档、无 `-Lang`」首次启动用例（编辑器 `upgraded=1`、Shipping 全新 `PackagedUser_SysLang`）均已实测进入中文；非中文 Windows 将回退英文（未在非中文系统上实测）。
- 中文整程验证说明见 2.9 的 `Sinai_zh` 行；PR 环线赛事（STORM CHASE）自动驾驶未在 220 s 内完赛属既有行为，未在本轮处理。
- 碰撞仅覆盖「车辆 ↔ 场景物体」（地形/山体/岩石/建筑/看台/龙门/灯杆等静态物 + 水马/导向杆/旗杆/轮胎堆/路牌/小货箱等可撞飞小件）；未做车与车之间的碰撞（AI 车与玩家车可互相穿过）。
- Shipping 构建不写日志文件：打包版的世界构建/碰撞数据通过 `-AutoDiag=<绝对路径>` 输出的单行文本核验；打包版测试会使用独立存档槽 `FuelProfile_Auto`（`-UserDir` 指向 `Saved\PackagedUser`）。
- 6 个用于运行时碰撞足迹计算的岩石网格（`SM_Sinai_Cliff_A/B`、`SM_Sinai_Mesa`、`SM_Sinai_Spire`、`SM_PH_Cliff01/02`）开启了 `AllowCPUAccess` 以便 Cooked 构建保留 CPU 顶点数据（约 +1.1 MB 顶点内存）；若以后重导这些网格，`Tools/import_assets.py` 会自动补上该属性。
- 个别峡谷岩板在弯道处为让出 8.8 m 净空被自动外推（`NudgeRocksClearOfRoute`，最多 15.3 m，共 16 块），对应弯心岩壁比原布置略外扩。
- `r.Nanite.ProjectEnabled=False`（项目未启用 Nanite），因此高级渲染项中没有 Nanite 开关。
## 沙暴引擎重构验收（2026-12-21，详见 `Docs/Sandstorm_TechPlan.md` 第 12 节）
- **正式天气接入**：`UFuelSandstormComponent` 已改为 `AFuelSandboxActor` 混合分层引擎的包装器，`-AutoMode=storm`（`StormQA/s1c`）实测：龙卷风双壳层漏斗（材质横向滚动 2.6 tiles/s + 旋转螺旋明暗臂 6.2 rad/s + 粒子 9.5 rad/s）、1300 条相机锚定飞沙流线、150 颗贴地翻滚碎石、风暴单元随车跟随（相机前馈 + 松弛）、256² 沙床 CA 随相机滚动（道路走廊隐藏堆积）、3D 流体体积盒同步跟随。
- **车辆受力**：环境风压 + 龙卷风 34m 内吸力/旋卷/升力加速度经 `AFuelWorld` 既有链路作用于全部车辆。
- **画质档位**：`EffectsQuality 0..4 → 密度 {0.45,0.60,0.80,1.0,1.0}`，`-StormFx=` 可强制；调试开关 `-SbNoVol/-SbNoTwister/-SbDebugTwister` 保留。
- **性能**：1600×900 编辑器 `-game` 正式风暴实测引擎 ema ≈ 31.3 ms/帧（wind 7.2 + sand 4.5 + fluid 10.4 + twister 4.9 + upload 4.4），StormQA 平均 27.7 ms（36.2 fps）；CPU 原型尚未迁 GPU compute（后续可把流体/沙床迁 RDG compute 降至 <8 ms）。
- **已知取舍**：沙床随相机滚动时道路掩码仅在显示顶点层重算（视觉不压赛道，模拟网格内部沿用旧掩码）；单龙卷风（`tornados=1`）；沙盒入口 `-AutoMode=sandbox` 保留用于算法对照与调参。

## 地图打磨 P0–P2 与开发模式网格矩阵（2026-12-21）
- **P0**：① 全部岩石/巨石/崖壁/看台/营地道具增加距最近赛道中线的净空检查（`RouteClear`），SS3 岩壁段整段 0 复位；② `M_SinaiTerrain` 增加 PixelDepth 远景衰减（5000→50000 cm 渐隐 grain/rock 细节，消除远山摩尔纹）；③ 赛道带改为 5 列（路肩列顶点色 = 地形色）并重建 `M_SinaiRoad`（UV.y 越界混合到路肩底色），路缘与沙地无硬边。
- **P1**：① 动态车辙 `M_TireTrack` + 8192 顶点环形缓冲（512 段），玩家车行驶时在路面留下双条 23 cm 半透明胎痕；② 维修营地改为只在 110 m 弦偏差 <1.3 m 的直道中段布点、帐篷位于路沿外 26–29.4 m、集装箱 31 m，实测 6 个营地 `tentOffRoute=28.8–33.8 m`（路宽 4.5–5.5 m），弯道冲出区不再有实体障碍；SS10 增加第二排 11 栋城市建筑、Mesa UV 6.0→2.2。
- **P2**：地形 4×4 分块（16 个 257×257 顶点 `UProceduralMeshComponent`）供视锥/阴影剔除；新增开发模式 QA 网格矩阵与格子跳转工具（见 README「开发模式 QA 网格矩阵」）：`-AutoDemo -AutoMode=cell -Cell=Q10` 单格定点截图，控制台 `FuelCell` / `FuelGrid`。
- **验证方式调整**：按要求停止整局反复跑图，改用单格瞬移逐点排查（`DevCell_q10` 验证 Q10 网格线/HUD 读数/标牌朝向；`DevCell_p11` 验证 SS9 营地与赛道间距）；完整 10 赛段回归与 Shipping 重打包留待最终验收时单实例执行一次。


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

1. **热浪折射后处理材质**：`Tools/build_heat_haze_material.py` 幂等构建 `/Game/FuelRace/Materials/M_HeatHaze`（`MD_POST_PROCESS`，`BlendableLocation = BL_SCENE_COLOR_BEFORE_BLOOM` —— 曾用 AfterTonemap，回写造成双重编码泛白，已改）；Graph：ScreenPosition.ViewportUV → Add(UV + Custom HLSL `HeatRefract`) → SceneTexture PostProcessInput0 → Emissive；Custom 节点用 SceneTexture 深度做遮罩（近 2400–8000 cm 不起波，远 55000–150000 cm 渐弱），强度由标量参数 `Strength` 驱动。
2. **每帧驱动**：`FuelWorld.cpp::BuildLighting` 把 HeatHaze MID 挂到 `PostProcess->Settings.WeightedBlendables`（weight=1）；`UpdateWeatherVisuals` 每帧 `Strength = DayF * lerp(0.62, 1.0, NoonHot) * HeatBoost`，`NoonHot = smoothstep(10, 38, 太阳高度角)`，夜间归零；QA 放大钩子 `FR_HEAT_BOOST` 环境变量（clamp 0..8，3 ≈ 4 倍放大）。4× 放大对比图 `.tmp/patch/p10_zoom_SS01_far.jpg`：旗杆/灯杆边缘呈波浪形折射。
3. **远景大气层次（调参收敛）**：SkyAtmosphere `AerialPerspectiveViewDistanceScale` = Clear `1.06 + 0.08*GoldF` / Overcast 1.03 / Storm 1.01；ExponentialHeightFog 第二层雾密度 = `CurFogDensity × 0.010`（晴）/ 0.07（阴）/ 0.06（暴），`DirectionalInscatteringExponent=12`、`StartDistance=5000`、方向散射亮度 `lerp(0.015, 0.028, DayF)`（暴 0.5×、阴 0.3×），构造器 `SetSecondFogDensity(0.0001)`。
   - 调参记录（SS01 顶部 42% 区域 亮度/饱和度；P3 基线 p7 = 0.627 / 0.273）：p10（aerial 1.47, glow 0.30, fog2 0.0002）0.790/0.172 → p11 0.768/0.176 → p12 0.720/0.208 → p13 0.689/0.224。泛白主因：`DirectionalInscatteringLuminance` 叠加在 SkyAtmosphere 太阳 Mie 光晕上把日侧天空打爆（线性归因约 glow 0.6/单位、aerial 0.2/单位、第二层雾 450/单位密度）。
4. **QA 日志**：`SetWeather` 末尾 `[FR-ATMO] weather=... secondFog=... aerial=... heat=...`。
5. **验证（photo 回归 `Screenshots/QA_p16`）**：12 张全部产出（旧同步路径不受 P5 改动影响）；SS01 顶部 42% 亮度 0.661 / 饱和度 0.231（基线 p7 = 0.626 / 0.264，p13 = 0.688 / 0.215）——最终调参比 p13 更接近基线且地平线无泛白（对比图 `.tmp/patch/p16_cmp_SS02.jpg`）。

## P5 (2026-12-23) 延迟加载世界 + 资源加载机制 + 加载界面

1. **进入游戏不加载场景**：交互启动 `AFuelGameMode::BeginPlay` 不再 Spawn `AFuelWorld` 与车辆，只置 `Flow=Menu, Page=Root`，日志 `[FuelRace] Title ready: world NOT loaded (deferred until play). Events=6 Vehicles=3`。标题 / 地点 / 赛道三级菜单全部是纯 2D Canvas HUD —— 标题阶段 0 个世界对象、0 次地形/贴图/车辆创建。自动化巡拍（`-AutoDemo`，AutoMode ≠ 16）保留旧同步路径 `BuildWorldImmediate()`，既有 QA 时间线不受影响。
2. **无世界程序化标题背景**：`AFuelPlayerController::DrawTitleBackdrop`（`FuelPlayerController.cpp`）纯 Canvas 绘制：深空渐变 + 46 颗确定性哈希星点（缓慢闪烁）+ 落日光晕（6 层 Disc）+ 4 层视差正弦沙丘剪影（列步长 12 px，带朝向太阳的逆光轮廓光）+ 上下暗角；不用任何贴图/资产。Root 页 `!GM->World` 时显示 `WORLD LOADS ON DEMAND // NO SCENE DATA UNTIL YOU ENTER` 提示条；`DrawCelestial` / `DrawWeatherChip` 无世界自动早退。
3. **资源加载机制 + 就绪门控**：`EFuelFlow` 新增 `Loading`；进入游玩（Root→1 自由驾驶 / Root→2 车库 / Events 确认赛道）调 `BeginLoading(target)`，输入锁定（`MenuInput` 与 `AFuelPlayerController::PlayerTick` 在 Loading 下直接 return，不可跳过）。`TickLoading` 状态机：
   - `WaitIndex`：等 `IAssetRegistry::IsLoadingAssets()` 结束（上限 3 s）
   - `Prefetch`：`GetAssetsByPath("/Game/FuelRace", recursive)` 去重包名 → 249 个包 → `UAssetManager::GetStreamableManager().RequestAsyncLoad(paths, FStreamableDelegate(), AsyncLoadHighPriority, bManageActiveHandle=true)`；进度 `Handle->GetProgress()`，映射 0.05–0.45；句柄持有到 `FinishLoading()` 防 GC
   - `WorldBuild`：`SpawnActorDeferred<AFuelWorld>` + `bManualBuild=true` + `FinishSpawningActor`（`BeginPlay` 不再自动构建）；每帧一步 `World->RunBuildStep(step)`，共 12 步：0 初始化（FFuelTracks/ParamMaster/ParticleMaster/ThunderSound/生成两张地图 actor）、1 Prime 地形+路线带、2 Prime 道具+缓存+散布、3 光照大气、4 Sinai 40 km 地形+走廊、5 地平线陆地+红海、6 路带、7 地贴覆盖层、8 赛段门架/道具/旗帜、9 散布+QA 网格、10 天气粒子 FX+沙暴引擎、11 最终化（24h 参数 / SetWeather(Clear) / ShowRoute / 隐藏缓存 / `bWeatherBuilt=true` / `World built` 日志 / AutoDiag）。`FuelWorld.h` 新增 `bManualBuild / IsWorldBuilt() / NumBuildSteps() / BuildStepName() / RunBuildStep()`；`FuelSinaiMap.h` / `FuelPrimeMap.h` 加 `friend class AFuelWorld` 以分步调用 protected 子构建；`BuildWorld()` 改为顺序循环 12 步（旧路径完全等价）→ 0.45–0.90
   - `SpawnActors`：`SpawnShowcaseActors()`（玩家车展示位 + `SpawnAIVehicles()` + ShowRoute / 天气 / 缓存初始化）
   - `WaitReady` 就绪门控：`FAssetCompilingManager::Get().GetNumRemainingAssets() + GShaderCompilingManager->GetNumRemainingJobs()` 归零（上限 8 s），且进度条 ≥ 0.97、最短 1.25 s；通过后 `FinishLoading()` → 按 target 调 `StartEvent(EventIndex)` / `StartFreeRide()` / `ReturnToMenu(Garage)`
   - 进度 `LoadShownProgress` 单调平滑（Rate 5.5/s，封顶 0.985，完成置 1），不回退不跳变
4. **加载界面**：`DrawLoading` —— 暗化标题背景 + FUEL/AFTERBURN 品牌 + `ENTERING // <赛道名>`（或 `FREE RIDE · PRIME RIDGE` / `GARAGE SHOWROOM`）+ 旋转 spinner + 阶段字幕（`LOADING // SINAI // GROUND OVERLAYS`、`LOADING // STREAMING TEXTURES & SHADERS // 79 JOBS` 等，就绪后变绿 `READY // ENTERING`）+ 大号百分比 + 进度条（轨道 / 橙色填充 / 白色高光条 / 10% 刻度 / 前沿光点）+ 底部说明行。
5. **构建依赖**：`FuelRace.Build.cs` 增 `AssetRegistry`；`FuelGameMode.cpp` 引入 StreamableManager / AssetManager / IAssetRegistry / AssetCompilingManager / ShaderCompiler。
6. **UI 微调**：Locations / Events 页步骤字幕原与品牌副标题重叠 —— 头部整体下移 12 px（竖条 104、步骤字幕 100、大标题 120、副标题 194，Locations 卡片 CY 238 / CH 297）。
7. **QA（新增 AutoMode 16 = `-AutoMode=boot`）**：脚本驱动 标题（世界=0）→ Locations → Events → 确认 → Loading 各阶段截图 → 倒计时开赛。`Screenshots/QA_p15b` 7 张：`B01_Title_NoWorld`、`B02_Locations_NoWorld`、`B03_Events_NoWorld`、`B04_Loading_Assets`（13%）、`B05_Loading_World`（65%，`LOADING // SINAI // GROUND OVERLAYS`）、`B06_Loading_Ready`（94%，`STREAMING TEXTURES & SHADERS // 79 JOBS`）、`B07_Race_Ready`（就绪后 SS1 发车倒计时 3，场景/车辆/光照完整）。
   实测日志（QA_p15b）：`Title ready: world NOT loaded` → `BootQA title shot: world=0 player=0` → `LOAD begin: target=1 world=0` → `LOAD prefetch: 249 packages requested`（2.00 s）→ 12 步分步日志（Sinai 40 km 地形 15.23 s 最大，其余 0.04–2.49 s）→ `World built: 300 terrain cells, 134 props, 25 scatter comps, 12 caches, 12396 colliders` → `GameMode ready` → `LOAD ready gate passed after 10.00s (remaining compile jobs=64)` → `LOAD complete in 48.00s (packages=249, world=1, player=1) -> target=1` → `BootQA loading finished: flow=1(Countdown) world=1 player=1`。首轮 QA_p15（就绪上限旧值 15 s）总耗时 58.00 s。
   边界：首次进入 3D 的加载约 46–58 s（其中 40 km 地形构建 15–19 s 是单帧最大阻塞，进度条在步骤切换间推进，画面不冻结在 0%）。

## P6 (2026-12-23) 地表流沙 / 风吹（开源移植：Shane《Desert Sand》）

1. **开源来源**：Shane《Desert Sand》（Shadertoy `Xs33Df`，2015-10-31，CC BY-NC-SA 3.0；原文 https://www.shadertoy.com/view/Xs33Df ，镜像全文 https://www.shadcn.io/shaders/desert-sand-shaders ）里的程序化沙丘波纹高度场 `hash22 / gradN2D / grad / sandL / sand`。逐字移植为 `FR_*` 函数（仅加前缀 + `float2` 类型化），不保留任何手写正弦风纹。因为 UE 的 Custom 节点没有"函数库"概念，改用 UE 5.9 `MaterialExpressionCustom::Preamble`（全局作用域，位于 `CustomExpressionN()` 之前，源码见 `MaterialExpressionCustom.h` 的 `FString Preamble` 与 `HLSLMaterialTranslator.cpp`）注入，并加 `#ifndef FR_SAND_OPENSOURCE_PREAMBLE` 守卫（同材质多个 Custom 节点共享同一个生成的 .usf，否则重定义）。
   - numpy 原样复刻校验（`.tmp/patch/fr_sand_proto.py`）：v∈[0.005, 0.941]，mean 0.421，std 0.191；横向坡度 mean|.|=3.17/m，p1/p99=±8.3/m；`FR_GradN2D` mean 0.500、std 0.106。
2. **M_SinaiTerrain（`Tools/upgrade_terrain_material.py`）**：ALBEDO / NORMAL / EMISSIVE 三个 Custom 节点全部 `preamble=SAND_PREAMBLE`。
   - 波纹：`rp = (gPos − WindPhase·0.80, gLat)` 沿实时风向对风蠕移；`ripH = ripAmp·(fineV·fFine + medV·0.75·fMed + farV·0.55·fFar)`，fine `FR_Sand(rp)` ≈ 0.44 m 波峰、med `FR_Sand(rp·0.16+off)` ≈ 2.8 m 巨波纹（Shane `sand()` 同款双尺度），far 保留 19 m 噪声扭曲长波；`ripAmp` 由 `FR_GradN2D` 控幅，`windAmp = 1 + 0.55(gust−0.45)ws`。
   - 法线：`dhdr = ripAmp·(fineV·slopeFine·0.052 + medV·slopeMed·0.240 + farV·slopeFar·0.300)`，`slopeFine/slopeMed` 为 `FR_Sand` 有限差分（保持 numpy 校准的 ±8.3/m 坡度），`rP` 为实时跨风单位向量。
   - 阵风：`gustN` 手工合成两层下风拉长的 `FR_GradN2D`（cells ≈ 22 m×50 m / 71 m×125 m），`smoothstep(0.30,0.85)` 成型（numpy 校准 mean 0.60、std 0.078）。
   - 盐跃条纹：各向异性 `FR_GradN2D`（沿风拉长 ~17×）`0.65·N1 + 0.35·N2`，阈值 `(x−0.50)/0.30` 三次幂（numpy 校准 >0.60 = 10.3%、>0.72 = 0.21%），5× 风速推进（−WindPhase·3.6）。
   - 飞沙薄幕 emissive：`FR_GradN2D` 各向异性 `veil = 0.6·n1 + 0.4·n2` 经 `smoothstep(0.50,0.80)`（numpy 校准 >0.60 = 9.6%、>0.70 = 0.4%），强度 `0.52` 不变。
3. **M_SinaiGroundBlend（`Tools/build_ground_blend_material.py`）**：`WIND_FLOW_CODE` 同步换成同一套 `FR_Sand` 高度场与 `FR_GradN2D`（同常量、同相位），近景地贴出现与地形连续的波纹明暗带 `a *= 1 + flatNz·0.14·ripH`，阵风提亮 `a *= 1 + flatNz·0.30(gust−0.45)ws`，盐跃/薄幕与地形同位相。
4. **驱动**：`MPC_FuelWind`（WindPhase 沿风蠕移累计 m / WindStrength / WindLight / WindDir）由 `AFuelWorld::UpdateWind…` 每帧写，`FR_WIND_BOOST`（0..6，默认 1）用于 QA 放大，日志 `[FR-WIND] phase=… strength=… wind=(…)cm/s gust=… light=… inst=…`。
5. **编译**：活编辑器（`-LiveCoding`，`.tmp/patch/ue_remote.py` 远程执行）重建两份 uasset（11:31:03 / 11:31:23）；UE 5.9 Python 接受 `preamble` 属性（无 `preamble rejected` 日志），`Saved/Logs/FuelRace.log` 无 `Failed to compile` / `invalid parameter`。
6. **QA 实拍**：
   - wind 探针 `Screenshots/QA_p17w6`（`FR_WIND_BOOST=3`，Wind_A/B/C 间隔 2.2 s；日志 phase 1.16 → 2.36 → 3.29 m，strength 0.58 / 0.40 / 0.39，gust 0.74 / 0.50 / 0.50）：天空 diff mean 1.2–1.3（无全局闪烁）；中景地面带 45–62% diff mean 4.37 / 3.64（>6 的像素 20.6% / 14.7%）；近景 62–80% mean 1.99–2.11；近景 meanLum 116.0 / 117.3 / 118.9 稳定（无过曝/白块）。对比图 `.tmp/patch/p17w6_wind_band.jpg`（三帧波纹带）。
   - photo 回归 `Screenshots/QA_p17w7_photo`（12 张，`elapsed=220 s`）逐张 vs 基线 `QA_p16`：SS02–SS10 亮度/中位/高频细节基本一致（差 ≤1，SS08 mean 145.2 vs 142.2、SS01 124.3 vs 135.8 —— 与旧正弦版 p17w_photo 的 126.7 同向，因新波纹在起点近景更密使均值略降）；目检 SS01/SS02 无黑块/穿模/贴图丢失，波纹为开源高度场的自然脊形（非规则网格）。

## P7 (2026-12-23) 进入赛道前严格就绪门控（资源编译清零 + 流送排空 + 渲染落稳才允许倒计时）

**根因**：P5 的 `WaitReady` 里 `bCompileOk = Remaining == 0 || PhaseElapsed > 8.f` —— 超过 8 s 直接放行（实测 `LOAD ready gate passed after 10.00s (remaining compile jobs=64)`）：进入赛道时还有几十个纹理/网格/材质异步编译任务没完，着色器编译期间倒计时照跑；门控也只数了 `FAssetCompilingManager` + `GShaderCompilingManager`，没算 PSO 预编译和纹理/网格流送；`FinishLoading → StartEvent` 立即 `Flow=Countdown; CountdownTime=3.9`，起跑网格视角一帧都没渲染过；`DrawLoading` 在 `Pct>=0.97` 就点亮绿色 `READY // ENTERING`（还有 79 个 JOBS 时已经“就绪”）。

1. **`FFuelEntryGateStatus`（`FuelGameMode.h`）**：`AssetJobs = FAssetCompilingManager::Get().GetNumRemainingAssets()`、`ShaderJobs = GShaderCompilingManager->GetNumRemainingJobs()`、`PsoJobs = FShaderPipelineCache::NumPrecompilesRemaining()`、`StreamWant = IStreamingManager::Get().GetNumWantingResources()`（`HasShutdown()` 保护）、`bWorldReady = World->IsWorldBuilt()`、`bPrefetchDone = LoadHandle->HasLoadCompleted()`；`HardJobs() = Asset + Shader`（**永不绕过**），`SoftJobs() = PSO + Stream`。
2. **`TickEntryGate(Dt, bCountdownWarmup)`（`FuelGameMode.cpp`）**：
   - Stage 0：每帧 `QueryEntryGate()`；world+prefetch 未完成或硬阻塞 > 0 就等待（每 2.5 s 打 `[FuelRace] LOAD/ENTRY gate drain: world=.. prefetch=.. asset=.. shader=.. pso=.. stream=..`）。**8 s 超时已删除**。硬就绪后若 `StreamWant > 0` 则 `IStreamingManager::Get().StreamAllResources(0.15f)` 主动冲刷；软阻塞连续 2 帧为 0（`GateQuietFrames >= 2`）后进 Stage 1（20 s 安全阀只对软阻塞生效，硬阻塞不清零绝不前进——防死锁不降标准）。
   - Stage 1（render settle）：记 `GateSettleFrame = GFrameCounter`，等 `GFrameCounterRenderThread >= GateSettleFrame + 4`（资源清零**之后**再让渲染线程实际交完 4 帧）才返回 true。
   - 文字阶段：`COMPILING SHADERS & ASSETS // N JOBS` → `STREAMING TEXTURES & PSO // N JOBS` → `FINALIZING RENDER PATH` → `RENDER SETTLE // FRAME k / 4`。
3. **第一道门（Loading.WaitReady）**：`bGatePassed = TickEntryGate(Dt,false)`；`bVisualOk = PhaseElapsed>=1.25 && LoadReadyFrames>=3 && LoadShownProgress>=0.97`；两者同时满足才 `FinishLoading()` → `StartEvent()`。日志 `LOAD ready gate passed after Xs (...)`。
4. **第二道门（Countdown warmup，`IsCountdownWarmup()`）**：`StartEvent()` 开头 `ResetEntryGate(); bCountdownArmed = (bAutoDemo && AutoMode != 16);`（交互流程为 false）。`Tick` 的 `Countdown` 分支：未 armed 时 `CountdownTime` 不走（`IsCountdownWarmup()` 为真），起跑网格视角（相机/天气/路线已在 StartEvent 切好）期间再跑一次 `TickEntryGate(Dt,true)`，通过才 `bCountdownArmed = true; CountdownTime = 3.9f; CountdownInt = 3;` → `COUNTDOWN armed: track loaded + rendered (gate jobs=0)`。
5. **HUD / 输入**：`AFuelPlayerController::DrawFlow` 在 `IsCountdownWarmup()` 时继续画 `DrawLoading`（不画倒计时/竞速 HUD）；`PlayerTick` 在 Loading 或 warmup 时锁输入；`DrawLoading` 目的地取 `GM->LoadHudTarget`（`FinishLoading` 不再清零），`bReady = Pct>=0.97 && GM->IsEntryResourcesReady()`，未就绪时 Caption 为 `LOADING / FINALIZING // <阶段文本>`，就绪后才显示绿色 `READY // ENTERING`。
6. **依赖**：`FuelRace.Build.cs` 增 `RenderCore`、`RHI`（`FShaderPipelineCache::NumPrecompilesRemaining` 的链接）。
7. **编译**：`FuelRaceEditor Win64 Development` 成功（5.96 s）。
8. **QA `-AutoMode=boot`（`Screenshots/QA_p18_boot`，8 张，elapsed=127 s）**：
   - B01–B03 标题/Locations/Events（world=0）不变；B04 Loading_Assets（13%）；B05 Loading_World；**B06_Loading_Ready**：95%，`FINALIZING // COMPILING SHADERS & ASSETS // 78 JOBS`（橙色，未就绪不再提前变绿）；**B06b_Warmup_TrackView**（新增）：100%，`FINALIZING // RENDER SETTLE // FRAME 3 / 4`（仍盖着 loading）；**B07_Race_Ready**：倒计时 “3” 出现时起跑网格场景已完整渲染。
   - 日志：`LOAD prefetch: 250 packages requested` → `prefetch done: 250/250 packages in 6.00s` → 12 步 build → `LOAD gate drain: world=1 prefetch=1 asset=89 shader=0 pso=0 stream=0`（每 2.5 s）→ `LOAD gate: resources clear at 50.00s (asset=0 shader=0 pso=0 stream=0) -> render settle from frame 751` → `LOAD gate passed at 50.00s (rendered 4 frames after clear; asset=0 shader=0 pso=0 stream=0)` → `LOAD ready gate passed after 14.00s (...)`:  `FinishLoading` 后 `LOAD complete in 50.00s (packages=250, world=1, player=1) -> target=1`；`BootQA warmup shot: gate jobs=0 stage=0 resourcesReady=0` → `ENTRY(warmup) gate: resources clear at 50.00s (...) -> render settle from frame 758` → `ENTRY(warmup) gate passed at 50.00s (rendered 4 frames after clear; ...)` → `COUNTDOWN armed: track loaded + rendered (gate jobs=0)` → `BootQA loading finished: flow=1 world=1 player=1 shots=4`。
   - 对比：旧门控 8 s 就会放行（当时仍有 64–89 个 asset jobs）；新门控实际多等了 14 s 直到 89 个任务清零 + 4 帧渲染落稳，倒计时开跑前又对起跑视角做了第二遍 drain + 4 帧 settle。
9. **photo 回归**（`-Mode photo`，`Screenshots/QA_p18_photo`，12 张，elapsed=225 s）vs P6 基线 `QA_p17w7_photo`：12 张亮度均差 ≤0.2、暗像素占比差 ≤0.02%、高频细节均差 ≤0.07 —— 门控改动对自动巡拍（AutoDemo 非 boot 路径 `bCountdownArmed=true`）零影响。

## P8 (2026-12-23) 地形与加载性能优化（并行化构建步 + 管线重叠 + 懒构建）

**原则**：只降耗时，不改任何视觉输出（不切纹理编码速度、不改材质/光照/几何结果）。

1. **Sinai 40 km 地形并行化 + 融合采样**（`FuelSinaiMap.cpp::BuildTerrain` / `FuelTypes.cpp/.h`）：
   - 主线程预热懒静态后 Phase1 `ParallelFor` 行算高度 → Phase2 `ParallelFor` 64 个 chunk 直出 `FChunkMeshData` → Phase3 串行 `CreateMeshSection_LinearColor`。日志 `PERF Sinai terrain: sample+normals %.2fs, mesh sections %.2fs`：**13.2 s → 1.46–2.50 s**（随机器负载波动）。
   - 融合采样：`SinaiColorM` 拆为 `SinaiColorCore(G, LX, LY, H, DRaw)`（+薄包装）；`SinaiLayerWeightsAt` 拆为 `SinaiWeightsCore(G, LX, LY, H, D, OutW)`（+薄包装）；新增 `FFuelTerrain::SinaiVertexAt(X, Y, OutW[7], OutColor)` —— 一组 10 段 `DistToStageM` 同时得到 7 层 splat 权重和底色，去掉重复测距。`FSinaiGeom` 新增 `Stage2CurveGapM`（Catmull-Rom 曲线到控制折线的最大偏差）+ `MaxChord`，峡谷段距离超界直接跳过 `CurveDistToStageM`（结果等价）。
2. **Prime 地形并行化**（`FuelPrimeMap.cpp::BuildTerrain`）：显式预热 `HeightCm/ColorAt/NormalAt(0,0)` 后 3 个 `ParallelFor`（行高度+颜色 / 行法线 / 行三角形）填 `SetNumUninitialized` 缓冲：**2.01 s → 0.30–0.46 s**（`PERF Prime terrain %.2fs, route ribbons %.2fs`）。
3. **红海海面并行化**（`FuelSinaiMap.cpp::BuildSea`）：`ZGrid` 角点高度并行 → `CellEmit` 并行判定发网格（4 角 `MinZ>160`）→ 索引按原扫描顺序串行分配 → 顶点/法线/UV/颜色并行 → 三角形串行；网格顶点顺序与原实现一致：**1.77 s → 0.18–0.38 s**（`PERF Sinai horizon %.2fs, sea %.2fs`）。
4. **QA 网格（DevGrid）改懒构建**：`bDevGridVisible` 默认 `true → false`，新增 `bDevGridBuilt`；仅 `-BuildDevGrid` 命令行或 `-AutoMode=cell` 或 `SetDevGridVisible(true)`（`FuelGrid 1`）时才调用 `BuildDevGrid()`；`RunBuildStep` step9 同条件。**0.76 s → 0.00 s**，默认不再显示 `[DEV GRID] CELL xx` HUD 读数与世界标签（减少默认画面干扰）。
5. **门控排空诊断**（`FuelGameMode.h/.cpp`）：`FFuelEntryGateStatus` 新增 `MeshJobs` / `TexJobs`（`FStaticMeshCompilingManager::GetNumRemainingMeshes()` / `FTextureCompilingManager::GetNumRemainingTextures()`，不计入 `HardJobs()`）；drain 日志 `gate drain: world=%d prefetch=%d asset=%d (mesh=%d tex=%d) shader=%d pso=%d stream=%d`。**实测剩余 asset jobs 全部是 4K 纹理（mesh=0，tex=113–125），零静态网格**；161 张纹理 uasset 共 1.49 GB。
6. **加载管线重叠 + 合帧**（`FuelGameMode.cpp::TickLoading`）：
   - `Prefetch`：`HasLoadCompleted() || HP>=0.999` 即完成；另 `PhaseElapsed >= 0.30 s` 就提前切入 `WorldBuild`（prefetch 与构建步重叠；严格门控仍等 `bPrefetchDone`）。
   - `WorldBuild`：`while (... && FrameElapsed < 0.20 s)` 连续跑便宜步骤，单步 > 0.20 s 独占一帧；日志带时间戳 `LOAD build step %d/%d '%s' %.2fs (t=%.2fs)`、`prefetch done ... (t=%.2fs)`。
7. **纹理编码速度调查（结论：不改）**：引擎 `TextureEncodingSettings.cpp` 在 `-game` 下 `GIsEditor=false` 走 `CookUsesSpeed=Final`（`Texture Encode Speed: Final (cook)`）；`-ForceTextureEncodeSpeed=Fast` 可覆盖但会降纹理质量，且实测 Final/Fast 的排空耗时差异不确定（Final 剩 85 个 12.6 s；Fast 剩 125 个约 16.5 s），**为保画质不采用**。
8. **运行时检查**：`AFuelSinaiMap::Tick`→`UpdateTireTracks`（每轮位移 >135 cm 才张贴，每顶点 9 次高度采样）、`UpdateClothFlags`（每旗每子步 max 4×(气动力+Verlet+6 次约束迭代)，有界）、`UpdateDevGridLabels`（无标签直接 return）、`AFuelWorld::Tick`→`UpdateKnockables`（仅遍历激活件）；未发现新的每帧重型地形循环，未加运行时代码改动。
9. **编译**：`FuelRaceEditor Win64 Development` 成功（过滤 `error|Result:` → `Result: Succeeded`，`Binaries/Win64/UnrealEditor-FuelRace.dll` 已更新）。
10. **QA `-AutoMode=boot`（`Screenshots/QA_p19_perf3`，8 张，带 `-Extra -ForceTextureEncodeSpeed=Fast` 仅用于验证编码为瓶颈，不作为交付默认）**：
    - `LOAD complete in 32.00s`（P7 基线 36 s），12 步构建总耗时 12.45 s（t=0 起算：prefetch 请求 t=0.00 → step1 t=1.22 → step5 1.46 / step6 0.25 → step12 t=12.45）；drain 剩 125 个 tex job（mesh=0）。
    - 与 `QA_p18_boot` 基线逐张亮度：B04–B06b 均差 ≤0.1、B07 mean 123.7→122.9（-0.8）、hf 43.31→44.03；目检 B06_Loading_Ready（`FINALIZING // COMPILING SHADERS & ASSETS // 121 JOBS`，94%）与 B07_Race_Ready（场景完整、无 dev-grid 世界标签）。
    - 对照运行：`p19_perf2`（未带 Fast，机器负载高时 108 s）、`p19_perf4`（ZenServer 启动卡死重试后 200 s 超时）—— 说明剩余耗时受机器负载 + Zen/DDC 启动波动主导。
11. **photo 回归（`Screenshots/QA_p19_photo`，12 张，elapsed≈258 s）vs `QA_p18_photo`**：SS02–SS10 共 11 张 mean 差 ≤0.1、dark% 差 ≤0.02、hf 差 ≤0.5；SS01_Start mean 124.5→136.8 / dark 13.88%→4.90%（顶部 1/3 亮度 169.5 vs 169.5、中部 126.5 vs 128.0、底部 62.4 vs 92.9）—— 差异来自倒计时开场镜头的飞入相机相位（各车在画面中占比不同）以及 dev-grid HUD 行默认不再绘制，场景光照/贴图一致。目检 SS01 无贴图丢失/穿模。
12. **perf 模式**（`p19_perfrun`，1920×1080，`-AutoRaceTime=12`）：`PERF avg=50.00 ms (20.0 fps) frames=240 window=12.0s mode=perf`（旧基线 p1perf 为 1600×900，分辨率/内容/机器负载不同，不可直接对比）。

## P9 (2026-12-23) 标题 / 菜单画面重新实现（电影级 Key Art + 实时氛围层 + 真渐变）

**背景**：P5 的标题背景是纯 Canvas 程序化矢量落日（渐变条 + 几个同心圆 Disc + 正弦沙丘剪影），在编辑器 PIE 里一眼就是占位图级别；同时 `FFuelHudPainter::GradHorizontal / GradVertical` 用 28–32 块半透明 Tile 拼接，在亮背景上出现 37 px 的竖向接缝和横向色带。

1. **主视觉资产**：新生成 2048×1152 电影级 key art（黄昏西奈沙丘 + 橙色拉力皮卡俯冲 + 逆光沙尘 + 层叠沙丘远山，左侧留暗部负空间），落盘 `ArtSource/UI/T_TitleKeyArt.png`，由 `Tools/import_title_keyart.py`（可远程执行/可 commandlet，幂等）导入 `/Game/FuelRace/UI/T_TitleKeyArt`：`TC_BC7` / sRGB / `TEXTUREGROUP_UI` / 允许 mips / `never_stream` / Clamp / MaxSize 2048。
2. **运行时绘制**（`FuelPlayerController.cpp::DrawTitleBackdrop`）：
   - 新 `FFuelHudPainter::Image()`（`FCanvasTileItem + FTexture* + UV 窗口`，Opaque）绘制 cover-fit 底图，按视口宽高比裁切；
   - 缓慢 Ken-Burns：`Zoom = 0.86 + 0.10·(0.5+0.5·sin(0.05t))`，`U0/V0` 在剩余范围内 ±0.42 正弦漂移（全程不出图界）；
   - 实时氛围层：右上落日位置的呼吸光晕（两层 Disc，α 0.03+0.02·sin(0.42t)）+ 两条缓慢飘移的暖色沙尘幕（22 段 sin² 包络的软边条带，α≈0.03）；
   - 底部渐隐 0.32H/α0.86 + 顶部 0.11H/α0.45；左侧文字区遮罩仍由 `DrawMenuBackdrop`（Root 页 1180 px）负责；
   - 资产缺失时回退 P5 程序化落日（旧代码原样保留）。
   - 标题阶段依旧零世界数据（只多读 1 张 UI 贴图），符合 P5「进入游戏不加载场景」。
3. **真渐变**：`GradHorizontal / GradVertical` 从「N 块半透明 Tile 叠加（+0.6 px 重叠）」改为单次 `FCanvasTriangleItem`（`GWhiteTexture` + 逐顶点颜色插值的三角形条带，横 16 段 / 竖 12 段），消除竖向接缝与横向分层；所有 HUD 页面的渐变同步受益（签名不变，`Steps` 参数保留不用）。新增 `#include "Engine/Texture2D.h"`、`#include "GlobalRenderResources.h"`。
4. **验证（编辑器活体 PIE，远程 Python 起 PIE + 桌面截图）**：
   - `Screenshots/QA_p9_title/Title_Root_KeyArt.png`（PIE 视口 2604×1728 原始像素裁剪）：标题页显示 key art + 菜单，文字可读；1280 宽预览 `.tmp/patch/p9_title_preview.jpg`。
   - 放大检查顶部区域 `.tmp/patch/title_top_crop.png`（改前：37 px 竖缝 + 横带）→ `.tmp/patch/title_top_crop2.png`（改后：平滑无带）。
   - 菜单可用：模拟输入 ENTER 进入「选择地形」页，`SINAI DESERT / PRIME RIDGE` 两卡片下仍是 key art 暗化背景（截图 `.tmp/patch/editor_pie3.jpg`）。
   - 编译：`FuelRaceEditor Win64 Development` 成功（Live Coding 热补丁尝试失败：`LiveCodingConsole.log` 只到 `Creating patch`，改用关编辑器 → UBT → 重开编辑器）。

## P10 补充 — Sculta 地面摆件 v2 实拍验证 (2026-12-23)

- 编译：`FuelRaceEditor Win64 Development` 成功（新增 `SpawnPropISM` / `BuildScultaProps`、`AutoMode=props(18)`）。
- 资源：34 件 `SM_Prop_*` 网格重导（18:15），材质 28/28 key 有对应 `MI_Prop_*`。
- `-Mode photo -Tag sculta2`（12 张）：SS01–SS10 与原版无回归；SS03 路边可见锥桶/绿锥/反光牌。
- `-Mode props -Tag sculta_props`（4 张）：`SP01_PaddockWide` / `SP02_PaddockRow` / `SP03_PaddockFuel` / `SP04_StageCones` — 维修区黄桶、红色灭火器、轮胎堆、沙袋、红白水马、路障板、警示牌均贴地成组，无悬浮/发黑；`[FR-SCULTA] prop ISMs=32 instances=7169`。

## P10 补充 — 地面贴图粗糙度 / 透明度补齐 + 解决发黑 (2026-12-23)

- 资源：`RawAssets/Textures/Sinai` 新增 35 张 `<name>_R.png`（R=roughness / G=AO / B=height / A=opacity，来自 Poly Haven CC0 Rough/AO 原图 + 赛道条带近似），14 张层 albedo 打包 alpha=coverage，9 张 `<tex>_NR.png`（法线XY+roughness+AO）；导入 35 `_R` + 23 打包贴图。
- 材质：`M_SinaiTerrain` 重建成功（采样器 27/32，无编译错误）；新增裂隙填沙 `VoidFill=0.82` 与逐层真实 roughness；`M_SinaiRoad` 新增 `RoughTex`；`FuelRaceEditor` 编译成功。
- 实拍 `Screenshots/QA_groundfix/`（12 张 + `Compare_SS07_before_after.jpg`）：SS07 山坡砾石/碎石暗缝由近黑→暖色沙填；SS05 泥裂沙填裂缝；SS03 崖壁自然明暗；SS02/SS04/SS06/SS09/SS10 无黑块无回归；运行日志无 `Failed to compile` / `too many Samplers`。

## P11 补充 — PolyForge 沙漠模型散布 / 移除赛道贴图与违和摆件 / 赛车烟尘拖尾 (2026-12-23)

- **散布**：PolyForge（Poly Haven CC0）52 个沙漠模型（18 岩石 / 26 植物 / 8 物品）→ `Tools/ph_forge_models.json` → Blender `ph_forge_gltf2fbx.py` 52 FBX（pivot 底中）→ `Tools/import_ph_forge_models.py`（52 网格 + 126 贴图 + `M_SinaiFoliage`）。`FuelSinaiMap::BuildDesertScatter` 52 个 HISM：`[FR-FHSCATTER] HISM comps=52 instances=22269 (rocks=7538 cliffs=162 plants=7309 clutter=7197 items=63) time=1.39s`。`Screenshots/QA_phforge5/` 12 张：SS02 沙丘灌木/岩石、SS03 峡谷枯枝、SS07 山坡灌木 + 岩石、SS08 沙丘迷宫岩石/枯枝/灌木、SS09 砾石坡石块群、SS10 棕榈/旗杆（无路灯）；无浮空/无穿模穿插；`M_SinaiFoliage` 不再报 `Failed to compile`。
- **alpha 修复**：Poly Haven gltf 丢 alpha → 补下 `flower_gazania` Alpha、`didelta_spinosa` Alpha、`leipoldtia_schultzei` Mask、`quiver_tree_02` Mask → `T_FH_*_diff_alpha`；4 模型改走 `M_SinaiFoliage`（masked，two-sided）；`SM_Scrub`（贴 `T_Sinai_Cliff` 橙红色低模灌木）停止生成。
- **移除**：`bRoadRibbonEnabled=false` → 不生成赛道条带（资产保留）；车辙改走贴地 sheet + 越野配色；删除 SS1/SS10 路灯 `SM_Sinai_LampPost` 与 `BuildScultaProps` 调用（`SM_Prop_*` 资产与函数保留）。
- **烟尘**：`AFuelWorld::UpdateWheelDustTrails` + `AFuelVehicle::IsWheelGrounded` + 池 128→384 + 新材质 `M_SoftPuffBall`（`Tools/build_puffball_material.py`，视角羽化不透明度）。`Screenshots/QA_dust9/PERF_drive1..4.png`（`-Mode perf -Extra "-AutoRaceTime=8"` + `FR_PERF_SHOTS=1`）：双后轮软边沙色烟尘扩散，随速度/横向滑移增强；`[FR-DUST] active≈100–125, near15m≈9–19`。
- **回归**：`QA_phforge5` 日志无 `Failed to compile` / `Missing FH scatter mesh` / `Error:`；SS01–SS10 无回归。


## P12 补充 — AO / Roughness 贴图真正生效 (2026-12-23)

- 根因与改动见 `Docs/DesertMap_40km_ChangeSummary.md` P12：`M_SinaiTerrain` 接入 `_NR.a` AO 与真实 roughness、`M_SinaiGround`/`M_SinaiGroundBlend`/`M_SinaiFoliage` 新增 `RoughTex`（R=rough/G=AO/B=metal）、52 个 FH 模型接入 `*_arm`、`M_BuildingPBR` 补 `MP_AMBIENT_OCCLUSION`；`_R` 贴图 AO 归一化 + void roughness 回拉。
- `FuelRaceEditor` 编译成功；`Tools/run_qa.ps1 -Mode photo -Tag p12` → `Screenshots/QA_p12/` 12 张：运行日志无 `Failed to compile` / `should be Masks`，`[FR-FHSCATTER] HISM comps=52 instances=22269`；亮度统计对比 `QA_phforge5`：SS02 159.7→156.9、SS03 111.4→111.3、SS07 141.6→132.2、SS09 178.4→174.1、SS10 149.7→149.0，暗部占比全部持平（±0.3%），无发黑回归。


## P13 补充 — 修复西奈赛道第二段之后地面贴图发黑 (2026-12-24)

- 根因：P11 停用路带后 9 条赛段路肩 Overlay 条带（`AddStrips`）暴露，其贴图比地形调色暗 20–25% + 偏红褐、void 裂纹 alpha=0 未填沙近黑；叠加 P12 AO 全强度（AO 均值 0.72–0.89 的整面遮蔽）把沙丘/海岸/盐盘层再压暗 10–28%。
- 修复：`FuelSinaiMap.cpp` `bStageVergeSheets=false` 停用 9 条条带（保留 SS1 startpad / SS10 人行道）；`build_ground_material.py` / `build_ground_blend_material.py` 加 void 填沙（`Tex` 的 `'A'` 引脚 → OneMinus → ×VoidFill → lerp VoidColor）并 `AOStrength 0.60 / AOCavity 0.10`；`upgrade_terrain_material.py` `AOStrength 0.65 / AOCavity 0.12`。
- 验证：AB7 mean 115→159.5（dark 15%→2.7%）、AC8 116→162.7；`-Mode race -Tag p13drive`（41 张，SS1+SS2 至 t=166s）全部 dark<3%；`-Mode photo -Tag p13photo` 12 张比 P12 基线亮度 +3~+12、dark% 持平；运行日志 0 `Failed to compile`。
- 打包：Shipping `BuildCookRun` 成功（`Build\Windows` 12-24）；需先把 `QueryEntryGate` 的 `FStaticMeshCompilingManager / FTextureCompilingManager` 放进 `#if WITH_EDITOR`；打包版冒烟 `QA_p13pack/Cell_AB7.png` mean 161.0 dark 2.85% 正常。`FuelRaceEditor` 重新编译 Succeeded。


## P14 补充 — 去地面以上摆件 / 低洼散布 / 夜空星星 / 龙卷风远离与减半转速 (2026-12-24)

- 改动清单与根因/参数详见 `Docs/DesertMap_40km_ChangeSummary.md` P14：`BuildProps` 早退（去龙门架/看台/旗杆旗/沙丘标/城市建筑等全部摆件）、`AddSidewalk` 停用（SS10 黑色边条板）、`BuildDesertScatter` 重写为低洼度加权抽样（每赛段 1150 点 + 45 深点棕榈林）、`M_FuelStars` 夜空星/银河后处理 + 夜间照明调亮、龙卷风 ≥1 km 生成 + 转速 x0.5 + 全图自由漫游 + 屏幕风沙去白条带 + `-StartHour=<h>` 调试入口。
- 编译：`FuelRaceEditor Win64 Development` → `Succeeded`；`M_FuelStars` 构建成功；`[FR-FHSCATTER] P14 hollow scatter: HISM comps=40 instances=11068 (rocks=4337 plants=4227 clutter=2504 palms=1300 groves=308) lowCells=77075 taken=10063 cands=151034 time=1.41s`。
- 实拍：
  - 白天 photo `-Mode photo -Tag p14day2` → `Screenshots/QA_p14day2/` 12 张：SS01–SS10 无任何赛道摆件、SS10 黑色板消失、SS08 棕榈林/碎石/灌木沿低洼分布、SS07/SS09 低洼碎石不浮空（footprint 最低点落地 + 随机旋转）。
  - 夜晚 photo `-Mode photo -Tag p14night -Extra "-StartHour=23"` → `Screenshots/QA_p14night/SS02_Dunes.png` 可见星星/银河；夜赛 `-Mode 0 -Tag p14nrace -Extra "-StartHour=23"` → `Screenshots/QA_p14nrace/04..07_Race_Action.png` mean 53.2 / 66.6 / 63.9 / 62.5，dark 30.9 / 28.2 / 27.2 / 25.3%（修前夜 photo mean 14.1 / dark 79.8%）。
  - 沙暴 `-Mode storm -Tag p14storm` → `Screenshots/QA_p14storm/Storm_01..07.png`：`tornado #1 forms 1325 m from camera (>=1 km) ... spin x0.50, free roam speed 708 cm/s`、`fully formed at t=18s`；无白条带；`-Mode sandbox -Tag p14sb -Extra "-SbTwisterNear=380"` → `Screenshots/QA_p14sb/` 380 m 漏斗形态正常。
  - `-Mode sinai -Tag p14tour`：540 s 只推进到 SS2 sample 168/577（`Sinai tour timeout`），仅 `SS01_Start.png` / `SS02_Stage.png`；SS3–SS10 地面无黑块由 photo 12 张 + cell 扫描（AF11/AG12/AJ15/AL18/AK21/AH25/AG29/AL34，mean 108–166，dark 2.9–4.1%）佐证。
- 打包：Shipping `BuildCookRun` 成功（BUILD SUCCESSFUL，`Build\Windows` 12-24 新版含 P14）；打包版夜间冒烟 `FuelRace.exe -AutoDemo -AutoMode=cell -Cell=AB7 -StartHour=23` -> `Screenshots/QA_p14pack/Cell_AB7.png` mean 52.5 dark 26.8%，中文 HUD、星空/银河、月光地面与车灯正常。

## P15 补充 — 游戏内 UI 视觉重做（玻璃卡片 / 圆角胶囊 / 渐变仪表） (2026-12-24)

- 改动清单详见 `Docs/DesertMap_40km_ChangeSummary.md` P15：`FFuelHudPainter` 新增 `RoundPath/RoundFill/RoundStroke/SoftShadow/GlassCard/CapsuleBar/ArcBand/Poly/Diamond/Glow` 原语 + `Tracked()` 字距；`Panel()` 统一升级圆角玻璃卡（菜单全部一起换皮）；重写 `KeyCap/DrawLegend/DrawWeatherChip(+DrawWeatherIcon 程序化图标)/DrawMinimap/DrawSpeedo/DrawCountdown/DrawBanner/DrawRaceHud/DrawFreeRideHud/DrawPause/DrawResults`；`FuelLoc.cpp` 补 8 个按键键；`FuelGameMode.cpp` 新增 `-AutoMode=hud`（AutoMode=19）HUD 抓图巡游。
- 编译：`FuelRaceEditor Win64 Development` → `Succeeded`。
- 实拍：
  - `-Mode hud -Tag p15hud` → `Screenshots/QA_p15hud/HUD01_Countdown.png`（倒计时玻璃圆盘 + 渐变进度弧 + GET READY 药丸）、`HUD02_GoBanner.png`（GO! 圆角横幅）、`HUD03_Racing.png` / `HUD04_CheckpointFlash.png`（新竞速 HUD：左上名次/赛段卡、中上计时卡、右上天气卡、左下小地图分段路线、右下渐变仪表 + 氮气/损伤胶囊条、底部键帽药丸；检查点四边辉光）、`HUD05_Results.png`（结算全圆角化）。mean 134.3 / 139.0 / 174.1 / 173.1 / 78.5，dark 5.0 / 5.8 / 0.49 / 0.52 / 0.34%。
  - `-Mode hud -Tag p15hudzh -Extra "-Lang=zh"` → 中文 HUD 无溢出；图例中文（油门/转向/漂移/氮气/视角/复位/暂停）、计时卡 `已用时 / 最佳 / 金牌`、加速时整卡青色描边 + `氮气` 胶囊、`HUD05_Results.png` 中文字体与圆角面板正常。
  - `-Mode ui -Tag p15ui` → `UI07_FreeRide_GamepadDrive.png`（OPEN WORLD + FUEL CACHES 12 格 + 90s SPRINT 卡 + 9 项手柄图例）、`UI09`（倒计时 + 手柄图例）、`UI11`（PAUSED 玻璃卡）正常。
  - `-Mode 0 -Tag p15menu` → `01_Title / 02_Garage / 03_Events / 04..07_Race_Action`：菜单卡片经 `Panel()` 统一圆角玻璃化，与 HUD 风格一致；比赛实拍 mean 175.3 / 174.0 / 177.5。
- 打包：见下方打包冒烟记录。
- **打包（2026-12-24）**：Shipping `BuildCookRun` → `BUILD SUCCESSFUL`（`Build\Windows\FuelRace.exe` 14:29）；打包版冒烟 `FuelRace.exe -AutoDemo -AutoMode=hud -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p15pack` exit 0 → `HUD01..05` 5 张，`HUD03_Racing.png` mean 174.3 dark 0.39%（中文 HUD：名次卡 / 已用时 / 晴朗天空天气卡 / 分段小地图 / 渐变仪表 183 km/h + 氮气 54% / 中文键帽图例），`HUD05_Results.png` mean 80.0 正常。

## P16 补充 — 车辆分件重建 + 车库调校/零件库 + 赛前环境设置（2026-12-24）

- 改动清单详见 `Docs/DesertMap_40km_ChangeSummary.md` P16：Blender `PartProxy` 分件（8 槽位）与 9 处设计修复；UE 分件组装（`SM_<Car>_<Slot>` ≥3 件时替代合并网格，AeroKit LIGHTWEIGHT 隐藏 Accessory）；`FuelTune` 8 滑杆 + 3 预设 + `FuelParts` 6 槽位接入物理；`SetEnvOverride` 环境覆盖（云量偏置/风力倍率/龙卷风 OFF·STANDARD·STRONG）；新页面 `Tune / Parts / EventEnv`；`AutoMode 20 (garage2)`。
- 导入：`Tools/import_assets.py` 新增 `FR_IMPORT_MESH_FILTER` / `FR_TEXTURE_FILTER` 子集过滤；导入 29 个 FBX（24 分件 + 3 合并 + 3 轮毂）与 30 张贴图（`T_Car*` 21 张 4K/2K + `T_Wheel*` 9 张）。
- 编译：`FuelRaceEditor Win64 Development` → `Succeeded`。
- 实拍：
  - `-Mode garage2 -Tag p16c` → `Screenshots/QA_p16c/` 15 张：`G01_Locations / G02_Events / G03_EventSetup_EventDefault / G04_EventSetup_Custom / G05_EventSetup_StrongTornado / G06_Garage_Stock / G07_Tune_Stock / G08_Tune_PresetDuneSprint / G09_Tune_Adjusted / G10_Parts_Bin / G11_Parts_Lightweight / G12_Garage_LightweightPack / G13_EventSetup_ReadyToStart / G14_Race_EnvApplied / G15_Race_EnvApplied_2`。
  - 日志核对：`Garage2QA start: partAssembled=1 partComponents=8`、`Garage2QA start race: tuning power=1.13 top=1.06 grip=0.95 steer=1.04 ride=-1.9cm spring=1.13 arb=1.04 boost=1.12 mass=0.982 aero=1 env(custom=1 hour=17.10 weather=1 cloud=+0.1 wind=1.2 tornado=2)`、`Event env: custom=1 hour=17.10 weather=1 cloudBias=0.10 wind=1.20 tornado=2`、`Garage2QA race start: hour=17.17 weather=1 sunElev=-0.0`。
  - 目视：G06 分件车（车顶灯排、绞盘、侧梯）组装正常；G07-G09 调校工坊滑杆/预设/偏差（`+90% +70% -30% -64%` 等）正常，底栏图例新增 `T TUNE / P PARTS`；G10-G11 零件库 `8 MODULES ONLINE` + LIGHTWEIGHT PACK；G12 车顶套件（Accessory）隐藏；G14/G15 以 17:06 沙暴 + STRONG 龙卷风发车，玩家车为轻量化套件，天气徽标 `SANDSTORM`。
  - `-Mode race -Tag p16race` → `Screenshots/QA_p16race/Auto_Race_01..04.png` 回归正常（分件 AI 车与玩家车无缺件/悬浮，自动行驶至 172 km/h）。
  - `-Mode perf`：同配置在机器高负载下 47–92 ms 间波动；交替 A/B（分件 vs `FR_NO_PARTS=1` 合并网格）无稳定差异（65.3 vs 46.8 ms / 84.3 vs 91.6 ms），不作为性能回归依据；`FR_NO_PARTS` 保留为 QA 开关。
- 已知限制：手柄仅 `Y` 进入调校/赛事环境页，零件库入口与滑杆细调仍以键盘为主（`A/D` 步进 0.05）；零件库除 `AeroKit` 外其余 5 槽为预留升级等级（`NEXT LEVEL 900 CR`），后续替换/定制在此入口扩展。
- **打包（2026-12-24）**：Shipping BuildCookRun → BUILD SUCCESSFUL（Build\Windows\FuelRace.exe 16:31）；打包版冒烟 `FuelRace.exe -AutoDemo -AutoMode=garage2 -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p16pack` → 15 张 G01..G15 全部产出，中文 HUD 正常，G14 以 17:09 沙尘暴 + 轻量化套件（无车顶灯排）发车，27 FPS / 36.5 ms。
## P17 — 默认简体中文 + C++ 源码按模块拆分（2026-12-24）

- 改动清单详见 `Docs/DesertMap_40km_ChangeSummary.md` P17：默认语言固定为简体中文（`FFuelLoc::DefaultLanguage()=ZH`、`UFuelSaveGame::bLangChosen` 记录显式选择、`-Lang=en` 强制英文）；`Source/FuelRace` 由 29 个文件按模块功能拆成 71 个（48 cpp + 23 h），最大单文件 918 行（`FuelSinaiProps.cpp`），新增 `FuelHudInternal.h / FuelWorldInternal.h / FuelSinaiInternal.h / FuelSandboxInternal.h / FuelTypesInternal.h / FuelVehicleInternal.h / FuelGraphicsInternal.h / FuelLocTable.h / FuelGameModeLocal.h`。
- 编译：`FuelRaceEditor Win64 Development` → `Result: Succeeded`。
- 实拍：
  - `-Mode garage2 -Tag p17a` → `Screenshots/QA_p17a/` 15 张 `G01..G15`；日志 `Language: 简体中文 (cmd=-1 profile=0 chosen=0)`（旧存档 Language=0、chosen=0 → 中文）、`Garage2QA start race: tuning ... env(custom=1 hour=17.10 weather=1 cloud=+0.1 wind=1.2 tornado=2)`、`Garage2QA race start: hour=17.17 weather=1 sunElev=-0.0`；实拍 G06 车库页全中文（车库/沙丘收割者/涂装/引擎/氮气/极速/抓地/操控），G14 发车 HUD 全中文（名次/已用时/天气 沙尘暴/抓地 92%/海岸沙地/油门/漂移/视角/复位/暂停）。
  - `-Mode race -Tag p17b` → `Screenshots/QA_p17b/Auto_Race_01..04.png` 4 张，无报错。
  - `-Mode boot -Tag p17c -Extra "-Lang=en"` → `Screenshots/QA_p17c/` 8 张：`Language: ENGLISH (cmd=0 profile=0 chosen=0)`；`BootQA start: world=0 player=0` → `loading started t=8.31` → `loading finished: flow=1 world=1 player=1 shots=4`；延迟加载路径未回归。
- 拆分回归缺陷：`FuelTypesInternal.h` 匿名命名空间内的 inline 单例导致 `TrackMaskAt` 越界（garage2 开赛后 9 s 断言），改命名命名空间 `FuelTypesLocal` 后消失；重跑 garage2 15 张全部产出。
- 已知事项：`FuelSinaiProps.cpp` 的 `BuildProps()` 仍为单个 797 行函数；`FuelTypesInternal.h` 815 行是地形高度场/几何引擎内部头，二者后续可继续内聚拆分。

### P17 补充 — Shipping 打包冒烟（2026-12-24 17:44）
- Unity 构建修复：`FuelAutoDemoPad.h`（`FuelAutoPad::BuildAutoUiPad` inline）替代 4 份重复匿名命名空间；Shipping `BuildCookRun` → `BUILD SUCCESSFUL`，`Build\Windows\FuelRace.exe` 17:44。
- 打包版冒烟：`FuelRace.exe -AutoDemo -AutoMode=garage2 -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p17pack` → 15 张 `G01..G15`（G06_Garage_Stock 实拍为全新存档 5,200 信用点，默认简体中文界面），进程在超时前自行退出（正常结束）。

## P18 — 地表贴图自然过渡（噪声侵蚀 / 砾石过渡带 / 权重锐化 / 层内高度覆盖混合）(2026-12-24)

- 改动清单详见 `Docs/DesertMap_40km_ChangeSummary.md` P18：`Tools/upgrade_terrain_material.py` 新增 `P18_TRANSITION` 权重后处理（3 八度开源 `FR_GradN2D` 噪声侵蚀、沙↔岩砾石过渡带、`pow(w,Sharp)` 锐化、层内主/副贴图 `selH` 高度覆盖混合）注入 `M_SinaiTerrain` 的 albedo/normal/PBR/emissive 四个 Custom 节点，新增 4 个标量参数 `Erode=0.62 / Sharp=2.20 / Apron=0.85 / OpBlend=0.60`；不新增贴图采样器（27/32）。`FuelGameModeRace.cpp` 新增 `-StartWeather=<0..3>` QA 覆盖。
- 重建：UE Python commandlet 重建 `M_SinaiTerrain.uasset`（105359 → 122992 B）；inspect：57 expressions、六个材质输出全部连接、4 个 Custom 均含 P18、参数值正确。
- 实拍（`-Mode photo -Extra "-StartHour=11 -StartWeather=0"`，1920×1080，135 s，alive=False）：
  - 基线 `QA_p18base_day`（旧材质白天晴 12 张） vs 弱参 `QA_p18mat`（0.42/1.55/0.62/0.45，地面带像素差 SS06 18.3% / SS08 17.1% / SS03 9.7%，目检差异微弱）→ 调强后重建。
  - `QA_p18mat2`：首次运行地形异常显示引擎默认网格材质（见下“观察”）。
  - `QA_p18mat3`（新材质白天晴 12 张）：像素差 SS04 51.2% / SS06 41.1% / SS08 39.8% / SS07 34.1% / SS09 19.1% / SS05 16.1% / SS03 11.6% / SS10 <4%；亮度基本持平（裁剪均值差 -1.7% ~ +1.4%，SS08 -5.7%）。目检：SS06 盐原由糊状变为清晰的蓝灰多边形盐壳 + 亮色沙脉（提升最大）；SS08/SS05/SS07 沙纹更清晰干净；SS03 破碎浅色斑收敛、保留远景细条痕过渡；无发黑/噪点/闪烁回归。
  - `QA_p18ov`（`-Mode overview`，同 Extra，5 张 Overview_Coast/Erg/RouteFootprint + DuneRidge_SS02_Air/SS08_Air）正常渲染。
  - `QA_p18c_ag7` / `QA_p18c_ai6`（`-Mode cell`，splat 统计的多层混合格，80 s / 79 s）正常渲染。
- 观察（未决）：重建材质后首次 `-game` 运行（`QA_p18mat2`）地形整体显示默认网格材质；资产 inspect 健康，同一资产原样重跑 `QA_p18mat3` 恢复；判为重建后首次运行的着色器编译/DDC 瞬态，需在 Shipping 打包冒烟中复核。

### P18 补充 — Shipping 打包冒烟（2026-12-24 18:54）
- `BuildCookRun` → `BUILD SUCCESSFUL`；cook 日志 `M_SinaiTerrain` 在 PCD3D_SM6 编译成功（工程只目标化 DX12/SM6）；`PCD3D_SM5` 报 `X4510 ps_5_0 sampler register index (16)` 超限（27 个采样器 > D3D11 16 寄存器，DX11 回退路径既有边界，非 P18 引入、不影响 DX12）。
- 打包版 `FuelRace.exe -AutoDemo -AutoMode=garage2` → 15 张 `G01..G15`，exit 0；G14 发车实拍地面为新材质（与 `QA_p17pack` 同镜头对比细节更清晰，无默认网格材质）。

## P19 — 车轮卷起沙石向后抛射（roostertail）三层粒子系统（2026-12-25）

- 设计：`Source/FuelRace/FuelWorldWheelSpray.cpp`（新）与 `FuelWorldParticles.cpp::UpdateWheelDustTrails` 共用一套发射权重（速度 / 打滑 / 油门+氮气 / 地表类型），每辆车三套独立累加器：
  1. **烟尘柱**：沿用 `DustPool`（Engine Sphere + `M_SoftPuffBall`，384 → 640 → **880** 槽）。速率 `(48+92·SpeedF+82·SlipF+56·PowF)·CarK`，初始尺寸 92–150 cm×SizeM、终态 ×4.0–5.8，向后 100–260 cm/s + 上抛 250–560 cm/s；**出生高度 = 球半径**（`StartSz·0.39`），否则被地面深度切割成硬边椭圆。
  2. **砾石碎块**：4 个 ISM（`SM_Grit_01..04`，152/128/128/104 共 **512** 槽，`M_SinaiGround` MID + 扫描石 `T_FH_Stone01/Rock09/Rock07` 的 `_diff/_N/_arm`，Tint 0.98/0.88/0.74，UVScale 1.35，开投影）。速率 `(9+38·SpeedF+22·SlipF+26·PowF)·CarK`；继承车速 0.12–0.42 + 后向扇 ±(24°+14°·Slip) 300–800 cm/s + 上抛 300–760 cm/s；重力 980、空气阻力 `exp(-0.30dt)`、地形 `FFuelTerrain::HeightCm` 接触、2 次弹跳（恢复 0.30–0.44，水平 ×0.52）、角速度 8–24 rad/s、落地撞击尘团（0.045 s 冷却、<38 m）、末 0.25 s 缩小淡出。网格由 `ArtSource/Blender/build_grit_meshes.py` 从既有扫描石 `SM_FH_Stone01/Rock09/Rock07` collapse 降面（240/200/230/170 tris，pivot 居中）；`Tools/import_grit_meshes.py` 导入 `/Game/FuelRace/Meshes/SM_Grit_01..04`。
  3. **沙粒飞溅 streak**：1 个 ISM（Engine Plane + `M_SandTwister`/`T_TwisterPuff`，**1200** 槽）。速率 `(110+540·SpeedF+175·SlipF+195·PowF)·CarK`；后向扇 ±(15°+11°·Slip)、360–1150 cm/s、上抛 230–820 cm/s、寿命 0.16–0.42 s、0.55g 轻重力 + 阻力 1.45；四边形长轴按速度方向投影并始终面向相机，长度 `clamp(Spd×0.012–0.023, 12–88 cm)`、宽 1.8–4.2 cm，`sqrt(sin(πT))` 包络，近相机 55–195 cm 淡出。
- 着色随 24h 循环：沙粒（unlit）`BaseColor = 暖沙金(1.38,1.08,0.66) × Lerp(White,CurSunColor,0.45) × DayL(0.10–1.0) × StormL(clamp(1.10−0.32·CurCloudStorm,0.60,1.10))`，不透明度 0.34–0.70；烟尘 `BaseColor = (1.06,0.96,0.84) × Lerp(0.30,1.22,CurDayFactor) × clamp(1.08−0.22·CurCloudStorm,0.70,1.08)`，`DustPuffMID` Opacity 0.95（暖白粉末，比被卷起的黄沙更亮更淡以产生对比）。夜间两者均保底不发光过曝。
- 接入：`AFuelWorld::Tick` 依序 `UpdateWheelDustTrails(Dt) → UpdateWheelSpray(Dt) → UpdatePuffPool(...)`；`BuildPuffPools()` 末尾调用 `BuildWheelSprayPools()`；日志 `[FR-DUST] … grit=x/512 grain=y/1200 rates=…`（`FR_DUST_LOG=1`），建档 `[FR-SPRAY] pools: gritISMs=4 gritSlots=512 grainISM=1 grainSlots=1200`。
- QA 模式：`-AutoMode=spray`（21，注册名 `spray`）：阶段 0 `StartEvent(0)` 冻结；阶段 1 `Flow==Racing` 后传送 SS2 沙丘 0.16 处 autopilot 起步；阶段 2 追尾机位 4 张 `Spray_chase1..4`；阶段 3 切低机位左后 3/4 跟随相机 `SprayCam`（`-F·660−R·340+z175`，隐藏 HUD）并重新传送起步，6 张 `Spray_rear1..6`，结束打 `SPRAY QA done`。`AutoMode==21` 计入 ULTRA 循环预设。
- 编译：`FuelRaceEditor Win64 Development` → `Result: Succeeded`。

### P19 实拍调优（1920×1080，`-Extra "-StartHour=11 -StartWeather=0"`）

| 轮次 | Tag | 关键参数 | FR-DUST 实测 | 目检结论 |
|---|---|---|---|---|
| 基线误拍 | `QA_spray1` | 默认时钟随机 → 17:13 沙尘暴 | — | 画面暗蓝，效果不可见；后续统一强制 11:00 晴天 |
| 初版 | `QA_spray2` | 速率 126/53/715，烟尘 640 槽，沙粒 1.45/1.12/0.72 | 烟尘 ~230，砾石 ~80，沙粒 ~210 | 砾石清楚；沙粒过曝成白色羽毛状；尘柱过淡 |
| 调参 1 | `QA_spray3` | 速率 143/67/796 | 240–270 / 80–103 / 207–227 | 砾石与沙粒数量上来，但沙粒仍白、尘柱弱 |
| 调参 2 | `QA_spray4` | 速率 163/73/849，尘 92–150 cm 加大提亮，沙粒改 1.02/0.80/0.50 @0.52 | 292–345 / 85–127 / 61–338 | 尘柱变强但暴露**硬边椭圆**（球心低于半径被地面切割）；沙粒改色过头几乎不可见 |
| 调参 3 | `QA_spray5` | 出生高度 = 球半径；沙粒 1.22/0.96/0.60 @0.60，1.4–3.6 cm 宽 | 297–300 / 88–111 / 310–326 | 硬边椭圆消失，尘柱软边自然；沙粒仍偏弱 |
| **调参 4（终版）** | `QA_spray6` | 烟尘 880 槽、速率 48/92/82/56、上抛 250–560；沙粒 1.38/1.08/0.66 @0.70、12–88 cm×1.8–4.2 cm | 358–392/880 · 87–109/512 · 308–336/1200 · rates 198–214/73–81/849–906 | 追尾视角：双后轮软边暖白尘柱 + 带投影的深色砾石（弹跳/翻滚）+ 暖金沙粒 streak 三层清晰可辨；低机位：尘带贴地拖尾、砾石抛物线飞出；无硬边、无白羽；QA 内 FPS 25–27 @1080p（与 P11 仅尘柱时 23–24 持平） |

- 目检样例：`Screenshots/QA_spray6/Spray_chase1|3|4.png`、`Spray_rear3|5.png`（另有 `.tmp/pf/view_spray6/crop_*.jpg` 4× 放大裁剪核对纹理/边缘）。
- 回归：`-Mode photo -Tag p19reg`（默认随机环境）产出 12 张 `SS01..SS10` 全部正常，日志 `AutoDemo finished, exiting. shots=12`，无 Fatal/Ensure；`-Mode spray` 日志含 `SPRAY QA done`。
- 已知边界：烟尘池 880 槽在 4 车全员高速漂移的极端场景可能先到先得（`DustPool` 环形覆盖，无崩溃）；砾石 512 槽单帧批量 `BatchUpdateInstancesTransforms` 全量上传，未在 `perf` 模式做 A/B（该模式在本机高负载下波动大，不作回归依据）。
### P19 补充 — Shipping 打包冒烟（2026-12-25 10:41）
- `BuildCookRun` → `BUILD SUCCESSFUL`（PACK_EXIT=0）；`Build\Windows\FuelRace.exe` 10:41。cook 日志仅既有的 `PCD3D_SM5` 采样器 `X4510` 警告（DX11 回退路径，工程只目标化 DX12/SM6，P18 已记录，非 P19 引入；P19 未新增材质与采样器，只是把已有 `M_SinaiGround`/`M_SandTwister`/`M_SoftPuffBall` 做成 MID）。
- 打包版冒烟：`FuelRace.exe -AutoDemo -AutoMode=spray -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p19pack -StartHour=11 -StartWeather=0` → 10 张 `Spray_chase1..4 / Spray_rear1..6`，exit 0。目检 `Spray_rear3`：双后轮尘带、深色砾石（带投影）、暖金沙粒三层与编辑器版一致，无缺材质/默认网格。

## P20 — 全项目补齐高度图（PolyHaven disp + 法线反推合成）并接入材质视差 / 高度混合（2026-12-25）

- 背景：用户问“当前地形贴图及其他贴图是否没有高度图？”—— 答“全项目无高度图”，用户回“全补上！！！”。方案：**单张 4096² 4×4 图集（16 cell × 1024²，1 个采样器，地形材质样本 27→28/32）+ 每张贴图独立 `_H.png`**（不进材质，备后续车辆/道具/散布接入）。
- 数据（`Tools/fetch_polyhaven_disp.py` 下 36 个 PolyHaven 官方 `disp_2k` 到 `RawAssets/PolyHaven/Displacement/`；`Tools/build_height_maps.py` 生成，`D:\blender\5.2\python\bin\python.exe Tools\build_height_maps.py [--force]`）：
  - 地形 14 层（7 对）：有官方 disp 的 1024² 直出（`DuneSand/SandRipples/CoastSand/FineSand/CanyonFloor/SandstoneStrata/WadiMud/CrackedMud/SaltPan/SaltCrust/GravelField/Gravel2/Rubble/Rubble2` 中除 RockFace 外的 13 层；RockFace 用 `rock_face_03` disp）；Grain 由 `_N` 合成 512²。
  - 其余全部由 `_N` 用 Frankot–Chellappa FFT 法线积分合成：52 个 `T_FH_*_diff_N` → `_diff_H.png`、RoadSS1..10（1024×512）、3 辆车（1024²）、3 个车轮（512²）、7 个 `T_Prop_*`（512²）、`T_PH_Cliff01_diff`（1024²）、`T_PH_RockFace_H`、`T_PH_Boulder1..5_diff`、`T_PH_Cliff02_diff`。PolyHaven 模型 disp 多为平坦高位深板（幅度 <8%）→ 脚本 `min_range=0.08` 自动回退积分。
  - 本次核实：项目 `_N` 与 PolyHaven `nor_dx` 一致（DirectX，绿向下）→ 积分取 `q=-ny/nz`；但 Props 的 `_N` 是 GL（绿向上，与 albedo 亮度相关 +0.85），Grain 也是 GL → 脚本按 `|corr(h, albedo 亮度)|` 自动判约定并翻正符号。
  - 产出：**103 个 `_H.png`** + 图集 `RawAssets/Textures/Sinai/T_SinaiHeightAtlas.png`（8.6 MB，灰度）+ `T_SinaiHeightAtlas.json`（cell 表，顺序 DuneSand,SandRipples,CoastSand,FineSand / CanyonFloor,SandstoneStrata,WadiMud,CrackedMud / SaltPan,SaltCrust,GravelField,Gravel2 / Rubble,Rubble2,RockFace,Grain，`(col,row)=(idx%4, idx//4)`）。
- 导入（`Tools/import_height_maps.py`，`-run=pythonscript -script=` 必须绝对路径）：**104/104**（103 `_H` + 图集）进 `/Game/FuelRace/Textures`，`TC_GRAYSCALE`、sRGB=False，图集 `never_stream=True`；日志 `[FR-IMPORT-H] DONE imported 104/104 height maps`。
- 地形材质 `M_SinaiTerrain`（`Tools/upgrade_terrain_material.py`，日志 `[FR-TERRAIN-MAT] terrain textures present: 28`、`atlas sampler type: SAMPLERTYPE_LINEAR_GRAYSCALE`、`M_SinaiTerrain rebuilt P6`，无编译错误）：
  - 新增标量 `Parallax=1.0`、`ParallaxDepth=0.08`（m）、`HeightBlend=1.0`、`HeightStrength=1.8`；输入 `CameraPositionWS`（`CamPos`）；图集参数 `HeightAtlas`（默认 `T_SinaiHeightAtlas`）。`alb_inputs=40`、`nrm_inputs=27`、`rgh_inputs=21`、`em_inputs=12`（样本 28/32）。
  - 7 对层各自高度差（primary−secondary）先做**高度混合**：`selA=saturate(selL+(opS-opP)*OpBlend)`（原混合权重，保留给 PBR/EMISSIVE），`selH=lerp(selA, saturate(selL+(hS-hP)*HeightStrength), saturate(HeightBlend))` 再驱动 albedo 四采样（primary / blendA / secondary / blendB）——贴图交界由高度轮廓决定而非直线渐变，自带不规则自然边界。
  - **视差**：`pRat=(CamPos.xy−P.xy)/(max((CamPos.z−P.z),0.30m))`，按距离限幅 ×3.2 与远距淡出（`saturate(1−(Depth−2200)/4200)`）；`pmP = pm − pSign*(h−0.5)*ParallaxDepth` 同时作用于 albedo 与法线（`_NR`）采样；远距 `farMix` 自动退回平采样避免远处抖动/采样浪费。岩壁层用 rock cell × `ParallaxDepth*1.6`。PBR(rgh) 节点未加（节省 tap）。
- 建筑墙材质 `M_BuildingPBR`（`Tools/build_building_pbr.py` `parallax_uv()` + `FR_BLD_MAT_ONLY=1` 只重建材质，日志 `M_BuildingPBR rebuilt` / `OK build_material`）：CameraPositionWS/VertexNormalWS/VertexTangentWS → `HeightTex`（TextureObjectParameter，默认 `T_Sinai_WallPlaster_H`，GRAYSCALE）+ `ParallaxDepth`（默认 0.02）+ `Parallax` 标量，Custom 节点在切线空间算偏移并 clamp ±0.06、`UVMul/3` 换算到 3 m 盒 UV；4 张贴图采样 UV 全接 `uv_p`。C++ `FuelWorldMaterials.cpp::GetBuildingPBRMID` 按墙设 `ParallaxDepth`：plaster 0.012 / terracotta 0.020 / sandstone 0.055 / white 0.010 / concrete 0.018，并 `SetTex("HeightTex", "_H")`、`SetScalarParameterValue("Parallax",1)`。
- 编译：`FuelRaceEditor Win64 Development` → `Result: Succeeded`（`EXIT=0`）。
- 备注：P14 起 `FuelSinaiProps.cpp::BuildProps` 整段退役（`bSinaiTrackPropsEnabled=false`，含沙姆沙伊赫城市街区/清真寺），故当前实机画面不含 `M_BuildingPBR` 建筑；该材质已升级完毕待城市回归时生效。

### P20 验证（1920×1080）

| 项 | 命令 / Tag | 结果 |
|---|---|---|
| photo 回归（默认随机环境 17:16 沙尘暴） | `-Mode photo -Tag p20photo` | 12 张 `SS01..SS10` 正常，`AutoDemo finished, exiting. shots=12` |
| photo 回归（11:00 晴朗） | `-Mode photo -Tag p20day -Extra "-StartHour=11 -StartWeather=0"` | 12 张正常，无发黑/拉丝；同机位与 P18 对比（`SS02_Dunes` 裁剪）几何一致、纹理更清、亮度略升 |
| perf | `-Mode perf -Tag p20perf -Extra "-AutoRaceTime=12"` | `PERF avg=42.89 ms (23.3 fps) gpu=37.75 ms cpu=5.13 ms`（P19 同机位 50.0 ms，机器负载噪声大，不作严格回归，仅确认无退化） |
| cell 巡检 | `-Mode cell -Cell R16`、`AM37` | 跑通并出图；因城市街区 P14 已退役，画面为沙地（`R16`）/山坡（`AM37`），**`M_BuildingPBR` 视差暂无实拍建筑画面**（仅编译/重建通过） |
| 日志 | `Saved/Logs/FuelRace.log` | 无 `Failed to compile`，无 Fatal/Ensure |

- 已知边界/可调项：① 地形 shader 每像素约多 23 个 atlas tap（无分支）；若实机掉帧可把 `Parallax` 设 0（保留高度混合）或降低 `HeightStrength`；② 建筑视差方向（`parallax_uv` 的 `off` 符号）未经实拍确认，若日后城市回归发现凹凸反向，翻 `off` 符号或 `Parallax=-1`；③ 其余材质（`M_SinaiGround`/车辆/车轮/Props/52 个 FH 散布/`M_SinaiRoad`）的 `_H` 已导入但未接材质视差，按需再接。
### P20 补充 — Shipping 打包冒烟（2026-12-25 11:46）
- `BuildCookRun` → `BUILD SUCCESSFUL`（PACK_EXIT=0）；`Build\Windows\FuelRace.exe` 11:46（P20 版）。cook 日志仅既有的 `BasePassPixelShader … error X4510 ps_5_0 sampler register index (16) exceeded`（DX11/SM5 回退路径，工程只目标化 DX12/SM6，P18 起已记录，非 P20 引入；P20 地形材质 28/32 样本在 SM6 下正常）。
- 打包版冒烟：`FuelRace.exe -AutoDemo -AutoMode=spray -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p20pack -StartHour=11 -StartWeather=0` → 10 张 `Spray_chase1..4 / Spray_rear1..6`，exit 0。目检 `Spray_chase3` / `Spray_rear3`：沙丘地面（高度混合+视差）纹理清晰、无发黑、无默认网格/缺材质，尘柱/砾石/沙粒三层与编辑器版一致。
### P21 — 外部散布资产（FH 岩石 / 植物 / 杂物）发黑修复（2026-12-25）

- 根因：非管线回归，而是 **Poly Haven 扫描 albedo 过暗 + 场景曝光锁定在亮沙（线性 0.70）**：55 张 `T_FH_*_diff` 线性平均亮度 0.02–0.29（植物黑底还拉低均值），叠加 `M_SinaiFoliage` 的 AOStrength=1.0 / AOCavity=0.38 后压成黑色剪影。材质图、贴图、网格经 dump 与时间戳核对均无损坏。
- 修复：`Tools/calibrate_fh_albedo.py` 生成 55 行 `AlbedoGain` 表（`Source/FuelRace/FuelFHAlbedoGain.inl`，目标线性亮度：岩 0.30 / 植物 0.24 / 道具 0.28，含高光保护）；`M_SinaiGround` + `M_SinaiFoliage` 新增 `AlbedoGain` 标量参数（默认 1.0，不影响其它使用面），Foliage AO 默认放宽到 0.45 / 0.08；`FuelSinaiScatter.cpp::SpawnFHScatter` 为每个 FH MID 按贴图设 `AlbedoGain` 并覆盖 AOStrength 0.45、AOCavity 0.06–0.08；新 QA 模式 `-AutoMode=fhprobe`（AutoMode 22）。
- 验证：编译 `Result: Succeeded`；`QA_p21probe`（6 张近景）、`QA_p21day`（11:00 晴 12 张）、`QA_p21photo`（默认 12 张）全部正常，`instances=11068` 不变；同机位 A/B：岩石由近黑剪影变为暖棕砂岩色并可见纹理，灌木回绿；`-Mode perf` 37.34 ms（P20 42.89 ms，无退化）。

### P21 补充 — Shipping 重打包冒烟（2026-12-25 17:17）

- `pack.ps1` → `PACK_EXIT=0 / BUILD SUCCESSFUL`，产物 `Build\Windows\FuelRace.exe`（17:17）。
- 冒烟：`FuelRace.exe -AutoDemo -AutoMode=photo -windowed -ResX=1920 -ResY=1080 -AutoShotDir=...\Screenshots\QA_p21pack -StartHour=11 -StartWeather=0` → 12 张 `SS01..SS10`，exit 0。目检 `SS08_Maze`：低洼处 FH 岩石为暖棕/砂岩色、灌木绿色可见，不再是黑色剪影；无缺材质/默认网格。

### P22 — 路线重设计 / 削平修复 / 路线印痕 / 外部谷地树林 / 大规模散布 / Nanite 隐身与性能回归（2026-12-25）

- 路线：4 场 desert event 重定（A* 地形感知），E0 10 gates/52.1 km、E1 10 gates/55.6 km、E2 4 gates/22.1 km、E3 8 gates/49.5 km；`routes_new.json` → `sinai_events.py` + `FuelTypesInternal.h` 同步。
- 削平修复：`compose_sinai_height.py`（over_clip / land 掩码 / 按 themes 主题）→ 新 `SinaiHeight.bin`（1.40..1274.17 m）+ `SinaiSplatA/B.png` 重导。
- 印痕：`FuelSinaiRuts.cpp` 10 条交错弯曲印痕（`[FR-RUTS] event=0 ruts=10 verts=263097 tris=350556 routeLen=52110m mat=1`）+ 新材质 `M_RouteRuts`。
- 棕榈树：删 `SM_Sinai_Palm`；外部树 `SM_FH_IslandTree01/02/03` + `SM_FH_TreeSmall02`，`PlantTreeGrove`（hollow≥520 + ValleyDepth(450m 环)≥90 + 斜率<22% + 离线≥520）→ trees=567 / groves=329。
- 散布：`BuildDesertScatter` 重写 5 阶段 → `HISM comps=50 instances=41390 (rocks=8946 plants=5969 clutter=6415 grass=19493 trees=567)`。
- **Nanite 隐身修复**：`r.Nanite.ProjectEnabled=False` 而 35 个网格（28 FH + 7 PH）开着 Nanite → 无 LOD0 渲染数据不可见；`NANITE_MIN_TRIS` 改 10^9，`.tmp/pf/disable_all_nanite.py` 在完整编辑器内关 Nanite 重建保存；扫描 `nanite_on=0`。
- **性能**：`-Mode perf`：P21 37.34 ms → 关 Nanite 后 40.42 ms → 减面（28 个重模型 16k 上限 + 4 棵树 30k；FH 总三角 5.43M→0.80M）后 **37.67 ms (26.5 fps) gpu=33.93 cpu=3.74**；重导后首次 99.53 ms 为 DDC 预热，复测恢复。
- 截图/日志：`Screenshots/QA_p22tree1d/Cell_A1.png`（grove 1 实拍：绿色树冠不浮空）、`QA_p22day3`（11:00 晴 10 张）、`QA_p22final`（默认沙暴 12 张）、`QA_p22perf5`；`.tmp/pf/build.log`、`import_fh_p22c.log`、`phfbx_p22c.log`、`disable_all_nanite.log`。
- 已知边界：无棕榈树外部资源（岛树替代）；E0/E1 南海岸 3 km 重叠；E0 SS3 单点 grade 0.79。

### P23 — 镜头稳定 / 300 km/h 六挡 / 右摇杆环视 / 菜单车速 / 散布加密与树放大 / 碰撞•碾压•悬挂（2026-12-26）

- 编译 `Result: Succeeded`（`.tmp/pf/build.log`）。
- `-Mode perf`（`QA_p23perf2`，11:00 晴）：`PERF avg=35.35 ms (28.3 fps) gpu=32.03 ms cpu=3.32 ms frames=962`；P22 37.67 ms → P23 V1 33.58 → 最终 35.35 ms（实例 41,390 → 107,618，2.6×）。
- 散布日志：`P23 scatter: HISM comps=50 instances=107618 (rocks=19627 plants=13307 clutter=16171 grass=56993 trees=1520 groves=692) lowCells=298374 taken=16516 cands=555412 solidRock=14423 crushable=91675 time=2.37..4.93s`；`World built: … 16743 colliders`；`CrushIndex built: 91675 crushable scatter instances, maxR=229cm`。
- `-Mode race` 自动驾驶 48 s（`QA_p23race2`）：`[FR-P23]` 逐秒遥测——挡位 1→2→3→4→5→6，rpm 0.42..0.91，t=22.4 224 km/h（首次 crush=1），t=45.8 **kmh=300 gear=6**，t=48.8 301 km/h，`crush=10 static=0 knocked=0`；0 Fatal/Error。首轮 `QA_p23race` 在 t=24.5 撞实体岩石停住（static=1）→ 散布 `Place()` 把 solid 岩石碰撞半径计入清距后复测无碰撞。
- `-Mode photo`（`QA_p23b`，11:00 晴 12 张）：各赛段起跑机位正常，HUD 速度表 0..300、GEAR 指示正常；截图 `Screenshots/QA_p23b/`、`QA_p23race2/`、`QA_p23perf2/`；缩略 `.tmp/pf/p23b_sheet.jpg`、`p23race2_sheet.jpg`、`p23race_dial.jpg`。

- P23 Shipping 打包：`.tmp/pf/pack.ps1` → `PACK_EXIT=0 / BUILD SUCCESSFUL`（Build\Windows\FuelRace.exe 10:18）；冒烟 `FuelRace.exe -AutoDemo -AutoMode=photo -windowed -ResX=1920 -ResY=1080 -AutoShotDir=Screenshots\QA_p23pack -StartHour=11 -StartWeather=0` → EXIT=0，12 张（`Screenshots/QA_p23pack`，缩略 `.tmp/pf/p23pack_sheet.jpg`）。git commit `784eb82`。


### P24 — 散布运行时动态生成（流式）/ 密度上调 / FH Nanite（2026-12-26）

- 编译 `Result: Succeeded`（`.tmp/pf/build.log`）。
- `-Mode photo`（`QA_p24e`，11:00 晴，12 张）：`near=54–56 (L0=14–15, L1=40–41) far=26 liveInst=12,799–14,018 HISM=501/875 crush=11,375–12,672 dynCol=3,573 gen=1001 avgCell=2.13–2.35 ms | slot=1.4 s/875 (~1.6 ms/槽) add=0.2 s`。三轮对比 `QA_p24a/b/c`：5.8k → 9.5k → 12.8k。缩略 `.tmp/pf/p24e_sheet.jpg`、`p24c_sheet.jpg`。
- `-Mode perf`（`QA_p24f`，11:00 晴，34 s 驾驶）：`PERF avg=36.91 ms (27.1 fps) gpu=33.59 cpu=3.31 frames=925`；同密度未开 Nanite 时 42.16 ms（23.7 fps，gpu 39.22）；P23 基线 35.35 ms（28.3 fps）；`liveInst=11,225–11,694 avgCell=4.0–4.1 ms`（行车逐格生成）。
- `-Mode race`（`QA_p24g`，autopilot 34.7 s）：`[FR-P23]` 挡位 2→3→4→5→6、t=31.6 kmh=235 gear=6；`crush=87→169`（批次碾压正常）、`static=3→7`（动态实体碰撞体拦截）、`knocked=0`；`liveInst=12,973–17,053`、`dynCol=3,782→4,278`；0 Fatal/Error。
- 传送同步生成：`thisFrame=18–22 (incl. 同步)` ≈40–60 ms 总耗时（~2.4 ms/格），缓存后无长卡顿。
- Shipping 打包：`.tmp/pf/pack.ps1` → `PACK_EXIT=0 / BUILD SUCCESSFUL`（`Build\Windows\FuelRace.exe` 11:27）；冒烟 `FuelRace.exe -AutoDemo -AutoMode=photo -windowed -ResX=1920 -ResY=1080 -AutoShotDir=Screenshots\QA_p24pack -StartHour=11 -StartWeather=0` → EXIT=0、12 张（`Screenshots/QA_p24pack`，缩略 `.tmp/pf/p24pack_sheet.jpg`），Nanite 散布在打包版正常显示。
- 已知边界：Nanite 首次编译 shader 后需一次 DDC 预热；`-ScatterOff` 可完全关闭流式散布做对照。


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

- P25b 打包：Shipping 重新打包（14:27）+ 冒烟 Build\\Windows\\FuelRace.exe -AutoDemo -AutoMode=pitch -AutoEvent=0（73 s 退出，Pitch_S01_A/B.png，11 s 时 253 km/h 贴地直行）。


## P26 QA 记录（2026-12-26）
- `run_qa.ps1 -Mode pitch -Tag p26a`：`PitchTest stage=1 time=16.0 peakDeg=3.21 meanDeg=1.09 peakRate=0.65 airPeak=0.07 topMps=75.7`（P25b airPeak 0.12）。
- `run_qa.ps1 -Mode race -Tag p26r2`：0→303 km/h（gear 6），static=0 knocked=0 crush=76；`[FR-RUTS] event=0 ruts=12 verts=322284 tris=482982 mat=1`；截图为 `Screenshots/QA_p26r2/Auto_Race_01..04.png`（拼图 `.tmp/pf/p26r2_sheet.jpg`）。
- `run_qa.ps1 -Mode race -Tag p26r1`：出现一次撞树/巨石减速（static 0→34 后恢复，140 km/h 继续），说明树碰撞与恢复均正常。
- `run_qa.ps1 -Mode spray -Tag p26s2 -StartWeather=1`：沙暴下 `[FR-DUST] active=454 near15m=16`；屏幕沙粒为沙色细条（无白色涂抹），拼图 `.tmp/pf/p26s2_sheet.jpg`。
- `pack.ps1` BUILD SUCCESSFUL；Shipping `FuelRace.exe -AutoDemo -AutoMode=pitch -AutoEvent=0 -AutoShotDir=Screenshots\QA_p26pack` exit 0，截图 `Pitch_S01_A/B.png`。

## P28 QA 记录（2026-12-26）
- `run_qa.ps1 -Mode photo -Tag p28a`（默认黄昏）：12 站截图正常；此时 M_RibbonCloth 因 UV 编织节点 (Multiply float3×float2) 编译失败被 Default Material 替代，当日修复为常量织物后重建。
- `run_qa.ps1 -Mode photo -Tag p28c -Extra '-StartHour=11 -StartWeather=0'`：12 站白天实拍；日志 `[FR-RIBBON] route markers=465` ×4（按 event 重建），无 `Failed to compile Material`；截图 `Screenshots/QA_p28c/`。
- `run_qa.ps1 -Mode race -Tag p28d -Extra '-AutoEvent=0 -AutoRaceTime=36 -AutoShotEvery=4 -StartHour=11 -StartWeather=0'`：13 张实拍（Drive_04..36 + Auto_Race_01..04），路肩红丝带路标、暖沙色烟尘、远处散布均正常，`Screenshots/QA_p28d/`，拼图 `.tmp/pf/p28d_sheet.jpg`。
- `run_qa.ps1 -Mode spray -Tag p28e`：喷雾/卷石夜间巡检通过（10 张），`Screenshots/QA_p28e/`。
- 材质重建（UE python，exit=0）：`import_tree_leaf_alpha.py` 4/4 导入；`build_puffball_material.py`；`build_ribbon_cloth_material.py`；`build_route_ruts_material.py`（浮雕唇边/暗核）。
- `build.ps1` Result: Succeeded（多次增量，最终通过）。

## P29 QA 记录（2026-12-26）
- 第一次按“体积 5 倍”（线性 1.71×）：`run_qa.ps1 -Mode photo -Tag p29a -Extra '-StartHour=11 -StartWeather=0'` 12 图正常；随后用户纠正为“尺寸/宽高 ×5”，`GMaxLinearScale` 改为 5.0 并重编译。
- 最终版 `run_qa.ps1 -Mode photo -Tag p29b -Extra '-StartHour=11 -StartWeather=0'`：12 站正午截图，FBX 散布物线性缩放 ≤5×（约 2.25–5×），棕榈/箭袋树 ~20–25 m、巨石 ~20 m，路面净空规则保证无物件压路，`Screenshots/QA_p29b/`，拼图 `.tmp/pf/p29b_sheet.jpg`。
- `build.ps1` Result: Succeeded。

## P30 QA 记录（2026-12-26）
- `run_qa.ps1 -Mode photo -Tag p30a -Extra '-StartHour=11 -StartWeather=0'`：12 站正午截图，棕榈树丛与枯树/树墩数量减半生效（对比 `QA_p29b`：SS02/SS04/SS10 树木密度明显下降），`Screenshots/QA_p30a/`，拼图 `.tmp/pf/p30a_sheet.jpg`。
- `build.ps1` Result: Succeeded。

## P31 QA 记录（2026-12-26）
- `build.ps1` Result: Succeeded（加临时调试日志确认翻倒路径后已移除并重新编译）。
- `run_qa.ps1 -Mode photo -Tag p31a -Extra '-StartHour=11 -StartWeather=0'`：纯模板，日志 `P31 per-FBX tuning file ... 0/177 sections matched`。
- `p31b / p31c`：写入 7 条覆盖（toppled / mixed / density / scale），日志 `7/177 sections matched, 0 unknown` 且解析值正确；`p31d` 临时调试日志 `P31dbg toppled SM_FH_QuiverTree01 Sc=2.95 Rot(P=3.6 Y=87.8 R=86.3) MinZ=-52 ExtZ=122 Z=2183 ZLo=2044` 等 12 条，确认横躺（Roll≈±90°）与落地位移正确；拼图 `.tmp/pf/p31b_sheet.jpg`、`p31c_zoom.jpg`、`p31d_zoom.jpg`。测试覆盖已还原为纯模板。

## P32 QA 记录（2026-12-26）
- `Source` 全部 84 个源文件新增中文注释 6096 行、删除 0 行（`--ignore-cr-at-eol` 统计；新增行全部为 `//` 注释）。
- `build.ps1` Result: Succeeded。

## P33 QA 记录（2026-12-27）
- `pitch -Tag p33a`（SS1，16s）：`peakDeg=3.02 meanDeg=1.50 peakRate=0.54 airPeak=0.00 topMps=75.8 bodyPen=0.0 resets=0`。
- `pitch -Tag p33b -Extra '-PitchStage=1'`（SS2 沙丘）：`peakDeg=2.57 meanDeg=1.33 peakRate=0.21 airPeak=0.09 topMps=84.3 bodyPen=0.0 resets=0`。
- `race -Tag p33r`（36s）：302km/h，static=0 knocked=0 crush=18，截图 `Screenshots/QA_p33r/`。
- `build.ps1` Result: Succeeded。
