# FUEL: AFTERBURN

> 原创致敬版 **开放世界越野竞速游戏** · Unreal Engine 5.9.0 + Blender 5.2.2 · Windows (Win64)
> 致敬 2006 年经典越野竞速游戏《Fuel》的「开放地形 + 极端天气 + 检查点冲刺」体验；全部名称、车辆、地图、模型、贴图、音频均为本工程原创，不含原作任何素材。

![Title](Screenshots/01_Title.png)

## 直接运行（打包版）

```
Run_FuelRace.bat            ← 推荐：自动把存档/日志重定向到 D 盘工程目录（Saved\PackagedUser）
Build\Windows\FuelRace.exe  ← 直接双击也可运行（存档写入系统用户目录）
Run_FuelRace_Debug.bat      ← 调试模式：用 UE 5.9 编辑器 -game 直接跑最新本地源码/资产（Development，免打包）
```

- 打包产物位于 `Build\Windows\`（Windows Shipping，目录约 1.3 GB，其中 Pak 约 840 MB，IoStore + Pak；含车辆 HD 网格与 PBR 贴图集、西奈 Poly Haven 4K 实拍资产、4K 贴图升级与画质/贴图清晰度选项、手柄支持与中英双语）。
- 若从源码运行：先 `. D:\sgames\fuel-race\Tools\Env.ps1`，再 `& $env:UE_EDITOR_CMD D:\sgames\fuel-race\FuelRace.uproject -game -windowed -ResX=1920 -ResY=1080`。
- 需要 Windows 10/11 x64、支持 DirectX 12 (SM6) 的显卡。首次启动会编译着色器，请耐心等待。

## 调试模式启动（最新源码，无需打包）

- `Run_FuelRace_Debug.bat` 走 `D:\UE_5.9\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe <工程> -game -windowed -ResX=1920 -ResY=1080 -log`：**永远运行当前本地源码 + Content**，不依赖 `Build\Windows` 的打包包（改完 C++ 编译 `FuelRaceEditor` 后即可直接看效果）。切换器/DDC/临时目录都指向工程内（`.tmp`、`.ue`），不写 C 盘；日志在 `Saved\Logs\FuelRace.log`，同时弹出实时控制台日志窗口。
- 默认开启仅开发版可用的 **QA 网格矩阵**（19×20 / 380 个 `A1–S20` 格牌 + 贴地网格线，HUD 左上角显示 `[DEV GRID] CELL …`），并可使用控制台命令 `FuelCell Q10 [yaw]`（瞬移）与 `FuelGrid 0|1`（开关网格）；附加 `-NoDevGrid` 可整局关闭。
- 参数透传：`Run_FuelRace_Debug.bat -NoDevGrid -ResX=3840 -ResY=2160`，或用 `-AutoDemo -AutoMode=cell -Cell=R16 -AutoShotDir=…` 做单格快速截图（与 `Tools\run_qa.ps1` 同一套参数）。
- 脚本自带单实例保护：检测到已有 `UnrealEditor*` / `FuelRace*` 进程时直接退出，避免同时开多个游戏实例。

## 操作

键鼠与 Xbox 手柄（XInput）随时可混用，HUD 底部按键提示会随「当前在动的设备」自动在键位键帽与手柄字形之间切换。

| 场景 | 键盘 | Xbox 手柄 |
| --- | --- | --- |
| 菜单 | `W`/`S` 或 `↑`/`↓` 导航；`A`/`D` 或 `←`/`→` 调整（车库切换车辆与涂装）；`Enter` 确认；`Esc` 返回 | D-Pad 或左摇杆导航/调整（带按住连发）；`A` 确认；`B` 返回；`Start` 在暂停页/暂停打开的选项页为继续/返回 |
| 驾驶（比赛 / 自由骑） | `W`/`↑` 油门；`S`/`↓` 刹车/倒车；`A`/`D` 或 `←`/`→` 转向；`Space` 手刹漂移；`Shift` 氮气；`C` 切换镜头；`R` 复位到赛道/扶正；`Esc` 暂停 / 返回主菜单 | `RT` 油门；`LT` 刹车/倒车；左摇杆 `LS` 转向；`A` 手刹漂移；`X` 或 `RB` 氮气；`Y` 或 `LB` 切换镜头；`B` 复位；`Start` 暂停 / 返回主菜单 |
| 自由骑专属 | `V` 切换天气（Clear → Sandstorm → Thunder → Blizzard） | `VIEW`（Back）或 `RB` 切换天气 |
| 画质 | `F2` 快速循环画质预设 LOW→MEDIUM→HIGH→ULTRA（即时生效并保存） | 主菜单 `OPTIONS // GRAPHICS & DISPLAY` 或暂停菜单 `GRAPHICS & DISPLAY` |
| 语言 | Options 第 13 行「语言 / LANGUAGE」按 `A`/`D` 切换 ENGLISH ⇄ 简体中文（即时生效并存档）；也可在命令行加 `-Lang=en` 或 `-Lang=zh` | 同左，`D-PAD L/R` 切换 |
| 贴图清晰度 | Options 第 07 行「贴图清晰度 / TEXTURE CLARITY」按 `A`/`D` 在 **1K ⇄ 2K ⇄ 4K** 间切换（即时生效并存档） | 同左，`D-PAD L/R` 切换 |

