// ============================================================================
// 文件：FuelPrimeMap.cpp
// 所属模块：Prime Ridge 地图（自由漫游节庆中心 + Storm / Whiteout 赛道 Event 1..3）
// 文件职责：
//   - FuelPrimeLocal：PR 调色板（橙霓虹/沙岩/红岩/暗岩/高山岩/雪顶高山岩）、DistToTracksCm（点到全部赛道采样点的最小距离）、
//     BiomeInMask（群系→掩码位：Hub/Dunes=1、Canyon=2、Basalt=4、Alpine=8，掩码 15 全选）。
//   - AFuelPrimeMap()：创建 SceneRoot、TerrainMesh（ProceduralMesh，无碰撞、Movable、bUseAsyncCooking=false）、3 条路线带
//     RouteMeshes[0..2] 与左右检查点信号柱 GatePylonL/R（StaticMesh，无碰撞、Movable）。
//   - Build()：依次 BuildTerrain → 对每个 Event 调 BuildRouteRibbon → BuildProps → BuildCaches → BuildScatter。
//   - ShowRoute()：菜单背景（-1）只显示 0 号路线带；Event>=0 显示对应路线带。
//   - UpdateCheckpointPylons()：把两根信号柱摆到控制点 ±16.5m（横向），仅当可见且非起点控制点且非开放路线时显示，
//     并同步它们在 Host->Colliders 中的圆柱碰撞体（位置/高度范围/启用开关）。
//   - 燃料缓存 API：GetCachePosition / SetCachesVisible / CollectCache / SetCacheCollectedMask。
//   - BuildTerrain()：按 FuelConst::TerrainCells 生成 PR 世界方形高度场（半边长 WorldHalfCm，步长 2·Half/Cells）：
//     P8 行并行烘焙——先在游戏线程预热 FFuelTerrain 的懒加载单例（HeightCm/ColorAt/NormalAt），再用 ParallelFor
//     并行填顶点/UV（每 800cm 一格）/顶点色，第二遍由高度差中心差分求法线，第三遍填三角形（A,C,B / B,C,D），写 MeshSegment 0。
//   - BuildRouteRibbon()：为 Event 构造 16m 宽的贴地带状网格（左右各 ±8m，随地形高度 +15cm+Event×5cm 抬升，
//     UV 的 U=累计里程/650cm，V=0..1 横向；绕序与地形一致使正面朝上），套 M_Track 的 MID 并按赛事上 Tint（沙色/深灰/雪白）；
//     Event 0 若为开放路线则跳过（属西奈地图）。
//   - BuildProps()：节庆中心（原点 H0=(0,-2000) 处按方向 D0=(140,-110) 归一化布置发车龙门 SM_StartGate、展示区、
//     巨幅广告牌 SM_Billboard_01、补给站 SM_Refuel、集装箱群 SM_Container、世界地标拱门/电台塔/天文台、6 座山脊风机、
//     6 块赛道旁广告牌、检查点信号柱 SM_FlarePylon 网格与缩放 1.25）；随后对本函数新建的每个道具（PropStart 之后）按网格名
//     注册场景碰撞：龙门只注册两条腿，拱门只注册两条岩腿，广告牌只注册支柱，风机只注册塔基圆柱，电台塔圆柱，
//     0.28 倍小集装箱可撞飞（RegisterPropKnockable），其余（补给站/大集装箱/天文台）按网格包围盒注册有向盒碰撞；
//     最后为两根信号柱注册默认禁用的圆柱碰撞体并记录索引。
//   - BuildCaches()：在 12 个固定坐标（米）生成 1.55 倍 SM_FuelCache 集油罐，记录位置与未收集状态，初始隐藏。
//   - MakeScatterISM() / ScatterInstances() / BuildScatter()：PR 群系散布——岩石 SM_Rock_01..03 按 4 个群系配色各撒 25..42 个
//     （90..1040m 环带，缩放 1.3..6.2），巨型岩石 SM_Rock_04/05（7..18 倍，260..1000m，避开赛道 9.5km），
//     仙人掌/松树/枯树/灌木按群系撒 28..170 个；灌木无碰撞，岩石/树干按 ColliderKind 注册 ISM 碰撞。
// ============================================================================

// Prime Ridge procedural world (free-roam hub + Storm / Whiteout circuit events) — every builder and runtime
// state that belongs to THOSE maps only. Extracted from FuelWorld.cpp so each map lives in its own file / actor.
#include "FuelPrimeMap.h"
#include "FuelWorld.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Async/ParallelFor.h"

namespace FuelPrimeLocal
{
	// ── FuelPrimeLocal：Prime Ridge 专用调色板（橙霓虹/沙岩/红岩/暗岩/高山岩/雪顶高山岩）──
	const FLinearColor OrangeNeon(1.f, 0.22f, 0.02f, 1.f);
	const FLinearColor SandRock(0.46f, 0.255f, 0.13f, 1.f);
	const FLinearColor RedRock(0.43f, 0.115f, 0.042f, 1.f);
	const FLinearColor DarkRock(0.05f, 0.055f, 0.065f, 1.f);
	const FLinearColor AlpineRock(0.09f, 0.105f, 0.13f, 1.f);
	const FLinearColor AlpineRockSnow(0.25f, 0.29f, 0.35f, 1.f);

	// 函数：DistToTracksCm —— 返回 (X,Y) 到全部赛事赛道采样点的最小距离（cm），用于散布时避开赛道 ──
	float DistToTracksCm(float X, float Y)
	{
		float Best = TNumericLimits<float>::Max();
		for (int32 E = 0; E < FFuelEvents::Count(); ++E)
		{
			const FTrackData& T = FFuelTracks::Get(E);
			for (const FVector& P : T.Samples)
			{
				const float DX = P.X - X, DY = P.Y - Y;
				Best = FMath::Min(Best, DX * DX + DY * DY);
			}
		}
		return FMath::Sqrt(Best);
	}

