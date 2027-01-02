// ============================================================================
// 文件：FuelSinaiScatterStream.cpp
// 所属模块：西奈地图（P24 运行时流式沙漠散布生成器 FFuelScatterStream，及 AFuelSinaiMap 的启动/每帧驱动）
// 文件职责：
//   背景：P23 曾在加载时把 107,618 个静态散布实例烘焙到整张 40km×40km 地图上，而玩家只看得到相机周围约 1km 的“气泡”，
//   导致到处都显得稀疏。本文件用确定性的分格流式生成器取代烘焙（用户：“物体改为动态生成！密集一些！！”）。
//   ── 匿名命名空间：网格/半径常量（P28 把各级半径翻倍、基础密度减半，同时把近层格从 50m 放大到 100m 并把候选数×4 保持
//      每 m² 候选数不变以压平 HISM 数量）；TierDrawCm（实例槽最大绘制距离 = 该层流式半径 + 8m 余量，修复“物件在眼前突然
//      出现”）；P29 线性尺寸上限 GMaxLinearScale=5 与 FHScaleRange（按定义自身 MinSc/MaxSc 比例推导 [ScaleMin,ScaleMax]）；
//      P31 逐 FBX 调参结构 FFHAssetTune + NormalizeMeshKey/StripIniComment/LoadAssetTunes（ScatterPerAsset.ini 解析：
//      ScaleMin/ScaleMax/Density/Place=upright|toppled|mixed/ToppleChance，容错多种别名）；RotatedBoundsZCm（翻倒实例按
//      旋转后包围盒最低点落地）；可玩边界 GMinX..GMaxY、SinaiH、HashCellSeed（格子哈希种子）、RoadBucketKey、
//      DistToCellBox（点到格盒距离）、SampleGround（星形 9 点取最低/最高地形防浮空）、HollowDepthCm（P22 洼地检测：
//      0.55×28m 环均值差 + 0.45×72m 环均值差，仅凹陷地形为正，h<60cm 的海滩排除）、ValleyDepthCm（450m 环均值差=区域谷深）。
//   ── FFuelScatterStream（AFuelSinaiMap 的嵌套结构体，头文件中前置声明）：FDefInfo 目录项（类型、碾压半径系数/压扁、
//      实心岩石、投影、片状岩石、P31 缩放/密度/放置模式）、FRoadSeg + 500m 道路哈希桶、FCellKey/FCell（格子拥有的槽/碾压批次/
//      碰撞槽/实例数）、FSlot（HISM 槽池，按 DefId+绘制距离做池键）、FProbeGrid（5×5 节点：洼地深度/坡度/高度/盐碱权重，
//      双线性采样）、目录索引数组（草/植物/杂物/小石/全石/树、两座巨型岩石）、NearCells/FarCells 活格子表、可调参数、
//      P31 调参状态、焦点与速度感知状态（EffNearL0..EffFarKeep、FarFocus）、统计量。
//   核心流程：
//   * BuildDefs()：把 FuelScatterDefs 的岩石/植物/杂物/草/树目录转为 FDefInfo（先按 P29 规则算默认缩放，再被 ini 覆盖）；
//     岩石按“缩放后高度 ≥0.85m 且 最大平面尺寸 ≤2.6×缩放高度”判实心（圆柱碰撞 0.58×半占地），否则可碾压；
//     SM_FH_SandRocksSmall01 标记为片状岩石（禁止撞飞/碾平，只震动悬挂）；RockFace01/02 记为巨型地标岩石；建立各选取池。
//   * BuildRoadSegs()/GatherSegs()：把四场西奈赛事（Event 0/3/4/5）全部赛段的路段（本地米坐标 + 半宽）登记并按 500m 哈希分桶；
//     按格包围盒 + 边距提前收集附近路段供净空查询。
//   * BuildProbe()：在格子上布 5×5 探测网格（高度、HollowDepthCm、SinaiSaltWeight）并差分求坡度。
//   * PickFrom()：按 Weight×Density 加权随机选一个 DefId（Density=0 的 FBX 永不被选）。
//   * PoolDensity()（P60）：池平均密度 D=Σ(w·d)/Σw；近层类型权重/远层类型带宽度/骸骨接受率/树林门控都乘 D，使逐 FBX
//     Density 成为真正的数量倍率（单个 FBX 期望数量 = 基线×Density，不再因 PickFrom 归一化而被抵消）。
//   * Place()：校验可玩边界 → 计算缩放（Pow(rand,0.75) 偏向中上）→ 放置模式决定是否翻倒（侧滚 ±90°）→ 净空校验
//     （基础 MinClr + 0.58×半占地×缩放；实心岩石额外 +10.5m 让出弯缓冲；翻倒实例再加 H×缩放 的躺倒长度）→ 坡度上限 →
//     以 0.40×占地半径做 9 点地面采样（最低点 <30cm 视为海/岸线丢弃；高差过大判太陡）→ 直立：偏航随机 + 倾斜 4°/11° + 下沉
//     Sink×H×缩放；翻倒：Roll≈±90°、用旋转后包围盒最低点落地 → 写入 Out[DefId]。
//   * GenerateCell()：近层（L0 全密度 / L1 = 27% 子集，但候选流相同且 RNG 逐候选独立，因此 L1 是 L0 的严格子集，升级时只追加
//     不重排）或远层（2600 候选、基础概率 0.045：岩石 55% / 植物 27%（盐碱处禁植物）/ 巨石 18%）：
//     近层逐候选：哈希种子 RNG → 位置/随机数 → 2.8m 路缘保护 → 探测采样（洼地/坡度/盐碱）→ 两个尺度（220m+55m、150m+40m）
//     的 ValueNoise 形成自然成簇门控 → 洼地强度 Hf → 按区域定各类型权重：路肩带(Clr<45m，随洼地强度向洼地底混合)、
//     洼地底(D≥200cm：密集植物+碎石沿凹陷形状)、沙坡(0.035≤S≤0.40 且噪声达标：只少量草与碎石，Mod 仅 0.085)、
//     开阔荒漠平原(稀疏)；盐碱权重把草/植物/杂物在 10%..45% 盐度间淡出并把其余减量 80% → 计算接受概率 PBase 并按层阈值
//     （追加时只生成 [PBase×0.27, PBase) 补集带）→ 类型抽取（草 50% 概率再半减）→ 各类型最小净空/坡度上限 → PickFrom → Place。
//     远层：路廊 1.45×、洼地 0.70..1.6×、沙坡 0.10×、盐碱 0.2× 修正后按概率放置 → 谷地棕榈林：在满足 D≥420cm、盐度≤0.05、
//     ValleyDepth≥75cm 的探测节点中选得分最高者，撒 2..3(+1) 棵（P30 每棵 50% 概率丢弃→再减半），半径 0.9..1.9m 随机、
//     盆底 320cm 范围内高差 ≤75cm、距路 ≥13.5+0.3×缩放(+翻倒躺长) 才允许，P31 缩放/翻倒规则同样适用；
//     P28 巨型地标岩石：每远格 55%×Density 概率选一个非盐碱、坡度<0.26 的节点放 RockFace01/02（净空 55m）。
//   * CommitCell()：把 Out 中每个 DefId 的实例写入池化 HISM 槽（追加模式复用该格已有槽）；实心岩石/树逐实例在 AFuelWorld
//     获取动态圆柱碰撞槽（树半径 30cm×缩放并登记可撞倒记录；岩石 0.58×半占地）；其余小石/杂物注册碾压批次
//     （RegisterISMCrushableBatch；片状岩石 bFlingable=false 只影响悬挂）。
//   * AcquireSlot()：按池键 (DefId, 绘制距离) 复用空闲槽，否则 CreateFHScatterComponent 新建并计时统计。
//   * ReleaseCell()/ReleaseAll()：清空槽内实例并归还池、注销碾压批次、释放动态碰撞槽、扣减活实例数；传送时全量释放。
//   * WriteTuneTemplate()/InitTunes()/RefreshTunesIfChanged()：首次运行写出带中文说明与每 FBX 默认值的注释模板；
//     查找顺序 <ProjectDir>/ScatterPerAsset.ini → <ProjectSavedDir>/ScatterPerAsset.ini；每 0.5s 轮询文件时间戳，
//     变化时重读、重建目录并置 bForceSync 让镜头周围活格子按新参数重建。
//   * AFuelSinaiMap::InitScatterStream()：解析命令行 -ScatterBudgetMs= / -ScatterDensity= / -ScatterOff → 建目录 → 载调参 →
//     建道路索引 → 打印 [FR-SCATTER] 初始化日志。
//   * AFuelSinaiMap::UpdateScatterStream(Dt)：实时重载调参 → 只在西奈方块内流式（否则全释放）→ 首次/传送强制同步 →
//     速度感知：平滑焦点速度驱动各级半径放大（近层 +0..180m、远层 +0..900m），远层用 FarFocus=焦点+速度×2.5s 前瞻 →
//     释放超出保留半径的旧格 → 收集需求（缺失近格按最近距离定 L0/L1；L1 在进入 L0 半径时就地追加升级为 L0，L0 永不降级；
//     缺失远格）并按距离排序 → 同帧保证半径 ForceR（传送取 max(同步半径, EffNearL0)；否则 5.5m+0.5×速度 夹到 140m，
//     每帧最多 3 个同步格防卡顿）内立即生成，其余在 BudgetMs 预算内逐格生成 → 每 2s（或传送）打印一次统计日志：
//     近/远格数、L0/L1、活实例、HISM 槽用量、碾压/碰撞数量、平均单格耗时、本帧生成/释放、跳变距离、预算、密度、耗时分解。
// ============================================================================

// =================================================================================================
// P24 — runtime streamed desert scatter for the Sinai map (user: "物体改为动态生成！密集一些！！").
//
// P23 baked 107,618 static scatter instances over the whole 40 km x 40 km map at load.  The player only ever
// sees a ~1 km bubble around the camera, so that budget was spread over 1,600 km^2 and every single spot felt
// sparse.  This file replaces the bake with a deterministic, cell-based streaming generator:
//
//   * NEAR layer — 50 m cells, loaded within 180 m (released beyond 230 m).  Cells closest to the camera
//     (nearest point <= 75 m, downgraded beyond 110 m) are generated at FULL density ("L0"): dense road-shoulder
//     dressing + hollow-floor biomes (plants / gravel / succulents following the concave ground) + sparse dune
//     grass.  The ring 45-180 m ("L1") is generated as an exact 13 % SUBSET of the same candidate stream
//     (per-candidate RNG: accept draw r1, kind draw r2, placement draws) so a cell that upgrades L1 -> L0 keeps
//     its existing items and simply fills in the rest — no reshuffle pop.
//   * FAR layer — 300 m cells, loaded within 700 m: sparse scanned rocks / desert plants / boulders for the mid
//     and far silhouettes + valley-floor tree groves (the only place the big Poly Haven trees are planted).
//   * Every generated cell registers its solid colliders (boulders, tree trunks) into AFuelWorld's pooled
//     dynamic collider slots and its crushable batches into the hashed 12 m crush grid; releasing a cell hands
//     both back cleanly (FuelWorldCollision.cpp).
//   * Generation runs on a per-frame time budget (-ScatterBudgetMs=, default 3 ms) with a synchronous re-sync
//     ring after a teleport; density can be scaled with -ScatterDensity=<mul> (default 1.0); -ScatterOff kills it.
//
// Candidate rules follow the P22/P23 placement (no floating: lowest of 9 footprint samples; random yaw + bounded
// tilt; nothing within 2.8 m of the pavement edge of ANY of the four Sinai events; sea < 30 cm rejected).
// =================================================================================================
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelSinaiScatterDefs.h"
#include "FuelTypesInternal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/StaticMesh.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

// P76-2：骸骨诊断日志默认关闭（每槽/每格同步写日志拖慢流式生成）；需要 QA 时设环境变量 FR_BONE_LOG=1
static bool FuelBoneVerboseLog()
{
	static const bool bOn = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_BONE_LOG")).IsEmpty();
	return bOn;
}
// P92：生态散布 QA 开关 —— FR_ECO_LOG=1 打印每格生态专带放置计数（新物种近景展示由 AutoDemoEco 的 QaSpawnFH 陈列排负责）
static bool FuelEcoVerboseLog()
{
	static const bool bOn = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_ECO_LOG")).IsEmpty();
	return bOn;
}

namespace
{
	// ---- streaming grid / radii (cm) --------------------------------------------------------------------------
	// P28 (user: "沙漠地图物件数量减半，渲染距离增加一倍"): every radius below is 2x the P24/P26 table while the base
	// density is halved (DensityMul = 0.5), so the same instance budget now reaches twice as far.  To keep the
	// number of HISM components (and therefore draw calls) flat, the near grid cell grew from 50 m to 100 m with
	// 4x the candidate count (same candidates per m^2).
	// ── 流式网格与半径（cm）。P28：所有半径翻倍 + 基础密度减半（DensityMul=0.5），近层格由 50m 放大到 100m 且候选数 ×4（每 m² 不变）──
	constexpr float GCellNear = 10000.f;       // 100 m fine cells around the camera (dense near field)
	constexpr float GCellFar = 30000.f;        // 300 m coarse cells (mid / far silhouette layer)
	constexpr float GNearL0 = 18000.f;         // cell nearest distance: fully dense core (was 150 m; P55: 180 m so the L1→L0 fill-in happens far beyond readable range)
	constexpr float GNearL0Keep = 22000.f;     // hysteresis: unused (L0 cells are no longer downgraded, see pop-in)
	constexpr float GNearLoad = 36000.f;       // near layer load radius (outer edge of L1, was 180 m)
	constexpr float GNearKeep = 46000.f;       // near layer unload radius (hysteresis, was 230 m)
	constexpr float GFarLoad = 140000.f;       // far layer load radius (was 700 m)
	constexpr float GFarKeep = 154000.f;       // far layer unload radius (was 770 m)
	constexpr float GTeleportCm = 14000.f;     // per-frame focus jump treated as a teleport -> flush + re-sync
	// P28 (user: "修复渲染物件突然出现的问题，优化渲染功能"): an HISM component's MaxDrawDistance must never cut a
	// cell that the streamer has already loaded — otherwise the whole cell pops into existence at the cut line.
	// P55: the P26 speed-aware radii pushed the loaded reach past the old fixed draw distances (near 440 m < load
	// 418 m + look-ahead; far 1480 m < 1850 m load + 225 m look-ahead), which re-opened exactly that pop at the far
	// silhouette ring (big rocks / palms appearing at 1.48 km while driving fast).  Draw distances now cover the
	// WORST-CASE effective reach: near = GNearLoad + 0.65×GMaxSpeed + margin, far = GFarLoad + 5×GMaxSpeed +
	// 2.5×GMaxSpeed (FarFocus look-ahead) + margin.
	// ── P28/P55 绘制距离：实例槽 MaxDrawDistance 必须覆盖该层的最大有效流式半径（近层 ≈ 500m，远层 ≈ 2.2km，
	//    含 90m/s 速度加成与远层 2.5s 前瞻），否则高速行驶时已加载的格子会在裁切线（旧值 1.48km）处整格突然出现 ──
	constexpr float GDrawMarginCm = 8000.f;
	constexpr float GMaxSpeedCm = 9000.f;      // clamp of FocusVel in UpdateScatterStream (90 m/s)
	constexpr float GNearDrawCm = GNearLoad + 0.65f * GMaxSpeedCm + GDrawMarginCm;                              // 49850 cm
	constexpr float GFarDrawCm = GFarLoad + 5.0f * GMaxSpeedCm + 2.5f * GMaxSpeedCm + GDrawMarginCm;            // 215500 cm
	// P55 (user: "继续修复视野内物件突然出现的问题"): on a teleport / the very first sync the whole visible bubble is
	// built in the SAME frame (near cells first, then far cells), under a wall-clock cap so the one-off hitch stays
	// bounded; the first sync of a session may take longer (slot pool is still cold).  After a teleport the per-frame
	// budget doubles for a few frames to finish any remainder.
	// ── P55 传送同步：传送/首次同步帧一次性生成整个可见气泡（近层在前、其次远层），墙钟上限 0.25s（本局首次 0.60s，
	//    此时 HISM 槽池还是空的）；之后 24 帧内每帧预算 ×2 追赶剩余外圈 ──
	constexpr float GTeleportSyncSec = 0.25f;
	constexpr float GFirstSyncSec = 0.60f;
	constexpr int32 GCatchUpFrames = 24;
	constexpr float GTierScaleL1 = 0.27f;      // L1 keeps exactly this fraction of the L0 candidate stream for the SMALL kinds only (grass / clutter)
	constexpr int32 GNearCandidates = 8000;    // per 100 m near cell (same candidates / m^2 as 2000 per 50 m)
	constexpr float GDefaultDensity = 0.5f;    // P28: halved base density

	constexpr float GRoadBucketCm = 50000.f;   // road segment hash buckets (500 m)
	constexpr float GRoadMarginM = 48.f;       // gather road segments up to this clearance around a cell

	enum EScatterKind : uint8 { KindRock = 0, KindPlant = 1, KindClutter = 2, KindGrass = 3, KindTree = 4 };
	enum EScatterTier : uint8 { TierNearL0 = 0, TierNearL1 = 1, TierFar = 2 };

	// P28/P55: draw distance of an instance slot = worst-case streaming reach of its tier (near ~500 m, far ~2.2 km)
	// 函数：TierDrawCm —— 返回实例槽绘制距离：max(定义 CullCm×2, 近层 GNearDrawCm / 远层 GFarDrawCm) ──
	inline float TierDrawCm(uint8 Tier, float DefCullCm)
	{
		return FMath::Max(DefCullCm * 2.f, Tier == TierFar ? GFarDrawCm : GNearDrawCm);
	}

	// P29 (user: "把所有fbx物件的体积最大调大5倍" -> corrected: "是尺寸，宽高都调整为5倍"): the linear size (W/H/D)
	// of an instance may be at most 5x the FBX's authored size -> max uniform scale = 5.0 (volume x125).  Every def
	// rolls [ScMin, ScMax] with ScMax = GMaxLinearScale; ScMin keeps the def's own authored MinSc/MaxSc spread
	// (clamped to 45..100 % of the max) so small / big specimens still vary naturally inside the cap.
	// ── P29：实例线性尺寸（宽/高/深）最多为 FBX 原始尺寸的 5 倍（体积 ×125），即统一缩放上限 5.0 ──
	constexpr float GMaxLinearScale = 5.0f; // linear W/H/D x5 vs the authored FBX (P29 correction)
	// 函数：FHScaleRange —— 按 P29 规则推导某定义默认缩放范围：OutMax=5.0；OutMin=5.0×(定义自身 MinSc/MaxSc 的比例，夹在 0.45..1)，保留大小标本的自然差异 ──
	inline void FHScaleRange(const FFHScatterDef& Df, float& OutMin, float& OutMax)
	{
		OutMax = GMaxLinearScale;
		const float Ratio = (Df.MaxSc > 1e-3f) ? Df.MinSc / Df.MaxSc : 1.f;
		OutMin = OutMax * FMath::Clamp(Ratio, 0.45f, 1.f);
	}

	// =================================================================================================
	// P31 (user: "支持每个外部fbx单独调整尺寸、密度、放置方式（垂直放置还是翻倒水平放置）"):
	// per-FBX tuning file "ScatterPerAsset.ini" — one [SM_FH_<Name>] section per external FBX:
	//   ScaleMin / ScaleMax : linear size of the instance relative to the authored FBX (1 = authored size)
	//   Density             : quantity multiplier for this FBX (0 = never placed, 1 = default, 0.5 = half as many; P60: applied through PoolDensity so other species are not refilled)
	//   Place               : upright (default) | toppled (lying horizontally on its side) | mixed
	//   ToppleChance        : 0..1, only used with Place=mixed — fraction of the instances that lie toppled
	// The file is looked up in <ProjectDir>/ScatterPerAsset.ini first, then <ProjectSavedDir>/ScatterPerAsset.ini
	// (Shipping: Build\Windows\FuelRace\ScatterPerAsset.ini).  When missing, a commented template listing every
	// FBX with its current defaults is written; edits are picked up live (timestamp polled every 0.5 s) and the
	// streamed cells around the camera are rebuilt with the new values.
	// =================================================================================================
	// ── P31 逐 FBX 调参项（ScatterPerAsset.ini 一个 [SM_FH_<Name>] 段）：ScaleMin/ScaleMax（相对 FBX 原始线性尺寸）、Density（出现概率倍率，0=不放置）、Place（0 直立 / 1 翻倒水平 / 2 混合）、ToppleChance（仅 mixed 时翻倒比例）──
	struct FFHAssetTune
	{
		bool bHasScaleMin = false, bHasScaleMax = false;
		float ScaleMin = 0.f, ScaleMax = 0.f;
		float Density = 1.f;
		uint8 Place = 0;          // 0 upright, 1 toppled, 2 mixed
		bool bHasToppleChance = false;
		float ToppleChance = 0.5f;
	};

	// 函数：NormalizeMeshKey —— 段名/网格名归一化为大写并去掉 SM_FH_ 前缀，便于匹配 ──
	inline FString NormalizeMeshKey(const FString& In)
	{
		FString K = In.TrimStartAndEnd().ToUpper();
		if (K.StartsWith(TEXT("SM_FH_"))) K.RightChopInline(6);
		return K;
	}

	// 函数：StripIniComment —— 去掉行内 ';' 或 '#' 起的注释 ──
	inline void StripIniComment(FString& Line)
	{
		int32 C = INDEX_NONE;
		if (Line.FindChar(TEXT(';'), C)) Line = Line.Left(C);
		if (Line.FindChar(TEXT('#'), C)) Line = Line.Left(C);
	}

	// ----------------------------------------------------------------------------
	// 函数：LoadAssetTunes
	// 作用：解析 ScatterPerAsset.ini → Out（键为归一化模型名）。逐行去注释、跳过空行；[Section] 切换当前键；key=value 解析：
	//   scalemin/sizemin/minscale、scalemax/sizemax/maxscale（夹 0.05..20）、density/countmul/weight（夹 0..20）、
	//   place/placement/lie/mode（含 topp/fall/flip/flat/horiz/lie/倒 → 翻倒；含 mix/both/random/混 → 混合；否则直立）、
	//   topplechance/liechance/topple（夹 0..1）。文件读不到返回 false。
	// ----------------------------------------------------------------------------
	bool LoadAssetTunes(const FString& File, TMap<FString, FFHAssetTune>& Out)
	{
		Out.Reset();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *File)) return false;
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		FString Cur;
		for (FString Line : Lines)
		{
			StripIniComment(Line);
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty()) continue;
			// ── [段名] 行：切换当前 FBX 键 ──
			if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")) && Line.Len() > 2)
			{
				Cur = NormalizeMeshKey(Line.Mid(1, Line.Len() - 2));
				continue;
			}
			int32 Eq = INDEX_NONE;
			if (Cur.IsEmpty() || !Line.FindChar(TEXT('='), Eq) || Eq <= 0) continue;
			const FString Key = Line.Left(Eq).TrimStartAndEnd().ToLower();
			const FString Val = Line.Mid(Eq + 1).TrimStartAndEnd();
			if (Val.IsEmpty()) continue;
			// ── key=value：按别名匹配写入当前段的调参项 ──
			FFHAssetTune& T = Out.FindOrAdd(Cur);
			const float F = FCString::Atof(*Val);
			// ── 缩放下限（ScaleMin / SizeMin / MinScale）──
			if (Key == TEXT("scalemin") || Key == TEXT("sizemin") || Key == TEXT("minscale"))
			{
				T.bHasScaleMin = true; T.ScaleMin = FMath::Clamp(F, 0.05f, 20.f);
			}
			else if (Key == TEXT("scalemax") || Key == TEXT("sizemax") || Key == TEXT("maxscale"))
			{
				T.bHasScaleMax = true; T.ScaleMax = FMath::Clamp(F, 0.05f, 20.f);
			}
			// ── 出现概率倍率（Density / CountMul / Weight）──
			else if (Key == TEXT("density") || Key == TEXT("countmul") || Key == TEXT("weight"))
			{
				T.Density = FMath::Clamp(F, 0.f, 20.f);
			}
			// ── 放置方式 Place：含 topp/fall/flip/flat/horiz/lie/倒 → 1 翻倒；含 mix/both/random/混 → 2 混合；否则 0 直立 ──
			else if (Key == TEXT("place") || Key == TEXT("placement") || Key == TEXT("lie") || Key == TEXT("mode"))
			{
				const FString L = Val.ToLower();
				if (L.Contains(TEXT("topp")) || L.Contains(TEXT("fall")) || L.Contains(TEXT("flip")) || L.Contains(TEXT("flat")) || L.Contains(TEXT("horiz")) || L.Contains(TEXT("lie")) || L.Contains(TEXT("倒")))
					T.Place = 1;
				else if (L.Contains(TEXT("mix")) || L.Contains(TEXT("both")) || L.Contains(TEXT("random")) || L.Contains(TEXT("mix")) || L.Contains(TEXT("混")))
					T.Place = 2;
				else
					T.Place = 0; // upright / vertical / stand ...
			}
			else if (Key == TEXT("topplechance") || Key == TEXT("liechance") || Key == TEXT("topple"))
			{
				T.bHasToppleChance = true; T.ToppleChance = FMath::Clamp(F, 0.f, 1.f);
			}
		}
		return true;
	}

	// P31: lowest Z (relative to the bottom-centre pivot) and vertical extent of the mesh bbox (cm, scale 1)
	// after applying Rot — lets a rolled-over ("翻倒水平放置") instance rest on the terrain instead of being
	// buried half-way in the sand by the upright pivot rule.
	// 函数：RotatedBoundsZCm —— 对定义包围盒（以底部中心为枢轴：X/Y ±W/2·50、Z 0..H·100）8 个角点施加旋转 Q，求旋转后最低 Z 与竖向高度（cm，缩放 1），用于翻倒实例精确落地 ──
	inline void RotatedBoundsZCm(const FFHScatterDef& Df, const FQuat& Q, float& OutMinZ, float& OutExtZ)
	{
		const float Hx = Df.W * 50.f, Hy = Df.D * 50.f, Hz = Df.H * 100.f;
		float MinZ = 1e9f, MaxZ = -1e9f;
		for (int32 I = 0; I < 8; ++I)
		{
			const FVector P((I & 1) ? Hx : -Hx, (I & 2) ? Hy : -Hy, (I & 4) ? Hz : 0.f);
			const float Z = Q.RotateVector(P).Z;
			MinZ = FMath::Min(MinZ, Z);
			MaxZ = FMath::Max(MaxZ, Z);
		}
		OutMinZ = MinZ;
		OutExtZ = FMath::Max(MaxZ - MinZ, 1.f);
	}

	// ── 西奈可玩矩形（四周内缩 30m 留缓冲）：所有散布点必须落在 GMinX..GMaxX / GMinY..GMaxY 内 ──
	const float GMinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 3000.f;
	const float GMaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 3000.f;
	const float GMinY = -FuelConst::SinaiPlayHalfCm + 3000.f;
	const float GMaxY = FuelConst::SinaiPlayHalfCm - 3000.f;

	// ── SinaiH：取西奈渲染网格高度（散布落地的统一基准）──
	inline float SinaiH(float X, float Y) { return FFuelTerrain::SinaiMeshHeightCm(X, Y); }

// P92：海陆过渡带（海岸）判定 —— 以候选点为中心，在 180m / 420m 两圈各 8 个方向采样地形高度：
// 必须同时“看到海”（任一点高程 ≤18cm，海面 Z=0）与“看到陆”（任一点高程 >120cm），避免把开阔海域或
// 内陆低洼盐滩误判为海岸。只有低海拔候选点才会调用（调用方先用高程/探测网格过滤）。
inline bool FuelCoastProbe(float Xw, float Yw)
{
	int32 SeaHits = 0, LandHits = 0;
	for (int32 A = 0; A < 8; ++A)
	{
		const float Ang = (float)A * 0.78539816f;
		const float Cx = FMath::Cos(Ang), Sy = FMath::Sin(Ang);
		for (int32 R = 0; R < 2; ++R)
		{
			const float Rad = R == 0 ? 18000.f : 42000.f;
			const float H = SinaiH(Xw + Cx * Rad, Yw + Sy * Rad);
			if (H <= 18.f) ++SeaHits;
			else if (H > 120.f) ++LandHits;
		}
	}
	return SeaHits >= 1 && LandHits >= 1;
}

	// 函数：HashCellSeed —— 由格坐标 + 盐值生成确定性 32 位哈希（同格同候选永远得到同一随机序列，保证流式结果可复现）──
	inline uint32 HashCellSeed(int32 CX, int32 CY, uint32 Salt)
	{
		uint32 H = (uint32)(CX + 100000) * 374761393u + (uint32)(CY + 100000) * 668265263u + Salt * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	// 函数：RoadBucketKey —— 把 500m 道路桶坐标打包为 64 位键 ──
	inline int64 RoadBucketKey(int32 BX, int32 BY)
	{
		return ((int64)(BX + 100000) << 32) | (uint32)(BY + 100000);
	}

	// 函数：DistToCellBox —— 点 (FX,FY) 到格子 [CX·Cell, CX·Cell+Cell]² 的最近水平距离（格内为 0）──
	inline float DistToCellBox(float FX, float FY, int32 CX, int32 CY, float CellCm)
	{
		const float X0 = (float)CX * CellCm, X1 = X0 + CellCm, Y0 = (float)CY * CellCm, Y1 = Y0 + CellCm;
		const float DX = FX < X0 ? X0 - FX : (FX > X1 ? FX - X1 : 0.f);
		const float DY = FY < Y0 ? Y0 - FY : (FY > Y1 ? FY - Y1 : 0.f);
		return FMath::Sqrt(DX * DX + DY * DY);
	}

	// lowest / highest terrain sample under the footprint (+-R, 8 rim directions + centre): the lowest sample
	// anchors the instance (no corner or centre ever hovers on a slope).
	// 函数：SampleGround —— 取占地半径 R 内 9 个地形样本（中心 + 4 正向 + 4 对角）的最低/最高高度；实例以最低点落地，坡上任何角都不悬空 ──
	void SampleGround(float X, float Y, float R, float& OutMin, float& OutMax)
	{
		float Lo = SinaiH(X, Y), Hi = Lo;
		auto S = [&](float PX, float PY)
		{
			const float Z = SinaiH(PX, PY);
			Lo = FMath::Min(Lo, Z); Hi = FMath::Max(Hi, Z);
		};
		S(X + R, Y); S(X - R, Y); S(X, Y + R); S(X, Y - R);
		const float D = R * 0.7071f;
		S(X + D, Y + D); S(X - D, Y - D); S(X + D, Y - D); S(X - D, Y + D);
		OutMin = Lo; OutMax = Hi;
	}

	// P22 hollow detector: D = 0.55 * (28 m ring mean - h) + 0.45 * (72 m ring mean - h); only concave ground
	// (swales at the foot of dunes, wadi beds, closed basins) is positive.  Sea / beach (h < 60 cm) excluded.
	// 函数：HollowDepthCm —— P22 洼地检测：D = 0.55×(28m 环 8 向均值 − h) + 0.45×(72m 环均值 − h)，仅凹陷地形（沙丘脚洼地、干河床、封闭盆地）为正；h<60cm 的海/滩地返回 0 ──
	float HollowDepthCm(float X, float Y)
	{
		const float H = SinaiH(X, Y);
		if (H < 60.f) return 0.f;
		float S1 = 0.f, S2 = 0.f;
		for (int32 K = 0; K < 8; ++K)
		{
			const float A = K * 0.7853982f;
			const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
			S1 += SinaiH(X + Ca * 2800.f, Y + Sa * 2800.f);
			S2 += SinaiH(X + Ca * 7200.f, Y + Sa * 7200.f);
		}
		const float D = 0.55f * (S1 * 0.125f - H) + 0.45f * (S2 * 0.125f - H);
		return D > 0.f ? D : 0.f;
	}

	// regional valley depth: height of the point below the mean of a 450 m ring (keeps tree groves on valley floors).
	// 函数：ValleyDepthCm —— 区域谷深：450m 环 8 向均值 − 当前高度（正值表示低于周边平均），用于把棕榈林限制在谷底 ──
	float ValleyDepthCm(float X, float Y)
	{
		const float H = SinaiH(X, Y);
		float S = 0.f;
		for (int32 K = 0; K < 8; ++K)
		{
			const float A = K * 0.7853982f;
			S += SinaiH(X + FMath::Cos(A) * 45000.f, Y + FMath::Sin(A) * 45000.f);
		}
		return S * 0.125f - H;
	}
}