- 手柄震动：随车速的路感低频震动、氮气高频震动、离地/落地撞击/过检查点的脉冲震动。
- 画质设置（OPTIONS 页，共 **18 行**，12 行滚动窗口，标题行显示 `第 x–y 项 // 共 18 项`，改动即时生效并写入存档）：01 画质预设（LOW / MEDIUM / HIGH / ULTRA / CUSTOM）、02 分辨率缩放 50–100%、03 阴影档位、04 视距档位、05 特效档位、06 后处理档位、**07 贴图清晰度（1K / 2K / 4K）**、08 动态模糊开关、09 渲染分辨率（1280×720 … 3840×2160）、10 显示模式（全屏独占 / 无边框桌面 / 窗口）、11 垂直同步、12 帧率上限（30/60/120/144/240/不限）、13 语言（ENGLISH / 简体中文）、**14 Lumen 全局光照（关 / 低 / 中 / 高 / 极致）**、**15 Lumen 反射（关 / 低 / 中 / 高 / 极致）**、**16 虚拟阴影贴图（关 / 开，关=回退级联阴影）**、**17 抗锯齿 TSR（关 / 低 / 中 / 高 / 极致，关=无抗锯齿）**、18 恢复默认；右侧实时遥测面板显示 FPS、帧时间、实时输出分辨率、10 项渲染特性开关与 8 个引擎 cvar 实时读数（`r.Lumen.DiffuseIndirect.Allow` / `r.Lumen.Reflections.Allow` / `r.SSR.Quality` / `r.Shadow.Virtual.Enable` / `r.AntiAliasingMethod` / `r.TSR.History.ScreenPercentage` / `r.TSR.History.UpdateQuality` / `r.MaxAnisotropy`）。
- **高级渲染项可单独调节 / 关闭**：14–17 行四行高级渲染项任意一项改动都会把预设切到「自定义」（CUSTOM），可单独关闭 Lumen 全局光照、Lumen 反射、虚拟阴影贴图（回退 CSM）、抗锯齿（TSR 关闭，同时 TSR 历史屏幕百分比回到 100）；存档 `GraphicsVersion=4`，旧档按基础档位自动继承四项。
- **车辆碰撞与可撞飞小件**：全场景 3115 个碰撞体 —— 山体、峡谷岩壁、巨石、建筑、看台、龙门/终点门塔腿、路灯、棕榈、风力发电机、信号塔等为静态阻挡（撞上会被挡住并减速）；水马、导向杆、旗杆、轮胎堆、告示牌、小货箱等 724 个轻质小件可被撞飞翻滚（`-AutoMode=hit` 验证：SS2 水马 5 个被撞飞、SS10 龙门塔腿把车从 44 km/h 挡到 28 km/h）。峡谷岩板采用「地形裁剪顶点足迹」圆形碰撞体，并在生成时自动外推让出 8.8 m 净空，弯心不再有隐形墙；第四轮 `-AutoMode=col` 审计 `RouteClear summary: checked=3113 blocked=133 edge=241`（133 个 blocked 全部是可撞飞的路缘水马，静态阻挡 0 个）。
- **贴图清晰度 1K / 2K / 4K（旧贴图未删除）**：世界、Poly Haven 实拍、车辆与车轮等贴图已全部升级到 4K（详见 `Docs/AssetPipeline.md`）；旧 1K/2K 贴图归档保留在 `RawAssets\LegacyTextures_1K2K\`（117 个文件，255 MB，不参与运行时加载）。游戏内第 07 行「贴图清晰度」默认 **4K**，可选 **1K / 2K / 4K**：通过引擎全局材质 mip 偏置 `r.MipMapLODBias`（0 / 1 / 2）与流送池上限（3200 / 2200 / 1200 MB）、各向异性（16 / 16 / 8）实时限制贴图最高采样分辨率，**不删除、不重导任何贴图资产**；也可用命令行 `-TextureClarity=1k|2k|4k` 强制档位。
- **简体中文**：全部界面（标题、车库、赛事、选项、暂停、结算、比赛 HUD、自由骑 HUD、横幅、按键提示、天气/赛段/路面/车辆/涂装名称）均提供英文原文与简体中文两套文案，切换立即全界面生效并写入存档；未指定 `-Lang` 且存档无记录时跟随系统语言（中文 Windows 自动进入中文）。

## 游戏内容

| 模块 | 内容 |
| --- | --- |
| **西奈沙漠拉力竞速赛（Event 01，第一赛道）** | **10 赛段点对点拉力**，约 8.75 km：SS1 起点·苏伊士湾沙漠大道（公路式高速发车、看台/龙门/棕榈）→ SS2 沙丘高速段（连绵沙丘 + 飞坡）→ SS3 岩石峡谷段（红色砂岩槽谷窄道）→ SS4 红海海岸砂石段（贴海岸线砂石弯，远景红海与沙姆天际线）→ SS5 干河床穿越段（龟裂泥床 + 碎石）→ SS6 盐湖盐碱地段（白色盐壳 + 笔直车辙路）→ SS7 山地攀爬段（46 m 山脊连续陡坡，爬升 45.5 m，俯瞰红海）→ SS8 迷宫式沙丘段（密集沙丘 S 弯）→ SS9 终段碎石攻击段（碎石 + 赞助商牌阵 + 城市天际线）→ SS10 终点·沙姆沙伊赫冲刺段（城市大道、看台、方格旗终点龙门）。专属 4 km×4 km 地形（**Gaea 2.3 侵蚀山体 + Python 合成烘焙的 1025×1025 高度场** `Content/Data/SinaiHeight.bin`，ProceduralMesh 1024×1024 cells ≈ 2.10 M 三角形 + 顶点色分区 + 22 m 无缝砂砾细节法线 PBR 地面 + **Poly Haven CC0 实拍贴图/扫描岩体（4K 源）**：13 套 4K 贴图 + 7 个扫描模型（Cliff01/02、Boulder1–5，Nanite）共 82 块扫描巨石与 2 套峡谷扫描岩壁；叠加层：沙丘风纹沙 / 海岸砾沙 / 峡谷红砾 / 干河床龟裂泥 / 盐壳 / 碎石场 / 城市铺装）、红海海面与海岸线、西奈贴图共 85 张（4K 地面/RoadSS/横幅/牌面/人群/旗帜 + 法线，见 `RawAssets/Textures/Sinai`）、16 个 Blender 道具（桁架龙门 / 终点大龙门 / 看台 / 水马 / 旗杆 / 导向杆 / 路灯 / 帐篷 / 轮胎堆 / 棕榈 / 清真寺 / 4 款建筑 / 告示牌）；金/银/铜 06:25 / 07:05 / 08:00，奖金 5,200 |
| 开放世界 **Prime Ridge** | 2.6 km × 2.6 km 连续地形：南部沙丘海、西部红岩峡谷、东部火山盆地、北部高山雪线，四周环形山墙封闭；含 41 个地标/道具（起终点门架、拱门岩、加油维修站、天文台、信号塔、风力发电机、集装箱、广告牌、仙人掌/松树/枯树/灌木、岩石群）与 25 层实例化植被/碎石散布，承载 Event 02 / 03 与自由骑 |
| 3 场赛事 | **SINAI RALLY RAID**（10 赛段点对点，金标 06:25.000，奖金 5,200，GOLDEN HOUR）<br>**STORM CHASE**（2.03 km，2 圈，雷暴，9 检查点，金标 02:08.000，奖金 4,200）<br>**WHITEOUT**（2.98 km，1 圈，暴雪，12 检查点，金标 02:32.000，奖金 5,600） |
| 极端天气 | CLEAR（金色时刻）/ SANDSTORM（沙尘暴，抓地 92%）/ THUNDERSTORM（雷雨 + 闪电 + 雨幕，抓地 82%）/ BLIZZARD（暴雪白雾 + 雪粒，抓地 72%）；天气实时插值，影响抓地、能见度、车灯、粒子与 HUD |
| AI 对手 | 每场 3 名 AI 车手（K. VOLKOV / S. ROURKE / M. ADEYEMI），技能与车辆各不相同，Pure-Pursuit 循迹 + 弯道降速 + 氮气策略 |
| 车辆物理与碰撞 | 4 轮独立悬挂 + 地形高度采样；沙丘/干河床/山地/碎石高速起伏时俯仰阻尼（默认 `GainC=10`、`MaxLoadG=3.2g`）+ 腾空自动调平（`AirK=16 / AirC=4`），第四轮实测（Gaea 新地形）SS7 峰值 6.8°、SS2 3.0°、SS3 4.0°、SS8 38.1°（飞坡腾空 1.76 s）、SS9 2.6°；**8 探针底盘护板 + 步后位置钳制**保证车体不穿地（`bodyPen`：SS8 由 40.4 cm 降至 0.4 cm，其余赛段 0.0 cm）；全场景 **3115 个碰撞体**：山体/峡谷岩壁/巨石/建筑/看台/龙门塔腿/路灯/棕榈/风机等静态阻挡，水马/导向杆/旗杆/轮胎堆/路牌/小货箱等 **724 个可撞飞小件**（被撞后翻滚飞出，发车/自由骑自动复位） |
| 3 辆车 × 4 涂装 = 12 套外观 | **DUNE REAPER**（Baja 奖杯卡车，205 km/h）、**RIDGE BREAKER**（拉力 4×4，214 km/h）、**SAND VIPER**（中置引擎沙地 Buggy，198 km/h）；每车 4 种涂装，可在 GARAGE 实时旋转预览并即时切换。**车辆为高精度模型 + PBR 贴图集**：车身 9.7–13.4 万面、车轮 2.1–2.4 万面；每车 4K BaseColor 涂装图集（4 套）+ 4K Normal/ORM/2048² Emissive 图集，车轮 2048² BaseColor/Normal/ORM 图集；车名、号码、赞助标、轮胎侧壁字等全部文字/徽标均为贴图绘制，**不做文字几何** |
| 自由探索 + 12 个燃料缓存 | FREE RIDE 模式全图自由行驶，12 个发光燃料缓存收集点（每个 +250 信用点，粒子+音效+横幅提示，集齐 12 个触发全图完成提示），小地图实时标注未收集缓存 |
| 存档 | 信用点、奖牌、个人最佳、已收集缓存、当前车辆与涂装、画质与显示设置、界面语言自动保存（`Saved/SaveGames/FuelProfile`） |
| 界面 | 全自绘 Canvas 矢量风格 HUD：标题（5 项：EVENTS / FREE RIDE / GARAGE / OPTIONS / QUIT）、车库、赛事选择（含路线图）、**选项页 OPTIONS // GRAPHICS & DISPLAY（18 行，12 行滚动窗口：画质/显示/贴图清晰度/语言 + 高级渲染 Lumen 全局光照 / Lumen 反射 / 虚拟阴影贴图 / 抗锯齿 TSR + 恢复默认，附实时渲染遥测面板）**、比赛 HUD（名次/圈数/计时/检查点/小地图/速度表/氮气环/状态标签/天气/随设备切换的按键提示）、倒计时与 GO!、检查点横幅、暂停菜单（4 项，可直达选项）、结算面板（用时/奖牌/名次/遥测/奖金）；**全部界面支持 English ⇄ 简体中文即时切换**（中文字形经 Slate 默认字体 CJK 回退渲染，换行按中文逐字断行且标点不落行首） |
| 音频 | 引擎/风噪/氮气 3 条循环 + 雷声、检查点、完赛、4 个 UI 音效（全部程序化合成） |

## 截图

`Screenshots/` 目录（除 `UI/` 为 2560×1440 桌面分辨率实拍、其中 UI06 为切到窗口后的 1920×1080 之外，其余均为 1920×1080 自动试玩实拍）：

| 文件 | 内容 |
| --- | --- |
| `SS01_Start.png` ~ `SS10_FinishLine.png` | **西奈沙漠拉力 10 赛段定点实拍**（`-AutoMode=photo`）：SS01 起点大道 / SS02 沙丘高速 / SS03 红岩峡谷 / SS04 红海海岸 / SS05 干河床 / SS06 盐湖 / SS07 山地攀爬 / SS08 迷宫沙丘 / SS09 碎石攻击 / SS10 城市冲刺 / SS10 终点大道 / SS10 终点冲线 |
| `SS02_Stage.png` ~ `SS10_Stage.png`、`SS10_Finish_Result.png` | **西奈拉力自动驾驶整程实拍**（`-AutoMode=sinai`）：过门后 1.5 s 抓拍各赛段实况与完赛结算 |
| `01_Title.png` | 标题菜单（实时 3D 展车背景） |
| `02_Garage.png` | 车库（车辆列表、涂装色板、性能面板、旋转展车） |
| `03_Events.png` | 赛事选择（赛事卡片 + 路线图） |
| `04_Race_Action.png` ~ `07_Race_Action.png` | CANYON RUSH 比赛实况（发车、128 km/h、途中、过弯） |
| `08_Results.png` | 完赛结算（银牌、P3/4、用时 01:46.743、+1,950 信用点、遥测） |
| `FreeRide/Auto_Free_{Clear,Sandstorm,Thunder,Blizzard}.png` | 自由骑 4 种天气 |
| `Event2_StormChase/Auto_Race_01..04.png` | STORM CHASE（雷暴 2 圈赛） |
| `Event3_Whiteout/Auto_Race_01..04.png` | WHITEOUT（暴雪赛，含 CHECKPOINT 横幅） |
| `UI/UI01_Root_Keyboard.png` … `UI/UI13_Options_AdvancedOff.png` | **画质设置 + 虚拟 XInput 手柄巡演（English）**（`-AutoMode=ui -Lang=en`）：UI01 标题键盘图例 / UI02 手柄导航后图例切换 / UI03 HIGH 预设 / UI04 LOW 预设（虚拟阴影+抗锯齿关） / UI05 ULTRA 预设 / UI06 WINDOWED 1920×1080 / UI12 高级渲染行（13–17） / UI13 高级渲染逐项关闭→CUSTOM / UI07 手柄 RT+LS 驾驶自由骑 / UI08 Start 返回标题 / UI09 暂停菜单（手柄图例）/ UI10 暂停中打开选项 / UI11 比赛 HUD 手柄提示 |
| `UI_zh/UI01_Root_Keyboard.png` … `UI_zh/UI13_Options_AdvancedOff.png` | 同一巡演的中文版（`-AutoMode=ui -Lang=zh`，13 张）：标题/选项 18 行滚动窗口（含「07 贴图清晰度 1K/2K/4K」「13 语言 简体中文」「14 Lumen 全局光照 / 15 Lumen 反射 / 16 虚拟阴影贴图 / 17 抗锯齿 (TSR)」）/遥测/暂停/比赛 HUD/自由骑 HUD 全中文实拍；UI12/UI13 为高级渲染行滚到 06–17 行与逐项关闭（虚拟阴影 关 → 预设「自定义」） |
| `Demo_zh/01_Title.png` … `Demo_zh/07_Race_Action.png` | 中文全流程巡演（`-AutoDemo -Lang=zh`）：中文标题 → 车库 → 赛事 → 比赛实况 |
| `Sinai_zh/SS01_Start.png` … `Sinai_zh/SS10_Finish_Result.png` | 中文整程实拍（`-AutoMode=sinai -Lang=zh`，1600×900，05:38.765 金牌 P2/4）：10 赛段比赛 HUD、检查点横幅、全中文结算页 |
| `Photo/SS01_Start.png` … `Photo/SS10_FinishLine.png` | 第三轮返修后回归的西奈定点 12 张（`-AutoMode=photo`，ULTRA 预设，4K 贴图清晰度，2560×1440；含岩体让道 + 新碰撞体 + 俯仰修复） |
| `Packaged/` | 打包版 Shipping 可执行文件的冒烟测试截图（自由骑四天气 + 主流程 01–07） |
| `PackagedUI/` | 打包版 Shipping（第三轮最终包）的 `-AutoMode=ui -Lang=en` 冒烟截图（**13 张** UI01…UI13：18 行滚动选项 + 高级渲染行 + 虚拟手柄巡演，3840×2160 原生 4K；退出码 0） |
| `PackagedUI_zh/` | 打包版 Shipping（第三轮最终包）的中文冒烟截图（`-AutoMode=ui -Lang=zh`，**13 张** UI01…UI13，3840×2160；退出码 0） |

## 从源码构建

环境：Windows x64、Unreal Engine 5.9.0（本机 `D:\UE_5.9\UE_5.9`）、Blender 5.2.2（本机 `D:\blender`）、MSVC 14.44 工具链（本工程自带 `AutoSDK\`，位于 D 盘）。

```powershell
# 载入工程环境（把 TEMP/TMP/DDC/Blender 缓存/Python 缓存全部指向工程内，不写 C 盘）
. D:\sgames\fuel-race\Tools\Env.ps1

