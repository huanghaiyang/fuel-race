// ============================================================================
// 文件：FuelSinaiTerrain.cpp
// 所属模块：西奈地图（地形、走廊细化网格、远景地平线陆地、红海海面）
// 文件职责：
//   1. BuildTerrain：生成西奈 40km×40km、2049² 顶点地形（材质 M_SinaiTerrain，顶点色×中性沙粒底图）：
//      - 预热懒加载单例（赛道库/高度场/路线几何）后在游戏线程外并行计算高度网格（行并行）；
//      - 8×8 分块并行生成每个分块的顶点/法线（中心差分）/切线与多通道 UV：UV0 世界平面米制（÷4200）、
//        UV1 沙丘/海岸权重、UV2 峡谷/干谷权重、UV3 盐碱/砾石权重、顶点色 RGB 基础色 + Alpha 碎石权重；
//      - 逐块创建 ProceduralMesh 组件（独立包围盒便于视锥/阴影裁剪），写完即释放临时数组，并打印各阶段耗时；
//   2. BuildCorridorMesh / BuildCorridorMeshForEvent：道路走廊细化条带（P0 起已永久退役，仅销毁旧分块并打印日志，
//      原实现保留在 #if 0 中备查——它曾悬在粗地形上方 4-6cm 并投出 200m 黑带）；
//   3. BuildHorizonLand：从 40km 边缘向 ±90km 延伸的低精度沙漠/海底裙边（4 条粗网格带）：
//      SkirtHeight 在边界处精确衔接地形边缘高度（海面低于 -70cm 则继续加深形成大陆架缓坡，陆地则向外延长起伏并
//      叠加沙丘链/岩山），避免高处俯瞰时方形地图像一块漂浮的板；无碰撞不投影；
//   4. BuildSea：红海海面：外圈 140km 深海环（低 4cm 防 z-fighting）+ 512² 内圈网格（仅输出海面及低滩涂单元）；
//      按 8 方向射线实测离岸距离着色（0.45km 浅绿松石 → 3km 中蓝 → 8km+ 深蓝，近岸 55m 白色浪花），
//      UV.x 存离岸公里数供 M_Sea 做破浪带，顶点色 A 存距离渐变；并行求高度/离岸距离/颜色。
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
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Async/ParallelFor.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"


// =================================================================================================
// Terrain / sea / road / overlays
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildTerrain
// 作用：构建西奈 40km×40km 基础地形（2049×2049 顶点，8×8 分块 ProceduralMesh，材质 M_SinaiTerrain）。
// 流程：1) 在游戏线程预热 FFuelTerrain 的懒加载单例（赛道库、高度场、每赛事路线几何），之后采样器即纯只读常量；
//   2) 阶段 1：ParallelFor 行并行计算高度网格 Zs（HeightCm）；
//   3) 阶段 2：ParallelFor 并行生成 64 个分块网格数据：顶点位置/高度、法线（左右/上下邻点中心差分归一化）、
//      平面 UV0（X/4200, Y/4200）保证切线 +X（否则分层法线贴图会发黑）、UV1/UV2/UV3 打包 6 个层权重、顶点色 Alpha=碎石权重；
//      每格两个三角形（A-C-B、B-C-D）；
//   4) 阶段 3（游戏线程）：销毁旧分块组件，逐个创建 ProceduralMeshComponent、CreateMeshSection 写入数据并赋材质，
//      写完立即释放分块临时数组；最后打印“高度/采样+法线/建段/总耗时”日志。
// 说明：P8 并行化前单线程约 13 秒，是全流程加载条中最大的热点。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildTerrain()
{
	using namespace FuelSinaiLocal;
	const double T0 = FPlatformTime::Seconds();
	// Sinai terrain uses its own vertex-colour x neutral sand-grain material (the PR M_Terrain detail is cracked
	// mud, which made every Sinai lowland read as a wadi).
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
	// ── 网格分辨率：Cells 格 × Cells 格（2049×2049 顶点），半边长 Half、原点 X 偏移 OX、格距 Step（约 19.5m）──
	const int32 Cells = FuelConst::SinaiTerrainCells;
	const int32 V = Cells + 1;
	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float Step = (Half * 2.f) / static_cast<float>(Cells);

	// P8 build-time optimization. The per-vertex samplers (Gaea height bilinear, 10-stage distance field, fbm
	// palette, layer weights) are pure const reads once the lazy singletons exist, so the 2049^2 grid is generated on
	// every core instead of one thread (single-threaded it was ~13 s of the loading bar). Warm the singletons on the
	// game thread first: track store, height field, per-event route geometry.
	{
		// ── 预热懒加载单例：层权重/颜色/抓地采样各调一次，确保后续并行线程只读常量 ──
		float WarmW[7];
		FFuelTerrain::SinaiLayerWeightsAt(OX, 0.f, WarmW);
		FFuelTerrain::SinaiColorAt(OX, 0.f);
		FFuelTerrain::SinaiGripAt(OX, 0.f);
	}

	// Phase 1: height grid (row-parallel).
	TArray<float> Zs;
	Zs.SetNumUninitialized(V * V);
	const float XBase = OX - Half;
	// ── 阶段 1：行并行计算 2049 行高度值 Zs[IY*V+IX] ──
	ParallelFor(V, [&Zs, V, XBase, Half, Step](int32 IY)
	{
		const float Y = -Half + IY * Step;
		float* Row = &Zs[IY * V];
		for (int32 IX = 0; IX < V; ++IX) Row[IX] = FFuelTerrain::HeightCm(XBase + IX * Step, Y);
	});
	const double T1 = FPlatformTime::Seconds();

	// Phase 2: per-chunk mesh arrays (64 chunks in parallel, straight from the height grid — no global vertex/UV
	// copies any more). 8x8 chunks over 40 km: each chunk owns 257^2 verts and independent bounds, so frustum
	// culling drops the 3/4 of the map behind/beside the camera and the shadow pass only rasterises nearby chunks.
	// ── 阶段 2：8×8 分块（每块 257² 顶点，独立包围盒便于视锥/阴影裁剪），64 块并行生成数据 ──
	const int32 CPS = 8;
	const int32 ChunkCells = Cells / CPS;
	const int32 CV = ChunkCells + 1;
	const int32 ChunkVerts = CV * CV;
	struct FChunkMeshData
	{
		TArray<FVector> Verts, Normals;
		TArray<FVector2D> UV0, UV1, UV2, UV3;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;
		TArray<int32> Tris;
	};
	TArray<FChunkMeshData> ChunkData;
	ChunkData.SetNum(CPS * CPS);
	ParallelFor(CPS * CPS, [&](int32 CI)
	{
		const int32 CX = CI % CPS, CY = CI / CPS;
		FChunkMeshData& D = ChunkData[CI];
		D.Verts.SetNumUninitialized(ChunkVerts); D.Normals.SetNumUninitialized(ChunkVerts);
		D.UV0.SetNumUninitialized(ChunkVerts); D.UV1.SetNumUninitialized(ChunkVerts);
		D.UV2.SetNumUninitialized(ChunkVerts); D.UV3.SetNumUninitialized(ChunkVerts);
		D.Colors.SetNumUninitialized(ChunkVerts); D.Tangents.SetNumUninitialized(ChunkVerts);
		D.Tris.Reserve(ChunkCells * ChunkCells * 6);
		const int32 X0 = CX * ChunkCells, Y0 = CY * ChunkCells;
		// World-planar UV0 => tangent +X, bitangent derived from the terrain normal. Without an explicit tangent the
		// procedural mesh tangent basis is degenerate and layered normal maps shade black.
		// ── 世界平面 UV0 对应切线 +X、副切线由地形法线推导；不显式给切线时 ProceduralMesh 切线基退化，分层法线贴图会发黑 ──
		const FProcMeshTangent FlatTan(FVector(1.f, 0.f, 0.f), false);
		for (int32 LY = 0; LY < CV; ++LY)
		{
			const int32 GIY = Y0 + LY;
			const float Y = -Half + GIY * Step;
			const int32 IYD = FMath::Max(GIY - 1, 0), IYU = FMath::Min(GIY + 1, V - 1);
			for (int32 LX = 0; LX < CV; ++LX)
			{
				const int32 GIX = X0 + LX;
				const float X = XBase + GIX * Step;
				const int32 LI = LY * CV + LX;
				D.Verts[LI] = FVector(X, Y, Zs[GIY * V + GIX]);
				// Seven terrain surface layers are packed for M_SinaiTerrain: Dune/Coast in UV1, Canyon/Wadi in
				// UV2, Salt/Gravel in UV3 and Rubble in vertex alpha. Base T_Sinai_Grain takes the rest.
				float W[7];
				// P8: fused sampler — weights + colour from one 10-stage distance pass (was 2x DistToStageM).
				FLinearColor C;
				// ── P8 融合采样：一次 10 赛段距离场同时得到 7 层权重 W[0..6] 与基础色 C（原为两次 DistToStageM）；Alpha = 碎石权重 W[6] ──
				FFuelTerrain::SinaiVertexAt(X, Y, W, C);
				C.A = FMath::Clamp(W[6], 0.f, 1.f);
				D.Colors[LI] = C;
				D.UV0[LI] = FVector2D(X / 4200.f, Y / 4200.f);
				D.UV1[LI] = FVector2D(W[0], W[1]);
				D.UV2[LI] = FVector2D(W[2], W[3]);
				D.UV3[LI] = FVector2D(W[4], W[5]);
				D.Tangents[LI] = FlatTan;
				const int32 IXL = FMath::Max(GIX - 1, 0), IXR = FMath::Min(GIX + 1, V - 1);
				const float DZx = (Zs[GIY * V + IXR] - Zs[GIY * V + IXL]) / (Step * static_cast<float>(IXR - IXL));
				const float DZy = (Zs[IYU * V + GIX] - Zs[IYD * V + GIX]) / (Step * static_cast<float>(IYU - IYD));
				// ── 法线：X/Y 方向中心差分（边界夹到 0..V-1）× -1 后与 +Z 合成归一化 ──
				D.Normals[LI] = FVector(-DZx, -DZy, 1.f).GetSafeNormal();
			}
		}
		for (int32 LY = 0; LY < ChunkCells; ++LY)
		{
			for (int32 LX = 0; LX < ChunkCells; ++LX)
			{
				const int32 A = LY * CV + LX, B = A + 1, C = A + CV, Dc = C + 1;
				D.Tris.Add(A); D.Tris.Add(C); D.Tris.Add(B);
				D.Tris.Add(B); D.Tris.Add(C); D.Tris.Add(Dc);
			}
		}
	});
	const double T2 = FPlatformTime::Seconds();

	// Phase 3: components + sections (game thread; UObject / render state work).
	// ── 阶段 3（游戏线程）：销毁旧分块，逐块创建 ProceduralMesh 组件并写入网格段 ──
	for (UProceduralMeshComponent* Chunk : TerrainChunks) { if (Chunk) Chunk->DestroyComponent(); }
	TerrainChunks.Reset();
	for (int32 CI = 0; CI < CPS * CPS; ++CI)
	{
		FChunkMeshData& D = ChunkData[CI];
		UProceduralMeshComponent* ChunkComp = NewObject<UProceduralMeshComponent>(this, NAME_None);
		AddInstanceComponent(ChunkComp);
		ChunkComp->SetupAttachment(SceneRoot);
		ChunkComp->RegisterComponent();
		ChunkComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ChunkComp->SetMobility(EComponentMobility::Movable);
		ChunkComp->bUseAsyncCooking = false;
		// ── P77 VSM 溢出修复：8×8 基础块每块 5 km，非 Nanite + 材质 WPO 下沉会把整张阴影页每帧判脏
		//    （单个 cull group 内大量 >8 页的 large marking job → 队列溢出回退单线程）。
		//    跑图时覆盖玩家 2.5 km 半径的 P71 细网格 NearTerrainMesh 在地表之上正确投影，基础面已被 WPO 沉到其下 10 m，
		//    因此基础块只做远景背景、不再参与投影。──
		ChunkComp->SetCastShadow(false);
		// ── 写入网格段（位置/三角形/法线/4 套 UV/顶点色/切线；不同步碰撞与烘焙）──
		ChunkComp->CreateMeshSection_LinearColor(0, D.Verts, D.Tris, D.Normals, D.UV0, D.UV1, D.UV2, D.UV3, D.Colors, D.Tangents, false, false);
		ChunkComp->SetMaterial(0, TerrainMat);
		TerrainChunks.Add(ChunkComp);
		// ── 网格段复制完成后立即释放该分块的临时数组（峰值内存减半）──
		D = FChunkMeshData(); // free the transient arrays as soon as the section copied them
	}
	const double T3 = FPlatformTime::Seconds();
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF Sinai terrain: height %.2fs, sample+normals %.2fs, mesh sections %.2fs, total %.2fs (%d verts, %d chunks)"),
		T1 - T0, T2 - T1, T3 - T2, T3 - T0, V * V, CPS * CPS);
	(void)TerrainMat;
}