// =================================================================================================
// FFuelScatterStream — all runtime state of the streamer (opaque to the header)
// =================================================================================================
// ── FFuelScatterStream：流式散布器全部运行时状态（对头文件不透明，由 AFuelSinaiMap::ScatterStream 持有并在析构中 delete）──
struct AFuelSinaiMap::FFuelScatterStream
{
	// ── FDefInfo：目录项——指向 FFHScatterDef 定义 + 运行时属性：Kind 类型、CrushRadiusFactor/CrushFlatten 碾压参数、bSolidRock 实心岩石（圆柱碰撞）、bCastShadow 投影、bSlabRock 片状岩石（P28 不可碾飞只震悬挂）、P31 解算后的 ScaleMin/ScaleMax/Density/PlaceMode/ToppleChance ──
	struct FDefInfo
	{
		const FFHScatterDef* D = nullptr;
		uint8 Kind = 0;              // EScatterKind
		float CrushRadiusFactor = 0.f; // > 0 -> crushable batch with this XY radius factor
		float CrushFlatten = 0.12f;
		bool bSolidRock = false;     // rock tall enough for a round solid collider (0.58 x half footprint)
		bool bCastShadow = true;
		bool bSlabRock = false;      // P28: flat rock slab (SM_FH_SandRocksSmall01): never crushed / flung, jolts suspension
		// P43：木质植物（箭袋树 / 枯树干 / 枯枝干 / 树墩）——无论实例缩放后多矮，都登记为“有体积、可撞断撞飞”的圆柱碰撞体 + 可撞倒记录，
		// 而不是可碾压物（不再被车一碰就压扁消失）
		bool bWoody = false;
		// P31: resolved per-FBX tuning (ScatterPerAsset.ini) — defaults come from the P29 rule
		float ScaleMin = 1.f, ScaleMax = 1.f; // linear scale bounds relative to the authored FBX (uniform XYZ)
		float Density = 1.f;                  // P60: quantity multiplier (0 = never placed, 1 = default); scaled into spawn probability via PoolDensity
		uint8 PlaceMode = 0;                  // 0 upright, 1 toppled (lying horizontally), 2 mixed
		float ToppleChance = 0.5f;            // fraction toppled when PlaceMode == 2
	};

	// ── FRoadSeg：一段道路（本地米坐标，世界cm = OriginX + x×100），Hw=路面半宽（米）──
	struct FRoadSeg { float Ax, Ay, Bx, By, Hw; }; // local metres (world cm = OriginX + x*100, y*100), Hw = half width m

	// ── FCellKey：格坐标键（带 GetTypeHash 供 TMap 使用）──
	struct FCellKey
	{
		int32 CX = 0, CY = 0;
		bool operator==(const FCellKey& O) const { return CX == O.CX && CY == O.CY; }
		friend uint32 GetTypeHash(const FCellKey& K)
		{
			return ((uint32)K.CX * 73856093u) ^ ((uint32)K.CY * 19349663u);
		}
	};

	struct FCell
	{
		// ── FCell：一个已生成格子拥有的资源——层级别 Tier、占用的池化 HISM 槽 SlotIdx、注册的碾压批次、动态碰撞槽、实例总数 ──
		uint8 Tier = 0;
		TArray<int32> SlotIdx;        // pooled HISM slots owned by this cell
		TArray<int32> CrushBatchIds;  // crush batches registered in AFuelWorld
		TArray<int32> ColliderSlots;  // pooled solid collider slots owned by this cell
		// P91/P98：低洼树丛绿洲水池与水生植物组件（水面 PM + 芦苇/睡莲/藻垫 ISM；释放格子时销毁）
		TArray<TObjectPtr<UPrimitiveComponent>> WaterComps;
		int32 Instances = 0;
	};

	// ── FSlot：池化 HISM 槽——组件指针、DefId、创建时的绘制距离 CullCm、池键 (DefId<<32)|RoundedCull、是否占用 ──
	struct FSlot
	{
		UHierarchicalInstancedStaticMeshComponent* HISM = nullptr;
		int32 DefId = -1;
		float CullCm = 0.f;   // P28: draw distance this pooled component was created with
		int64 PoolKey = 0;    // (DefId << 32) | rounded draw distance
		bool bInUse = false;
	};

	// ── FProbeGrid：格子上的 5×5 探测网格（洼地深度 D、坡度 Slope、高度 Z、盐碱权重 Salt），提供双线性 Sample / SampleSalt ──
	struct FProbeGrid
	{
		float X0 = 0.f, Y0 = 0.f, Step = 0.f;
		int32 N = 5;
		float D[36];      // hollow depth (cm)
		float Slope[36];  // |grad h| (rise / run)
		float Z[36];
		float Salt[36];   // P28: sabkha / salt-crust weight 0..1 (FFuelTerrain::SinaiSaltWeight)

		inline void Sample(float Fx, float Fy, float& OutD, float& OutSlope) const
		{
			const float U = FMath::Clamp(Fx, 0.f, 0.9999f) * (float)(N - 1);
			const float V = FMath::Clamp(Fy, 0.f, 0.9999f) * (float)(N - 1);
			const int32 I = (int32)U, J = (int32)V;
			const int32 I1 = FMath::Min(I + 1, N - 1), J1 = FMath::Min(J + 1, N - 1);
			const float AU = U - I, AV = V - J;
			const int32 A = J * N + I, B = J * N + I1, C = J1 * N + I, Dd = J1 * N + I1;
			OutD = (D[A] * (1 - AU) + D[B] * AU) * (1 - AV) + (D[C] * (1 - AU) + D[Dd] * AU) * AV;
			OutSlope = (Slope[A] * (1 - AU) + Slope[B] * AU) * (1 - AV) + (Slope[C] * (1 - AU) + Slope[Dd] * AU) * AV;
		}

		inline float SampleSalt(float Fx, float Fy) const
		{
			const float U = FMath::Clamp(Fx, 0.f, 0.9999f) * (float)(N - 1);
			const float V = FMath::Clamp(Fy, 0.f, 0.9999f) * (float)(N - 1);
			const int32 I = (int32)U, J = (int32)V;
			const int32 I1 = FMath::Min(I + 1, N - 1), J1 = FMath::Min(J + 1, N - 1);
			const float AU = U - I, AV = V - J;
			const int32 A = J * N + I, B = J * N + I1, C = J1 * N + I, Dd = J1 * N + I1;
			return (Salt[A] * (1 - AU) + Salt[B] * AU) * (1 - AV) + (Salt[C] * (1 - AU) + Salt[Dd] * AU) * AV;
		}
	};

	// ---- catalogue --------------------------------------------------------------------------------------------
	TArray<FDefInfo> Defs;
	TArray<int32> IdsGrass, IdsPlant, IdsClut, IdsRockSmall, IdsRockAll, IdsTree;
	// P47：动物遗骸/白骨独立候选池（不混入 IdsClut，避免随机杂物把骨头撒得到处都是）
	TArray<int32> IdsBone;
	// P88：山体崖壁 / 岩面独立通道（仅远层定向贴坡放置，不进入普通岩石随机池）
	TArray<int32> IdsCliff;
	// P92：沙漠生态专带（绿洲湿生植物 / 枯根倒木 / 海岸礁石），独立于旧随机池，按地形带定向放置
	TArray<int32> IdsEcoRiparian, IdsEcoDeadwood, IdsEcoCoastNear, IdsEcoCoastFar;
	int32 IdCliffMountain = -1, IdCliffCoast = -1;
	int32 IdGiantRock01 = -1, IdGiantRock02 = -1; // P28: huge single-mesh boulders placed as landmarks on the far layer
	int32 IdSandMound = -1; // P86: 植物根部沙堆（独立 Def，不进任何随机选取池，仅由 PlaceImpl/棕榈树流程附带实例化）

	// ---- road segments of all four Sinai events, bucketed on a 500 m hash -------------------------------------
	TArray<FRoadSeg> RoadSegs;
	TMap<int64, TArray<int32>> RoadBucket;

	// ---- live cells + pooled HISM components -------------------------------------------------------------------
	TMap<FCellKey, FCell> NearCells;
	TMap<FCellKey, FCell> FarCells;
	TArray<FSlot> Slots;
	TMap<int64, TArray<int32>> FreeSlots; // P28: keyed by pool key (DefId + draw distance)
	// P66-8：每池最多保留的空闲 HISM 槽数 + 已销毁的超额槽累计计数（超限即销毁组件，不再无限囤积空闲槽）
	static constexpr int32 MaxFreeSlotsPerPool = 6;
	int32 DestroyedSlots = 0;
	int32 CliffTries = 0;   // P88 diagnostics: candidate attempts / accepted cliff placements
	int32 CliffPlaced = 0;

	// ---- tunables ----------------------------------------------------------------------------------------------
	float BudgetMs = 4.0f;
	float DensityMul = GDefaultDensity;
	bool bEnabled = true;

	// ---- P31: per-FBX tuning (ScatterPerAsset.ini) ---------------------------------------------------------------
	TMap<FString, FFHAssetTune> Tunes;
	FString TuneFile;
	FDateTime TuneStamp = FDateTime::MinValue();
	double LastTunePoll = -1e9;
	int32 NumTuneMatched = 0;

	// ---- focus / sync state -------------------------------------------------------------------------------------
	FVector LastFocus = FVector(-1e12f, -1e12f, 0.f);
	bool bEverUpdated = false;
	bool bForceSync = false;
	// ---- P26 speed-aware streaming: effective radii grow with the camera speed, far layer looks ahead -------------
	FVector FocusVel = FVector::ZeroVector;   // smoothed focus velocity cm/s
	float EffNearL0 = GNearL0, EffNearL0Keep = GNearL0Keep, EffNearLoad = GNearLoad, EffNearKeep = GNearKeep;
	float EffFarLoad = GFarLoad, EffFarKeep = GFarKeep;
	FVector FarFocus = FVector::ZeroVector;
	// P55: after a teleport the per-frame generation budget is doubled for this many frames to finish any remainder of the bubble
	// ── P55：传送同步后剩余外圈的追赶帧计数（这些帧每帧预算 ×2）──
	int32 CatchUpFrames = 0;

	// ---- stats --------------------------------------------------------------------------------------------------
	int32 LiveInstances = 0;
	int32 CellsGen = 0;
	double AccumGenSec = 0.0;
	double AccumSlotSec = 0.0; // time spent creating new HISM slots (Nanite component init)
	double AccumAddSec = 0.0;  // time spent in HISM AddInstances
	int32 NumNewSlots = 0;
	double LastLogTime = -1e9;
	// ---- P55 profiling: per-cell time breakdown + upgrade diagnostics (reset every stats log) -----------------
	// ── P55 诊断埋点：单格生成耗时分项（探测/候选循环/Place/提交）、每个 Place 调用与成功数、本段 L1→L0 升级次数与距离、新增实例数 ──
	double ProfProbeSec = 0.0, ProfCandSec = 0.0, ProfPlaceSec = 0.0, ProfCommitSec = 0.0;
	int64 ProfCells = 0, ProfSegs = 0, ProfPlaceCalls = 0, ProfPlaceOk = 0, ProfAddedInst = 0;
	int32 UpgradesSinceLog = 0;
	float UpMinDistCm = 1e9f, UpMaxDistCm = 0.f;

	// 函数：BuildDefs —— 根据 FuelScatterDefs 目录 + 当前 Tunes 重建 Defs 与各类型索引池（P31 调参重载时会再次调用）──
	void BuildDefs();
	// 函数：BuildRoadSegs —— 收集四场西奈赛事所有赛段路段并按 500m 桶建索引 ──
	void BuildRoadSegs();
	// 函数：GatherSegs —— 取矩形区域 + 边距内可能相关的路段下标 ──
	void GatherSegs(float X0, float Y0, float X1, float Y1, float MarginCm, TArray<int32>& OutIdx) const;
	// 函数：BuildProbe —— 在格子上构建 5×5 探测网格（高度/洼地/盐碱/坡度）──
	void BuildProbe(float X0, float Y0, float CellCm, FProbeGrid& G) const;
	// 函数：PickFrom —— 在候选池中按 Weight×Density 加权随机选一个定义 ──
	int32 PickFrom(const TArray<int32>& Sel, FRandomStream& Rng) const;
	// 函数：PoolDensity —— P60：候选池的平均密度 D = Σ(Weight×Density)/ΣWeight。PickFrom 归一化会把逐 FBX Density 抵消掉，
	//   所以另用它把各类型的 biome 权重 / 远层类型带宽度 / 骸骨接受率 / 树林门控按池平均密度缩放，使单个 FBX 的
	//   期望数量 = 基线 × 该 FBX 的 Density（全池 0.01 → 数量 1%；某一种 0.5 → 只把该种减半，其余数量不变）──
	float PoolDensity(const TArray<int32>& Sel) const;
	// 函数：Place —— 对单个候选点执行全部校验（边界/净空/坡度/地面采样）并生成一个实例变换写入 Out[DefId]；成功返回 true（P55：带耗时分项计时的包装，实际逻辑在 PlaceImpl）
	bool Place(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, float MinClearM, float ExtraSlopeTolCm, float SlopeCap,
		const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng, bool bShore = false)
	{
		const double TP0 = FPlatformTime::Seconds();
		++ProfPlaceCalls;
		const bool bOk = PlaceImpl(DI, DefId, Xw, Yw, Clr, MinClearM, ExtraSlopeTolCm, SlopeCap, PG, CellX0, CellY0, CellCm, Out, Rng, bShore);
		ProfPlaceSec += FPlatformTime::Seconds() - TP0;
		if (bOk) ++ProfPlaceOk;
		return bOk;
	}
	// 函数：PlaceImpl —— Place 的实际实现（全 const，可在 const 环境调用；bShore=true 允许海岸带 ZLo≥2cm 的礁石落地）
	bool PlaceImpl(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, float MinClearM, float ExtraSlopeTolCm, float SlopeCap,
		const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng, bool bShore = false) const;
	// 函数：PlaceCliff —— P88 山体崖壁定向放置（只上陡坡/山坡、岩面朝下坡、底部按坡面最低点深埋，防浮空/防薄壳背面外露）──
	bool PlaceCliff(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, bool bCoastal,
		const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng) const;
	// 函数：AcquireSlot —— 从池中取一个 (DefId, CullCm) 的 HISM 槽，无空闲则新建 ──
	int32 AcquireSlot(AFuelSinaiMap* Map, int32 DefId, float CullCm);
	/** P28: bAppend = a streamed L1 cell is being upgraded in place (append the L0-only candidates to the existing
	 *  HISM slots instead of clearing + rebuilding -> no instance ever disappears / pops). */
	// 函数：CommitCell —— 把本格生成结果写入池化 HISM 槽并注册碰撞/碾压批次；bAppend=true 表示 L1→L0 就地追加（不清理旧实例）──
	void CommitCell(AFuelSinaiMap* Map, FCell& Cell, TArray<TArray<FTransform>>& Out, bool bAppend);
	// 函数：GenerateCell —— 生成一个格子的全部实例（近层 L0/L1 或远层，含谷地棕榈林与巨型岩石）并提交 ──
	void GenerateCell(AFuelSinaiMap* Map, FCell& Cell, int32 CX, int32 CY, bool bNear, uint8 Tier, bool bAppend);
	// 函数：ReleaseCell —— 回收一个格子：清空并归还 HISM 槽、注销碾压批次、释放动态碰撞槽 ──
	void ReleaseCell(AFuelSinaiMap* Map, FCell& Cell);
	// 函数：ReleaseAll —— 释放全部近/远格（离开西奈或传送时调用）──
	void ReleaseAll(AFuelSinaiMap* Map);
	// P31: per-FBX tuning (ScatterPerAsset.ini)
	// 函数：InitTunes —— 定位/创建 ScatterPerAsset.ini 并首次加载 ──
	void InitTunes();
	// 函数：RefreshTunesIfChanged —— 轮询调参文件时间戳（0.5s 间隔），有变化则重载并重建目录、触发活格重建 ──
	void RefreshTunesIfChanged(bool bForceReload);
	// 函数：WriteTuneTemplate —— 写出带中文说明、按类型分组、列出每个 FBX 当前默认值的注释模板（全部以 ';' 注释）──
	bool WriteTuneTemplate(const FString& Path) const;

	// ---- P97 超远景装饰层（1.4km 之外不再光秃秃）：低密度树丛/灌木/巨石/山体崖块，持久 HISM 随焦点粗瓦片重建 ----
	// 1.3km~5.2km 远环只负责剪影：无碰撞、无投影、Nanite 网格；每 1km 焦点瓦片变化才重建（朝向镜头覆盖前方视野）。
	struct FHorizonComp
	{
		FString MeshName;
		UHierarchicalInstancedStaticMeshComponent* HISM = nullptr;
		int32 DefId = -1;
	};
	TArray<FHorizonComp> HorizonComps;
	int32 HorizonTileX = MIN_int32;
	int32 HorizonTileY = MIN_int32;
	int32 HorizonInstances = 0;
	double HorizonLastMs = 0.0;
	bool bHorizonEnabled = true;
	int32 FindDefByMesh(const TCHAR* Mesh) const;
	UHierarchicalInstancedStaticMeshComponent* GetHorizonComp(AFuelSinaiMap* Map, const TCHAR* Mesh);
	void ReleaseHorizon();
	void RebuildHorizon(AFuelSinaiMap* Map, const FVector& Focus);
};

// =================================================================================================
// catalogue + road index
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::BuildDefs
// 作用：构建散布目录 FDefs 与各选取池（IdsGrass/IdsPlant/IdsClut/IdsRockSmall/IdsRockAll/IdsTree、IdGiantRock01/02）。
// 流程：清空列表 → 局部 Add(定义, Kind, 碾压半径系数, 压扁, 实心, 投影, 片状)：先 FHScaleRange 给默认缩放，再查 Tunes 覆盖
//   ScaleMin/ScaleMax（交换保证有序，夹 0.05..20）/Density/PlaceMode/ToppleChance → 岩石：DefScMax 取调参或 5.0，
//   缩放高 = H×DefScMax，实心 = 高≥0.85m 且 max(W,D)≤2.6×缩放高；SandRocksSmall01 为片状岩石；RockFace01/02 记录为巨型岩石；
//   生成 IdsRockSmall（下标 0,3,4,8,9）与 IdsRockAll（0..5,8,9）→ 植物（碾压 0.55/0.20、投影）、杂物（0.60/0.14、P53 起投影）、
//   草（0.45/0.10、P53 起投影）、树（0、0.03、投影）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::BuildDefs()
{
	using namespace FuelScatterDefs;
	Defs.Reset();
	IdsGrass.Reset(); IdsPlant.Reset(); IdsClut.Reset(); IdsRockSmall.Reset(); IdsRockAll.Reset(); IdsTree.Reset(); IdsBone.Reset(); IdsCliff.Reset();
	IdsEcoRiparian.Reset(); IdsEcoDeadwood.Reset(); IdsEcoCoastNear.Reset(); IdsEcoCoastFar.Reset();
	IdGiantRock01 = IdGiantRock02 = -1; // P31: let a tune file change rock sizes -> re-resolve the giant-rock ids
	IdCliffMountain = IdCliffCoast = -1;
	NumTuneMatched = 0;
	// ── 局部 Add：登记一个定义；P31 默认按 P29 规则（5 倍线性上限 + 定义自身比例），若 ScatterPerAsset.ini 有同名段则覆盖 ──
	auto Add = [this](const FFHScatterDef& Df, uint8 Kind, float CrushF, float Flatten, bool bSolidRock, bool bCastShadow, bool bSlabRock = false) -> int32
	{
		FDefInfo I;
		I.D = &Df; I.Kind = Kind; I.CrushRadiusFactor = CrushF; I.CrushFlatten = Flatten; I.bSolidRock = bSolidRock; I.bCastShadow = bCastShadow; I.bSlabRock = bSlabRock;
		// P31: defaults from the P29 rule (5x linear cap, per-def spread) ...
		FHScaleRange(Df, I.ScaleMin, I.ScaleMax);
		// ... then the per-FBX overrides from ScatterPerAsset.ini, when a matching [SM_FH_<Name>] section exists.
		if (const FFHAssetTune* T = Tunes.Find(NormalizeMeshKey(Df.Mesh)))
		{
			// ── P31：逐 FBX 调参覆盖——ScaleMin/ScaleMax 交换保证 min≤max 并夹 0.05..20；Density、PlaceMode、ToppleChance 一并生效 ──
			++NumTuneMatched;
			if (T->bHasScaleMin) I.ScaleMin = T->ScaleMin;
			if (T->bHasScaleMax) I.ScaleMax = T->ScaleMax;
			if (I.ScaleMin > I.ScaleMax) { const float Tmp = I.ScaleMin; I.ScaleMin = I.ScaleMax; I.ScaleMax = Tmp; }
			I.ScaleMin = FMath::Clamp(I.ScaleMin, 0.05f, 20.f);
			I.ScaleMax = FMath::Clamp(I.ScaleMax, 0.05f, 20.f);
			I.Density = T->Density;
			I.PlaceMode = T->Place;
			if (T->bHasToppleChance) I.ToppleChance = T->ToppleChance;
		}
		return Defs.Add(I);
	};
	// rocks: tall boulders (scaled height >= 0.85 m) are SOLID (round 0.58 x half footprint collider); the rest crush
	for (int32 I = 0; I < NumRocks; ++I)
	{
		const FFHScatterDef& Df = GFH_Rocks[I];
		// P25: wide flat pebble patches (SandRocksSmall01: 4.6 m wide, 0.53 m tall = a scatter of SMALL rocks the
		// truck is meant to flatten) must stay crushable.  The P25 scale-up had flipped it solid (H*MaxSc 1.11 m)
		// and its fat ~2 m-radius collider then walled off the run-off beside the SS1 line; only compact / tall
		// meshes (plan footprint <= 2.6 x scaled height) are solid.
		// P29/P31: judge "solid vs crushable" by this FBX's resolved scale cap (tune file override or GMaxLinearScale).
		float DefScMax = GMaxLinearScale;
		if (const FFHAssetTune* T = Tunes.Find(NormalizeMeshKey(Df.Mesh))) { if (T->bHasScaleMax) DefScMax = T->ScaleMax; }
		const float ScaledH = Df.H * DefScMax;
		// ── 实心判定：按该 FBX 解算后的缩放上限算缩放高度 ≥0.85m 且最大平面尺寸 ≤2.6×缩放高度才算实心岩石（圆柱碰撞 0.58×半占地），否则可碾压；宽扁的鹅卵石片（SandRocksSmall01）保持可碾压 ──
		const bool bSolid = ScaledH >= 0.85f && FMath::Max(Df.W, Df.D) <= 2.6f * ScaledH;
		// P28 (user): "片状岩石禁止撞飞，但能影响车辆减震" — the wide flat slab mesh is never flung or flattened: it
		// stays on the ground and the suspension takes the hit (crush batch flagged bAffectsSuspension).
		// ── P28 片状岩石：SM_FH_SandRocksSmall01 永不撞飞/碾平，只留在地面并震动车辆悬挂（碾压批次标记 bAffectsSuspension）──
		const bool bSlab = FCString::Stricmp(Df.Mesh, TEXT("SM_FH_SandRocksSmall01")) == 0;
		const int32 DefId = Add(Df, KindRock, bSolid ? 0.f : 0.55f, 0.28f, bSolid, true, bSlab);
		// ── P28 巨型地标岩石：RockFace01/02（FBX 原始约 5m 高）记录 DefId，供远层稀疏放置 ──
		if (FCString::Stricmp(Df.Mesh, TEXT("SM_FH_RockFace01")) == 0) IdGiantRock01 = DefId;
		else if (FCString::Stricmp(Df.Mesh, TEXT("SM_FH_RockFace02")) == 0) IdGiantRock02 = DefId;
		// small-rock / boulder pools mirror the P22/P23 tables: {0,3,4,8,9} carpet the ground, {0..5,8,9} line hollow rims
		// ── 岩石选取池：{0,3,4,8,9} 铺地小石/鹅卵石，{0..5,8,9} 勾画洼地边缘的岩石池 ──
		if (I == 0 || I == 3 || I == 4 || I == 8 || I == 9) IdsRockSmall.Add(DefId);
		if (I <= 5 || I == 8 || I == 9) IdsRockAll.Add(DefId);
	}
	// P88：山体崖壁 / 岩面（PolyForge 新资产），独立登记为实心岩石并保留独立 Id，由远层崖壁通道定向放置
	for (int32 I = 0; I < NumMountainCliffs; ++I)
	{
		const FFHScatterDef& Df = GFH_MountainCliffs[I];
		const int32 DefId = Add(Df, KindRock, 0.f, 0.10f, true, true);
		IdsCliff.Add(DefId);
		if (FCString::Stricmp(Df.Mesh, TEXT("SM_FH_Mountainside")) == 0) IdCliffMountain = DefId;
		else if (FCString::Stricmp(Df.Mesh, TEXT("SM_FH_CoastalCliff02")) == 0) IdCliffCoast = DefId;
	}
	for (int32 I = 0; I < NumPlants; ++I)
	{
		const int32 DefId = Add(GFH_Plants[I], KindPlant, 0.55f, 0.20f, false, true);
		// ── P43：木质植物名单——这些 FBX 即使实例较矮也按“有体积的可撞断木质物”处理（箭袋树、枯树干、树墩、枯枝干）──
		static const TCHAR* const GWoodyNames[] = {
			TEXT("SM_FH_QuiverTree01"), TEXT("SM_FH_QuiverTree02"),
			TEXT("SM_FH_DeadTreeTrunk02"), TEXT("SM_FH_TreeStump01"), TEXT("SM_FH_DeadTreeTrunk"), TEXT("SM_FH_DeadQuiverTrunk"),
			TEXT("SM_FH_DryBranchesMedium01"),
		};
		for (const TCHAR* N : GWoodyNames)
		{
			if (FCString::Stricmp(GFH_Plants[I].Mesh, N) == 0) { Defs[DefId].bWoody = true; break; }
		}
		IdsPlant.Add(DefId);
	}
	// P53（用户：“实现物件包括花草树木岩石的灯照阴影”）：地被杂物（小石子/多肉/小花/落叶/矮灌木）改为投影 —— 此前 bCastShadow=false，
	// 所以地面上的散石、花和灌木在阳光/月光下都没有影子，只剩贴地 AO。
	// P53: ground clutter (pebbles / succulents / small flowers / leaf litter / low shrubs) now casts light shadows as well.
	for (int32 I = 0; I < NumClutter; ++I) IdsClut.Add(Add(GFH_Clutter[I], KindClutter, 0.60f, 0.14f, false, true));
	// P47：骸骨按可碾压杂物登记（不投影到常规杂物池，只进 IdsBone，由近层独立稀疏通道放置）
	for (int32 I = 0; I < NumBones; ++I) IdsBone.Add(Add(GFH_Bones[I], KindClutter, 0.50f, 0.10f, false, true));
	// P92：生态专带目录登记（不进入旧的随机池）——
	//   湿生植物走 KindGrass（可碾压地被，不附带根部沙堆，避免 0.4m 高的蕨/花被沙堆埋住）；
	//   枯根/树桩走 KindClutter 非岩石类（P84 按实例高度自动给实体/可撞翻碰撞）；
	//   海岸礁石走 KindRock 实心（大岩架，带圆柱碰撞与 P25 出弯净空）。
	for (int32 I = 0; I < NumEcoRiparian; ++I) IdsEcoRiparian.Add(Add(GFH_EcoRiparian[I], KindGrass, 0.45f, 0.10f, false, true));
	for (int32 I = 0; I < NumEcoDeadwood; ++I) IdsEcoDeadwood.Add(Add(GFH_EcoDeadwood[I], KindClutter, 0.60f, 0.14f, false, true));
	for (int32 I = 0; I < NumEcoCoast; ++I)
	{
		const int32 DefId = Add(GFH_EcoCoast[I], KindRock, 0.f, 0.10f, true, true);
		if (FCString::Stricmp(GFH_EcoCoast[I].Mesh, TEXT("SM_FH_CoastRocks05")) == 0) IdsEcoCoastNear.Add(DefId);
		else IdsEcoCoastFar.Add(DefId);
	}
	// P53（用户：“实现物件包括花草树木岩石的灯照阴影”）：草（GrassMedium / GrassBermuda / Dandelion / WeedPlant / Shrub04）改为投影；
	// 这些网格走 M_SinaiFoliage 镂空双面母材质，组件侧在 CreateFHScatterComponent 里同时打开 CastShadowAsTwoSided。
	// P53: all grass species now cast light shadows (two-sided masked shadow depth handled in CreateFHScatterComponent).
	for (int32 I = 0; I < NumGrass; ++I) IdsGrass.Add(Add(GFH_Grass[I], KindGrass, 0.45f, 0.10f, false, true));
	for (int32 I = 0; I < NumTrees; ++I) IdsTree.Add(Add(GFH_Trees[I], KindTree, 0.f, 0.03f, false, true));
	// P86：植物根部沙堆定义（不进 Ids* 选取池；Add 后单独记录 DefId，供 PlaceImpl 附带实例化）
	IdSandMound = Add(GFH_SandMound, KindClutter, 0.f, 0.02f, false, false);
}