# 1) 编译编辑器模块
& $env:UE_BUILD_BAT FuelRaceEditor Win64 Development -Project="D:\sgames\fuel-race\FuelRace.uproject" -WaitMutex -NoHotReload

# 2) 运行游戏（-game 模式）
& $env:UE_EDITOR_CMD D:\sgames\fuel-race\FuelRace.uproject -game -windowed -ResX=1920 -ResY=1080

# 3) 打包 Shipping 版到 Build\
& $env:RUNUAT BuildCookRun -project="D:\sgames\fuel-race\FuelRace.uproject" -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -archive -archivedirectory="D:\sgames\fuel-race\Build" -unattended -nop4 -utf8output
```

重新生成/导入资产见 [`Docs/AssetPipeline.md`](Docs/AssetPipeline.md)。

## 自动试玩 / QA 参数

```
FuelRace.exe -game -AutoDemo [-AutoMode=race|free|sinai|photo|ui|pitch|hit|col] [-AutoEvent=0|1|2] [-AutoRaceTime=秒] [-PitchStage=0..9] [-PitchAtM=米] [-AutoShotDir=截图目录] [-Lang=en|zh] [-TextureClarity=1k|2k|4k] [-AutoDiag=诊断文本路径]
```

- `-AutoDiag=<绝对路径>`：`BuildWorld` 结束时把世界构建诊断写成一行文本 `colliders=… knockables=… rockMeshes=… rockInstances=… rockVerts=… rockNoCpuData=… rockCircles=…`（Shipping 构建不写日志，打包版冒烟用它与编辑器结果对照，确认碰撞体与岩石足迹碰撞体均已生成）。

- `-Lang=en|zh`：强制界面语言（也接受 `en-US / english / zh-CN / zh-Hans / chinese / cn`）；不带该参数时：`-AutoMode=race|free|sinai|photo` 固定英文以保证回归截图可比，默认巡演与 `ui` 巡演跟随存档 `Language`，存档为 -1 时跟随系统语言。启动日志会打印 `[FuelRace] Language: <名称> (cmd=… profile=…)`。
- `-TextureClarity=1k|2k|4k`（也接受 `0/1/2`）：仅自动试玩使用，强制本次运行的「贴图清晰度」档位（等效于在选项第 07 行切换并保存），用于 1K/2K/4K 对比实拍与打包版冒烟；启动后日志 `[FuelRace] Graphics applied:` 会打印 `clarity=… mipBias=… pool=…`。

- 默认（无 `-AutoMode`）：标题(2.8 s 截图) → 车库 → 赛事页 → 进入 Event 01 SINAI RALLY RAID 自动驾驶 → 定时抓拍 → 到达 `-AutoRaceTime` 或完赛时进入结算并截图 → 退出。
- `-AutoMode=race`：跳过菜单直接开始 `-AutoEvent` 指定赛事，抓拍 `Auto_Race_01..04`，完赛时抓拍 `Auto_Race_Result`。
- `-AutoMode=free`：直接进入自由骑，顺序拍 4 种天气 `Auto_Free_Clear/Sandstorm/Thunder/Blizzard`。
- `-AutoMode=sinai`：西奈 10 赛段自动驾驶整程巡游：起点发车格截 `SS01_Start`，之后每通过一道赛段门 1.5 s 后截 `SS02_Stage` … `SS10_Stage`，完赛截 `SS10_Finish_Result`（`-AutoRaceTime` 默认 430 s 兜底超时）。
- `-AutoMode=photo`：西奈定点美术馆巡拍：沿路线停靠 12 个机位（使用路线采样器精确落在路面上，HUD 赛段标签同步），以 ULTRA 预设输出 `SS01_Start` … `SS10_FinishLine`（1920×1080）。
- `-AutoMode=ui`：**画质选项 + 虚拟 XInput 手柄 QA 巡演**（约 59.5 s 游戏内时间线、13 张截图 `UI01…UI13`）：键盘打开标题 → 注入 `FFuelPadRaw` 让标题图例切到手柄 → 进 OPTIONS（18 行滚动窗口）先在第 07 行切「贴图清晰度」4K→2K→1K（UI03 拍 1K 档）再切回 4K，接着切 LOW / HIGH / ULTRA / 90% 缩放 → 切 WINDOWED 1920×1080 → 切回 BORDERLESS → 滚到 13–17 行高级渲染项（UI12：Lumen 全局光照 / Lumen 反射 / 虚拟阴影贴图 / 抗锯齿 TSR / 恢复默认）→ 依次把抗锯齿降为关、虚拟阴影贴图关、Lumen 反射关、Lumen 全局光照关闭（UI13：预设变「自定义」、右侧引擎状态实时 cvar 读数随之变化）→ 返回标题进 FREE RIDE 用 RT+LS+X+A 驾驶 → Start 回标题 → 进 SINAI RALLY RAID → Start 暂停 → 打开选项 → 返回暂停 → Start 恢复比赛；每步截图并写 `[FuelRace] Graphics applied（含 live: ssgi sslr ssr vsm aam tsrq tsrpct aniso poolMB mb 实时回读）/ Active input device / Screenshot requested` 日志。该模式会真正应用窗口/分辨率切换（默认存档槽 `FuelProfile_Auto`）。
- `-AutoMode=pitch -PitchStage=N [-PitchAtM=M] [-NoPitchFix]`：**崎岖路面俯仰 QA**——把车传送到第 N 赛段（0=SS1…9=SS10；`-PitchAtM` 可指定赛段内米数）交给自动驾驶 16 s，结束时打印 `PitchTest stage=.. pitchFix=.. peakDeg= meanDeg= peakRate= airPeak= topMps= resets=`，并抓拍 `Pitch_S0X_A/B` 两张图；用于俯仰修复的量化 A/B（见 `Docs/QA_Report.md` §3.4）。
- `-AutoMode=hit`：**碰撞 QA**——用例 A 在 SS2 起点水马行以 22 m/s 撞飞可撞飞水马（日志 `HitTest A … knockHits=4 knockedProps=4`）；用例 B 撞 SS10 终点龙门塔腿（静态，`staticHits=3 speedBefore=12.3 speedAfter=6.7`）。抓拍 `Hit_A1_Barriers / Hit_A2_Knock / Hit_B2_Impact`。
- `-AutoMode=col`：**碰撞净空审计**——启动后调用 `World->LogRouteClearance(6.0, 1.15)` 沿整条竞赛线扫描全部碰撞体，逐条输出 `RouteClear: BLOCK|EDGE col#… knock=… stage=… atM=… gap=…cm` 与汇总 `RouteClear summary: checked= blocked= edge=`，用于确认赛道可通行、无非预期挡路体。
- 自动试玩使用独立存档槽 `FuelProfile_Auto`，不会污染玩家存档；非 `ui` 的自动试玩固定在 HIGH 预设（`photo` 为 ULTRA）并按命令行分辨率运行，保证截图确定性。