// 走廊细化网格入口：为当前激活赛事调用 BuildCorridorMeshForEvent
void AFuelSinaiMap::BuildCorridorMesh()
{
	BuildCorridorMeshForEvent(FFuelTracks::GetActiveEvent());
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildCorridorMeshForEvent
// 作用：构建指定赛事的 ±100m 道路走廊细化条带。P0 修复后该条带已“永久退役”：它曾悬空在粗地形上方 4-6cm、
//   实际仍参与投影，从空中看沿每条路画出 200m 黑带（并被基础地形“穿洞”），且 2.5m 的行距无法跟随 19.5m 粗网格弦高；
//   路面本身已直接贴合 max(HeightCm, 粗网格 Z+9)+3..5cm，严格高于基础网格。本函数仅销毁旧分块、打印日志并返回；
//   原完整实现保留在下方 #if 0 中备查（如需恢复请连同阴影与高度问题一并评估）。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildCorridorMeshForEvent(int32 EvIdx)
{
	using namespace FuelSinaiLocal;
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
	// ── 销毁旧的走廊分块并清空数组 ──
	for (UProceduralMeshComponent* C : CorridorChunks) { if (C) C->DestroyComponent(); }
	CorridorChunks.Reset();
	// P0 fix: the 200 m detail strip floated 4-6 cm above the coarse terrain and (a) was still shadow-casting in practice,
	// painting a 200 m black band along every road from the air (with sand "holes" where base terrain poked through), and
	// (b) its 2.5 m rows could not follow the 19.5 m coarse mesh chords. The road ribbon itself already samples
	// max(HeightCm, CoarseMeshZ+9)+3..5 cm, i.e. it is strictly above the rendered base mesh, so the strip is retired.
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Corridor strip retired (road ribbon clears coarse mesh directly) event=%d"), EvIdx);
	// ── P0：走廊条带永久退役，直接返回（以下代码不再编译）──
	return; // P0: corridor detail strip permanently retired (it covered ~100-200 m beside every road and rendered black)
#if 0
	TArray<float> Offs;
	for (float O = -100.f; O < -40.f - 0.1f; O += 5.f) Offs.Add(O);
	for (float O = -40.f; O <= 40.f + 0.1f; O += 2.5f) Offs.Add(O);
	for (float O = 45.f; O <= 100.f + 0.1f; O += 5.f) Offs.Add(O);
	const int32 NC = Offs.Num();
	// Detail strip for the active event only: 36 overlapping strips (all four events) z-fought into black bands from the air.
	const int32 Ev = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	{
	FFuelSinaiRouteSampler RS; RS.Init(Ev);
	for (int32 Stage = 0; Stage < RS.NumStages; ++Stage)
	{
		const float Len = RS.StageLen(Stage);
		const int32 Rows = FMath::Clamp(FMath::CeilToInt(Len / 2.5f) + 1, 2, 4000);
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris;
		TArray<FVector2D> UVs, UV1, UV2, UV3; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		Verts.Reserve(Rows * NC); Normals.Reserve(Rows * NC); UVs.Reserve(Rows * NC); Colors.Reserve(Rows * NC);
		UV1.Reserve(Rows * NC); UV2.Reserve(Rows * NC); UV3.Reserve(Rows * NC); Tris.Reserve((Rows - 1) * (NC - 1) * 6);
		for (int32 I = 0; I < Rows; ++I)
		{
			const float At = Len * static_cast<float>(I) / static_cast<float>(Rows - 1);
			FVector D;
			const FVector P = RS.PosAt(Stage, At, &D, 0.f);
			const FVector R(-D.Y, D.X, 0.f);
			for (int32 J = 0; J < NC; ++J)
			{
				const float Off = Offs[J];
				const FVector Q = P + R * (Off * 100.f);
				// Clear the rendered coarse base mesh (not just the analytic height) so the base terrain can never poke
				// through the road / detail strip, independent of how rough the DEM is around the corridor.
				float Z = FMath::Max(FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y) + 4.f, SinaiCoarseMeshZCm(Q.X, Q.Y) + 6.f);
				if (FMath::Abs(Off) > 99.5f) Z -= 6.f;
				Verts.Add(FVector(Q.X, Q.Y, Z));
				Normals.Add(FFuelTerrain::NormalAt(Q.X, Q.Y));
				UVs.Add(FVector2D(Q.X / 4200.f, Q.Y / 4200.f));
				UV1.Add(FVector2D::ZeroVector); UV2.Add(FVector2D::ZeroVector); UV3.Add(FVector2D::ZeroVector);
				Colors.Add(FLinearColor::White);
				Tangents.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));
			}
		}
		for (int32 I = 0; I < Rows - 1; ++I)
		{
			for (int32 J = 0; J < NC - 1; ++J)
			{
				const int32 A = I * NC + J, B = A + 1, C = (I + 1) * NC + J, Dd = C + 1;
				Tris.Add(A); Tris.Add(C); Tris.Add(B);
				Tris.Add(B); Tris.Add(C); Tris.Add(Dd);
			}
		}
		UProceduralMeshComponent* Comp = NewObject<UProceduralMeshComponent>(this, NAME_None);
		AddInstanceComponent(Comp);
		Comp->SetupAttachment(SceneRoot);
		Comp->RegisterComponent();
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->bUseAsyncCooking = false;
		Comp->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, UV1, UV2, UV3, Colors, Tangents, false, false);
		if (TerrainMat) Comp->SetMaterial(0, TerrainMat);
		Comp->SetCastShadow(false); // 2 cm strip above the base mesh would otherwise self-shadow into black bands from altitude
		CorridorChunks.Add(Comp);
	}
	}