// =================================================================================================
// P31: per-FBX tuning file (ScatterPerAsset.ini) — template writer, loader, live reload
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::WriteTuneTemplate
// 作用：写出 ScatterPerAsset.ini 注释模板：文件头中文说明（各项含义、改法、实时重载 0.5s 生效）；按 KindName 五类
//   （ROCKS/PLANTS/CLUTTER/GRASS/TREES）分组，每个 FDefInfo 输出 [Mesh] 段及 ;ScaleMin/;ScaleMax/;Density/;Place/;ToppleChance
//   默认值（全部注释掉，去掉行首 ';' 即生效）；UTF-8 保存。
// ----------------------------------------------------------------------------
bool AFuelSinaiMap::FFuelScatterStream::WriteTuneTemplate(const FString& Path) const
{
	FString T;
	T += TEXT("; =============================================================================================\r\n");
	T += TEXT("; FUEL: AFTERBURN — 外部 FBX 散布物件逐项调参表 / per-FBX scatter tuning\r\n");
	T += TEXT("; 每个 [SM_FH_<模型名>] 段对应一个外部 FBX（岩石 / 植物 / 草 / 杂物 / 棕榈树），段名前缀 SM_FH_ 可省略。\r\n");
	T += TEXT("; 去掉行首的 ';' 即生效；保存后游戏运行中约 0.5 秒内自动重载并重建镜头周围的散布（无需重启游戏）。\r\n");
	T += TEXT(";\r\n");
	T += TEXT(";   ScaleMin / ScaleMax : 线性尺寸倍率（1 = FBX 原始尺寸），均匀作用于宽/高/深；默认值写在每段下方\r\n");
	T += TEXT(";   Density             : 该 FBX 的数量倍率（0 = 完全不放置，1 = 默认，0.5 = 该 FBX 数量减半，2 = 加倍）；\r\n");
	T += TEXT(";                          只影响该 FBX 自己的数量，其他物种不会被顶上来补位；可按类型整池调低（如草全设 0.3）\r\n");
	T += TEXT(";   Place               : upright = 垂直直立（默认） | toppled = 翻倒水平放置 | mixed = 随机混合\r\n");
	T += TEXT(";   ToppleChance        : 仅 Place=mixed 时生效，0..1，翻倒的比例（默认 0.5）\r\n");
	T += TEXT("; =============================================================================================\r\n\r\n");
	// ── 类型分组标题（按定义顺序输出分隔注释）──
	static const TCHAR* KindName[5] = { TEXT("ROCKS"), TEXT("PLANTS"), TEXT("CLUTTER"), TEXT("GRASS"), TEXT("TREES") };
	int32 LastKind = -1;
	for (const FDefInfo& I : Defs)
	{
		// ── 类型变化时插入分组分隔线 ──
		if (I.Kind != LastKind)
		{
			LastKind = I.Kind;
			T += FString::Printf(TEXT("; ---------------------------------------------------------------------------------------------\r\n; %s\r\n; ---------------------------------------------------------------------------------------------\r\n"), KindName[FMath::Clamp((int32)I.Kind, 0, 4)]);
		}
		T += FString::Printf(TEXT("[%s]\r\n"), I.D->Mesh);
		T += FString::Printf(TEXT(";ScaleMin=%.2f\r\n;ScaleMax=%.2f\r\n;Density=%.2f\r\n;Place=%s\r\n;ToppleChance=%.2f\r\n\r\n"),
			I.ScaleMin, I.ScaleMax, I.Density, I.PlaceMode == 1 ? TEXT("toppled") : (I.PlaceMode == 2 ? TEXT("mixed") : TEXT("upright")), I.ToppleChance);
	}
	return FFileHelper::SaveStringToFile(T, *Path, FFileHelper::EEncodingOptions::ForceUTF8);
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::InitTunes
// 作用：P31 调参文件定位——优先 <ProjectDir>/ScatterPerAsset.ini（开发：D:\sgames\fuel-race\ScatterPerAsset.ini；
//   Shipping：Build\Windows\FuelRace\ScatterPerAsset.ini），其次 <ProjectSavedDir>/ScatterPerAsset.ini；都不存在则写模板到前者
//   （失败再写后者）→ 立即强制加载（RefreshTunesIfChanged(true)）→ 打印匹配到的段数与日志。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::InitTunes()
{
	// P31: look for the tuning file in <ProjectDir> first (dev: D:\sgames\fuel-race\ScatterPerAsset.ini; Shipping:
	// Build\Windows\FuelRace\ScatterPerAsset.ini), then <ProjectSavedDir>.  Missing -> write the commented template.
	// ── 查找顺序：工程根目录 → Saved 目录；都不存在则在工程根目录写出注释模板 ──
	const FString Proj = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("ScatterPerAsset.ini"));
	const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ScatterPerAsset.ini"));
	if (IFileManager::Get().FileExists(*Proj)) TuneFile = Proj;
	else if (IFileManager::Get().FileExists(*Saved)) TuneFile = Saved;
	else
	{
		TuneFile = Proj;
		if (!WriteTuneTemplate(Proj)) { TuneFile = Saved; WriteTuneTemplate(Saved); }
	}
	LastTunePoll = -1e9;
	TuneStamp = FDateTime::MinValue();
	RefreshTunesIfChanged(true);
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P31 per-FBX tuning file: %s (sections matched %d/%d defs)"), *TuneFile, NumTuneMatched, Defs.Num());
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::RefreshTunesIfChanged
// 作用：实时重载调参——最多每 0.5s 检查一次文件时间戳；未变/不可读则保持现有调参；变化时重读文件 → 替换 Tunes → 重新
//   BuildDefs() 解算每个 FBX 的缩放/密度/放置模式 → 统计匹配段数、未知段数、前 24 个摘要并打印日志 → 若之前已有目录则
//   置 bForceSync=true，让镜头周围的活格子按新参数重建。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::RefreshTunesIfChanged(bool bForceReload)
{
	const double Now = FPlatformTime::Seconds();
	// ── 轮询节流：非强制时 0.5s 最多检查一次 ──
	if (!bForceReload && Now - LastTunePoll < 0.5) return;
	LastTunePoll = Now;
	if (TuneFile.IsEmpty()) return;
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*TuneFile);
	if (Stamp == FDateTime::MinValue()) return; // file missing / unreadable -> keep the current tuning
	if (!bForceReload && Stamp == TuneStamp) return;
	TuneStamp = Stamp;
	TMap<FString, FFHAssetTune> NewTunes;
	if (!LoadAssetTunes(TuneFile, NewTunes))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-SCATTER] P31 could not read %s"), *TuneFile);
		return;
	}
	Tunes = MoveTemp(NewTunes);
	const bool bHadDefs = Defs.Num() > 0;
	// ── 重新解算全部 FBX 的 ScaleMin/ScaleMax/Density/PlaceMode ──
	BuildDefs(); // re-resolve ScaleMin/ScaleMax/Density/PlaceMode for every FBX
	TSet<FString> DefKeys;
	FString Summary;
	int32 Shown = 0, Unknown = 0;
	for (const FDefInfo& I : Defs)
	{
		const FString Key = NormalizeMeshKey(I.D->Mesh);
		DefKeys.Add(Key);
		if (!Tunes.Contains(Key)) continue;
		if (Shown < 24)
		{
			Summary += FString::Printf(TEXT(" %s[%.2f..%.2f d=%.2f %s]"), I.D->Mesh, I.ScaleMin, I.ScaleMax, I.Density,
				I.PlaceMode == 1 ? TEXT("toppled") : (I.PlaceMode == 2 ? TEXT("mixed") : TEXT("upright")));
			++Shown;
		}
	}
	for (const auto& KV : Tunes) if (!DefKeys.Contains(KV.Key)) ++Unknown;
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P31 per-FBX tune loaded (%s): %d/%d sections matched, %d unknown%s%s"),
		*TuneFile, NumTuneMatched, Defs.Num(), Unknown, Shown > 0 ? TEXT(" |") : TEXT(""), *Summary);
	// ── P60：打印各候选池按 Weight 加权的平均密度 D=Σ(w·d)/Σw —— 正常全 1.0，若该池全部改了 Density 则显示对应倍率 ──
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P60 pool density: rock=%.3f plant=%.3f bould=%.3f clut=%.3f grass=%.3f tree=%.3f bone=%.3f"),
		PoolDensity(IdsRockSmall), PoolDensity(IdsPlant), PoolDensity(IdsRockAll), PoolDensity(IdsClut), PoolDensity(IdsGrass), PoolDensity(IdsTree), PoolDensity(IdsBone));
	// ── 标记强制同步：下一帧 UpdateScatterStream 会释放并重建镜头周围的全部活格子 ──
	if (bHadDefs)
	{
		// live cells were generated with the previous catalogue -> rebuild everything around the camera
		bForceSync = true;
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P31 tuning reload: live scatter cells will rebuild"));
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::BuildRoadSegs
// 作用：为四场西奈赛事（Event 0/3/4/5）建立道路段索引：逐赛段按门采样区间取路线采样点，生成本地米坐标路段 FRoadSeg
//   （半宽 = 赛段路面半宽米），加入 RoadSegs 并把其下标放入以路段中点 500m 网格为键的 RoadBucket 哈希桶。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::BuildRoadSegs()
{
	RoadSegs.Reset();
	RoadBucket.Reset();
	// ── 四场使用西奈地图的赛事：Event 0 主赛事 + Event 3 耐力赛 / 4 冲刺杯 / 5 卡姆辛狂飙 ──
	static const int32 Events[4] = { 0, 3, 4, 5 };
	for (int32 Ei = 0; Ei < 4; ++Ei)
	{
		const int32 E = Events[Ei];
		FFuelSinaiRouteSampler RS;
		RS.Init(E);
		const FTrackData& T = FFuelTracks::Get(E);
		const FSinaiGeom& G = SinaiGeomFor(E);
		for (int32 K = 0; K < RS.NumStages; ++K)
		{
			const float HwM = G.Stages[FMath::Clamp(K, 0, FuelConst::SinaiStageCount - 1)].HalfWidthCm * 0.01f;
			const int32 S0 = FMath::Clamp(RS.GateSample[K], 0, T.Samples.Num() - 1);
			const int32 S1 = FMath::Clamp(RS.GateSample[K + 1], 0, T.Samples.Num() - 1);
			for (int32 S = S0; S < S1; ++S)
			{
				const FVector& A = T.Samples[S];
				const FVector& B = T.Samples[S + 1];
				FRoadSeg Seg;
				Seg.Ax = (A.X - FuelConst::SinaiOriginXCm) * 0.01f; Seg.Ay = A.Y * 0.01f;
				Seg.Bx = (B.X - FuelConst::SinaiOriginXCm) * 0.01f; Seg.By = B.Y * 0.01f;
				Seg.Hw = HwM;
				const int32 Idx = RoadSegs.Add(Seg);
				const int32 BX = FMath::FloorToInt(((A.X + B.X) * 0.5f) / GRoadBucketCm);
				const int32 BY = FMath::FloorToInt(((A.Y + B.Y) * 0.5f) / GRoadBucketCm);
				RoadBucket.FindOrAdd(RoadBucketKey(BX, BY)).Add(Idx);
			}
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::GatherSegs
// 作用：收集可能与矩形 [X0,X1]×[Y0,Y1] 相关（边距 MarginCm）的路段下标：边距外扩 +16m 作为路段半长余量，扫描覆盖的 500m
//   桶，再用“路段中点到区域中心距离 ≤ 区域半对角 + 边距 + 12m”做粗筛，结果写入 OutIdx。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::GatherSegs(float X0, float Y0, float X1, float Y1, float MarginCm, TArray<int32>& OutIdx) const
{
	OutIdx.Reset();
	if (RoadBucket.Num() == 0) return;
	// ── 边距外加 16m：补偿约 22m 长路段的一半长度 ──
	const float Mx = MarginCm + 1600.f; // + headroom for the half length of a ~22 m segment
	const int32 BX0 = FMath::FloorToInt((X0 - Mx) / GRoadBucketCm), BX1 = FMath::FloorToInt((X1 + Mx) / GRoadBucketCm);
	const int32 BY0 = FMath::FloorToInt((Y0 - Mx) / GRoadBucketCm), BY1 = FMath::FloorToInt((Y1 + Mx) / GRoadBucketCm);
	const float Cxm = (X0 + X1) * 0.5f, Cym = (Y0 + Y1) * 0.5f;
	const float HalfDiagM = 0.5f * FMath::Sqrt((X1 - X0) * (X1 - X0) + (Y1 - Y0) * (Y1 - Y0)) * 0.01f;
	const float LimM = HalfDiagM + (Mx * 0.01f) + 12.f;
	const float Lcx = (Cxm - FuelConst::SinaiOriginXCm) * 0.01f, Lcy = Cym * 0.01f;
	for (int32 BY = BY0; BY <= BY1; ++BY)
	{
		for (int32 BX = BX0; BX <= BX1; ++BX)
		{
			const TArray<int32>* Bucket = RoadBucket.Find(RoadBucketKey(BX, BY));
			if (!Bucket) continue;
			for (const int32 Idx : *Bucket)
			{
				const FRoadSeg& Sg = RoadSegs[Idx];
				const float dx = (Sg.Ax + Sg.Bx) * 0.5f - Lcx, dy = (Sg.Ay + Sg.By) * 0.5f - Lcy;
				if (dx * dx + dy * dy <= LimM * LimM) OutIdx.Add(Idx);
			}
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::BuildProbe
// 作用：在格子左下角 (X0,Y0)、边长 CellCm 的区域布 5×5 探测网格：每节点取地形高度 Z、洼地深度 HollowDepthCm、盐碱权重
//   SinaiSaltWeight；第二遍用左右/上下相邻节点高度差中心差分求坡度 |∇h|（rise/run）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::BuildProbe(float X0, float Y0, float CellCm, FProbeGrid& G) const
{
	G.X0 = X0; G.Y0 = Y0; G.N = 5; G.Step = CellCm / (float)(G.N - 1);
	for (int32 J = 0; J < G.N; ++J)
	{
		for (int32 I = 0; I < G.N; ++I)
		{
			const float X = X0 + I * G.Step, Y = Y0 + J * G.Step;
			const int32 Idx = J * G.N + I;
			G.Z[Idx] = SinaiH(X, Y);
			G.D[Idx] = HollowDepthCm(X, Y);
			// ── P28：记录盐碱（sabkha）权重 0..1——盐盘内禁止植物且物件稀疏，边缘在 0.10..0.45 之间渐隐过渡 ──
			G.Salt[Idx] = FFuelTerrain::SinaiSaltWeight(X, Y); // P28: salt pan gets no plants + sparse rocks
		}
	}
	for (int32 J = 0; J < G.N; ++J)
	{
		for (int32 I = 0; I < G.N; ++I)
		{
			const int32 I0 = FMath::Max(I - 1, 0), I1 = FMath::Min(I + 1, G.N - 1);
			const int32 J0 = FMath::Max(J - 1, 0), J1 = FMath::Min(J + 1, G.N - 1);
			const float GX = (G.Z[J * G.N + I1] - G.Z[J * G.N + I0]) / ((I1 - I0) * G.Step);
			const float GY = (G.Z[J1 * G.N + I] - G.Z[J0 * G.N + I]) / ((J1 - J0) * G.Step);
			// ── 坡度：左右/上下相邻节点（边界夹紧）高度差 / 距离，取梯度模 ──
			G.Slope[J * G.N + I] = FMath::Sqrt(GX * GX + GY * GY);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::PickFrom
// 作用：P31——在候选池 Sel 中按 Weight×Density 加权随机挑选一个 DefId；池总权重为 0（所有 FBX Density=0）时返回 -1，
//   调用方据此跳过该候选。
// ----------------------------------------------------------------------------
int32 AFuelSinaiMap::FFuelScatterStream::PickFrom(const TArray<int32>& Sel, FRandomStream& Rng) const
{
	// P31: per-FBX Density multiplies the selection weight (0 = this FBX is never placed).
	float S = 0.f;
	// ── 权重和 = Σ Weight × Density；逐个扣减随机值定位所选定义（跳过 Density=0 的项，末尾兜底再扫一遍）──
	for (const int32 Id : Sel) S += Defs[Id].D->Weight * Defs[Id].Density;
	if (S <= 0.f) return -1;
	float V = Rng.FRand() * S;
	for (const int32 Id : Sel)
	{
		V -= Defs[Id].D->Weight * Defs[Id].Density;
		if (V <= 0.f && Defs[Id].Density > 0.f) return Id;
	}
	for (int32 I = Sel.Num() - 1; I >= 0; --I) if (Defs[Sel[I]].Density > 0.f) return Sel[I];
	return -1;
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::PoolDensity
// 作用：P60——计算候选池的平均密度 D = Σ(Weight×Density)/ΣWeight（按 Weight 加权；池为空或权重和为 0 返回 0）。
//   PickFrom 的 w×d 抽取除以 Σ(w×d) 后会被归一化抵消，单靠它改 Density 只改占比、不改数量；调用方再用本函数把
//   各类型的接受概率缩放 D 倍，于是某物种的期望数量 = 基线 × d_i（其余物种数量不受影响）。
// ----------------------------------------------------------------------------
float AFuelSinaiMap::FFuelScatterStream::PoolDensity(const TArray<int32>& Sel) const
{
	float Sw = 0.f, Swd = 0.f;
	for (const int32 Id : Sel)
	{
		const float W = Defs[Id].D->Weight;
		Sw += W;
		Swd += W * Defs[Id].Density;
	}
	return Sw > 0.f ? Swd / Sw : 0.f;
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::Place
// 作用：校验一个候选点并生成实例变换（加入 Out[DefId]），成功返回 true：
//   1) 可玩边界；2) 缩放 Sc = Lerp(ScaleMin, ScaleMax, Pow(rand, 0.75))；3) 放置模式 PlaceMode 决定是否翻倒（1 必翻倒 /
//      2 混合按 ToppleChance 概率）；4) 净空 Clear = MinClearM + 0.58×半占地×Sc（实心岩石再 +10.5m 出弯缓冲；翻倒实例再加
//      躺倒长度 max(占地,H)×Sc），Clr 不足拒绝；5) SlopeCap>0 时查探测网格坡度；6) 地面采样半径 0.40×占地×Sc（翻倒取更长
//      footprint），9 点最低 <30cm 视为海/岸线拒绝，最高-最低超过 max(38cm, 0.30×H×Sc) + 容差判太陡拒绝；
//   7) 直立：随机偏航、倾斜 ±4°（硬质沉入型为 ±11°），Z = 最低点 − Sink×H×Sc；翻倒：Roll≈±90°±5°、Pitch ±5°，按旋转后
//      包围盒最低点落地 Z = ZLo − Sink×ExtZ×Sc − MinZ×Sc。
// ----------------------------------------------------------------------------
bool AFuelSinaiMap::FFuelScatterStream::PlaceImpl(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, float MinClearM, float ExtraSlopeTolCm, float SlopeCap,
	const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng, bool bShore) const
{
	const FFHScatterDef& Df = *DI.D;
	if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) return false;
	const float FootprintM = FMath::Max(Df.W, Df.D);
	// P25: roll the FULL [MinSc, MaxSc] range for every asset, including the wide multi-object sets and big
	// shrubs that P22 pinned to <= 1.0 - the user still saw those as too small ("其他物体也一样").  A mild
	// pow(rand, 0.75) skew lets the typical instance sit a little above the midpoint so a random crowd reads
	// as "grown", while the low tail keeps the natural size variety.
	// P29 (user: "宽高都调整为5倍"): every FBX scatter asset may be rolled up to 5 x its authored linear size
	// (uniform scale <= GMaxLinearScale = 5.0); FHScaleRange() derives the per-def [ScMin, ScMax] from the def's
	// own authored MinSc/MaxSc spread so specimens still vary in size.
	// P31: [ScaleMin, ScaleMax] now come pre-resolved in FDefInfo (ScatterPerAsset.ini can override them per FBX).
	// ── P25/P29/P31 缩放采样：每个资产都完整滚 [ScaleMin, ScaleMax]，Pow(rand,0.75) 让典型个体略大于中值，整体显得“长成了”，低尾保留自然大小差异 ──
	const float Sc = FMath::Lerp(DI.ScaleMin, DI.ScaleMax, FMath::Pow(Rng.FRand(), 0.75f));
	// P31: placement mode — "翻倒水平放置" (toppled): roll the instance 90° onto its side (long axis horizontal);
	// PlaceMode 2 (mixed) topples each instance with probability ToppleChance.
	// ── P31 放置方式：翻倒水平放置（Roll≈90°，长轴水平）；混合模式按 ToppleChance 概率翻倒 ──
	const bool bToppled = DI.PlaceMode == 1 || (DI.PlaceMode == 2 && Rng.FRand() < DI.ToppleChance);
	// P29: with instances up to 5x the authored size, EVERY asset (not only solid boulders) keeps its own scaled
	// footprint radius (0.58 x half footprint) off the pavement, so a 5x slab / shrub / boulder can never lie on the
	// drivable ribbon.  Solid boulders additionally keep the P25 +10.5 m run-off buffer: a car that cuts a bend needs
	// a strip of drivable ground between the ribbon edge and the first solid rock (race QA: the QA pilot and AI grid
	// cut the inside of the SS1 bends by 8-14 m at 200+ km/h; a Boulder06 9.8 m and a Boulder02 12 m off the edge
	// were both hit).  Only crushable scenery (grass, scrub, pebble patches, small rocks) lines the ribbon edge.
	// ── P29：实例最大可放到 5 倍，所以每个资产（不只实心岩石）都按自身缩放后的占地半径（0.58×半占地）远离路面 ──
	float Clear = MinClearM + 0.58f * 0.5f * FootprintM * Sc;
	// ── P25 实心岩石再额外 +10.5m 出弯缓冲：保证路带边缘到第一块实心岩石之间留出可行驶地面（QA 中赛车常切内弯 8-14m）；只有可碾压景物才贴着路缘 ──
	if (DI.bSolidRock) Clear += 10.5f;
	// ── 翻倒实例横躺最多 H×Sc，把它整段躺倒长度计入净空，避免横在路面上 ──
	if (bToppled) Clear += FMath::Max(FootprintM, Df.H) * Sc; // P31: a fallen trunk lies across up to H*Sc — keep it off the ribbon
	// ── 净空不足直接拒绝 ──
	if (Clr < Clear) return false;
	// ── 坡度上限校验：从探测网格双线性采样该点坡度，超限拒绝 ──
	if (SlopeCap > 0.f)
	{
		float Dp, Sp;
		PG.Sample((Xw - CellX0) / CellCm, (Yw - CellY0) / CellCm, Dp, Sp);
		if (Sp > SlopeCap) return false;
	}
	// P31: a lying instance spans its long (H) axis horizontally -> sample the ground over that longer footprint.
	const float Risk = bToppled ? FMath::Max(FootprintM, Df.H) : FootprintM;
	// ── 地面采样半径：直立取 0.40×占地×缩放（cm）；翻倒时 Risk 取躺倒后的最大水平跨度 ──
	const float Rad = 0.40f * Risk * Sc * 100.f;
	float ZLo, ZHi;
	SampleGround(Xw, Yw, Rad, ZLo, ZHi);
	// ── 最低样本 <30cm 视为海面/岸线，拒绝；P92 海岸礁石通道 bShore=true 放宽到 ≥2cm（只允许落在滩涂/潮间带，不进水）──
	if (bShore) { if (ZLo < 2.f) return false; }
	else if (ZLo < 30.f) return false; // sea / shoreline
	// ── 占地内高差过大（默认 max(38cm, 0.30×高度) + 额外容差，草可放宽 46cm）判为太陡，拒绝 ──
	if (ZHi - ZLo > FMath::Max(38.f, 0.30f * Df.H * Sc * 100.f) + ExtraSlopeTolCm) return false; // too steep for this asset
	// ── 姿态与落地：随机偏航；翻倒（Roll≈±90°±5°、Pitch ±5°）用旋转后包围盒最低点落地；直立倾斜 ±4°（Sink≥0.10 的硬质沉入型 ±11°），Z = 最低地面 − Sink×H×Sc ──
	FRotator Rot;
	Rot.Yaw = Rng.FRandRange(0.f, 360.f);
	float Z;
	if (bToppled)
	{
		// P31: rolled onto its side (roll ~ ±90°, small jitter) and grounded by the ROTATED bbox: lowest corner at
		// ZLo - Sink x vertical extent of the lying bbox (works for wide trunks and thin poles alike).
		// ── 翻倒：随机左右侧滚方向，Roll = ±90° + 抖动，微小俯仰；按旋转后包围盒最低角贴合最低地面再下沉 Sink×竖向高度 ──
		const float Sign = Rng.FRand() < 0.5f ? 1.f : -1.f;
		Rot.Pitch = Rng.FRandRange(-5.f, 5.f);
		Rot.Roll = Sign * 90.f + Rng.FRandRange(-5.f, 5.f);
		float MinZCm, ExtZCm;
		RotatedBoundsZCm(Df, Rot.Quaternion(), MinZCm, ExtZCm);
		Z = ZLo - Df.Sink * ExtZCm * Sc - MinZCm * Sc;
	}
		else if (DI.Kind == KindRock)
		{
			// P98e：岩石/扁平岩板按坡度摆正——沿足迹半径取地形高度差分求坡面法线，按扁平度贴合坡度：
			//   扁平岩板（H <= 0.45×最大平面尺寸，如 SandRocksSmall01 片状岩）完全贴合坡面，普通巨石贴合 60%；
			//   在此基础上叠加相对坡面的 ±2° 随机抖动。落地高度改用中心地面（贴合坡面后以中心为基准才四边贴地，
			//   原先一律取足迹最低点 + 独立随机倾斜，在坡上必然一侧翘起悬空）。
			const float FootCm = FootprintM * Sc * 100.f;
			const float Gd = FMath::Clamp(0.32f * FootCm, 80.f, 600.f);
			const float Gx = (SinaiH(Xw + Gd, Yw) - SinaiH(Xw - Gd, Yw)) / (2.f * Gd);
			const float Gy = (SinaiH(Xw, Yw + Gd) - SinaiH(Xw, Yw - Gd)) / (2.f * Gd);
			FVector Nrm = FVector(-Gx, -Gy, 1.f).GetSafeNormal();
			const float Flat = (Df.H <= 0.45f * FMath::Max(Df.W, Df.D)) ? 1.f : 0.6f;
			Nrm = FMath::Lerp(FVector::UpVector, Nrm, Flat).GetSafeNormal();
			const float YawRad = FMath::DegreesToRadians(Rot.Yaw);
			const FQuat QAlign = FQuat::FindBetweenNormals(FVector::UpVector, Nrm) * FQuat(FVector::UpVector, YawRad);
			const FQuat QJit(FRotator(Rng.FRandRange(-2.f, 2.f), 0.f, Rng.FRandRange(-2.f, 2.f)));
			Rot = (QAlign * QJit).Rotator();
			const float ZcHere = SinaiH(Xw, Yw);
			Z = ZcHere - Df.Sink * Df.H * Sc * 100.f - 2.f;
		}
		else
		{
			const float Tilt = (Df.Sink >= 0.10f) ? 11.f : 4.f;
			// ── 直立：小幅随机倾斜（硬质沉入型 11°、其余 4°），Z 取最低样本 − Sink×H×Sc ──
			Rot.Pitch = Rng.FRandRange(-Tilt, Tilt);
			Rot.Roll = Rng.FRandRange(-Tilt, Tilt);
			Z = ZLo - Df.Sink * Df.H * Sc * 100.f;
	}
	// ── 写入该定义在本格的实例列表（统一缩放 XYZ=Sc）──
	Out[DefId].Add(FTransform(Rot, FVector(Xw, Yw, Z), FVector(Sc)));
	// P86：沙漠植物根部沙尘堆积——按植株冠幅在根部附带一块程序化沙堆（底心枢轴，略沉入地面 3cm，
	// 与坡面融合）；只给直立植物（翻倒/枯木不加），沙堆本身不参与碰撞/碾压且不投影。
	if (IdSandMound >= 0 && DI.Kind == KindPlant && !bToppled && DefId != IdSandMound && Out.IsValidIndex(IdSandMound))
	{
		const float MSc = FMath::Clamp(0.52f * FootprintM * Sc, 0.32f, 1.55f);
		const float MYaw = Rng.FRandRange(0.f, 360.f);
		// 随机偏心 0..14cm，模拟迎风侧/根部沙堆不对称
		const float MA = Rng.FRandRange(0.f, 6.2831853f);
		const float MR = Rng.FRandRange(0.f, 14.f) * MSc;
		const float MX = Xw + FMath::Cos(MA) * MR, MY = Yw + FMath::Sin(MA) * MR;
		const float MZ = FFuelTerrain::HeightCm(MX, MY) - 3.f;
		Out[IdSandMound].Add(FTransform(FRotator(0.f, MYaw, 0.f), FVector(MX, MY, MZ), FVector(MSc)));
	}
	return true;
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::PlaceCliff（P88 真实地貌山体崖壁）
// 作用：在远层陡坡/山体上定向放置 PolyForge 扫掠崖壁块（mountainside / coastal_cliff_02）：
//   1) 只接受坡度 ≥0.20（海岸崖块 0.16）、盐度 ≤0.25、海拔合适且离路足够远的候选点；
//   2) 用 ±Gd 高程差分求下坡方向，岩面（本地 +Y）朝向下坡并随坡度后仰 0~35°（约 0.75×坡角），
//      本地 +Z 沿坡向上；再做少量偏航/滚转抖动；
//   3) 只接受崖体后方 terrain 继续抬升的凹坡（防止封口背面从山脊背面探出成平板），沿足迹采样 9 点取最低地面，
//      再按高度 15%（至少 1.6m）+ 进深 6% 深埋，确保崖脚埋入坡面、只露出中部岩层露头；
//   4) 仍登记为实心岩石碰撞（巨石轮廓使用同一碰撞登记）。
// ----------------------------------------------------------------------------
bool AFuelSinaiMap::FFuelScatterStream::PlaceCliff(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, bool bCoastal,
	const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng) const
{
	const FFHScatterDef& Df = *DI.D;
	if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) return false;
	const float Sc = FMath::Lerp(DI.ScaleMin, DI.ScaleMax, FMath::Pow(Rng.FRand(), 0.72f));
	const float FootCm = FMath::Max(Df.W, Df.D) * Sc * 100.f;
	// 离路净空：崖体半占地 + 20m，保证不侵入赛道路面与出弯缓冲区
	if (Clr < 20.f + 0.50f * FootCm * 0.01f) return false;
	float Dp, Sp;
	PG.Sample((Xw - CellX0) / CellCm, (Yw - CellY0) / CellCm, Dp, Sp);
	// 坡度：只落在山体/山坡陡面，沙丘平缓面保持开阔；海岸崖壁允许略缓
	if (Sp < (bCoastal ? 0.18f : 0.22f) || Sp > 1.35f) return false;
	if (PG.SampleSalt((Xw - CellX0) / CellCm, (Yw - CellY0) / CellCm) > 0.25f) return false;
	const float Zc = SinaiH(Xw, Yw);
	if (Zc < 120.f) return false; // 海/滩地
	if (bCoastal && Zc > 9000.f) return false; // 海岸崖块只用于低海拔崖壁
	if (!bCoastal && Zc < 450.f) return false; // 山体崖块只在高于约 4.5m 的丘陵/山体
	// 细尺度高程差分：下坡方向（崖面朝外的一侧）
	const float Gd = FMath::Clamp(FootCm * 0.22f, 900.f, 2600.f);
	const float Gx = (SinaiH(Xw + Gd, Yw) - SinaiH(Xw - Gd, Yw)) / (2.f * Gd);
	const float Gy = (SinaiH(Xw, Yw + Gd) - SinaiH(Xw, Yw - Gd)) / (2.f * Gd);
	const float GMag = FMath::Sqrt(Gx * Gx + Gy * Gy);
	if (GMag < (bCoastal ? 0.14f : 0.20f) || GMag > 1.50f) return false;
	const float Dx = -Gx / GMag, Dy = -Gy / GMag; // 下坡单位向量（指向低处）
	// P88 贴坡朝向：岩面（本地 +Y）朝向下坡，并随坡度向后仰 0~35°（坡度越陡后仰越多，约 0.75×坡角），
	// 让崖顶靠入山体、崖脚探出坡面；本地 +Z 沿坡向上并随之后仰。不会是“平铺在地面”的岩板，也避免直立薄板穿帮。
	const float SlopeAng = FMath::Atan(GMag);
	const float Lean = FMath::Min(FMath::DegreesToRadians(35.f), 0.75f * SlopeAng);
	const float Cl = FMath::Cos(Lean), Sl = FMath::Sin(Lean);
	const FVector Nrm(Dx * Cl, Dy * Cl, Sl);
	const FVector UpW(0.f, 0.f, 1.f);
	FVector Upslope = (UpW - Nrm * FVector::DotProduct(UpW, Nrm)).GetSafeNormal();
	if (Upslope.IsNearlyZero()) Upslope = FVector(0.f, 0.f, 1.f);
	const FQuat QAlign = FRotationMatrix::MakeFromZY(Upslope, Nrm).ToQuat();
	const FQuat QYaw(FVector(0.f, 0.f, 1.f), FMath::DegreesToRadians(Rng.FRandRange(-10.f, 10.f)));
	const FQuat QRoll(FVector(0.f, 1.f, 0.f), FMath::DegreesToRadians(Rng.FRandRange(-4.f, 4.f)));
	const FRotator Rot = (QAlign * QYaw * QRoll).Rotator();
	// 沿朝向下坡的椭圆足迹采样 9 点，取最低地面作为崖脚基准（避免下坡侧悬空）
	const float Hx = Df.W * Sc * 50.f; // 半宽 cm（沿等高线）
	const float Hy = Df.D * Sc * 50.f; // 半进深 cm（沿坡向）
	const float Rx = -Dy, Ry = Dx;     // 等高线方向单位向量
	float ZLo = Zc;
	auto GS = [&](float FX, float FY) { ZLo = FMath::Min(ZLo, SinaiH(Xw + FX, Yw + FY)); };
	GS(Dx * Hy, Dy * Hy); GS(-Dx * Hy, -Dy * Hy);
	GS(Rx * Hx * 0.78f, Ry * Hx * 0.78f); GS(-Rx * Hx * 0.78f, -Ry * Hx * 0.78f);
	GS(Dx * Hy * 0.75f + Rx * Hx * 0.65f, Dy * Hy * 0.75f + Ry * Hx * 0.65f);
	GS(Dx * Hy * 0.75f - Rx * Hx * 0.65f, Dy * Hy * 0.75f - Ry * Hx * 0.65f);
	GS(-Dx * Hy * 0.75f + Rx * Hx * 0.65f, -Dy * Hy * 0.75f + Ry * Hx * 0.65f);
	GS(-Dx * Hy * 0.75f - Rx * Hx * 0.65f, -Dy * Hy * 0.75f - Ry * Hx * 0.65f);
	if (ZLo < 40.f) return false;
	// 凹坡校验：崖体后方（上坡方向）地形必须继续抬升到崖体中上部，保证封口背面埋在山体里、
	// 不会从山脊/凸坡背面探出成一块悬空的平板；只接受山体连续抬升的坡面。
	const float Hcm = Df.H * Sc * 100.f;
	const float BehindDist = FMath::Max(Hy * 1.4f, 0.45f * FootCm);
	const float ZBehind = SinaiH(Xw - Dx * BehindDist, Yw - Dy * BehindDist);
	if (ZBehind < Zc + 0.20f * Hcm) return false;
	// 额外下沉：高度的 15%（至少 1.6m）+ 进深的 6%，配合后仰把崖脚/切边压入坡面，只露出中部岩层露头
	const float Z = ZLo - FMath::Max(160.f, 0.15f * Hcm) - 0.06f * Hy;
	Out[DefId].Add(FTransform(Rot, FVector(Xw, Yw, Z), FVector(Sc)));
	static const bool bCliffLog = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_CLIFF_LOG")).IsEmpty();
	if (bCliffLog)
	{
		const FVector FrontW = QAlign.RotateVector(FVector(0.f, 1.f, 0.f));
		UE_LOG(LogTemp, Display, TEXT("[FR-CLIFF] %s at (%.0f,%.0f,%.0f) sc=%.2f pitch=%.0f yaw=%.0f roll=%.0f slope=%.2f sink=%.0f front=(%.2f,%.2f,%.2f)"),
			Df.Mesh, Xw, Yw, Z, Sc, Rot.Pitch, Rot.Yaw, Rot.Roll, GMag, Zc - Z, FrontW.X, FrontW.Y, FrontW.Z);
	}
	return true;
}

// =================================================================================================
// cell generation
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::GenerateCell
// 作用：生成一个格子（近层 100m 或远层 300m）的全部散布实例并提交（详见文件头“核心流程”对该函数的完整步骤说明）。
// 要点：非追加模式先清空 Cell 资源记录；越界格直接返回；收集附近路段（GRoadMarginM=48m 边距）并构造 ClearanceM 净空函数
//   （点到各路段的最近距离 − 该路段半宽，米）；建 5×5 探测网格；用格子盐值 0x9E37 的独立 RNG 为每类型抽取固定子集
//   （近层：草 2/植物 2/杂物 3/小石 2/巨石 1；远层：植物 2/小石 2/巨石 2/树 2）保证 L0 与 L1 候选流嵌套；随后按
//   bNear 分支执行近层或远层候选循环；最后 CommitCell 提交并累计耗时/计数。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::GenerateCell(AFuelSinaiMap* Map, FCell& Cell, int32 CX, int32 CY, bool bNear, uint8 Tier, bool bAppend)
{
	using namespace FuelTypesLocal;
	const double T0 = FPlatformTime::Seconds();
	// ── 格边长：近层 100m / 远层 300m；左上角 (X0,Y0) ──
	const float CellCm = bNear ? GCellNear : GCellFar;
	const float X0 = (float)CX * CellCm, Y0 = (float)CY * CellCm, X1 = X0 + CellCm, Y1 = Y0 + CellCm;
	Cell.Tier = Tier;
	if (!bAppend)
	{
		Cell.Instances = 0;
		Cell.SlotIdx.Reset();
		Cell.CrushBatchIds.Reset();
		Cell.ColliderSlots.Reset();
	}
	// ── 完全落在可玩区域外的格子直接返回（空格子，不占任何资源）──
	if (X1 < GMinX || X0 > GMaxX || Y1 < GMinY || Y0 > GMaxY) return; // outside the drivable box: empty cell

	TArray<TArray<FTransform>> Out;
	Out.SetNum(Defs.Num());

	// ---- road segments near this cell (all four events) ---------------------------------------------------------
	TArray<int32> SegIdx;
	GatherSegs(X0, Y0, X1, Y1, GRoadMarginM * 100.f, SegIdx);
	TArray<FRoadSeg> Segs;
	Segs.Reserve(SegIdx.Num());
	for (const int32 Idx : SegIdx) Segs.Add(RoadSegs[Idx]);
	const float OrgXM = FuelConst::SinaiOriginXCm * 0.01f;
	// ── ClearanceM：求 (Xw,Yw) 到附近所有路段（线段投影，T 夹 0..1）的最小距离，再减去对应路段半宽；无路段时返回 1000m ──
	auto ClearanceM = [&Segs, OrgXM](float Xw, float Yw) -> float
	{
		if (Segs.Num() == 0) return 1000.f;
		const float LX = Xw * 0.01f - OrgXM, LY = Yw * 0.01f;
		float BestD2 = 1.e12f, BestHw = 0.f;
		for (const FRoadSeg& S : Segs)
		{
			const float dx = S.Bx - S.Ax, dy = S.By - S.Ay;
			const float L2 = dx * dx + dy * dy;
			float T = L2 > 1.e-6f ? ((LX - S.Ax) * dx + (LY - S.Ay) * dy) / L2 : 0.f;
			T = FMath::Clamp(T, 0.f, 1.f);
			const float ex = S.Ax + dx * T - LX, ey = S.Ay + dy * T - LY;
			const float D2 = ex * ex + ey * ey;
			if (D2 < BestD2) { BestD2 = D2; BestHw = S.Hw; }
		}
		return FMath::Sqrt(BestD2) - BestHw;
	};

	// ---- terrain probe grid (hollow depth / slope / height on 5 x 5 nodes) --------------------------------------
	// ── 构建 5×5 探测网格（洼地深度/坡度/高度/盐碱权重）──
	FProbeGrid PG;
	BuildProbe(X0, Y0, CellCm, PG);
	// P55 profiling: probe + road gather done
	const double TProbe = FPlatformTime::Seconds();
	ProfProbeSec += TProbe - T0;
	ProfSegs += Segs.Num();
	const double ProfPlaceStart = ProfPlaceSec;

	// ---- per-cell def subset (same for L0 and L1 so the L1 items stay a strict subset of the L0 stream) --------
	FRandomStream SubRng((int32)(HashCellSeed(CX, CY, 0x9E37u) & 0x7fffffffu));
	// ── MakeSubset：用本格独立 RNG 按 Weight 加权无放回抽 K 个定义，作为本格各类型的候选子集（L0/L1 共用同一子集，保证嵌套）──
	auto MakeSubset = [this, &SubRng](const TArray<int32>& Src, TArray<int32>& Dst, int32 K)
	{
		TArray<int32> Pool = Src;
		Dst.Reset();
		for (int32 N = 0; N < K && Pool.Num() > 0; ++N)
		{
			float S = 0.f;
			for (const int32 Id : Pool) S += Defs[Id].D->Weight;
			float R = SubRng.FRand() * S;
			int32 Pick = Pool.Num() - 1;
			for (int32 I = 0; I < Pool.Num(); ++I)
			{
				R -= Defs[Pool[I]].D->Weight;
				if (R <= 0.f) { Pick = I; break; }
			}
			Dst.Add(Pool[Pick]);
			Pool.RemoveAtSwap(Pick);
		}
	};
	TArray<int32> SelGrass, SelPlant, SelClut, SelRock, SelBould, SelTree;
	if (bNear)
	{
		// ── 近层子集：草 2、植物 2、杂物 3、小石 2、巨石/大石 1（远层：植物 2、小石 2、大石 2、树 2）──
		MakeSubset(IdsGrass, SelGrass, 2);
		MakeSubset(IdsPlant, SelPlant, 2);
		MakeSubset(IdsClut, SelClut, 3);
		MakeSubset(IdsRockSmall, SelRock, 2);
		MakeSubset(IdsRockAll, SelBould, 1);
	}
	else
	{
		MakeSubset(IdsPlant, SelPlant, 2);
		MakeSubset(IdsRockSmall, SelRock, 2);
		MakeSubset(IdsRockAll, SelBould, 2);
		MakeSubset(IdsTree, SelTree, 2);
	}

	// =================================================================================================
	// P91 绿洲水池（近层 + 远层共用）：在树丛洼地站点按同一确定性算法建池。
	//   旧版只在远层建池，玩家接近后该格切换为近层 → 池被卸载消失；现在两层都用相同种子求同一站点，
	//   L1→L0 追加遍（bAppend）不重复建池；近层虽不种棕榈，但池面保持存在。
	//   Grove.Rng 保存已消费完“站点 + 池色”随机数后的流状态，远层接续它种树，随机序列与旧版一致。
	// =================================================================================================
	struct FGroveSite
	{
		bool bHas = false;
		float PX = 0.f, PY = 0.f, PF = 0.f, R = 0.f;
		int32 Num = 0;
		bool bPond = false;
		float PondR = 0.f, PondZ = 0.f;
		FRandomStream Rng;
	};
	FGroveSite Grove;
	{
		int32 BestI = -1;
		float BestScore = -1.f;
		for (int32 J = 0; J < PG.N; ++J)
		{
			for (int32 I = 0; I < PG.N; ++I)
			{
				const int32 Idx = J * PG.N + I;
				if (PG.D[Idx] < 420.f) continue;
				if (PG.Salt[Idx] > 0.05f) continue;
				const float NX = X0 + I * PG.Step, NY = Y0 + J * PG.Step;
				const float Vd = ValleyDepthCm(NX, NY);
				if (Vd < 75.f) continue;
				const float Score = PG.D[Idx] + Vd * 0.5f;
				if (Score > BestScore) { BestScore = Score; BestI = Idx; }
			}
		}
		if (BestI >= 0)
		{
			FRandomStream GR((int32)(HashCellSeed(CX, CY, 0x77A1u) & 0x7fffffffu));
			const int32 GI = BestI % PG.N, GJ = BestI / PG.N;
			Grove.PX = X0 + GI * PG.Step + GR.FRandRange(-PG.Step * 0.4f, PG.Step * 0.4f);
			Grove.PY = Y0 + GJ * PG.Step + GR.FRandRange(-PG.Step * 0.4f, PG.Step * 0.4f);
			Grove.PF = FMath::Clamp((PG.D[BestI] - 420.f) / 420.f, 0.f, 1.f);
			Grove.Num = GR.RandRange(2, 3) + (GR.FRand() < Grove.PF ? 1 : 0);
			Grove.R = GR.FRandRange(900.f, 1900.f);
			Grove.bHas = true;
			// P98d：沙漠绿洲池塘改为「高度场预刻蚀闭合洼地 + 真实水位线岸线裁边」——
			//   高度场加载时（FuelTypesInternal.h SinaiCarvePondsInto）已在 2 个绿洲格中心刻出碗形洼地，
			//   池心/最大池宽/水位直接取自站点；岸线 64 方位射线求首次越水位半径并环向平滑，彻底杜绝水面与地面交错。
			// P92：池岸几何是地形纯函数——近层也要算出 Grove.bPond / PondR / PondZ（湿生植物带与枯根带依赖它），
			//   只有「建水面网格/登记 OasisPonds」仍限定在非追加且 Map 有效时执行一次（L1→L0 bAppend 不重复建）。
			const int32 ModX3 = ((CX % 3) + 3) % 3, ModY3 = ((CY % 3) + 3) % 3;
			const bool bOasisCell = bNear && (ModX3 == 2 && ModY3 == 1);
			const FSinaiPondSite* PondSite = bOasisCell ? FindSinaiPondSiteForCell(CX, CY) : nullptr;
			const float RimR = PondSite ? PondSite->R : 0.f;
			float Zc = SinaiH(Grove.PX, Grove.PY);
			float BankAvg = 0.f, BankMin = 0.f, WZ = 0.f;
			float TestR = 0.f;
			bool bPondOk = false;
			if (PondSite)
			{
				Grove.PX = PondSite->X; Grove.PY = PondSite->Y;
				Zc = SinaiH(PondSite->X, PondSite->Y);
				WZ = PondSite->WaterZ;
				BankAvg = WZ; BankMin = WZ;
				TestR = PondSite->WaterR;
				bPondOk = (TestR > 250.f && Zc < 4000.f);
			}
			if (bPondOk) { Grove.bPond = true; Grove.PondR = TestR; Grove.PondZ = WZ; }
			if (bPondOk && !bAppend && Map)
			{
				// P91：低洼树丛绿洲水池——以树丛中心为圆心、GroveR×0.62 为半径，水位取“中心地形+55cm”与“池岸 8 点均值−8cm”的较小值；
				//    只在真实凹陷（池岸比中心高 ≥16cm）时生成，水面用 M_OasisWater（Single Layer Water）+ 径向顶点色 A=depth(0 岸..1 心) 做岸边白沫。
				UProceduralMeshComponent* Pond = NewObject<UProceduralMeshComponent>(Map);
				{
					Pond->bUseAsyncCooking = false;
					Pond->SetMobility(EComponentMobility::Movable);
					Pond->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Pond->SetCastShadow(false);
					TArray<FVector> PV; TArray<int32> PT; TArray<FVector> PN; TArray<FVector2D> PUV; TArray<FLinearColor> PC; TArray<FProcMeshTangent> PTan;
					const int32 PondRings = 7, PondSegs = 64;
					// P98e：水面为半径 TestR（解析水线）的圆盘，内部 6 环到 0.995R 平铺 WZ；最外圈扩到 1.06R 并下沉 25cm 埋入解析岸坡，可见水线即加密地形（2.44m）与水平面的交线。
					TArray<float> ShoreR; ShoreR.Init(TestR, PondSegs);
					PV.Add(FVector(0.f, 0.f, 0.f)); PN.Add(FVector::UpVector); PUV.Add(FVector2D(0.5f, 0.5f));
					PC.Add(FLinearColor(1.f, 1.f, 1.f, 1.f)); PTan.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));
					for (int32 R = 1; R <= PondRings; ++R)
					{
										const bool bOuter = (R == PondRings);
							const float RF = bOuter ? 1.06f : (0.995f * (float)R / (float)(PondRings - 1));
							const float Depth = bOuter ? 0.f : FMath::Clamp(1.f - RF, 0.f, 1.f);
							const float EdgeZ = bOuter ? -8.f : 0.f;
										for (int32 S = 0; S < PondSegs; ++S)
										{
															const float Ang = (float)S * (6.2831853f / (float)PondSegs);
															const float Rad = ShoreR[S] * RF;
															PV.Add(FVector(FMath::Cos(Ang) * Rad, FMath::Sin(Ang) * Rad, EdgeZ));
															PN.Add(FVector::UpVector);
															PUV.Add(FVector2D(0.5f + 0.5f * RF * FMath::Cos(Ang), 0.5f + 0.5f * RF * FMath::Sin(Ang)));
															PC.Add(FLinearColor(1.f, 1.f, 1.f, Depth));
															PTan.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));
										}
					}
					auto RingIdx = [PondSegs](int32 R, int32 S) { return 1 + (R - 1) * PondSegs + (S % PondSegs); };
					for (int32 S = 0; S < PondSegs; ++S)
					{
						PT.Add(0); PT.Add(RingIdx(1, S + 1)); PT.Add(RingIdx(1, S));
					}
					for (int32 R = 1; R < PondRings; ++R)
					{
						for (int32 S = 0; S < PondSegs; ++S)
						{
							const int32 A0 = RingIdx(R, S), A1 = RingIdx(R, S + 1);
							const int32 B0 = RingIdx(R + 1, S), B1 = RingIdx(R + 1, S + 1);
							PT.Add(A0); PT.Add(A1); PT.Add(B0);
							PT.Add(A1); PT.Add(B1); PT.Add(B0);
						}
					}
					Pond->CreateMeshSection_LinearColor(0, PV, PT, PN, PUV, PC, PTan, false, false);
					if (UMaterialInterface* WM = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_OasisWater.M_OasisWater")))
					{
						UMaterialInstanceDynamic* WMID = UMaterialInstanceDynamic::Create(WM, Pond);
						const float Hue = GR.FRandRange(0.9f, 1.12f);
						// P98：沙漠池塘水体改为浑浊绿褐色，不再使用清澈青绿
						WMID->SetVectorParameterValue(TEXT("ShallowColor"), FLinearColor(0.042f * Hue, 0.048f * Hue, 0.020f * Hue, 1.f));
						WMID->SetVectorParameterValue(TEXT("DeepColor"), FLinearColor(0.009f * Hue, 0.014f * Hue, 0.006f * Hue, 1.f));
						WMID->SetVectorParameterValue(TEXT("FoamColor"), FLinearColor(0.16f, 0.15f, 0.075f, 1.f));
						Pond->SetMaterial(0, WMID);
					}
					Map->AddInstanceComponent(Pond);
					Pond->RegisterComponent();
					if (USceneComponent* Root = Map->GetRootComponent()) Pond->AttachToComponent(Root, FAttachmentTransformRules::KeepWorldTransform);
					Pond->SetWorldLocation(FVector(Grove.PX, Grove.PY, WZ));
					Cell.WaterComps.Add(Pond);
					bool bKnown = false;
					for (const FVector& OP : Map->OasisPonds)
					{
						if (FMath::Abs(OP.X - Grove.PX) < 50.f && FMath::Abs(OP.Y - Grove.PY) < 50.f) { bKnown = true; break; }
					}
					if (!bKnown) Map->OasisPonds.Add(FVector(Grove.PX, Grove.PY, WZ));

					// ── P98 沙漠池塘水生植被/藻类覆盖：独立 RNG，不扰动既有树丛随机序列 ──
					FRandomStream PVR((int32)(HashCellSeed(CX, CY, 0x98B3u) & 0x7fffffffu));
					TArray<FTransform> AlgaeXf, LilyXf, ReedXf;
					// 藻类/浮萍垫：平铺水面（优先近岸浅水），形成 30~50% 覆盖率
					const int32 AlgaeTarget = 18 + PVR.RandRange(0, 8);
					for (int32 C = 0; C < 110 && AlgaeXf.Num() < AlgaeTarget; ++C)
					{
						const float Ang = PVR.FRand() * 6.2831853f;
						const float Rad = TestR * (0.06f + 0.86f * FMath::Sqrt(PVR.FRand()));
						const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
						if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
						if (WZ - SinaiH(X, Y) < 5.f) continue;
						const float Sc = PVR.FRandRange(1.05f, 2.75f);
						AlgaeXf.Add(FTransform(FRotator(0.f, PVR.FRand() * 360.f, 0.f), FVector(X, Y, WZ + 0.9f), FVector(Sc, Sc, 1.f)));
					}
					// 睡莲浮叶：浅水到池心
					const int32 LilyTarget = 10 + PVR.RandRange(0, 6);
					for (int32 C = 0; C < 90 && LilyXf.Num() < LilyTarget; ++C)
					{
						const float Ang = PVR.FRand() * 6.2831853f;
						const float Rad = TestR * (0.12f + 0.72f * FMath::Sqrt(PVR.FRand()));
						const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
						if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
						const float Depth = WZ - SinaiH(X, Y);
						if (Depth < 8.f || Depth > 110.f) continue;
						const float Sc = PVR.FRandRange(0.78f, 1.38f);
						LilyXf.Add(FTransform(FRotator(0.f, PVR.FRand() * 360.f, 0.f), FVector(X, Y, WZ + 0.55f), FVector(Sc, Sc, Sc)));
					}
					// 香蒲/芦苇丛：沿湿泥岸线 0.76~1.08R 拒绝采样，扎根在湿泥（水位上 18cm 内）或 0~42cm 浅水
					const int32 ReedTarget = 22 + PVR.RandRange(0, 8);
					for (int32 C = 0; C < 200 && ReedXf.Num() < ReedTarget; ++C)
					{
						const float Ang = PVR.FRand() * 6.2831853f;
						const float Rad = TestR * PVR.FRandRange(0.72f, 1.08f);
						const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
						if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
						if (ClearanceM(X, Y) < 4.f) continue;
						const float Zg = SinaiH(X, Y);
						const float Depth = WZ - Zg;
						if (Depth < -24.f || Depth > 42.f) continue;
						const float Sc = PVR.FRandRange(0.88f, 1.45f);
						ReedXf.Add(FTransform(FRotator(PVR.FRandRange(-3.f, 3.f), PVR.FRand() * 360.f, PVR.FRandRange(-4.f, 4.f)),
							FVector(X, Y, Zg - 4.f), FVector(Sc, Sc, Sc)));
					}
					auto SpawnPondISM = [&](const TCHAR* MeshName, const TArray<FTransform>& Xfs, bool bCastShadow) -> int32
					{
						if (Xfs.Num() == 0) return 0;
						UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Scatter/%s.%s"), MeshName, MeshName));
						if (!SM) return 0;
						UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Map);
						ISM->SetMobility(EComponentMobility::Movable);
						ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
						ISM->SetCastShadow(bCastShadow);
						ISM->bAffectDistanceFieldLighting = false;
						ISM->bAffectDynamicIndirectLighting = false;
						ISM->bReceivesDecals = false;
						ISM->bVisibleInReflectionCaptures = false;
						ISM->SetCanEverAffectNavigation(false);
						ISM->SetStaticMesh(SM);
						Map->AddInstanceComponent(ISM);
						ISM->RegisterComponent();
						if (USceneComponent* Root = Map->GetRootComponent()) ISM->AttachToComponent(Root, FAttachmentTransformRules::KeepWorldTransform);
						ISM->AddInstances(Xfs, false, true, false);
						Cell.WaterComps.Add(ISM);
						return Xfs.Num();
					};
					const int32 NAlgae = SpawnPondISM(TEXT("SM_FH_DuckweedMat01"), AlgaeXf, false);
					const int32 NLily = SpawnPondISM(TEXT("SM_FH_LilyPad01"), LilyXf, false);
					const int32 NReed = SpawnPondISM(TEXT("SM_FH_Reed01"), ReedXf, true);
					UE_LOG(LogTemp, Display, TEXT("[FR-OASIS] cell=(%d,%d) layer=%s center=(%.0f,%.0f) R=%.0f Zc=%.0f bankAvg=%.0f bankMin=%.0f WZ=%.0f verts=%d algae=%d lily=%d reeds=%d"),
						CX, CY, bNear ? TEXT("near") : TEXT("far"), Grove.PX, Grove.PY, TestR, Zc, BankAvg, BankMin, WZ, PV.Num(), NAlgae, NLily, NReed);
				}
			}
			Grove.Rng = GR;
		}
	}

	// =================================================================================================
	// NEAR layer: dense scenery around the camera ("L0" full density, "L1" = 27 % subset of the same stream)
	// =================================================================================================
	if (bNear)
	{
		const int32 NCand = GNearCandidates;
		// P60: 本格各候选池（Sel* 子集）的加权平均密度 Σ(w·d)/Σw —— 乘进类型权重后，单个 FBX 的期望数量 = 基线 × Density
		const float DGrass = PoolDensity(SelGrass), DPlant = PoolDensity(SelPlant), DRock = PoolDensity(SelRock), DClut = PoolDensity(SelClut), DBould = PoolDensity(SelBould);
		// P28/P55 append mode (L1 -> L0 upgrade in place): only the thinned SMALL kinds (grass, clutter) are accepted in
		// L1 with R1 < PBase * GTierScaleL1, so the append pass generates the complement band [PBase * GTierScaleL1, PBase)
		// for them; the prominent kinds (plants, rock pools, boulders) were already emitted at 100 % in L1 -> nothing to add.
		// ── P28/P55 追加模式（L1→L0 就地升级）：只有被抽稀的小件（草、杂物）在 L1 按 R1 < PBase×0.27 接受，
		//    所以追加遍只对它们生成补集带 [PBase×0.27, PBase)；显眼物件（植物 / 岩石池 / 巨石）在 L1 已 100% 发出，不再追加 ──
		for (int32 C = 0; C < NCand; ++C)
		{
			// ── 近层逐候选独立 RNG（盐 0x1000+C）：位置 Xw/Yw、接受抽样 R1、类型抽样 R2 与后续放置抽样都在同一序列中，保证 L0 与 L1 对同一候选得到相同结果（嵌套子集）──
			FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x1000u + (uint32)C) & 0x7fffffffu));
			const float Xw = X0 + CR.FRand() * CellCm, Yw = Y0 + CR.FRand() * CellCm;
			const float R1 = CR.FRand(); // acceptance draw (identical for L0 / L1 -> nested sets)
			const float R2 = CR.FRand(); // kind draw
			if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
			const float Clr = ClearanceM(Xw, Yw);
			// ── 路带旁 2.8m 缓冲带保持干净 ──
			if (Clr < 2.8f) continue; // run-off strip beside the ribbon stays clear
			float D, S;
			PG.Sample((Xw - X0) / CellCm, (Yw - Y0) / CellCm, D, S);
			// ── P28：双线性采样本点盐碱权重（0..1）──
			const float SaltW = PG.SampleSalt((Xw - X0) / CellCm, (Yw - Y0) / CellCm); // P28: sabkha weight 0..1
			// P86：山坡 / 山体权重 HillK（0..1）——坡度 0.07→0.20 渐入、0.65→0.82 渐出（极陡崖壁不放）；
			// 山坡/山体附近的植物（及碎石）相对平原显著增多，平缓沙丘（<0.07）保持原有稀疏沙坡逻辑。
			const float HillK = SS(0.07f, 0.20f, S) * (1.f - SS(0.65f, 0.82f, S));

			// P55 perf: the ValueNoise clump terms are evaluated lazily per biome (was 4 noise calls for every one of the
			// 8000 candidates: the open plain needs none, shoulder / hollow only Gate, the dune only PatchS).  Same values,
			// same placement stream as before — just ~2x cheaper candidate rejection.
			// ── P55 提速：成簇噪声按地形分支懒计算（平原 0 次、路肩/洼地只算 Gate 2 次、沙坡只算 PatchS 2 次），数值与逐候选全算完全一致 ──
			auto GetGate = [&Xw, &Yw]() -> float
			{
				// natural clumping: 220 m patches + 55 m detail (same seeds as the P22 shoulder dressing)
				const float Patch = ValueNoise(Xw / 22000.f, Yw / 22000.f, 7101) * 0.65f + ValueNoise(Xw / 5500.f, Yw / 5500.f, 7102) * 0.35f;
				return FMath::Clamp((Patch - 0.30f) / 0.70f, 0.f, 1.f);
			};
			auto GetPatchS = [&Xw, &Yw]() -> float
			{
				// another noise pair (150 m / 40 m) for the sparse dune-slope grass
				return ValueNoise(Xw / 15000.f, Yw / 15000.f, 7201) * 0.6f + ValueNoise(Xw / 4000.f, Yw / 4000.f, 7202) * 0.4f;
			};

			// hollow intensity 0..1.15 (P22 hollow depth; the carved road corridor itself also reads as a shallow swale)
			// ── 洼地强度 0..1.15：洼地深度 200cm 起算、到 580cm 达到 1.0（刻蚀的道路走廊本身也表现为浅洼地）──
			const float Hf = FMath::Clamp((D - 200.f) / 380.f, 0.f, 1.15f);

			// biome weights per candidate: Grass, Plant, Rock, Clutter, Boulder (+ density modifier)
			// P24 density push ("密集一些"): the streamed cells now carry ~2x the P23 instance budget per corridor cell
			// and ~4x on the open plain / slope grass, while the deep-hollow biome keeps its full concavity gain.
			float Wg = 0.f, Wp = 0.f, Wr = 0.f, Wc = 0.f, Wb = 0.f, Mod = 0.f, KindScale = 1.f;
			// ── 路肩带（距路缘 <45m）：草簇 + 碎石 + 低矮覆盖，随洼地强度向“洼地底混合（植物+碎石）”过渡；密度修正 = (1−0.55×平滑(5..45m)) × 成簇门控 × (1+1.10×Hf) ──
			if (Clr < 45.f)
			{
				// road shoulder band: grass tufts + pebbles + low cover, shifting towards the hollow-floor mix
				// (plants + gravel) wherever the ground dips into a swale / wadi
				const float Blend = FMath::Clamp(Hf, 0.f, 1.f);
				Wg = FMath::Lerp(0.42f, 0.26f, Blend); Wp = FMath::Lerp(0.045f, 0.17f, Blend); Wr = FMath::Lerp(0.065f, 0.100f, Blend);
				Wc = FMath::Lerp(0.29f, 0.12f, Blend); Wb = FMath::Lerp(0.0020f, 0.0030f, Blend);
				Mod = (1.f - 0.55f * SS(5.f, 45.f, Clr)) * (0.48f + 0.92f * GetGate()) * (1.f + 1.10f * Hf);
				// P86：山坡/山体路肩——植物权重 ×(1+2.4×HillK)、碎石 ×(1+0.5×HillK)，总量适度上调
				if (HillK > 0.f) { Wp *= (1.f + 2.4f * HillK); Wr *= (1.f + 0.5f * HillK); Mod *= (1.f + 0.35f * HillK); }
			}
			// ── 洼地底生物群（远离路带，D≥200cm）：密集植物 + 碎石沿凹陷地形形状分布，Mod = Hf × (0.45+0.80×Gate) ──
			else if (D >= 200.f)
			{
				// hollow-floor biome away from the ribbon: dense plants + gravel following the concave ground shape
				Wg = 0.30f; Wp = 0.20f; Wr = 0.115f; Wc = 0.14f; Wb = 0.0035f;
				Mod = Hf * (0.45f + 0.80f * GetGate());
				// P86：洼地 + 山坡叠加区域植物同样加权
				if (HillK > 0.f) { Wp *= (1.f + 1.5f * HillK); Wr *= (1.f + 0.4f * HillK); }
			}
			else
			{
				// P26 sand slope (needs PatchS >= 0.42) vs open desert plain (no clump noise at all)
				// ── P26 沙坡（需 PatchS≥0.42）与开阔沙漠平原（不需要成簇噪声）──
				const float PatchS = (S >= 0.035f && S < 0.16f) ? GetPatchS() : 0.f;
				if (HillK > 0.05f && S >= 0.07f)
				{
					// P86 山坡 / 山体生物群（非路肩、非深洼地）：植物占比与总量均明显高于平原（植物 0.20/0.58 ≈ 34%），
					// 附带少量碎石与地被；成簇噪声仍用 GetGate，坡上自然成片。
					Wg = 0.16f; Wp = 0.21f; Wr = 0.14f; Wc = 0.07f; Wb = 0.0025f;
					Mod = (0.15f + 0.34f * GetGate()) * (0.40f + 0.60f * HillK);
				}
				else if (PatchS >= 0.42f)
				{
					// P26: sand slopes carry far fewer objects (only sparse grass tufts + a few pebbles; dunes stay open sand)
					KindScale = 1.0f;
					Wg = 0.24f; Wp = 0.012f; Wr = 0.045f;
					Mod = FMath::Clamp((PatchS - 0.42f) / 0.58f, 0.f, 1.f) * 0.085f;
				}
				else
				{
					// open desert plain: scattered small rocks / dry scrub / gravel, still far sparser than the corridor
					// ── 开阔沙漠平原：零散小石 / 干灌木 / 碎石，仍远稀于路廊 ──
					Wg = 0.10f; Wp = 0.035f; Wr = 0.09f; Wc = 0.06f; Wb = 0.002f; Mod = 0.22f;
				}
			}
			// P28 (user: "盐碱地带禁止出现植物，物件稀疏摆放，盐碱地带边缘逐渐过渡"): inside the sabkha crust grass / plants
// / plant clutter are banned (faded out over the first 10-45 % of the salt weight = the 125..195 m edge band of the
// terrain layer) and everything left thins out toward the pan centre while the salt weight ramps up.
			// ── P28 盐碱地：盐壳内禁止草/植物/植物性杂物（在盐度 0.10..0.45 间淡出，对应地形层约 125..195m 边缘带），其余随盐度上升再减量 80% ──
			if (SaltW > 0.f)
			{
				const float VegK = 1.f - SS(0.10f, 0.45f, SaltW);
				Wg *= VegK; Wp *= VegK; Wc *= VegK;
				Mod *= (1.f - 0.80f * SaltW);
			}
			// P60（用户：“让 ScatterPerAsset.ini 的 Density 真正按数量生效”）：逐 FBX Density 现在同时进入各类型的池平均密度 D_k ——
			// 先按 D_k 缩放各类型 biome 权重，再做类型抽取与 PBase 接受判定；配合 PickFrom 的 w×d 抽取，单个物种的期望数量
			// = 基线 × d_i（精确线性、互不挤占）：全池设 0.01 → 该类型数量降到 1%；某一种设 0.5 → 只把该种减半，其余数量不变。
			Wg *= DGrass; Wp *= DPlant; Wr *= DRock; Wc *= DClut; Wb *= DBould;
			const float WSum = Wg + Wp + Wr + Wc + Wb;
			// ── 候选接受概率 PBase = min(0.94, 权重和 × 密度修正 × 类型缩放 × 全局密度倍率) ──
			const float PBase = FMath::Min(0.94f, WSum * Mod * KindScale * DensityMul);
			// P55 (pop-in): decide the KIND before the acceptance gate (draw-free — only compares R2 × WSum against the
			// weights).  L1 keeps 100 % of the individually readable objects (0 grass? no: 1 = plant, 2 = rock pool,
			// 4 = boulders) and thins only the ground-level smalls (0 = grass, 3 = clutter) to 27 %.  An L1 -> L0
			// upgrade therefore appends grass + clutter only: no shrub, rock or boulder ever materialises mid-view at
			// the L0 radius; the append is just extra ground cover 180 m+ ahead.
			// ── P55（pop-in）：先用 R2 判定类型（不消耗随机数，只做比较）再接受判定。L1 对“显眼物件”（1 植物 / 2 岩石池 / 4 巨石）
			//    保留 100%，只对小件（0 草 / 3 杂物）抽稀到 27%；于是 L1→L0 升级只追加贴地小草与杂物，灌木/岩石/巨石不会在
			//    L0 半径（视野中段）突然冒出来 ──
			const float K = R2 * WSum;
			const int32 KindSel = (K < Wg) ? 0 : (K < Wg + Wp) ? 1 : (K < Wg + Wp + Wr) ? 2 : (K < Wg + Wp + Wr + Wc) ? 3 : 4;
			const bool bProminent = (KindSel == 1 || KindSel == 2 || KindSel == 4);
			const float Thr = (Tier == TierNearL0 && !bAppend) ? 1.f : (bProminent ? 1.f : GTierScaleL1);
			// ── 接受判定：追加模式只收小件的补集带 [PBase×0.27, PBase)；L1 收 R1 < PBase×Thr（显眼物件 1.0、小件 0.27）；L0 收 R1 < PBase ──
			if (bAppend) { if (R1 < PBase * Thr || R1 >= PBase) continue; }
			else if (R1 >= PBase * Thr) continue;

			int32 DefId = -1;
			float MinClr = 3.0f, ExtraSlope = 0.f, SlopeCap = 0.66f;
			if (KindSel == 0)
			{
				if (SelGrass.Num() == 0) continue;
				// ── 类型判定（同上，按预判的 KindSel 分支）：草再 50% 概率丢弃=密度减半（L0/L1 流一致仍保持嵌套）；各类型给最小净空 MinClr、额外坡容差 ExtraSlope、坡度上限 SlopeCap ──
				if (CR.FRand() >= 0.5f) continue; // P26: grass density halved (identical stream for L0 / L1 -> still nested)
				DefId = PickFrom(SelGrass, CR); MinClr = 3.0f; ExtraSlope = 46.f; SlopeCap = HillK > 0.25f ? 0.72f : 0.62f;
			}
			else if (KindSel == 1)
			{
				if (SelPlant.Num() == 0) continue;
				// ── 植物：净空 3.6m、坡度上限 0.55（P86：山坡/山体放宽到 0.68，让坡面长得出植物）；岩石 3.0m/0.66；杂物 2.8m/0.70；巨石 3.8m/0.50 ──
				DefId = PickFrom(SelPlant, CR); MinClr = 3.6f; ExtraSlope = 0.f; SlopeCap = HillK > 0.25f ? 0.68f : 0.55f;
			}
			else if (KindSel == 2)
			{
				if (SelRock.Num() == 0) continue;
				DefId = PickFrom(SelRock, CR); MinClr = 3.0f; ExtraSlope = 0.f; SlopeCap = HillK > 0.25f ? 0.72f : 0.66f;
			}
			else if (KindSel == 3)
			{
				if (SelClut.Num() == 0) continue;
				DefId = PickFrom(SelClut, CR); MinClr = 2.8f; ExtraSlope = 0.f; SlopeCap = 0.70f;
			}
			else
			{
				if (SelBould.Num() == 0) continue;
				DefId = PickFrom(SelBould, CR); MinClr = 3.8f; ExtraSlope = 0.f; SlopeCap = 0.50f;
			}
			if (DefId < 0) continue; // P31: every FBX of this kind has Density = 0 in ScatterPerAsset.ini
			Place(Defs[DefId], DefId, Xw, Yw, Clr, MinClr, ExtraSlope, SlopeCap, PG, X0, Y0, CellCm, Out, CR);
		}

		// ---- P98：近层山体崖壁 / 岩层露头（此前崖壁只在 300m 远格放置，<300m 山体保持光滑 DEM 圆锥）----
		// 仅首遍（非追加）放置：从 5x5 探测网格挑最陡节点（坡度≥0.24、非盐斑、Z>2.5m），每格最多 1 块，
		// 用同一 PlaceCliff 保证岩面朝下坡、底部按坡面最低点深埋，受 Density 门控并满足公路净空。
		if (!bAppend && (IdCliffMountain >= 0 || IdCliffCoast >= 0))
		{
			FRandomStream KR((int32)(HashCellSeed(CX, CY, 0xC12Au) & 0x7fffffffu));
			struct FNearCliffNode { float X, Y, Z, Sp; };
			TArray<FNearCliffNode> CliffNodes;
			for (int32 J = 1; J < PG.N - 1; ++J)
			for (int32 I = 1; I < PG.N - 1; ++I)
			{
				const int32 K = J * PG.N + I;
				if (PG.Slope[K] < 0.24f || PG.Salt[K] > 0.22f) continue;
				const float Xw = X0 + I * PG.Step, Yw = Y0 + J * PG.Step;
				if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
				const float Zc = SinaiH(Xw, Yw);
				if (Zc < 250.f) continue;
				CliffNodes.Add({ Xw, Yw, Zc, PG.Slope[K] });
			}
			CliffNodes.Sort([](const FNearCliffNode& A, const FNearCliffNode& B) { return A.Sp > B.Sp; });
			for (int32 NI = 0, Placed = 0; NI < CliffNodes.Num() && Placed < 1; ++NI)
			{
				const FNearCliffNode& Nd = CliffNodes[NI];
				const bool bPickCoastal = IdCliffCoast >= 0 && (IdCliffMountain < 0 || (Nd.Z < 9000.f && KR.FRand() < 0.40f));
				const int32 DefId = bPickCoastal ? IdCliffCoast : IdCliffMountain;
				if (DefId < 0) continue;
				const float Dens = FMath::Clamp(Defs[DefId].Density, 0.f, 2.f);
				if (Dens <= 0.f || KR.FRand() >= FMath::Min(1.f, 0.72f * Dens)) continue;
				for (int32 K = 0; K < 4 && Placed < 1; ++K)
				{
					const float Xw = Nd.X + KR.FRandRange(-0.26f, 0.26f) * PG.Step;
					const float Yw = Nd.Y + KR.FRandRange(-0.26f, 0.26f) * PG.Step;
					if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
					if (PlaceCliff(Defs[DefId], DefId, Xw, Yw, ClearanceM(Xw, Yw), bPickCoastal, PG, X0, Y0, CellCm, Out, KR))
					{
						++Placed;
						++CliffTries;
						++CliffPlaced;
						break;
					}
				}
			}
		}

		// ── P47：零星动物遗骸/白骨独立稀疏通道（用户：“零星加一些动物的尸骸白骨进游戏中，不要加太多”）──
		// 与主候选流完全独立：每格 6 个候选、仅落在路肩可见带 5..55m 的平坦沙地（坡度<0.28、盐碱<0.35），
		// 原始接受率 0.09 → 平均每 ~7 个 100m 格才出现 1 具，沿赛道偶尔掠过路旁可见；接受点先放主件
		// （头骨/肋骨架/骨堆），55% 概率在 0.35..1.15m 外再散 1 件散件形成“残骸群”。
		// 仅在非追加遍（!bAppend）生成：L1 首遍就写出全部骸骨，L1→L0 就地升级时不重复追加。
		if (!bAppend && IdsBone.Num() > 0)
		{
			// 调试/实拍开关：环境变量 FR_BONE_MUL=N 放大骸骨出现率；FR_BONE_QA=1 用密集路肩带做近景实拍验证（正常游戏均不设置）
			static float GBoneMul = -1.f;
			static bool GBoneQa = false;
			if (GBoneMul < 0.f)
			{
				GBoneMul = 1.f;
				const FString EnvMul = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_BONE_MUL"));
				if (!EnvMul.IsEmpty()) GBoneMul = FMath::Clamp(FCString::Atof(*EnvMul), 0.f, 100.f);
				GBoneQa = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_BONE_QA")).IsEmpty();
			}
			const int32 BoneCands = GBoneQa ? 40 : 6;
			// P60: 骸骨池的平均密度同样乘进接受率（PickFrom 的 w×d 归一化会抵消 Density，乘在这里才是真正的数量倍率）
			const float BoneAccept = GBoneQa ? 0.97f : FMath::Clamp(0.14f * GBoneMul * PoolDensity(IdsBone), 0.f, 0.98f);
			const float BoneClrMax = GBoneQa ? 18.f : 55.f;
			int32 BonePlaced = 0;
			float FirstBoneX = 0.f, FirstBoneY = 0.f;
			for (int32 C = 0; C < BoneCands; ++C)
			{
				FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x3000u + (uint32)C) & 0x7fffffffu));
				const float Xw = X0 + CR.FRand() * CellCm, Yw = Y0 + CR.FRand() * CellCm;
				const float RAcc = CR.FRand();
				if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
				const float Clr = ClearanceM(Xw, Yw);
				if (Clr < 5.f || Clr > BoneClrMax) continue; // 只在路肩带内零星出现
				float Dp, Sp;
				PG.Sample((Xw - X0) / CellCm, (Yw - Y0) / CellCm, Dp, Sp);
				if (Sp > 0.28f) continue; // 坡上不放，避免半埋/悬空
				const float SaltW = PG.SampleSalt((Xw - X0) / CellCm, (Yw - Y0) / CellCm);
				if (SaltW > 0.35f) continue; // 盐壳中心几乎不留遗骸
				if (RAcc >= BoneAccept) continue;
				const int32 MainId = PickFrom(IdsBone, CR);
				if (MainId < 0) continue;
				if (Place(Defs[MainId], MainId, Xw, Yw, Clr, 4.5f, 0.f, 0.30f, PG, X0, Y0, CellCm, Out, CR))
				{
					if (BonePlaced == 0) { FirstBoneX = Xw; FirstBoneY = Yw; }
					++BonePlaced;
					if (CR.FRand() < 0.55f)
					{
						const int32 SecId = PickFrom(IdsBone, CR);
						if (SecId >= 0)
						{
							const float Ang = CR.FRandRange(0.f, 6.2831853f);
							const float Rad = CR.FRandRange(35.f, 115.f);
							const float X2 = Xw + FMath::Cos(Ang) * Rad, Y2 = Yw + FMath::Sin(Ang) * Rad;
							const float Clr2 = ClearanceM(X2, Y2);
							if (Place(Defs[SecId], SecId, X2, Y2, Clr2, 4.2f, 0.f, 0.34f, PG, X0, Y0, CellCm, Out, CR)) ++BonePlaced;
						}
					}
				}
			}
			// QA 环：FR_BONE_QA=1 时在相机焦点所在格的焦点周围 14m 放一圈 12 件骸骨，验证网格/贴图/材质渲染
			if (GBoneQa && IdsBone.Num() > 0 && LastFocus.X >= X0 && LastFocus.X < X0 + CellCm && LastFocus.Y >= Y0 && LastFocus.Y < Y0 + CellCm)
			{
				FRandomStream RR(0x47B0);
				for (int32 K = 0; K < 12; ++K)
				{
					const float A = (float)K * (2.f * 3.14159265f / 12.f);
					const float Xw = LastFocus.X + FMath::Cos(A) * 1400.f, Yw = LastFocus.Y + FMath::Sin(A) * 1400.f;
					const int32 Did = IdsBone[K % IdsBone.Num()];
					const float ClrR = ClearanceM(Xw, Yw);
					if (Place(Defs[Did], Did, Xw, Yw, ClrR, 0.f, 0.f, 0.9f, PG, X0, Y0, CellCm, Out, RR)) ++BonePlaced;
				}
				UE_LOG(LogTemp, Display, TEXT("[FR-BONE] QA ring around focus (%.1f,%.1f)m in cell(%d,%d)"), LastFocus.X * 0.01f, LastFocus.Y * 0.01f, CX, CY);
			}
			// 仅在真的放下骸骨时打印（正常密度约每 7~8 格一条），便于 QA 统计稀疏度
			if (BonePlaced > 0 && FuelBoneVerboseLog())
			{
				UE_LOG(LogTemp, Display, TEXT("[FR-BONE] cell(%d,%d) tier=%d placed=%d first=(%.1f,%.1f)m focus=(%.1f,%.1f)m mul=%.1f qa=%d"), CX, CY, (int32)Tier, BonePlaced, FirstBoneX * 0.01f, FirstBoneY * 0.01f, LastFocus.X * 0.01f, LastFocus.Y * 0.01f, GBoneMul, GBoneQa ? 1 : 0);
			}
		}

		// =================================================================================================
		// P92 沙漠生态专带（近层）：只在非追加遍（!bAppend）生成，L1 首遍即写全，L1→L0 升级不重复不突现。
		//   a) 绿洲水岸湿生植物带：蕨/白屈菜/长春花/酢浆草种在池岸 1.12~1.62×PondR 环带（高于水位 3cm），另加一圈
		//      现有草种做芦苇/湿草带 —— 让 P91 的绿洲水池从“一潭水”变成完整的水岸生态。
		//   b) 枯根倒木：每个树丛外圈 1~3 件（池岸 1.14~2.0×PondR、旱地树丛 0.22~0.95×GroveR）+ 干河床/深洼地
		//      （D≥200cm、坡度≤0.32、非盐碱）零星枯根，形成“活树—落叶—枯根—沙尘堆积”的生态闭环。
		//   c) 红海海岸礁石：低海拔格先过探测网格门槛，候选点高程 8~320cm 且 FuelCoastProbe 同时在 180/420m 环内
		//      见海见陆；离路 ≥8m+实心岩 10.5m 出弯缓冲，bShore=true 允许滩涂/潮间带 ZLo≥2cm 落地。
		// =================================================================================================
		if (!bAppend)
		{
			const bool bEcoLog = FuelEcoVerboseLog();
			int32 EcoRipPlaced = 0, EcoGrassPlaced = 0, EcoDeadPlaced = 0, EcoCoastPlaced = 0;

			// a) 绿洲水岸湿生植物带 + 湿草带
			if (Grove.bHas && Grove.bPond && IdsEcoRiparian.Num() > 0)
			{
				const float R0 = Grove.PondR * 1.08f, R1 = Grove.PondR * 1.72f;
				FRandomStream PR((int32)(HashCellSeed(CX, CY, 0x92A2u) & 0x7fffffffu));
				const float RipDens = FMath::Clamp(PoolDensity(IdsEcoRiparian), 0.f, 1.5f);
				// P92-3：拆成单株变体后每株才是真实尺寸（蕨 1~2.4m、白屈菜/长春花 0.5~1.4m），水岸带加厚到 130 株/绿洲格
				const int32 Target = FMath::RoundToInt(130.f * RipDens);
				int32 RejZ = 0, RejSp = 0, RejSalt = 0, RejClr = 0, RejPlace = 0, HalfN = 0, HalfS = 0;
				for (int32 C = 0; C < 560 && EcoRipPlaced < Target; ++C)
				{
					const float Ang = PR.FRand() * 6.2831853f;
					const float Rad = FMath::Lerp(R0, R1, FMath::Pow(PR.FRand(), 1.30f)); // bias towards the waterline
					const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
					// P92-2：水池中心常落在格线附近（探针格点可越界 ≤10m），水岸环带允许越出本格 2~20m —— 实例随本格水池一起提交与卸载，
					//   否则池子东/北半边整圈岸线会被格边界裁掉，只剩半圈湿生植物
					if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
					const float Zg = SinaiH(X, Y);
					if (Zg < 26.f || Zg < Grove.PondZ + 1.f) { ++RejZ; continue; } // 不进水、不落海（岸坡仅高出水位 1cm 即可长湿生植物）
					float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
					if (Sp > 0.80f) { ++RejSp; continue; }
					if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.22f) { ++RejSalt; continue; }
					const float Clr = ClearanceM(X, Y);
					if (Clr < 3.0f) { ++RejClr; continue; }
					const int32 DefId = PickFrom(IdsEcoRiparian, PR);
					if (DefId < 0) continue;
					if (Place(Defs[DefId], DefId, X, Y, Clr, 3.0f, 60.f, 0.80f, PG, X0, Y0, CellCm, Out, PR)) { ++EcoRipPlaced; if (Y < Grove.PY) ++HalfS; else ++HalfN; }
					else ++RejPlace;
				}
				if (bEcoLog)
				{
					FString Probe;
					static const TCHAR* Dn[4] = { TEXT("E"), TEXT("N"), TEXT("W"), TEXT("S") };
					for (int32 K = 0; K < 4; ++K)
					{
						const float A = K * 1.57079633f, RR = Grove.PondR * 1.32f;
						const float QX = Grove.PX + FMath::Cos(A) * RR, QY = Grove.PY + FMath::Sin(A) * RR;
						float QDp, QSp; PG.Sample((QX - X0) / CellCm, (QY - Y0) / CellCm, QDp, QSp);
						Probe += FString::Printf(TEXT(" %s(clr=%.1f z=%.0f sp=%.2f salt=%.2f)"), Dn[K], ClearanceM(QX, QY), SinaiH(QX, QY) - Grove.PondZ, QSp, PG.SampleSalt((QX - X0) / CellCm, (QY - Y0) / CellCm));
					}
					UE_LOG(LogTemp, Display, TEXT("[FR-ECO] bankprobe%s | rej Z=%d Sp=%d Salt=%d Clr=%d Place=%d | placed N=%d S=%d"), *Probe, RejZ, RejSp, RejSalt, RejClr, RejPlace, HalfN, HalfS);
				}
				if (IdsGrass.Num() > 0)
				{
					FRandomStream GR3((int32)(HashCellSeed(CX, CY, 0x92A3u) & 0x7fffffffu));
					const int32 GTarget = FMath::RoundToInt(90.f * FMath::Clamp(PoolDensity(IdsGrass), 0.f, 1.5f));
					for (int32 C = 0; C < 320 && EcoGrassPlaced < GTarget; ++C)
					{
						const float Ang = GR3.FRand() * 6.2831853f;
						const float Rad = Grove.PondR * FMath::Lerp(1.05f, 1.58f, GR3.FRand());
						const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
						if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
						const float Zg = SinaiH(X, Y);
						if (Zg < 26.f || Zg < Grove.PondZ + 1.f) continue;
						float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
						if (Sp > 0.62f) continue;
						const float Clr = ClearanceM(X, Y);
						if (Clr < 3.0f) continue;
						const int32 GrassId = PickFrom(IdsGrass, GR3);
						if (GrassId < 0) continue;
						if (Place(Defs[GrassId], GrassId, X, Y, Clr, 3.0f, 40.f, 0.62f, PG, X0, Y0, CellCm, Out, GR3)) ++EcoGrassPlaced;
					}
				}
				if (FuelEcoVerboseLog() && (CX % 3 + 3) % 3 == 2 && (CY % 3 + 3) % 3 == 1)
				{
					for (const int32 D : IdsEcoRiparian)
					{
						if (Out.IsValidIndex(D))
						{
							for (int32 XI = 0; XI < Out[D].Num(); ++XI)
							{
								const FVector LP = Out[D][XI].GetLocation();
								const float RR = FMath::Sqrt(FMath::Square(LP.X - Grove.PX) + FMath::Square(LP.Y - Grove.PY));
								UE_LOG(LogTemp, Display, TEXT("[FR-ECO] rip def=%d mesh=%s i=%d loc=(%.0f,%.0f,%.0f) r=%.0f dzW=%.0f sc=%.2f pond=(%.0f,%.0f,%.0f) R=%.0f"),
									D, Defs[D].D->Mesh, XI, LP.X, LP.Y, LP.Z, RR, LP.Z - Grove.PondZ, Out[D][XI].GetScale3D().X, Grove.PX, Grove.PY, Grove.PondZ, Grove.PondR);
							}
						}
					}
				}
			}

			// b1) 树丛枯根倒木外圈（池岸棕榈林外圈多放几件，形成“活树—枯根—水岸”的闭环）
			if (Grove.bHas && IdsEcoDeadwood.Num() > 0)
			{
				const float R0 = Grove.bPond ? Grove.PondR * 1.10f : Grove.R * 0.22f;
				const float R1 = Grove.bPond ? Grove.PondR * 1.95f : Grove.R * 0.95f;
				const float Dens = FMath::Clamp(PoolDensity(IdsEcoDeadwood), 0.f, 1.5f);
				const int32 Target = FMath::Max(1, FMath::RoundToInt((Grove.bPond ? 6.f : 3.f) * Dens));
				FRandomStream DR((int32)(HashCellSeed(CX, CY, 0x92B0u) & 0x7fffffffu));
				for (int32 C = 0; C < 64 && EcoDeadPlaced < Target; ++C)
				{
					const float Ang = DR.FRand() * 6.2831853f;
					const float Rad = FMath::Lerp(R0, R1, DR.FRand());
					const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
					if (!Grove.bPond && (X < X0 + 150.f || X >= X0 + CellCm - 150.f || Y < Y0 + 150.f || Y >= Y0 + CellCm - 150.f)) continue;
					if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
					const float Zg = SinaiH(X, Y);
					if (Zg < 26.f || (Grove.bPond && Zg < Grove.PondZ + 2.f)) continue;
					float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
					if (Sp > 0.60f) continue;
					if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.30f) continue;
					const float Clr = ClearanceM(X, Y);
					if (Clr < 4.0f) continue;
					const int32 DefId = PickFrom(IdsEcoDeadwood, DR);
					if (DefId < 0) continue;
					if (Place(Defs[DefId], DefId, X, Y, Clr, 3.4f, 45.f, 0.62f, PG, X0, Y0, CellCm, Out, DR)) ++EcoDeadPlaced;
				}
			}

			// b2) 干河床 / 深洼地零星枯根（非树丛格，D≥200cm）
			if (IdsEcoDeadwood.Num() > 0)
			{
				FRandomStream WR((int32)(HashCellSeed(CX, CY, 0x92B1u) & 0x7fffffffu));
				const float Acc = FMath::Clamp(0.24f * PoolDensity(IdsEcoDeadwood), 0.f, 0.95f);
				for (int32 C = 0; C < 8; ++C)
				{
					const float X = X0 + WR.FRand() * CellCm, Y = Y0 + WR.FRand() * CellCm;
					const float RAcc = WR.FRand();
					if (RAcc >= Acc) continue;
					if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
					float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
					if (Dp < 350.f || Sp > 0.30f) continue;
					if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.22f) continue;
					const float Zc = SinaiH(X, Y);
					if (Zc < 40.f) continue;
					const float Clr = ClearanceM(X, Y);
					if (Clr < 5.2f) continue;
					const int32 DefId = PickFrom(IdsEcoDeadwood, WR);
					if (DefId < 0) continue;
					if (Place(Defs[DefId], DefId, X, Y, Clr, 3.4f, 15.f, 0.46f, PG, X0, Y0, CellCm, Out, WR)) ++EcoDeadPlaced;
				}
			}

			// c) 红海海岸礁石（近层：中小型礁块 SM_FH_CoastRocks05）
			if (IdsEcoCoastNear.Num() > 0)
			{
				float MinPGZ = 1.e9f;
				for (int32 K = 0; K < PG.N * PG.N; ++K) MinPGZ = FMath::Min(MinPGZ, PG.Z[K]);
				if (MinPGZ < 480.f)
				{
					FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x92C0u) & 0x7fffffffu));
					const float Acc = FMath::Clamp(0.22f * PoolDensity(IdsEcoCoastNear), 0.f, 0.95f);
					for (int32 C = 0; C < 30; ++C)
					{
						const float X = X0 + CR.FRand() * CellCm, Y = Y0 + CR.FRand() * CellCm;
						const float RAcc = CR.FRand();
						if (RAcc >= Acc) continue;
						if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
						const float Zc = SinaiH(X, Y);
						if (Zc < 8.f || Zc > 320.f) continue;
						if (!FuelCoastProbe(X, Y)) continue;
						const float Clr = ClearanceM(X, Y);
						if (Clr < 8.f) continue;
						float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
						if (Sp > 0.45f) continue;
						if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.40f) continue;
						const int32 DefId = PickFrom(IdsEcoCoastNear, CR);
						if (DefId < 0) continue;
						if (Place(Defs[DefId], DefId, X, Y, Clr, 4.0f, 50.f, 0.55f, PG, X0, Y0, CellCm, Out, CR, true)) ++EcoCoastPlaced;
					}
				}
			}

			if (bEcoLog && (EcoRipPlaced + EcoGrassPlaced + EcoDeadPlaced + EcoCoastPlaced) > 0)
			{
				UE_LOG(LogTemp, Display, TEXT("[FR-ECO] near cell(%d,%d) tier=%d pond=%d ripr=%d bankgrass=%d dead=%d coast=%d"),
					CX, CY, (int32)Tier, Grove.bPond ? 1 : 0, EcoRipPlaced, EcoGrassPlaced, EcoDeadPlaced, EcoCoastPlaced);
			}
		}
	}
	// =================================================================================================
	// FAR layer: sparse scanned rocks / plants / boulders for the mid + far silhouettes, valley tree groves
	// =================================================================================================
	else
	{
		// P60: 远层各候选池的加权平均密度 —— 类型带宽度与树林门控按它缩放，逐 FBX Density 才按数量生效
		const float DPoolRock = PoolDensity(SelRock), DPoolPlant = PoolDensity(SelPlant), DPoolBould = PoolDensity(SelBould), DPoolTree = PoolDensity(SelTree);
		const float BandRock = 0.55f * DPoolRock, BandPlant = 0.27f * DPoolPlant, BandBould = 0.18f * DPoolBould;
		// ── 远层：每格 2600 个候选，基础概率 0.045（岩石 0.025 + 植物 0.012 + 巨石 0.008）──
		const int32 NCand = 2600;
		const float BaseP = 0.045f; // 0.025 rock + 0.012 plant + 0.008 boulder (P24 density push)
		for (int32 C = 0; C < NCand; ++C)
		{
			FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x2000u + (uint32)C) & 0x7fffffffu));
			const float Xw = X0 + CR.FRand() * CellCm, Yw = Y0 + CR.FRand() * CellCm;
			const float R1 = CR.FRand();
			const float R2 = CR.FRand();
			if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
			const float Clr = ClearanceM(Xw, Yw);
			if (Clr < 3.0f) continue;
			float D, S;
			PG.Sample((Xw - X0) / CellCm, (Yw - Y0) / CellCm, D, S);
			const float SaltW = PG.SampleSalt((Xw - X0) / CellCm, (Yw - Y0) / CellCm);
			float Boost = 1.f;
			// P86：远层山坡/山体权重——山坡上有更多植物与碎石剪影（非山坡的沙坡仍保持稀疏 ×0.10）
			const float HillKFar = SS(0.07f, 0.20f, S) * (1.f - SS(0.65f, 0.82f, S));
			// ── 远层增益：路廊 1.45×；洼地/干河床 max(0.70..1.60)×；山坡 ×(0.72+0.98×HillK)；沙坡 ×0.10（保持开阔）；盐碱 ×(1−0.8×盐度) ──
			if (Clr < 42.f) Boost = 1.45f; // road corridor
			if (D >= 200.f) Boost = FMath::Max(Boost, 0.70f + 0.90f * FMath::Clamp((D - 200.f) / 380.f, 0.f, 1.1f)); // hollows / wadis
			// ── P26 沙坡只留极少量远景剪影；P86 山坡/山体则增密 ──
			if (D < 200.f && S > 0.035f)
			{
				if (HillKFar > 0.15f) Boost *= (0.72f + 0.98f * HillKFar);
				else Boost *= 0.10f; // P26: sand slopes stay open — only a few far silhouettes
			}
			Boost *= (1.f - 0.80f * SaltW); // P28: sabkha rocks only, sparse
			const float P = FMath::Min(0.90f, BaseP * Boost * DensityMul);
			if (R1 >= P) continue;
			const float K = R2;
			int32 DefId = -1;
			float MinClr = 3.2f, SlopeCap = 0.60f;
			// ── 远层类型：小石 55%；植物 27%（盐度>0.30 禁止）；巨石 18%；随后 Place 提交（无额外坡容差）──
			// P60: 三条类型带宽度再分别乘对应池的平均密度（0.55×Dr / 0.27×Dp / 0.18×Db）；落在带外直接跳过 = 减量而不是被别的物种顶替
			// P86：山坡上植物带 ×(1+0.9×HillK)、碎石带 ×(1+0.35×HillK) —— 山坡植被与树周碎石更密
			const float BandPlantK = BandPlant * (1.f + 0.90f * HillKFar), BandRockK = BandRock * (1.f + 0.35f * HillKFar);
			if (K < BandRockK)
			{
				if (SelRock.Num() == 0) continue;
				DefId = PickFrom(SelRock, CR); MinClr = 3.2f; SlopeCap = HillKFar > 0.25f ? 0.72f : 0.60f;
			}
			else if (K < BandRockK + BandPlantK)
			{
				if (SelPlant.Num() == 0 || SaltW > 0.30f) continue; // P28: no plants on the salt pan (fades in over the edge)
				DefId = PickFrom(SelPlant, CR); MinClr = 3.6f; SlopeCap = HillKFar > 0.25f ? 0.68f : 0.55f;
			}
			else if (K < BandRockK + BandPlantK + BandBould)
			{
				if (SelBould.Num() == 0) continue;
				DefId = PickFrom(SelBould, CR); MinClr = 3.8f; SlopeCap = 0.50f;
			}
			else continue; // P60: 密度带之外（低密度池按倍率减量）
			if (DefId < 0) continue; // P31: every FBX of this kind has Density = 0 in ScatterPerAsset.ini
			Place(Defs[DefId], DefId, Xw, Yw, Clr, MinClr, 0.f, SlopeCap, PG, X0, Y0, CellCm, Out, CR);
		}

		// ---- valley tree grove: the deepest valley-floor probe node of this far cell carries one grove -------
		// ── 远层谷地棕榈林：在本格 5×5 探测节点里选一个“洼地深度≥420cm、盐度≤0.05、ValleyDepth≥75cm”得分最高（D+0.5×谷深）的节点，撒 2..3(+1，按洼地强度概率) 棵树，半径 0.9..1.9m 环带随机分布 ──
		if (SelTree.Num() > 0 && Grove.bHas)
		{
			FRandomStream& GR = Grove.Rng;
			const float PX = Grove.PX;
			const float PY = Grove.PY;
			const float PF = Grove.PF;
			const int32 Num = Grove.Num;
			const float GroveR = Grove.R;
			const float PondR = Grove.PondR;
			const float PondZ = Grove.PondZ;
			const bool bPond = Grove.bPond;
				for (int32 K = 0; K < Num; ++K)
				{
					// P30 (user: "棕榈树和枯树、树墩的数量都减半"): drop every other slot -> palm grove tree count is
					// halved (deterministic draw from GR keeps the grove reproducible for the same cell).
					// ── P30（用户：“棕榈树和枯树、树墩的数量都减半”）：逐棵 50% 概率跳过（确定性抽取，同格结果可复现）──
					if (GR.FRand() < 0.5f) continue;
					const float Ang = GR.FRandRange(0.f, 6.2832f);
					float Rd = FMath::Sqrt(GR.FRand()) * GroveR;
					// P91：有绿洲水池时树改种在池岸外圈（不泡在水里）
					if (bPond) Rd = PondR * 1.12f + 90.f + Rd * 0.55f;
					const float X = PX + FMath::Cos(Ang) * Rd, Y = PY + FMath::Sin(Ang) * Rd;
					if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
					// P60: 棕榈树池平均密度门控（D<1 时按倍率少种树）× PickFrom(w×d) → 每棵树的期望数量 = 基线 × Density；
					// D=1（默认）时不抽随机数，保持原随机流不变。D>1 受每片林固定颗数上限约束不再增加。
					if (DPoolTree < 1.f && GR.FRand() >= DPoolTree) continue;
					const int32 DefId = PickFrom(SelTree, GR);
					if (DefId < 0) continue; // P31: every palm FBX has Density = 0 in ScatterPerAsset.ini
					const FDefInfo& DI = Defs[DefId];
					const FFHScatterDef& Df = *DI.D;
					// P29/P31: resolved per-FBX scale bounds (default: linear W/H/D <= 5x authored; ScatterPerAsset.ini
					// can override ScaleMin/ScaleMax for this palm).  Uniform XYZ, no Z stretch.
					// ── P29/P31：棕榈缩放按解算后的 [ScaleMin,ScaleMax] 抽样（默认线性 ≤5×原始尺寸），XYZ 统一不拉伸 Z；放置模式同样支持翻倒 ──
					const float Sc = FMath::Lerp(DI.ScaleMin, DI.ScaleMax, FMath::Pow(GR.FRand(), 0.75f));
					// P31: per-FBX placement mode also applies to palms (Place=toppled -> fallen trunk lying on its side).
					const bool bToppled = DI.PlaceMode == 1 || (DI.PlaceMode == 2 && GR.FRand() < DI.ToppleChance);
					// P25 run-off: 15-24 m canopies carry a 0.9-1.7 m trunk collider; keep them >= 13.5 m + trunk radius
					// outside the ribbon edge (was 7 m) so a car that cuts a bend has room before the first trunk.
					// P31: a toppled palm reaches H*Sc towards the road -> add its full lying length to the clearance.
					// ── P25 出弯缓冲：15-24m 树冠对应 0.9-1.7m 树干碰撞，距路缘需 ≥13.5m + 树干半径（0.30×Sc），翻倒时再加躺倒长度 H×Sc ──
					if (ClearanceM(X, Y) < 13.5f + 0.30f * Sc + (bToppled ? Df.H * Sc : 0.f)) continue;
					const float Z = SinaiH(X, Y);
					// ── 海拔 <60cm 的岸边/海面不种树 ──
					if (Z < 60.f) continue;
					const float Zx = SinaiH(X + 320.f, Y), Zy = SinaiH(X, Y + 320.f);
					// ── 谷底限定：±320cm 的相邻地形高差都 ≤75cm 才允许（排除山坡沟壑）──
					if (FMath::Abs(Zx - Z) > 75.f || FMath::Abs(Zy - Z) > 75.f) continue; // valley floor only
					const float Zxn = SinaiH(X - 320.f, Y), Zyn = SinaiH(X, Y - 320.f);
					const float ZLo = FMath::Min(FMath::Min(Z, FMath::Min(Zx, Zxn)), FMath::Min(Zy, Zyn));
					if (bToppled)
					{
						// ── 翻倒棕榈：随机侧滚方向，Pitch ±3°、Roll ±90°±4°，按旋转后包围盒最低点落地并下沉 Sink×竖向高度 ──
						const float Sign = GR.FRand() < 0.5f ? 1.f : -1.f;
						const FRotator Rot(GR.FRandRange(-3.f, 3.f), GR.FRandRange(0.f, 360.f), Sign * 90.f + GR.FRandRange(-4.f, 4.f));
						float MinZCm, ExtZCm;
						RotatedBoundsZCm(Df, Rot.Quaternion(), MinZCm, ExtZCm);
						Out[DefId].Add(FTransform(Rot, FVector(X, Y, ZLo - Df.Sink * ExtZCm * Sc - MinZCm * Sc), FVector(Sc)));
					}
					else
					{
						Out[DefId].Add(FTransform(FRotator(GR.FRandRange(-2.f, 2.f), GR.FRandRange(0.f, 360.f), GR.FRandRange(-2.f, 2.f)),
							// ── 直立棕榈：Pitch/Roll ±2° 轻微随机，Z = 周边最低点 − Sink×H×Sc（统一缩放，不再人为拉高）──
							FVector(X, Y, ZLo - Df.Sink * Df.H * Sc * 100.f), FVector(Sc, Sc, Sc))); // P28: uniform, authored height
					}
					// P86：树木周围的碎石相对更多——每棵棕榈根部 2..4 块碎石（半径 1.2..5.2m 环带，独立随机流不扰动林木序列）
					if (SelRock.Num() > 0)
					{
						FRandomStream RKRP((int32)(HashCellSeed(CX, CY, 0x7B20u + (uint32)K * 131u) & 0x7fffffffu));
						const int32 NScree = 2 + RKRP.RandRange(0, 2);
						for (int32 RK = 0; RK < NScree; ++RK)
						{
							const float RA = RKRP.FRandRange(0.f, 6.2831853f);
							const float RR = RKRP.FRandRange(120.f, 520.f);
							const float RX = X + FMath::Cos(RA) * RR, RY = Y + FMath::Sin(RA) * RR;
							if (RX < GMinX || RX > GMaxX || RY < GMinY || RY > GMaxY) continue;
							const int32 RId = PickFrom(SelRock, RKRP);
							if (RId < 0) continue;
							Place(Defs[RId], RId, RX, RY, ClearanceM(RX, RY), 3.0f, 0.f, 0.68f, PG, X0, Y0, CellCm, Out, RKRP);
						}
					}
					// P86：棕榈树干根部沙尘堆积（直立树才加；直径约 2.4..4.0m，略沉入地面）
					if (!bToppled && IdSandMound >= 0 && Out.IsValidIndex(IdSandMound))
					{
						const float MSc = FMath::Clamp(1.15f + 0.22f * Sc, 1.10f, 2.00f);
						const float MZ = FFuelTerrain::HeightCm(X, Y) - 4.f;
						Out[IdSandMound].Add(FTransform(FRotator(0.f, GR.FRandRange(0.f, 360.f), 0.f), FVector(X, Y, MZ), FVector(MSc)));
					}
				}
		}

		// ---- P28 landmark boulders: the two big authored rock faces (RockFace01/02, ~5 m tall at FBX scale 1.0) are
		// scattered SPARSELY on the far layer as giant landmarks; never on the salt pan, steep slopes or near roads.
		// ── P28 巨型地标岩石：每个远格 55% 概率放置一块（RockFace02 占 50%），受该 FBX 的 Density 门控（0=不出现、0.5=减半）；在探测网格随机节点上要求盐度<0.30、坡度<0.26，以 MinClear=55m 调用 Place ──
		if (IdGiantRock01 >= 0 || IdGiantRock02 >= 0)
		{
			FRandomStream RR((int32)(HashCellSeed(CX, CY, 0x9E37u) & 0x7fffffffu));
			const float R1 = RR.FRand(), R2 = RR.FRand(), R3 = RR.FRand(), R4 = RR.FRand();
			// ── 55% 概率触发（再乘 Density）；否则本格无巨型岩石 ──
			if (R1 < 0.55f)
			{
				const int32 DefId = (IdGiantRock02 >= 0 && (IdGiantRock01 < 0 || R2 < 0.50f)) ? IdGiantRock02 : IdGiantRock01;
				// P31/P60: per-FBX Density gates the landmark probability (0 = no giant rocks, 0.5 = half as many, 1 = default 55 %,
				// 2 = every far cell that passes the terrain test, capped at 1 landmark per cell).
				if (DefId >= 0 && R1 < 0.55f * FMath::Clamp(Defs[DefId].Density, 0.f, 2.f))
				{
					const int32 NI = FMath::Clamp((int32)(R3 * PG.N), 0, PG.N - 1);
					const int32 NJ = FMath::Clamp((int32)(R4 * PG.N), 0, PG.N - 1);
					const int32 Idx = NJ * PG.N + NI;
					// ── 地形条件：非盐碱、较平坦（坡度 <0.26）；节点中心 ± 半格偏移作为落点 ──
					if (PG.Salt[Idx] < 0.30f && PG.Slope[Idx] < 0.26f)
					{
						const float Xw = X0 + (NI + 0.5f) * PG.Step, Yw = Y0 + (NJ + 0.5f) * PG.Step;
						Place(Defs[DefId], DefId, Xw, Yw, ClearanceM(Xw, Yw), 55.f, 0.f, 0.26f, PG, X0, Y0, CellCm, Out, RR);
					}
				}
			}
		}

		// ---- P88：真实地貌山体崖壁 / 岩面（PolyForge: mountainside + coastal_cliff_02，均已封口为水密闭合网格）----
		// 每个远格最多放 2 块：只从探测网格的陡坡节点（坡度 ≥0.24、非盐斑、海拔>1.2m）里选点，岩面正对下坡、
		// 背面压入山体，补充高度场渲染不出的小尺度岩层、裂隙与陡坎（让山体不再是光滑的沙包/圆锥）。受 Density 门控。
		if (IdCliffMountain >= 0 || IdCliffCoast >= 0)
		{
			FRandomStream CR((int32)(HashCellSeed(CX, CY, 0xC11Fu) & 0x7fffffffu));
			// 只从探测网格里陡度 ≥0.24 的山坡节点选点（不再盲撒→几乎全被坡度过滤），按陡度从高到低
			struct FCliffNode { float X, Y, Z, Sp; };
			TArray<FCliffNode> Nodes;
			for (int32 J = 1; J < 4; ++J)
			for (int32 I = 1; I < 4; ++I)
			{
				const int32 K = J * PG.N + I;
				if (PG.Slope[K] < 0.26f || PG.Salt[K] > 0.24f) continue;
				const float Xw = X0 + I * PG.Step, Yw = Y0 + J * PG.Step;
				if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
				const float Zc = SinaiH(Xw, Yw);
				if (Zc < 120.f) continue;
				Nodes.Add({ Xw, Yw, Zc, PG.Slope[K] });
			}
			Nodes.Sort([](const FCliffNode& A, const FCliffNode& B) { return A.Sp > B.Sp; });
			TArray<FVector2D> UsedXY;
			const float MinSep2 = FMath::Square(0.42f * CellCm);
			for (int32 NI = 0, Placed = 0; NI < Nodes.Num() && Placed < 2; ++NI)
			{
				const FCliffNode& Nd = Nodes[NI];
				bool bTooClose = false;
				for (const FVector2D& U : UsedXY) if (FVector2D::DistSquared(U, FVector2D(Nd.X, Nd.Y)) < MinSep2) { bTooClose = true; break; }
				if (bTooClose) continue;
				const bool bPickCoastal = IdCliffCoast >= 0 && (IdCliffMountain < 0 || (Nd.Z < 9000.f && CR.FRand() < 0.45f));
				const int32 DefId = bPickCoastal ? IdCliffCoast : IdCliffMountain;
				if (DefId < 0) continue;
				const float Dens = FMath::Clamp(Defs[DefId].Density, 0.f, 2.f);
				if (Dens <= 0.f || CR.FRand() >= FMath::Min(1.f, 0.85f * Dens)) continue;
				// 在陡坡节点附近做 4 次小幅抖动，避开正好压在路段/盐斑上的点
				for (int32 K = 0; K < 4 && Placed < 2; ++K)
				{
					const float Xw = Nd.X + CR.FRandRange(-0.30f, 0.30f) * PG.Step;
					const float Yw = Nd.Y + CR.FRandRange(-0.30f, 0.30f) * PG.Step;
					if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
					++CliffTries;
					if (PlaceCliff(Defs[DefId], DefId, Xw, Yw, ClearanceM(Xw, Yw), bPickCoastal, PG, X0, Y0, CellCm, Out, CR))
					{
						++Placed;
						++CliffPlaced;
						UsedXY.Add(FVector2D(Xw, Yw));
						break;
					}
				}
			}
		}

		// ---- P92 沙漠生态专带（远层）：绿洲水岸湿生植物剪影 / 树丛枯根 / 红海大型海岸岩架 ----
		int32 FarEcoRip = 0, FarEcoDead = 0, FarEcoCoast = 0;
		if (Grove.bHas && Grove.bPond && IdsEcoRiparian.Num() > 0)
		{
			const float R0 = Grove.PondR * 1.12f, R1 = Grove.PondR * 1.62f;
			const int32 Target = FMath::RoundToInt(14.f * FMath::Clamp(PoolDensity(IdsEcoRiparian), 0.f, 1.5f));
			FRandomStream PR((int32)(HashCellSeed(CX, CY, 0x92A4u) & 0x7fffffffu));
			for (int32 C = 0; C < 48 && FarEcoRip < Target; ++C)
			{
				const float Ang = PR.FRand() * 6.2831853f;
				const float Rad = FMath::Lerp(R0, R1, FMath::Pow(PR.FRand(), 1.30f));
				const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
				if (X < X0 + 300.f || X >= X0 + CellCm - 300.f || Y < Y0 + 300.f || Y >= Y0 + CellCm - 300.f) continue;
				if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
				const float Zg = SinaiH(X, Y);
				if (Zg < 26.f || Zg < Grove.PondZ + 3.f) continue;
				float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
				if (Sp > 0.42f) continue;
				if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.18f) continue;
				const float Clr = ClearanceM(X, Y);
				if (Clr < 3.8f) continue;
				const int32 DefId = PickFrom(IdsEcoRiparian, PR);
				if (DefId < 0) continue;
				if (Place(Defs[DefId], DefId, X, Y, Clr, 3.0f, 18.f, 0.46f, PG, X0, Y0, CellCm, Out, PR)) ++FarEcoRip;
			}
		}
		if (Grove.bHas && IdsEcoDeadwood.Num() > 0)
		{
			const float R0 = Grove.bPond ? Grove.PondR * 1.14f : Grove.R * 0.22f;
			const float R1 = Grove.bPond ? Grove.PondR * 2.00f : Grove.R * 0.95f;
			const int32 Target = FMath::Max(1, FMath::RoundToInt(2.f * FMath::Clamp(PoolDensity(IdsEcoDeadwood), 0.f, 1.5f)));
			FRandomStream DR((int32)(HashCellSeed(CX, CY, 0x92B2u) & 0x7fffffffu));
			for (int32 C = 0; C < 12 && FarEcoDead < Target; ++C)
			{
				const float Ang = DR.FRand() * 6.2831853f;
				const float Rad = FMath::Lerp(R0, R1, DR.FRand());
				const float X = Grove.PX + FMath::Cos(Ang) * Rad, Y = Grove.PY + FMath::Sin(Ang) * Rad;
				if (X < X0 + 300.f || X >= X0 + CellCm - 300.f || Y < Y0 + 300.f || Y >= Y0 + CellCm - 300.f) continue;
				if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
				const float Zg = SinaiH(X, Y);
				if (Zg < 26.f || (Grove.bPond && Zg < Grove.PondZ + 4.f)) continue;
				float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
				if (Sp > 0.50f) continue;
				if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.25f) continue;
				const float Clr = ClearanceM(X, Y);
				if (Clr < 5.0f) continue;
				const int32 DefId = PickFrom(IdsEcoDeadwood, DR);
				if (DefId < 0) continue;
				if (Place(Defs[DefId], DefId, X, Y, Clr, 3.4f, 25.f, 0.50f, PG, X0, Y0, CellCm, Out, DR)) ++FarEcoDead;
			}
		}
		if (IdsEcoCoastFar.Num() > 0)
		{
			float MinPGZ = 1.e9f;
			for (int32 K = 0; K < PG.N * PG.N; ++K) MinPGZ = FMath::Min(MinPGZ, PG.Z[K]);
			if (MinPGZ < 700.f)
			{
				FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x92C1u) & 0x7fffffffu));
				const float Acc = FMath::Clamp(0.08f * PoolDensity(IdsEcoCoastFar), 0.f, 0.95f);
				for (int32 C = 0; C < 36; ++C)
				{
					const float X = X0 + CR.FRand() * CellCm, Y = Y0 + CR.FRand() * CellCm;
					const float RAcc = CR.FRand();
					if (RAcc >= Acc) continue;
					if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
					const float Zc = SinaiH(X, Y);
					if (Zc < 8.f || Zc > 420.f) continue;
					if (!FuelCoastProbe(X, Y)) continue;
					const float Clr = ClearanceM(X, Y);
					if (Clr < 8.f) continue;
					float Dp, Sp; PG.Sample((X - X0) / CellCm, (Y - Y0) / CellCm, Dp, Sp);
					if (Sp > 0.42f) continue;
					if (PG.SampleSalt((X - X0) / CellCm, (Y - Y0) / CellCm) > 0.40f) continue;
					const int32 DefId = PickFrom(IdsEcoCoastFar, CR);
					if (DefId < 0) continue;
					if (Place(Defs[DefId], DefId, X, Y, Clr, 5.0f, 60.f, 0.50f, PG, X0, Y0, CellCm, Out, CR, true)) ++FarEcoCoast;
				}
			}
		}
		if (FuelEcoVerboseLog() && (FarEcoRip + FarEcoDead + FarEcoCoast) > 0)
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-ECO] far cell(%d,%d) pond=%d ripr=%d dead=%d coast=%d"),
				CX, CY, Grove.bPond ? 1 : 0, FarEcoRip, FarEcoDead, FarEcoCoast);
		}
	}

	// ---- commit to pooled HISM slots + collision registries -----------------------------------------------------
	// ── 提交到池化 HISM 槽与碰撞/碾压注册表，并累计生成耗时与格子计数 ──
	const double TPreCommit = FPlatformTime::Seconds();
	ProfCandSec += (TPreCommit - TProbe) - (ProfPlaceSec - ProfPlaceStart);
	CommitCell(Map, Cell, Out, bAppend);
	const double TEnd = FPlatformTime::Seconds();
	ProfCommitSec += TEnd - TPreCommit;
	AccumGenSec += TEnd - T0;
	++CellsGen;
	++ProfCells;
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::AcquireSlot
// 作用：获取一个 (DefId, 绘制距离四舍五入) 的 HISM 槽：先查 FreeSlots 池键对应的空闲槽（弹出一个并标记占用）；否则计时调用
//   Map->CreateFHScatterComponent 新建（按该定义的网格/贴图数/植被/投影/贴图基名），失败返回 -1，成功登记到 Slots 并返回下标。
// ----------------------------------------------------------------------------
int32 AFuelSinaiMap::FFuelScatterStream::AcquireSlot(AFuelSinaiMap* Map, int32 DefId, float CullCm)
{
	const int32 RoughCm = FMath::RoundToInt(CullCm);
	// ── P28 池键 = (DefId<<32) | 绘制距离：同定义同绘制距离的槽才互相复用 ──
	const int64 PoolKey = ((int64)DefId << 32) | (int64)(uint32)RoughCm; // P28: pool per (def, draw distance)
	if (TArray<int32>* Free = FreeSlots.Find(PoolKey))
	{
		if (Free->Num() > 0)
		{
			const int32 Idx = Free->Pop(EAllowShrinking::No);
			// P96b：空闲槽在 ReleaseCell 时已注销出场景，复用前重新注册（保留网格/材质/裁剪距离/附着关系）
			if (Slots.IsValidIndex(Idx) && Slots[Idx].HISM && !Slots[Idx].HISM->IsRegistered())
			{
				Slots[Idx].HISM->RegisterComponent();
			}
			Slots[Idx].bInUse = true;
			return Idx;
		}
	}
	const FDefInfo& DI = Defs[DefId];
	const double TSlot0 = FPlatformTime::Seconds();
	// P28: the draw distance is the tier's streaming radius + margin (no instance ever pops in inside the loaded area)
	// ── 新建 HISM 槽（计时计入 AccumSlotSec / NumNewSlots）──
	UHierarchicalInstancedStaticMeshComponent* H = Map->CreateFHScatterComponent(DI.D->Mesh, DI.D->TexCount, DI.D->bFoliage, CullCm, DI.bCastShadow, DI.D->TexBase);
	AccumSlotSec += FPlatformTime::Seconds() - TSlot0;
	++NumNewSlots;
	// P47 骸骨槽诊断日志（P76-2：仅 FR_BONE_LOG=1 时输出）
	if (FuelBoneVerboseLog() && FCString::Strstr(DI.D->Mesh, TEXT("Bone")))
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-BONE] slot def=%d mesh=%s ok=%d sm=%d mats=%d cull=%.0f"), DefId, DI.D->Mesh, H ? 1 : 0, (H && H->GetStaticMesh()) ? 1 : 0, H ? H->GetNumMaterials() : -1, CullCm);
	}
	if (!H) return -1;
	FSlot Sl;
	Sl.HISM = H; Sl.DefId = DefId; Sl.CullCm = CullCm; Sl.PoolKey = PoolKey; Sl.bInUse = true;
	return Slots.Add(Sl);
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::CommitCell
// 作用：把本格 Out[DefId] 实例真正写入引擎并登记物理：
//   - 逐定义：追加模式下先在本格已有槽中找同 DefId 的槽复用（否则新建）；新槽绘制距离 = TierDrawCm(层, 定义 CullCm)；
//     AddInstances（记录耗时 AccumAddSec）；新槽记入 Cell.SlotIdx；实例数与总数累加；
//   - 树或实心岩石：逐实例取定义网格包围盒，计算世界中心与半径（树 30cm×缩放 细树干；岩石 0.58×半占地×缩放），
//     树先 RegisterScatterTree 登记“可被撞倒”记录，再 AcquireDynamicRoundCollider 取得动态圆柱碰撞槽；
//   - 其余（小石/杂物）：RegisterISMCrushableBatch 登记可碾压批次（flickable = 非片状岩石 且（可碾压岩石 或 杂物））；
//     片状岩石批次 bAffectsSuspension=true 但永不撞飞，只影响悬挂。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::CommitCell(AFuelSinaiMap* Map, FCell& Cell, TArray<TArray<FTransform>>& Out, bool bAppend)
{
	AFuelWorld* W = Map ? Map->Host : nullptr;
	int32 AddedTotal = 0;
	for (int32 DefId = 0; DefId < Out.Num(); ++DefId)
	{
		const TArray<FTransform>& Xf = Out[DefId];
		if (Xf.Num() == 0) continue;
		int32 SlotIdx = -1;
		if (bAppend)
		{
			// P28: append to the slot this cell already owns for the same def (L1 -> L0 upgrade, no rebuild pop)
			for (const int32 Idx : Cell.SlotIdx)
			{
				if (Slots.IsValidIndex(Idx) && Slots[Idx].DefId == DefId) { SlotIdx = Idx; break; }
			}
		}
		// ── 追加模式先复用本格已有的同 DefId 槽（L1→L0 升级不产生 pop）；找不到才新建槽并取该层绘制距离 ──
		const bool bNewSlot = SlotIdx < 0;
		// P28: draw distance = tier streaming radius + margin (near 44 m..; far 148 m.. — see TierDrawCm)
		if (bNewSlot) SlotIdx = AcquireSlot(Map, DefId, TierDrawCm(Cell.Tier, Defs[DefId].D->CullCm));
		if (SlotIdx < 0) continue;
		UHierarchicalInstancedStaticMeshComponent* H = Slots[SlotIdx].HISM;
		const int32 InstanceBase = bNewSlot ? 0 : H->GetInstanceCount();
		const double TAdd0 = FPlatformTime::Seconds();
		// ── 写入实例（记录耗时），新槽登记到格子；累加格子与全局活实例数 ──
		H->AddInstances(Xf, false, true, false);
		if (FuelEcoVerboseLog())
		{
			const TCHAR* MN = Defs[DefId].D->Mesh;
			if (FCString::Strstr(MN, TEXT("Fern02")) || FCString::Strstr(MN, TEXT("Celandine01")) || FCString::Strstr(MN, TEXT("PeriwinklePlant")) || FCString::Strstr(MN, TEXT("ShrubSorrel01")) || FCString::Strstr(MN, TEXT("RootCluster")) || FCString::Strstr(MN, TEXT("CoastRocks05")))
			{
				const FTransform& TX = Xf[0];
				FTransform TStored; const bool bGotStored = H->GetInstanceTransform(0, TStored, true);
				UStaticMesh* SMS = H->GetStaticMesh();
				const FBoxSphereBounds LB = SMS ? SMS->GetBounds() : FBoxSphereBounds();
				UE_LOG(LogTemp, Display, TEXT("[FR-ECO] commit mesh=%s def=%d n=%d instCnt=%d reg=%d vis=%d hid=%d compLoc=(%.0f,%.0f,%.0f) compSc=%.2f cull=%d..%d loc=(%.0f,%.0f,%.0f) sc=%.2f mat=%s | stored=%d loc=(%.0f,%.0f,%.0f) sc=%.3f | meshExt=(%.1f,%.1f,%.1f) lods=%d"),
					MN, DefId, Xf.Num(), H->GetInstanceCount(), H->IsRegistered() ? 1 : 0, H->IsVisible() ? 1 : 0, H->bHiddenInGame ? 1 : 0,
					H->GetComponentLocation().X, H->GetComponentLocation().Y, H->GetComponentLocation().Z, H->GetComponentScale().X,
					H->InstanceStartCullDistance, H->InstanceEndCullDistance,
					TX.GetLocation().X, TX.GetLocation().Y, TX.GetLocation().Z, TX.GetScale3D().X,
					H->GetMaterial(0) ? *H->GetMaterial(0)->GetName() : TEXT("null"),
					bGotStored ? 1 : 0, TStored.GetLocation().X, TStored.GetLocation().Y, TStored.GetLocation().Z, TStored.GetScale3D().X,
					LB.BoxExtent.X, LB.BoxExtent.Y, LB.BoxExtent.Z, SMS ? SMS->GetNumLODs() : -1);
			}
		}
		if (FuelBoneVerboseLog() && FCString::Strstr(Defs[DefId].D->Mesh, TEXT("Bone")))
		{
			const FTransform& T0 = Xf[0];
			UMaterialInterface* M0 = H->GetMaterial(0);
			UE_LOG(LogTemp, Display, TEXT("[FR-BONE] commit def=%d mesh=%s n=%d instCnt=%d loc=(%.0f,%.0f,%.0f) sc=%.2f reg=%d hid=%d vis=%d mat=%s base=%s comp=%d"),
				DefId, Defs[DefId].D->Mesh, Xf.Num(), H->GetInstanceCount(), T0.GetLocation().X, T0.GetLocation().Y, T0.GetLocation().Z, T0.GetScale3D().X,
				H->IsRegistered() ? 1 : 0, H->bHiddenInGame ? 1 : 0, H->IsVisible() ? 1 : 0, M0 ? *M0->GetName() : TEXT("null"),
				M0 ? *M0->GetBaseMaterial()->GetName() : TEXT("-"), H->GetInstanceCount());
		}
		AccumAddSec += FPlatformTime::Seconds() - TAdd0;
		if (bNewSlot) Cell.SlotIdx.Add(SlotIdx);
		Cell.Instances += Xf.Num();
		AddedTotal += Xf.Num();
		if (!W) continue;
		// P86：根部沙堆纯装饰（无碰撞、不可碾压、不投影）
		if (DefId == IdSandMound) continue;
		const FDefInfo& DI = Defs[DefId];
		// ── 实心碰撞：树（细树干圆柱 + 可撞倒记录）与实心岩石（0.58×半占地圆柱）逐实例申请动态圆形碰撞槽 ──
		if (DI.Kind == KindTree || DI.bSolidRock)
		{
			UStaticMesh* SM = H->GetStaticMesh();
			if (!SM) continue;
			const FBoxSphereBounds LB = SM->GetBounds();
			for (int32 XI = 0; XI < Xf.Num(); ++XI)
			{
				const FTransform& T = Xf[XI];
				const FVector S = T.GetScale3D().GetAbs();
				const FVector C = T.TransformPosition(LB.Origin);
				// trees: thin trunk collider (30 cm x instance scale); boulders: 0.58 x half footprint (P23 factors)
				const float R = DI.Kind == KindTree ? 30.f * FMath::Max(S.X, S.Y) : 0.58f * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
				// P26: trees get an uproot record so a hard hit knocks the instance over (falls + tumbles) instead of walling the car.
				// ── P26：树登记可撞倒记录（重击后连根拔起、翻倒滚动，而不是像墙一样挡住车）──
				const int32 TreeIdx = DI.Kind == KindTree ? W->RegisterScatterTree(H, InstanceBase + XI, T, LB.BoxExtent.Z * S.Z) : -1;
				Cell.ColliderSlots.Add(W->AcquireDynamicRoundCollider(C, R, LB.BoxExtent.Z * S.Z, TreeIdx));
			}
		}
		else if (DI.Kind == KindPlant)
		{
			// P43（用户：“部分物件为什么没有体积碰撞，尤其是树木无法被撞击撞断撞飞”）：
			// 植物以前整批走“可碾压批次”——车一碰就被压扁（Z 压到 20% 并下沉），所以箭袋树 / 枯树干 / 树墩 / 大灌木看起来完全没有体积、也撞不断。
			// 现在逐实例按尺寸分流：
			//   · 木质植物（DI.bWoody：箭袋树/枯树/树墩/枯枝干）或“缩放后包围盒高 ≥125cm”的大株植物（Searsia/Othonna/Didelta/Shrub02 等 1.5–8m 灌木与树）
			//     ⇒ 登记为实体圆柱碰撞体 + RegisterScatterTree 可撞倒记录（有体积、可被撞断撞飞）；
			//   · 其余（花、矮多肉、矮灌木等小株）⇒ 仍进可碾压批次（小物件可碾压）。
			// 同一个 FBX 批次里的两类实例用 SubIdx（HISM 实例子集下标）拆开登记，避免大株被误压扁。
			UStaticMesh* SM = H->GetStaticMesh();
			if (!SM) continue;
			const FBoxSphereBounds LB = SM->GetBounds();
			TArray<int32> SmallIdx;
			for (int32 XI = 0; XI < Xf.Num(); ++XI)
			{
				const FTransform& T = Xf[XI];
				const FVector S = T.GetScale3D().GetAbs();
				const float InstHCm = 2.f * LB.BoxExtent.Z * S.Z; // 实例缩放后的包围盒全高（cm）
				const bool bTreeLike = DI.bWoody || InstHCm >= 70.f;
				if (!bTreeLike) { SmallIdx.Add(XI); continue; }
				const FVector C = T.TransformPosition(LB.Origin);
				// 碰撞半径：0.30×半占地（取 XY 最大半宽），夹在 20..120cm——灌木/树干中心实体，不按整片树冠挡车
				const float HalfMax = FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
				const float R = FMath::Clamp(0.30f * HalfMax, 20.f, 120.f);
				const float HH = LB.BoxExtent.Z * S.Z;
				// ── 登记可撞倒记录（重击后连根拔起、翻倒滚动）并申请动态圆形碰撞槽；TreeIdx 回指该槽（槽位满时为 -1，退化为实心圆柱）──
				const int32 TreeIdx = W->RegisterScatterTree(H, InstanceBase + XI, T, HH);
				Cell.ColliderSlots.Add(W->AcquireDynamicRoundCollider(C, R, HH, TreeIdx));
			}
			if (SmallIdx.Num() > 0)
			{
				// ── 小株仍按可碾压批次登记（子集下标 SmallIdx → 只把这几株纳入压扁逻辑，大株不受影响）──
				const int32 BatchId = W->RegisterISMCrushableBatch(H, Xf, DI.CrushRadiusFactor, DI.CrushFlatten, false, InstanceBase, false, &SmallIdx);
				if (BatchId) Cell.CrushBatchIds.Add(BatchId);
			}
		}
		else if (DI.Kind == KindClutter)
		{
			// ── P84（用户：“部分非岩石物件无法撞击，查找修复”）：此前除植物外只有 KindTree/实心岩石有物理碰撞，
			//   枯枝、树皮碎片、矮灌木、骸骨等 KindClutter 全部只进“碾压批次”——只有车轮压过才触发，车头/保险杠撞上去直接穿过。
			//   现在把非岩石类杂物按真实网格高度分流：有体积的枯木/灌木/骸骨逐实例登记可撞飞圆柱 + RegisterScatterTree 翻倒记录，
			//   极小石屑/落叶仍走碾压批次。名字含 Rock/Stone/Pebble 的碎石保持原可弹飞/压扁逻辑，不变成硬墙。──
			UStaticMesh* SM = H->GetStaticMesh();
			const TCHAR* MeshName = Defs[DefId].D->Mesh;
			const bool bRockClutter = MeshName && (FCString::Strstr(MeshName, TEXT("Rock")) || FCString::Strstr(MeshName, TEXT("Stone")) || FCString::Strstr(MeshName, TEXT("Pebble")));
			TArray<int32> SoftIdx;
			if (!SM || bRockClutter)
			{
				const bool bFlingable = !DI.bSlabRock;
				const int32 BatchId = W->RegisterISMCrushableBatch(H, Xf, DI.CrushRadiusFactor, DI.CrushFlatten, bFlingable, InstanceBase, DI.bSlabRock);
				if (BatchId) Cell.CrushBatchIds.Add(BatchId);
				continue;
			}
			const FBoxSphereBounds LB = SM->GetBounds();
			for (int32 XI = 0; XI < Xf.Num(); ++XI)
			{
				const FTransform& T = Xf[XI];
				const FVector S = T.GetScale3D().GetAbs();
				const float InstHCm = 2.f * LB.BoxExtent.Z * S.Z;
				const bool bIsBone = MeshName && FCString::Strstr(MeshName, TEXT("Bone"));
				if (!bIsBone && InstHCm < 24.f) { SoftIdx.Add(XI); continue; }
				const FVector C = T.TransformPosition(LB.Origin);
				const float HalfMax = FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
				const float R = FMath::Clamp(0.32f * HalfMax, 9.f, 55.f);
				const float HH = FMath::Max(6.f, LB.BoxExtent.Z * S.Z);
				const int32 TreeIdx = W->RegisterScatterTree(H, InstanceBase + XI, T, HH);
				Cell.ColliderSlots.Add(W->AcquireDynamicRoundCollider(C, R, HH, TreeIdx));
			}
			if (SoftIdx.Num() > 0)
			{
				const int32 BatchId = W->RegisterISMCrushableBatch(H, Xf, DI.CrushRadiusFactor, DI.CrushFlatten, !DI.bSlabRock, InstanceBase, DI.bSlabRock, &SoftIdx);
				if (BatchId) Cell.CrushBatchIds.Add(BatchId);
			}
		}
		else
		{
			// small rocks + ground clutter (pebbles / gravel) get flicked sideways when the car is cornering over them.
			// P28: slab rocks are never flung — they stay put and jolt the suspension (bAffectsSuspension).
			// ── 小石与地面杂物在被车轧过（尤其转弯时）会被侧向弹飞；P28 片状岩石永不弹飞，只震动悬挂（bAffectsSuspension=true）──
			const bool bFlingable = !DI.bSlabRock && ((DI.Kind == KindRock && !DI.bSolidRock) || (DI.Kind == KindClutter));
			// ── 注册碾压批次（记录首个实例下标 InstanceBase，便于追加后定位）──
			const int32 BatchId = W->RegisterISMCrushableBatch(H, Xf, DI.CrushRadiusFactor, DI.CrushFlatten, bFlingable, InstanceBase, DI.bSlabRock);
			if (BatchId) Cell.CrushBatchIds.Add(BatchId);
		}
	}
	LiveInstances += AddedTotal;
	ProfAddedInst += AddedTotal;
}

