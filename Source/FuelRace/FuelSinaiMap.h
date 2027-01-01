// ============================================================================
// 文件：FuelSinaiMap.h
// 所属模块：西奈地图（SinaiMap，Event 0 沙漠拉力地图容器）
// 文件职责：
//   定义 AFuelSinaiMap —— 西奈 40km 沙漠拉力地图专属 Actor，持有该地图的全部组件与构建器：
//   - 地形：2049² 顶点的西奈地形拆成 4×4 个 ProceduralMesh 分块（便于视锥/阴影裁剪），
//     ±100m 走廊细化网格（最细 2.5m 贴合高度场，遮盖 19.5m 基础三角形），远景地平线陆地，红海海面；
//   - 道路/地表：10 赛段道路带（P11 起 bRoadRibbonEnabled=false 暂弃用贴图带，资源与代码保留可一键恢复）、
//     地表叠加层 OverlayMesh、实时车辙 TireTrackMesh、P22 程序化路线印痕 RutsMesh、P28 枯枝红丝带 RibbonMesh；
//   - 装饰与散布：SinaiISMs（门架、看台、护栏、旗帜、沙丘标记、帐篷、棕榈、巨石、崖壁、扫描岩石、城市街区、
//     赞助商广告牌等实例化批次）；P2/P3 Verlet 布料旗帜 ClothMesh；P11/P24 PolyForge 沙漠散布（HISM 组件由
//     CreateFHScatterComponent 创建，实例由 ScatterStream 运行时流式增删）；
//   - 工具：SpawnISM / SpawnTexturedISM / SpawnPropISM / MakeSurfaceMID 材质与实例化组件工厂；
//   - 开发用 QA 网格（仅非 Shipping）：BuildDevGrid / UpdateDevGridLabels（A1..S20 标签 LOD）。
//   AFuelWorld 仅提供共享服务（道具工厂、碰撞注册表、光照/天气/沙暴、粒子），本类通过 friend 访问其内部接口。
// 说明：FFuelSinaiRouteSampler 按“赛段 + 段内里程(米)”对西奈某赛事的拉力路线进行采样（取中心线点/方向/横向偏移并贴合地形）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "ProceduralMeshComponent.h"
#include "FuelSinaiMap.generated.h"

class AFuelWorld;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTextRenderComponent;
class UTexture;
class UStaticMesh;

/** Samples one Sinai event's rally ribbon (open route) by stage and metres travelled into that stage. */
// ============================================================================
// FFuelSinaiRouteSampler —— 西奈赛事路线采样器（按赛段 + 段内米数定位世界坐标）
//   保存赛事索引 EventIdx、赛段数 NumStages（最多 10）、各赛段起终点对应的路线采样下标 GateSample[0..NumStages]。
// ============================================================================
struct FUELRACE_API FFuelSinaiRouteSampler
{
	const FTrackData* T = nullptr;
	int32 EventIdx = 0;
	int32 NumStages = FuelConst::SinaiStageCount;
	int32 GateSample[FuelConst::SinaiStageCount + 1]; // sample index of the stage start / finish boundaries

	// 初始化采样器：InEventIdx <0 时取当前激活赛事，非西奈赛事回退 Event 0；按各赛段门位（GateControl）换算起终点采样下标
	void Init(int32 InEventIdx = -1);
	// 第 Stage 赛段起点的全程累计里程（米）
	float StageStartDist(int32 Stage) const;
	// 第 Stage 赛段长度（米）= 终点累计里程 - 起点累计里程（最小 0）
	float StageLen(int32 Stage) const;
	// World cm on the centreline (or LateralM to the right) at AtM metres into Stage; snaps Z to the carved terrain.
	// 取第 Stage 赛段段内 AtM 米处的世界坐标（cm）：中心线线性插值 + 右侧横向偏移 LateralM（米），Z 贴合雕刻地形；OutDir 可选输出水平切向
	FVector PosAt(int32 Stage, float AtM, FVector* OutDir = nullptr, float LateralM = 0.f) const;
};

/**
 * Sinai desert rally map (Event 0) — owns every map-specific asset and builder:
 *   - 1024^2 vertex terrain split into 4x4 chunks, Red Sea surface, 10-stage road ribbon and ground overlays
 *   - live tyre tracks laid onto the road ribbon, dev-only QA grid matrix (A1..S20 cells + labels)
 *   - every Sinai bridge/gantry, grandstand, barrier, flag row, dune marker, lamp, tent, palm, boulder, cliff,
 *     Poly Haven scanned rock, Sharm El-Sheikh city block and sponsor hoarding (instanced batches)
 * AFuelWorld only provides shared services (prop factory, scene-collider registry, lighting/weather/sandstorm).
 */