	// 函数：BiomeInMask —— 群系是否命中掩码：Mask==15 全选；Hub/Dunes=位0(1)、Canyon=位1(2)、Basalt=位2(4)、Alpine=位3(8) ──
	bool BiomeInMask(EFuelBiome B, int32 Mask)
	{
		if (Mask == 15) return true;
		int32 Bit = 1;
		switch (B)
		{
		case EFuelBiome::Hub:
		case EFuelBiome::Dunes: Bit = 1; break;
		case EFuelBiome::Canyon: Bit = 2; break;
		case EFuelBiome::Basalt: Bit = 4; break;
		case EFuelBiome::Alpine: Bit = 8; break;
		}
		return (Mask & Bit) != 0;
	}
}

// 构造函数：创建根组件 SceneRoot、地形网格 TerrainMesh（ProceduralMesh，无碰撞、Movable、同步烘焙 bUseAsyncCooking=false）、
// 3 条路线带 RouteMeshes[0..2] 与左右检查点信号柱 GatePylonL/R（均无碰撞、Movable）──
AFuelPrimeMap::AFuelPrimeMap()
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("PrimeRoot"));
	RootComponent = SceneRoot;

	TerrainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TerrainMesh"));
	TerrainMesh->SetupAttachment(SceneRoot);
	TerrainMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TerrainMesh->SetMobility(EComponentMobility::Movable);
	// ── 地形网格：不做异步碰撞烘焙（地形无物理碰撞），路线带与信号柱只做视觉/手动碰撞 ──
	TerrainMesh->bUseAsyncCooking = false;
	// P77 VSM 溢出修复：旧 PrimeRidge 地形是 2km 单 primitive 程序化网格，交给 VSM 静态页缓存，避免每帧按 Movable 重判脏
	TerrainMesh->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;

	const TCHAR* RibbonNames[3] = { TEXT("RouteRibbon0"), TEXT("RouteRibbon1"), TEXT("RouteRibbon2") };
	for (int32 I = 0; I < 3; ++I)
	{
		UProceduralMeshComponent* R = CreateDefaultSubobject<UProceduralMeshComponent>(RibbonNames[I]);
		R->SetupAttachment(SceneRoot);
		R->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		R->SetMobility(EComponentMobility::Movable);
		// P77 VSM 溢出修复：路线带是紧贴地表的扁平条带，不投影（原本默认投影会作为非 Nanite 巨大程序化网格挤占 VSM marking 队列）
		R->SetCastShadow(false);
		RouteMeshes.Add(R);
	}

	GatePylonL = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GatePylonL"));
	GatePylonL->SetupAttachment(SceneRoot);
	GatePylonL->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GatePylonL->SetMobility(EComponentMobility::Movable);
	GatePylonR = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GatePylonR"));
	GatePylonR->SetupAttachment(SceneRoot);
	GatePylonR->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GatePylonR->SetMobility(EComponentMobility::Movable);
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::Build
// 作用：构建整个 Prime Ridge 世界：地形 → 每个赛事（最多 3 条）的路线带 → 节庆中心与地标道具 + 碰撞 → 燃料缓存 → 群系散布。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::Build(AFuelWorld* InHost)
{
	Host = InHost;
	BuildTerrain();
	for (int32 I = 0; I < FFuelEvents::Count() && I < RouteMeshes.Num(); ++I) BuildRouteRibbon(I);
	BuildProps();
	BuildCaches();
	BuildScatter();
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::ShowRoute
// 作用：切换路线带可见性：EventIdx=-1（自由漫游/菜单背景）只显示 0 号路线带；EventIdx>=0 只显示对应编号路线带。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::ShowRoute(int32 EventIdx)
{
	for (int32 I = 0; I < RouteMeshes.Num(); ++I)
	{
		if (!RouteMeshes[I]) continue;
		bool bShow = false;
		if (EventIdx == -1) bShow = (I == 0);   // free roam / menu backdrop: show the primary road only
		else if (EventIdx >= 0) bShow = (I == EventIdx);
		RouteMeshes[I]->SetVisibility(bShow);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::UpdateCheckpointPylons
// 作用：更新检查点信号柱——放到控制点两侧横向 ±16.5m 处（偏航沿控制点方向），仅非起点控制点且非开放路线且 bVisible 时显示；
//   同时按网格包围盒把两个圆柱碰撞体（PylonColliderL/R）的位置/ZMin/ZMax 同步到当前柱体，并用 bEnabled=bGateShow
//   控制其是否实心（隐藏时禁用）。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::UpdateCheckpointPylons(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	const FVector CP = FFuelTracks::ControlPosCm(EventIdx, ControlIdx);
	const FVector D = FFuelTracks::ControlDir(EventIdx, ControlIdx);
	const FVector Rt(-D.Y, D.X, 0.f);
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
	// ── 显示条件：可见 + 非起点控制点（起点由发车龙门负责）+ 非开放路线 ──
	const bool bGateShow = bVisible && ControlIdx != 0 && !FFuelTracks::IsOpen(EventIdx);
	if (GatePylonL && GatePylonR)
	{
		GatePylonL->SetWorldLocationAndRotation(CP - Rt * 1650.f, FRotator(0.f, Yaw, 0.f));
		GatePylonR->SetWorldLocationAndRotation(CP + Rt * 1650.f, FRotator(0.f, Yaw, 0.f));
		GatePylonL->SetVisibility(bGateShow);
		GatePylonR->SetVisibility(bGateShow);
		// Keep the pylon colliders on the active checkpoint (solid only while the pylons are shown).
		// ── SyncPylonCollider：把碰撞体中心移到柱体网格包围盒原点经组件变换后的位置，ZMin/ZMax 按半高计算，启用状态跟随 bGateShow ──
		auto SyncPylonCollider = [&](int32 ColIdx, UStaticMeshComponent* Pylon)
		{
			if (!Host || !Host->Colliders.IsValidIndex(ColIdx) || !Pylon || !Pylon->GetStaticMesh()) return;
			const FBoxSphereBounds LB = Pylon->GetStaticMesh()->GetBounds();
			const FTransform Xf = Pylon->GetComponentTransform();
			AFuelWorld::FFuelCollider& C = Host->Colliders[ColIdx];
			C.Center = Xf.TransformPosition(LB.Origin);
			C.ZMin = C.Center.Z - C.HalfExt.Z;
			C.ZMax = C.Center.Z + C.HalfExt.Z;
			// ── 信号柱隐藏时碰撞体同步禁用 ──
			C.bEnabled = bGateShow;
		};
		SyncPylonCollider(PylonColliderL, GatePylonL);
		SyncPylonCollider(PylonColliderR, GatePylonR);
	}
}

// =================================================================================================
// Fuel caches
// =================================================================================================
// 函数：GetCachePosition —— 返回第 Index 个燃料缓存的世界坐标，序号无效返回零向量 ──
FVector AFuelPrimeMap::GetCachePosition(int32 Index) const
{
	return CachePositions.IsValidIndex(Index) ? CachePositions[Index] : FVector::ZeroVector;
}

// 函数：SetCachesVisible —— 总开关：显示所有尚未收集的缓存，已收集的保持隐藏 ──
void AFuelPrimeMap::SetCachesVisible(bool bVisible)
{
	for (int32 I = 0; I < CacheComponents.Num(); ++I)
	{
		if (CacheComponents[I]) CacheComponents[I]->SetVisibility(bVisible && !(CacheCollected.IsValidIndex(I) && CacheCollected[I]));
	}
}

// 函数：CollectCache —— 标记第 Index 个缓存已收集并隐藏其组件 ──
void AFuelPrimeMap::CollectCache(int32 Index)
{
	if (CacheCollected.IsValidIndex(Index))
	{
		CacheCollected[Index] = true;
		if (CacheComponents.IsValidIndex(Index) && CacheComponents[Index]) CacheComponents[Index]->SetVisibility(false);
	}
}

// 函数：SetCacheCollectedMask —— 按位掩码恢复收集状态（供读档使用；可见性随后由 SetCachesVisible 统一刷新）──
void AFuelPrimeMap::SetCacheCollectedMask(int32 Mask)
{
	for (int32 I = 0; I < CacheCollected.Num(); ++I) CacheCollected[I] = (Mask & (1 << I)) != 0;
}

// =================================================================================================
// Terrain + circuit ribbons
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::BuildTerrain
// 作用：生成 Prime Ridge 程序化地形网格并写入 TerrainMesh 的 Section 0（M_Terrain 材质）。
// 流程：Cells=FuelConst::TerrainCells，V=Cells+1，Half=WorldHalfCm，Step=2·Half/Cells；先预热地形采样单例；
//   第 1 遍 ParallelFor 按行填高度/顶点/UV(X/800,Y/800)/顶点色；第 2 遍 ParallelFor 用相邻高度差求法线（边界夹紧）；
//   第 3 遍 ParallelFor 填三角形（每格 6 索引：A,C,B / B,C,D，朝上）；清空后写入 Section 0 并设材质 M_Terrain。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::BuildTerrain()
{
	using namespace FuelPrimeLocal;
	UProceduralMeshComponent* P = TerrainMesh;
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Terrain.M_Terrain"));
	if (TerrainMat) P->SetMaterial(0, TerrainMat);

	const int32 Cells = FuelConst::TerrainCells;
	const int32 V = Cells + 1;
	const float Half = FuelConst::WorldHalfCm;
	const float Step = (Half * 2.f) / static_cast<float>(Cells);
	// P8: row-parallel terrain baking. The samplers (HeightCm / ColorAt / NormalAt) are pure const reads once the
	// lazy singletons exist, so warm them on the game thread and let every core fill its own rows; output arrays are
	// pre-sized and index-written, so the result is identical to the old single-threaded loop (~2 s -> ~0.3 s).
	{
		// ── P8：先在游戏线程预热 HeightCm/ColorAt/NormalAt 的懒加载单例，随后多核按行并行填充；输出数组预分配、按索引写入，结果与单线程完全一致（约 2s→0.3s）──
		FFuelTerrain::HeightCm(0.f, 0.f);
		FFuelTerrain::ColorAt(0.f, 0.f);
		FFuelTerrain::NormalAt(0.f, 0.f);
	}
	const int32 NumV = V * V;
	TArray<float> Zs;
	Zs.SetNumUninitialized(NumV);
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<int32> Tris;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.SetNumUninitialized(NumV); Normals.SetNumUninitialized(NumV); UVs.SetNumUninitialized(NumV); Colors.SetNumUninitialized(NumV);
	ParallelFor(V, [&](int32 IY)
	{
		const float Y = -Half + IY * Step;
		for (int32 IX = 0; IX < V; ++IX)
		{
			const float X = -Half + IX * Step;
			const int32 Idx = IY * V + IX;
			// ── 顶点：世界坐标 (X,Y,HeightCm)，UV 每 800cm 重复一次，顶点色取 FFuelTerrain::ColorAt（群系/坡度着色）──
			const float Z = FFuelTerrain::HeightCm(X, Y);
			Zs[Idx] = Z;
			Verts[Idx] = FVector(X, Y, Z);
			UVs[Idx] = FVector2D(X / 800.f, Y / 800.f);
			Colors[Idx] = FFuelTerrain::ColorAt(X, Y);
		}
	});
	ParallelFor(V, [&](int32 IY)
	{
		const int32 IYD = FMath::Max(IY - 1, 0), IYU = FMath::Min(IY + 1, V - 1);
		for (int32 IX = 0; IX < V; ++IX)
		{
			const int32 IXL = FMath::Max(IX - 1, 0), IXR = FMath::Min(IX + 1, V - 1);
			const float DZx = (Zs[IY * V + IXR] - Zs[IY * V + IXL]) / (Step * (IXR - IXL));
			const float DZy = (Zs[IYU * V + IX] - Zs[IYD * V + IX]) / (Step * (IYU - IYD));
			// ── 法线：用左右/上下相邻顶点高度做中心差分求梯度，法线 = normalize(-dZ/dx, -dZ/dy, 1) ──
			Normals[IY * V + IX] = FVector(-DZx, -DZy, 1.f).GetSafeNormal();
		}
	});
	// ── 三角形索引：每格两个朝上三角形 (A,C,B)(B,C,D)，按行并行写入 ──
	Tris.SetNumUninitialized(Cells * Cells * 6);
	ParallelFor(Cells, [&](int32 IY)
	{
		int32* Row = &Tris[IY * Cells * 6];
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const int32 A = IY * V + IX;
			const int32 B = A + 1;
			const int32 C = A + V;
			const int32 D = C + 1;
			int32* T = Row + IX * 6;
			T[0] = A; T[1] = C; T[2] = B;
			T[3] = B; T[4] = C; T[5] = D;
		}
	});
	P->ClearAllMeshSections();
	// ── 清空旧段后写入 Section 0，并再次设置材质 M_Terrain（TerrainMat 缺失时为默认材质）──
	P->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (TerrainMat) P->SetMaterial(0, TerrainMat);
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::BuildRouteRibbon
// 作用：为赛事 EventIdx 生成 16m 宽的赛道路面带网格（PR 赛道专用，ProceduralMesh）。
// 流程：Event 0 若为开放路线直接返回（属西奈）；取路线采样点 Samples/SampleDirs → 每点左右各 ±800cm 两顶点，
//   Z = 地形高度 + 15cm + EventIdx×5cm（各赛事微调抬升避免重叠闪烁），法线取地形法线，U=累计里程/650cm、V=0/1，
//   白色顶点色 → 相邻采样点（首尾环绕 J=(I+1)%N）组成两三角形 (A,B,C)(B,D,C)，绕序保证正面朝上 →
//   套 M_Track 的 MID 并按赛事设 Tint（0 沙色 / 1 深灰 / 2 雪白），MID 记录到 RouteMIDs。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::BuildRouteRibbon(int32 EventIdx)
{
	if (!RouteMeshes.IsValidIndex(EventIdx)) return;
	// ── Event 0 开放路线是西奈沙漠拉力赛，由 AFuelSinaiMap 绘制，这里跳过 ──
	if (EventIdx == 0 && FFuelTracks::IsOpen(0)) return; // Event 0 (open route) is the Sinai ribbon, owned by AFuelSinaiMap
	const FTrackData& T = FFuelTracks::Get(EventIdx);
	const int32 N = T.Samples.Num();
	if (N < 2) return;
	const float HalfWidth = 800.f;
	TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(N * 2);
	for (int32 I = 0; I < N; ++I)
	{
		const FVector& P = T.Samples[I];
		const FVector& D = T.SampleDirs[I];
		const FVector R(-D.Y, D.X, 0.f);
		const FVector Lft = P - R * HalfWidth;
		const FVector Rgt = P + R * HalfWidth;
		// ── 左右边缘顶点：随地形高度抬升 15cm + 赛事序号×5cm；U=累计里程/650cm，V=左 0 右 1 ──
		const float ZL = FFuelTerrain::HeightCm(Lft.X, Lft.Y) + 15.f + EventIdx * 5.f;
		const float ZR = FFuelTerrain::HeightCm(Rgt.X, Rgt.Y) + 15.f + EventIdx * 5.f;
		Verts.Add(FVector(Lft.X, Lft.Y, ZL));
		Verts.Add(FVector(Rgt.X, Rgt.Y, ZR));
		Normals.Add(FFuelTerrain::NormalAt(Lft.X, Lft.Y));
		Normals.Add(FFuelTerrain::NormalAt(Rgt.X, Rgt.Y));
		// ── U 沿赛道累计里程每 6.5m 重复一次 ──
		const float U = T.SampleDistances[I] / 650.f;
		UVs.Add(FVector2D(U, 0.f));
		UVs.Add(FVector2D(U, 1.f));
		Colors.Add(FLinearColor::White);
		Colors.Add(FLinearColor::White);
	}
	for (int32 I = 0; I < N; ++I)
	{
		const int32 J = (I + 1) % N;
		const int32 A = I * 2, B = I * 2 + 1, C = J * 2, D = J * 2 + 1;
		// Winding must match the terrain so the ribbon's front face points up (+Z, left-handed UE).
		Tris.Add(A); Tris.Add(B); Tris.Add(C);
		// ── 绕序与地形一致，使路线带正面朝上（UE 左手系）+Z ──
		Tris.Add(B); Tris.Add(D); Tris.Add(C);
	}
	UProceduralMeshComponent* M = RouteMeshes[EventIdx];
	M->ClearAllMeshSections();
	M->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Track.M_Track"));
	if (Mat)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, this);
		// ── 三条赛道配色：0 沙色（风暴）、1 深灰（…）、2 雪白（白障）；乘到 MID 的 Tint 参数 ──
		const FLinearColor Tints[3] = { FLinearColor(0.82f, 0.64f, 0.42f), FLinearColor(0.31f, 0.31f, 0.30f), FLinearColor(0.78f, 0.85f, 0.95f) };
		MID->SetVectorParameterValue(TEXT("Tint"), Tints[FMath::Clamp(EventIdx, 0, 2)]);
		M->SetMaterial(0, MID);
		RouteMIDs.Add(MID);
	}
}