// ----------------------------------------------------------------------------
// 函数：FFuelScatterStream::ReleaseCell
// 作用：回收一个格子：逐个占用槽 ClearInstances 并归还 FreeSlots（按池键）；注销全部碾压批次；释放动态碰撞槽；
//   扣减活实例计数；清空格子的槽/批次/碰撞记录与实例数（Far/Near 表中对应条目由调用方删除）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::FFuelScatterStream::ReleaseCell(AFuelSinaiMap* Map, FCell& Cell)
{
	for (const int32 Idx : Cell.SlotIdx)
	{
		if (!Slots.IsValidIndex(Idx)) continue;
		FSlot& Sl = Slots[Idx];
		// ── 清空实例并把槽标记为空闲，按池键放回 FreeSlots 供复用 ──
		// P96b：清空后立即注销组件移出场景（原实现 750+ 个 0 实例空池 HISM 仍注册在 FScene 里，每帧参与 InitViews/阴影判定）
		if (Sl.HISM)
		{
			Sl.HISM->ClearInstances();
			if (Sl.HISM->IsRegistered()) Sl.HISM->UnregisterComponent();
		}
		Sl.bInUse = false;
		TArray<int32>& Free = FreeSlots.FindOrAdd(Sl.PoolKey);
		Free.Add(Idx);
		// P66-8（用户："不用的对象需要及时销毁！"）：空闲池按 (DefId, 绘制距离) 设上限（MaxFreeSlotsPerPool=6，等于一圈格子在用的数量级）：
		//   超出上限就把最早归还的 HISM 组件立即销毁并移出空闲表（释放组件与其 UObject/渲染代理）；Slots 下标由其它 cell 引用不能删除，
		//   只把 HISM 置空标记为死槽（AcquireSlot 只会从 FreeSlots 取，永远不会再碰到死槽）。记 DestroyedSlots 供日志/QA 核对。
		while (Free.Num() > MaxFreeSlotsPerPool)
		{
			const int32 DeadIdx = Free[0];
			Free.RemoveAt(0, 1, EAllowShrinking::No);
			FSlot& D = Slots[DeadIdx];
			if (D.HISM)
			{
				UHierarchicalInstancedStaticMeshComponent* H = D.HISM;
				D.HISM = nullptr;
				if (Map)
				{
					Map->RemoveInstanceComponent(H);
					Map->SinaiISMs.Remove(H);
				}
				if (H->IsRegistered()) H->UnregisterComponent();
				H->DestroyComponent();
				++DestroyedSlots;
			}
		}
	}
	if (Map && Map->Host)
	{
		// ── 注销本格的碾压批次并批量释放动态碰撞槽 ──
		for (const int32 BatchId : Cell.CrushBatchIds) Map->Host->UnregisterCrushableBatch(BatchId);
		if (Cell.ColliderSlots.Num() > 0) Map->Host->ReleaseDynamicColliders(Cell.ColliderSlots);
	}
	if (Map && !Cell.WaterComps.IsEmpty())
	{
		for (UPrimitiveComponent* WC : Cell.WaterComps)
		{
			if (!WC) continue;
			Map->RemoveInstanceComponent(WC);
			WC->UnregisterComponent();
			WC->DestroyComponent();
		}
		Cell.WaterComps.Reset();
	}
	LiveInstances -= Cell.Instances;
	Cell.Instances = 0;
	Cell.SlotIdx.Reset();
	Cell.CrushBatchIds.Reset();
	Cell.ColliderSlots.Reset();
}

