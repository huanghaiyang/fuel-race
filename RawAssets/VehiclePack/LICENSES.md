# P72 车辆资源包 — 来源与许可证清单

下载日期：2026-12-29（Asia/Shanghai）
工程：D:\sgames\fuel-race（FuelRace，UE 5.9）
说明：本清单逐款记录模型名称、来源 URL、作者、许可证、署名要求、本地路径、三角面数与贴图分辨率。
所有保留在本工程内的资产均为可商用许可；未达标/未下载项见末尾「未采用 / 未完成」。

## 1. Grab3D（CC0-1.0，无需署名）

- 站点：https://grab3d.com/
- 许可证：Creative Commons CC0 1.0 Universal（公有领域，可商用、可修改、可再分发，无需署名）
- 作者/来源：grab3d.com（程序化 Blender 生成，AI 辅助写代码，几何/贴图非 AI 直出）
- 下载方式：无登录直链，`https://grab3d.com/dl/<slug>/<slug>.glb` / `.fbx`
- 授权合规说明：CC0 不要求在游戏内 credits 署名；下方 credit 行仅作存档备查。

### 1.1 dune-buggy（短名 DuneBuggy，沙丘巴吉）
- 来源页面：https://grab3d.com/models/vehicles/dune-buggy/
- 下载直链：https://grab3d.com/dl/dune-buggy/dune-buggy.glb ；https://grab3d.com/dl/dune-buggy/dune-buggy.fbx
- 许可证：CC0-1.0
- 三角面数：13,945（manifest；拆分后车身 8,825 / 车轮合计 5,120）
- 贴图：PBR 2048px：basecolor / normal / ORM（metallic-roughness）；轮胎小贴图 64×256
- 本地路径：`RawAssets\VehiclePack\dune-buggy\`（.glb / .fbx / manifest.json / LICENSE.txt；Blender 拆分件 `blender\DuneBuggy_body.fbx`、`blender\DuneBuggy_wheel.fbx`）
- 朝向/车轮：front faces -Y；4 个车轮为独立对象，轴心在轮毂，绕局部 X 轴滚动；方向盘独立对象。
- 署名（备查，非强制）："Dune Buggy" by grab3d.com, CC0 1.0

### 1.2 rally-car（短名 RallyHatch，拉力掀背车）
- 来源页面：https://grab3d.com/models/vehicles/rally-car/
- 下载直链：https://grab3d.com/dl/rally-car/rally-car.glb ；https://grab3d.com/dl/rally-car/rally-car.fbx
- 许可证：CC0-1.0
- 三角面数：19,726（拆分后车身 14,606 / 车轮合计 5,120）
- 贴图：PBR 2048px：basecolor / normal / ORM；轮胎小贴图 64×256
- 本地路径：`RawAssets\VehiclePack\rally-car\`（拆分件 `blender\RallyHatch_body.fbx`、`blender\RallyHatch_wheel.fbx`）
- 朝向/车轮：front -Y；车轮独立，绕局部 X 轴滚动。
- 署名（备查）："Rally Car" by grab3d.com, CC0 1.0

### 1.3 1990s-off-roader（短名 TrailBlazer，90 年代越野四驱）
- 来源页面：https://grab3d.com/models/vehicles/off-road-4x4/
- 下载直链：https://grab3d.com/dl/1990s-off-roader/1990s-off-roader.glb ；https://grab3d.com/dl/1990s-off-roader/1990s-off-roader.fbx
- 许可证：CC0-1.0
- 三角面数：19,817（拆分后车身 14,585 / 车轮合计 5,232）
- 贴图：PBR 2048px：basecolor / normal / ORM；轮胎小贴图 64×256
- 本地路径：`RawAssets\VehiclePack\1990s-off-roader\`（拆分件 `blender\TrailBlazer_body.fbx`、`blender\TrailBlazer_wheel.fbx`；含备胎/雾灯独立件）
- 朝向/车轮：front -Y；车轮独立，绕局部 X 轴滚动。
- 署名（备查）："1990s Off-Roader" by grab3d.com, CC0 1.0

### 1.4 monster-truck（短名 MonsterTruck，巨轮大脚车）
- 来源页面：https://grab3d.com/models/vehicles/monster-truck/
- 下载直链：https://grab3d.com/dl/monster-truck/monster-truck.glb ；https://grab3d.com/dl/monster-truck/monster-truck.fbx
- 许可证：CC0-1.0
- 三角面数：19,973（拆分后车身 11,269 / 车轮合计 8,704）
- 贴图：PBR 2048px：basecolor / normal / ORM；轮胎小贴图 64×256
- 本地路径：`RawAssets\VehiclePack\monster-truck\`（拆分件 `blender\MonsterTruck_body.fbx`、`blender\MonsterTruck_wheel.fbx`）
- 朝向/车轮：front -Y；车轮独立，绕局部 X 轴滚动。
- 署名（备查）："Monster Truck" by grab3d.com, CC0 1.0

### 1.5 pickup-truck（短名 PickupTruck，双排皮卡）
- 来源页面：https://grab3d.com/models/vehicles/pickup-truck/
- 下载直链：https://grab3d.com/dl/pickup-truck/pickup-truck.glb ；https://grab3d.com/dl/pickup-truck/pickup-truck.fbx
- 许可证：CC0-1.0
- 三角面数：33,909（拆分后车身 21,813 / 车轮合计 12,096）
- 贴图：PBR 2048px：basecolor / normal / ORM（无独立轮胎小贴图）
- 本地路径：`RawAssets\VehiclePack\pickup-truck\`（拆分件 `blender\PickupTruck_body.fbx`、`blender\PickupTruck_wheel.fbx`；尾门独立件）
- 朝向/车轮：front -Y；车轮独立，绕局部 X 轴滚动。
- 署名（备查）："Pickup Truck" by grab3d.com, CC0 1.0

## 2. 未采用 / 未完成 / 受阻来源

### 2.1 vinish.dev 写实车系列（CC BY 4.0，未下载成功）
- 站点：https://vinish.dev/free-3d-models/realistic-cars
- 许可证：CC BY 4.0（可商用，需在 credits/关于页署名；样例："Boxy Off-Roader" by vinish.dev (https://vinish.dev/free-3d-models/), CC BY 4.0）
- 候选：Boxy Off-Roader 176,380 三角面；Luxury SUV 157,159；Muscle Coupe 140,620；Grand Tourer 130,382 等 12 款，带全内饰/独立车轮节点。
- 直链形态：`https://models.vinish.dev/realistic-cars/<slug>.glb`（无登录）
- 受阻原因：本机到 models.vinish.dev（Cloudflare，源站 LAX）实测速率约 0.5–15 B/s，25 秒仅收到 389–544 KB；Range/浏览器 UA/Referer 均无效。Boxy Off-Roader 仅残留不完整 GLB（544,768 / 约 5,009,344 字节），**不可用，未导入 UE**。
- 遗留：网络恢复后可重试直链下载；下载后需按本包同样流程拆分车轮、导入并在 credits 加 CC BY 署名。

