// ============================================================================
// 文件：FuelSinaiMap.cpp
// 所属模块：西奈地图（SinaiMap 路线采样器、Actor 构造/Tick 与门面接口）
// 文件职责：
//   1. FFuelSinaiRouteSampler：Init（按赛事与赛段门位换算采样下标）、StageStartDist/StageLen（段起点里程/段长）、
//      PosAt（段内 AtM 米处中心线插值 + 侧向偏移 + 贴合雕刻地形高度 + 可选切向）；
//   2. AFuelSinaiMap 构造函数：创建场景根与全部 ProceduralMesh 组件（RoadMesh、TireTrackMesh、RutsMesh、
//      非 Shipping 的 DevGridMesh、SeaMesh、OverlayMesh、RibbonMesh）——均无碰撞、Movable、不同步烘焙；
//   3. Build：一次性同步构建整张地图（旧路径/自动化）；
//   4. Tick：按序更新实时车辙、布料旗帜、枯枝红丝带、QA 标签 LOD、P24 流式散布；
//   5. 门面：StagePointCm / StageLengthM（当前激活赛事）、SetRoadVisible（路线视图显隐，含印痕/丝带/枯枝，
//      隐藏时清车辙）、SetDevGridVisible（QA 网格开关）。
// 各子构建器（地形/走廊/远景/海/道路/叠加层/摆件/装饰/布料/丝带/流式散布）的实现按模块拆分在同目录的
//   FuelSinaiTerrain.cpp / FuelSinaiRoad.cpp / FuelSinaiRuts.cpp / FuelSinaiOverlay.cpp / FuelSinaiProps.cpp /
//   FuelSinaiScatter.cpp / FuelSinaiScatterStream.cpp / FuelSinaiFlags.cpp / FuelSinaiRouteMarkers.cpp。
// ============================================================================

// Sinai desert rally map (Event 0) — every builder and runtime state that belongs to THIS map only.
// Extracted from FuelWorld.cpp so each map lives in its own file / actor. AFuelWorld keeps shared services
// (prop factory SpawnPropAt/ApplyPalette, scene collider registry, lighting, weather, sandstorm, particles).
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Async/ParallelFor.h"
#include "FuelSinaiInternal.h"


// =================================================================================================
// FFuelSinaiRouteSampler
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：FFuelSinaiRouteSampler::Init
// 作用：初始化西奈路线采样器：EventIdx 取传入值（<0 用当前激活赛事），不是西奈赛事则强制回退 Event 0；
//   T 指向该赛事的 FTrackData；NumStages = 门控赛段数（钳制 1..10）；GateSample[0] = 起点控制点对应采样下标，
//   GateSample[K+1] = 第 K 个赛段终点门（FFuelTracks::GateControl）对应的采样下标；无数据时用首/末采样兜底。
// ----------------------------------------------------------------------------
void FFuelSinaiRouteSampler::Init(int32 InEventIdx)
{
	EventIdx = (InEventIdx < 0) ? FFuelTracks::GetActiveEvent() : InEventIdx;
	if (!FFuelTracks::IsSinaiEvent(EventIdx)) EventIdx = 0;
	T = &FFuelTracks::Get(EventIdx);
	const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
	NumStages = FMath::Clamp(Def.GateControls.Num(), 1, FuelConst::SinaiStageCount);
	for (int32 K = 0; K <= FuelConst::SinaiStageCount; ++K) GateSample[K] = 0;
	// ── 起点采样下标 = 控制点 0 对应的采样；随后逐段读取各段终点门的控制点采样下标 ──
	GateSample[0] = T->ControlToSample.IsValidIndex(0) ? T->ControlToSample[0] : 0;
	for (int32 K = 0; K < NumStages; ++K)
	{
		const int32 Ctrl = FFuelTracks::GateControl(EventIdx, K);
		GateSample[K + 1] = T->ControlToSample.IsValidIndex(Ctrl) ? T->ControlToSample[Ctrl] : T->Samples.Num() - 1;
	}
}