// =================================================================================================
// P97 超远景装饰层实现（1.3km~5.0km 远环）：解决散布流只铺 1.4km、远处山丘/平原光秃秃的问题。
//   低密度树丛（绿洲/谷地成簇）、灌木斑块、巨石与高海拔崖块；每 1.2km 焦点瓦片变化才重建一次，
//   全部实例写入按网格名复用的持久 HISM（无碰撞、无投影、Cull=6.2km），避免逐格槽位爆炸。
// =================================================================================================
int32 AFuelSinaiMap::FFuelScatterStream::FindDefByMesh(const TCHAR* Mesh) const
{
	for (int32 I = 0; I < Defs.Num(); ++I)
	{
		const FDefInfo& DI = Defs[I];
		if (DI.D && DI.D->Mesh && FCString::Stricmp(DI.D->Mesh, Mesh) == 0 && DI.Density > 0.f) return I;
	}
	return -1;
}

UHierarchicalInstancedStaticMeshComponent* AFuelSinaiMap::FFuelScatterStream::GetHorizonComp(AFuelSinaiMap* Map, const TCHAR* Mesh)
{
	for (FHorizonComp& HC : HorizonComps)
	{
		if (HC.MeshName.Equals(Mesh, ESearchCase::IgnoreCase)) return HC.HISM;
	}
	FHorizonComp HC;
	HC.MeshName = Mesh;
	HC.DefId = FindDefByMesh(Mesh);
	if (HC.DefId >= 0 && Map)
	{
		const FDefInfo& DI = Defs[HC.DefId];
		HC.HISM = Map->CreateFHScatterComponent(Mesh, DI.D->TexCount, DI.D->bFoliage, 620000.f, false, DI.D->TexBase);
		if (HC.HISM)
		{
			HC.HISM->SetCastShadow(false);
			HC.HISM->bAffectDistanceFieldLighting = false;
			HC.HISM->bAffectDynamicIndirectLighting = false;
			HC.HISM->bReceivesDecals = false;
			HC.HISM->bVisibleInReflectionCaptures = false;
			HC.HISM->bVisibleInRealTimeSkyCaptures = false;
			HC.HISM->SetCanEverAffectNavigation(false);
		}
	}
	HorizonComps.Add(HC);
	return HC.HISM;
}