#endif
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildHorizonLand
// 作用：构建 40km 可玩方形地图之外的“地平线沙漠裙边”：4 条粗网格带（北/南/西/东）从地图边缘延伸到距原点 ±90km，
//   无碰撞、不投影、复用 M_SinaiTerrain 材质。
// 高度函数 SkirtHeight：先把点夹到 40km 边界内取精确地形边缘高度 EdgeZ；距边界外推距离 DOut 经 SmoothStep 到 14km 得
//   T；若边缘是海（EdgeZ < -70cm）则按 T 继续加深 2200m×T 加正弦海底起伏（避免方形大陆架断崖）；
//   若是陆地则在外圈叠加 1600m + 2300m×内陆系数 + 4 组正弦起伏 + 7200m×脊线项（沙丘链/岩山），再与边缘高度按 T 混合。
// 说明：顶点法线统一用向上向量（远景不看细节光照），UV1 给 0.36 的沙丘层量做微弱色差，顶点色带正弦明暗变化。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildHorizonLand()
{
	using namespace FuelSinaiLocal;
	// Non-playable horizon skirt: the 40 km x 40 km square is the *playable* map, but from high vantage points a
	// bare square reads as a floating slab. Four coarse strips continue the desert (and the Red Sea shelf) out
	// to +-90 km, blended from the exact rim heights on the boundary. No collision, no shadows.
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
	const float OX = FuelConst::SinaiOriginXCm;
	const float HalfCm = FuelConst::SinaiHalfCm;
	const float HalfM = HalfCm * 0.01f;
	// ── 外推范围：距原点 ±90km（40km 可玩边界之外 50km 的远景裙边）──
	const float OutCm = 9000000.f; // 90 km from origin
	if (HorizonLandMesh)
	{
		HorizonLandMesh->ClearAllMeshSections();
	}
	else
	{
		HorizonLandMesh = NewObject<UProceduralMeshComponent>(this, NAME_None);
		AddInstanceComponent(HorizonLandMesh);
		HorizonLandMesh->SetupAttachment(SceneRoot);
		HorizonLandMesh->RegisterComponent();
		HorizonLandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HorizonLandMesh->SetMobility(EComponentMobility::Movable);
		HorizonLandMesh->SetCastShadow(false);
		HorizonLandMesh->bUseAsyncCooking = false;
	}
	TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris;
	TArray<FVector2D> UVs, UV1, UV2, UV3; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;

	// ── 裙边高度函数：边界处精确衔接 40km 地形边缘高度；海面继续加深，陆地向外延续起伏并叠加沙丘链/岩山 ──
	auto SkirtHeight = [&](float AX, float AY) -> float
	{
		const float LX = (AX - OX) * 0.01f, LY = AY * 0.01f;
		const float CX = FMath::Clamp(LX, -HalfM, HalfM), CY = FMath::Clamp(LY, -HalfM, HalfM);
		const float EdgeZ = FFuelTerrain::HeightCm(OX + CX * 100.f, CY * 100.f);
		const float DOut = FMath::Max(FMath::Abs(LX), FMath::Abs(LY)) - HalfM;
		if (DOut <= 0.f) return EdgeZ;
		const float T = FuelSinaiLocal::SS(0.f, 14000.f, DOut);
		// ── 边缘为海：按 T 逐渐加深（约 2200m 水深 + 正弦海底起伏），消除方形大陆架边缘 ──
		if (EdgeZ < -70.f)
		{
			// Sea continues out to the horizon with gently deepening bathymetry (no square shelf edge).
			const float Dp = 2200.f * T + 900.f * T * (0.5f + 0.5f * FMath::Sin(LX * 0.00011f + LY * 0.00007f));
			return FMath::Lerp(EdgeZ, FMath::Min(EdgeZ, -700.f) - Dp, T);
		}
		// Land: continue the real relief and grow dune chains / rocky massifs outward, so the 40 km edge
		// never reads as a cut slab. 20-95 m undulation, stronger inland (+x / +y) than along the shore.
		const float Inland = FMath::Clamp((LX * 0.55f + LY * 0.55f) / 14000.f + 0.35f, 0.f, 1.f);
		float Roll = 0.f;
		Roll += 900.f * FMath::Sin(LX * 0.00027f + LY * 0.00011f + 0.3f);
		Roll += 650.f * FMath::Sin(LX * 0.00013f - LY * 0.00031f + 1.8f);
		Roll += 420.f * FMath::Sin(LX * 0.00061f + LY * 0.00053f + 0.9f);
		Roll += 240.f * FMath::Sin(LX * 0.00131f - LY * 0.00107f + 2.2f);
		const float Ridge = FMath::Pow(FMath::Abs(FMath::Sin((LX * 0.00019f + LY * 0.00023f) + 0.6f * FMath::Sin(LY * 0.00008f))), 2.2f);
		float Outer = 1600.f + 2300.f * Inland + Roll * (0.50f + 0.35f * Inland) + 7200.f * Ridge * Inland * Inland;
		Outer = FMath::Max(Outer, 400.f);
		return FMath::Lerp(EdgeZ, EdgeZ * 0.35f + Outer, T);
	};

	// ── 追加一块 (NX+1)×(NY+1) 的粗网格带（高度由 SkirtHeight 采样，统一向上法线、切线 +X）──
	auto AddGrid = [&](float X0, float X1, float Y0, float Y1, int32 NX, int32 NY)
	{
		const int32 Base = Verts.Num();
		for (int32 IY = 0; IY <= NY; ++IY)
		{
			const float TY = static_cast<float>(IY) / static_cast<float>(NY);
			for (int32 IX = 0; IX <= NX; ++IX)
			{
				const float TX = static_cast<float>(IX) / static_cast<float>(NX);
				const float AX = X0 + (X1 - X0) * TX, AY = Y0 + (Y1 - Y0) * TY;
				Verts.Add(FVector(AX, AY, SkirtHeight(AX, AY)));
				Normals.Add(FVector::UpVector);
				UVs.Add(FVector2D(AX / 4200.f, AY / 4200.f));
				UV1.Add(FVector2D(0.36f, 0.f)); // a little dune-sand layer variation far out, no layers near seam
				UV2.Add(FVector2D::ZeroVector);
				UV3.Add(FVector2D::ZeroVector);
				const float N = FMath::Sin(AX * 0.00007f + AY * 0.00005f) * 0.5f + 0.5f;
				Colors.Add(FLinearColor(0.67f + 0.04f * N, 0.48f + 0.03f * N, 0.29f + 0.02f * N, 0.f));
				Tangents.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));
			}
		}
		for (int32 IY = 0; IY < NY; ++IY)
		{
			for (int32 IX = 0; IX < NX; ++IX)
			{
				const int32 A = Base + IY * (NX + 1) + IX, B = A + 1, C = A + (NX + 1), Dc = C + 1;
				Tris.Add(A); Tris.Add(C); Tris.Add(B);
				Tris.Add(B); Tris.Add(C); Tris.Add(Dc);
			}
		}
	};

	const float Inn = HalfCm;
	// ── 生成北/南/西/东四条裙边带并写入 HorizonLandMesh 网格段 ──
	AddGrid(OX - OutCm, OX + OutCm, Inn, OutCm, 220, 76);       // north
	AddGrid(OX - OutCm, OX + OutCm, -OutCm, -Inn, 220, 76);     // south
	AddGrid(OX - OutCm, OX - Inn, -Inn, Inn, 76, 90);           // west
	AddGrid(OX + Inn, OX + OutCm, -Inn, Inn, 76, 90);           // east
	HorizonLandMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, UV1, UV2, UV3, Colors, Tangents, false, false);
	HorizonLandMesh->SetCastShadow(false);
	if (TerrainMat) HorizonLandMesh->SetMaterial(0, TerrainMat);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::BuildSea
