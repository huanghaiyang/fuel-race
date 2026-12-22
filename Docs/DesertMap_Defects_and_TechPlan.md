# FUEL: AFTERBURN — 西奈沙漠地图与游戏体验缺陷分析及技术改进方案

| 项目 | 内容 |
|---|---|
| 版本 | v1.0（2026-12-21） |
| 代码基线 | `master` @ `3daba80`（`refactor(map): split map code out of FuelWorld into per-map actors`） |
| 适用工程 | `D:\sgames\fuel-race`（UE 5.9.0 C++ 工程 `FuelRace.uproject`，FUEL: AFTERBURN） |
| 评估范围 | 西奈沙漠拉力（SS1–SS10，4 km×4 km）、Prime Ridge 地图、赛场/车辆/沙暴/UI/输入/存档/构建与测试流程 |
| 证据来源 | 源码静态审查；`Docs/QA_Report.md` 实测数据；`Screenshots/SinaiQA_v7` 整图 10 赛段实拍；`Screenshots/DevCell_split/Cell_Q10.png`（地图代码拆分后的单格实拍，画面与拆分前一致）；`Screenshots/Photo`、`Screenshots/Packaged`、`Screenshots/UI_zh` |
| 说明 | 本报告只列**当前仍存在的不足与缺陷**；已完成并验收的能力见 §1.2。截图为 2560×1440 实机画面，文中所述“实拍可见”均指上述截图中的直接观察。 |

---

## 1. 结论摘要

### 1.1 一句话结论

工程的**功能闭环**已经跑通（10 赛段、4K/2K/1K 贴图切换、高级渲染逐项开关、全场景碰撞 + 可撞飞小件、手柄、中文、沙暴引擎原型、开发网格、地图代码拆分），但距离“效果图级写实 + 商业级拉力游戏体验”仍有明显差距；**最大的四类短板**是：

1. **地表与道路的材质融合/细节密度不足**：3.9 m 地形网格，沙地/盐壳/岩壁硬切边界，路面 Ribbon 与两侧地形颜色质感脱节，干河床与碎石段缺少石块、车辙与颠簸细节；
2. **场景资产质量与密度不足**：终点城市为方盒+窗格贴图楼，棕榈卡通且排布均匀，粉白水马成排重复，看台/营地离赛道 28.8–33.8 m 行驶中几乎不可见，缺少地标与生活痕迹；
3. **赛段叙事与命名不符**：SS04 标称“红海海岸”但实拍完全无海、无海岸线；SS05“干河床”赛道几乎无石；峡谷/山体偏程序化摆件，背光面死黑；
4. **性能与体验深度不足**：RTX 3060 Laptop 2560×1440 下 ULTRA 仅 15–21 FPS、沙暴引擎单帧约 31.3 ms（CPU 原型）、车与车无碰撞、无音乐、无键位重映射、PR 环线 AI 220 s 内无法完赛、Credits 只进不出。

### 1.2 已具备、不再列为缺陷的能力

- 西奈 10 赛段点对点拉力路线（含检查点、奖牌、最佳成绩、3 名 AI 对手）。
- 贴图清晰度 1K/2K/4K 切换（`TextureClarity`），旧低分辨率贴图保留；高级渲染（GI、反射、虚拟阴影、抗锯齿 TSR 档位、运动模糊、视距、后处理）逐项可调/可关。
- 全场景碰撞（3230 个碰撞体）与 689 个可撞飞小件；崎岖路面翘头翘尾已修复；车辆穿透地形已修复。
- 键盘/手柄完整映射（含虚拟 XInput 验证）；简体中文 UI（内置约 350 条对照表）。
- 沙暴引擎（风场、飞沙走石、龙卷风、地表沙粒堆积）已在 Clear/Sandstorm/Thunder/Blizzard 天气中使用。
- 开发模式 19×20 网格矩阵标记 + 单格瞬移截图工具（`-AutoMode=cell`），支持“哪里有问题改哪里”的定点回归。
- 地图代码已按地图拆分：`AFuelSinaiMap`（`FuelSinaiMap.h/.cpp`）与 `AFuelPrimeMap`（`FuelPrimeMap.h/.cpp`），`AFuelWorld` 只保留共享服务（光照、天气、碰撞、粒子、沙暴）。

### 1.3 Top 10 速览（详见 §3 / §4）

| 排名 | 编号 | 缺陷 | 严重度 | 优先级 | 修复要点 |
|---|---|---|---|---|---|
| 1 | M-02 / M-05 | 地表群系硬切边界、路面 Ribbon 与地形脱节 | S1 | P0 | RVT + 高度/坡度/噪声混合；路肩过渡带 + 碎石散落带 |
| 2 | M-08 / M-09 | 山体岩壁形态单一、峡谷背光死黑 | S1 | P0 | 扫描级岩体/台地资产 + 补光与阴影调校 |
| 3 | M-11 / M-12 | SS04 红海海岸看不到海，海面静态平面 | S1 | P0 | 路线贴海 + 水面材质（法线/菲涅尔/岸线泡沫）+ 湿沙带 |
| 4 | M-13 / M-14 | 终点城市建筑方盒化、缺少街道设施 | S1 | P0 | 模块化城市 Kit + 铺装/路缘/招牌/静态车 |
| 5 | M-16 / M-17 | 看台离赛道 30 m 不可见、水马护栏重复 | S1 | P0 | 道具移近直道 + 真实护栏件多样性 + 地标 |
| 6 | M-19 | 沙尘 billboard 多边形感强并遮挡镜头 | S1 | P0 | 软粒子 Depth Fade + 近相机淡出 + 缩小尺寸 |
| 7 | M-06 | 各赛段专属路面特征缺失（干河床无石、碎石段无碎石） | S1 | P0 | 按赛段参数化碎石/车辙/盐壳裂纹 |
| 8 | M-24 / E-02 | 1440p ULTRA 15–21 FPS；沙暴 CPU 31.3 ms/帧 | S1 | P0→P1 | 先保底（Nanite 评估/贴图 LOD/粒子预算），再迁 RDG Compute |
| 9 | G-02 / G-03 | 车与车无碰撞；PR 环线 AI 220 s 未完赛且不被记录 | S1 | P1 | 车-车互推 + AI 完赛保底/容错 |
| 10 | G-05 / G-07 / G-10 | Credits 无消费出口、无音乐、无键位重映射与 FOV | S2 | P1 | 经济系统、配乐、输入与镜头选项 |

---

## 2. 评估方法与分级定义

### 2.1 方法

- **源码**：逐文件核对实现（`Source/FuelRace/` 共 13 组模块，见附录 C），确认功能缺口与硬编码约束，而非猜测。
- **实拍**：以 `Screenshots/SinaiQA_v7` 为最新整图逐赛段画面（SS03、SS04、SS05、SS10 等）；地图代码拆分后以 `Screenshots/DevCell_split/Cell_Q10.png` 对照拆分前 `DevCell_q10/Cell_Q10.png`，确认拆分未改变观感。
- **量化数据**：取自 `Docs/QA_Report.md` 的实测记录（FPS、沙暴分项耗时、营地离路距离、碰撞体数量等）以及构建日志（`World built: 300 terrain cells, 123 props, 25 scatter comps, 12 caches, 3230 colliders (689 knockable props)`）。

### 2.2 严重度

| 级别 | 含义 | 判定标准 |
|---|---|---|
| **S1** | 明显缺陷 / 高可感知 | 普通玩家在正常游玩 1 分钟内即可察觉，或直接影响可玩性/性能 |
| **S2** | 中等缺陷 | 影响写实度或体验深度，但不阻断游玩 |
| **S3** | 打磨项 | 细节优化，可作为后续迭代 |

### 2.3 优先级与工作量

| 优先级 | 含义 | 目标周期 |
|---|---|---|
| **P0** | 第一批必须改完：观感大项 + 性能保底 | 2 周内 |
| **P1** | 第二批：系统深度、玩法闭环、GPU 化 | 2–4 周 |
| **P2** | 长期：系统扩展与工程治理 | 1–2 个月 |

工作量：**S** ≤ 1 天；**M** 2–4 天；**L** 1–2 周；**XL** > 2 周。

---

## 3. 沙漠地图缺陷清单（M 系列：场景 / 美术 / 性能）

### 3.1 总表

| 编号 | 类别 | 缺陷 | 严重度 | 主要代码落点 |
|---|---|---|---|---|
| M-01 | 地形 | 地形顶点密度不足，沙丘/冲沟尺度偏平 | S2 | `FuelSinaiMap::BuildTerrain`、`FuelTypes.h`（`SinaiTerrainCells=1024`） |
| M-02 | 地形 | 沙地/盐壳/岩壁材质硬切，无自然过渡 | S1 | `FuelSinaiMap::MakeSurfaceMID`、地形材质 |
| M-03 | 地形 | 地表贴图平铺感、陡坡拉伸 | S2 | 地形材质/UV |
| M-04 | 地形 | 4×4 分块全量 ProceduralMesh，无 LOD/HLOD，远景剪影单薄 | S2 | `FuelSinaiMap`（`TerrainChunks`） |
| M-05 | 道路 | 路面 Ribbon 与地形脱节、路肩生硬 | S1 | `FuelSinaiMap::BuildRoad`、`M_SinaiRoad` |
| M-06 | 道路 | 赛段专属路面特征缺失（SS5 无石、SS9 缺碎石/车辙、SS6 缺盐壳裂纹、SS1 缺公路氛围） | S1 | `FuelSinaiMap::BuildRoad/BuildOverlays/BuildProps` |
| M-07 | 道路 | 胎痕系统规模有限（512 段环形缓冲），无风蚀淡出 | S3 | `FuelSinaiMap::UpdateTireTracks`、`M_TireTrack` |
| M-08 | 山体 | 台地/锥形山形态重复，岩体偏“摆件” | S1 | `FuelSinaiMap::BuildProps`、`FuelWorld::SpawnPropAt` |
| M-09 | 山体 | 峡谷背光面死黑、陡坡贴图拉伸 | S1 | 光照 `FuelWorld::BuildLighting`、岩壁材质 |
| M-10 | 山体 | 岩石摆件重复、比例与 Mesa 不协调 | S2 | `NudgeRocksClearOfRoute`、`RegisterRockISM` |
| M-11 | 海岸 | SS04 红海海岸实拍无海、无海岸线 | S1 | `FuelSinaiMap::BuildSea`、路线采样 `FFuelSinaiRouteSampler` |
| M-12 | 海岸 | 海面为静态平面网格，无波浪/岸线泡沫/湿沙 | S2 | `SeaMesh`、海面材质 |
| M-13 | 城市 | 终点建筑为方盒+窗格贴图，缺少建筑细部 | S1 | SS10 城市布景、城市贴图集 |
| M-14 | 城市 | 人行道/路缘/斑马线/车流/招牌/遮阳棚缺失，楼体与沙地直接相接 | S1 | SS10 布景 |
| M-15 | 植被 | 棕榈卡通化、间距均匀；缺少灌木/枯草层次 | S2 | 植被网格与散布 |
| M-16 | 道具 | 看台/营地离赛道 28.8–33.8 m，行驶中不可见 | S1 | 营地/看台布点（日志 `Camp ... tentOffRoute`） |
| M-17 | 道具 | 粉白水马成排重复，缺少真实护栏件 | S1 | `BuildProps`、护栏贴图 |
| M-18 | 道具 | 旗帜静态姿态，未与风向/沙暴联动（待增强） | S3 | 旗帜材质（WPO）与 `Sandstorm` 风向 |
| M-19 | 特效 | 沙尘 billboard 多边形感强并大面积遮挡镜头 | S1 | `FuelWorld` 烟团池、`FuelSandbox` 粒子 |
| M-20 | 特效 | 单龙卷风、CPU 模拟 31.3 ms/帧、沙床道路掩码陈旧 | S2 | `FuelSandbox`（`StepWindAndFlux/StepSand/StepTwister`） |
| M-21 | 光照 | 天空无云、无昼夜、四种天气差异小 | S2 | `FuelWorld::BuildLighting/SetWeather`、`MakeWeatherParams` |
| M-22 | 地标 | 10 赛段缺少可辨识地标与导航参照物 | S2 | `BuildProps` |
| M-23 | 密度 | 赛道两侧装饰物/生活痕迹密度低于效果图 | S2 | `BuildProps`、`SinaiISMs` |
| M-24 | 性能 | 1440p ULTRA 15–21 FPS；无 Nanite；4K 贴图显存压力 | S1 | `FuelGraphics::Apply`、`Config/DefaultEngine.ini` |
| M-25 | 架构 | 地形/海面/道路均为运行时 ProceduralMesh，不可用 Nanite/Static LOD | S2 | `FuelSinaiMap`（4 类 ProceduralMesh 组件） |