// 第 Stage 赛段起点的全程累计里程（米）：取该段起点门采样下标处的 SampleDistances（Stage 钳制到有效范围）
float FFuelSinaiRouteSampler::StageStartDist(int32 Stage) const
{
	return T->SampleDistances[GateSample[FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1))]];
}

// 第 Stage 赛段长度（米）= 终点门累计里程 - 起点门累计里程，最小为 0
float FFuelSinaiRouteSampler::StageLen(int32 Stage) const
{
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1));
	return FMath::Max(0.f, T->SampleDistances[GateSample[K + 1]] - T->SampleDistances[GateSample[K]]);
}

// ----------------------------------------------------------------------------
// 函数：FFuelSinaiRouteSampler::PosAt
// 作用：求第 Stage 赛段内距起点 AtM 米处的世界坐标（cm）：目标全程里程 = 段起点里程 + AtM（钳制在段内）；
//   在该段采样区间内线性扫描定位所在采样段，按里程比例插值位置与方向（方向去 Z 归一化，退化用 Forward）；
//   右向 = (-D.Y, D.X, 0)；结果 = 中心线点 + 右向 × LateralM×100；Z 用 SinaiMeshHeightCm 贴合雕刻地形；OutDir 输出切向。
// ----------------------------------------------------------------------------
FVector FFuelSinaiRouteSampler::PosAt(int32 Stage, float AtM, FVector* OutDir, float LateralM) const
{
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1));
	const int32 S0 = GateSample[K], S1 = GateSample[K + 1];
	const float D0 = T->SampleDistances[S0];
	const float Target = FMath::Clamp(D0 + AtM, D0, T->SampleDistances[S1]);
	int32 I = S0;
	while (I < S1 - 1 && T->SampleDistances[I + 1] < Target) ++I;
	const int32 J = FMath::Min(I + 1, S1);
	const float SegLen = FMath::Max(0.01f, T->SampleDistances[J] - T->SampleDistances[I]);
	const float A = FMath::Clamp((Target - T->SampleDistances[I]) / SegLen, 0.f, 1.f);
	const FVector P = FMath::Lerp(T->Samples[I], T->Samples[J], A);
	FVector D = FMath::Lerp(T->SampleDirs[I], T->SampleDirs[J], A);
	D.Z = 0.f;
	if (!D.Normalize()) D = FVector::ForwardVector;
	// ── 水平切向的右侧法向 ──
	const FVector R(-D.Y, D.X, 0.f);
	FVector Out = P + R * (LateralM * 100.f);
	// ── Z 贴合西奈雕刻地形渲染高度（避免悬浮/埋入）──
	Out.Z = FFuelTerrain::SinaiMeshHeightCm(Out.X, Out.Y);
	if (OutDir) *OutDir = D;
	return Out;
}