## 目录结构

```
Run_FuelRace.bat           一键启动打包版（存档/日志留在 D 盘）
FuelRace.uproject          工程文件（模块 FuelRace，依赖 ProceduralMeshComponent）
Source/FuelRace/           纯 C++ 游戏代码（无蓝图）：Types / World / Vehicle / GameMode / PlayerController+HUD / Graphics / Gamepad / Loc / SaveGame
Config/                    DefaultEngine.ini（默认地图、GameMode、渲染设置）、DefaultGame.ini（项目信息、打包与 Cook 设置）
ArtSource/Blender/         Blender 程序化建模脚本（fr_lib / build_vehicles / vehicle_textures / upgrade_vehicle_textures / render_vehicle_previews / build_world / gen_textures / gen_sinai_textures / build_sinai / gen_audio）+ .blend 源文件
ArtSource/Renders/         Blender Cycles 预览图（19 张，含 6 张西奈道具预览 Preview_Sinai_*.png 与 13 张车辆/世界预览）
ArtSource/Refs/Sinai/      10 张西奈赛段效果参考图（复刻依据）
RawAssets/                 导入前原始资产：Meshes(56 FBX：27 基础 + 22 西奈 + 7 Poly Haven) / Textures(118 PNG：世界 3 + 车辆 30 + 西奈 85，4K/2K 规格) / Audio(10 WAV) / PolyHaven(80 JPG：40 张 4K + 40 张 2K 源，7 个扫描模型 FBX) / LegacyTextures_1K2K(旧 1K/2K 贴图归档，117 文件 255 MB，不参与加载)
Content/FuelRace/          UE 资产：Meshes(56) / Textures(118) / Materials(10) / Audio(10) / Maps/PrimeRidge
Content/Data/              烘焙地形高度场 SinaiHeight.bin（1025² int16，Gaea 山体 + 合成走廊整形；UFS 随包，C++ 启动加载）
Tools/                     Env.ps1（环境脚本）、gaea/（build_sinai_terrain.py / compose_sinai_height.py / sinai_route.py / gaea_json.py / *.terrain：Gaea 2.3 + Python 地形合成管线）、fix_grain_seamless.py + reimport_grain.py（地形颗粒贴图无缝化与单贴图重导）、fetch_polyhaven.py（2K/4K 源下载）、build_ph_textures.py（4K 实拍贴图重建，v7 含无缝颗粒）、import_assets.py（导入/材质/地图；为 6 个碰撞足迹岩石网格设置 AllowCPUAccess）、enable_rock_cpu_access.py（对已导入的 6 个岩石网格开启 AllowCPUAccess 并保存，Cooked 构建保留 CPU 顶点数据）、verify_vehicle_assets.py（车辆资产校验）、enable_nanite.py、ue_test.py
Screenshots/               自动试玩截图（西奈定点 12 张 + 西奈整程阶段图 + PR 赛事/自由骑/打包版冒烟）
Docs/                      Design.md（设计文档）、AssetPipeline.md（资产管线）、QA_Report.md（测试报告）
Build/                     Windows Shipping 打包产物
.tmp/                      构建与运行日志（临时文件）
AutoSDK/ .toolchain/       本地 MSVC 工具链（仅本机构建用，D 盘）
```