### 3.2 逐条说明

#### M-01 地形精度与起伏尺度不足（S2）
- **现象**：地形为 1025² 顶点（3.906 m 网格）的 Gaea 高度场，主体大形态成立，但赛道外 50 m 范围内缺少 2–5 m 尺度的沙丘脊线、风蚀沟、冲刷槽；SS02 沙丘高速段与 SS08 迷宫沙丘的“密集沙丘 + 多变弯道”在车视角读不出来。
- **根因**：`SinaiTerrainCells=1024`，4×4 分块 ProceduralMesh；高度图分辨率决定最小可表达地貌约 8–12 m（至少 2–3 个顶点才形成一条脊）。
- **改进**：P1 提升高度场有效细节（Gaea 重导 2048² 走廊叠加高频噪声层，或对赛道两侧 80 m 带做局部加密网格）；SS02/SS08 在走廊整形阶段显式刻出 3–6 m 高的沙丘序列。
- **验收**：SS02/SS08 实拍车视角可见连续沙丘脊线 ≥ 5 条；走廊外 30 m 带内高度起伏标准差 ≥ 1.5 m。

#### M-02 群系/材质硬切边界（S1）
- **现象**：`SinaiQA_v7/SS05_Stage.png` 中，赛道路面两侧的白色盐壳与橘色沙地直接以硬边相接，无过渡带；同一帧里沙、盐、岩三层材质像拼贴色块，与效果图的自然沉积过渡差异极大。
- **根因**：当前分层主要依赖顶点色 / 区域掩码切换 `MakeSurfaceMID` 材质，没有“高度 + 坡度 + 噪声扰动”的连续混合权重；MACRO/MICRO 变化缺失。
- **改进**：引入 Runtime Virtual Texture（RVT）输出 BaseColor/Normal/Roughness，或改为单一主地形材质内做多层 `LandscapeLayer`/高度混合（沙→砾石→盐壳→岩壁，按坡度阈值 28°、曲率、低频噪声 ±6 m 位移扰动边界）；盐壳边缘叠加积盐白边。
- **验收**：SS05、SS06 实拍任意材质边界过渡带 ≥ 3 m 宽渐变，无 1 像素级硬边；同屏最多 4 层混合且无重复平铺。

#### M-03 贴图平铺感与陡坡拉伸（S2）
- **现象**：`SinaiQA_v7/SS05_Stage.png` 远景山体表面出现规则条纹/拉伸；大平面沙地近景缺少 4K 级颗粒细节，中景出现重复 tile。
- **根因**：UV 按平面投影，陡坡上被压缩拉长；缺少 triplanar/世界对齐混合与宏变化（macro variation）。
- **改进**：地形材质中加入 World-Aligned/Triplanar 分量（按法线 Z 权重混合），叠加两层不同尺度的 Macro Noise 打散重复；4K 贴图按 `TextureClarity` 分级通过 Texture LOD Group 生效。
- **验收**：坡面拉伸面积比 ≤ 1.5×；1080p 下 100 m 内无可辨识的重复 tile。

#### M-04 地形无 LOD / 远景单薄（S2）
- **现象**：4 km 视距下远景山脊轮廓单调，仅有 PixelDepth 衰减（5000→50000 cm）压制摩尔纹，未做 LOD/HLOD。
- **根因**：4×4 分块是一次性全量 ProceduralMesh，无 LOD 链，`r.Nanite.ProjectEnabled=False`。
- **改进**：P1 将地形烘焙为 StaticMesh / Landscape（开 Nanite 或 4 级 LOD），远景用 HLOD 合并；保留开发模式网格。  
- **验收**：4 km 视距下地平线无可见网格折线；远景 draw 调用下降 ≥ 50%。

#### M-05 路面 Ribbon 与地形脱节（S1）
- **现象**：`SS04_Stage.png`、`SS05_Stage.png` 中路面是一条均匀橘褐色带，边界刀切般锐利，颜色/质感与两侧地形不连续；`SS05` 的路面明显“浮”在斑驳的盐壳/沙地上，像一条贴上去的塑料带。
- **根因**：`BuildRoad` 生成 10 段独立 Ribbon 网格 + 独立材质（`M_SinaiRoad`），只做了 UV 越界混合与 5 列路肩顶点色（P0 轮），未与地形材质共享混合逻辑，也未在路肩生成散落碎石/沙土堆。
- **改进**：① 路肩外侧 2–6 m 增加过渡带（顶点色/alpha 渐变到地形材质）；② 路面材质与地形共用 RVT 采样；③ 路肩程序化散落小石（HISM，按赛段参数 0.05–0.35 m）；④ 路面增加边缘破损/积沙遮罩（风积沙在弯道内侧堆积）。
- **验收**：SS04/SS05 实拍路缘无硬边；弯道内侧有可见积沙/碎石带；路面与地形过渡区宽度 ≥ 2 m。

#### M-06 赛段专属路面特征缺失（S1）
- **现象**：
  - SS05 干河床：设计为“多石块与颠簸跳跃”，实拍（`SS05_Stage.png`）赛道面几乎无石，只有光滑色带；
  - SS09 碎石攻击段：设计为“碎石、车辙、强颠簸”，实际碎石密度低，缺少深车辙；
  - SS06 盐湖盐碱地：缺少龟裂盐壳纹理与局部强反光；
  - SS01 起点：公路式高速起跑缺少清晰公路标线（白/黄线）、起点拱门与出发区围挡氛围；
  - SS03 岩石峡谷：碎石路走线提示不足。
- **根因**：路面材质/叠加层为全局统一，未按赛段索引切换参数；`BuildOverlays` 只做少量贴花。
- **改进**：为 10 个赛段建立参数表（碎石密度/尺寸、车辙深度、盐壳权重、标线类型、扬尘系数），在 `BuildRoad/BuildOverlays/BuildProps` 中按 `Stage` 驱动；砾石与车辙用顶点偏移做出可感知的 3–6 cm 高频起伏（配合轮胎悬挂）。
- **验收**：每赛段与效果图对照项逐条通过：SS1 有 3 类标线；SS5 车道内 8–15 块 0.2–0.6 m 可碰撞石（不挡 AI 线）；SS6 盐壳覆盖率 ≥ 60%；SS9 车辙覆盖 ≥ 30% 路面且碎石带明显。

#### M-07 胎痕系统规模有限（S3）
- **现象**：`M_TireTrack` 采用 8192 顶点环形缓冲、512 段 × 23 cm，长距离行驶后旧痕迹被覆盖；缺少风蚀变淡、深浅分层。
- **改进**：保留环形缓冲但加长到 1024–2048 段，按年龄做 alpha/粗糙度衰减；沙地遇风加速淡出，盐湖保留更久。
- **验收**：连续 800 m 行驶后起点胎痕仍可辨；沙暴后 10 s 内旧痕明显变淡。

#### M-08 山体/岩体形态单一（S1）
- **现象**：`SS04_Stage.png` 中远景连续出现同款橘红色锥形山（像蛋糕模具）；`SS05_Stage.png` 左侧红岩台地顶部平坦、层理规整但边缘方整；山体整体像“摆在沙上的棋子”，缺少与地面相连的碎石裙（talus）、冲积扇和风化过渡。
- **根因**：Prop 化的岩体网格数量少，缩放/旋转变化不足；台地没有裙边碎石与沙丘爬升。
- **改进**：引入 6–10 个扫描级/高模岩体与台地资产（Poly Haven / Gaea 导出 OBJ 高模，Nanite 开启）；每个台地底部自动生成碎石裙与原位高度过渡；锥形山减少并拉开距离，改为有走向的山脊。
- **验收**：SS04/SS05 同屏无 3 个以上明显同形岩体；所有大岩体底部有 ≥ 2 m 宽碎石裙并与地形平滑衔接。

#### M-09 峡谷背光死黑（S1）
- **现象**：`SS03_Stage.png` 右上方峡谷岩壁背光面几乎纯黑，丢失全部岩壁细节；整帧明暗对比过大，路面只靠车灯/贴图提亮。
- **根因**：强直射光 + 深阴影；SkyLight/环境补光与岩壁材质反照率偏暗；Lumen 在低档位下间接光弱。
- **改进**：提高 SkyLight 强度与 Indirect Lighting 贡献，岩壁材质增加低频法线/粗糙度变化；对峡谷段设置局部补光（Rect Light 或 sky portal 思路）；阴影级联/接触阴影调优；SS03 材质反照率下限提高到 0.08–0.12。
- **验收**：SS03 实拍背光面平均灰度 ≥ 25/255，可辨识层理；车灯关闭时岩壁仍可读。

#### M-10 岩石摆件重复与比例问题（S2）
- **现象**：SS05 左侧地面散落黑色小石块，与远处巨大红岩台地比例/材质不统一；岩石材质更像深色塑料而非沉积岩。
- **改进**：按赛段选岩石调色板（红砂岩石/浅色石灰岩/盐壳碎块），尺寸分层（0.1–0.3 m 小石、0.5–1.5 m 中石、3 m+ 巨石的散布密度曲线），并从 Poly Haven 替换为写实 PBR 岩体。
- **验收**：近景中石/小石与地表材质反射率一致（视觉无色差）；同一赛段岩石网格种类 ≥ 4。

#### M-11 红海海岸名不副实（S1，最高优先的叙事缺陷）
- **现象**：`SinaiQA_v7/SS04_Stage.png` 标注 `SS4 · RED SEA COAST`，画面中只有沙丘、稀疏棕榈、粉白水马和红色远山，**完全看不到红海、海岸线、沙滩或海水**；玩家无法从画面感知“海岸”设定。
- **根因**：`FFuelSinaiRouteSampler` 的 SS04 路线与 `BuildSea` 生成的 `SeaMesh` 相对位置过远（视线被沙丘遮挡），或海面位于赛道背后；海面本身又无视觉吸引力。
- **改进**：① 调整 SS04 走廊/采样点，使赛道贴近海岸线 40–120 m 并让海面位于行进方向左侧/右侧可视区；② `SeaMesh` 改用带波浪法线的水面材质（双法线滚动 + 菲涅尔 + 深浅水色 + 岸线泡沫带 + 湿沙渐变）；③ 海岸加礁石、渔船/灯塔等布景。
- **验收**：SS04 任一 checkpoint 前 100 m 实拍画面中，海面占比 ≥ 1/4 且可见浪线；岸线有泡沫/湿沙过渡。