// 作用：构建红海海面网格（材质 M_Sea，海面高度 Z=0）。
//   - 外层深海环：从可玩区边缘外延到 140km 的 5 块大四边形，深蓝色，高度 -4cm 防与内圈网格共面 z-fighting，
//     且必须先于内圈加入（半透明材质按深度混合，后加的不透明深海色会盖住浅海）；
//   - 内圈 512² 网格（约 78m 格）：行并行采样高度场，只保留“最低角点 ≤160cm”的单元（海面与低滩涂）；
//     顶点去重后并行计算每个顶点的实测离岸距离（8 方向射线步进，步长 ×1.34 直到 15km 内触陆地 HeightCm>40cm）；
//     SeaColor 按离岸距离分带着色：<0.45km 浅水青绿(Aqua→Shelf)、<3km 陆架蓝(Shelf→Mid)、其余向深海过渡(Deep)，
//     水线 55m 内白色浪花 Wash×0.75；UV.x = 离岸公里数（M_Sea 用于破浪带），顶点色 A = 离岸距离/16km；
//   - 创建海面 MID（Tint 白色）并记录到 MapMIDs 防 GC。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::BuildSea()
{
	using namespace FuelSinaiLocal;
	UProceduralMeshComponent* P = SeaMesh;
	if (!SeaMaster) SeaMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Sea.M_Sea"));
	const float OX = FuelConst::SinaiOriginXCm;
	const float HalfM = FuelConst::SinaiHalfCm * 0.01f; // 20 km
	const int32 Cells = 512;                            // 78 m cells: keeps the 40 km coastline / surf band readable
	const float StepCm = (HalfM * 2.f * 100.f) / static_cast<float>(Cells);
	const FLinearColor Deep(0.004f, 0.040f, 0.130f, 1.f);
	const FLinearColor Mid(0.010f, 0.130f, 0.260f, 1.f);
	const FLinearColor Shelf(0.018f, 0.330f, 0.400f, 1.f);
	const FLinearColor Aqua(0.060f, 0.560f, 0.520f, 1.f);
	const FLinearColor Foam(0.94f, 0.97f, 0.96f, 1.f);
	// Real coastline distance in metres: sample the height field along 8 rays for the first land hit.
	// ── 实测离岸距离（米）：8 个方向由近到远（60m 起，每步 ×1.34）探测首个陆地高度 >40cm 的位置，超 15km 记为 15km ──
	auto ShoreDistM = [&](float LXM, float LYM) -> float
	{
		for (float D = 60.f; D < 15000.f; D *= 1.34f)
		{
			for (int32 A = 0; A < 8; ++A)
			{
				const float Rad = A * 0.78539816f;
				const float PX = OX + (LXM + FMath::Cos(Rad) * D) * 100.f;
				const float PY = (LYM + FMath::Sin(Rad) * D) * 100.f;
				if (FFuelTerrain::HeightCm(PX, PY) > 40.f) return D;
			}
		}
		return 15000.f;
	};
	// ── 海水颜色按离岸距离分带：浅绿松石 → 陆架青蓝 → 中蓝 → 深海蓝；近岸 55m 内混入白色水线浪花；A 存距离归一化值 ──
	auto SeaColor = [&](float DistM) -> FLinearColor
	{
		const float Km = DistM * 0.001f;
		FLinearColor C;
		if (Km < 0.45f) C = FMath::Lerp(Aqua, Shelf, FMath::Clamp(Km / 0.45f, 0.f, 1.f));
		else if (Km < 3.0f) C = FMath::Lerp(Shelf, Mid, FMath::Clamp((Km - 0.45f) / 2.55f, 0.f, 1.f));
		else C = FMath::Lerp(Mid, Deep, FMath::Clamp((Km - 3.0f) / 8.0f, 0.f, 1.f));
		// wide white shore wash right at the waterline; outer breaker lines come from M_Sea using VertexColor.A
		const float Wash = FMath::Clamp(1.f - DistM / 55.f, 0.f, 1.f);
		C = FMath::Lerp(C, Foam, Wash * 0.75f);
		C.A = FMath::Clamp(DistM / 16000.f, 0.f, 1.f);
		return C;
	};
	TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
	// Outer deep-water ring FIRST so the translucent material blends the inner shelf grid ON TOP of it.
	// (With the ring appended last, its 93%-opaque Deep colour covered the turquoise shelf in draw order.)
	{
		// ── 外圈深海环（140km）：5 块深蓝色大四边形，Z=-4cm 防共面；必须最先加入以便半透明内圈浅海正确叠加 ──
		const float OutM = 140000.f;
		auto AddQuad = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Col)
		{
			const int32 A = Verts.Num();
			// Outer deep-water ring 4 cm below the inner sea grid to avoid coplanar z-fighting.
			Verts.Add(FVector(X0, Y0, -4.f)); Verts.Add(FVector(X1, Y0, -4.f)); Verts.Add(FVector(X0, Y1, -4.f)); Verts.Add(FVector(X1, Y1, -4.f));
			// ── 顶点色 rgba（离岸距离分带；A=离岸距离/16km 供 M_Sea 泡沫/浅滩）──
			for (int32 K = 0; K < 4; ++K)
			{
				Normals.Add(FVector::UpVector);
				UVs.Add(FVector2D::ZeroVector);
				Colors.Add(Col);
				// P91：显式切线 +X/+Y（海面 PMC UV 退化，若不写切线 SLW 波浪法线无法从世界空间转到切线空间）
				Tangents.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));
			}
			Tris.Add(A); Tris.Add(A + 2); Tris.Add(A + 1);
			Tris.Add(A + 1); Tris.Add(A + 2); Tris.Add(A + 3);
		};
		const float XL = OX - OutM * 100.f, XR = OX + HalfM * 100.f, XT = OX + OutM * 100.f;
		const float YN = HalfM * 100.f, YS = -HalfM * 100.f, YE = OutM * 100.f;
		AddQuad(XL, YS, XR, YE, Deep);   // west block
		AddQuad(XR, YN, XT, YE, Deep);   // north-east block beyond the grid
		AddQuad(XR, YS, XT, YE, Deep);   // east block
		AddQuad(XL, -YE, XR, YS, Deep);  // south block
		AddQuad(XR, YE, XT, -YE, Deep);  // far south-east block
	}
	// Inner grid over the playable square: only cells touching the sea side are emitted.
	// P8: the two hot passes (corner height samples + 8-ray shore distance per vertex) are row-parallel now
	// (~1.8 s -> ~0.25 s). The serial part only assigns vertex / triangle indices in the same scan order as
	// before, so the resulting mesh (positions, UVs, colours, triangles) is identical.
	const int32 GV = Cells + 1;
	FFuelTerrain::HeightCm(OX - HalfM * 100.f, -HalfM * 100.f); // warm the lazy terrain singletons on the game thread
	// ── 内圈 512² 高度网格（行并行采样主世界地形高度，预热懒加载单例后再并行）──
	TArray<float> ZGrid;
	ZGrid.SetNumUninitialized(GV * GV);
	ParallelFor(GV, [&](int32 IY)
	{
		const float LYM = -HalfM + IY * StepCm * 0.01f;
		const float PY = LYM * 100.f;
		float* Row = &ZGrid[IY * GV];
		for (int32 IX = 0; IX < GV; ++IX)
		{
			const float LXM = -HalfM + IX * StepCm * 0.01f;
			Row[IX] = FFuelTerrain::HeightCm(OX + LXM * 100.f, PY);
		}
	});
	// ── 单元筛选：最低角点高度 ≤160cm 的单元（海面或低滩涂）才输出 ──
	TArray<uint8> CellEmit;
	CellEmit.SetNumUninitialized(Cells * Cells);
	ParallelFor(Cells, [&](int32 IY)
	{
		const float* R0 = &ZGrid[IY * GV];
		const float* R1 = &ZGrid[(IY + 1) * GV];
		uint8* Out = &CellEmit[IY * Cells];
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			// Emit any cell that is sea or within the low beach band (real DEM coastline, not a diagonal line).
			const float MinZ = FMath::Min(FMath::Min(R0[IX], R0[IX + 1]), FMath::Min(R1[IX], R1[IX + 1]));
			Out[IX] = MinZ > 160.f ? 0 : 1;
		}
	});
	// ── 顶点去重：把被多个单元共享的角点映射为唯一顶点下标（CornerIdx 缓存），避免重复顶点 ──
	TArray<int32> VertKeys;
	VertKeys.Reserve(131072);
	TArray<int32> CornerIdx;
	CornerIdx.Init(-1, GV * GV);
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			if (!CellEmit[IY * Cells + IX]) continue;
			const int32 Keys[4] = { IY * GV + IX, IY * GV + IX + 1, (IY + 1) * GV + IX, (IY + 1) * GV + IX + 1 };
			for (int32 K = 0; K < 4; ++K)
			{
				if (CornerIdx[Keys[K]] < 0) { CornerIdx[Keys[K]] = VertKeys.Num(); VertKeys.Add(Keys[K]); }
			}
		}
	}
	const int32 BaseIdx = Verts.Num();
	const int32 NumSea = VertKeys.Num();
	Verts.SetNumUninitialized(BaseIdx + NumSea); Normals.SetNumUninitialized(BaseIdx + NumSea);
	UVs.SetNumUninitialized(BaseIdx + NumSea); Colors.SetNumUninitialized(BaseIdx + NumSea);
	Tangents.SetNumUninitialized(BaseIdx + NumSea);
	// ── 并行计算每个海面顶点的位置、离岸距离（UV.x 公里数）与颜色 ──
	ParallelFor(NumSea, [&](int32 VIdx)
	{
		const int32 Key = VertKeys[VIdx];
		const int32 IX = Key % GV, IY = Key / GV;
		const float LXM = -HalfM + IX * StepCm * 0.01f;
		const float LYM = -HalfM + IY * StepCm * 0.01f;
		const int32 Idx = BaseIdx + VIdx;
		Verts[Idx] = FVector(OX + LXM * 100.f, LYM * 100.f, 0.f);
		Normals[Idx] = FVector::UpVector;
		Tangents[Idx] = FProcMeshTangent(FVector(1.f, 0.f, 0.f), false);
		const float SDist = ShoreDistM(LXM, LYM);
		UVs[Idx] = FVector2D(SDist * 0.001f, 0.f);   // km to shore (kept for QA / legacy)
		Colors[Idx] = SeaColor(SDist);
	});
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			if (!CellEmit[IY * Cells + IX]) continue;
			const int32 A = BaseIdx + CornerIdx[IY * GV + IX], B = BaseIdx + CornerIdx[IY * GV + IX + 1];
			const int32 C = BaseIdx + CornerIdx[(IY + 1) * GV + IX], D = BaseIdx + CornerIdx[(IY + 1) * GV + IX + 1];
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	// (outer deep-water ring was added before the inner shelf grid above)
	P->ClearAllMeshSections();
	// ── 写入海面网格段（位置/三角形/法线/UV/顶点色；无切线）并创建海面材质实例 ──
	P->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (SeaMaster)
	{
		// ── 海面材质 MID：Tint 置白（直接用顶点色与贴图），记录到 MapMIDs 防止被 GC ──
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SeaMaster, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f, 1.f));
		P->SetMaterial(0, MID);
		MapMIDs.Add(MID);
	}
}