## 素材来源与版权声明

- **原创与 CC0 素材**：56 个 3D 模型 = 27 个基础 + 22 个西奈道具由 `ArtSource/Blender/*.py` 在 Blender 5.2.2 中程序化建模并导出 FBX（车辆为高精度硬表面网格：车身 9.7–13.4 万面、车轮 2.1–2.4 万面；西奈为桁架龙门、看台、水马、路牌、路灯、棕榈、建筑等）+ 7 个 Poly Haven CC0 扫描模型（namaqualand_cliff_01/02、boulder_02–06，Nanite）；118 张贴图（世界 3 + 车辆 30 + 西奈 85）与 10 个音效，其中世界/西奈/车辆贴图已升级至 **4K 规格**（4K 源：Poly Haven 13 套实拍 2K/4K JPG、`Tools/build_ph_textures.py` v6、Blender 生成器 4096²）；旧 1K/2K 贴图保留在 `RawAssets/LegacyTextures_1K2K/`。所有材质在 UE 内由 `Tools/import_assets.py` 创建（含贴图驱动 PBR 主材质 `M_FuelVehiclePBR` 与西奈专用 `M_SinaiRoad / M_SinaiGround / M_SinaiTerrain / M_Sign / M_Sea`）。车体全部文字与徽标（车名、号码、AFTERBURN、轮胎侧壁规格等）只存在于 BaseColor 贴图中，模型不含任何文字几何；龙门横幅、路牌、看台人群、方格旗等文字与图案同样全部是贴图，不做文字几何。
- **Fab 免费素材**：已按要求优先评估本机 Fab 缓存（`D:\unreal objects\VaultCache`），其中仅含奇幻/北欧/科幻主题内容包，与沙漠—高山越野竞速主题及自研程序化世界不匹配，故未引入；详见 `Docs/AssetPipeline.md` 第 6 节。
- **致敬声明**：本作为非商业粉丝致敬作品（fan tribute），与《Fuel》(2006) 及其版权方 Codemasters 无任何关联；游戏标题、车辆名、地名、品牌均为原创；未使用原作的模型、贴图、音频、音乐、UI、商标或任何受版权保护的内容。
- **磁盘约束**：所有游戏资源、缓存、临时文件均生成于 `D:\sgames\fuel-race\` 内，未向 C 盘下载或写入任何游戏资源。

## 已知限制

- 菜单与比赛没有背景音乐（仅有音效与引擎/风噪/氮气循环声）。
- 无键位自定义（重映射）界面：键盘与 Xbox 手柄映射固定（见「操作」）。
- 手柄震动与模拟量输入仅用虚拟 XInput 手柄（经与实体手柄相同的 `FFuelPadRaw → ProcessRaw → SetPadInput / 菜单分派 / 震动` 路径）在自动化环境中验证；本机环境没有实体 Xbox 手柄可做物理验证。
- 单人游戏；AI 对手不会残影回放，个人最佳以计时数字记录。
- 画质选项不包含硬件光线追踪（仍为 Lumen 软件光追 + DX12 SM6 渲染）；除常规画质/显示项外，高级渲染四项（Lumen 全局光照、Lumen 反射、虚拟阴影贴图、抗锯齿 TSR）均可单独调节甚至关闭（见「操作」）。
- 碰撞覆盖「车辆 ↔ 场景物体」（地形/山体/岩壁/巨石/建筑/看台/龙门/灯杆等静态物 + 水马/导向杆/旗杆/轮胎堆/路牌/小货箱等可撞飞小件）；未做车与车之间的碰撞。个别峡谷岩板在弯道处被自动外推让出 8.8 m 净空（最多 15.3 m，共 16 块），对应弯心岩壁比原布置略外扩。项目未启用 Nanite（`r.Nanite.ProjectEnabled=False`），故无 Nanite 开关。
- 西奈赛道全部美术为程序化原创（Blender 建模 + numpy/PIL 贴图）并叠加 Poly Haven CC0 实拍贴图/扫描模型；美术文字均为贴图，无文字几何。低模/平面色问题已在 HD 车辆、4K 贴图升级与高精度地形（Phases 1–2）中返修，见 `Docs/QA_Report.md`。
- 贴图清晰度档位只决定运行时采样上限（`r.MipMapLODBias` 0/1/2 与流送池），4K 原图始终随包体分发；`RawAssets/LegacyTextures_1K2K/` 中的旧 1K/2K 原图仅作归档保留，不参与打包与加载。以 1K 档运行时显存/带宽占用更低但画面明显更软（对比见 `Docs/QA_Report.md` 3.3 节）。
- 西奈地形为离线烘焙高度场（Gaea 2.3 侵蚀山体 + `Tools/gaea/compose_sinai_height.py` 合成），当前为 SS7 山脊 46 m 的配置：62 m 时首次全程回归在 SS7 入口因演示自动驾驶低挡爬陡坡触发 1 次自动复位（05:05.93、P1），降到 46 m（最大纵坡 26.8%）后最终版全程 04:52.92 完赛、金牌、P2/4、**0 次复位**；`-AutoMode=pitch -PitchStage=6` 的一次 `RecoverStuck` 是 QA 车手直线切向目标门时开进路线内侧约 92 m 的 49% 山脊侧坡（`pos=(1675,583)` 局部坐标），属测试路径而非赛道障碍。地形数据来自 Gaea 导出文件 `D:\GaeaWork\Builds\dbg1\001\dbg_ero_Out.png`（不在 git 仓库内，已烘焙进 `Content/Data/SinaiHeight.bin`，运行时与打包版均不依赖 Gaea）。
- 西奈低角度暖阳（GOLDEN HOUR）下 SS6 盐湖白色盐壳在实拍中略偏暖橙，属光照色彩，非贴图错误。
- 自动驾驶整程测试（`-AutoMode=sinai`）保留每 2 s 一条 `[FuelRace] sinai diag` 诊断日志（仅该测试模式输出）。
- 中文本地化采用内置对照表（`Source/FuelRace/FuelLoc.cpp`，约 350 条），未接入 UE 的 `.po / FText` 本地化管线（本项目 UI 全部为 Canvas 自绘）；AI 车手姓名（K. VOLKOV 等）、按键名（W/S/ENTER/RT/START…）与引擎控制台变量名（`r.ScreenPercentage` 等）保留英文原样。当前仅提供 English 与简体中文两种语言。
## 沙暴天气（2026-12-21）
- 沙暴天气由混合分层引擎驱动：2D Bagnold/Werner 沙床 CA（随风滚动、龙卷风冲刷坑 + 堆积环、道路走廊保护）、32×32×16 局部 3D 流体 + 16 切片图集体积 raymarch、双壳层高速旋转漏斗（材质滚动 + 螺旋臂 + 4200 粒子 + 地面卷尘裙）、1300 条相机锚定飞沙、150 颗贴地翻滚碎石；车辆受环境风压与龙卷风吸力/旋卷/升力。技术细节与性能数据见 `Docs/Sandstorm_TechPlan.md` 第 12 节；画质档位随「画质 → 效果」等级调节风暴密度（低/中/高/极致）。

## 开发模式 QA 网格矩阵（2026-12-21）
- 开发版（Editor `-game` / Development，Shipping 不包含）把整张西奈赛道区域划成 **100 m 行列矩阵**：列 A–S（局部 lx −300…+1600 m）、行 1–20（第 1 行在北，ly +700…−1300 m）。贴地发光网格线（主网格线青色、普通线黄色）随地形起伏；每个格子有一块 3.2 m 高的黄色标牌写着格号（如 `Q10`），标牌朝向最近赛道行进方向，仅在相机 18–210 m 内显示并在镜头所在格变为青色；HUD 左上角同步显示 `[DEV GRID] CELL Q10 X=… Y=…`，因此任何截图都能直接报出问题格号。
- 定点排查：`-AutoDemo -AutoMode=cell -Cell=Q10 [-CellOff=dx,dy] [-CellYaw=90] [-AutoShotDir=…]` 直接把车放到该格中心（默认朝赛道行进方向）约 2.4 s 后截一张 `Cell_Q10.png` 并退出（单实例约 1 分钟），无需跑完整局；运行中控制台命令 `FuelCell Q10 [yaw]` 瞬移、`FuelGrid 0|1` 开关网格；`-NoDevGrid` 可整局关闭。
- 复位/净空诊断日志同步带上格号（`sinai RESET … cell=Q10`、`RouteClear … cell=…`），世界构建日志输出各维修营地布点（`Camp SS9#1 cell=R14 tentOffRoute=32.7m`）。