UCLASS()
// ============================================================================
// AFuelSinaiMap —— 西奈沙漠拉力地图（Event 0）专属 Actor（完整职责见文件头注释）
//   由 AFuelWorld 在分步构建的第 0 步生成、第 4..9 步依次驱动各子构建器；本 Actor 自己的 Tick 负责车辙、
//   布料旗帜、枯枝红丝带、QA 标签 LOD 以及 P24 流式散布的生成/重分级/卸载。
// ============================================================================
class FUELRACE_API AFuelSinaiMap : public AActor
{
	GENERATED_BODY()

public:
	AFuelSinaiMap();
	virtual ~AFuelSinaiMap();
	// 构造函数（AFuelSinaiMap）：创建场景根与全部 ProceduralMesh 子组件（道路带、车辙环、印痕、海面、地表叠加、红丝带、非 Shipping 的 QA 网格），均关闭碰撞；析构函数释放流式散布状态
	// Tick：地图每帧更新（实时车辙、布料旗帜、红丝带、QA 标签 LOD、流式散布）
	virtual void Tick(float DeltaSeconds) override;
	// P71-B 清场：退出赛事/销毁场景时清空 tile 队列与缓存、复位 MPC 下沉标量与物理高度矩形，保证新世界从头激活
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	// QA：在指定地面点直接放置一株真实风滚草（Grab3D CC0 模型近景验收用）
	void QaSpawnTumbleweedAt(const FVector& GroundPos, float RadiusCm);
	// P92 QA：以与流式散布完全相同的 CreateFHScatterComponent（母材质/MID/AlbedoGain/投影/裁剪装配）在指定点放一件 SM_FH_* 模型，用于近景验收新生态物种
	bool QaSpawnFH(const TCHAR* MeshName, int32 TexCount, bool bFoliage, const FVector& Loc, float YawDeg, float Scale);

	/** Builds the whole map. Host must be the AFuelWorld that owns this map (shared prop / collider services). */
	// 一次性同步构建整张西奈地图（旧路径/自动化用）：地形 → 走廊 → 远景 → 海 → 道路 → 叠加层 → 摆件 → 装饰；-BuildDevGrid 时再建 QA 网格
	void Build(AFuelWorld* InHost);

	// World-cm point on the stage centreline at Fraction (0..1) of that stage's length, on the carved terrain.
	// 当前激活赛事第 Stage 赛段长度 Fraction（0..1）处的世界坐标（cm，贴合地形）
	FVector StagePointCm(int32 Stage, float Fraction, FVector* OutDir = nullptr) const;
	// Length of sampler stage K (ctrl GateControl[K-1] -> GateControl[K]); stage 0 = SS1 ... stage 9 = SS10. Metres.
	// 当前激活赛事第 Stage 赛段的长度（米）
	float StageLengthM(int32 Stage) const;

