# FUEL: AFTERBURN — 测试与验证报告

测试日期：2026-12-19 · 环境：Windows x64、UE 5.9.0、MSVC 14.44.35230（工程内 AutoSDK）、Blender 5.2.2

## 1. 构建验证

| 项目 | 命令 | 结果 |
| --- | --- | --- |
| 编辑器模块（Development） | `UE_BUILD_BAT FuelRaceEditor Win64 Development -Project=D:\sgames\fuel-race\FuelRace.uproject -WaitMutex -NoHotReload` | **Result: Succeeded** |
| Shipping 打包（Build + Cook + Stage + Pak + Archive） | `RUNUAT BuildCookRun -project=...\FuelRace.uproject -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -archive -archivedirectory=...\Build -unattended -nop4 -utf8output` | **BUILD SUCCESSFUL**（BuildCookRun time: 431.21 s；日志 `.tmp\uat_stdout.log`） |
| 打包产物 | `D:\sgames\fuel-race\Build\Windows\` | `FuelRace.exe` + `FuelRace\Binaries\Win64\FuelRace-Win64-Shipping.exe` + IoStore/Pak，合计 682.5 MB |
| Cook 内容 | IoStore 输出：574 个 package 条目（5674 name map entries），Success | 通过 |

## 2. 自动试玩（`-AutoDemo`）实测记录

所有测试截图均为 1920×1080，由游戏内 `FScreenshotRequest` 直接写出。

### 2.1 主流程巡演（编辑器 `-game`，`-AutoDemo -AutoRaceTime=130`）

- 流程：标题（2.8 s 截图 01）→ 车库（02）→ 赛事选择（03）→ CANYON RUSH 倒计时 3.9 s → GO → 自动驾驶 2.8 / 9.0 / 16.5 / 25.0 s 抓拍（04–07）→ 完赛结算（08）。
- 结果：`RESULT event=0 time=96.40 place=1 medal=3 reward=3000 newBest=0`；结算遥测 `CHECKPOINTS PASSED 11`、`RESETS USED 0`；`AutoDemo finished, exiting. shots=8`，进程 exit 0。
- 途中读数：02 (2.79 s) P2/4、48 km/h 发车；05 (8.99 s) CHECKPOINT 1/10、128 km/h；06 (16.49 s) CHECKPOINT 2/10、125 km/h；07 (24.98 s) CHECKPOINT 3/10、96 km/h。
- 截图：`Screenshots/01_Title.png` … `08_Results.png`。

### 2.2 自由骑 · 四天气巡览（编辑器 `-game`，`-AutoDemo -AutoMode=free`）

- 依次抓拍：`Auto_Free_Clear`（CLEAR SKIES / GRIP 100%）、`Auto_Free_Sandstorm`（SANDSTORM / 92%）、`Auto_Free_Thunder`（THUNDERSTORM / 82%，雨幕+车灯）、`Auto_Free_Blizzard`（BLIZZARD / 72%，白雾+雪粒）。
- 世界日志：`World built: 300 terrain cells, 41 props, 25 scatter comps, 12 caches`；`GameMode ready. Events=3 Vehicles=3`。
- 截图：`Screenshots/FreeRide/Auto_Free_*.png`（4 张，HUD 天气名与画面状态一致）。

### 2.3 其它赛事（编辑器 `-game`，`-AutoDemo -AutoMode=race -AutoEvent=1|2 -AutoRaceTime=23`）

| 赛事 | 日志 | 截图 |
| --- | --- | --- |
| STORM CHASE | `Event 1 (STORM CHASE) starting: laps=2 weather=SUPERCELL`；抓拍 2.99 / 9.49 / 16.99 s（P2/4，LAP 1/2，CHECKPOINT 1/9，145 km/h，雷雨） | `Screenshots/Event2_StormChase/Auto_Race_01..03.png` |
| WHITEOUT | `Event 2 (WHITEOUT) starting: laps=1 weather=WHITEOUT`；抓拍 2.99 / 9.48 / 16.99 s（P3/4，CHECKPOINT 2/12 横幅，95 km/h，雪地） | `Screenshots/Event3_Whiteout/Auto_Race_01..03.png` |

### 2.4 打包版（Shipping）冒烟测试

| 测试 | 启动参数 | 结果 |
| --- | --- | --- |
| 自由骑四天气 | `FuelRace.exe -AutoDemo -AutoMode=free -AutoShotDir=...\Screenshots\Packaged -UserDir=...\Saved\PackagedUser -windowed -ResX=1920 -ResY=1080` | exit 0；生成 `Screenshots/Packaged/Auto_Free_{Clear,Sandstorm,Thunder,Blizzard}.png`；存档 `Saved\PackagedUser\Saved\SaveGames\FuelProfile_Auto.sav` 正确落在 D 盘 |
| 主流程（标题→车库→赛事→比赛） | `FuelRace.exe -AutoDemo -AutoRaceTime=30 -AutoShotDir=...\Screenshots\Packaged -UserDir=...\Saved\PackagedUser ...` | exit 0；生成 `Screenshots/Packaged/01_Title.png` … `07_Race_Action.png`；画面、HUD、中文文本、光照与编辑器一致 |

> 说明：打包版 05 号抓拍恰好穿过检查点橙色信号焰，画面短暂被橙色光效覆盖（瞬态游戏内特效，非渲染错误），同目录 04/06/07 画面正常。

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

## 4. 功能自检清单

- [x] 标题 → 赛事 → 倒计时 → 比赛 → 结算 → 返回 全流程可走通并自动完赛（96.40 s，金牌，P1/4）。
- [x] 3 场赛事都能进入并正确设置圈数/天气/路线/检查点（CANYON RUSH 1 圈 10 检查点；STORM CHASE 2 圈 9 检查点；WHITEOUT 1 圈 12 检查点）。
- [x] 3 名 AI 对手在比赛中同场行驶（截图可见不同车辆/涂装），有独立名次与时间状态。
- [x] 车库三车 + 每车 4 涂装可切换（`02_Garage.png` 显示 COBALT STRIKE 蓝色 RIDGE BREAKER 及 4 个色板）。
- [x] 4 种天气可在自由骑中实时循环，物理抓地/车灯/粒子/HUD 均随之变化。
- [x] 12 个燃料缓存显示于小地图并在自由骑中可收集（`FreeRide` 截图 `1/12`，说明缓存收集逻辑生效）。
- [x] 存档可写入/读取（`FuelProfile` / `FuelProfile_Auto`，结算后提示 PROFILE SAVED 且信用点、奖牌累计）。
- [x] 打包 Shipping 版可独立启动并完成自动巡演（不依赖编辑器）。
- [x] 所有临时文件、缓存、资源均在 D 盘 `D:\sgames\fuel-race\` 内生成（`Tools\Env.ps1`；`Run_FuelRace.bat` 附带 `-UserDir`）。

## 5. 已知限制

- 无音乐（仅音效与引擎/风噪/氮气循环）。
- 仅键鼠输入；无手柄映射与键位自定义界面。
- AI 不会在玩家完赛后继续被观战记录（结算面板按玩家完赛瞬间状态显示 `ON TRACK`）。
- 单机单人；无在线排行榜。
- 自由骑无检查点计时，仅缓存收集与探索。