## 地图代码按地图拆分（2026-12-21）
- 原先混在 `FuelWorld.cpp/.h`（约 3670 行）里的各张地图代码已拆出，每张地图一个独立 Actor + 独立文件，`FuelWorld` 只保留通用服务：
  - `Source/FuelRace/FuelSinaiMap.h/.cpp` — `AFuelSinaiMap`：西奈沙漠拉力（Event 0）全部内容。1024² 顶点的 4×4 分块地形、红海海面、10 赛段路面网格、地表覆盖条带（Poly Haven 照片贴图）、实时车辙带、开发网格矩阵、全部西奈道具（龙门/看台/水马/旗杆/沙丘标/路灯/帐篷/棕榈/建筑/清真寺/砂岩崖壁与巨石/Poly Haven 扫描岩体等 ISM 批次）。同时提供 `FFuelSinaiRouteSampler`（按赛段/米数采样赛道中心线）。
  - `Source/FuelRace/FuelPrimeMap.h/.cpp` — `AFuelPrimeMap`：Prime Ridge 嘉年华枢纽与 Storm / Whiteout 程序化赛道地图。地形网格、赛道条带、节庆道具/地标（起点龙门、广告牌、补给站、风电机、无线电塔、天文台、拱门等）、检查点火焰塔、燃油缓存、生物群系散布（岩石/仙人掌/松树/枯树/灌木）。
  - `Source/FuelRace/FuelWorld.h/.cpp` — `AFuelWorld`：共享服务（光照/天空/雾/后处理、天气与粒子/烟团池、沙暴引擎、道具材质工厂 `SpawnProp/SpawnPropAt/ApplyPalette`、解析式场景碰撞注册表与可撞飞小件）。`BuildWorld()` 只负责生成两个地图 Actor 并调用其 `Build(this)`，对外保留原有门面 API（`SinaiStagePointCm / SinaiStageLengthM / SetDevGridVisible / ShowRoute / SetCheckpointMarker / CollectCache / …`）并转发给对应地图。
