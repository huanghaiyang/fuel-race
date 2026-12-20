# FUEL: AFTERBURN

> 原创致敬版 **开放世界越野竞速游戏** · Unreal Engine 5.9.0 + Blender 5.2.2 · Windows (Win64)
> 致敬 2006 年经典越野竞速游戏《Fuel》的「开放地形 + 极端天气 + 检查点冲刺」体验；全部名称、车辆、地图、模型、贴图、音频均为本工程原创，不含原作任何素材。

![Title](Screenshots/01_Title.png)

## 直接运行（打包版）

```
Run_FuelRace.bat            ← 推荐：自动把存档/日志重定向到 D 盘工程目录（Saved\PackagedUser）
Build\Windows\FuelRace.exe  ← 直接双击也可运行（存档写入系统用户目录）
```

- 打包产物位于 `Build\Windows\`（Windows Shipping，约 718 MB，IoStore + Pak；含车辆 HD 网格与 30 张 PBR 贴图）。
- 若从源码运行：先 `. D:\sgames\fuel-race\Tools\Env.ps1`，再 `& $env:UE_EDITOR_CMD D:\sgames\fuel-race\FuelRace.uproject -game -windowed -ResX=1920 -ResY=1080`。
- 需要 Windows 10/11 x64、支持 DirectX 12 (SM6) 的显卡。首次启动会编译着色器，请耐心等待。

## 操作

| 场景 | 按键 |
| --- | --- |
| 菜单 | `W`/`S` 或 `↑`/`↓` 导航；`A`/`D` 或 `←`/`→` 调整（车库切换车辆与涂装）；`Enter` 确认；`Esc` 返回 |
| 驾驶（比赛 / 自由骑） | `W`/`↑` 油门；`S`/`↓` 刹车/倒车；`A`/`D` 或 `←`/`→` 转向；`Space` 手刹漂移；`Shift` 氮气；`C` 切换镜头；`R` 复位到赛道/扶正；`Esc` 暂停 / 返回主菜单 |
| 自由骑专属 | `V` 切换天气（Clear → Sandstorm → Thunder → Blizzard） |

## 游戏内容

| 模块 | 内容 |
| --- | --- |
| 开放世界 **Prime Ridge** | 2.6 km × 2.6 km 连续地形：南部沙丘海、西部红岩峡谷、东部火山盆地、北部高山雪线，四周环形山墙封闭；含 41 个地标/道具（起终点门架、拱门岩、加油维修站、天文台、信号塔、风力发电机、集装箱、广告牌、仙人掌/松树/枯树/灌木、岩石群）与 25 层实例化植被/碎石散布 |
| 3 场赛事 | **CANYON RUSH**（2.54 km，1 圈，金色时刻，10 检查点，金标 01:44.000，奖金 3,000）<br>**STORM CHASE**（2.03 km，2 圈，雷暴，9 检查点，金标 02:08.000，奖金 4,200）<br>**WHITEOUT**（2.98 km，1 圈，暴雪，12 检查点，金标 02:32.000，奖金 5,600） |
| 极端天气 | CLEAR（金色时刻）/ SANDSTORM（沙尘暴，抓地 92%）/ THUNDERSTORM（雷雨 + 闪电 + 雨幕，抓地 82%）/ BLIZZARD（暴雪白雾 + 雪粒，抓地 72%）；天气实时插值，影响抓地、能见度、车灯、粒子与 HUD |
| AI 对手 | 每场 3 名 AI 车手（K. VOLKOV / S. ROURKE / M. ADEYEMI），技能与车辆各不相同，Pure-Pursuit 循迹 + 弯道降速 + 氮气策略 |
| 3 辆车 × 4 涂装 = 12 套外观 | **DUNE REAPER**（Baja 奖杯卡车，205 km/h）、**RIDGE BREAKER**（拉力 4×4，214 km/h）、**SAND VIPER**（中置引擎沙地 Buggy，198 km/h）；每车 4 种涂装，可在 GARAGE 实时旋转预览并即时切换。**车辆为高精度模型 + PBR 贴图集**：车身 9.7–13.4 万面、车轮 2.1–2.4 万面；每车 4096² BaseColor 涂装图集（4 套）+ 2048² Normal/ORM/Emissive 图集，车轮 1024² BaseColor/Normal/ORM 图集；车名、号码、赞助标、轮胎侧壁字等全部文字/徽标均为贴图绘制，**不做文字几何** |
| 自由探索 + 12 个燃料缓存 | FREE RIDE 模式全图自由行驶，12 个发光燃料缓存收集点（每个 +250 信用点，粒子+音效+横幅提示，集齐 12 个触发全图完成提示），小地图实时标注未收集缓存 |
| 存档 | 信用点、奖牌、个人最佳、已收集缓存、当前车辆与涂装自动保存（`Saved/SaveGames/FuelProfile`） |
| 界面 | 全自绘 Canvas 矢量风格 HUD：标题、车库、赛事选择（含路线图）、比赛 HUD（名次/圈数/计时/检查点/小地图/速度表/氮气环/状态标签/天气）、倒计时与 GO!、检查点横幅、暂停菜单、结算面板（用时/奖牌/名次/遥测/奖金） |
| 音频 | 引擎/风噪/氮气 3 条循环 + 雷声、检查点、完赛、4 个 UI 音效（全部程序化合成） |

## 截图

`Screenshots/` 目录（均为 1920×1080，自动试玩实拍）：

| 文件 | 内容 |
| --- | --- |
| `01_Title.png` | 标题菜单（实时 3D 展车背景） |
| `02_Garage.png` | 车库（车辆列表、涂装色板、性能面板、旋转展车） |
| `03_Events.png` | 赛事选择（赛事卡片 + 路线图） |
| `04_Race_Action.png` ~ `07_Race_Action.png` | CANYON RUSH 比赛实况（发车、128 km/h、途中、过弯） |
| `08_Results.png` | 完赛结算（银牌、P3/4、用时 01:46.743、+1,950 信用点、遥测） |
| `FreeRide/Auto_Free_{Clear,Sandstorm,Thunder,Blizzard}.png` | 自由骑 4 种天气 |
| `Event2_StormChase/Auto_Race_01..04.png` | STORM CHASE（雷暴 2 圈赛） |
| `Event3_Whiteout/Auto_Race_01..04.png` | WHITEOUT（暴雪赛，含 CHECKPOINT 横幅） |
| `Packaged/` | 打包版 Shipping 可执行文件的冒烟测试截图（自由骑四天气 + 主流程 01–07） |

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
FuelRace.exe -game -AutoDemo [-AutoMode=race|free] [-AutoEvent=0|1|2] [-AutoRaceTime=秒] [-AutoShotDir=截图目录]
```