// =================================================================================================
// Prime Ridge festival hub + world landmarks + scene collision for every PR prop
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::BuildProps
// 作用：布置 Prime Ridge 节庆中心枢纽、世界地标、赛道旁广告牌、检查点信号柱，并为这些道具注册场景碰撞。
// 流程：记录 PropStart=当前 PropComponents 数 → 以 H0=(0,-2000,地形高) 为原点、D0=(140,-110) 归一化为前向、R0 为右向：
//   发车龙门 SM_StartGate；展示区（HeroPos）后方的巨幅 FUEL 广告牌 SM_Billboard_01 与补给站 SM_Refuel（朝 H0）；
//   3 个普通集装箱 + 6 个 0.28 倍小集装箱沿车道夹道；世界地标：两座砂岩拱门 SM_Arch_01、两座电台塔 SM_RadioTower、
//   天文台 SM_Observatory；6 座山脊风力发电机（Y>360 的高山群系用高山岩 1.35 倍，其余沙岩 1.15 倍）；
//   6 块赛道旁广告牌（面向来车，位于控制点前 35m、横向 ±30..33m）；加载检查点信号柱网格 SM_FlarePylon 并缩放 1.25，初始隐藏；
//   然后从 PropStart 遍历新建道具按网格名注册碰撞（详见循环内各分支）；最后为两根信号柱注册默认禁用的圆柱碰撞体并记录索引。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::BuildProps()
{
	using namespace FuelPrimeLocal;
	// ── 记录本函数开始前已有的道具数量：循环结束后只对 PropStart 之后（即 PR 自己创建）的道具注册碰撞 ──
	const int32 PropStart = Host ? Host->PropComponents.Num() : 0;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	const FLinearColor Cyan(0.1f, 0.65f, 1.0f, 1.f);
	const FLinearColor Red(1.0f, 0.05f, 0.02f, 1.f);

	// Prime Ridge hub anchor (fixed: Event 0 is now the Sinai rally map, far east of the Ridge).
	// ── 枢纽锚点：H0=(0,-2000,地形高)，朝向 D0=(140,-110) 归一化，R0 为其右向；Yaw0 为 D0 的偏航角 ──
	const FVector D0 = FVector(140.f, -110.f, 0.f).GetSafeNormal();
	const FVector H0 = FVector(0.f, -2000.f, FFuelTerrain::HeightCm(0.f, -2000.f));
	const FVector R0(-D0.Y, D0.X, 0.f);
	const float Yaw0 = FMath::RadiansToDegrees(FMath::Atan2(D0.Y, D0.X));

	// Festival hub / start-finish gantry
	// ── 节庆中心发车龙门（起终点门架），位于 H0 ──
	Host->SpawnPropAt(Path(TEXT("SM_StartGate")), H0, FRotator(0.f, Yaw0, 0.f), 1.0f, DarkRock, OrangeNeon, false);

	// Hero showcase backdrop: a huge FUEL billboard and a refuel outpost behind the display pad.
	// ── 展示区：主视觉道具位 HeroPos 后方右侧 27m 处立巨幅 FUEL 广告牌 Billboard_01（朝向 H0）、右 45m 后 37m 处放补给站 Refuel（朝向 H0）──
	const FVector HeroPos = H0 + R0 * 2700.f + D0 * 150.f;
	const FVector BillboardPos = H0 + R0 * 6100.f + D0 * 750.f;
	{
		FVector F = (H0 - BillboardPos).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F.Y, F.X));
		Host->SpawnProp(Path(TEXT("SM_Billboard_01")), BillboardPos, Yaw, 1.08f, SandRock, OrangeNeon, true);
	}
	{
		const FVector StationPos = H0 + R0 * 4500.f - D0 * 3700.f;
		FVector F = (H0 - StationPos).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F.Y, F.X));
		Host->SpawnProp(Path(TEXT("SM_Refuel")), StationPos, Yaw, 1.05f, SandRock, OrangeNeon, true);
	}
	// Cargo containers and concrete barriers around camp
	// ── 营地集装箱：3 个大集装箱 + 6 个 0.28 倍小集装箱沿车道两侧对称排开（每侧 3 个，前向 9m/17.5m/26m、横向 ±12.5m）──
	Host->SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 3900.f - D0 * 1100.f, Yaw0 + 200.f, 1.0f, SandRock, OrangeNeon);
	Host->SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 4220.f - D0 * 1250.f, Yaw0 + 245.f, 1.0f, SandRock, Cyan);
	Host->SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 1250.f - D0 * 2700.f, Yaw0 + 120.f, 1.0f, SandRock, Red);
	for (int32 I = 0; I < 6; ++I)
	{
		const float Side = (I < 3) ? -1.f : 1.f;
		const int32 K = I % 3;
		const FVector P = H0 + D0 * (900.f + K * 850.f) + R0 * (Side * 1250.f);
		Host->SpawnProp(Path(TEXT("SM_Container")), P, Yaw0 + 90.f + K * 12.f, 0.28f, SandRock, (I & 1) ? Cyan : OrangeNeon);
	}

	// World landmarks
	// ── 世界地标：两座砂岩拱门（2.5/2.15 倍）、两座电台塔、一座天文台、另一座小电台塔（位置为米制坐标×100）──
	Host->SpawnProp(Path(TEXT("SM_Arch_01")), FVector(-59000.f, -23000.f, 0.f), 38.f, 2.5f, RedRock, OrangeNeon, true);
	Host->SpawnProp(Path(TEXT("SM_Arch_01")), FVector(43000.f, -61000.f, 0.f), -25.f, 2.15f, SandRock, OrangeNeon, true);
	Host->SpawnProp(Path(TEXT("SM_RadioTower")), FVector(-33000.f, 98000.f, 0.f), 15.f, 1.65f, AlpineRock, Red, true, 0.f, true);
	Host->SpawnProp(Path(TEXT("SM_Observatory")), FVector(52000.f, 85000.f, 0.f), 205.f, 1.35f, AlpineRockSnow, Cyan, true, 0.f, true);
	Host->SpawnProp(Path(TEXT("SM_RadioTower")), FVector(69500.f, 25500.f, 0.f), -40.f, 1.05f, DarkRock, Red, true, 0.f, false);

	// Wind turbines along ridges
	// ── 6 座山脊风机（坐标 m）；Y>360m 的高山群系用高山岩且放大到 1.35 倍，其余沙岩 1.15 倍，朝向各异 ──
	const FVector2D Turbines[] = { {-690, 300}, {-730, -40}, {620, 900}, {680, 150}, {-100, -680}, {-610, 470} };
	for (int32 I = 0; I < 6; ++I)
	{
		const bool bAlpine = Turbines[I].Y > 360.f;
		Host->SpawnProp(Path(TEXT("SM_WindTurbine")), FVector(Turbines[I].X * 100.f, Turbines[I].Y * 100.f, 0.f), 20.f + I * 57.f, bAlpine ? 1.35f : 1.15f, bAlpine ? AlpineRock : SandRock, Cyan, true, 0.f, bAlpine);
	}

	// Trackside billboards, facing approaching racers
	// ── 局部 TrackBillboard：在赛事 EventIdx 的第 Ctrl 个控制点前 35m、横向 SideMeters 米处放一块面向来车的广告牌 ──
	auto TrackBillboard = [&](int32 EventIdx, int32 Ctrl, float SideMeters, const TCHAR* Mesh, float Scale, const FLinearColor& Rock)
	{
		const FVector CP = FFuelTracks::ControlPosCm(EventIdx, Ctrl);
		const FVector D = FFuelTracks::ControlDir(EventIdx, Ctrl);
		const FVector Rt(-D.Y, D.X, 0.f);
		const FVector P = CP + Rt * (SideMeters * 100.f) - D * 3500.f;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(-D.Y, -D.X));
		Host->SpawnProp(Path(Mesh), P, Yaw, Scale, Rock, OrangeNeon, true);
	};
	TrackBillboard(1, 4, 32.f, TEXT("SM_Billboard_02"), 0.95f, RedRock);
	TrackBillboard(1, 7, -31.f, TEXT("SM_Billboard_03"), 0.95f, RedRock);
	TrackBillboard(1, 3, 33.f, TEXT("SM_Billboard_02"), 0.95f, DarkRock);
	TrackBillboard(2, 7, -30.f, TEXT("SM_Billboard_01"), 0.95f, DarkRock);
	TrackBillboard(2, 3, 31.f, TEXT("SM_Billboard_03"), 0.95f, AlpineRock);
	TrackBillboard(2, 8, -30.f, TEXT("SM_Billboard_02"), 0.95f, AlpineRock);

	// Checkpoint pylons
	// ── 检查点信号柱：两柱共用 SM_FlarePylon，缩放 1.25，套沙岩+橙霓虹调色板，初始隐藏（由 UpdateCheckpointPylons 摆放）──
	if (UStaticMesh* PylonMesh = LoadObject<UStaticMesh>(nullptr, *Path(TEXT("SM_FlarePylon"))))
	{
		GatePylonL->SetStaticMesh(PylonMesh);
		GatePylonR->SetStaticMesh(PylonMesh);
		Host->ApplyPalette(GatePylonL, SandRock, OrangeNeon, false);
		Host->ApplyPalette(GatePylonR, SandRock, OrangeNeon, false);
		GatePylonL->SetWorldScale3D(FVector(1.25f));
		GatePylonR->SetWorldScale3D(FVector(1.25f));
	}
	GatePylonL->SetVisibility(false);
	GatePylonR->SetVisibility(false);

	// ---------------------------------------------------------------------------------------------------------
	// Scene collision for every Prime Ridge prop (this function only creates PR props; Sinai props come later).
	// ---------------------------------------------------------------------------------------------------------
	// ── 为每个 PR 道具注册场景碰撞：按网格名分别处理（只让真正挡路的部分实心，门洞/牌面下方保持可通行）──
	for (int32 I = PropStart; I < Host->PropComponents.Num(); ++I)
	{
		UStaticMeshComponent* C = Host->PropComponents[I];
		if (!C || !C->GetStaticMesh()) continue;
		const FString Name = C->GetStaticMesh()->GetName();
		const FBoxSphereBounds LB = C->GetStaticMesh()->GetBounds();
		const FTransform Xf = C->GetComponentTransform();
		const FVector S = Xf.GetScale3D().GetAbs();
		const float Sc = FMath::Max3(S.X, S.Y, S.Z);
		// ── 发车龙门：只让两条塔腿实心（柱脚 3×3m，跨度 15.2m）──
		if (Name == TEXT("SM_StartGate"))
		{
			// Festival start gantry: only the two pylon legs (plinth 3x3 m at span 15.2 m) are solid.
			Host->RegisterGantryLegs(C, 15.2f, 1.55f, 1.70f, 11.0f);
		}
		// ── 砂岩拱门：两条岩腿实心（半跨 9.5m），门洞可通行 ──
		else if (Name == TEXT("SM_Arch_01"))
		{
			// Natural sandstone arch: two rock legs at half-span 9.5 m; the opening stays drivable.
			Host->RegisterGantryLegs(C, 8.9f, 2.3f, 2.3f, 8.6f);
		}
		// ── 高位广告牌：只让支撑立柱实心，牌面下方空间开放 ──
		else if (Name.StartsWith(TEXT("SM_Billboard")))
		{
			// Elevated billboards: the support posts are solid, the space under the panel stays open.
			Host->RegisterBillboardPosts(C);
		}
		// ── 风力发电机：只注册塔基圆柱碰撞（250cm×最大水平缩放半径，半高=包围盒 Z 半高×缩放），叶轮半径很大不能变成隐形墙 ──
		else if (Name == TEXT("SM_WindTurbine"))
		{
			// Tower base only (the rotor radius is huge and must not become an invisible wall).
			const float HalfZ = LB.BoxExtent.Z * S.Z;
			const FVector Base = Xf.GetLocation();
			Host->AddRoundCollider(FVector(Base.X, Base.Y, Base.Z + HalfZ), 250.f * FMath::Max(S.X, S.Y), HalfZ);
		}
		// ── 电台塔：按包围盒水平半径×0.72 注册圆柱碰撞 ──
		else if (Name == TEXT("SM_RadioTower"))
		{
			const float R = FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y) * 0.72f;
			Host->RegisterPropRoundCollider(C, R);
		}
		// ── 0.28 倍的小集装箱足够轻，可被撞飞（RegisterPropKnockable，85 半径）──
		else if (Name == TEXT("SM_Container") && Sc < 0.5f)
		{
			// The 0.28-scale cargo boxes lining the hub lane are small enough to be sent flying.
			Host->RegisterPropKnockable(C, 85.f);
		}
		else
		{
			// Refuel station, cargo containers, observatory: solid oriented boxes from their mesh bounds.
			// ── 其余（补给站、大集装箱、天文台等）：按网格包围盒 + 组件变换注册有向盒碰撞 ──
			Host->RegisterPropCollider(C);
		}
	}
	// Checkpoint flare pylons: colliders follow the active checkpoint (disabled while hidden).
	// ── 信号柱圆柱碰撞体：默认禁用（-1 索引占位、bEnabled=false），位置由 UpdateCheckpointPylons 每帧同步 ──
	if (GatePylonL && GatePylonL->GetStaticMesh())
	{
		const FBoxSphereBounds LB = GatePylonL->GetStaticMesh()->GetBounds();
		PylonColliderL = Host->AddRoundCollider(FVector::ZeroVector, LB.BoxExtent.X * 1.25f * 0.9f, LB.BoxExtent.Z * 1.25f, -1, false);
		PylonColliderR = Host->AddRoundCollider(FVector::ZeroVector, LB.BoxExtent.X * 1.25f * 0.9f, LB.BoxExtent.Z * 1.25f, -1, false);
	}
}