// =================================================================================================
// AFuelSinaiMap
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::AFuelSinaiMap
// 作用：构造西奈地图 Actor：创建场景根 SinaiRoot，并创建全部 ProceduralMesh 子组件（统一：无碰撞、Movable、
//   bUseAsyncCooking=false）：
//   - RoadMesh 道路带（P11 起暂不启用）；TireTrackMesh 实时车辙环；RutsMesh P22 路线印痕；
//   - DevGridMesh 开发 QA 网格（仅 #if !UE_BUILD_SHIPPING，初始隐藏）；SeaMesh 红海；
//   - OverlayMesh 地表叠加层；RibbonMesh P28 红丝带布料（BoundsScale 50 防止布料随风摆动超出包围盒被裁剪）。
// ----------------------------------------------------------------------------
AFuelSinaiMap::AFuelSinaiMap()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SinaiRoot"));
	RootComponent = SceneRoot;

	// ── 道路带网格（P11 后保持为空，仅保留组件）──
	RoadMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiRoadMesh"));
	RoadMesh->SetupAttachment(SceneRoot);
	RoadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RoadMesh->SetMobility(EComponentMobility::Movable);
	// P77 VSM 溢出修复：程序化网格是单 primitive 巨大包围盒，不应对阴影页产生 large marking job；道路带为空且恒隐藏
	RoadMesh->SetCastShadow(false);
	RoadMesh->bUseAsyncCooking = false;

	// Tyre-track ribbon ring buffer (procedural quads laid just above the road behind the player's wheels).
	// ── 实时车辙环形缓冲网格：紧贴路面的程序化四边形带（不投影）──
	TireTrackMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TireTrackMesh"));
	TireTrackMesh->SetupAttachment(SceneRoot);
	TireTrackMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TireTrackMesh->SetMobility(EComponentMobility::Movable);
	TireTrackMesh->SetCastShadow(false);
	TireTrackMesh->bUseAsyncCooking = false;
	// P22: static procedural route ruts (印痕) — ~10 weaving wheel scars per event, one mesh section per rut.
	// ── P22 静态路线印痕网格：每个赛事约 10 条交错车辙疤痕，每条印痕一个网格分段 ──
	RutsMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RouteRutsMesh"));
	RutsMesh->SetupAttachment(SceneRoot);
	RutsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RutsMesh->SetMobility(EComponentMobility::Movable);
	RutsMesh->SetCastShadow(false);
	RutsMesh->bUseAsyncCooking = false;
	// ── P68-6 可变形地表车辙网格（0.5m 格局部地表窗口，真实顶点下沉/隆起；P54 排序：-95 在羽化叠加层之后、静态印痕之前）──
	RutDeformMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RutDeformMesh"));
	RutDeformMesh->SetupAttachment(SceneRoot);
	RutDeformMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RutDeformMesh->SetMobility(EComponentMobility::Movable);
	RutDeformMesh->SetCastShadow(false);
	RutDeformMesh->bUseAsyncCooking = false;
	RutDeformMesh->SetTranslucentSortPriority(-95);
	RutDeformMesh->SetVisibility(false);
	// ── P82-2 近景地形：不再创建单个 5km 包围盒的 UProceduralMeshComponent；
	//    tile 组件由 AFuelSinaiMap::RebuildTile 按需从 NearTileComps 池创建（每 tile 独立包围盒，可被视锥/遮挡剔除）──
#if !UE_BUILD_SHIPPING
	// Dev-only QA matrix overlay (cell outlines + A1..S20 labels); never cooked into Shipping builds.
	// ── 仅非 Shipping：开发 QA 网格（格线 + A1..S20 标签），默认隐藏，首次显示时懒构建 ──
	DevGridMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("DevGridMesh"));
	DevGridMesh->SetupAttachment(SceneRoot);
	DevGridMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DevGridMesh->SetMobility(EComponentMobility::Movable);
	DevGridMesh->SetCastShadow(false);
	DevGridMesh->bUseAsyncCooking = false;
	DevGridMesh->SetVisibility(false);