- 默认（无 `-AutoMode`）：标题(2.8 s 截图) → 车库 → 赛事页 → 进入 CANYON RUSH 自动驾驶 → 3/9.5/17/25 s 抓拍 → 到达 `-AutoRaceTime`（默认约 34 s）或完赛时进入结算并截图 → 退出。
- `-AutoMode=race`：跳过菜单直接开始 `-AutoEvent` 指定赛事，抓拍 `Auto_Race_01..04`，完赛时抓拍 `Auto_Race_Result`。
- `-AutoMode=free`：直接进入自由骑，顺序拍 4 种天气 `Auto_Free_Clear/Sandstorm/Thunder/Blizzard`。
- 自动试玩使用独立存档槽 `FuelProfile_Auto`，不会污染玩家存档。

## 目录结构

```
Run_FuelRace.bat           一键启动打包版（存档/日志留在 D 盘）
FuelRace.uproject          工程文件（模块 FuelRace，依赖 ProceduralMeshComponent）
Source/FuelRace/           纯 C++ 游戏代码（无蓝图）：Types / World / Vehicle / GameMode / PlayerController+HUD / SaveGame
Config/                    DefaultEngine.ini（默认地图、GameMode、渲染设置）、DefaultGame.ini（项目信息、打包与 Cook 设置）
ArtSource/Blender/         Blender 程序化建模脚本（fr_lib / build_vehicles / vehicle_textures / render_vehicle_previews / build_world / gen_textures / gen_audio）+ .blend 源文件
ArtSource/Renders/         Blender Cycles 预览图（13 张，车辆 5 张为带 PBR 贴图的装轮美化图）
RawAssets/                 导入前原始资产：Meshes(27 FBX) / Textures(33 PNG：世界 3 + 车辆 PBR 30) / Audio(10 WAV)
Content/FuelRace/          UE 资产：Meshes / Textures / Materials / Audio / Maps/PrimeRidge
Tools/                     Env.ps1（环境脚本）、import_assets.py（导入/材质/地图）、verify_vehicle_assets.py（车辆资产校验）、ue_test.py
Screenshots/               自动试玩截图
Docs/                      Design.md（设计文档）、AssetPipeline.md（资产管线）、QA_Report.md（测试报告）
Build/                     Windows Shipping 打包产物
.tmp/                      构建与运行日志（临时文件）
AutoSDK/ .toolchain/       本地 MSVC 工具链（仅本机构建用，D 盘）
```

## 素材来源与版权声明

- **全部原创**：27 个 3D 模型由 `ArtSource/Blender/*.py` 在 Blender 5.2.2 中程序化建模并导出 FBX（车辆为高精度硬表面网格：车身 9.7–13.4 万面、车轮 2.1–2.4 万面）；33 张贴图（世界 3 张 + 车辆 PBR 贴图集 30 张）与 10 个音效由 numpy/PIL 程序化合成；所有材质在 UE 内由 `Tools/import_assets.py` 创建（含贴图驱动 PBR 主材质 `M_FuelVehiclePBR`）。车体全部文字与徽标（车名、号码、AFTERBURN、轮胎侧壁规格等）只存在于 BaseColor 贴图中，模型不含任何文字几何。
- **Fab 免费素材**：已按要求优先评估本机 Fab 缓存（`D:\unreal objects\VaultCache`），其中仅含奇幻/北欧/科幻主题内容包，与沙漠—高山越野竞速主题及自研程序化世界不匹配，故未引入；详见 `Docs/AssetPipeline.md` 第 6 节。
- **致敬声明**：本作为非商业粉丝致敬作品（fan tribute），与《Fuel》(2006) 及其版权方 Codemasters 无任何关联；游戏标题、车辆名、地名、品牌均为原创；未使用原作的模型、贴图、音频、音乐、UI、商标或任何受版权保护的内容。
- **磁盘约束**：所有游戏资源、缓存、临时文件均生成于 `D:\sgames\fuel-race\` 内，未向 C 盘下载或写入任何游戏资源。

## 已知限制

- 菜单与比赛没有背景音乐（仅有音效与引擎/风噪/氮气循环声）。
- 仅支持键鼠操作，无手柄映射/键位自定义。
- 单人游戏；AI 对手不会残影回放，个人最佳以计时数字记录。
- 画面无光线追踪硬件加速以外的画质选项菜单（使用项目默认 DX12 SM6 渲染设置）。