#### M-12 海面材质缺失（S2）
- **现象**：海面是静态平面网格（`SeaMesh`，`NoCollision`、`CastShadow=false`），无波浪动画、无反射高光、无岸线泡沫。
- **改进**：自定义水面 Material（Two-sided Foliage/Translucent 或 Opaque 方案）：Gerstner/双层法线滚动、屏幕空间反射或 Lumen 反射、深度过渡泡沫、浅水透色；加入少量浮标/浪花粒子。
- **验收**：1080p 实拍海面有可见波光与岸线浪花；相机移动时法线滚动连续无接缝。

#### M-13 终点城市建筑方盒化（S1）
- **现象**：`SinaiQA_v7/SS10_Stage.png` 中沙姆沙伊赫终点两侧建筑为纯方盒贴窗格贴图：无屋顶设备、裙楼、阳台、遮阳棚、橱窗、招牌；楼体高度与立面重复；白楼/深色玻璃楼两三种纹理交替；与“城市与沙漠交界”的效果图差距明显。
- **改进**：用 Blender 构建模块化城市 Kit（8–12 个模块：底商段 4–5 m、住宅标准层、顶层女儿墙、屋顶水箱/空调/天线、遮阳棚、阳台栏杆、竖向招牌、橱窗），贴图升级为 PBR（含 AO/粗糙度）；道路两侧做连续街墙，天际线分成 3 个高度梯度；楼体开窗比例与真实度假城市一致。
- **验收**：SS10 实拍中 100% 建筑含 ≥ 3 种附加构件（屋顶/裙楼/棚/招牌等）；无同款纹理连续 3 栋以上；天际线有多层高度变化。

#### M-14 城市街道设施与铺装缺失（S1）
- **现象**：SS10 已有路灯杆、棕榈、旗帜、水马，但**没有路缘石、人行道、斑马线、街角广场、停放车辆、摊位、行人、店铺招牌与遮阳棚**；建筑直接立在沙地上，缺少“城市铺装 → 沙地”的过渡，城市像沙漠里摆了几栋楼。
- **改进**：终点 600 m 范围铺设沥青/花砖人行道与路缘、斑马线、环岛/检查站广场；放置 4–6 辆静态车、2–3 个带棚摊位、观众人群（相机面片/低模人物）；建筑前场用铺装+矮绿篱；城市边缘用 30 m 绿化/围栏/沙丘过渡带收边。
- **验收**：SS10 实拍路面两侧连续存在路缘与人行道；画面中静态车/摊位/观众等“人味”元素 ≥ 10 处。

#### M-15 植被卡通化（S2）
- **现象**：`SS10_Stage.png`、`SS04_Stage.png` 的棕榈树为低模大叶片平面 + 圆柱截段树干，树冠形态单一，沿路等距排布，像路标而非植物。
- **改进**：换用更高精度棕榈（羽状叶 3 层 LOD/贴图 α），增加 3 种高度/倾斜变化与随机旋转；加入棕榈丛、灌木、枯草风滚草；给叶片加风动 WPO 材质，沙暴时统一受风。
- **验收**：SS10 棕榈无等距重复感（间距抖动 ≥ ±25%）；至少 3 种植物类别同屏；沙暴中植物有可见摆动。

#### M-16 看台/营地远离赛道（S1）
- **现象**：启动日志显示 6 个营地帐篷 `tentOffRoute` 分别为 30.9 / 33.8 / 30.7 / 28.8 / 32.9 / 32.7 m（SS4/SS6/SS9）。在车追尾视角下（视距短、沙丘遮挡）这些看台/营地几乎不可见，等于花钱做了模型却看不到。
- **根因**：上一轮碰撞净空修复把营地整体外推到直道外侧，但未考虑视觉可见距离。
- **改进**：看台布置在直道/缓弯外侧 8–15 m，朝向赛道；配合旗阵、观众贴图密度、彩旗绳、停放的皮卡/维修帐篷形成“拉力营地”；若受净空限制，则改为看台贴近、帐篷退后、由观众面片承担近景。
- **验收**：SS4/SS6/SS9 checkpoint 前 50 m 直道处，看台/营地进入画面且占屏宽 ≥ 15%；`tentOffRoute` 看台项 ≤ 15 m。

#### M-17 护栏/水马重复（S1）
- **现象**：`SS04_Stage.png`、`SS10_Stage.png` 两侧都是同一种粉白斜纹水马连续排列，间隔与角度单调，塑料感强，像临时施工围挡而非拉力赛。
- **改进**：用 4 类真实护栏件替换：混凝土防撞墙（Jersey barrier）、轮胎墙（堆叠 2–3 层）、草捆、沙袋/金属护栏；每类配磨损/贴纸/赞助商贴花；弯道外侧用红色箭头板与观众围绳，危险处用黄黑警示。保留可撞飞逻辑的少数轻质件（锥桶、塑料水马）。
- **验收**：单个赛段内护栏件种类 ≥ 3；同款连续长度 ≤ 60 m；SS04/SS10 无整屏粉白条纹。

#### M-18 旗帜动态不足（S3，待增强）
- **现象**：路旗、终点旗为静态网格姿态；强风/沙暴天气下缺少飘动与方向联动。
- **改进**：旗帜材质使用 WPO 顶点动画（噪声位移 + 风向偏置），由 `AFuelWorld` 的天气风向驱动；沙暴时抖动频率/幅度提升；可加 1–2 条长彩旗绳横跨赛道。
- **验收**：沙暴天气旗帜摆幅 ≥ 15°；Clear 天气保持轻微摆动。

#### M-19 沙尘 billboard 多边形感与遮挡（S1）
- **现象**：`SinaiQA_v7/SS03_Stage.png` 画面中下部出现大块半透明扇形/圆形贴片（约 4–6 个巨大 billboard），边缘硬、呈规则多边形（能看出球体/圆形面片轮廓），直接遮挡赛车尾部与路面；`SS02`/`SS04` 亦有类似淡色圆片。
- **根因**：烟团池用 InstancedStaticMesh 的平面/球贴片（`BuildPuffPools`/`UpdatePuffPool`），无 Depth Fade 软粒子、无近相机淡出；尺寸偏大、重叠后叠加成“透明塑料罩”。
- **改进**：① 材质启用 Soft Particle（Depth Fade），近相机 150–400 cm 淡出；② 限制单帧近景大尺寸 puff 数量，按距离降尺度；③ 改用 3 层不同贴图（细尘、烟尘、大沙雾）随机旋转；④ 与场景雾/体积雾配合，降低纯 billboard 依赖；⑤ 沙暴时再启用更高密度。
- **验收**：SS03 实拍无 > 20% 屏幕面积的半透明遮挡；任意单块 billboard 边缘不可见多边形轮廓；遮挡路面面积 ≤ 10%。

#### M-20 沙暴/龙卷风系统现状（S2）
- **现象与数据**：① 单龙卷风（`tornados=1`）；② CPU 模拟实测引擎 ema ≈ 31.3 ms/帧：wind 7.2 + sand 4.5 + fluid 10.4 + twister 4.9 + upload 4.4；`StormQA` 平均 27.7 ms（36.2 fps）；③ 沙床随相机滚动时，道路掩码只在显示顶点层重算，模拟网格沿用旧掩码（可能出现沙埋路面与视觉不一致）；④ 龙卷风此前多轮返工，体积感与颜色真实度仍是弱项；⑤ 调试开关 `-SbNoVol/-SbNoTwister/-SbDebugTwister` 说明部分效果仍属试验状态。
- **改进**：P0 先做预算控制（分辨率/粒子数随画质档位缩放），P1 将风场、流体、沙床、龙卷风迁 RDG Compute Shader，CPU 只做少量参数与读回；多龙卷风参数化；道路掩码在模拟网格同步更新。
- **验收**：沙暴引擎单帧 ≤ 20 ms（P0）→ ≤ 8 ms（P1 GPU）；可同时生成 2–3 条龙卷风无明显掉帧；滚动前后路面掩码一致（日志/截图对比）。

#### M-21 天空与光照单调（S2）
- **现象**：实拍天空为均匀蓝/灰渐变，无云、无体积感；四种天气主要靠雾色与粒子区分；无昼夜或时段变化。光照方向固定，长阴影与沙丘明暗面对比强。
- **改进**：接入体积云（SkyAtmosphere + Volumetric Cloud）与太阳角度控制，提供“正午 / 黄昏 / 沙暴前”3 个时段；天气过渡用 20–40 s 插值；终点城市可用黄昏灯光强化氛围。
- **验收**：白天/黄昏/沙暴三套截图剪影与色温明显不同；天空存在体积云。

#### M-22 缺少地标与导航参照（S2）
- **现象**：10 赛段之间视觉区分度不足，路上很少有“一眼知道到哪了”的地标；小地图之外缺少远景参照。
- **改进**：每赛段布置 1–2 个地标（SS1 起点拱门+观众台、SS3 峡谷天然石门、SS4 红海灯塔/渔船、SS5 干河床大岩拱、SS6 盐湖风车/盐堆、SS7 山顶雷达站/观景塔、SS8 迷宫旗阵/岩石拱、SS9 废车/工程车、SS10 终点塔+城市天际线），并保证在 300–500 m 外可见其剪影。
- **验收**：10 赛段逐一截图可各指出 ≥ 1 个专属地标；地标在 500 m 处可辨识轮廓。

#### M-23 装饰密度低于效果图（S2）
- **现象**：路两侧除水马、路牌、少量棕榈外大面积留白；缺轮胎堆、木箱、油桶、工具车、观众、帐篷、围网、电线杆、远处车队扬尘等“拉力赛现场”元素。
- **改进**：建立“赛道走廊道具散布规则”（直道密集、弯道外侧密集、峡谷内稀疏；禁止进入 8.8 m 净空）；在 `BuildProps` 增加程序化散布层（HISM），连同可撞飞件一起注册碰撞。
- **验收**：走廊 15 m 内道具密度较当前提升 ≥ 2×；单格实拍（如 Q10）画面中可见道具 ≥ 15 件。

#### M-24 性能不达标（S1）
- **现象与数据**：RTX 3060 Laptop、2560×1440：ULTRA 约 15–21 FPS，HIGH 约 25 FPS，LOW 约 58 FPS；无硬件光追，仅 Lumen 软件光追 + DX12 SM6；`r.Nanite.ProjectEnabled=False`；125 张纹理（含 4K）常驻显存；3230 碰撞体与 689 可撞飞件每帧更新；6 个碰撞足迹岩石网格开 `AllowCPUAccess`（约 +1.1 MB 顶点内存）。
- **根因**：4K 贴图 + Lumen 软光追 + 无 Nanite + 沙暴 CPU 模拟 + 大量运行时 ProceduralMesh 共同吃满 3060 Laptop。
- **改进**：P0 先做“可玩保底”：① 画质预设按显存/GPU 自动推荐（检测到 8 GB 级移动 GPU 默认 HIGH）；② 4K 贴图走虚拟纹理/流送池或按档位流送（仍保留 4K 资产）；③ 开启 Nanite 并对 56 个 Meshes 中高模岩/建筑逐一验证；④ 沙暴粒子预算按档位缩放；⑤ 加 `-AutoMode=perf` 固定机位计时输出。P1 上 GPU compute 与地形 LOD。
- **验收**：RTX 3060 Laptop 1440p：ULTRA ≥ 30 FPS、HIGH ≥ 45 FPS、LOW ≥ 60 FPS；沙暴场景不低于对应档位目标的 80%。

#### M-25 运行时 ProceduralMesh 架构限制（S2）
- **现象**：地形（4×4 分块）、海面、路面（10 段）、胎痕、开发网格都是 `UProceduralMeshComponent`，每次启动在 `AFuelSinaiMap::Build` 中重建 1025² 顶点与全部切面；无法使用 Nanite、StaticMesh LOD、HLOD，编辑/打包后不可离线烘焙。
- **改进**：将静态部分（地形、海面、路面）烘焙为 StaticMesh 资产（或 Landscape）并保留 C++ 参数生成器；运行时只保留动态部分（胎痕、开发网格、沙暴相关）。
- **验收**：地图启动构建时间下降 ≥ 50%；地形可启用 Nanite/LOD；打包体积可控。