- 验证：编译 `Result: Succeeded`；单格实拍 `-AutoMode=cell -Cell=Q10` 通过，日志与拆分前一致（`World built: 300 terrain cells, 123 props, 25 scatter comps, 12 caches, 3230 colliders (689 knockable props)`，6 个营地格号 K7/G11/P4/Q3/P12/R14 完全相同，DevGrid 19×20/380 标牌），渲染截图无差异。

## 2026-12-22 — P0/P1/P2 同步实施（统一编译 + 单实例回归）
- P0：沙尘软粒子近相机淡出、覆盖层 5 列羽化裙边、红海双浪花线 + 动画闪烁材质 `M_Sea`、峡谷补光、城市路缘/人行道、营地里移、7 处赛段地标、地形色带噪声、`-AutoMode=perf` 基线（26.64 ms / 37.5 fps @1080p 编辑器 -game）。
- P1：Options 新增 FOV / 转向灵敏度 / 手柄死区 / 震动强度 / 驾驶辅助 / 显示帧率 / AI 难度；车-车碰撞；分段计时与个人最佳；Top5 本地榜；AI 完赛预估（取消 ON TRACK）；车库三部件升级（Q/E 选、U 买，手柄 LB/RB + X）；损伤系统与 HUD；自由骑 90 秒冲刺；中文本地化补齐。
- P2：`Tools/run_qa.ps1` 单实例互斥 QA 启动器、`Tools/check_loc.py` 本地化覆盖检查、文档回填。
- 证据：`Screenshots/QA_p0c|p0g|p0l|p0r|p0storm|p1perf/`。