	/**
	 * Road ribbon visibility (route view: Event 0 or the free-roam / menu backdrop show it). Also clears tyre tracks when hidden.
	 * P11: the road texture ribbon is retired for now (bRoadRibbonEnabled = false): stages drive on the terrain material itself,
	 * RoadMesh stays empty and the RM assets / BuildRoadForEvent code are kept for an easy re-enable.
	 */
	// P11：道路贴图带暂时弃用（false）：赛段直接行驶在地形材质上，RoadMesh 为空；RM 资源与 BuildRoadForEvent 代码保留以便随时恢复
	static constexpr bool bRoadRibbonEnabled = false;
	// P28 dead-trunk roadside markers: red ribbon strip grid (3 x 13 vertices, single knotted pin vertex)
	// P28 枯枝红丝带网格尺寸：横向 2 段 × 纵向 12 段（3×13 顶点，顶部单排为打结固定点）
	static constexpr int32 RibNX = 2;
	static constexpr int32 RibNY = 12;
	static constexpr int32 RibVerts = (RibNX + 1) * (RibNY + 1);
	// 路线视图显隐：道路带（P11 后恒隐藏）、程序化印痕 RutsMesh、红丝带 RibbonMesh 与标记枯枝 MarkerStickISM 同显同隐；隐藏时清空实时车辙
	void SetRoadVisible(bool bVisible);
	// 为指定赛事构建道路带网格（P11 后 bRoadRibbonEnabled=false，内部直接清空）；BuildCorridorMeshForEvent 为指定赛事构建 ±100m 走廊细化网格
	void BuildRoadForEvent(int32 EvIdx);
	void BuildCorridorMeshForEvent(int32 EvIdx);
	/** Dev-only QA grid matrix (100 m cells A1..S20) visibility toggle; no-op in Shipping builds. */
	// 开发用 QA 网格显示开关（首次显示时懒构建；并同步显隐全部 A1..S20 文本标签）
	void SetDevGridVisible(bool bVisible);
	bool IsDevGridVisible() const { return bDevGridVisible; }
	// P91 QA/诊断：已生成的绿洲水池世界坐标（cm；XYZ=水面中心）。仅用于 QA 传送到池边截图与日志核对。
	TArray<FVector> OasisPonds;

protected:
	friend class AFuelWorld; // P5 staged build: AFuelWorld::RunBuildStep drives the sub-builders one step per frame
	// ──【组件】场景根；地形 4×4 分块；道路走廊细化网格分块（视锥/阴影裁剪可丢掉约一半地形）──
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	// 4x4 terrain chunk components so frustum / shadow culling can drop ~half of the 1024^2-vertex terrain per view.
	// 地形：2049² 顶点基础地形拆成 4×4 个 ProceduralMesh 分块（每块约 512² 顶点）
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> TerrainChunks;
	// <=2.5 m detail mesh within +-100 m of every stage (2.5 m along the route, 2.5 m lateral near the road,
	// coarser out to 100 m). Rides the exact height field; hides the 19.5 m base terrain triangles near play.
	// 走廊细化网格：每个赛段 ±100m 范围内 ≤2.5m 精度（沿路线 2.5m、近路横向 2.5m，向外 100m 变粗），贴合精确高度场，遮挡近处的 19.5m 基础三角形
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> CorridorChunks;
	// 红海海面网格
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SeaMesh;
	// Non-playable low-detail desert skirt from the 40 km edge out to the horizon (hides the square map boundary).
	// 从 40km 地图边缘延伸到地平线的不可游玩低精度沙漠裙边（遮住方形地图边界）
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> HorizonLandMesh;
	// 地表叠加层网格（贴花式地表细节/盐碱过渡等）
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> OverlayMesh;
	// 道路带网格（P11 起暂不启用贴图带，保持为空）
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RoadMesh;
	// Live tyre tracks laid onto the road ribbon behind the player's wheels (ring buffer of quads).
	// 实时车辙网格：玩家车轮后方铺在路面上的环形缓冲四边形带
	// P96c：车辙/丝带网格拆分 PMC Section 的组数（每帧只上传被写入/激活的 Section）
	int32 TireTrackSections = 0;
	int32 RibbonSections = 0;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TireTrackMesh;
	// P22: ~10 procedural route ruts (印痕) per event: weaving wheel scars that guide the racing line.
	// P22 程序化路线印痕网格：每个赛事约 10 条交错弯曲的轮胎疤痕，引导赛车线
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RutsMesh;
	// ── P96：路线印痕改为按 ~510m 分段拆到独立 UProceduralMeshComponent 池（每组件单 section，独立包围盒 + 1.5km 距离裁剪）──
	// 旧实现全部印痕分段共用一个组件：组件包围盒 = 整条 58km 赛道，视锥/距离裁剪永远命中，661 个分段 1.9M 三角形每帧光栅化。
	// RutsMesh 保留为空组件，继续充当路线视图显隐的开关（FuelSinaiOverlay 读取其 IsVisible）。
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> RutsChunkComps;
	// P96b：分块组件复用计数（本次构建用到 RutsChunkComps[0..RutsChunkUsed)）+ 已构建赛事（同一赛事重复 BuildRouteRuts 直接跳过）
	int32 RutsChunkUsed = 0;
	int32 RutsBuiltEvent = INDEX_NONE;
	// 路线印痕母材质（RouteRutsMaster）
	UPROPERTY() TObjectPtr<UMaterialInterface> RouteRutsMaster;
	// ── P68-6 可变形地表车辙（真实地形修改）：0.5m 格 113×113 顶点局部地表网格 + 高度偏移场 ──
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RutDeformMesh;
	// ── P71 高精度地形流式 tile 网格：跟随玩家/相机的 4097² 细网格局部地表（9.765625m 格距），
	//    ±2.5km 覆盖区按 32 细格（33×33 顶点，312.5m 见方）分 tile 流式增删；外圈 8 格（≈78.1m）平滑羽化回
	//    19.5m 粗基底；材质 M_SinaiTerrain；下沉矩形由 MPC_FuelWind 的补丁标量驱动 ──
	// P82-2：每个 tile 独立 UProceduralMeshComponent（从 NearTileComps 池复用），包围盒仅 312.5m 见方，
	//   引擎可按组件做视锥/遮挡剔除；旧单组件 5km 包围盒导致相机前方/后方 277 个 section 全部提交。
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> NearTileComps;
	// P71 下沉参数集合（复用 MPC_FuelWind：地形 2/2 MPC 占用，无法再挂第三个集合）及其实例
	UPROPERTY() TObjectPtr<class UMaterialParameterCollection> NearPatchMPC;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollectionInstance> NearPatchMPCInst;
	// P71 tile 状态：key = (TX<<16)|TY，CompIndex 为 NearTileComps 中的组件槽位
	struct FTerrainTileState
	{
		int32 CompIndex = -1;
		int32 TX = 0;
		int32 TY = 0;
		bool bActive = false;
	};
	// 注：纯 C++ 状态表（无 UPROPERTY 反射，避免内嵌非 USTRUCT 进入 GC 跟踪；UObject 引用由独立 UPROPERTY 成员持有）
	TMap<uint32, FTerrainTileState> Tiles;
	// 回收的组件槽位复用栈；bNearTerrainVisible 保存当前 P71 细面整体可见状态
	TArray<int32> FreeTileComps;
	bool bNearTerrainVisible = false;
	// 当前流式窗口中心（细网格节点对齐，世界 cm）与细网格节点下标；<0 表示尚未激活
	FVector2D TileCenter = FVector2D(1e9f, 1e9f);
	int32 CenterNodeI = -1;
	int32 CenterNodeJ = -1;
	// 内圈 tile 是否就绪（就绪后才启用物理细高度矩形与 MPC 下沉，避免“已挖空但细面未就绪”的空洞帧）
	bool bSinkEnabled = false;
	// 待建 tile 队列（按距中心由近到远排序）
	TArray<uint32> TileQueue;
	// tile 材质 MID（NearPatchMask=1），全组件各 section 共用；是否已挂到组件
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TileTerrainMID;
	bool bTileMatReady = false;
	// 变形地表 MID（M_SinaiGroundBlend + T_PH_DuneSand 混合沙贴图，顶点 Alpha 控制只在车辙处显现）
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RutDeformMID;
	// 车辙高度偏移场：键 = (ix<<32)|iy（0.5m 单元），值 = 相对原地表高度偏移 cm（负=压出轮沟，正=挤起沙唇）
	TMap<uint64, float> RutDeltaCm;
	// 上一帧四轮接地点（cm）与有效标记
	FVector RutPrevWheel[4] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
	bool bRutPrevValid[4] = { false, false, false, false };
	// 当前变形地表窗口中心（cm，栅格对齐）与上次重建时刻（秒）
	FVector2D RutPatchCenter = FVector2D(1e9f, 1e9f);
	double RutDeformLastRebuild = -100.0;
	bool bRutDeformReady = false;
	bool bRutDeformDirty = false;
	// P76-5：车辙变形网格重建复用缓冲（避免每次 14Hz 重建反复分配 7 个 12k 数组；基高只采样一次供两遍循环共用）
	TArray<float> RutBaseZCm;
	TArray<float> RutScratchZ;
	TArray<FVector> RutScratchV;
	TArray<FVector> RutScratchN;
	TArray<FVector2D> RutScratchUV;
	TArray<FLinearColor> RutScratchC;
	TArray<FProcMeshTangent> RutScratchT;
	// P96b：车辙窗口局部稠密偏移网格（(RD_N+1)²，从 RutDeltaCm 一次性拷入，避免每顶点 4 次 TMap 查找）
	TArray<float> RutScratchDelta;
	// Dev-only (non-shipping) QA grid over the Sinai route region: 100 m cell outlines + cell id labels (A1..S20).
	// 仅非 Shipping 的开发 QA 网格（100m 格线 + A1..S20 标签）；Shipping 构建中不创建
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> DevGridMesh;
	// QA 网格的单元格编号文本组件（A1..S20），按相机位置做 LOD 显隐
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> DevGridLabels;
	// 西奈地图创建的实例化网格组件批次（SpawnISM/SpawnTexturedISM/SpawnPropISM 生成）
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> SinaiISMs;
	// 道路带母材质（已弃用但仍保留引用）
	UPROPERTY() TObjectPtr<UMaterialInterface> RoadMaster;
	// 地形/地表 PBR 母材质 M_SinaiGround（叠加层、走廊、海面等共用）
	UPROPERTY() TObjectPtr<UMaterialInterface> GroundMaster;
	// Vertex-alpha feathered variant of M_SinaiGround (translucent, surface-per-pixel lit); strips dissolve into the terrain edge.
	// M_SinaiGround 的顶点 Alpha 羽化版本（半透明、逐像素表面光照）：叠加层边缘溶解进地形避免硬边
	UPROPERTY() TObjectPtr<UMaterialInterface> GroundBlendMaster;
	// 红海海面母材质
	UPROPERTY() TObjectPtr<UMaterialInterface> SeaMaster;
	// 本地图创建的全部 MID（防止被 GC）与按缓存键索引的 MID 缓存表
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> MapMIDs;
	// MID 缓存：键 -> 材质实例（同键复用，避免重复创建）
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> MIDCache;
	// P48：FH 散布网格常驻引用——初始化时把全部散射网格钉住（加载界面已异步预取全部游戏包），
	// 行驶中 AcquireSlot 再 LoadObject 时直接命中内存，不再同步读几十 MB 的全精度 Nanite 网格包造成卡顿
	UPROPERTY() TArray<TObjectPtr<UObject>> FHScatterKeepAlive;
	// P76：散布组件工厂的同步 LoadObject 缓存——网格名→UStaticMesh、TexName→_alpha 贴图探测结果（缺失也缓存）、植被母材质只查一次；
	// 避免流式生成每个新 HISM 槽时重复 LoadObject / 触发 FlushAsyncLoading（槽创建耗时与流式尖峰）
	UPROPERTY() TMap<FString, TObjectPtr<UStaticMesh>> ScatterMeshCache;
	UPROPERTY() TMap<FString, TObjectPtr<UTexture>> ScatterAlphaTexCache;
	TSet<FString> ScatterAlphaProbed;
	UPROPERTY() TObjectPtr<UMaterialInterface> FoliageMaster;
	// 宿主 AFuelWorld（共享道具工厂、碰撞注册、光照/天气/沙暴服务）
	UPROPERTY() TObjectPtr<AFuelWorld> Host;