---

## 4. 游戏体验缺陷清单（G 系列：玩法 / 流程 / 输入 / 音频 / UI）

### 4.1 总表

| 编号 | 缺陷 | 严重度 | 主要代码落点 |
|---|---|---|---|
| G-01 | 内容体量小：3 车、3 赛事、3 名 AI、单机单人 | S2 | `FuelTypes.cpp`（`BuildEvents`、车辆规格） |
| G-02 | 车与车无碰撞（玩家与 AI 可互相穿过） | S1 | `FuelWorld::ResolveVehicleCollisions` |
| G-03 | PR 环线 AI 220 s 内无法完赛；AI 完赛不被观战/结算记录 | S1 | `FuelGameMode`、`FuelVehicle::UpdateAIInput` |
| G-04 | AI 行为单一：仅 Skill(0.75–1.08) 线性缩放速度/加速度，难度无档位 | S2 | `FuelVehicle::ConfigureVehicle/UpdateAIInput` |
| G-05 | 奖励经济无出口：Credits 只 `+=`，无消费/升级/解锁 | S1 | `FuelGameMode.cpp:995/1076`、`UFuelSaveGame` |
| G-06 | 无损伤/故障系统 | S2 | `FuelVehicle` |
| G-07 | 无音乐（仅 SFX） | S1 | `FuelGameMode` 声音加载 |
| G-08 | 无回放/幽灵车/分段计时/在线排行榜 | S2 | `FuelGameMode` |
| G-09 | 自由骑目标单薄（仅 12 缓存 + 天气切换） | S2 | `FuelGameMode::StartFreeRide/CycleFreeRideWeather` |
| G-10 | 无键位重映射、无死区/灵敏度/线性、无 FOV/镜头距离、无震动强度；相机 3 档固定 FOV 82° | S1 | `FuelPlayerController`、`FuelVehicle::CycleCamera`、`FuelGamepad` |
| G-11 | 操作提示 13 px 小字堆叠 8 个按键；无教学/驾驶辅助开关 | S2 | `FuelPlayerController.cpp:1538/1605` |
| G-12 | 设置项扁平滚动列表；无 FPS/GPU 时间叠加显示开关 | S3 | `FuelPlayerController::DrawOptions`、`FuelGraphics` |
| G-13 | 本地化仅内置约 350 条表；车手名/按键名/部分术语保留英文；未接标准管线 | S3 | `FuelLoc.cpp` |
| G-14 | 手柄仅虚拟 XInput 验证；映射固定，无实体手柄回归 | S2 | `FuelGamepad.cpp`、`Docs/Design.md` §10 |
| G-15 | Shipping 不写日志，依赖 `-AutoDiag=<path>`；测试存档槽 `FuelProfile_Auto` | S3 | 打包/验证脚本 |

### 4.2 逐条说明

#### G-01 内容体量（S2）
- 3 台车（Dune：1450 kg、极速 57 m/s；Ridge：1750 kg、极速 59.5 m/s；Viper：1050 kg、极速 55 m/s）、3 个赛事（西奈 10 赛段、STORM CHASE、WHITEOUT）、每场 3 名 AI；无更多车辆 / 涂装解锁 / 赛道变体。  
- 另注意数值定位：最轻的 Viper 极速最低（55 m/s），最重的 Ridge 极速最高（59.5 m/s），与玩家“轻车更快”的直觉相反，选车差异主要来自加速与极速的取舍，缺少规格卡说明。  
- **改进**：P1 增加 2–3 台车与可解锁涂装，赛事列表展示规格（质量/加速/极速/氮气）与目标时间；P2 扩展 Prime Ridge 内容。

#### G-02 车与车无碰撞（S1）
- 现有碰撞只覆盖“车 ↔ 场景物体”（`ResolveVehicleCollisions` + 3230 碰撞体），AI 与玩家、AI 与 AI 可直接穿模，超车时没有碰撞反馈，削弱“追尾/攻防”体验。  
- **改进**：每车加一个胶囊/盒碰撞体，在 `ResolveVehicleCollisions` 中做车-车分离 + 动量交换 + 火花/碰撞音效 + 轻微镜头震动；低速时保持可通行（防卡死）；可撞飞小件继续沿用现有 knockable 逻辑。  
- **验收**：玩家 30 km/h 以上追尾 AI 产生可见位移与火花，无穿模；两车并排刮蹭不会翻转或卡死。

#### G-03 PR 环线 AI 与完赛记录（S1）
- `Docs/QA_Report.md` 记录：STORM CHASE 自动驾驶 220 s 内未完赛（既有行为，未处理）；AI 玩家完赛后不进入观战记录（结算显示 `ON TRACK`）。  
- **改进**：AI 增加“进度落后保护/卡住重置”与环线时间上限（接近上限自动提升油门/走内线）；`Finishing` 完成后写入 `ResultNames/Times/ResultFinished` 并允许结算与观战；补充自动测试（`-AutoMode=event` 跑完 PR 环线）。  
- **验收**：PR 环线 AI 3/3 完赛（≤ 220 s）；结算界面全部显示完赛时间；无 `ON TRACK` 残留。

#### G-04 AI 性格与难度（S2）
- 目前 AI 仅通过 `Skill ∈ [0.75, 1.08]` 线性缩放引擎加速度与极速系数（`FuelVehicle.cpp:677/723/730`），无难度选项、无车手性格（激进/保守/失误率）、无超车意图与防守走线。  
- **改进**：P1 增加“简单/普通/困难”三档（Skill、极速上限、失误率、氮气使用频率）；每位车手赋予偏好（晚刹、直线快、弯道稳）；AI 加入避让玩家与超车判断。  
- **验收**：三档难度下玩家（自动试玩基准）胜率分别约 80% / 50% / 20%；同场 3 名 AI 完赛时间差拉开 ≥ 5 s。

#### G-05 经济闭环缺失（S1）
- `FuelGameMode.cpp:995` 完赛 `Save->Credits += LastResultReward`，`1076` 收集缓存 `+= 250`；全代码库没有 `Credits -=` 或消费入口，货币只进不出，奖励缺少意义。  
- **改进**：加入消费出口：涂装（3–5 档价位）、车辆改装（引擎/轮胎/氮气小加成）、车库展示；结算页显示“本场 +XXXX”与可购买提示；或者明确改为“声望/奖牌”进度替代货币。  
- **验收**：车库/商店有 ≥ 8 个可购买项，购买后存档持久化生效。

#### G-06 无损伤系统（S2）
- 无车体 HP、碰撞损伤、轮胎/悬挂/引擎故障，撞车或撞岩只手感上被阻挡，无惩罚与维修循环。  
- **改进**：P2 损伤系统（外观凹痕贴图/部件抖动 + 性能下降 0–30% + 检查点维修），与 HUD 状态条联动；可作为难度选项关闭。

#### G-07 无音乐（S1）
- 目前仅 UI 提示音、引擎、风噪、氮气、轮胎/撞击等 SFX；菜单、比赛、结算均无配乐，氛围不足。  
- **改进**：接入 3 首循环配乐（菜单/比赛/沙暴紧张段）+ 动态混音（速度/沙暴强度分层）；支持音乐音量滑块；注意版权（自制/CC0）。  
- **验收**：菜单/比赛/沙暴三场景均有可辨配乐，切歌无爆音；设置中可单独调音乐音量。

#### G-08 缺少回放/幽灵/分段/排行榜（S2）
- 只有单次完赛时间、`BestTimes` 与 `Medals`；无分段计时、最佳成绩幽灵车、回放、排行榜（本地或在线）。  
- **改进**：P1 加分段计时（每 2–3 个检查点一段，结算显示分段差）；幽灵车（记录最佳成绩关键帧）；本地排行榜（每赛事前 10）；P2 在线排行榜与回放导出。

#### G-09 自由骑内容单薄（S2）
- 自由骑只有 12 个缓存（每个 +250 Credits）与 V 键切换天气，没有计时挑战、探索度、风景点或目标指引。  
- **改进**：加“自由骑计时赛”（任意起终点计时）、风景点打卡（10 个地标）、每日挑战（在指定天气跑完 SS6 盐湖等）；HUD 给出最近目标的箭头距离。  
- **验收**：自由骑至少 3 类目标；每类完成后有明确反馈与存档记录。

#### G-10 输入与镜头选项不足（S1）
- 键位映射固定（键盘与 Xbox 手柄），无重映射界面；无手柄死区/转向灵敏度/线性曲线；无震动开关/强度；无 FOV 与镜头距离；相机仅 3 档（`CycleCamera()`：`CameraMode = (CameraMode + 1) % 3`，追尾近/远 + 引擎盖，FOV 固定 82° + 氮气 6°）；无后视镜/回看。  
- **改进**：设置页增加“控制”分区：键位重映射（键鼠/手柄各一套）、死区/灵敏度/线性、震动强度、FOV 70–100°、镜头高度/距离；可选加“回看键”。  
- **验收**：玩家可在界面内把加速改到任意键并持久化；FOV 修改即时生效；手柄死区调整在摇杆测试条上可见。

#### G-11 上手提示与驾驶辅助（S2）
- 底部操作提示长串英文按键名，字号 13 px（`FuelPlayerController.cpp:1538/1605`），在 1440p 下偏小且信息拥挤；无教学关、无驾驶辅助（ABS/TCS/稳定辅助）开关。  
- **改进**：首次进入显示 3 步图文提示卡（油门/漂移/氮气/恢复）；底栏改为 4 个核心键 + “按 ESC 查看全部”；设置增加“驾驶辅助：标准/竞技/硬核（关辅助）”。  
- **验收**：新玩家 30 s 内能完成起步→检查点；三种辅助模式下车辆稳定性/漂移难度可感知差异。

#### G-12 设置菜单与性能可观测性（S3）
- 设置页为 17 项左右扁平滚动列表（质量预设、分辨率、窗口、VSync、帧率上限、基础/阴影/视距/特效/后处理、贴图清晰度、分辨率缩放、运动模糊、GI、反射、虚拟阴影、抗锯齿）；项多但分组标题偏少，缺少实时显存/帧时间提示。  
- **改进**：改为 4 个分组页签（显示/画质/高级渲染/控制与音频）；右上角常驻实时 FPS/GPU ms（可关）；改动高级项时显示“预计影响：帧率/显存”。

#### G-13 本地化（S3）
- `FuelLoc.cpp` 内置约 350 条英中对照，未接 `.po/FText` 管线；AI 车手名、按键名、引擎 cvar 保留英文；非中文 Windows 系统语言回退英文未实测；仅 English/简体中文。  
- **改进**：P2 迁移到 CSV/PO 表 + 字体覆盖（希腊/阿拉伯语可选），补全车手名与按键名中文翻译；自动化检查未翻译条目。

#### G-14 手柄验证（S2）
- 手柄映射固定（`FuelGamepad.cpp`），仅在虚拟 XInput 下验证，无实体手柄物理验证与死区/霍尔效应漂移处理。  
- **改进**：实体 Xbox 手柄回归清单；摇杆死区+曲线；扳机键线性映射（油门/刹车分段）；震动强度选项。

#### G-15 日志与测试槽（S3）
- Shipping 构建不写日志，依赖 `-AutoDiag=<path>` 输出单行文本；自动化测试使用独立存档槽 `FuelProfile_Auto`（`-UserDir` 指向 `Saved\PackagedUser`）。  
- **改进**：保留 AutoDiag 同时增加可选“诊断日志开关”；自动化流程输出 JSON 摘要（帧率、完赛时间、碰撞体数量、路线净空）便于比对。