#endif
	// ── 红海海面与地表叠加层网格 ──
	SeaMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiSeaMesh"));
	SeaMesh->SetupAttachment(SceneRoot);
	SeaMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SeaMesh->SetMobility(EComponentMobility::Movable);
	SeaMesh->SetCastShadow(false);
	SeaMesh->bUseAsyncCooking = false;
	// ── 地表叠加层网格（羽化边缘贴花式地表）──
	OverlayMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiOverlayMesh"));
	OverlayMesh->SetupAttachment(SceneRoot);
	OverlayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OverlayMesh->SetMobility(EComponentMobility::Movable);
	// P77 VSM 溢出修复：地表叠加层是半透明贴花式网格，本就不参与阴影深度，关闭 CastShadow 避免非 Nanite 巨大包围盒进入 VSM 剔除
	OverlayMesh->SetCastShadow(false);
	OverlayMesh->bUseAsyncCooking = false;
	// P28: Verlet-simulated red cloth ribbons of the roadside dead-trunk route markers (one procedural mesh).
	// ── P28 路边枯枝红丝带布料网格；BoundsScale 50 给随风摆动的布料留足包围盒 ──
	RibbonMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RouteRibbonMesh"));
	RibbonMesh->SetupAttachment(SceneRoot);
	RibbonMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RibbonMesh->SetMobility(EComponentMobility::Movable);
	RibbonMesh->SetCastShadow(false);
	RibbonMesh->bUseAsyncCooking = false;
	RibbonMesh->SetBoundsScale(50.f);

	// ============================================================================
	// P54（用户：“修复车辆行驶痕迹遮住了尾部沙尘效果的问题”）：贴地半透明叠加层（地表羽化 / 路线印痕 / 实时车辙）必须排在尘烟之前绘制。
	//   UE 半透明排序键：先比 TranslucencySortPriority（大者后画、盖在上面），同优先级再按“包围盒中心到相机距离”从远到近画
	//   （BasePassRendering.cpp / MeshDrawCommands.cpp）。尘烟池 DustPuffISM 的 4200 个实例大部分休眠在 (0,0,-50000)（世界原点下方），
	//   整个 ISM 的包围盒中心因此被拉到世界原点附近、离相机常有好几公里 → 尘烟被当成“最远”的半透明体最先画；而实时车辙
	//   TireTrackMesh（M_TireTrack = BLEND_Modulate 乘性变暗）与路线印痕 RutsMesh（M_RouteRuts 半透明）的包围盒只在车后几百米内、
	//   离相机更近 → 被排在尘烟之后画：乘性变暗把已画好的尾部尘烟再乘暗一遍、半透明印痕再盖一层 → 车后新压出的深色车辙
	//   看起来“浮在尘烟上”把尾部沙尘切成暗条、盖住尘烟。
	//   修法：给这三个贴地层显式负优先级，保证它们永远先于尘烟（优先级 0）绘制，尘烟随后以 alpha 正常叠在车辙之上：
	//     地表羽化 OverlayMesh -100 → 路线印痕 RutsMesh -90 → 实时车辙 TireTrackMesh -80 → （尘烟 / 烟团 / 雨雪 / 尘幕等其余半透明 0）
	// ============================================================================
	OverlayMesh->SetTranslucentSortPriority(-100);
	RutsMesh->SetTranslucentSortPriority(-90);
	TireTrackMesh->SetTranslucentSortPriority(-80);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::Build