// =================================================================================================
// P71 高精度地形流式 tile 网格（NearTerrainMesh）
// -------------------------------------------------------------------------------------------------
// 背景：BuildTerrain 只画了 4097² 烘焙高度场的偶数节点（2049² 顶点，19.53m 格距），细场还有一倍
// 9.77m 细节未被绘制。P70-A 只在车周围铺了 ±390.6m 的单块补丁；P71 把高精度细面流式扩展到
// ±2.50km 覆盖区：每 32 个细格（33×33 顶点，312.5m 见方）为一个 tile，只构建进入范围的 tile，
// 离开范围 + 1 tile 滞回环后清空回收；每个 tile 一个 PMC section（ClearMeshSection 原地清空占位，
// 不移动其它 section 下标，已核对 UE 5.9 ProceduralMeshComponent 源码）。
// 顶点数据与 BuildTerrain / P70 补丁完全同构：位置取细场真实节点，UV0 平面米制（÷4200），
// UV1..3 打包 7 层权重，顶点色 + Alpha=W[6]，切线 +X；法线由“全局混合高度场”中心差分得到，
// 相邻 tile 共享节点采样同一公式，法线完全一致，无接缝明暗线。
// 外圈 8 细格（≈78.1m）把高度平滑混合回粗网格 SinaiCoarseGridCmImpl，与粗基底无缝衔接。
// 流式策略：驾驶中每帧最多建 P71_BuildPerFrame 个 tile（按距中心由近到远）；首建 / 瞬移（位移 >1 tile）
// 同帧一次性补齐（仅发生一次）。内圈 ±302.7m 的 tile 全部就绪后，才启用物理细高度矩形与 MPC 下沉，
// 避免出现“粗基底已挖空但细面尚未就绪”的空洞帧。
// 物理/逻辑：内圈矩形内 FFuelTerrain::SinaiMeshHeightCm / HeightCm 返回细网格插值 SinaiGridCmImpl，
// 矩形外保持粗网格行为不变（见 FuelTypes.cpp）；粗基底在覆盖区内由 MPC_FuelWind 补丁标量驱动的
// WPO 整体下沉，避免与细面 z-fighting / 穿插。
// =================================================================================================
namespace
{
	// 由 tile 下标打包 / 解包键（TX、TY 均在 0..128 内，16 位足够）
	FORCEINLINE uint32 P71_PackKey(int32 TX, int32 TY)
	{
		return (static_cast<uint32>(static_cast<uint16>(TX)) << 16) | static_cast<uint16>(TY);
	}
	FORCEINLINE void P71_UnpackKey(uint32 Key, int32& TX, int32& TY)
	{
		TX = static_cast<int32>(Key >> 16);
		TY = static_cast<int32>(Key & 0xFFFF);
	}

	// 混合高度：以当前流式窗口中心为准，外圈羽化带内细→粗平滑过渡。
	// 供 tile 顶点位置与全局中心差分法线共用——同一世界节点在任何 tile 上算出的高度/法线都一致。
	// 参数：CX/CY=窗口中心（cm），StepFine=细格距（cm），FeatherCells/CoverCells 为羽化/覆盖半幅细格数。
	float P71_BlendHeight(float X, float Y, float CX, float CY, float StepFine, int32 FeatherCells, int32 CoverCells)
	{
		const float Fine = SinaiGridCmImpl(X, Y);
		const float Coarse = SinaiCoarseGridCmImpl(X, Y);
		const float D = FMath::Max(FMath::Abs(X - CX), FMath::Abs(Y - CY)) / StepFine;
		const float W = FuelSinaiLocal::SS(0.f, static_cast<float>(FeatherCells), static_cast<float>(CoverCells) - D);
		return FMath::Lerp(Coarse, Fine, W);
	}