---

## 5. 工程与稳定性缺陷（E 系列）

| 编号 | 缺陷 | 严重度 | 说明与落点 |
|---|---|---|---|
| E-01 | God class：`FuelPlayerController.cpp` 79.9 KB（全 Canvas 自绘 HUD，10+ 个 `Draw*` 函数）、`FuelSandbox.cpp` 87.7 KB、`FuelGameMode.cpp` 75.8 KB、`FuelVehicle.cpp` 59.2 KB | S2 | 地图拆分已完成（`FuelSinaiMap`/`FuelPrimeMap`），下一步应拆 `FuelHud`、赛事流程、AI 驾驶、沙暴 Simulation/Render |
| E-02 | 沙暴为 CPU 原型 | S1 | `FuelSandbox::StepWindAndFlux/StepSand/StepTwister`，31.3 ms/帧；P1 迁 RDG Compute |
| E-03 | 碰撞数据在 BeginPlay 全量运行时注册（3230 碰撞体、689 可撞飞件、ISM 逐实例） | S2 | 启动耗时与内存随地图增长；可烘焙为简化碰撞或用空间哈希分块 |
| E-04 | 16 块峡谷岩板靠 `NudgeRocksClearOfRoute` 事后外推（最多 15.3 m）满足 8.8 m 净空 | S2 | 布景阶段就应约束净空；开发模式可加“净空热区”可视化 |
| E-05 | 自动化回归缺少逐赛段像素基线与性能门禁 | S2 | 已有单格瞬移与 `-AutoMode=cell`（`FuelCell/FuelGrid`）；应加 10 赛段固定机位截图 + 阈值对比 |
| E-06 | 测试依赖人工约定（禁止多实例、单格脚本 `.tmp\run_cell.ps1`） | S3 | 加脚本互斥锁（PID 文件/进程检测）与超时清理，防多开 |
| E-07 | 6 个岩石碰撞足迹网格 `AllowCPUAccess`（约 +1.1 MB 顶点内存） | S3 | 可改用简化碰撞体替代 CPU 顶点读取 |

---

## 6. 技术改进方案与路线图

> 原则：**先修玩家一眼能看到的（P0 视觉/叙事/遮挡），再修系统与性能根因（P1），最后做长期内容（P2）**。每项都给出代码落点与量化验收，避免“改了但说不清有没有变好”。

### 6.1 P0（2 周内，观感 + 性能保底）

| 编号 | 关联 | 技术方案 | 代码/资产落点 | 工作量 | 验收指标 |
|---|---|---|---|---|---|
| P0-1 | M-02、M-03 | 地表材质重构：单一主地形材质 + RVT 缓存；沙/砾/盐壳/岩壁按坡度(28°)、高度、曲率、低频噪声混合；Triplanar 处理陡坡；两层 Macro Noise 打散平铺；盐壳边缘白边 | `M_SinaiTerrain`、`FuelSinaiMap::MakeSurfaceMID/BuildTerrain`、`Content/FuelRace/Materials` | M–L | SS05/SS06 无硬边；过渡带 ≥ 3 m；坡面拉伸 ≤ 1.5× |
| P0-2 | M-05、M-06 | 路面/路肩一体化：路肩 2–6 m alpha 过渡带；与地形共享 RVT；按 10 赛段参数表生成路面（标线、碎石密度、车辙深度、盐壳裂纹、积沙遮罩）；HISM 散落小石 0.05–0.35 m | `FuelSinaiMap::BuildRoad/BuildOverlays`、`M_SinaiRoad`、`FFuelSinaiRouteSampler` | L | SS04/SS05 路缘无硬边；SS1 有 3 类标线；SS5 车道 8–15 块可碰撞石（不挡 AI 线）；SS6 盐壳 ≥ 60%；SS9 车辙覆盖 ≥ 30% |
| P0-3 | M-08、M-09 | 山体/峡谷升级：替换 6–10 个扫描/高模台地与岩壁（Nanite）；台地底部自动碎石裙 + 地形过渡；减锥形山；SS03 补光与阴影调校、提高岩壁反照率下限 | `Content/FuelRace/Meshes`（新岩体）、`BuildProps`、`FuelWorld::BuildLighting`、后处理 | L | SS03 背光面灰度 ≥ 25/255；同屏无 3 个同形岩体；岩体底部碎石裙 ≥ 2 m |
| P0-4 | M-19 | 沙尘软粒子：Puff 材质加 Depth Fade；近相机 150–400 cm 淡出；按距离缩放并限制近景数量；3 种贴图随机旋转；与体积雾分层配合 | `FuelWorld::BuildPuffPools/UpdatePuffPool`、`M_SandPuff` 类材质 | M | SS03 无 > 20% 屏占比的遮挡；单块 billboard 边缘无多边形轮廓 |
| P0-5 | M-11、M-12 | 红海海岸重做：SS04 路线走廊贴近海岸 40–120 m 且海在视野侧；`SeaMesh` 换水面材质（双法线滚动 + 菲涅尔 + 深浅色 + 岸线泡沫 + 湿沙过渡）；加灯塔/渔船/礁石地标 | `FFuelSinaiRouteSampler`（SS4 采样点）、`FuelSinaiMap::BuildSea`、新 `M_SinaiSea` | M–L | SS04 至少 2 个检查点前实拍海面占屏 ≥ 1/4，可见浪线/泡沫 |
| P0-6 | M-13、M-14、M-15 | 终点城市 Kit：模块化建筑 8–12 模块（底商/标准层/女儿墙/屋顶设备/遮阳棚/阳台/招牌/橱窗）+ PBR 贴图；铺装广场/路缘/人行道/斑马线；4–6 辆静态车、摊位、观众；3 种高精棕榈 + 灌木 + 风动 WPO | 新 Blender Kit → `Content/FuelRace/Meshes`、SS10 布景、`M_Palm` 等 | XL（含资产） | SS10 100% 建筑含 ≥ 3 种附加构件；连续同纹 < 3 栋；路侧连续人行道；同屏“人味”元素 ≥ 10 处 |
| P0-7 | M-16、M-17、M-22、M-23 | 赛道道具升级：看台移近直道 8–15 m + 观众/彩旗；水马替换为混凝土墙/轮胎墙/草捆/广告围挡 4 类；每赛段 1–2 个地标；走廊 15 m 内道具密度 ×2；旗阵贴纸多样化 | `FuelSinaiMap::BuildProps`、`SinaiISMs`、新道具网格/贴图、`NudgeRocksClearOfRoute` 净空约束 | L | 看台 `tentOffRoute` ≤ 15 m；单赛段护栏种类 ≥ 3、同款连续 ≤ 60 m；10 赛段各有可辨识地标 |
| P0-8 | M-24、E-05、E-06 | 性能与回归保底：`-AutoMode=perf` 固定机位记录 CPU/GPU ms 与 FPS；4K 贴图按画质档流送/预算（保留 4K 资产）；开启 Nanite 并验证 56 个网格；默认预设按 GPU 显存自动推荐；测试脚本加单实例互斥 | `Config/DefaultEngine.ini`、`FuelGraphics::Apply`、`FuelPlayerController` 自动模式、`.tmp/*.ps1` | M | 1440p：ULTRA ≥ 30 / HIGH ≥ 45 / LOW ≥ 60 FPS（RTX 3060 Laptop）；10 赛段固定机位截图入库；无多实例启动 |

### 6.2 P1（2–4 周，系统与性能根因）

| 编号 | 关联 | 技术方案 | 代码落点 | 工作量 | 验收指标 |
|---|---|---|---|---|---|
| P1-1 | M-20、E-02 | 沙暴 GPU 化：风场、流体网格、沙床、龙卷风迁 RDG Compute Shader；画质档位缩放网格分辨率；道路掩码同步模拟网格；多龙卷风（2–3 条）参数化 | `FuelSandbox`（`StepWindAndFlux/StepSand/StepTwister/InitProduction`）、`FuelWorld::Sandstorm`、新 Compute Shader | XL | 沙暴单帧 ≤ 8 ms；2–3 条龙卷风不掉帧；掩码与视觉一致 |
| P1-2 | M-20 | 龙卷风体积渲染：Ray-marched 体积或 Niagara 粒子栈 + 深度排序；扭曲上升螺旋动画；按环境光照/沙暴强度变色（沙黄→暗棕→顶部亮边） | `FuelSandbox::InitTwisterParticles/UpdateTwisterAxis/UpdateFunnelMesh`、新 `M_SandTwister` | L | 1080p 实拍龙卷风有体积厚度与螺旋扭曲；沙暴/黄昏两种光照下颜色合理 |
| P1-3 | M-01、M-04、M-25 | 地形升级：Gaea 2048² 走廊细节层或局部加密；静态部分烘焙 StaticMesh/Landscape，启用 Nanite 或 4 级 LOD + HLOD；海面/路面同样资产化 | `FuelSinaiMap::BuildTerrain/BuildRoad/BuildSea`、资产管线 | L–XL | 4 km 视距无网格感/摩尔纹；远景 draw call 降 ≥ 50%；启动构建时间降 ≥ 50% |
| P1-4 | M-21 | 天空天气升级：体积云 + 太阳时段（正午/黄昏/沙暴前）+ 20–40 s 天气插值；沙暴墙从地平线推进 | `FuelWorld::BuildLighting/SetWeather/MakeWeatherParams` | M–L | 三套时段截图可明显区分；天气切换平滑无跳变 |
| P1-5 | G-02 | 车-车碰撞：胶囊/盒互推 + 动量交换 + 火花/碰撞音 + 轻镜头震动；低速防卡死 | `FuelVehicle`、`FuelWorld::ResolveVehicleCollisions` | M | 30 km/h 追尾可见位移、无穿模；低速并排不卡死 |
| P1-6 | G-03、G-04 | AI 修复：PR 环线完赛保底 + 容错；完赛写入结算/观战；难度三档 + 车手偏好（晚刹/直线/稳）；避让与超车判断 | `FuelVehicle::UpdateAIInput/RecoverToTrack`、`FuelGameMode::BuildStandings/StartEvent` | M–L | PR 环线 3/3 完赛 ≤ 220 s；三档难度胜率约 80/50/20%；完赛列表无 `ON TRACK` |
| P1-7 | G-05、G-08、G-09 | 玩法闭环：分段计时 + 幽灵车 + 本地排行榜；自由骑计时赛/风景点/每日挑战；Credits 消费出口（涂装/改装/新车）；结算页展示分段差 | `FuelGameMode`（结果/存档）、`UFuelSaveGame`、HUD | L | 车库可购买项 ≥ 8 且持久化；每赛事有本地前 10 与幽灵车；自由骑 ≥ 3 类目标 |
| P1-8 | G-07 | 音频：菜单/比赛/沙暴配乐 3 首 + 动态分层；按地表材质切换轮胎音（沙/盐/沥青）；引擎多段循环；风/龙卷风空间化 | `FuelGameMode` 声音、`FuelVehicle`、`FuelWorld`、新增 `MusicVolume` 存档项 | M–L | 三场景有可辨配乐；音量滑块生效；地表切换轮胎音色变化明显 |
| P1-9 | G-10、G-11、G-12、G-14 | 输入/镜头/辅助：键位重映射、死区/灵敏度/线性、震动强度、FOV 70–100°、镜头高度/距离；驾驶辅助三档；设置页分组；FPS/GPU 叠加开关 | `FuelPlayerController`、`FuelGamepad`、`FuelVehicle::CycleCamera`、`DrawOptions`、`UFuelSaveGame` | L | 改键可持久化；FOV 实时生效；三种辅助模式可感知差异；实体手柄回归通过 |
| P1-10 | M-07、M-10、M-18、E-03、E-04、E-07 | 细节包：胎痕 2048 段 + 风蚀淡出；岩石调色板/尺寸分层；旗帜 WPO 风动；碰撞空间分块；净空设计约束替代外推；简化碰撞体去 CPU Access | `FuelSinaiMap::UpdateTireTracks`、`BuildProps`、`FuelWorld` 碰撞注册 | M | 800 m 后起点胎痕可辨；沙暴 10 s 内旧痕变淡；岩石同赛段 ≥ 4 种；无 CPU Access 依赖 |