// 作用：一次性同步构建整张西奈地图（旧路径/自动化模式；交互式加载走 AFuelWorld::RunBuildStep 分步调用各子构建器）：
//   地形 → 走廊细化网格 → 地平线陆地 → 红海 → 道路带 → 地表叠加层 → 摆件 → 装饰；
//   命令行带 -BuildDevGrid 时立即构建 QA 网格（P8 默认懒构建，首次 FuelGrid 1 / 单元跳转时才建）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::Build(AFuelWorld* InHost)
{
	Host = InHost;
	BuildTerrain();
	BuildCorridorMesh();
	BuildHorizonLand();
	BuildSea();
	BuildRoad();
	BuildOverlays();
	BuildProps();
	BuildDecor();
	// P8: dev QA grid is lazy (built on first FuelGrid 1 / cell QA jump); -BuildDevGrid forces it up front.
	if (FParse::Param(FCommandLine::Get(), TEXT("BuildDevGrid"))) BuildDevGrid();
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::Tick
// 作用：西奈地图每帧更新（无 Host 时不工作；Dt 上限 0.05s）：实时车辙 → P2/P3 布料旗帜 → P28 枯枝红丝带 →
//   QA 网格标签 LOD → P24 流式沙漠散布（预算内生成/重分级/释放相机周围 cell）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::Tick(float DeltaSeconds)
{
	FFuelP96Scope P96ActScope(FP96A_MAP);
	Super::Tick(DeltaSeconds);
	if (!Host) return;
	if (Host->IsSimulationPaused()) return; // P75：暂停菜单期间地图模拟（车辙/地形/散布流式/布旗）全部冻结
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	// ── P96 QA：FR_P96_TICKTIME=1 时逐项计时地图 Tick 各子更新（游戏线程毫秒/次），每秒打一行 [P96TICK] 归因，默认关闭 ──
	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_TICKTIME")).IsEmpty())
	{
		static double Acc[8] = {0,0,0,0,0,0,0,0};
		static double WallAcc = 0.0, LastLog = FPlatformTime::Seconds();
		static int32 Cnt = 0;
		const double Wall0 = FPlatformTime::Seconds();
		double TPrev = Wall0;
		auto Mark = [&](int32 Ix) { const double Now = FPlatformTime::Seconds(); Acc[Ix] += Now - TPrev; TPrev = Now; };
		UpdateTireTracks(Dt); Mark(0);
		UpdateNearTerrainPatch(Dt); Mark(1);
		UpdateRutDeform(Dt); Mark(2);
		UpdateClothFlags(Dt); Mark(3);
		UpdateRouteMarkers(Dt); Mark(4);
		UpdateDevGridLabels(); Mark(5);
		UpdateTumbleweeds(Dt); Mark(6);
		UpdateScatterStream(Dt); Mark(7);
		WallAcc += TPrev - Wall0; ++Cnt;
		if (TPrev - LastLog >= 1.0)
		{
			const double K = 1000.0 / FMath::Max(1, Cnt);
			UE_LOG(LogTemp, Display, TEXT("[P96TICK] n=%d tire=%.2f nearTer=%.2f rutDef=%.2f cloth=%.2f markers=%.2f devGrid=%.2f tumble=%.2f scatter=%.2f total=%.2f ms/tick"),
				Cnt, Acc[0]*K, Acc[1]*K, Acc[2]*K, Acc[3]*K, Acc[4]*K, Acc[5]*K, Acc[6]*K, Acc[7]*K, WallAcc*K);
			for (int32 i = 0; i < 8; ++i) Acc[i] = 0; WallAcc = 0; Cnt = 0; LastLog = TPrev;
		}
	}
	else
	{
	// Live tyre tracks behind the player's wheels on the Sinai road ribbon + dev QA grid label LOD.
	UpdateTireTracks(Dt);
	// P71：高精度地形流式 tile 网格跟随玩家/相机流式增删（内圈就绪后才启用下沉与物理细高度矩形）
	UpdateNearTerrainPatch(Dt);
	// P68-6：真实地形修改车辙（车轮接地写入高度偏移场 → 重建局部变形地表网格）
	UpdateRutDeform(Dt);
	UpdateClothFlags(Dt);
	UpdateRouteMarkers(Dt);
	UpdateDevGridLabels();
	// P86：平原地带风滚草（非山体/山坡）动态滚动更新
	UpdateTumbleweeds(Dt);
	// P24: runtime streamed desert scatter (generate / re-level / release cells around the camera on a budget).
	UpdateScatterStream(Dt);
	}
}

// 门面：当前激活赛事第 Stage 赛段 Fraction（0..1）位置的世界坐标（cm，贴合地形）；Stage 越界钳制到有效赛段
FVector AFuelSinaiMap::StagePointCm(int32 Stage, float Fraction, FVector* OutDir) const
{
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, RS.NumStages - 1));
	return RS.PosAt(K, RS.StageLen(K) * FMath::Clamp(Fraction, 0.f, 1.f), OutDir);
}

// 门面：当前激活赛事第 Stage 赛段的长度（米）
float AFuelSinaiMap::StageLengthM(int32 Stage) const
{
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, RS.NumStages - 1));
	return RS.StageLen(K);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::SetRoadVisible