void AFuelSinaiMap::FFuelScatterStream::ReleaseHorizon()
{
	for (FHorizonComp& HC : HorizonComps)
	{
		if (HC.HISM && HorizonInstances > 0) HC.HISM->ClearInstances();
	}
	HorizonInstances = 0;
	HorizonTileX = MIN_int32;
	HorizonTileY = MIN_int32;
}

void AFuelSinaiMap::FFuelScatterStream::RebuildHorizon(AFuelSinaiMap* Map, const FVector& Focus)
{
	if (!Map) return;
	const double T0 = FPlatformTime::Seconds();
	for (FHorizonComp& HC : HorizonComps)
	{
		if (HC.HISM) HC.HISM->ClearInstances();
	}
	HorizonInstances = 0;
	// 可关闭开关（A/B 性能诊断）：命令行 -NoHorizon 或环境变量 FR_P97_HORIZON=0
	static int32 GHorizonOn = -1;
	if (GHorizonOn < 0)
	{
		const FString EnvH = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P97_HORIZON"));
		GHorizonOn = (FParse::Param(FCommandLine::Get(), TEXT("nohorizon")) || EnvH == TEXT("0")) ? 0 : 1;
	}
	bHorizonEnabled = GHorizonOn != 0;
	if (!bHorizonEnabled) return;

	// 取网格定义（缺失/被 Density=0 禁用的直接跳过）
	auto DefPtr = [&](const TCHAR* Mesh) -> const FDefInfo*
	{
		const FHorizonComp* Found = HorizonComps.FindByPredicate([&](const FHorizonComp& C) { return C.MeshName.Equals(Mesh, ESearchCase::IgnoreCase); });
		const int32 Id = Found ? Found->DefId : FindDefByMesh(Mesh);
		return (Id >= 0) ? &Defs[Id] : nullptr;
	};
	UHierarchicalInstancedStaticMeshComponent* HTree1 = GetHorizonComp(Map, TEXT("SM_FH_IslandTree01"));
	UHierarchicalInstancedStaticMeshComponent* HTree2 = GetHorizonComp(Map, TEXT("SM_FH_IslandTree03"));
	UHierarchicalInstancedStaticMeshComponent* HTreeS = GetHorizonComp(Map, TEXT("SM_FH_TreeSmall02"));
	UHierarchicalInstancedStaticMeshComponent* HQuiver = GetHorizonComp(Map, TEXT("SM_FH_QuiverTree01"));
	UHierarchicalInstancedStaticMeshComponent* HBush = GetHorizonComp(Map, TEXT("SM_FH_WildRooibosBushV3"));
	UHierarchicalInstancedStaticMeshComponent* HBoulder = GetHorizonComp(Map, TEXT("SM_FH_Boulder01"));
	UHierarchicalInstancedStaticMeshComponent* HCrag = GetHorizonComp(Map, TEXT("SM_FH_Mountainside"));
	UHierarchicalInstancedStaticMeshComponent* HCliff = GetHorizonComp(Map, TEXT("SM_FH_CoastalCliff02"));
	TArray<FTransform> XTree1, XTree2, XTreeS, XQuiver, XBush, XBoulder, XCrag, XCliff;

	// 取各网格的 FFHScatterDef 数据（尺寸/高度用于埋深）
	auto DefData = [&](const TCHAR* Mesh) -> const FFHScatterDef* { const FDefInfo* DI = DefPtr(Mesh); return DI ? DI->D : nullptr; };
	const FFHScatterDef* DBushD = DefData(TEXT("SM_FH_WildRooibosBushV3"));
	const FFHScatterDef* DBoulderD = DefData(TEXT("SM_FH_Boulder01"));
	const FFHScatterDef* DCragD = DefData(TEXT("SM_FH_Mountainside"));
	const FFHScatterDef* DCliffD = DefData(TEXT("SM_FH_CoastalCliff02"));

	const float FX = Focus.X, FY = Focus.Y;
	const float HCell = 50000.f;       // 500m 候选网格
	const float HRadius = 500000.f;    // 5.0km 远环外径
	const float HInner = 135000.f;     // 1.35km 内径（与普通散布远层重叠，无空洞）
	const float InnerFadeCm = 30000.f, OuterFadeCm = 70000.f;

	// 小工具：在给定地形点垂直立树/灌木（底部按中心地形 + Sink 埋入）
	auto PutUpright = [&](TArray<FTransform>& Arr, const FFHScatterDef* D, float X, float Y, float Sc, float Sink = 0.05f)
	{
		if (!D) return;
		const float Z = SinaiH(X, Y);
		const float Yaw = FMath::FRandRange(0.f, 360.f);
		Arr.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, Y, Z - D->H * Sc * 100.f * Sink), FVector(Sc)));
	};
	// 小工具：岩块/崖壁——朝 Yaw，底部压到足迹 5 点采样最低地形以下，绝不悬空
	auto PutRock = [&](TArray<FTransform>& Arr, const FFHScatterDef* D, float X, float Y, float Sc, float YawDeg, float Sink)
	{
		if (!D) return;
		const float Cz = SinaiH(X, Y);
		const float Hs = D->H * Sc * 100.f;
		const float YawRad = FMath::DegreesToRadians(YawDeg);
		const float Ux = FMath::Cos(YawRad), Uy = FMath::Sin(YawRad);
		const float R = 0.44f * FMath::Max(D->W, D->D) * Sc * 100.f;
		float MinZ = Cz;
		for (int32 K = 0; K < 4; ++K)
		{
			const float Sx = (K == 0 || K == 3) ? 1.f : -1.f;
			const float Sy = (K < 2) ? 1.f : -1.f;
			const float DX = (Ux * Sx - Uy * Sy) * R, DY = (Uy * Sx + Ux * Sy) * R;
			MinZ = FMath::Min(MinZ, SinaiH(X + DX, Y + DY));
		}
		const float Z = FMath::Min(Cz - Hs * Sink, MinZ - 0.02f * Hs);
		Arr.Add(FTransform(FRotator(0.f, YawDeg, 0.f), FVector(X, Y, Z), FVector(Sc)));
	};

	const int32 GX0 = FMath::FloorToInt((FX - HRadius) / HCell), GX1 = FMath::FloorToInt((FX + HRadius) / HCell);
	const int32 GY0 = FMath::FloorToInt((FY - HRadius) / HCell), GY1 = FMath::FloorToInt((FY + HRadius) / HCell);
	for (int32 GY = GY0; GY <= GY1; ++GY)
	{
		for (int32 GX = GX0; GX <= GX1; ++GX)
		{
			FRandomStream RS((int32)(HashCellSeed(GX, GY, 0x97A1u + 23u) & 0x7fffffffu));
			const float CX = (GX + 0.5f) * HCell + RS.FRandRange(-0.32f, 0.32f) * HCell;
			const float CY = (GY + 0.5f) * HCell + RS.FRandRange(-0.32f, 0.32f) * HCell;
			const float DD = FVector2D(CX - FX, CY - FY).Size();
			if (DD < HInner || DD > HRadius) continue;
			if (CX < GMinX + 1500.f || CX > GMaxX - 1500.f || CY < GMinY + 1500.f || CY > GMaxY - 1500.f) continue;
			const float EdgeFade = FMath::Clamp((HRadius - DD) / OuterFadeCm, 0.f, 1.f) * FMath::Clamp((DD - HInner) / InnerFadeCm, 0.f, 1.f);
			if (EdgeFade <= 0.01f) continue;

			const float Z = SinaiH(CX, CY);
			if (Z < 55.f) continue; // 海里/水
			const float Salt = FFuelTerrain::SinaiSaltWeight(CX, CY);
			if (Salt > 0.30f) continue;
			const float Gx = (SinaiH(CX + 900.f, CY) - SinaiH(CX - 900.f, CY)) / 1800.f;
			const float Gy = (SinaiH(CX, CY + 900.f) - SinaiH(CX, CY - 900.f)) / 1800.f;
			const float Slope = FMath::Sqrt(Gx * Gx + Gy * Gy);

			// ── 低地绿洲/谷地成簇植被：低频噪声圈出 1~3km 大小的"绿化团块"，团块里树+灌木成簇 ──
			if (Z < 12000.f && Slope < 0.24f)
			{
				const float GroveN = 0.50f
					+ 0.30f * FMath::Sin(CX * 1.10e-5f + 1.9f * FMath::Sin(CY * 8.0e-6f) + 0.6f)
					+ 0.25f * FMath::Sin(CY * 1.35e-5f - CX * 6.0e-6f + 2.2f)
					+ 0.16f * FMath::Sin((CX + CY) * 3.0e-5f + 0.4f);
				const bool bGrove = GroveN > 0.52f;
				if (bGrove && RS.FRand() < 0.95f * EdgeFade)
				{
					// 绿洲/谷地树丛：5~10 棵树 + 每棵周围 2~3 丛灌木
					const int32 NTree = RS.RandRange(5, 10);
					for (int32 TI = 0; TI < NTree; ++TI)
					{
						const float RA = RS.FRandRange(0.f, 2.f * PI), RR = RS.FRandRange(900.f, 5200.f);
						const float TX = CX + FMath::Cos(RA) * RR, TY = CY + FMath::Sin(RA) * RR;
						if (TX < GMinX + 1000.f || TX > GMaxX - 1000.f || TY < GMinY + 1000.f || TY > GMaxY - 1000.f) continue;
						if (SinaiH(TX, TY) < 55.f) continue;
						const float Sc = RS.FRandRange(2.6f, 4.6f);
						const float Roll = RS.FRand();
						TArray<FTransform>& Arr = Roll < 0.40f ? XTree1 : (Roll < 0.68f ? XTree2 : (Roll < 0.86f ? XTreeS : XQuiver));
						PutUpright(Arr, Roll < 0.40f ? DefData(TEXT("SM_FH_IslandTree01")) : (Roll < 0.68f ? DefData(TEXT("SM_FH_IslandTree03")) : (Roll < 0.86f ? DefData(TEXT("SM_FH_TreeSmall02")) : DefData(TEXT("SM_FH_QuiverTree01")))), TX, TY, Sc, 0.04f);
						const int32 NShrub = RS.RandRange(1, 2);
						for (int32 SI = 0; SI < NShrub; ++SI)
						{
							const float SA = RS.FRandRange(0.f, 2.f * PI), SR = RS.FRandRange(300.f, 1800.f);
							PutUpright(XBush, DBushD, TX + FMath::Cos(SA) * SR, TY + FMath::Sin(SA) * SR, RS.FRandRange(2.4f, 4.2f), 0.10f);
						}
					}
				}
				else if (!bGrove && RS.FRand() < 0.52f * EdgeFade)
				{
					// 低地零星植被：孤树或 1~2 丛灌木点缀，不抢绿洲团块的主角
					if (RS.FRand() < 0.55f)
					{
						PutUpright(RS.FRand() < 0.6f ? XTreeS : XTree2, DefData(RS.FRand() < 0.6f ? TEXT("SM_FH_TreeSmall02") : TEXT("SM_FH_IslandTree03")), CX, CY, RS.FRandRange(2.2f, 3.8f), 0.04f);
					}
					const int32 NB = RS.RandRange(1, 2);
					for (int32 BI = 0; BI < NB; ++BI)
					{
						PutUpright(XBush, DBushD, CX + RS.FRandRange(-1600.f, 1600.f), CY + RS.FRandRange(-1600.f, 1600.f), RS.FRandRange(2.2f, 4.0f), 0.10f);
					}
				}
				// 低地巨石：少量散点（高地另行加密）
				if (RS.FRand() < 0.16f * EdgeFade && DBoulderD)
				{
					PutRock(XBoulder, DBoulderD, CX + RS.FRandRange(-1800.f, 1800.f), CY + RS.FRandRange(-1800.f, 1800.f), RS.FRandRange(2.2f, 4.4f), RS.FRandRange(0.f, 360.f), 0.18f);
				}
				// 矮山/残丘：60m 以上的低山缓坡也点缀大块岩层露头（Mountainside 大比例剪影），不要让低山只剩沙
				if (DCragD && Z > 5500.f && RS.FRand() < 0.22f * EdgeFade)
				{
					PutRock(XCrag, DCragD, CX + RS.FRandRange(-3200.f, 3200.f), CY + RS.FRandRange(-3200.f, 3200.f), RS.FRandRange(3.0f, 4.8f), RS.FRandRange(0.f, 360.f), 0.20f);
				}
				continue;
			}

			// ── 高海拔山地：大块岩石/崖壁（真正的几何剪影，不再只是平滑土坡），沿陡坡成簇放置 ──
			if (Z > 10000.f && Slope > 0.06f)
			{
				if (DCragD && RS.FRand() < 0.42f * EdgeFade)
				{
					const int32 NC = RS.RandRange(1, 3);
					for (int32 CI = 0; CI < NC; ++CI)
					{
						const float CX2 = CX + RS.FRandRange(-3200.f, 3200.f), CY2 = CY + RS.FRandRange(-3200.f, 3200.f);
						if (SinaiH(CX2, CY2) < 8000.f) continue;
						// 用同一团块方向（随机）做崖面朝向
						PutRock(XCrag, DCragD, CX2, CY2, RS.FRandRange(3.0f, 5.0f), RS.FRandRange(0.f, 360.f), 0.16f);
					}
				}
				if (DCliffD && Z > 16000.f && Slope > 0.08f && Slope < 1.15f && RS.FRand() < 0.22f * EdgeFade)
				{
					// 下坡方向：岩壁本地 +Y 面朝下坡（与 PlaceCliff 的朝向约定一致：yaw = atan2(-Dx, Dy)）
					const float L = FMath::Max(0.05f, FMath::Sqrt(Gx * Gx + Gy * Gy));
					const float Dx = -Gx / L, Dy = -Gy / L;
					const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(-Dx, Dy)) + RS.FRandRange(-18.f, 18.f);
					PutRock(XCliff, DCliffD, CX, CY, RS.FRandRange(2.0f, 3.4f), YawDeg, 0.22f);
				}
				// 山地干谷：少量耐旱树（箭袋树/小树）+ 灌丛，避免高坡只有裸岩
				if (Slope < 0.26f && RS.FRand() < 0.24f * EdgeFade)
				{
					const bool bQ = RS.FRand() < 0.55f;
					PutUpright(bQ ? XQuiver : XTreeS, DefData(bQ ? TEXT("SM_FH_QuiverTree01") : TEXT("SM_FH_TreeSmall02")), CX + RS.FRandRange(-2200.f, 2200.f), CY + RS.FRandRange(-2200.f, 2200.f), RS.FRandRange(2.2f, 3.8f), 0.04f);
				}
				if (RS.FRand() < 0.24f * EdgeFade)
				{
					PutUpright(XBush, DBushD, CX + RS.FRandRange(-2000.f, 2000.f), CY + RS.FRandRange(-2000.f, 2000.f), RS.FRandRange(2.4f, 4.0f), 0.10f);
				}
				continue;
			}
			// 高海拔缓台地/山脊：即使坡度平缓也布大块崖岩（放在平滑 DEM 山顶上做真实岩石剪影）
			if (Z > 12000.f && DCragD && RS.FRand() < 0.30f * EdgeFade)
			{
				const int32 NC = RS.RandRange(1, 2);
				for (int32 CI = 0; CI < NC; ++CI)
				{
					PutRock(XCrag, DCragD, CX + RS.FRandRange(-3600.f, 3600.f), CY + RS.FRandRange(-3600.f, 3600.f), RS.FRandRange(2.8f, 4.8f), RS.FRandRange(0.f, 360.f), 0.24f);
				}
			}

			// ── 中等海拔缓坡/丘陵：稀疏灌木 + 巨石，打破大面积裸沙 ──
			if (Z > 1200.f && RS.FRand() < 0.45f * EdgeFade)
			{
				const int32 NB = RS.RandRange(1, 2);
				for (int32 BI = 0; BI < NB; ++BI)
				{
					PutUpright(XBush, DBushD, CX + RS.FRandRange(-2200.f, 2200.f), CY + RS.FRandRange(-2200.f, 2200.f), RS.FRandRange(2.2f, 3.8f), 0.10f);
				}
				if (DBoulderD && RS.FRand() < 0.35f)
				{
					PutRock(XBoulder, DBoulderD, CX + RS.FRandRange(-1800.f, 1800.f), CY + RS.FRandRange(-1800.f, 1800.f), RS.FRandRange(2.0f, 4.0f), RS.FRandRange(0.f, 360.f), 0.18f);
				}
			}
		}
	}

	auto Flush = [&](UHierarchicalInstancedStaticMeshComponent* H, TArray<FTransform>& Xf)
	{
		if (H && Xf.Num() > 0)
		{
			H->AddInstances(Xf, false, true, false);
			HorizonInstances += Xf.Num();
		}
	};
	Flush(HTree1, XTree1); Flush(HTree2, XTree2); Flush(HTreeS, XTreeS); Flush(HQuiver, XQuiver);
	Flush(HBush, XBush); Flush(HBoulder, XBoulder); Flush(HCrag, XCrag); Flush(HCliff, XCliff);
	HorizonLastMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	UE_LOG(LogTemp, Log, TEXT("[FR-HORIZON] rebuilt around (%.0f,%.0f): inst=%d (trees=%d+%d+%d+%d bushes=%d boulders=%d crags=%d cliffs=%d) %.2fms"),
		FX, FY, HorizonInstances, XTree1.Num(), XTree2.Num(), XTreeS.Num(), XQuiver.Num(), XBush.Num(), XBoulder.Num(), XCrag.Num(), XCliff.Num(), HorizonLastMs);
}

