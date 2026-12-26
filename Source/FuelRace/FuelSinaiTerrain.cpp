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
// Terrain / sea / road / overlays
// =================================================================================================
void AFuelSinaiMap::BuildTerrain()
{
	using namespace FuelSinaiLocal;
	const double T0 = FPlatformTime::Seconds();
	// Sinai terrain uses its own vertex-colour x neutral sand-grain material (the PR M_Terrain detail is cracked
	// mud, which made every Sinai lowland read as a wadi).
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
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
		float WarmW[7];
		FFuelTerrain::SinaiLayerWeightsAt(OX, 0.f, WarmW);
		FFuelTerrain::SinaiColorAt(OX, 0.f);
		FFuelTerrain::SinaiGripAt(OX, 0.f);
	}

	// Phase 1: height grid (row-parallel).
	TArray<float> Zs;
	Zs.SetNumUninitialized(V * V);
	const float XBase = OX - Half;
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
		ChunkComp->CreateMeshSection_LinearColor(0, D.Verts, D.Tris, D.Normals, D.UV0, D.UV1, D.UV2, D.UV3, D.Colors, D.Tangents, false, false);
		ChunkComp->SetMaterial(0, TerrainMat);
		TerrainChunks.Add(ChunkComp);
		D = FChunkMeshData(); // free the transient arrays as soon as the section copied them
	}
	const double T3 = FPlatformTime::Seconds();
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF Sinai terrain: height %.2fs, sample+normals %.2fs, mesh sections %.2fs, total %.2fs (%d verts, %d chunks)"),
		T1 - T0, T2 - T1, T3 - T2, T3 - T0, V * V, CPS * CPS);
	(void)TerrainMat;
}

void AFuelSinaiMap::BuildCorridorMesh()
{
	BuildCorridorMeshForEvent(FFuelTracks::GetActiveEvent());
}

void AFuelSinaiMap::BuildCorridorMeshForEvent(int32 EvIdx)
{
	using namespace FuelSinaiLocal;
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
	for (UProceduralMeshComponent* C : CorridorChunks) { if (C) C->DestroyComponent(); }
	CorridorChunks.Reset();
	// P0 fix: the 200 m detail strip floated 4-6 cm above the coarse terrain and (a) was still shadow-casting in practice,
	// painting a 200 m black band along every road from the air (with sand "holes" where base terrain poked through), and
	// (b) its 2.5 m rows could not follow the 19.5 m coarse mesh chords. The road ribbon itself already samples
	// max(HeightCm, CoarseMeshZ+9)+3..5 cm, i.e. it is strictly above the rendered base mesh, so the strip is retired.
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Corridor strip retired (road ribbon clears coarse mesh directly) event=%d"), EvIdx);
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

	auto SkirtHeight = [&](float AX, float AY) -> float
	{
		const float LX = (AX - OX) * 0.01f, LY = AY * 0.01f;
		const float CX = FMath::Clamp(LX, -HalfM, HalfM), CY = FMath::Clamp(LY, -HalfM, HalfM);
		const float EdgeZ = FFuelTerrain::HeightCm(OX + CX * 100.f, CY * 100.f);
		const float DOut = FMath::Max(FMath::Abs(LX), FMath::Abs(LY)) - HalfM;
		if (DOut <= 0.f) return EdgeZ;
		const float T = FuelSinaiLocal::SS(0.f, 14000.f, DOut);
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
	AddGrid(OX - OutCm, OX + OutCm, Inn, OutCm, 220, 76);       // north
	AddGrid(OX - OutCm, OX + OutCm, -OutCm, -Inn, 220, 76);     // south
	AddGrid(OX - OutCm, OX - Inn, -Inn, Inn, 76, 90);           // west
	AddGrid(OX + Inn, OX + OutCm, -Inn, Inn, 76, 90);           // east
	HorizonLandMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, UV1, UV2, UV3, Colors, Tangents, false, false);
	HorizonLandMesh->SetCastShadow(false);
	if (TerrainMat) HorizonLandMesh->SetMaterial(0, TerrainMat);
}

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
		const float OutM = 140000.f;
		auto AddQuad = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Col)
		{
			const int32 A = Verts.Num();
			// Outer deep-water ring 4 cm below the inner sea grid to avoid coplanar z-fighting.
			Verts.Add(FVector(X0, Y0, -4.f)); Verts.Add(FVector(X1, Y0, -4.f)); Verts.Add(FVector(X0, Y1, -4.f)); Verts.Add(FVector(X1, Y1, -4.f));
			for (int32 K = 0; K < 4; ++K) { Normals.Add(FVector::UpVector); UVs.Add(FVector2D::ZeroVector); Colors.Add(Col); }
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
	ParallelFor(NumSea, [&](int32 VIdx)
	{
		const int32 Key = VertKeys[VIdx];
		const int32 IX = Key % GV, IY = Key / GV;
		const float LXM = -HalfM + IX * StepCm * 0.01f;
		const float LYM = -HalfM + IY * StepCm * 0.01f;
		const int32 Idx = BaseIdx + VIdx;
		Verts[Idx] = FVector(OX + LXM * 100.f, LYM * 100.f, 0.f);
		Normals[Idx] = FVector::UpVector;
		const float SDist = ShoreDistM(LXM, LYM);
		UVs[Idx] = FVector2D(SDist * 0.001f, 0.f);   // km to shore for foam bands in M_Sea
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
	P->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (SeaMaster)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SeaMaster, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f, 1.f));
		P->SetMaterial(0, MID);
		MapMIDs.Add(MID);
	}
}