## 2026-12-22 — 沙姆沙伊赫建筑：尺寸修正 + PBR 贴图
- `ArtSource/Blender/build_sinai.py` 按真实层高重建 `SM_Sinai_Building_A–D` 与 `SM_Sinai_Mosque`（阳台/窗框/拱窗/柱廊/穹顶/宣礼塔/女儿墙/屋顶设备，3 m 世界盒 UV），新增 `--only-buildings [--render]` 快速重建。
- 从 Poly Haven 下载 5 套 2K 墙面 PBR（`beige_wall_002 / red_plaster_weathered / plastered_wall / large_sandstone_blocks / concrete_wall_004`，见 `Tools/fetch_building_textures.py` 与 `RawAssets/PolyHaven/building_manifest.json`），由 `Tools/build_building_pbr.py` 导入 20 张贴图并重建 `M_BuildingPBR`（BaseColor×Tint×AO、RoughTex、NormalTex）。
- `AFuelWorld::GetBuildingPBRMID` 按槽位 `bldplaster/bldterracotta/bldwhite/bldsandstone/bldconcrete` 分派 PBR MID，Tint 按贴图实测均值提亮；SS10 城市布点前立面线 21.5 m / 第二排 48.5 m、棕榈列 68 棵。
- 验证：`Result: Succeeded`；单实例 R16/Q17（`Screenshots/QA_bld16c`、`QA_bld17c`）。细节见 `Docs/DesertMap_Defects_and_TechPlan.md` 第 11 节。

## 2026-12-22 — 地面 / 岩石 / 山体贴图密度回调
- 4K 贴图升级后 tile 过密导致地面与山体出现细碎噪点/重复条纹，本轮统一放宽世界 tile：地形沙粒 22→42 m、地形岩层 `RockTile` 14→36 m、崖壁/平顶山/石柱/巨石 `UVScale`（10.4 / 15 / 10 / 3.3 m per tile，原 2.9 / 8.2 / 3.0 / 2.5 m）、地面条带（峡谷地面 4.6→10、河床泥裂 5→10、盐碱地 6→12、碎石场 5→10、城市铺装 4→6、海岸砂石 24→32 m）、人行道/起点铺装 4→5/5.5 m。
- 改动：`Tools/upgrade_terrain_material.py`（重建 `M_SinaiTerrain`）+ `Source/FuelRace/FuelSinaiMap.cpp`；验证单实例格 `Screenshots/QA_dL1b`、`QA_dS1b`、`QA_dG9`、`QA_dN7`、`QA_dR16`、`QA_dQ17`，详见 `Docs/DesertMap_Defects_and_TechPlan.md` 第 12 节。