	// ──【构建阶段函数】地形 4×4 分块（BuildTerrain）、走廊细化网格（BuildCorridorMesh）、地平线陆地（BuildHorizonLand）、红海（BuildSea）──
	void BuildTerrain();
	// P71 高精度地形流式 tile：初始化 MPC 绑定；每帧跟随玩家/相机流式增删 tile；重建/清空单个 tile；EndPlay 清场
	void InitNearTerrainPatch();
	void UpdateNearTerrainPatch(float Dt);
	void RebuildTile(uint32 TileKey);
	void ClearTile(FTerrainTileState& Tile);
	// P71 流式地形常量（细网格节点数 4097²，格距 = 2·SinaiHalfCm/4096 ≈ 976.5625cm = 9.765625m）
	static constexpr int32 P71_FineCells = 4096;       // 烘焙细场细格数
	// P96b：tile 32→64 细格（65×65 顶点，625m 见方）：同样 ±2.5km 覆盖区活动组件 289→64 个（-225 个场景图元/绘制提交），
	//   顶点总量反而略减（相邻 tile 共享边不再重复顶点）；每格仍 9.765625m，精度不变
	static constexpr int32 P71_TileCells = 64;         // 每 tile 细格数（65×65 顶点，625m 见方）
	static constexpr int32 P71_CoverCells = 256;       // 覆盖半幅（细格）= 2500.0m
	static constexpr int32 P71_FeatherCells = 8;       // 外圈羽化细格 = 78.125m
	static constexpr int32 P71_InnerReadyCells = 64;  // 内圈就绪半径（细格，=1 tile）：中心 3×3 tile（≈1.9km²）齐备后才启用下沉/物理矩形
	static constexpr int32 P71_BuildPerFrame = 1;     // 驾驶中每帧新建 tile 预算（64 格 tile≈4×32 格，保持单帧预算 ≈2–3ms）
	static constexpr float P71_PhysHalfCm = 160000.f; // 物理细高度矩形半宽 1.6km（覆盖远层散布卸载半径 1.54km）
	static constexpr float P71_SinkDepthCm = 1000.f;  // 粗基底下沉深度（cm）
	// 为当前赛事构建 ±100m 走廊细化网格（≤2.5m 精度）
	void BuildCorridorMesh();
	// 构建 40km 边缘到地平线的低精度沙漠裙边
	void BuildHorizonLand();
	// 构建红海海面网格
	void BuildSea();
	// 构建道路带（P11 后为空操作）；BuildRouteRuts 为指定赛事生成约 10 条程序化交错印痕
	void BuildRoad();
	// P22：为赛事 EvIdx 生成程序化交错弯曲印痕（RutsMesh，每条印痕一个网格分段）
	void BuildRouteRuts(int32 EvIdx);
	// ── P96：航线印痕分块组件池：取一个新建独立组件（单 section）/ 释放全部（重建或切赛事时）──
	UProceduralMeshComponent* AcquireRutsChunkComp();
	void ReleaseRutsChunkComps();
	// ──【实时车辙】初始化环形缓冲网格（InitTireTrackMesh）、清空（ClearTireTracks）、每帧绘制（UpdateTireTracks）──
	void InitTireTrackMesh();
	// 清空全部实时车辙并复位每轮上一次位置有效性
	void ClearTireTracks();
	// 每帧根据玩家四个车轮的接地点追加车辙四边形到环形缓冲
	void UpdateTireTracks(float Dt);
	// ──【P68-6 真实地形修改车辙】初始化/清空/每帧写入四轮车辙并重建局部变形地表网格 ──
	void InitRutDeform();
	void ResetRutDeform();
	void UpdateRutDeform(float Dt);
	void RebuildRutPatch(float Dt);
	// ──【地表与摆件】地表叠加层（BuildOverlays）、固定摆件与建筑（BuildProps）、QA 网格（BuildDevGrid）、标签 LOD（UpdateDevGridLabels）──
	void BuildOverlays();
	// 构建西奈固定摆件：门架、看台、护栏、旗帜、沙丘标记、帐篷、棕榈、巨石、崖壁、扫描岩石、城市街区、广告牌等
	void BuildProps();
	// P56：检查点拱门（4 场西奈赛事的每个门：平地/坡顶选址 + 随坡落地 + 立柱碰撞）——独立于 P14 退役的赛道摆件，始终执行
	void BuildCheckpointGates();
	// 懒构建开发用 QA 网格（100m 单元格 + A1..S20 文本标签），仅非 Shipping 有效
	void BuildDevGrid();
	// 每帧按相机所在格更新 QA 标签显隐（仅显示附近单元格编号，其余隐藏）
	void UpdateDevGridLabels();