// 作用：路线视图显隐：RoadMesh 仅在 bVisible 且 bRoadRibbonEnabled（P11 起恒 false）时可见；
//   RutsMesh（程序化印痕）、RibbonMesh（红丝带）与 MarkerStickISM（枯枝标记）都属于路线视图，随 bVisible 显隐；
//   隐藏时清空实时车辙（ClearTireTracks）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::SetRoadVisible(bool bVisible)
{
	// P11: no ribbon -> never show RoadMesh (empty anyway); tyre tracks still clear when hidden.
	if (RoadMesh) RoadMesh->SetVisibility(bVisible && bRoadRibbonEnabled);
	// ── P28 起枯枝红丝带与印痕、车辙同属路线视图，一起显隐 ──
	if (RutsMesh) RutsMesh->SetVisibility(bVisible);
	// ── P96：路线印痕各分块组件随同一开关显隐 ──
	for (UProceduralMeshComponent* RutsChunk : RutsChunkComps)
	{
		if (RutsChunk) RutsChunk->SetVisibility(bVisible);
	}
	// P28: the dead-trunk ribbons belong to the route view exactly like the ruts
	if (RibbonMesh) RibbonMesh->SetVisibility(bVisible);
	if (MarkerStickISM) MarkerStickISM->SetVisibility(bVisible);
	if (!bVisible) ClearTireTracks();
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::AcquireRutsChunkComp / ReleaseRutsChunkComps（P96）
// 作用：为路线印痕分块从池里新建一个独立 UProceduralMeshComponent（单 section、无碰撞/无阴影、半透明排序 -90 与 RutsMesh 一致、
//   1.5km 距离裁剪），使其包围盒只覆盖 ~510m 的印痕段，能被引擎按组件视锥/距离剔除；释放时销毁全部块组件。
// ----------------------------------------------------------------------------
UProceduralMeshComponent* AFuelSinaiMap::AcquireRutsChunkComp()
{
	// P96b：先复用池里已有的分块组件（重建/切赛事不再 Destroy+NewObject 659 个组件——原实现每次重建都留下上百个待 GC 的渲染代理）
	if (RutsChunkComps.IsValidIndex(RutsChunkUsed))
	{
		if (UProceduralMeshComponent* C = RutsChunkComps[RutsChunkUsed++])
		{
			if (!C->IsRegistered()) C->RegisterComponent();
			C->SetVisibility(RutsMesh ? RutsMesh->IsVisible() : true);
			return C;
		}
	}
	UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(this, NAME_None, RF_Transient);
	if (!C) return nullptr;
	AddInstanceComponent(C);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetMobility(EComponentMobility::Movable);
	C->bUseAsyncCooking = false;
	C->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
	C->SetCastShadow(false);
	C->SetTranslucentSortPriority(-90);
	C->SetCullDistance(150000.f);
	C->RegisterComponent();
	if (SceneRoot) C->AttachToComponent(SceneRoot, FAttachmentTransformRules::KeepRelativeTransform);
	C->SetVisibility(RutsMesh ? RutsMesh->IsVisible() : true);
	RutsChunkComps.Add(C);
	++RutsChunkUsed;
	return C;
}

void AFuelSinaiMap::ReleaseRutsChunkComps()
{
	// P96b：只清空网格段并复位复用计数，组件保留在池里供下一次构建复用
	for (UProceduralMeshComponent* C : RutsChunkComps)
	{
		if (C) C->ClearAllMeshSections();
	}
	RutsChunkUsed = 0;
	RutsBuiltEvent = INDEX_NONE;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::SetDevGridVisible
// 作用：切换开发 QA 网格可见性：记录标志；首次可见且尚未构建时懒构建（BuildDevGrid）；同步显隐 DevGridMesh 与全部文本标签。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::SetDevGridVisible(bool bVisible)
{
	bDevGridVisible = bVisible;
	if (bVisible && !bDevGridBuilt) BuildDevGrid();
	if (DevGridMesh) DevGridMesh->SetVisibility(bVisible);
	for (UTextRenderComponent* Tx : DevGridLabels)
	{
		if (Tx) Tx->SetVisibility(bVisible);
	}
}