### 6.3 P2（1–2 个月，长期内容与工程治理）

| 编号 | 关联 | 内容 | 验收 / 目标 |
|---|---|---|---|
| P2-1 | G-06 | 损伤系统：外观凹痕 + 性能下降 + 检查点维修 + 可关闭 | 碰撞后极速/操控可量化下降；HUD 状态条显示 |
| P2-2 | G-08 | 在线排行榜 / 回放导出 / 幽灵数据上传 | 榜单可刷新；回放可播放 |
| P2-3 | G-01 | 赛季锦标赛（10 赛段连跑积分）+ 更多车辆/涂装 | 赛季结算页与跨赛段积分持久化 |
| P2-4 | G-13 | 本地化管线（CSV/PO）+ 字体/语言扩展 + 未翻译检查 | 非中文系统可切换；HUD/菜单 ≥ 98% 覆盖 |
| P2-5 | E-01、E-05、E-06 | 工程重构：拆 `FuelHud`/`FuelRaceFlow`/`FuelAIDriver`/沙暴 Simulation-Render；CI 单格+十赛段截图回归与性能门禁；脚本互斥 | 单文件 ≤ 1500 行；CI 自动出对比报告 |
| P2-6 | G-01 | Prime Ridge 内容扩展（新路线/事件）与更多沙暴/天气玩法 | 至少 1 条新环线 + 1 个新赛事 |

---

## 7. 验收指标总表

| 维度 | 指标 | 当前基线 | P0 目标 | P1 目标 | 测量方式 |
|---|---|---|---|---|---|
| 帧率 | 2560×1440 ULTRA（RTX 3060 Laptop） | 15–21 FPS | ≥ 30 FPS | ≥ 30（稳定）/ 开超分 ≥ 45 | `-AutoMode=perf` 固定机位 60 s 平均 |
| 帧率 | 同机 HIGH / LOW | 25 / 58 FPS | ≥ 45 / ≥ 60 | 保持 | 同上 |
| 沙暴耗时 | 引擎单帧（1600×900） | 31.3 ms | ≤ 20 ms | ≤ 8 ms（GPU） | `LogSandstormMetrics` |
| 画面 | SS03 沙尘遮挡 | 大块半透明遮挡 | ≤ 20% 屏占 | — | 固定机位截图人工/像素占比 |
| 画面 | SS04 海面可见 | 0 | ≥ 1/4 画面 | 加浪线/泡沫 | 2 个检查点前截图 |
| 画面 | 材质硬边 | 存在（SS05） | 过渡带 ≥ 3 m | — | 截图放大检查 |
| 画面 | SS10 方盒建筑 | 100% 方盒 | 0 方盒，均含 ≥ 3 构件 | 街景密度再 +30% | 截图检查表 |
| 道具 | 看台/营地离路 | 28.8–33.8 m | ≤ 15 m | — | 启动日志 `tentOffRoute` |
| 赛道 | 路线净空 | 8.8 m（100% 通过） | 保持 100% | 保持 | `LogRouteClearance` |
| AI | PR 环线完赛 | 0/3（220 s 超时） | — | 3/3 ≤ 220 s | `-AutoMode=event` 自动试玩 |
| AI | Sinai 完赛 | 3/3 | 保持 | 保持 | 同上 |
| 玩法 | Credits 消费项 | 0 | — | ≥ 8 且持久化 | 界面/存档验证 |
| 输入 | 改键 / FOV / 死区 | 无 | — | 全部可用且持久化 | 手动/自动 UI 脚本 |
| 本地化 | HUD/菜单中文覆盖 | 约 350 条表 | 保持 | 车手名/按键名补全 | 对照表扫描 |

---

## 8. 实施排期（3 个 Sprint）

- **Sprint A（Week 1–2）：P0 视觉大项 + 保底**
  - 先做 P0-8 的性能基线脚本与 P0-1 材质重构（其他视觉项都依赖材质/道路混合）；
  - 并行：P0-3 岩体资产、P0-5 海岸重做、P0-6 城市 Kit（资产在 Blender 制作）、P0-7 道具与看台、P0-2 路面参数化、P0-4 软粒子；
  - 结束条件：10 赛段固定机位截图 + 单格截图（Q10 等）逐项对照本报告验收表，1440p ULTRA ≥ 30 FPS。
- **Sprint B（Week 3–5）：P1 性能/系统**
  - P1-1/P1-2（沙暴 GPU 化 + 龙卷风体积）、P1-3 地形资产化、P1-4 天空、P1-5 车-车碰撞、P1-6 AI 修复、P1-9 输入/镜头/辅助、P1-10 细节包。
  - 结束条件：沙暴 ≤ 8 ms；PR 环线 AI 完赛；车-车碰撞与键位重映射可用。
- **Sprint C（Week 6–8）：P1 内容与 P2 启动**
  - P1-7 玩法闭环、P1-8 音频；同步评估 P2-1/P2-5。

---

## 9. 风险与依赖