	// 懒加载单例预热只做一次（进程级静态；高度场/赛道库预热后即只读常量，可并行采样）
	bool bP71Warmed = false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::InitNearTerrainPatch
// 作用：绑定 MPC_FuelWind 实例（缺失则每帧重试）；复位流式状态与物理矩形。新世界重新进入时会再次
//   调用本函数，从 GetWorld() 重新取 ParameterCollectionInstance。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::InitNearTerrainPatch()
{
	if (!NearPatchMPC)
	{
		// UE 5.9 单材质最多引用 2 个 MPC（地形已占 MPC_FuelWind / MPC_FuelWet），下沉标量复用 MPC_FuelWind。
		NearPatchMPC = LoadObject<UMaterialParameterCollection>(nullptr,
			TEXT("/Game/FuelRace/Materials/MPC_FuelWind.MPC_FuelWind"));
	}
	if (NearPatchMPC && !NearPatchMPCInst && GetWorld())
	{
		NearPatchMPCInst = GetWorld()->GetParameterCollectionInstance(NearPatchMPC);
	}
	bSinkEnabled = false;
	bNearTerrainVisible = false;
	CenterNodeI = CenterNodeJ = -1;
	TileCenter = FVector2D(1e9f, 1e9f);
	// 未激活：半宽清 0，SinaiPatchContains 恒 false，全图保持原粗网格高度行为
	FuelTypesLocal::SinaiPatchSetRect(0.f, 0.f, 0.f, false);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::RebuildTile
// 作用：构建指定 tile 的细网格并写入 NearTerrainMesh 的对应 section；首次创建 section 槽，
//   复用回收槽或取下一个新下标。顶点/法线/UV/颜色/切线按 P71 约定生成，三角剖分与 BuildTerrain 同对角。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::RebuildTile(uint32 TileKey)
{
	int32 TX, TY;
	P71_UnpackKey(TileKey, TX, TY);
	FTerrainTileState& Tile = Tiles.FindOrAdd(TileKey);
	Tile.TX = TX;
	Tile.TY = TY;

	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float StepFine = 2.f * Half / static_cast<float>(P71_FineCells);
	const float XMin = OX - Half;
	const float YMin = -Half;

	// 预热懒加载单例（赛道库/高度场/路线几何），之后并行采样只读常量（与 BuildTerrain 的 WarmW 段一致）
	if (!bP71Warmed)
	{
		float WarmW[7];
		FFuelTerrain::SinaiLayerWeightsAt(OX, 0.f, WarmW);
		FFuelTerrain::SinaiColorAt(OX, 0.f);
		FFuelTerrain::SinaiGripAt(OX, 0.f);
		bP71Warmed = true;
	}

	// 组件槽分配（P82-2）：优先回收池，否则新建一个独立 UProceduralMeshComponent（每 tile 独立包围盒）
	if (Tile.CompIndex < 0)
	{
		int32 Slot = INDEX_NONE;
		if (FreeTileComps.Num())
		{
			Slot = FreeTileComps.Pop();
		}
		else
		{
			UProceduralMeshComponent* NewComp = NewObject<UProceduralMeshComponent>(this, NAME_None);
			if (!NewComp) return;
			AddInstanceComponent(NewComp);
			NewComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			NewComp->SetMobility(EComponentMobility::Movable);
			NewComp->bUseAsyncCooking = false;
			// P77 VSM 溢出修复沿用：细网格不投影（地形自阴影由 Nanite 环境/散布承担），
			// ShadowCacheInvalidationBehavior=Static；P82-2 改为每 tile 312.5m 包围盒，不再有 5km 整幅巨大 RectPages。
			NewComp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static;
			NewComp->SetCastShadow(false);
			NewComp->RegisterComponent();
			NewComp->AttachToComponent(SceneRoot, FAttachmentTransformRules::KeepRelativeTransform);
			NewComp->SetVisibility(false);
			Slot = NearTileComps.Add(NewComp);
		}
		Tile.CompIndex = Slot;
	}

	const int32 IX0 = FMath::Clamp(TX * P71_TileCells, 0, P71_FineCells);
	const int32 IY0 = FMath::Clamp(TY * P71_TileCells, 0, P71_FineCells);

	// P98e：绿洲池塘所在 tile 4× 加密（9.77m→2.44m）：解析池塘岸线需要远小于水线半径的网格才能圆滑闭合。
	//   仅当 tile 与某池塘 RimR 范围相交时加密（两个池塘各 1 个 tile）；tile 边界远离池塘，加密顶点沿边界
	//   仍落在原地形细网格直线上，与相邻常规 tile 无 T 型裂缝。
	int32 PondSub = 1;
	{
		const float TX0 = XMin + IX0 * StepFine, TX1 = TX0 + P71_TileCells * StepFine;
		const float TY0 = YMin + IY0 * StepFine, TY1 = TY0 + P71_TileCells * StepFine;
		for (const FSinaiPondSite& PS : SinaiPondSites())
		{
			const float DX = FMath::Max(0.f, FMath::Max(TX0 - PS.X, PS.X - TX1));
			const float DY = FMath::Max(0.f, FMath::Max(TY0 - PS.Y, PS.Y - TY1));
			if (DX * DX + DY * DY <= FMath::Square(PS.R + StepFine)) { PondSub = 4; break; }
		}
	}
	const int32 Cells = P71_TileCells * PondSub;
	const int32 NV = Cells + 1;
	const float SubStep = StepFine / static_cast<float>(PondSub);
	const float TileXBase = XMin + IX0 * StepFine;
	const float TileYBase = YMin + IY0 * StepFine;

	TArray<FVector> Verts, Normals;
	TArray<FVector2D> UV0, UV1, UV2, UV3;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.SetNumUninitialized(NV * NV);
	Normals.SetNumUninitialized(NV * NV);
	UV0.SetNumUninitialized(NV * NV); UV1.SetNumUninitialized(NV * NV);
	UV2.SetNumUninitialized(NV * NV); UV3.SetNumUninitialized(NV * NV);
	Colors.SetNumUninitialized(NV * NV);
	Tangents.SetNumUninitialized(NV * NV);

	const FProcMeshTangent FlatTan(FVector(1.f, 0.f, 0.f), false);
	const float CX = TileCenter.X;
	const float CY = TileCenter.Y;

	// 行并行：高度取全局混合高度场；法线由同一混合高度场 ±1 细格中心差分（跨 tile 边界也一致）
	ParallelFor(NV, [&](int32 IY)
	{
		const float Y = TileYBase + IY * SubStep;
		for (int32 IX = 0; IX < NV; ++IX)
		{
			const float X = TileXBase + IX * SubStep;
			const int32 LI = IY * NV + IX;
			Verts[LI] = FVector(X, Y, P71_BlendHeight(X, Y, CX, CY, StepFine, P71_FeatherCells, P71_CoverCells));

			// 与 BuildTerrain 完全一致的融合采样：7 层权重 W[0..6] + 基础色 C；Alpha = 碎石权重 W[6]
			float W[7];
			FLinearColor C;
			FFuelTerrain::SinaiVertexAt(X, Y, W, C);
			C.A = FMath::Clamp(W[6], 0.f, 1.f);
			// P98e: 池塘岸线湿泥带——水线外 4.2m 内压暗地表基色（模拟被水浸湿的深色泥沙），远离后恢复原色
			float PondDark = 1.f;
			for (const FSinaiPondSite& PS : SinaiPondSites())
			{
				const float Pdx = X - PS.X, Pdy = Y - PS.Y;
				if (FMath::Abs(Pdx) > PS.WaterR + 450.f || FMath::Abs(Pdy) > PS.WaterR + 450.f) continue;
				const float PR = FMath::Sqrt(Pdx * Pdx + Pdy * Pdy);
				if (PR < PS.WaterR + 420.f)
				{
					const float Wet = 1.f - FMath::SmoothStep(PS.WaterR * 0.86f, PS.WaterR + 420.f, PR);
					PondDark = FMath::Min(PondDark, 1.f - 0.40f * Wet);
				}
			}
			C.R *= PondDark; C.G *= PondDark; C.B *= PondDark;
			Colors[LI] = C;
			UV0[LI] = FVector2D(X / 4200.f, Y / 4200.f);
			UV1[LI] = FVector2D(W[0], W[1]);
			UV2[LI] = FVector2D(W[2], W[3]);
			UV3[LI] = FVector2D(W[4], W[5]);
			Tangents[LI] = FlatTan;

			// 法线：全局混合高度中心差分（±1 细格），边界顶点不做 tile 内单边差分，避免接缝明暗线
			const float ZL = P71_BlendHeight(X - StepFine, Y, CX, CY, StepFine, P71_FeatherCells, P71_CoverCells);
			const float ZR = P71_BlendHeight(X + StepFine, Y, CX, CY, StepFine, P71_FeatherCells, P71_CoverCells);
			const float ZD = P71_BlendHeight(X, Y - StepFine, CX, CY, StepFine, P71_FeatherCells, P71_CoverCells);
			const float ZU = P71_BlendHeight(X, Y + StepFine, CX, CY, StepFine, P71_FeatherCells, P71_CoverCells);
			const float DZx = (ZR - ZL) / (2.f * StepFine);
			const float DZy = (ZU - ZD) / (2.f * StepFine);
			Normals[LI] = FVector(-DZx, -DZy, 1.f).GetSafeNormal();
		}
	});

	// 三角剖分与 BuildTerrain 一致：A(i,j)、B(i+1,j)、C(i,j+1)、D(i+1,j+1)，三角 (A,C,B)+(B,C,D)
	TArray<int32> Tris;
	Tris.Reserve(Cells * Cells * 6);
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const int32 A = IY * NV + IX, B = A + 1, C = A + NV, D = C + 1;
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}

	// 材质 MID（NearPatchMask=1：材质 WPO 下沉链对细面自身归零，细面不下沉）；全组件各 section 共用
	if (!bTileMatReady)
	{
		UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
		if (TerrainMat)
		{
			TileTerrainMID = UMaterialInstanceDynamic::Create(TerrainMat, this);
			TileTerrainMID->SetScalarParameterValue(TEXT("NearPatchMask"), 1.f);
			MapMIDs.Add(TileTerrainMID);
			bTileMatReady = true;
		}
	}

	UProceduralMeshComponent* TileComp = NearTileComps.IsValidIndex(Tile.CompIndex) ? NearTileComps[Tile.CompIndex].Get() : nullptr;
	if (!TileComp) return;
	TileComp->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UV0, UV1, UV2, UV3, Colors, Tangents, false, false);
	if (TileTerrainMID) TileComp->SetMaterial(0, TileTerrainMID);
	TileComp->SetVisibility(bNearTerrainVisible);
	Tile.bActive = true;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::ClearTile
// 作用：清空单个 tile 的 section（原地 Reset，占位保留，其它 section 下标不动），回收 section 槽。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::ClearTile(FTerrainTileState& Tile)
{
	if (Tile.CompIndex >= 0)
	{
		if (NearTileComps.IsValidIndex(Tile.CompIndex) && NearTileComps[Tile.CompIndex])
		{
			NearTileComps[Tile.CompIndex]->ClearMeshSection(0);
			NearTileComps[Tile.CompIndex]->SetVisibility(false);
		}
		FreeTileComps.Add(Tile.CompIndex);
		Tile.CompIndex = -1;
	}
	Tile.bActive = false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::UpdateNearTerrainPatch
// 作用：每帧跟随玩家（无 pawn 时取相机）：对齐细网格节点 → 收集覆盖区所需 tile → 卸载滞回环外 tile →
//   按预算补建 tile → 内圈就绪后写物理高度矩形与 MPC 下沉标量；离开西奈范围则隐藏并复位。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::UpdateNearTerrainPatch(float Dt)
{
	(void)Dt;
	UWorld* Wld = GetWorld();
	if (!Wld) return;
	if (!NearPatchMPCInst) InitNearTerrainPatch();
	// P82-2：统一切换所有 tile 组件可见性（只在实际变化时遍历组件）
	auto SetNearVisible = [this](bool bNewVisible)
	{
		if (bNearTerrainVisible == bNewVisible) return;
		bNearTerrainVisible = bNewVisible;
		for (UProceduralMeshComponent* C : NearTileComps)
		{
			if (C) C->SetVisibility(bNewVisible);
		}
	};

	FVector Target = FVector::ZeroVector;
	if (APawn* P = UGameplayStatics::GetPlayerPawn(Wld, 0)) Target = P->GetActorLocation();
	else if (APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(Wld, 0)) Target = Cam->GetCameraLocation();

	// 不在西奈地图范围（菜单/主世界回退）：隐藏细面、关闭下沉与物理矩形；已建 tile 保留避免反复重建
	if (!FFuelTerrain::IsSinaiX(Target.X))
	{
		SetNearVisible(false);
		FuelTypesLocal::SinaiPatchSetRect(0.f, 0.f, 0.f, false);
		if (NearPatchMPCInst) NearPatchMPCInst->SetScalarParameterValue(TEXT("Enabled"), 0.f);
		bSinkEnabled = false;
		return;
	}

	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float StepFine = 2.f * Half / static_cast<float>(P71_FineCells);
	const float XMin = OX - Half;
	const float YMin = -Half;
	// 目标点对齐到细网格节点，越界夹到场内（覆盖半幅之内）
	const int32 CI = FMath::Clamp(FMath::RoundToInt((Target.X - XMin) / StepFine), P71_CoverCells, P71_FineCells - P71_CoverCells);
	const int32 CJ = FMath::Clamp(FMath::RoundToInt((Target.Y - YMin) / StepFine), P71_CoverCells, P71_FineCells - P71_CoverCells);
	const FVector2D NewCenter(XMin + CI * StepFine, YMin + CJ * StepFine);

	const bool bFirst = CenterNodeI < 0;
	// 位移 >1 个 tile 视为瞬移/重定位：同帧一次性补齐覆盖区（仅发生一次）
	const bool bJump = !bFirst && (FMath::Abs(CI - CenterNodeI) > P71_TileCells || FMath::Abs(CJ - CenterNodeJ) > P71_TileCells);
	CenterNodeI = CI;
	CenterNodeJ = CJ;
	TileCenter = NewCenter;

	const int32 CTX = CI / P71_TileCells;
	const int32 CTY = CJ / P71_TileCells;
	const int32 MaxTile = P71_FineCells / P71_TileCells;
	constexpr int32 HalfTiles = P71_CoverCells / P71_TileCells;

	// 收集覆盖区内需要的 tile（tile 中心 Chebyshev 距离 ≤ 覆盖半幅）
	TArray<uint32> Needed;
	for (int32 TY = CTY - HalfTiles; TY <= CTY + HalfTiles - 1; ++TY)
	{
		for (int32 TX = CTX - HalfTiles; TX <= CTX + HalfTiles - 1; ++TX)
		{
			if (TX < 0 || TX > MaxTile || TY < 0 || TY > MaxTile) continue;
			const int32 NCX = TX * P71_TileCells + P71_TileCells / 2;
			const int32 NCY = TY * P71_TileCells + P71_TileCells / 2;
			if (FMath::Max(FMath::Abs(NCX - CI), FMath::Abs(NCY - CJ)) <= P71_CoverCells)
			{
				Needed.Add(P71_PackKey(TX, TY));
			}
		}
	}

	// 卸载：超出覆盖半径 + 1 tile 滞回环的已建 tile 清空回收（滞回环避免边缘反复增删）
	const int32 KeepCells = P71_CoverCells + P71_TileCells;
	for (auto It = Tiles.CreateIterator(); It; ++It)
	{
		FTerrainTileState& Tile = It.Value();
		if (!Tile.bActive) continue;
		int32 TX, TY;
		P71_UnpackKey(It.Key(), TX, TY);
		const int32 NCX = TX * P71_TileCells + P71_TileCells / 2;
		const int32 NCY = TY * P71_TileCells + P71_TileCells / 2;
		if (FMath::Max(FMath::Abs(NCX - CI), FMath::Abs(NCY - CJ)) > KeepCells)
		{
			ClearTile(Tile);
			It.RemoveCurrent();
		}
	}

	// 待建 tile：覆盖区内缺失者，按距中心 Chebyshev 距离升序（先近后远）
	struct FQueuedTile { uint32 Key; int32 Dist; };
	TArray<FQueuedTile> Sorted;
	for (uint32 Key : Needed)
	{
		if (Tiles.Contains(Key)) continue;
		int32 TX, TY;
		P71_UnpackKey(Key, TX, TY);
		const int32 NCX = TX * P71_TileCells + P71_TileCells / 2;
		const int32 NCY = TY * P71_TileCells + P71_TileCells / 2;
		Sorted.Add({ Key, FMath::Max(FMath::Abs(NCX - CI), FMath::Abs(NCY - CJ)) });
	}
	Sorted.Sort([](const FQueuedTile& A, const FQueuedTile& B) { return A.Dist < B.Dist; });

	if (bFirst || bJump)
	{
		// 首建 / 瞬移：同帧补齐整个覆盖区（仅发生一次；目标 <300ms）
		const double FullT0 = FPlatformTime::Seconds();
		for (const FQueuedTile& Q : Sorted) RebuildTile(Q.Key);
		TileQueue.Reset();
		const double FullMs = (FPlatformTime::Seconds() - FullT0) * 1000.0;
		int32 ActiveNow = 0;
		for (const auto& It : Tiles) if (It.Value.bActive) ++ActiveNow;
		UE_LOG(LogTemp, Display,
			TEXT("[FR-TERPATCH] full rebuild ms=%.1f tiles=%d verts=%d half=%.1fm physHalf=%.0fm sinkHalf=%.1fm"),
			FullMs, ActiveNow, ActiveNow * (P71_TileCells + 1) * (P71_TileCells + 1),
			P71_CoverCells * StepFine * 0.01f, P71_PhysHalfCm * 0.01f,
			static_cast<float>(P71_CoverCells - P71_FeatherCells - 3) * StepFine * 0.01f);
	}
	else
	{
		// 驾驶中：每帧预算内补建近圈 tile，剩余留到下一帧
		int32 Built = 0;
		int32 Idx = 0;
		for (; Idx < Sorted.Num() && Built < P71_BuildPerFrame; ++Idx, ++Built)
		{
			RebuildTile(Sorted[Idx].Key);
		}
		TileQueue.Reset();
		for (; Idx < Sorted.Num(); ++Idx) TileQueue.Add(Sorted[Idx].Key);
	}

	// 内圈就绪判定：InnerReadyCells 半径内所有需要的 tile 均已激活，才启用下沉与物理细高度矩形
	bool bInnerReady = true;
	for (uint32 Key : Needed)
	{
		int32 TX, TY;
		P71_UnpackKey(Key, TX, TY);
		const int32 NCX = TX * P71_TileCells + P71_TileCells / 2;
		const int32 NCY = TY * P71_TileCells + P71_TileCells / 2;
		if (FMath::Max(FMath::Abs(NCX - CI), FMath::Abs(NCY - CJ)) > P71_InnerReadyCells) continue;
		const FTerrainTileState* Tile = Tiles.Find(Key);
		if (!Tile || !Tile->bActive) { bInnerReady = false; break; }
	}
	bSinkEnabled = bInnerReady;

	if (bInnerReady)
	{
		// 物理高度矩形：内圈返回细网格插值；矩形外保持粗网格
		FuelTypesLocal::SinaiPatchSetRect(NewCenter.X, NewCenter.Y, P71_PhysHalfCm, true);
		if (NearPatchMPCInst)
		{
			// SinkHalf = (覆盖 − 羽化 − 3) 细格；SinkFeather = 3 细格；下沉退出点落在内圈边界之外
			const float SinkHalf = static_cast<float>(P71_CoverCells - P71_FeatherCells - 3) * StepFine;
			const float SinkFeather = 3.f * StepFine;
			NearPatchMPCInst->SetScalarParameterValue(TEXT("PatchCX"), NewCenter.X);
			NearPatchMPCInst->SetScalarParameterValue(TEXT("PatchCY"), NewCenter.Y);
			NearPatchMPCInst->SetScalarParameterValue(TEXT("SinkHalf"), SinkHalf);
			NearPatchMPCInst->SetScalarParameterValue(TEXT("SinkFeather"), SinkFeather);
			NearPatchMPCInst->SetScalarParameterValue(TEXT("SinkDepth"), P71_SinkDepthCm);
			NearPatchMPCInst->SetScalarParameterValue(TEXT("Enabled"), 1.f);
		}
		SetNearVisible(true);
	}
	else
	{
		FuelTypesLocal::SinaiPatchSetRect(0.f, 0.f, 0.f, false);
		if (NearPatchMPCInst) NearPatchMPCInst->SetScalarParameterValue(TEXT("Enabled"), 0.f);
		SetNearVisible(false);
	}

	// 低频流式状态日志（2s 一条），供 QA 核对
	static double LastP71Log = 0.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastP71Log >= 2.0)
	{
		LastP71Log = Now;
		int32 Active = 0;
		for (const auto& It : Tiles) if (It.Value.bActive) ++Active;
		const float SinkHalfM = static_cast<float>(P71_CoverCells - P71_FeatherCells - 3) * StepFine * 0.01f;
		UE_LOG(LogTemp, Display,
			TEXT("[FR-TERPATCH] stream: built=%d queued=%d active=%d half=%.1fm physHalf=%.0fm sinkHalf=%.1fm sinkDepth=%.0fcm"),
			Active, TileQueue.Num(), Active, P71_CoverCells * StepFine * 0.01f, P71_PhysHalfCm * 0.01f, SinkHalfM, P71_SinkDepthCm);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSinaiMap::EndPlay
// 作用：P71-B 清场：退出赛事 / 销毁场景时清空 tile 队列与已建缓存、清空 NearTerrainMesh 全部 section、
//   复位 MPC_FuelWind 下沉标量与物理高度矩形、释放 MPC 实例引用。新世界新建 AFuelSinaiMap 后，
//   InitNearTerrainPatch 会从新 GetWorld() 重新绑定 ParameterCollectionInstance，从头走流式激活流程。
// ----------------------------------------------------------------------------
void AFuelSinaiMap::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// 清空待建队列与已建 tile（P82-2：销毁全部 tile 组件，释放独立包围盒渲染代理）
	TileQueue.Reset();
	for (auto& It : Tiles)
	{
		if (It.Value.CompIndex >= 0 && NearTileComps.IsValidIndex(It.Value.CompIndex) && NearTileComps[It.Value.CompIndex])
		{
			NearTileComps[It.Value.CompIndex]->ClearAllMeshSections();
		}
		It.Value.CompIndex = -1;
	}
	Tiles.Reset();
	FreeTileComps.Reset();
	for (UProceduralMeshComponent* C : NearTileComps)
	{
		if (C)
		{
			C->ClearAllMeshSections();
			C->SetVisibility(false);
			C->DestroyComponent();
		}
	}
	NearTileComps.Reset();
	bNearTerrainVisible = false;

	// 复位物理高度矩形（未激活，全图恢复粗网格高度行为）
	FuelTypesLocal::SinaiPatchSetRect(0.f, 0.f, 0.f, false);

	// 复位 MPC 下沉标量（Enabled=0 后其余标量不生效；全部写 0 保证干净）
	if (NearPatchMPCInst)
	{
		NearPatchMPCInst->SetScalarParameterValue(TEXT("Enabled"), 0.f);
		NearPatchMPCInst->SetScalarParameterValue(TEXT("PatchCX"), 0.f);
		NearPatchMPCInst->SetScalarParameterValue(TEXT("PatchCY"), 0.f);
		NearPatchMPCInst->SetScalarParameterValue(TEXT("SinkHalf"), 0.f);
		NearPatchMPCInst->SetScalarParameterValue(TEXT("SinkFeather"), 0.f);
		NearPatchMPCInst->SetScalarParameterValue(TEXT("SinkDepth"), 0.f);
	}
	NearPatchMPCInst = nullptr;
	TileTerrainMID = nullptr;
	bTileMatReady = false;
	bSinkEnabled = false;
	CenterNodeI = CenterNodeJ = -1;
	TileCenter = FVector2D(1e9f, 1e9f);
}