// 函数：FFuelScatterStream::ReleaseAll —— 释放全部近层与远层格子并清空两张表（离开西奈方块或发生传送时调用）──
void AFuelSinaiMap::FFuelScatterStream::ReleaseAll(AFuelSinaiMap* Map)
{
	for (auto& KV : NearCells) ReleaseCell(Map, KV.Value);
	NearCells.Reset();
	for (auto& KV : FarCells) ReleaseCell(Map, KV.Value);
	FarCells.Reset();
	ReleaseHorizon();
}

// =================================================================================================
// AFuelSinaiMap: streamer start-up + per-frame update
// =================================================================================================
// 析构函数：销毁流式散布器状态对象（ScatterStream）──
AFuelSinaiMap::~AFuelSinaiMap()
{
	delete ScatterStream;
	ScatterStream = nullptr;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::InitScatterStream
// 作用：初始化动态散布流（重复调用安全）：new FFuelScatterStream → 命令行参数 -ScatterBudgetMs=（夹 0.25..30ms，默认 4）、
//   -ScatterDensity=（夹 0.1..3，默认 0.5）、-ScatterOff（关闭）→ BuildDefs → InitTunes（P31：加载 ScatterPerAsset.ini，
//   首次写模板并重新解算定义）→ BuildRoadSegs → 打印 [FR-SCATTER] 初始化日志（定义数、路段/桶数、近远格与各级半径、预算、密度）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::InitScatterStream()
{
	if (!Host || ScatterStream) return;
	ScatterStream = new FFuelScatterStream();
	FFuelScatterStream& S = *ScatterStream;
	// ── 命令行：-ScatterBudgetMs= 每帧生成预算（夹 0.25..30，默认 4ms）；-ScatterDensity= 密度倍率（夹 0.1..3，默认 0.5）；-ScatterOff 完全关闭 ──
	FParse::Value(FCommandLine::Get(), TEXT("ScatterBudgetMs="), S.BudgetMs);
	FParse::Value(FCommandLine::Get(), TEXT("ScatterDensity="), S.DensityMul);
	S.BudgetMs = FMath::Clamp(S.BudgetMs, 0.25f, 30.f);
	S.DensityMul = FMath::Clamp(S.DensityMul, 0.1f, 3.f);
	// ── -ScatterOff：关闭动态散布（回归/对比测试用）──
	if (FParse::Param(FCommandLine::Get(), TEXT("ScatterOff"))) S.bEnabled = false;
	S.BuildDefs();
	// ── P31：加载逐 FBX 调参文件（首次运行会写出注释模板）并重新解算全部定义 ──
	S.InitTunes(); // P31: load ScatterPerAsset.ini (writes the commented template on first run) + re-resolve defs
	S.BuildRoadSegs();
	// ── P48 预热：在预取句柄释放前把全部 FH 散布网格 + 每个模型的 MID/贴图提前建好并常驻（FHScatterKeepAlive + MIDCache）──
	//    之前 P47 的低模网格只有几 MB，运行中 AcquireSlot 同步 LoadObject 的卡顿不明显；全精度恢复后单个 Nanite 网格包 20–80MB，
	//    行驶中每次新建槽位都会同步读盘 + FlushAsyncLoading（实测 12s 窗口内几百 ms 级卡顿、slot 累计 3.9s）。
	//    预热后运行期 CreateFHScatterComponent 只做 NewObject / 内存命中，彻底消除流式散布的读盘卡顿。
	{
		TSet<FString> SeenMesh;
		int32 WarmOk = 0;
		for (const FFuelScatterStream::FDefInfo& DI : S.Defs)
		{
			if (!DI.D || !DI.D->Mesh) continue;
			const FString MeshName(DI.D->Mesh);
			if (SeenMesh.Contains(MeshName)) continue;
			SeenMesh.Add(MeshName);
			if (UHierarchicalInstancedStaticMeshComponent* Warm = CreateFHScatterComponent(DI.D->Mesh, DI.D->TexCount, DI.D->bFoliage, DI.D->CullCm, false, DI.D->TexBase))
			{
				// 网格引用钉在 Map 上；MID/贴图由 MIDCache 持有；临时 HISM 组件销毁即可
				FHScatterKeepAlive.AddUnique(Warm->GetStaticMesh());
				SinaiISMs.Remove(Warm);
				Warm->DestroyComponent();
				++WarmOk;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P48 prewarm: %d/%d FH scatter assets pinned (meshes=%d)"), WarmOk, SeenMesh.Num(), FHScatterKeepAlive.Num());
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P24 stream init: defs=%d roadSegs=%d roadBuckets=%d nearCell=%.0fm (L0<=%.0fm, load<=%.0fm, keep<=%.0fm) farCell=%.0fm (load<=%.0fm) budget=%.1fms density=%.2f enabled=%d"),
		S.Defs.Num(), S.RoadSegs.Num(), S.RoadBucket.Num(), GCellNear * 0.01f, GNearL0 * 0.01f, GNearLoad * 0.01f, GNearKeep * 0.01f, GCellFar * 0.01f, GFarLoad * 0.01f, S.BudgetMs, S.DensityMul, S.bEnabled ? 1 : 0);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateScatterStream
// 作用：动态散布的每帧驱动（由 AFuelSinaiMap::Tick 调用）。完整步骤见文件头“核心流程”最后一段；要点：
//   1) 实时重载 ScatterPerAsset.ini；仅当相机在（外扩 200m 的）西奈方块内才流式，否则释放全部并复位 bEverUpdated；
//   2) 首次/大跳变（>140m）/调参热重载 → bTeleport：清空全部格子，并在同一帧同步重建整个可见气泡（P55）；
//   3) 速度感知：平滑焦点速度（上限 90m/s）→ 放大 EffNearL0/EffNearLoad(+0..180m)/EffFarLoad(+0..900m) 等有效半径，
//      远层用 FarFocus = 焦点 + 速度×2.5s 作为前瞻焦点（300km/h 时约 208m 前）；
//   4) 按保留半径（带滞后）卸载过期的近层/远层格；传送时全部释放；
//   5) 收集需生成/升级的格子（近层：缺失→按最近距离定 L0/L1；已有 L1 且距离≤EffNearL0 → 升级 L0；远层：缺失）
//      按距离升序排序；
//   6) 生成（P55）：传送/首次同步帧内把整个可见气泡生成完（先近层 EffNearLoad 内全部格、再远层 EffFarLoad 内全部格，
//      各按距离由近到远；墙钟上限：本局首次 0.60s、其余传送 0.25s），之后 GCatchUpFrames 帧预算 ×2 追赶外圈；
//      非传送帧：ForceR = clamp(5.5m+0.5×速度, ≤140m) 内同帧生成（每帧最多 3 个同步格防卡顿），其余在 BudgetMs 预算内
//      逐格生成（GenOne：L1→L0 走就地追加，其余重建/新建）；P55 起 L1 保留 100% 显眼物件（植物/岩石池/巨石），
//      L1→L0 升级只追加草与杂物；
//   7) 统计日志：传送或每 2s 打印一次 [FR-SCATTER] P24 stream 统计（格数、L0/L1、活实例、HISM 槽、碾压/碰撞数、生成/释放、
//      平均单格耗时、跳变距离、预算、密度、槽创建与 AddInstances 累计耗时）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateScatterStream(float Dt)
{
	if (!ScatterStream || !Host) return;
	FFuelScatterStream& S = *ScatterStream;
	if (!S.bEnabled) return;

	// P31: live reload of ScatterPerAsset.ini — when the file's timestamp changes, re-resolve every FBX's
	// size / density / placement mode and flag the live cells for a rebuild around the camera.
	// ── P31：检查调参文件时间戳（每 0.5s 一次），变化则重读并标记重建镜头周围的活格 ──
	S.RefreshTunesIfChanged(false);

	const FVector Focus = Host->LastCamPos;
	const float FX = Focus.X, FY = Focus.Y;
	// Only the Sinai square is streamed (the map also ticks while the player is on the Prime map).
	// ── 只有相机位于（外扩 200m）的西奈方块内才流式；玩家在 Prime Ridge 地图时本 Actor 仍 Tick，此时直接释放全部并返回 ──
	const bool bInSinai = FX > GMinX - 20000.f && FX < GMaxX + 20000.f && FY > GMinY - 20000.f && FY < GMaxY + 20000.f;
	if (!bInSinai)
	{
		if (S.NearCells.Num() > 0 || S.FarCells.Num() > 0) S.ReleaseAll(this);
		S.bEverUpdated = false;
		return;
	}

	if (!S.bEverUpdated) { S.bEverUpdated = true; S.bForceSync = true; S.LastFocus = Focus; S.FocusVel = FVector::ZeroVector; }
	const float JumpCm = FVector2D(FX - S.LastFocus.X, FY - S.LastFocus.Y).Size();
	// ── 传送判定：强制同步标记，或单帧焦点跳变 >140m ──
	const bool bTeleport = S.bForceSync || JumpCm > GTeleportCm;
	// P26: speed-aware preload — smoothed camera velocity drives every radius so the cells ahead of the car are
	// already built (the near layer reaches 18-27 m further and the far silhouettes 70-115 m further at top speed).
	if (Dt > 1e-4f)
	{
		if (bTeleport) S.FocusVel = FVector::ZeroVector;
		else
		{
			const FVector Inst((Focus.X - S.LastFocus.X) / Dt, (Focus.Y - S.LastFocus.Y) / Dt, 0.f);
			// ── P26 速度感知：相机速度指数平滑（上限 90m/s），传送时清零 ──
			S.FocusVel = FMath::Lerp(S.FocusVel, Inst.GetClampedToMaxSize(GMaxSpeedCm), FMath::Clamp(Dt * 6.f, 0.f, 1.f));
		}
	}
	const float Spd = S.FocusVel.Size2D();
	S.EffNearL0 = GNearL0 + FMath::Clamp(Spd * 0.30f, 0.f, 9000.f);
	S.EffNearL0Keep = GNearL0Keep + FMath::Clamp(Spd * 0.30f, 0.f, 9000.f);
	// ── 有效半径 = 基础半径 + 速度附加：近层 L0 +0..90m、加载半径 +0..180m（保留半径再 +100m）；远层加载半径 +0..900m（保留再 +140m）──
	S.EffNearLoad = GNearLoad + FMath::Clamp(Spd * 0.65f, 0.f, 18000.f);
	S.EffNearKeep = S.EffNearLoad + 10000.f;
	S.EffFarLoad = GFarLoad + FMath::Clamp(Spd * 5.0f, 0.f, 90000.f);
	S.EffFarKeep = S.EffFarLoad + 14000.f;
	// ── 远层前瞻焦点 = 当前焦点 + 速度×2.5s（300km/h 时约 208m 前方）──
	S.FarFocus = Focus + S.FocusVel * 2.5f; // look-ahead point for the far layer (up to ~220 m ahead at 300 km/h)
	S.LastFocus = Focus;
	S.bForceSync = false;

	const double TFrame0 = FPlatformTime::Seconds();
	int32 Released = 0, Generated = 0;

	if (bTeleport)
	{
		// ── 传送：先释放全部活格（统计到下帧日志的 Released），随后同帧同步重建──
		Released = S.NearCells.Num() + S.FarCells.Num();
		S.ReleaseAll(this);
	}
	else
	{
		// ---- 1) unload stale near / far cells (hysteresis radius) --------------------------------------------
		for (auto It = S.NearCells.CreateIterator(); It; ++It)
		{
			// ── 1) 卸载：近层格到相机距离 > EffNearKeep、远层格到 FarFocus 距离 > EffFarKeep 的格子回收并移除（滞后半径防抖）──
			if (DistToCellBox(FX, FY, It.Key().CX, It.Key().CY, GCellNear) > S.EffNearKeep)
			{
				S.ReleaseCell(this, It.Value());
				It.RemoveCurrent();
				++Released;
			}
		}
		for (auto It = S.FarCells.CreateIterator(); It; ++It)
		{
			if (DistToCellBox(S.FarFocus.X, S.FarFocus.Y, It.Key().CX, It.Key().CY, GCellFar) > S.EffFarKeep)
			{
				S.ReleaseCell(this, It.Value());
				It.RemoveCurrent();
				++Released;
			}
		}
	}

	// ---- 2) gather wanted cells (missing + needing a tier change), nearest first ------------------------------
	// ── 2) 需求表 FNeed：待生成的格子（距离、格坐标、目标层级、近/远）；近层扫描 EffNearKeep 范围内所有格，列出缺失格与 L1→L0 升级格；远层扫描 FarFocus 的 EffFarLoad 范围；按距离升序排序（先近后远）──
	struct FNeed { float Dist; int32 CX, CY; uint8 Tier; bool bNear; };
	TArray<FNeed> Need;
	{
		const int32 CX0 = FMath::FloorToInt((FX - S.EffNearKeep) / GCellNear), CX1 = FMath::FloorToInt((FX + S.EffNearKeep) / GCellNear);
		const int32 CY0 = FMath::FloorToInt((FY - S.EffNearKeep) / GCellNear), CY1 = FMath::FloorToInt((FY + S.EffNearKeep) / GCellNear);
		for (int32 CY = CY0; CY <= CY1; ++CY)
		{
			for (int32 CX = CX0; CX <= CX1; ++CX)
			{
				const float D = DistToCellBox(FX, FY, CX, CY, GCellNear);
				if (D > S.EffNearKeep) continue;
				const FFuelScatterStream::FCellKey Key{ CX, CY };
				const FFuelScatterStream::FCell* Existing = S.NearCells.Find(Key);
				if (!Existing)
				{
					if (D <= S.EffNearLoad) Need.Add({ D, CX, CY, (uint8)(D <= S.EffNearL0 ? TierNearL0 : TierNearL1), true });
				}
				else
				{
					// P28 pop-in fix: an L1 cell upgrades to L0 IN PLACE (append-only, see GenOne) and L0 cells are never
					// downgraded again (they simply unload at EffNearKeep) — a cell is therefore never rebuilt in view.
					// ── P28 pop-in 修复：L1 格进入 L0 半径时排队“就地追加升级”为 L0；L0 格永不降级（只在超出 EffNearKeep 时卸载），因此视野内不会重建闪烁 ──
					if (Existing->Tier == TierNearL1 && D <= S.EffNearL0) Need.Add({ D, CX, CY, (uint8)TierNearL0, true });
				}
			}
		}
		const float FFX = S.FarFocus.X, FFY = S.FarFocus.Y;
		const int32 FX0 = FMath::FloorToInt((FFX - S.EffFarKeep) / GCellFar), FX1 = FMath::FloorToInt((FFX + S.EffFarKeep) / GCellFar);
		const int32 FY0 = FMath::FloorToInt((FFY - S.EffFarKeep) / GCellFar), FY1 = FMath::FloorToInt((FFY + S.EffFarKeep) / GCellFar);
		for (int32 CY = FY0; CY <= FY1; ++CY)
		{
			for (int32 CX = FX0; CX <= FX1; ++CX)
			{
				const float D = DistToCellBox(FFX, FFY, CX, CY, GCellFar);
				if (D > S.EffFarLoad) continue;
				const FFuelScatterStream::FCellKey Key{ CX, CY };
				if (!S.FarCells.Contains(Key)) Need.Add({ D, CX, CY, (uint8)TierFar, false });
			}
		}
		// ── 距离升序：优先保证离相机最近的格子 ──
		Need.Sort([](const FNeed& A, const FNeed& B) { return A.Dist < B.Dist; });
	}

	// ---- 3) generate ------------------------------------------------------------------------------------------
	// ── GenOne：生成一个需求格——已有 L1 近格升级 L0 → GenerateCell(bAppend=true)；其他已有格先 ReleaseCell 再重建；缺失格新建条目后生成；累计 Generated ──
	auto GenOne = [&](const FNeed& N)
	{
		TMap<FFuelScatterStream::FCellKey, FFuelScatterStream::FCell>& MapRef = N.bNear ? S.NearCells : S.FarCells;
		const FFuelScatterStream::FCellKey Key{ N.CX, N.CY };
		if (FFuelScatterStream::FCell* Old = MapRef.Find(Key))
		{
			// P28: L1 -> L0 is an in-place APPEND of the missing candidates (the old rebuild cleared the slot first,
			// which is what made scenery pop in ahead of the car).  Anything else is a fresh build.
			// ── P28：L1→L0 就地追加缺失候选（旧逻辑会先清空槽再重建，正是物件在车前突然出现的原因）──
			if (N.bNear && Old->Tier == TierNearL1 && N.Tier == TierNearL0)
			{
				// P55 diagnostics: remember where L1 -> L0 upgrades happen (distance to camera when the fill-in is appended)
				S.UpgradesSinceLog++;
				S.UpMinDistCm = FMath::Min(S.UpMinDistCm, N.Dist);
				S.UpMaxDistCm = FMath::Max(S.UpMaxDistCm, N.Dist);
				S.GenerateCell(this, *Old, N.CX, N.CY, true, TierNearL0, true);
			}
			else
			{
				S.ReleaseCell(this, *Old);
				S.GenerateCell(this, *Old, N.CX, N.CY, N.bNear, N.Tier, false);
			}
		}
		else
		{
			FFuelScatterStream::FCell& NewCell = MapRef.Add(Key);
			S.GenerateCell(this, NewCell, N.CX, N.CY, N.bNear, N.Tier, false);
		}
		++Generated;
	};
	// P55 (user: "继续修复视野内物件突然出现的问题"): teleport / first sync rebuilds the WHOLE visible bubble in this
	// single frame.  The old code only force-generated a 150 m ring (at most 3 cells per frame) and left everything
	// else to the 4 ms budget (0.5-1 cell per frame at 4-8 ms per cell) — after a race start / teleport the near
	// layer took 5-10 s to appear, cluster after cluster popping in inside the view.  Now every missing near cell
	// inside EffNearLoad and every missing far cell inside EffFarLoad is generated here (near first, then far,
	// nearest first), bounded by a wall-clock cap; the first sync of a session gets a longer cap because the HISM
	// slot pool is still cold.  Any remainder is caught up over the next GCatchUpFrames frames with a doubled budget.
	// ── P55 传送/首次同步：在这一帧把整个可见气泡生成完（先近层全部、再远层全部，均按距离由近到远），用墙钟上限兜底；
	//    本局首次同步（HISM 槽池还是空的）上限放宽到 0.60s，其余传送 0.25s；没同步完的由后续 GCatchUpFrames 帧以 ×2 预算追赶 ──
	// P76-3：本帧散布流式的硬时间预算与单格平均耗时预估（用于“起下一格之前”先判断剩余预算能否吸收大半格）
	const double BudgetSec = (double)S.BudgetMs * 0.001;
	const double AvgCellSec = S.CellsGen > 0 ? (S.AccumGenSec / S.CellsGen) : 0.0;
	int32 FirstBudget = 0;
	if (bTeleport)
	{
		const double SyncT0 = FPlatformTime::Seconds();
		const double SyncCap = (S.CellsGen == 0) ? (double)GFirstSyncSec : (double)GTeleportSyncSec;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const bool bNearPass = (Pass == 0);
			for (int32 I = 0; I < Need.Num(); ++I)
			{
				if (Need[I].bNear != bNearPass) continue;
				GenOne(Need[I]);
				if (FPlatformTime::Seconds() - SyncT0 >= SyncCap) break;
			}
			if (FPlatformTime::Seconds() - SyncT0 >= SyncCap) break;
		}
		S.CatchUpFrames = GCatchUpFrames;
		FirstBudget = Need.Num();
	}
	else
	{
		// P26: view guarantee — every cell inside the guaranteed view radius (5.5 m + 0.5 x speed, up to 140 m) is
		// generated in the same frame, so nothing pops in right ahead of the camera.
		// P76-3：同步格上限 3→2，并在生成 1 格后按墙钟提前收手——同步格也计入 4ms 硬预算，削掉多格同帧的 CPU 尖峰。
		//   最靠近相机的那 1 格始终生成（视野保证不破），后续格仅在已用时间 < 预算×0.75 时才生成。
		const float ForceR = FMath::Clamp(5500.f + Spd * 0.50f, 5500.f, 14000.f);
		int32 SyncGen = 0;
		constexpr int32 MaxSyncCells = 2;
		for (; FirstBudget < Need.Num(); ++FirstBudget)
		{
			if (Need[FirstBudget].Dist > ForceR) break;
			if (SyncGen >= MaxSyncCells) break;
			if (SyncGen >= 1 && (FPlatformTime::Seconds() - TFrame0) >= BudgetSec * 0.75) break;
			GenOne(Need[FirstBudget]);
			++SyncGen;
		}
	}
	// ── 时间预算：从帧起点累计到 BudgetMs 后停止生成，余下留到后续帧（传送后的追赶帧预算 ×2）──
	double BudgetEffSec = BudgetSec;
	if (!bTeleport && S.CatchUpFrames > 0)
	{
		--S.CatchUpFrames;
		BudgetEffSec *= 2.0;
	}
	for (int32 I = FirstBudget; I < Need.Num(); ++I)
	{
		const double Elapsed = FPlatformTime::Seconds() - TFrame0;
		if (Elapsed >= BudgetEffSec) break;
		// P76-3：起新格前按历史平均单格耗时预留 75% 的余量，避免“4ms 检查通过 → 再跑一个 3ms 格”的越界尖峰
		if (AvgCellSec > 0.0 && Elapsed + AvgCellSec * 0.75 >= BudgetEffSec) break;
		GenOne(Need[I]);
	}

	// ---- 3.5) P97 超远景装饰层：焦点跨越 1.2km 粗瓦片或传送时重建一次（覆盖 1.35~5.0km 远环）----------------
	{
		const int32 HTX = FMath::FloorToInt(FX / 120000.f), HTY = FMath::FloorToInt(FY / 120000.f);
		if (bTeleport || S.HorizonTileX != HTX || S.HorizonTileY != HTY || S.HorizonComps.Num() == 0)
		{
			S.HorizonTileX = HTX;
			S.HorizonTileY = HTY;
			S.RebuildHorizon(this, Focus);
		}
	}

	// ---- 4) stats: once per second (or on teleport / first sync) ------------------------------------------------
	const double Now = FPlatformTime::Seconds();
	// ── 4) 统计：传送时或每 2s 打印一次 [FR-SCATTER] P24 stream 日志，汇总格数/层级/实例/HISM 槽/碾压批/碰撞/耗时等 ──
	const bool bLog = bTeleport || (Now - S.LastLogTime >= 2.0);
	if (bLog)
	{
		S.LastLogTime = Now;
		int32 NL0 = 0, NL1 = 0, NFar = 0;
		for (const auto& KV : S.NearCells) { if (KV.Value.Tier == TierNearL0) ++NL0; else ++NL1; }
		NFar = S.FarCells.Num();
		int32 SlotsUsed = 0;
		for (const FFuelScatterStream::FSlot& Sl : S.Slots) if (Sl.bInUse) ++SlotsUsed;
		const double AvgMs = S.CellsGen > 0 ? (S.AccumGenSec * 1000.0 / S.CellsGen) : 0.0;
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P24 stream: near=%d (L0=%d L1=%d) far=%d liveInst=%d HISM=%d/%d crush=%d dynCol=%d gen=%d thisFrame=%d (incl. %d sync) released=%d avgCell=%.2fms | jump=%.0fm budget=%.1fms density=%.2f | slot=%.1fs/%d add=%.1fs"),
			NL0 + NL1, NL0, NL1, NFar, S.LiveInstances, SlotsUsed, S.Slots.Num(), Host->GetCrushableCount(), Host->GetColliderCount(), S.CellsGen, Generated, bTeleport ? Generated : 0, Released, AvgMs, JumpCm * 0.01f, S.BudgetMs, S.DensityMul,
			S.AccumSlotSec, S.NumNewSlots, S.AccumAddSec);
		// ── P55 诊断行：单格生成耗时分项（探测/候选/Place/提交，ms 每格）、每格实例数、本段 L1→L0 升级次数与距相机距离 ──
		const double PC = (double)FMath::Max<int64>(1, S.ProfCells);
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P55 prof: cells=%d probe=%.2f segs=%.0f cand=%.2f place=%.2f (calls=%.0f ok=%.0f) commit=%.2f ms/cell | inst/cell=%.0f | upgrades=%d dist=%.0f..%.0fm"),
			(int32)S.ProfCells, S.ProfProbeSec * 1000.0 / PC, (double)S.ProfSegs / PC, S.ProfCandSec * 1000.0 / PC, S.ProfPlaceSec * 1000.0 / PC,
			(double)S.ProfPlaceCalls / PC, (double)S.ProfPlaceOk / PC, S.ProfCommitSec * 1000.0 / PC, (double)S.ProfAddedInst / PC,
			S.UpgradesSinceLog, S.UpMinDistCm > 1e8f ? 0.f : S.UpMinDistCm * 0.01f, S.UpMaxDistCm * 0.01f);
		S.ProfProbeSec = S.ProfCandSec = S.ProfPlaceSec = S.ProfCommitSec = 0.0;
		S.ProfCells = S.ProfSegs = S.ProfPlaceCalls = S.ProfPlaceOk = S.ProfAddedInst = 0;
		S.UpgradesSinceLog = 0; S.UpMinDistCm = 1e9f; S.UpMaxDistCm = 0.f;
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P88 cliffs: placed=%d tries=%d (mountain=%d coastal=%d)"), S.CliffPlaced, S.CliffTries, S.IdCliffMountain, S.IdCliffCoast);
	}
}