	// ──【工厂函数】按母材质 + 贴图名 + 缓存键创建/复用表面材质 MID（可设 UVScale 与 Tint）──
	UMaterialInstanceDynamic* MakeSurfaceMID(UMaterialInterface* Master, const TCHAR* TexName, const TCHAR* CacheKey, float UVScale = 1.f, const FLinearColor* Tint = nullptr);
	// 创建调色板着色的 ISM 批次（走 Host->ApplyPalette 调色板材质），加入 SinaiISMs 并登记 Prop 碰撞由调用方决定
	UInstancedStaticMeshComponent* SpawnISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant = -1);
	// 创建贴图材质 ISM 批次（M_SinaiGround + 指定贴图 TexName，UVScale），用于扫描岩石等带贴图模型
	UInstancedStaticMeshComponent* SpawnTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale = 1.f);
	// Sculta-authored ground props (SM_Prop_*): keep their own PBR instances (MI_Prop_*), never palette-overridden.
	// Sculta 制作的户外拉力地面摆件（SM_Prop_*）：保留各自的 PBR 材质实例（MI_Prop_*），不被调色板覆盖
	UInstancedStaticMeshComponent* SpawnPropISM(const TCHAR* MeshName, const TArray<FTransform>& Xf);
	// 构建 Sculta 摆件（SM_Prop_*，保留 MI_Prop_* PBR 材质）── 由 BuildProps 调用
	void BuildScultaProps();
	// P11: PolyForge-downloaded Poly Haven desert scatters (SM_FH_* rocks / plants / items) on HISM batches
	// (cluster culling + per-component max draw distance for off-screen / far-away culling).
	// P24: component factory only — instances are added / removed at run time by the streamer below.
	// ----------------------------------------------------------------------------
	// P11/P24 PolyForge 下载的扫描散布（SM_FH_* 岩石/植物/物品）组件工厂：
	//   创建 HierarchicalISM（簇裁剪 + 组件级最大绘制距离实现视野外裁剪），按 bFoliage 区分植被（双面/次表面等）与岩石，
	//   绑定 T_FH_* PBR 贴图集（diff/_N/_arm/_AO/_H 等，TexCount 决定变体贴图数量，TexBaseOverride 可覆盖前缀），
	//   设置 CullCm 视距与是否投影。P24 起只建组件，实例由 ScatterStream 运行时流式添加/移除。
	// ----------------------------------------------------------------------------
	UHierarchicalInstancedStaticMeshComponent* CreateFHScatterComponent(const TCHAR* MeshName, int32 TexCount, bool bFoliage, float CullCm, bool bCastShadow, const TCHAR* TexBaseOverride = nullptr);
	// 静态沙漠散布构建入口（P24 起全图静态散布已关闭，实例改由 ScatterStream 动态生成）
	void BuildDesertScatter();
	// P24 runtime streamed scatter (FuelSinaiScatterStream.cpp): cells around the camera are generated on a frame
	// budget, re-levelled (near dense / mid / far silhouette) as the car approaches and released behind it.
	struct FFuelScatterStream;
	// P24 运行时流式散布状态（定义在 FuelSinaiScatterStream.cpp，前向声明隐藏实现细节）
	FFuelScatterStream* ScatterStream = nullptr;
	// 初始化流式散布（加载 ScatterPerAsset.ini 调参、建立散布定义与 HISM 批，准备围绕相机的 cell 生成队列）
	void InitScatterStream();
	// 每帧推进流式散布：按相机位置/速度预加载与生成新 cell、重分级（近密/中/远剪影）、释放后方 cell 并回收碰撞体/可碾压批次
	void UpdateScatterStream(float Dt);
	// ──【P86 风滚草】平原地带（非山体/山坡）低密度动态风滚草：单一 ISM 池，随风滚动、贴地/轻跃、离开相机自动回收重生 ──
	void UpdateTumbleweeds(float Dt);
	struct FTumbleweedState
	{
		FVector Pos = FVector::ZeroVector;
		FVector Axis = FVector(1.f, 0.f, 0.f);
		float Radius = 45.f;     // 目标球半径（cm，XY 包围半径）
		float CenterZ = 39.f;    // 实例枢轴（模型原点在底部）到几何中心的局部 Z 偏移（cm）
		float AngleRad = 0.f;
		float Speed = 0.f;
		float Phase = 0.f;
		float WanderSeed = 0.f;
		bool bActive = false;
	};
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> TumbleweedISM;
	TArray<FTumbleweedState> Tumbleweeds;
	bool bTumbleweedTried = false;
	float TumbleweedSpawnAccum = 0.f;
	// 真实风滚草模型（grab3d CC0，14,798 tris，2K PBR）的静态网格包围参数：枢轴在底部中心
	float TumbleweedMeshRadiusXY = 38.82f;
	float TumbleweedMeshCenterZ = 33.45f;

	// P2: Verlet cloth flags (Jakobsen 2001 "Advanced Character Physics"): one procedural mesh for every rally flag.
	// P2/P3 布料旗帜网格（所有旗帜共用一张 ProceduralMesh）
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> ClothMesh;
	// 每面旗的布料网格分辨率：12×8 段（13×9 = 117 顶点）
	static constexpr int32 ClothNX = 12;
	static constexpr int32 ClothNY = 8;
	static constexpr int32 ClothVertsPerFlag = (ClothNX + 1) * (ClothNY + 1);
	// 布料旗帜数量
	int32 ClothFlagCount = 0;
	// 布料质点当前/上一帧位置（Verlet 积分）、每面旗相位、旗杆顶部固定点
	TArray<FVector> ClothPos;
	TArray<FVector> ClothPrev;
	TArray<float> ClothPhase;
	TArray<FVector> ClothPinTop;
	// P3 cloth solver state: pole axis XY per flag + smoothed per-flag mean wind direction
	// P3 每面旗的旗杆轴 XY（判断布料是否绕杆穿过）与平滑后的每旗平均风向
	TArray<FVector2D> ClothPoleXY;
	TArray<FVector> ClothWindDir;
	// 布料模拟累计时间；以及法线/UV/颜色/切线缓存（写回 ProceduralMesh 用）
	float ClothSimTime = 0.f;
	TArray<FVector> ClothNormals;
	TArray<FVector2D> ClothUVs;
	TArray<FLinearColor> ClothColors;
	TArray<FProcMeshTangent> ClothTangents;
	// 按旗杆变换数组生成布料旗帜的质点初始布局
	void BuildClothFlags(const TArray<FTransform>& PoleXf);
	// 每帧推进 Verlet 布料（固定约束、风力、重力、旗杆碰撞），写回 ClothMesh 顶点/法线/切线
	void UpdateClothFlags(float Dt);
	// P28: roadside dead-trunk route markers + Verlet-simulated red cloth ribbons (FuelSinaiRouteMarkers.cpp)
	// P28 路边枯枝红丝带的 Verlet 布料网格
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RibbonMesh;
	// P28 路边标记枯枝的 HISM 批次
	UPROPERTY() TObjectPtr<UHierarchicalInstancedStaticMeshComponent> MarkerStickISM;
	// 红丝带数量及其质点位置/上一帧位置/固定点/相位/风向/法线/UV/颜色/切线/激活标志
	int32 RibbonCount = 0;
	// 红丝带质点当前位置
	TArray<FVector> RibbonPos;
	TArray<FVector> RibbonPrev;
	TArray<FVector> RibbonPin;
	TArray<float> RibbonPhase;
	TArray<FVector> RibbonWindDir;
	TArray<FVector> RibbonNormals;
	TArray<FVector2D> RibbonUVs;
	TArray<FLinearColor> RibbonColors;
	TArray<FProcMeshTangent> RibbonTangents;
	TArray<uint8> RibbonActive;
	// 红丝带激活计时（<0 表示尚未激活/未构建）
	float RibbonActiveTimer = -1.f;
	// P28：为赛事 EvIdx 构建路边枯枝 + 红丝带路线标记（沿赛道间隔放置枯枝，并生成丝带布料网格与固定点）
	void BuildRouteMarkers(int32 EvIdx);
	// 每帧推进红丝带布料（放大布料模拟：更细网格/更强风响应/打结约束），写回 RibbonMesh
	void UpdateRouteMarkers(float Dt);
	// 构建西奈装饰（低洼植被/碎石等历史静态装饰；P24 后散布主体已转为流式）
	void BuildDecor();

	// ──【实时车辙状态】环形缓冲写字头、是否就绪/脏标记、四轮上一帧位置与有效性 ──
	int32 TireTrackHead = 0;
	// 车辙网格是否已完成初始化（首帧构建）
	bool bTireTrackReady = false;
	bool bTireTrackDirty = false;
	FVector TireTrackPrev[4];
	bool bTireTrackValid[4] = { false, false, false, false };
	// 车辙网格顶点/法线/UV/颜色缓冲（写回 ProceduralMesh 用）
	TArray<FVector> TireTrackVerts;
	TArray<FVector> TireTrackNormals;
	TArray<FVector2D> TireTrackUVs;
	TArray<FLinearColor> TireTrackColors;

	// ──【QA 网格状态】是否可见、是否已懒构建、各标签开关、当前相机所在格下标与上一帧相机位置 ──
	bool bDevGridVisible = false;
	// P8: the dev QA grid (1600 text labels + 1.46M line verts, ~0.76 s) is built on first use, not at load.
	// QA 网格是否已构建（P8：1600 个文本标签 + 146 万线段顶点，首次使用时才构建，不占加载时间）
	bool bDevGridBuilt = false;
	// 每个 QA 标签当前是否显示（用于避免重复设置可见性）
	TArray<uint8> DevGridLabelOn;
	// 相机当前所在的 QA 网格单元下标（-1 表示未知）
	int32 DevGridCurCell = -1;
	FVector LastDevCamPos = FVector::ZeroVector;
};