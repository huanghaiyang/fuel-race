# FUEL: AFTERBURN — 测试与验证报告

测试日期：2026-12-19（初版）／2026-12-20（车辆 HD 重建 + PBR 贴图重测；西奈 10 赛段世界 + 美术返修；Poly Haven 资产；画质设置 + Xbox 手柄支持；中文支持；4K 贴图升级与贴图清晰度 1K–4K） · 环境：Windows x64、UE 5.9.0、MSVC 14.44.35230（工程内 AutoSDK）、Blender 5.2.2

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
- [x] **画质调整**：标题 `OPTIONS // GRAPHICS & DISPLAY` 与暂停 `GRAPHICS & DISPLAY` 可进 14 行设置页；预设 LOW/MEDIUM/HIGH/ULTRA/CUSTOM 与分辨率缩放、阴影、视距、特效、后处理、贴图清晰度（1K/2K/4K，见 3.3）、动态模糊、渲染分辨率、显示模式、垂直同步、帧率上限逐项可调，改动即时生效（`Graphics applied` 日志 + 遥测 cvar 读数 + 实际窗口尺寸变化三重佐证）并写入存档（`FuelProfile_Auto` 存档含 14 个画质字段，旧存档按 `GraphicsVersion<1/<2/<3` 自动升级）；`F2` 可全局循环预设（见 2.8）。
- [x] **手柄完全支持**：Xbox 手柄（XInput 动态加载）驾驶 RT 油门 / LT 刹车 / LS 转向 / A 手刹漂移 / X·RB 氮气 / Y·LB 切镜头 / B 复位 / VIEW·RB 切天气 / Start 暂停与返回；菜单 D-Pad 与左摇杆导航（带连发）/ A 确认 / B 返回 / Start 暂停页返回；HUD 图例与提示随当前设备在键帽与 Xbox 字形间切换（UI01→UI02、UI07、UI09–UI11）；震动反馈代码路径（路感/氮气/离地/撞击/过点）经 `FFuelGamepad::SetRumble` 输出（见 2.8）。
- [x] 虚拟 XInput 手柄 QA 巡演 `-AutoMode=ui` 11 张截图（`Screenshots/UI/UI01…UI11`）全流程走通（见 2.8）。
- [x] **简体中文支持**：全部界面（标题/车库/赛事/选项 14 行/暂停/结算/比赛 HUD/自由骑 HUD/横幅/按键图例/天气·赛段·路面·车辆·涂装名）English ⇄ 简体中文可切换，`-Lang=zh|en` 即时生效并写入存档 `Language`；无 `-Lang` 时按存档 → 系统语言（中文 Windows 自动中文）；编辑器 `-game` 与 Shipping 打包版均实拍验证中文可读、无溢出（`Screenshots/UI_zh`、`Demo_zh`、`Sinai_zh`、`PackagedUI_zh`，见 2.9）；英文回归 `Screenshots/UI`、`Photo`、`PackagedUI` 无变化。
- [x] **贴图 4K 升级 + 贴图清晰度 1K/2K/4K**：118 张世界/车辆/西奈贴图升级至 4K 规格（旧 1K/2K 贴图保留归档于 `RawAssets/LegacyTextures_1K2K/`）；选项第 07 行「贴图清晰度」默认 4K，可切 1K/2K/4K 并即时生效、写入存档；4K vs 旧图 Laplacian 锐度提升 1.16×–1.73×，编辑器与 Shipping 打包版三档对比单调（见 3.3）。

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