1. **资产产出周期**：P0-3/P0-5/P0-6 依赖新的高模岩体、水面材质与城市 Kit，Blender/贴图制作是瓶颈；建议先从 Poly Haven 取现成扫描资产，再做风格统一。
2. **性能与画质拔河**：4K 贴图 + Lumen 已让 3060 Laptop 吃紧；开 Nanite / 体积云前必须先建性能基线，逐项开关测量，避免“画质上去、帧率崩掉”。
3. **沙暴重写风险**：`FuelSandbox` 为 87.7 KB 的单体模块，GPU 化建议按“Simulation 数据层 → RDG 资源层 → Render 层”拆分，并保留 CPU 回退路径与 `-SbNoVol/-SbNoTwister` 调试开关。
4. **回归纪律**：遵守单实例运行与 `.tmp\` 暂存约定；每次改动跑 1 个单格（优先 Q10/SS3/SS4/SS10 对应格）+ 固定机位十赛段对比，不做无谓整局长跑。
5. **本地化与平台**：中文字体覆盖、非中文系统回退、实体手柄兼容性需在真实设备上验收。

---

## 10. 附录

### A. 关键数据速查

| 项 | 数值 |
|---|---|
| 西奈地图 | 4 km × 4 km，中心 X=380000 cm，`SinaiHalfCm=200000`，`SinaiPlayHalfCm=197000` |
| 地形 | `SinaiTerrainCells=1024`（1025² 顶点，约 3.906 m 网格），4×4 分块 ProceduralMesh |
| 赛段 | 10 段，`SinaiStageCount=10`，19×20 开发网格（`CellCm=10000`） |
| 碰撞 | 3230 碰撞体；689 可撞飞件；6 个岩石碰撞足迹网格 CPU Access（+1.1 MB） |
| 场景对象 | 地形单元 300、props 123、散布组件 25、缓存 12 |
| 车辆 | 3 台：Dune 1450 kg / 57 m/s；Ridge 1750 kg / 59.5 m/s；Viper 1050 kg / 55 m/s |
| 赛事 | 3 个：Sinai 10 段、STORM CHASE、WHITEOUT（每场 3 名 AI） |
| 沙暴实测 | 31.3 ms/帧：wind 7.2 + sand 4.5 + fluid 10.4 + twister 4.9 + upload 4.4（1600×900，编辑器 `-game`） |
| 风暴 QA | 平均 27.7 ms（36.2 fps） |
| 画质/性能 | RTX 3060 Laptop，2560×1440：ULTRA 15–21 / HIGH 25 / LOW 58 FPS |
| 贴图/网格 | Textures 125 个文件、Meshes 56 个文件；`TextureClarity` 0=1K/1=2K/2=4K |
| 已知限制来源 | `Docs/QA_Report.md` §5（约 452–468 行）、沙暴验收（469–474 行）、P0–P2（476–480 行） |

### B. 实拍证据索引

| 截图 | 对应缺陷 |
|---|---|
| `Screenshots/SinaiQA_v7/SS03_Stage.png` | M-09（峡谷背光死黑）、M-19（沙尘 billboard 遮挡且见多边形边）、M-06（碎石路细节不足） |
| `Screenshots/SinaiQA_v7/SS04_Stage.png` | M-11（无海）、M-15（卡通棕榈稀疏）、M-17（粉白水马重复）、M-08（远景红锥山重复）、M-05（路面色带脱节） |
| `Screenshots/SinaiQA_v7/SS05_Stage.png` | M-02（盐壳/沙地硬边）、M-03（坡面拉伸/平铺）、M-05（路面浮贴）、M-06（干河床无石）、M-08（台地形体） |
| `Screenshots/SinaiQA_v7/SS10_Stage.png` | M-13（方盒楼）、M-14（无路缘/人行道/街景）、M-15（卡通棕榈等距）、M-17（水马重复）、M-21（天空无云） |
| `Screenshots/SinaiQA_v7/SS02_Stage.png` / `SS08_Stage.png` | M-01（沙丘/迷宫起伏不足） |
| `Screenshots/DevCell_split/Cell_Q10.png`（对照 `DevCell_q10/Cell_Q10.png`） | 拆分后单格基线；SS9 道具/碎石密度（M-06、M-23） |
| `Screenshots/Photo/SS04_Coast.png`、`SS05_Wadi.png`、`SS10_City.png` | 拍照模式对照（同一地图的不同机位） |
| `Docs/QA_Report.md` §5 / 469–474 / 476–480 | 性能、AI、音频、手柄、碰撞、沙暴取舍、P0–P2 历史记录 |

### C. 代码索引

| 文件 | 行数/规模 | 关键函数 | 关联缺陷 |
|---|---|---|---|
| `Source/FuelRace/FuelSinaiMap.h/.cpp` | 108 + 1670 行 | `Build`、`BuildTerrain`、`BuildSea`、`BuildRoad`、`BuildOverlays`、`BuildProps`、`UpdateTireTracks`、`MakeSurfaceMID`、`FFuelSinaiRouteSampler` | M-01～M-23、M-25、P0-1～P0-7 |
| `Source/FuelRace/FuelPrimeMap.h/.cpp` | 69 + 556 行 | `Build`、`ShowRoute`、`UpdateCheckpointPylons`、`SetCachesVisible`、`CollectCache` | G-03、G-09 |
| `Source/FuelRace/FuelWorld.h/.cpp` | 290 + 1646 行 | `BuildWorld`、`BuildLighting`、`SetWeather`、`MakeWeatherParams`、`SpawnPropAt`、`ResolveVehicleCollisions`、`UpdateKnockables`、`RegisterISMColliders`、`LogRouteClearance`、`LogSandstormMetrics` | M-08～M-10、M-16、M-19、M-21、G-02 |
| `Source/FuelRace/FuelSandbox.h/.cpp` | 10.9 KB + 87.7 KB | `InitProduction`、`StepWindAndFlux`、`StepSand`、`StepTwister`、`UpdateTwisterAxis`、`UpdateFunnelMesh`、`RollSandTo` | M-20、E-02、P1-1/P1-2 |
| `Source/FuelRace/FuelVehicle.h/.cpp` | 8 KB + 59.2 KB | `ConfigureVehicle`、`ResetVehicleState`、`UpdateAIInput`、`RecoverToTrack`、`CycleCamera` | G-02、G-03、G-04、G-10 |
| `Source/FuelRace/FuelGameMode.h/.cpp` | 5 KB + 75.8 KB | `StartEvent`、`StartFreeRide`、`ReturnToMenu`、`BuildStandings`、`SaveProfile`、`CycleQualityPreset` | G-01、G-03、G-05、G-07～G-09、G-13 |
| `Source/FuelRace/FuelPlayerController.h/.cpp` | 2.8 KB + 79.9 KB | `DrawOptions`、`DrawRaceHud`、`DrawResults`、`DrawMinimap` | G-10～G-12、E-01 |
| `Source/FuelRace/FuelGraphics.h/.cpp` | 3.3 KB + 28.6 KB | `Apply`、`EnsureValid`、`CyclePreset`、`AdjustRow`、`RowCvar` | M-24、P0-8 |
| `Source/FuelRace/FuelTypes.h/.cpp` | 6.5 KB + 49 KB | `FuelConst` 常量、`FFuelEvents::BuildEvents`、车辆规格 | M-01、G-01 |
| `Source/FuelRace/FuelLoc.h/.cpp` | 2.3 KB + 28.6 KB | 内置英中对照表 | G-13 |
| `Source/FuelRace/FuelGamepad.h/.cpp` | 5.5 KB | 手柄映射与虚拟 XInput | G-10、G-14 |
| `Source/FuelRace/FuelSaveGame.h/.cpp` | — | 画质/显示/语言/最好成绩/奖牌/缓存等存档字段 | G-05、G-10、P1-7 |

---

*本文档为只读调研产物，未修改任何游戏代码；实施时建议按 §8 排期逐项推进，并在每项完成后用 §7 的固定机位/单格截图与日志指标回填验收结果。*
---

## 10. 实施进展 — P0 / P1 / P2 同步落地（2026-12-22）

> 对应本轮指令「p0~p2同时开始，完成后统一测试」。一次性改完 → 统一编译（`Result: Succeeded`）→ 单实例逐项截图/日志回归。

### 10.1 P0 视觉与场景（Sinai 地图）

| 编号 | 改动 | 代码 / 资产落点 | 验证 |
|---|---|---|---|
| P0-1 沙尘软粒子 | 尘/焰雾团改用 `M_SoftSprite` + `T_SoftPuff`（径向 alpha 淡出）；尺寸 ×0.78；新增 **近相机 7.5 m 淡出/缩小**，彻底消除罩屏多边形 | `FuelWorld.cpp` BuildPuffPools / UpdatePuffPool | `Screenshots/QA_p0storm/Storm_04.png`：烟尘无硬边、无罩屏块 |
| P0-2 覆盖层硬边 | `AddStrips` 3 列 → **5 列羽化裙边**（+6 / +2.5 / −5 / −38 / −170 cm），外两列沉入地形，边界变为不规则地形交线；宽度收窄（SS2/8 62 m、SS4 52 m、SS5 58 m、SS9 40 m）；SS5 盐壳 Tint 提亮 | `FuelSinaiMap.cpp` BuildOverlays | `QA_p0g/Cell_G10.png`、`QA_p0l/Cell_L1.png` |
| P0-3 红海重做 | 海面网格覆盖判定：海岸 60 m 带 **或** 任意低于海平面 30 cm 的洼地（不再漏格）；双道浪花线（宽冲淡带 + 碎浪带）+ 提亮浅水青绿；`M_Sea` 重建：三组交叉涌浪 + 风纹碎波的**流动日光闪烁**（Emissive Glint，程序化 HLSL，无贴图依赖），UV 120 m 平铺 | `FuelSinaiMap.cpp` BuildSea / `Tools/build_sea_material.py` → `M_Sea.uasset` | `QA_p0c/Cell_G9.png`、`QA_p0g/Cell_G10.png`：浅滩青绿→深蓝、双浪花线清晰可见 |
| P0-4 峡谷光照 | Clear 天气：Sun 7.6→8.0、Sky 1.2→**1.42**、ExposureBias 0.2→0.30、雾密度微降 | `FuelWorld.cpp` MakeWeatherParams | `QA_p0l/Cell_L1.png`：SS3 岩壁暗部有层次、不再死黑 |
| P0-5 终点城市细节 | 新增 `AddSidewalk`（**路缘立面 + 抬高 9 cm 人行道 4.2 m + 埋入裙边**）：SS10 两侧全程 + SS1 起点右侧；起点/终点大棚内移近（SS1 26.5/27.8 m，SS10 −23.5/−24.8 m） | `FuelSinaiMap.cpp` BuildOverlays / BuildProps | `QA_p0r/Cell_R16.png`：林荫大道 + 人行道 + 水马 + 清真寺天际线 |
| P0-6 营地内移 | 中段服务营地：帐篷 lat CHW+15.5（原 +26）、轮胎堆 +10.4、集装箱 +21.5、棕榈 +12.5，对应 `CampOk` 净空同步收紧 | `FuelSinaiMap.cpp` BuildProps | `QA_p0g/Cell_G10.png`：海岸营地贴近路肩，可辨识帐篷/集装箱 |
| P0-7 赛段地标 | `AddLandmark`（含 `RouteClear` 净空守卫 + 碰撞体）：SS3 `SM_Arch_01` 岩门、SS4 `SM_Observatory`×2 红海观测站、SS6 `SM_WindTurbine`×2、SS7 `SM_RadioTower`、SS8 `SM_Container`×2、SS9 `SM_Refuel` | `FuelSinaiMap.cpp` BuildProps | 世界日志 `129 props`（原 123）、`3236 colliders`；`Cell_G10` 可见观测站 |
| P0-8 色彩边界噪声 | `SinaiColorM`：所有赛段色带距离叠加共享低频抖动 ±20 m（34·N1 + 15·N2 + 5·N3），盐滩/河床/碎石/铺装边缘由完美圆弧变为自然过渡 | `FuelTypes.cpp` SinaiColorM | `QA_p0n/Cell_N7.png`（SS5 河床色带） |
| P0-9 性能基准 | 新增 `-AutoMode=perf`：SS2 直线固定视角自动驾驶 N 秒，输出平均帧时/FPS | `FuelGameMode.cpp` TickAutoDemo (AutoMode=12) | `PERF avg=26.64 ms (37.5 fps) frames=338 window=9.0s`（1920×1080，编辑器 -game） |

### 10.2 P1 系统与玩法（全部写入存档 `GraphicsVersion=5`，Options 12 行滚动窗口自动纳入新行）

| 项 | 实现 |
|---|---|
| 驾驶选项（Options 新增 7 行，手柄/键盘/即时生效） | **FOV** 70–100°（默认 82 精确还原原 76/67 构图）；**转向灵敏度** 0.60–1.40；**手柄死区** 0.08–0.28（`FFuelGamepad::SetDeadzones` 替换硬编码）；**震动强度** 关/35%/70%/100%；**驾驶辅助** ON/OFF（随速转向收敛 + 5% 抓地）；**显示帧率** ON/OFF（速度表下方 FPS/ms）；**AI 难度** 简单 0.94× / 普通 1.00× / 困难 1.045× |
| 车辆 API | `SetPlayerTuning / SetUpgrades / ApplyExternalPush / AddDamage / GetVelocityM / SetDifficultySkill`；引擎/轮胎/氮气升级分别 +6% 加速、+5% 抓地、+12% 氮气容量与 +14% 氮气推力；损伤每 1% 扣 0.22% 引擎出力 |
| 车-车碰撞 | `UpdateRace`：2D 2.35 m 胶囊两两检测，动量交换推离 + 镜头抖动 + 火花（`SpawnBurst`，0.35 s 节流）+ 玩家伤害 + 日志 `CAR CONTACT` |
| 分段计时 + 个人最佳 | 10 赛段每门记录 Split；写入 `Save->StageBests[10]`；过门横幅显示 `SPLIT 时间 (+delta)`；日志 `SPLIT SSn` |
| 本地排行榜 | `Save->TopTimes` 前 5 名（升序），结算计算 `LastResultLocalRank`，日志 `TOP TIMES` |
| 取消 `ON TRACK` | 玩家完赛时未完赛 AI 按进度比推算完赛时间（`RaceTime / clamp(progress,8%,99%)`），结算全部显示成绩 |
| 车库升级 | `TryBuyUpgrade`（900 / 1800 / 3200 信用点，3 级），Garage 新增升级条：`Q/E`（手柄 LB/RB）选部件、`U`（手柄 X）购买，即时刷新车辆参数与余额 |
| 损伤显示 | 速度表下方损伤条（>60% 变红），HUD `DAMAGE n%` |
| 自由骑 90 s 冲刺 | `T`（手柄 X）开始，90 s 内收集燃料缓存数计分，最佳写入 `Save->FreeRideSprintBest`，左上面板显示倒计时/本局/最佳 |
| 中文本地化 | `FuelLoc.cpp` 新增 50+ 条目（驱动选项 7 行标题/提示/取值、升级、冲刺、损伤、分段、FPS 格式串） |

### 10.3 P2 长期项与工程治理

- `Tools/run_qa.ps1`：统一 QA 启动器，**命名互斥量 `Global\FuelRaceQA_SingleInstance`** 强制全局单实例（第二个实例直接 `SKIP` 退出），支持 `-Mode cell|perf|storm|... -Cell -Extra -Tag`。
- `Tools/check_loc.py`：扫描全部 `FFuelLoc::T/Tf` 字面量键并与 `FuelLoc.cpp` 表比对（当前 354 条目 / 253 键 / 缺失仅剩 6 个正则误报，无未翻译/无新增重复）。
- `Tools/run_cell.ps1` 保留，新测试统一走 `run_qa.ps1`。
- `Docs/DesertMap_Defects_and_TechPlan.md` 回填本节；测试证据在 `Screenshots/QA_p0c|p0g|p0l|p0r|p0storm|p1perf`。

### 10.4 本轮统一测试记录（单实例，1920×1080）

| 测试 | 方式 | 结果 |
|---|---|---|
| 编译 | `Build.bat FuelRaceEditor Win64 Development` | `Result: Succeeded` |
| 材质 | `-run=pythonscript Tools/build_sea_material.py` | `M_Sea` 重建保存（13 755 B） |
| G9（SS4 海岸） | `-AutoMode=cell -Cell=G9` | `offRoute=22.2m`；红海 + 双浪花线可见 |
| L1（SS3 峡谷） | `-Cell=L1` | `offRoute=5.1m`；岩壁受光、路面/车辙/沙肩过渡自然 |
| G10（海岸营地） | `-Cell=G10` | `offRoute=8.6m`；观测站地标 + 内移营地 + 棕榈列 |
| R16（SS10 终点大道） | `-Cell=R16` | `offRoute=6.6m`；人行道/路缘/水马/清真寺完整 |
| N7（SS5 河床） | `-Cell=N7` | 色带与覆盖层过渡已软化 |
| Q17（城市外场） | `-Cell=Q17` | 街区建筑 + 清真寺 + 棕榈（离路 73 m，仅作城市覆盖抽查） |
| 沙暴 | `-AutoMode=storm -AutoRaceTime=14` | 7 张截图；软粒子无罩屏 |
| 性能基线 | `-AutoMode=perf -AutoRaceTime=9` | avg 26.64 ms / 37.5 fps |
| 本地化 | `python Tools/check_loc.py` | 0 未翻译，新增键全部命中 |

### 10.5 未在本轮范围（留待后续）

- 新增音乐/撞击音效资产（需新 WAV 生成与导入管线，未改动 `Audio/`）。
- Shipping 重打包与发布（按「如非必要不整局跑」的约定，本轮只做编辑器 -game 的单格/定点自动化回归，未跑整局与 200 s 打包）。

## 11. 沙姆沙伊赫城市建筑：尺寸修正 + Poly Haven PBR 贴图（2026-12-22）

### 11.1 问题确认
- 旧建筑网格由 `ArtSource/Blender/build_sinai.py` 的 `build_building_a..d / build_mosque` 生成：仅 7.2–34 m 高低不一的素方盒 + 少量窗片，**没有任何 UV**，所以无法贴图。
- `FuelSinaiMap.cpp` 中建筑 ISM 布点 lat 42–96 m，离 15.3 m 外侧人行道还有二三十米，终点大道两侧看不到街墙。
- `ApplyPalette` 对所有非 `sign*` 槽都走 `M_FuelParam`（`GetPaletteMID` 纯色），墙面无任何 PBR 贴图。

### 11.2 本轮改造
1. **建筑重建**（`build_sinai.py`）：按真实层高（首层 4.2–4.4 m、标准层 3.4–3.5 m）重写五栋楼，加入阳台/窗框/拱窗/柱廊/穹顶/宣礼尖塔/女儿墙/屋顶水箱·空调·天线等细节；`_box_uv(tile=3.0)` 生成 3 m 世界盒投影 UV；槽名改为 `BldPlaster/BldTerracotta/BldWhite/BldSandstone/BldConcrete`（+ `Glass/Metal/Yellow/Neon/Awn`）。新增 `--only-buildings [--render]` 快速重建路径，预览 `ArtSource/Renders/Preview_Sinai_City.png`。
2. **PBR 贴图**（`Tools/fetch_building_textures.py`）：从 Poly Haven 下载 5 套 2K 墙面贴图（diff/nor_dx/rough/ao），清单写入 `RawAssets/PolyHaven/building_manifest.json`：
   | 槽位 | Poly Haven 素材 | 真实 tile |
   |---|---|---|
   | BldPlaster | `beige_wall_002`（4:1 条带已由 `Tools/square_wall_strip.py` 纵向平铺为 2048²；缺 nor_dx 由 `Tools/fix_gl_normal.py` 翻转绿通道生成） | 3.0 m |
   | BldTerracotta | `red_plaster_weathered` | 2.0 m |
   | BldWhite | `plastered_wall` | 2.0 m |
   | BldSandstone | `large_sandstone_blocks` | 3.0 m |
   | BldConcrete | `concrete_wall_004` | 2.0 m |
3. **UE 导入与材质**（`Tools/build_building_pbr.py`，commandlet）：重导 5 个 FBX，导入 20 张贴图 `T_Sinai_Wall{Plaster,Terracotta,White,Sandstone,Concrete}[_N|_R|_AO]`（法线 TC_NORMALMAP 非 sRGB、粗糙/AO 线性、不流送），新建 `M_BuildingPBR`：`BaseColor = BaseTex.rgb * Tint * Lerp(1, AO, AOStrength)`、`Roughness = saturate(RoughTex.r * RoughMul)`、`Normal = NormalTex`。
4. **C++ 接入**：`AFuelWorld::GetBuildingPBRMID`（`FuelWorld.h/.cpp`）按槽位选贴图前缀、Tint、UVMul（把 3 m 盒 UV 换算到各贴图真实覆盖）、RoughMul、Spec、AOStrength(0.78)，缓存键 `bpbr|<set>`；`GetPaletteMID` 顶部拦截 `bld*` 槽；`bld` 之外的槽位行为不变。Tint 依据实测的贴图线性均值把风化偏暗的 albedo 提升到日照下的沙姆沙伊赫立面明度（如 plaster 均值 0.23/0.16/0.09 → Tint 1.45/1.40/1.32，sandstone 0.10/0.10/0.08 → Tint 2.20/2.00/1.62）。
5. **城市布点**（`FuelSinaiMap.cpp` SS10）：前排临街立面线 21.5 m（右 17 栋、左 16 栋，按每型 `FaceExt` 算侧向距离），第二排 48.5 m（16 栋，yaw ±6–11°，scale 1.00–1.04）；棕榈列 68 棵、lat 16.4–17.4、每 6.6 m 交替并避开看台位；碰撞继续走 `RegisterISMColliders` 包围盒（世界构建 3311 colliders 不变）。

### 11.3 验证（单实例，1920×1080）
| 项 | 方式 | 结果 |
|---|---|---|
| 编译 | `Build.bat FuelRaceEditor Win64 Development` | `Result: Succeeded` |
| 网格 | Blender 重建 + UE 导入日志 | A 19.63×24.66×29.36 m / B 18.58×16.86×27.88 / C 14.55×24.60×11.35 / D 18.75×15.70×50.88 / Mosque 22.25×20.50×27.69 |
| 贴图 | commandlet 日志 `[FR-BLDPBR]` | 20/20 张 2048×2048 导入，`M_BuildingPBR` 重建保存 |
| 材质参数 | `Saved/Logs/FuelRace.log` | 5 套 `Building PBR MID`（plaster/sandstone/terracotta/white/concrete）按新 Tint 创建 |
| R16（SS10 大道） | `run_qa.ps1 -Mode cell -Cell R16 -Tag bld16c` | 街道峡谷成形：两侧前排建筑齐线、白饰带/挑檐/阳台/棕榈列可见；提亮后阴影侧墙面均值 (60,44,34)→(78,58,43)（sRGB 0–255） |
| Q17（城市外场） | `-Cell Q17 -Tag bld17c` | 矮楼+穹顶+清真寺尖塔近景：砂岩基座块缝、白窗框、穹顶白灰泥可辨；墙面均值 (114,85,51)→(129,95,56) |

### 11.4 取舍与后续
- `beige_wall_002` 的 Poly Haven 原图本身是 2048×512 条带，采用纵向 4 次平铺而非拉伸，保留颗粒尺度；`nor_gl → nor_dx` 绿通道翻转在离线脚本完成，避免运行时多一次采样。
- 建筑仍为 ISM + 世界盒 UV（每栋按同一投影），未来若需要窗台/门洞等「非盒面」可改为每栋独立 StaticMesh 或加第二套 UV；贴图目前 2K，后续可按现有画质档位接入 4K 版本（`T_Sinai_Wall*` 命名已预留）。
- 本轮截图：`Screenshots/QA_bld16c/Cell_R16.png`、`Screenshots/QA_bld17c/Cell_Q17.png`。

## 12. 地面 / 岩石 / 山体贴图密度回调（2026-12-22）

### 12.1 问题
反馈「地面、岩石、山体的贴图密度过高」。核对后确认 4K 贴图升级后各层的世界 tile 过密：

| 层 | 位置 | 调整前 | 调整后 | 倍数 |
|---|---|---|---|---|
| 地形沙粒层（T_Sinai_Grain，4K） | `Tools/upgrade_terrain_material.py` HLSL `uv = P.xy / 2200`，macro `2200*3.7`；`FuelSinaiMap.cpp` 地形顶点 UV `X / 2200` | 22 m/tile（186 px/m），macro 81.4 m | **42 m/tile（98 px/m）**，macro 138.6 m | 1.9× |
| 地形岩层（T_PH_RockFace，4K） | 材质参数 `RockTile`（dual projection: XY 顶视 + (X+Y,Z) 立面） | 1400 cm = 14 m/tile | **3600 cm = 36 m/tile** | 2.6× |
| 崖壁 SM_Sinai_Cliff_A/B（盒 UV 13 m） | `SpawnTexturedISM(..., T_Sinai_Cliff, UVScale)` | 4.5× → 2.9 m/tile（cliff_side 原图仅 1.83 m/重复） | **1.25× → 10.4 m/tile** | 3.6× |
| 平顶山 SM_Sinai_Mesa（盒 UV 18 m） | 同上 | 2.2× → 8.2 m/tile | **1.2× → 15 m/tile** | 1.8× |
| 石柱 SM_Sinai_Spire（盒 UV 12 m） | 同上 | 4.0× → 3.0 m/tile | **1.2× → 10 m/tile** | 3.3× |
| 巨石 SM_Sinai_Boulder_A/B（盒 UV 3 m） | 同上 | 1.2× → 2.5 m/tile | **0.9× → 3.3 m/tile** | 1.3× |
| SS3 峡谷地面 T_PH_CanyonFloor | `AddStrips` TileM | 4.6 m | **10 m** | 2.2× |
| SS4 海岸砂石 T_PH_CoastSand | 同上 | 24 m | **32 m** | 1.3× |
| SS5 河床泥裂 T_Sinai_WadiMud | 同上 | 5.0 m | **10 m** | 2× |
| SS6 盐碱地 T_Sinai_SaltPan | 同上 | 6.0 m | **12 m** | 2× |
| SS9 碎石场 T_Sinai_GravelField | 同上 | 5.0 m | **10 m** | 2× |
| SS10 城市铺装 T_Sinai_CityPaving | 同上 | 4.0 m | **6 m** | 1.5× |
| 人行道 / 起点铺装（concrete_pavers_02） | `AddSidewalk` TileM / start apron TileM | 4.0 m | **5.0 m / 5.5 m** | 1.25–1.4× |
| SS2/SS8 沙丘高速 T_PH_DuneSand | `AddStrips` | 46 m | 46 m（未动，本就为超大面积低密度） | — |

### 12.2 改动文件
- `Tools/upgrade_terrain_material.py`：沙粒 `uv = P.xy / 4200`、`uvMacro = P.xy / (4200*3.3)`、`RockTile` 默认 3600；已通过 `UnrealEditor-Cmd -run=pythonscript` 重建 `M_SinaiTerrain`（`[FR-TERRAIN-MAT] M_SinaiTerrain upgraded`，`exit=0`）。
- `Source/FuelRace/FuelSinaiMap.cpp`：地形顶点 UV 由 `/2200` 改 `/4200`（与材质沙粒法线 UV 对齐）；`AddStrips` 各层 TileM；`AddSidewalk`/起点 apron TileM；五类砂岩网格 `SpawnTexturedISM` 的 UVScale。
- `Content/FuelRace/Materials/M_SinaiTerrain.uasset`：重建后的材质资产。
- 未改动贴图文件、未重导网格（UVScale 为运行时 MID 参数，按 `cliff|<tex>|<uvscale>` 缓存键重建）。

### 12.3 验证（单实例 QA，1920×1080，编译 `Result: Succeeded`）
| 测试格 | 位置 | 结果 |
|---|---|---|
| L1（SS3 岩石峡谷） | offRoute 5.1 m | 对比 `QA_p0l`：崖壁由细密噪声条带变为 10 m 级砂岩层理大块面（`Screenshots/QA_dL1`、`QA_dL1b`） |
| S1（SS7 山地攀爬） | offRoute 53.8 m（山腰） | 山体岩层 tile 14→36 m；`Screenshots/QA_dS1`（28 m）与 `QA_dS1b`（36 m） |
| G9（SS4 红海海岸） | offRoute 22.2 m | 海岸砂石 pebble 尺度由 24 m→32 m tile，颗粒明显变疏（对比 `QA_p0c`） |
| N7（SS5 干河床） | offRoute 50.0 m | 河床泥裂 5→10 m，远景沙丘 22→42 m；`Screenshots/QA_dN7` |
| R16（SS10 终点大道） | offRoute 6.6 m | 人行道铺装 4→5 m、城市铺装 4→6 m，砖缝更大更清晰；`Screenshots/QA_dR16` |
| Q17（城市外场沙地） | offRoute 73.5 m | 对比 `QA_bld17c` 同机位：沙地细碎噪点明显减少；`Screenshots/QA_dQ17` |

### 12.4 后续
- 若仍需更粗/更细，可只调参数：地形层 `RockTile`（材质参数）与 `4200`（材质 + `FuelSinaiMap.cpp` 顶点 UV 需同步）；岩壁 `UVScale`（`FuelSinaiMap.cpp` 4 行）；地面条带 `AddStrips` TileM；无需重导资产。