### 2.2 Sketchfab（未采用）
- 大量 50 万–260 万三角面写实车，但官方下载需 OAuth token/登录；本机无账号凭据，无法直链下载。页面列出的 CC-BY 高模（如 Prototype Hypercar 1.056M 面）未获取文件。

### 2.3 Poly Haven（未采用）
- API 仅检索到 `covered_car`（车罩篷布车，12.5k 面），无可用裸露车身载具；其余为 HDRI/贴图/家具。

### 2.4 Khronos glTF-Sample-Assets CarConcept（探针，未纳入工程）
- 来源：https://github.com/KhronosGroup/glTF-Sample-Assets ，CarConcept（源自 Sketchfab CC0 模型 by Unity Fan，Khronos 优化；仓库示例资产通常按 CC-BY 4.0 发布，未在本包内采用）。
- 探针文件（仅存于 `.tmp\p72\D\probe\CarConcept.glb`，未进 RawAssets/Content）：213,347 三角面，97 网格；贴图混合分辨率（1×2048²、2×1024²、其余 512/128/64）。
- 未采用原因：车身带 Khronos/3D Commerce 标志贴图（商标问题）；贴图以小尺寸组为主，缺 2K 整车 albedo；需进一步清理商标后再评估。

### 2.5 其他
- TurboSquid / CGTrader / RenderHub / 本站免费高模：多为付费、Editorial 受限或需登录/Extended Use 授权，未获取。
- Kenney / Quaternius：风格化低模，按要求明确不采用。
- GitHub 仓库检索：未发现许可证干净、可直链获取的 50k+ 写实车模型仓库。

## 3. 合规备注
- 本包 5 款均为 CC0，无品牌标识、无文字/徽章（manifest 注明 "no brand, no text"），可直接商用。
- 若后续补入 vinish.dev 或 CC-BY 模型，必须在游戏 credits/关于页保留对应署名文本，并在本清单登记。
- 本次未修改任何 `Source\FuelRace\*.cpp/.h`；未改动 `ScatterPerAsset.ini` 的 `[SM_FH_QuiverTree02]`；未覆盖既有 Content 资产（新资产仅落在 `Content\FuelRace\Vehicles\Pack\`）。