// =================================================================================================
// Fuel caches + biome scatter
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::BuildCaches
// 作用：在 12 个固定坐标（CacheMeters，单位米）生成 1.55 倍缩放的 SM_FuelCache 燃料缓存（随机偏航 25°+I×31°），
//   记录世界坐标与未收集标记，组件初始隐藏（进入自由漫游后由 SetCachesVisible 显示）。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::BuildCaches()
{
	// ── 12 个燃料缓存固定坐标（米，相对 PR 世界原点）──
	const FVector2D CacheMeters[] = {
		{35, -52}, {112, -148}, {-590, -230}, {-640, 50}, {-438, -528}, {430, -612},
		{-60, -760}, {512, 360}, {700, 240}, {345, 700}, {520, 850}, {-330, 980}
	};
	CachePositions.Reset();
	CacheCollected.Reset();
	CacheComponents.Reset();
	const FString CachePath = TEXT("/Game/FuelRace/Meshes/SM_FuelCache.SM_FuelCache");
	for (int32 I = 0; I < UE_ARRAY_COUNT(CacheMeters); ++I)
	{
		const FVector P(CacheMeters[I].X * 100.f, CacheMeters[I].Y * 100.f, FFuelTerrain::HeightCm(CacheMeters[I].X * 100.f, CacheMeters[I].Y * 100.f));
		CachePositions.Add(P);
		CacheCollected.Add(false);
		UStaticMeshComponent* C = Host->SpawnPropAt(CachePath, P, FRotator(0.f, 25.f + I * 31.f, 0.f), 1.55f, FuelPrimeLocal::SandRock, FuelPrimeLocal::OrangeNeon, false);
		if (C) { C->SetVisibility(false); CacheComponents.Add(C); }
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::MakeScatterISM
// 作用：为群系散布创建一个 UInstancedStaticMeshComponent（Movable、无碰撞、不产生重叠、投影）：
//   加载 MeshPath 网格（失败返回 nullptr）→ 注册/挂到 SceneRoot → MatKey=="Rock" 时直接用 Host->GetPaletteMID("Rock",...)
//   给所有材质槽上色，否则 Host->ApplyPalette(ISM, RockColor, 橙霓虹, bSnowCap) → 加入 ScatterISMs 并返回。
// ----------------------------------------------------------------------------
UInstancedStaticMeshComponent* AFuelPrimeMap::MakeScatterISM(const FString& MeshPath, const FString& MatKey, const FLinearColor& RockColor, bool bSnowCap, const FLinearColor& FoliageColor)
{
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *MeshPath);
	// ── 网格加载失败直接返回空 ──
	if (!SM) return nullptr;
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	// ── 散布实例组件统一投影、无碰撞、不产生重叠事件 ──
	ISM->SetCastShadow(true);
	// Single-slot rocks can skip the slot-name dance and take the exact rock material.
	// ── 单槽岩石：跳过槽名匹配直接取岩石母材质 MID；其余（植物等）走 ApplyPalette 按网格自动匹配材质槽 ──
	if (MatKey == TEXT("Rock"))
	{
		if (UMaterialInstanceDynamic* MID = Host->GetPaletteMID(TEXT("Rock"), RockColor, FuelPrimeLocal::OrangeNeon, bSnowCap))
		{
			const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
			for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
		}
	}
	else
	{
		Host->ApplyPalette(ISM, RockColor, FuelPrimeLocal::OrangeNeon, bSnowCap);
	}
	// ── 登记到 ScatterISMs 并返回 ──
	ScatterISMs.Add(ISM);
	return ISM;
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::ScatterInstances
// 作用：在 Prime Ridge 中心 (0,-2000) 周围面积均匀（半径平方根采样）的环带 [MinDistM,MaxDistM] 内撒 Count 个实例。
// 流程：固定随机种子 Seed；最多尝试 Count×40 次——随机角度+半径 → 跳过超出世界边界 ±1070m、群系不在 BiomeMask、
//   距中心 <190m（枢纽空地）、距任何赛道 <MinTrackDistance 的点 → 取地形高度，缩放 = 随机(MinScale,MaxScale)×(1..0.55 衰减)，
//   随机偏航，竖向缩放 0.88..1.12 随机，下沉(Alpine 18cm / 其余 12cm)×缩放 防浮空 → AddInstances →
//   按 ColliderKind 注册 ISM 碰撞（1=巨石 0.75×包围半径；2=树干/仙人掌柱 0.16×包围半径）。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance, int32 ColliderKind)
{
	if (!ISM) return;
	// ── 固定随机种子保证每次布局可复现 ──
	FRandomStream R(Seed);
	TArray<FTransform> Xf;
	Xf.Reserve(Count);
	int32 Tries = 0;
	// ── 散布中心：PR 节庆中心 H0=(0,-2000) ──
	const FVector2D Center(0.f, -2000.f);
	while (Xf.Num() < Count && Tries < Count * 40)
	{
		++Tries;
		const float Ang = R.FRandRange(0.f, 2.f * PI);
		const float DistM = FMath::Sqrt(R.FRandRange(MinDistM * MinDistM, MaxDistM * MaxDistM));
		const float X = Center.X + FMath::Cos(Ang) * DistM * 100.f;
		const float Y = Center.Y + FMath::Sin(Ang) * DistM * 100.f;
		// ── 越界丢弃（PR 世界半边长 1070m）──
		if (FMath::Abs(X) > 107000.f || FMath::Abs(Y) > 107000.f) continue;
		const EFuelBiome B = FFuelTerrain::BiomeAt(X, Y);
		// ── 群系过滤：只落在目标群系 ──
		if (!FuelPrimeLocal::BiomeInMask(B, BiomeMask)) continue;
		// Keep clearings free of oversized scatter around the hub.
		// ── 中心 190m 内为枢纽空地，不撒大型杂物 ──
		if (FVector2D::Distance(FVector2D(X, Y), Center) < 19000.f) continue;
		// ── 距任何赛道采样点 < MinTrackDistance 丢弃，保证路面干净 ──
		if (FuelPrimeLocal::DistToTracksCm(X, Y) < MinTrackDistance) continue;
		const float Ground = FFuelTerrain::HeightCm(X, Y);
		// ── 缩放：基础随机值×(1→0.55 偏小分布)，随机偏航；竖向再乘 0.88..1.12 随机比例 ──
		const float Scale = R.FRandRange(MinScale, MaxScale) * FMath::Lerp(1.f, 0.55f, FMath::Sqrt(R.FRand()));
		const float Yaw = R.FRandRange(0.f, 360.f);
		// ── 防浮空：高山群系下沉 18cm×缩放，其余 12cm×缩放 ──
		const float Sink = (B == EFuelBiome::Alpine ? 18.f : 12.f) * Scale;
		Xf.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, Y, Ground - Sink), FVector(Scale, Scale, Scale * R.FRandRange(0.88f, 1.12f))));
	}
	if (Xf.Num() > 0)
	{
		ISM->AddInstances(Xf, false, true, false);
		// Scene collision for scattered props: 1 = boulder (round, 0.75 x bounds radius), 2 = tree / cactus trunk.
		// ── 场景碰撞：1=巨石圆柱（0.75×包围半径），2=树干细柱（0.16×包围半径），0=不加碰撞（灌木等可穿过）──
		if (ColliderKind == 1) Host->RegisterISMColliders(ISM, Xf, true, 0.f, 0.75f);
		else if (ColliderKind == 2) Host->RegisterISMColliders(ISM, Xf, true, 0.f, 0.16f);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelPrimeMap::BuildScatter
// 作用：PR 世界群系散布总表：
//   1) SM_Rock_01..03 三种砂岩：Dunes/Hub(掩码1) 各 42 个 1.3..5.4 倍、Canyon(2) 30 个 1.8..6.2 倍、Basalt(4) 27 个 1.4..5.2 倍、
//      Alpine(8) 25 个 1.6..5.8 倍（带雪顶），全部注册巨石碰撞（Kind=1）；
//   2) 巨型岩石 SM_Rock_04 / 05：每个群系 5..7 个，缩放 7..18 倍，离中心 260..1000m，距赛道保持 9.5..10.5km 以上；
//   3) 植被：仙人掌（沙地群系，95 个）、松树（高山带雪，160 个）、枯树（Basalt 42 + Dunes 28）、灌木（掩码3=Dunes|Canyon，
//      170 个，无碰撞）；树/仙人掌注册细干碰撞（Kind=2）。
// ----------------------------------------------------------------------------
void AFuelPrimeMap::BuildScatter()
{
	using namespace FuelPrimeLocal;
	auto MP = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };

	// Sandstone ki
	for (int32 K = 1; K <= 3; ++K)
	{
		const FString P = MP(*FString::Printf(TEXT("SM_Rock_0%d"), K));
		// ── 砂岩 SM_Rock_01..03 的 4 群系配色散布（掩码 1/2/4/8，种子 100+K/200+K/300+K/400+K，距赛道 2.8..3.2km）──
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), SandRock, false), 42, 90.f, 1000.f, 1.3f, 5.4f, 1, 100 + K, 2800.f, 1);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), RedRock, false), 30, 160.f, 980.f, 1.8f, 6.2f, 2, 200 + K, 3200.f, 1);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), DarkRock, false), 27, 120.f, 950.f, 1.4f, 5.2f, 4, 300 + K, 3000.f, 1);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), AlpineRockSnow, true), 25, 140.f, 1040.f, 1.6f, 5.8f, 8, 400 + K, 3200.f, 1);
	}
	// Hero boulders 04 / 05
	// ── 巨型岩石 SM_Rock_04/05：7..18 倍特大缩放，离中心 260..1000m，距赛道 ≥9.5km，碰撞用巨石圆柱（Kind=1）──
	const FString GiantA = MP(TEXT("SM_Rock_04"));
	const FString GiantB = MP(TEXT("SM_Rock_05"));
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), SandRock, false), 7, 340.f, 1000.f, 7.f, 15.f, 1, 501, 9500.f, 1);
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), RedRock, false), 6, 280.f, 980.f, 7.f, 16.f, 2, 502, 10000.f, 1);
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), DarkRock, false), 5, 300.f, 920.f, 7.f, 14.f, 4, 503, 10000.f, 1);
	ScatterInstances(MakeScatterISM(GiantA, TEXT("Rock"), AlpineRockSnow, true), 6, 260.f, 1000.f, 8.f, 17.f, 8, 504, 10500.f, 1);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), SandRock, false), 6, 360.f, 1000.f, 7.f, 15.f, 1, 511, 9500.f, 1);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), RedRock, false), 6, 260.f, 980.f, 8.f, 17.f, 2, 512, 10000.f, 1);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), DarkRock, false), 5, 280.f, 920.f, 7.f, 15.f, 4, 513, 10000.f, 1);
	ScatterInstances(MakeScatterISM(GiantB, TEXT("Rock"), AlpineRock, true), 7, 260.f, 1000.f, 8.f, 18.f, 8, 514, 10500.f, 1);

	// Vegetation and desert details (trees / cacti collide with a thin trunk collider; scrub is soft and passable)
	// ── 植被与细节：仙人掌（沙地 95 个）/ 松树（高山带雪 160 个）/ 枯树（Basalt 42、Dunes 28）/ 灌木（掩码 3，170 个，无碰撞）──
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Cactus")), TEXT("Plant"), SandRock, false), 95, 80.f, 1000.f, 0.8f, 1.9f, 1, 601, 2300.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Pine")), TEXT("Plant"), AlpineRock, true), 160, 130.f, 1030.f, 0.85f, 1.9f, 8, 602, 2600.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_DeadTree")), TEXT("Plant"), RedRock, false), 42, 100.f, 1000.f, 0.8f, 1.7f, 6, 603, 2500.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_DeadTree")), TEXT("Plant"), SandRock, false), 28, 90.f, 1000.f, 0.7f, 1.4f, 1, 604, 2500.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Scrub")), TEXT("Plant"), SandRock, false), 170, 60.f, 1000.f, 0.7f, 1.5f, 3, 605, 1700.f, 0);
}