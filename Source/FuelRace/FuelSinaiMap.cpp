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

namespace FuelSinaiLocal
{
	const FLinearColor OrangeNeon(1.f, 0.22f, 0.02f, 1.f);

	float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	const TCHAR* MeshPath(const TCHAR* Name)
	{
		static TMap<FString, FString> Cache;
		const FString N(Name);
		if (const FString* Found = Cache.Find(N)) return **Found;
		const FString P = FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name);
		FString& Stored = Cache.Add(N, P);
		return *Stored;
	}
}

// =================================================================================================
// FFuelSinaiRouteSampler
// =================================================================================================
void FFuelSinaiRouteSampler::Init(int32 InEventIdx)
{
	EventIdx = (InEventIdx < 0) ? FFuelTracks::GetActiveEvent() : InEventIdx;
	if (!FFuelTracks::IsSinaiEvent(EventIdx)) EventIdx = 0;
	T = &FFuelTracks::Get(EventIdx);
	const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
	NumStages = FMath::Clamp(Def.GateControls.Num(), 1, FuelConst::SinaiStageCount);
	for (int32 K = 0; K <= FuelConst::SinaiStageCount; ++K) GateSample[K] = 0;
	GateSample[0] = T->ControlToSample.IsValidIndex(0) ? T->ControlToSample[0] : 0;
	for (int32 K = 0; K < NumStages; ++K)
	{
		const int32 Ctrl = FFuelTracks::GateControl(EventIdx, K);
		GateSample[K + 1] = T->ControlToSample.IsValidIndex(Ctrl) ? T->ControlToSample[Ctrl] : T->Samples.Num() - 1;
	}
}

float FFuelSinaiRouteSampler::StageStartDist(int32 Stage) const
{
	return T->SampleDistances[GateSample[FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1))]];
}

float FFuelSinaiRouteSampler::StageLen(int32 Stage) const
{
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1));
	return FMath::Max(0.f, T->SampleDistances[GateSample[K + 1]] - T->SampleDistances[GateSample[K]]);
}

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
	const FVector R(-D.Y, D.X, 0.f);
	FVector Out = P + R * (LateralM * 100.f);
	Out.Z = FFuelTerrain::SinaiMeshHeightCm(Out.X, Out.Y);
	if (OutDir) *OutDir = D;
	return Out;
}

// =================================================================================================
// AFuelSinaiMap
// =================================================================================================
AFuelSinaiMap::AFuelSinaiMap()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SinaiRoot"));
	RootComponent = SceneRoot;

	RoadMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiRoadMesh"));
	RoadMesh->SetupAttachment(SceneRoot);
	RoadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RoadMesh->SetMobility(EComponentMobility::Movable);
	RoadMesh->bUseAsyncCooking = false;

	// Tyre-track ribbon ring buffer (procedural quads laid just above the road behind the player's wheels).
	TireTrackMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TireTrackMesh"));
	TireTrackMesh->SetupAttachment(SceneRoot);
	TireTrackMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TireTrackMesh->SetMobility(EComponentMobility::Movable);
	TireTrackMesh->SetCastShadow(false);
	TireTrackMesh->bUseAsyncCooking = false;
#if !UE_BUILD_SHIPPING
	// Dev-only QA matrix overlay (cell outlines + A1..S20 labels); never cooked into Shipping builds.
	DevGridMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("DevGridMesh"));
	DevGridMesh->SetupAttachment(SceneRoot);
	DevGridMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DevGridMesh->SetMobility(EComponentMobility::Movable);
	DevGridMesh->SetCastShadow(false);
	DevGridMesh->bUseAsyncCooking = false;
	DevGridMesh->SetVisibility(false);
#endif
	SeaMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiSeaMesh"));
	SeaMesh->SetupAttachment(SceneRoot);
	SeaMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SeaMesh->SetMobility(EComponentMobility::Movable);
	SeaMesh->SetCastShadow(false);
	SeaMesh->bUseAsyncCooking = false;
	OverlayMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiOverlayMesh"));
	OverlayMesh->SetupAttachment(SceneRoot);
	OverlayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OverlayMesh->SetMobility(EComponentMobility::Movable);
	OverlayMesh->bUseAsyncCooking = false;
}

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

void AFuelSinaiMap::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Host) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	// Live tyre tracks behind the player's wheels on the Sinai road ribbon + dev QA grid label LOD.
	UpdateTireTracks(Dt);
	UpdateClothFlags(Dt);
	UpdateDevGridLabels();
}

FVector AFuelSinaiMap::StagePointCm(int32 Stage, float Fraction, FVector* OutDir) const
{
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, RS.NumStages - 1));
	return RS.PosAt(K, RS.StageLen(K) * FMath::Clamp(Fraction, 0.f, 1.f), OutDir);
}

float AFuelSinaiMap::StageLengthM(int32 Stage) const
{
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, RS.NumStages - 1));
	return RS.StageLen(K);
}

void AFuelSinaiMap::SetRoadVisible(bool bVisible)
{
	// P11: no ribbon -> never show RoadMesh (empty anyway); tyre tracks still clear when hidden.
	if (RoadMesh) RoadMesh->SetVisibility(bVisible && bRoadRibbonEnabled);
	if (!bVisible) ClearTireTracks();
}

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

// -------------------------------------------------------------------------------------------------
// Near-route detail mesh: 2.5 m along the ribbon, 2.5 m lateral within +-40 m and 5 m lateral out to 100 m.
// It samples the exact 4097^2 height field (FFuelTerrain::SinaiMeshHeightCm), so the road ribbon and
// ground strips still sit on the same surface, while the 19.5 m base mesh no longer shows triangles or
// stair-step ridges at ground level. Outer column sinks 40 cm to bury the seam under the base terrain.
// Height of the *rendered* 2049-vertex base terrain triangle at (X,Y): bilinear interpolation of the coarse grid
// samples. Ribbons / detail meshes must clear this, not the finer analytic height, or the coarse mesh pokes through.
static float SinaiCoarseMeshZCm(float X, float Y)
{
	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float Step = (Half * 2.f) / static_cast<float>(FuelConst::SinaiTerrainCells);
	const float FX = FMath::Clamp((X - (OX - Half)) / Step, 0.f, static_cast<float>(FuelConst::SinaiTerrainCells) - 0.001f);
	const float FY = FMath::Clamp((Y + Half) / Step, 0.f, static_cast<float>(FuelConst::SinaiTerrainCells) - 0.001f);
	const int32 IX = FMath::FloorToInt(FX), IY = FMath::FloorToInt(FY);
	const float TX = FX - IX, TY = FY - IY;
	const float X0 = OX - Half + IX * Step, X1 = X0 + Step;
	const float Y0 = -Half + IY * Step, Y1 = Y0 + Step;
	const float Z00 = FFuelTerrain::HeightCm(X0, Y0), Z10 = FFuelTerrain::HeightCm(X1, Y0);
	const float Z01 = FFuelTerrain::HeightCm(X0, Y1), Z11 = FFuelTerrain::HeightCm(X1, Y1);
	// Match BuildTerrain() exactly: diagonal B(IX+1,IY) -> C(IX,IY+1).
	if (TX + TY <= 1.f) return Z00 + (Z10 - Z00) * TX + (Z01 - Z00) * TY;
	return Z11 + (Z01 - Z11) * (1.f - TX) + (Z10 - Z11) * (1.f - TY);
}

// P1 ridge guard: highest rendered-terrain height over the quad cell around Q (half sizes AH along-track, AW across-track).
// Ground sheets (road ribbon, verge strips, apron) are triangles spanning up to 2.5 m between vertices; the rendered
// terrain is a 19.5 m triangulated surface with sharp ridges on the diagonals, so a sheet vertex sitting exactly on the
// surface height still lets the ridge poke through the middle of a sheet triangle. Lifting each vertex to the max of the
// 9 samples (centre, 4 edge midpoints, 4 corners = its own bilinear cell) keeps the whole sheet triangle above terrain:
// no poke-through, and no sinking columns (which used to render as black bands).
static float SinaiSheetZCm(float X, float Y, const FVector& D, const FVector& R, float AH, float AW)
{
	float Z = FFuelTerrain::SinaiMeshHeightCm(X, Y);
	// P3: adaptive stencil (<= 1.25 m spacing) covering the whole +-AH / +-AW footprint. The old fixed 3x3 only sampled
	// +-125 cm along and +-AW across, so on hillsides the 19.5 m terrain triangles kinked between samples and poked
	// through the sheets; now every footprint up to +-5 m is max-queried on a dense grid.
	const int32 ND = FMath::Clamp(FMath::CeilToInt(AH / 125.f), 1, 4);
	const int32 NR = FMath::Clamp(FMath::CeilToInt(AW / 125.f), 1, 4);
	for (int32 ID = -ND; ID <= ND; ++ID)
	{
		for (int32 IR = -NR; IR <= NR; ++IR)
		{
			if (ID == 0 && IR == 0) continue;
			const float PX = X + D.X * (AH * ID / ND) + R.X * (AW * IR / NR);
			const float PY = Y + D.Y * (AH * ID / ND) + R.Y * (AW * IR / NR);
			Z = FMath::Max(Z, FFuelTerrain::SinaiMeshHeightCm(PX, PY));
		}
	}
	return Z;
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
		const float T = SS(0.f, 14000.f, DOut);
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

void AFuelSinaiMap::BuildRoad()
{
	BuildRoadForEvent(0);
}

void AFuelSinaiMap::BuildRoadForEvent(int32 EvIdx)
{
	using namespace FuelSinaiLocal;
	UProceduralMeshComponent* M = RoadMesh;
	if (!M) return;
	if (!RoadMaster) RoadMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiRoad.M_SinaiRoad"));
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	M->ClearAllMeshSections();
	M->SetCastShadow(false); // road ribbon is 1-3 cm above terrain: casting shadows made dithered black bands in aerial shots
	InitTireTrackMesh();
	// P11: track texture ribbon retired for now (`移除赛道贴图（暂时弃用，资源不用删除）`). Stages drive on the terrain material
	// itself; the RM meshes / M_SinaiRoad / T_Sinai_RoadSS* assets stay untouched for an easy re-enable.
	if (!bRoadRibbonEnabled) return;
	const FTrackData& T = FFuelTracks::Get(EvIdx);
	FFuelSinaiRouteSampler RS; RS.Init(EvIdx);
	for (int32 Stage = 0; Stage < RS.NumStages; ++Stage)
	{
		const int32 Section = Stage;
		const int32 S0 = RS.GateSample[Stage], S1 = RS.GateSample[Stage + 1];
		if (S1 <= S0) continue;
		const float HalfW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage);
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		const float ShoulderCm = 190.f;
		// P3: 7 columns (was 5). The carriageway used to span a single 2-triangle quad per side, so a hillside bulge
		// between the crown and the road edge rose straight through the ribbon; mid-lane columns follow the crest.
		const int32 Cols = 7;
		const float Offs[7] = { -HalfW - ShoulderCm, -HalfW, -HalfW * 0.5f, 0.f, HalfW * 0.5f, HalfW, HalfW + ShoulderCm };
		const float VCoord[7] = { -0.17f, 0.f, 0.25f, 0.5f, 0.75f, 1.f, 1.17f };
		// P1: resample the stage every 2.5 m (T.Samples are ~84 m apart; chords between them dove metres under the
		// 19.5 m terrain mesh, leaving only dashed fragments of ribbon visible on dunes).
		const float StageLen = FMath::Max(1.f, RS.StageLen(Stage));
		const int32 Count = FMath::Clamp(FMath::CeilToInt(StageLen / 2.5f) + 1, 2, 6000);
		Verts.Reserve(Count * Cols); Normals.Reserve(Count * Cols); UVs.Reserve(Count * Cols); Colors.Reserve(Count * Cols);
		// P1: U is accumulated per column along the real arc length of that column. Previously every column shared the
		// centreline distance, so in bends the outer edge got progressively stretched (and the inner edge squeezed).
		float ColU[7] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
		FVector PrevQ[7];
		for (int32 I = 0; I < Count; ++I)
		{
			const float AtM = StageLen * static_cast<float>(I) / static_cast<float>(Count - 1);
			FVector D;
			const FVector P = RS.PosAt(Stage, AtM, &D, 0.f);
			D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
			const FVector R(-D.Y, D.X, 0.f);
			for (int32 J = 0; J < Cols; ++J)
			{
				const FVector Q = P + R * Offs[J];
				if (I > 0) ColU[J] += static_cast<float>(FVector::Dist2D(Q, PrevQ[J])) / 2400.f; // 24 m = 2400 cm per tile along each column (Dist2D is in cm!)
				PrevQ[J] = Q;
				const bool bShoulder = (J == 0 || J == Cols - 1);
				// P3: footprint half-extent across = half of the WIDER neighbouring quad (the old Min picked the 0.95 m shoulder
				// gap for the road-edge columns and left the whole 5 m lane quad unsampled -> hillside poke-through).
				const float PvF = J > 0 ? FMath::Abs(Offs[J] - Offs[J - 1]) : 0.f;
				const float NxF = J < Cols - 1 ? FMath::Abs(Offs[J + 1] - Offs[J]) : 0.f;
				const float JW = FMath::Max(PvF, NxF) * 0.5f;
				// Glue the ribbon to the *rendered* terrain triangles with the ridge guard: +4.0 cm shoulder, +4.6 cm lane,
				// +6.6 cm crown (the dense stencil already carries the max terrain rise over the footprint).
				const float BaseZ = SinaiSheetZCm(Q.X, Q.Y, D, R, 125.f, JW);
				const float Z = BaseZ + (bShoulder ? 4.0f : 4.6f + (J == 3 ? 2.0f : 0.f));
				Verts.Add(FVector(Q.X, Q.Y, Z));
				Normals.Add(J == 3 ? FVector::UpVector : FFuelTerrain::NormalAt(Q.X, Q.Y));
				UVs.Add(FVector2D(ColU[J], VCoord[J]));
				// Explicit tangent along the ribbon (+U). With an empty tangent array the tangent basis was degenerate
				// and the road normal map shaded the near ribbon black (far mips flattened it back to orange).
				Tangents.Add(FProcMeshTangent(D.X, D.Y, D.Z));
				Colors.Add(bShoulder ? FFuelTerrain::ColorAt(Q.X, Q.Y) : FLinearColor::White);
			}
		}
		for (int32 I = 0; I < Count - 1; ++I)
		{
			for (int32 J = 0; J < Cols - 1; ++J)
			{
				const int32 A = I * Cols + J, B = A + 1, C = (I + 1) * Cols + J, Dd = C + 1;
				// UE front face is the reverse of the right-hand cross. Here R x D = -Z, so (A,B,C) is the real UP-facing
				// front face (same convention as BuildTerrain's A,C,B with +Y/+X axes). The A,C,B swap here faced DOWN
				// and two-sided lighting flipped the normal to -Z from above -> near ribbon rendered black.
				Tris.Add(A); Tris.Add(B); Tris.Add(C);
				Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
			}
		}
		M->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		if (RoadMaster)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RoadMaster, this);
			const int32 TexStage = Stage % 10 + 1;
			const FString TexName = FString::Printf(TEXT("T_Sinai_RoadSS%d"), TexStage);
			UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName));
			if (!Tex) UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Road texture MISSING: %s (event %d stage %d)"), *TexName, EvIdx, Stage);
			if (Tex)
			{
				MID->SetTextureParameterValue(TEXT("Tex"), Tex);
			}
			// Optional per-stage relief map (T_Sinai_RoadSS2_N .. SS9_N); asphalt stages keep the flat normal.
			const FString NrmName = TexName + TEXT("_N");
			UTexture* Nrm = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *NrmName, *NrmName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Nrm) Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_Sinai_Flat_N.T_Sinai_Flat_N"));
			if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
			// P10 per-stage roughness map (T_Sinai_RoadSS*_R.png .r: real Rough map lifted to dry-desert values)
			const FString RoughName = TexName + TEXT("_R");
			UTexture* RoughTex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *RoughName, *RoughName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (RoughTex) MID->SetTextureParameterValue(TEXT("RoughTex"), RoughTex);
			MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
			M->SetMaterial(Section, MID);
			MapMIDs.Add(MID);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Road ribbon rebuilt: event=%d stages=%d sections=%d roadMat=%d"), EvIdx, RS.NumStages, M->GetNumSections(), RoadMaster != nullptr);
}

// =================================================================================================
// Live tyre tracks (road ribbon ring buffer)
// =================================================================================================
void AFuelSinaiMap::InitTireTrackMesh()
{
	if (!TireTrackMesh) return;
	TireTrackMesh->ClearAllMeshSections();
	const int32 Cap = 512;
	const int32 QuadsPerSlot = 4;          // one quad per wheel per emit
	const int32 VertsPerSlot = QuadsPerSlot * 4;
	const int32 NumVerts = Cap * VertsPerSlot;
	TireTrackVerts.Init(FVector(0.f, 0.f, -20000.f), NumVerts);
	TireTrackNormals.Init(FVector::UpVector, NumVerts);
	TireTrackUVs.SetNumZeroed(NumVerts);
	TireTrackColors.Init(FLinearColor::White, NumVerts);
	TArray<int32> Tris; Tris.Reserve(Cap * QuadsPerSlot * 6);
	for (int32 S = 0; S < Cap; ++S)
	{
		for (int32 Q = 0; Q < QuadsPerSlot; ++Q)
		{
			const int32 B = S * VertsPerSlot + Q * 4;
			Tris.Add(B); Tris.Add(B + 1); Tris.Add(B + 2);
			Tris.Add(B + 1); Tris.Add(B + 3); Tris.Add(B + 2);
		}
	}
	TArray<FProcMeshTangent> Tangents;
	Tangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), NumVerts);
	TireTrackMesh->CreateMeshSection_LinearColor(0, TireTrackVerts, Tris, TireTrackNormals, TireTrackUVs, TireTrackColors, Tangents, false, false);
	if (UMaterialInterface* TrackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_TireTrack.M_TireTrack")))
		TireTrackMesh->SetMaterial(0, TrackMat);
	TireTrackHead = 0;
	bTireTrackReady = true;
	bTireTrackDirty = false;
	for (int32 W = 0; W < 4; ++W) bTireTrackValid[W] = false;
}

void AFuelSinaiMap::ClearTireTracks()
{
	if (!TireTrackMesh || !bTireTrackReady) return;
	for (FVector& Vv : TireTrackVerts) Vv = FVector(0.f, 0.f, -20000.f);
	TArray<FProcMeshTangent> Tangents;
	Tangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), TireTrackVerts.Num());
	TireTrackMesh->UpdateMeshSection_LinearColor(0, TireTrackVerts, TireTrackNormals, TireTrackUVs, TireTrackColors, Tangents, false);
	TireTrackHead = 0;
	bTireTrackDirty = false;
	for (int32 W = 0; W < 4; ++W) bTireTrackValid[W] = false;
}

// Live tyre tracks: every ~1.35 m of travel each wheel stamps a dark quad onto the road surface (4.6 cm above the
// rendered terrain triangles, i.e. just above the ribbon's 1.2-3.0 cm crown). Old quads are recycled ring-buffer style
// (~690 m of history per wheel), so the ribbon costs one small mesh update per emit and zero extra draw calls.
void AFuelSinaiMap::UpdateTireTracks(float Dt)
{
	if (!bTireTrackReady || !TireTrackMesh || !Host || Host->GetActiveRouteView() != 0) return;
	const int32 Cap = 512;
	const int32 VertsPerSlot = 16;
	bool bWrote = false;
	// P2: surface-dependent ruts. Rubber on asphalt -> thin near-black marks; sand -> wide soft warm ruts; mud -> dark wet
	// trenches; salt -> pale compressed crust; gravel/rock -> medium grey-brown scuffs. Off-road ruts are stamped too
	// (within 12 m of the road edge) so rooster tails leave a trail across the verge.
	for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
	{
		AFuelVehicle* Veh = *It;
		if (!Veh || Veh->IsAIDriven()) continue;
		for (int32 W = 0; W < 4; ++W)
		{
			const FVector Cur = Veh->GetWheelContactWorld(W);
			if (!bTireTrackValid[W]) { TireTrackPrev[W] = Cur; bTireTrackValid[W] = true; continue; }
			FVector Delta = Cur - TireTrackPrev[W];
			Delta.Z = 0.f;
			const float Len = Delta.Size();
			if (Len < 135.f) continue;
			const FVector A = TireTrackPrev[W];
			TireTrackPrev[W] = Cur;
			if (Len > 900.f) continue; // reset / teleport: break the ribbon instead of smearing across the map
			int32 Sg; float Dcm;
			FFuelTerrain::SinaiNearest(Cur.X, Cur.Y, Sg, Dcm);
			Sg = FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1);
			const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(Sg);
			const bool bOnRoad = bRoadRibbonEnabled && Dcm <= Hw + 60.f;
			if (!bOnRoad && Dcm > Hw + 1200.f) continue; // > 12 m off the road edge: skip
			float HalfTrack = 11.0f;
			FLinearColor TC(0.05f, 0.042f, 0.034f, 0.62f);
			auto SetRut = [&](float Half, float R, float G, float B, float Al) { HalfTrack = Half; TC = FLinearColor(R, G, B, Al); };
			switch (Sg)
			{
			case 0: SetRut(bOnRoad ? 9.5f : 24.f, bOnRoad ? 0.035f : 0.60f, bOnRoad ? 0.035f : 0.50f, bOnRoad ? 0.038f : 0.37f, bOnRoad ? 0.66f : 0.58f); break; // asphalt / coastal sand
			case 1: SetRut(bOnRoad ? 16.f : 26.f, 0.50f, 0.40f, 0.28f, bOnRoad ? 0.62f : 0.56f); break; // dune sand
			case 2: SetRut(bOnRoad ? 12.f : 18.f, 0.40f, 0.30f, 0.21f, 0.56f); break; // canyon gravel / sandstone
			case 3: SetRut(bOnRoad ? 13.f : 20.f, 0.55f, 0.47f, 0.36f, 0.50f); break; // coastal / coral gravel
			case 4: SetRut(bOnRoad ? 15.f : 22.f, 0.19f, 0.145f, 0.10f, 0.74f); break; // cracked mud: dark wet trench
			case 5: SetRut(bOnRoad ? 12.f : 20.f, 0.66f, 0.64f, 0.58f, 0.46f); break; // salt pan: pale compressed crust
			case 6: SetRut(bOnRoad ? 13.f : 16.f, 0.36f, 0.32f, 0.27f, 0.58f); break; // mountain gravel / rocky slope
			case 7: SetRut(bOnRoad ? 17.f : 26.f, 0.52f, 0.41f, 0.28f, 0.60f); break; // maze sand
			case 8: SetRut(bOnRoad ? 13.f : 18.f, 0.42f, 0.39f, 0.34f, 0.56f); break; // crushed gravel
			default: SetRut(bOnRoad ? 9.5f : 14.f, 0.04f, 0.04f, 0.045f, bOnRoad ? 0.64f : 0.45f); break; // city asphalt / plaza
			}
			const FVector Dir = Delta / Len;
			const FVector Perp(-Dir.Y, Dir.X, 0.f);
			FVector V0 = A - Perp * HalfTrack, V1 = A + Perp * HalfTrack, V2 = Cur - Perp * HalfTrack, V3 = Cur + Perp * HalfTrack;
			// Hug the rendered mesh: on the ribbon clear the crown (+6.9 cm); off-road take the ridge-guard sheet height + 2.8 cm
			const float ZLift = bOnRoad ? 6.9f : 2.8f;
			auto ZAt = [&](const FVector& V) -> float
			{
				if (bOnRoad) return FFuelTerrain::SinaiMeshHeightCm(V.X, V.Y) + ZLift;
				return SinaiSheetZCm(V.X, V.Y, Dir, Perp, 70.f, HalfTrack * 0.5f) + ZLift;
			};
			V0.Z = ZAt(V0); V1.Z = ZAt(V1); V2.Z = ZAt(V2); V3.Z = ZAt(V3);
			const int32 Base = TireTrackHead * VertsPerSlot + W * 4;
			TireTrackVerts[Base] = V0; TireTrackVerts[Base + 1] = V1; TireTrackVerts[Base + 2] = V2; TireTrackVerts[Base + 3] = V3;
			TireTrackUVs[Base] = FVector2D(0.f, 0.f); TireTrackUVs[Base + 1] = FVector2D(1.f, 0.f);
			TireTrackUVs[Base + 2] = FVector2D(0.f, 1.f); TireTrackUVs[Base + 3] = FVector2D(1.f, 1.f);
			TireTrackColors[Base] = TC; TireTrackColors[Base + 1] = TC; TireTrackColors[Base + 2] = TC; TireTrackColors[Base + 3] = TC;
			bWrote = true;
		}
		if (bWrote) TireTrackHead = (TireTrackHead + 1) % Cap;
	}
	if (bWrote)
	{
		TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), TireTrackVerts.Num());
		TireTrackMesh->UpdateMeshSection_LinearColor(0, TireTrackVerts, TireTrackNormals, TireTrackUVs, TireTrackColors, Tangents, false);
	}
}

// =================================================================================================
// Surface MIDs + ground overlays (photo-textured tiling strips flanking the stages + SS1 start apron)
// =================================================================================================
UMaterialInstanceDynamic* AFuelSinaiMap::MakeSurfaceMID(UMaterialInterface* Master, const TCHAR* TexName, const TCHAR* CacheKey, float UVScale, const FLinearColor* Tint)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	if (!Master) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, this);
	if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), TexName, TexName)))
	{
		MID->SetTextureParameterValue(TEXT("Tex"), Tex);
	}
	// Matching relief map (e.g. ovr|T_Sinai_SaltPan -> T_Sinai_SaltPan_N); the city plaza pad has none -> flat.
	FString NrmName = FString(TexName) + TEXT("_N");
	if (FString(CacheKey) == TEXT("ovr|startpad")) NrmName = TEXT("T_Sinai_Flat_N");
	UTexture* Nrm = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *NrmName, *NrmName), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Nrm) Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_Sinai_Flat_N.T_Sinai_Flat_N"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
	MID->SetVectorParameterValue(TEXT("Tint"), Tint ? *Tint : FLinearColor::White);
	MID->SetScalarParameterValue(TEXT("UVScale"), UVScale); // tiles Poly Haven photo textures denser on box-mapped rocks
	MIDCache.Add(CacheKey, MID);
	MapMIDs.Add(MID);
	return MID;
}

void AFuelSinaiMap::BuildOverlays()
{
	using namespace FuelSinaiLocal;
	if (!OverlayMesh) return;
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	// P1 feathered verge material (translucent, vertex alpha = opacity). Falls back to the opaque master if the asset is missing.
	if (!GroundBlendMaster) GroundBlendMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGroundBlend.M_SinaiGroundBlend"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!GroundBlendMaster) GroundBlendMaster = GroundMaster;
	if (!GroundMaster) GroundMaster = GroundBlendMaster;
	const FTrackData& T = FFuelTracks::Get(0);
	FFuelSinaiRouteSampler RS; RS.Init(0);
	OverlayMesh->ClearAllMeshSections();
	OverlayMesh->SetCastShadow(false);

	int32 Section = 0;
	// P1 rewrite of the verge sheets flanking every stage road. What changed vs the old AddStrips:
	//  - No column sinks into the ground any more. Outer columns used to drop -8 / -55 / -220 cm to hide the seam,
	//    which produced huge stretched side walls that rendered as black bands beside the road (SS02) and diagonal
	//    texture smear (SS04). Now every vertex rides the rendered coarse terrain triangles + 2.2 cm with a 9-point
	//    ridge-guard stencil (same datum as the road ribbon), so the sheet hugs the terrain everywhere.
	//  - The strip is ~2.5 m x 2.5 m quads (was 2.5 m x 10-20 m), so dune ridges can not poke between columns.
	//  - U is accumulated per column along the real arc length: no stretch / squeeze in bends.
	//  - Vertex alpha fades the outer 45 % of the width to 0 (M_SinaiGroundBlend: translucency = opacity), so the
	//    photo texture dissolves into the terrain material instead of ending in a hard diagonal line.
	auto AddStrips = [&](int32 Stage, float HalfWidthM, float TileM, const TCHAR* TexName, float Gain)
	{
		const float StageLen = FMath::Max(1.f, RS.StageLen(Stage));
		const float RoadHalfM = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		const float InnerM = RoadHalfM + 1.75f; // 15 cm inside the 1.9 m road shoulder (tucks under the ribbon edge)
		const float HW = FMath::Clamp(HalfWidthM, InnerM + 6.f, 48.f);
		const int32 Count = FMath::Clamp(FMath::CeilToInt(StageLen / 2.5f) + 1, 2, 6000);
		const int32 NC = FMath::Clamp(FMath::CeilToInt((HW - InnerM) / 2.5f) + 1, 5, 16);
		const float ColStepM = (HW - InnerM) / static_cast<float>(NC - 1);
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
			Verts.Reserve(Count * NC); Normals.Reserve(Count * NC); UVs.Reserve(Count * NC); Colors.Reserve(Count * NC); Tangents.Reserve(Count * NC);
			TArray<float> ColU; ColU.Init(0.f, NC);
			TArray<FVector> PrevQ; PrevQ.SetNum(NC);
			for (int32 I = 0; I < Count; ++I)
			{
				const float AtM = StageLen * static_cast<float>(I) / static_cast<float>(Count - 1);
				FVector D;
				const FVector P = RS.PosAt(Stage, AtM, &D, 0.f);
				D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
				const FVector R(-D.Y, D.X, 0.f);
				for (int32 J = 0; J < NC; ++J)
				{
					const float Fr = static_cast<float>(J) / static_cast<float>(NC - 1);
					const float OffM = InnerM + (HW - InnerM) * Fr;
					const FVector Q = P + R * (Side * OffM * 100.f);
					if (I > 0) ColU[J] += static_cast<float>(FVector::Dist2D(Q, PrevQ[J])) / (TileM * 100.f); // Dist2D is in cm: TileM metres = TileM*100 cm per tile
					PrevQ[J] = Q;
					const float BaseZ = SinaiSheetZCm(Q.X, Q.Y, D, R, 125.f, ColStepM * 100.f * 0.5f);
					Verts.Add(FVector(Q.X, Q.Y, BaseZ + 2.2f));
					Normals.Add(FFuelTerrain::NormalAt(Q.X, Q.Y));
					UVs.Add(FVector2D(ColU[J], Side * OffM / TileM));
					Tangents.Add(FProcMeshTangent(D.X, D.Y, D.Z));
					// P2 algorithmic edge dissolve: opaque core, then a noise-warped smoothstep feather (width breathes 34-48 %
					// along the road, two octaves) so the sheet edge reads as a wind-blown organic boundary, never a straight rule.
					const float N0 = 0.5f + 0.30f * FMath::Sin(AtM * 0.19f + Side * 1.7f) + 0.20f * FMath::Sin(AtM * 0.53f - Side * 2.9f + 0.8f);
					const float Edge0 = 0.50f + 0.12f * N0;
					const float Fade = 1.f - FMath::SmoothStep(Edge0, 1.0f, Fr);
					Colors.Add(FLinearColor(1.f, 1.f, 1.f, Fade));
				}
			}
			for (int32 I = 0; I < Count - 1; ++I)
			{
				for (int32 J = 0; J < NC - 1; ++J)
				{
					const int32 A = I * NC + J, B = A + 1, C = (I + 1) * NC + J, Dd = C + 1;
					if (Side > 0) { Tris.Add(A); Tris.Add(B); Tris.Add(C); Tris.Add(B); Tris.Add(Dd); Tris.Add(C); }
					else { Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd); }
				}
			}
			OverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
			const FString Key = FString::Printf(TEXT("bld|%s|%.2f"), TexName, Gain);
			const FLinearColor Tint(Gain, Gain, Gain, 1.f);
			if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundBlendMaster, TexName, *Key, 1.f, &Tint))
			{
				// P1 distance fade: beyond ~11-35 m the sheet dissolves into the texture's own linear mean albedo (x Gain)
				// so grazing far ground reads as smooth sand that melts into the terrain instead of striped aniso smear.
				FLinearColor Far(0.55f, 0.44f, 0.30f);
				if (FCString::Stricmp(TexName, TEXT("T_PH_DuneSand")) == 0) Far = FLinearColor(0.610f, 0.468f, 0.300f);
				else if (FCString::Stricmp(TexName, TEXT("T_PH_CoastSand")) == 0) Far = FLinearColor(0.637f, 0.550f, 0.396f);
				else if (FCString::Stricmp(TexName, TEXT("T_PH_CanyonFloor")) == 0) Far = FLinearColor(0.580f, 0.440f, 0.310f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_WadiMud")) == 0) Far = FLinearColor(0.610f, 0.500f, 0.355f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_SaltPan")) == 0) Far = FLinearColor(0.726f, 0.701f, 0.641f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_GravelField")) == 0) Far = FLinearColor(0.575f, 0.520f, 0.425f);
				else if (FCString::Stricmp(TexName, TEXT("T_Sinai_CityPaving")) == 0) Far = FLinearColor(0.560f, 0.450f, 0.330f);
				MID->SetVectorParameterValue(TEXT("FarColor"), FLinearColor(Far.R * Gain, Far.G * Gain, Far.B * Gain, 1.f));
				// P3: the old 4.5-17.5 m early fade is gone - the coastal sheet now keeps its photo detail like the other
				// stages and dissolves by distance-driven opacity dissolve (AlphaStartCm / AlphaSpanCm) instead of a flat fill.
				if (FCString::Stricmp(TexName, TEXT("T_Sinai_CityPaving")) == 0)
					MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.96f * Gain, 0.94f * Gain, 0.90f * Gain, 1.f));
				OverlayMesh->SetMaterial(Section, MID);
			}
			++Section;
		}
	};

	// P0: raised city sidewalk strips (curb face + 4.2 m paving walk + buried outer skirt) along SS10 and the SS1 start apron.
	auto AddSidewalk = [&](int32 Stage, float AtA, float AtB, float InnerM, float WidthM, float TileM)
	{
		const float D0 = RS.StageStartDist(Stage);
		const float StepM = 4.f;
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			TArray<FVector> Verts; TArray<FVector2D> UVs; TArray<int32> Tris; TArray<FVector> Normals; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
			const int32 N = FMath::Max(2, FMath::CeilToInt((AtB - AtA) / StepM) + 1);
			const float ColOff[5] = { InnerM, InnerM, InnerM + 0.35f, InnerM + WidthM * 0.55f, InnerM + WidthM };
			// P1: kerb face starts 14 cm below the local terrain (never a floating skirt), paving top +10 cm, outer kerb edge
			// buried only 25 cm; every vertex takes the max terrain height of its own cell so the walk never dips under it.
			const float ColZ[5] = { -14.f, 10.f, 10.f, 8.5f, -25.f };
			float RowU = 0.f; FVector PrevC = FVector::ZeroVector;
			for (int32 I = 0; I < N; ++I)
			{
				const float At = FMath::Lerp(AtA, AtB, static_cast<float>(I) / static_cast<float>(N - 1));
				FVector D;
				const FVector P = RS.PosAt(Stage, At, &D, 0.f);
				D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
				const FVector R(-D.Y, D.X, 0.f);
				if (I > 0) RowU += static_cast<float>(FVector::Dist2D(P, PrevC)) / (TileM * 100.f); // cm -> TileM metres per tile
				PrevC = P;
				const float U = (D0 / TileM) + RowU;
				for (int32 J = 0; J < 5; ++J)
				{
					const float OffCm = Side * ColOff[J] * 100.f;
					const FVector Q = P + R * OffCm;
					const float GZ = SinaiSheetZCm(Q.X, Q.Y, D, R, (StepM * 50.f), 30.f);
					Verts.Add(FVector(Q.X, Q.Y, GZ + ColZ[J]));
					Normals.Add(J == 0 ? R * Side : FVector::UpVector);
					UVs.Add(FVector2D(U, (ColOff[J] - InnerM) / TileM));
					Colors.Add(FLinearColor::White);
				}
			}
			for (int32 I = 0; I < N - 1; ++I)
			{
				for (int32 J = 0; J < 4; ++J)
				{
					const int32 A = I * 5 + J, B = A + 1, C = (I + 1) * 5 + J, Dd = C + 1;
					if (Side > 0) { Tris.Add(A); Tris.Add(B); Tris.Add(C); Tris.Add(B); Tris.Add(Dd); Tris.Add(C); }
					else { Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd); }
				}
			}
			OverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
			if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TEXT("T_Sinai_CityPaving"), TEXT("ovr|sidewalk")))
			{
				MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.86f, 0.84f, 0.80f));
				OverlayMesh->SetMaterial(Section, MID);
			}
			++Section;
		}
	};

	// Poly Haven CC0 photo textures (cracked mud, salt crust, crushed rock, brick pavers, wind-rippled dune sand,
	// gravelly beach, red canyon floor) tile in real-world metres (see Tools/build_ph_textures.py for the coverage).
	// SS3 canyon floor, SS2 dune highway, SS4 shoreline, SS5 wadi mud, SS6 salt pan, SS8 maze dunes, SS9 gravel, SS10 paving.
	// v6 (4K textures): every photo layer is 4096^2 now, so the tiling distances were pulled in to ~170-1100 px/m.
	// v8 (2026-12-22): those 4K tiles read as busy micro-noise / obvious repeat grids at ground level, so the strip
	// tiling distances were stretched ~2x (density halved): gravel / mud / salt / canyon floor / paving now span 6-12 m
	// per tile instead of 4-6 m.
	// P1: verge texture per stage now follows the terrain palette and brightness (Gain balances each texture to the
	// rendered terrain luminance so the opaque core never reads darker than the ground it melts into). Wadi mud keeps
	// its cracked bed look; the mountain pass gets a sunlit gravel apron (it had none, its dark hills met the road hard).
	AddStrips(1, 46.f, 14.f, TEXT("T_PH_DuneSand"), 1.00f);          // SS2 dunes (P3: 14 m tile so ripples stay crisp near the car)
	AddStrips(2, 42.f, 14.f, TEXT("T_PH_CanyonFloor"), 1.30f);       // SS3 canyon floor
	AddStrips(3, 44.f, 30.f, TEXT("T_PH_CoastSand"), 1.00f);         // SS4 coast
	AddStrips(4, 42.f, 16.f, TEXT("T_Sinai_WadiMud"), 1.22f);        // SS5 wadi cracked bed
	AddStrips(5, 46.f, 12.f, TEXT("T_Sinai_SaltPan"), 1.00f);        // SS6 salt pan
	AddStrips(6, 38.f, 14.f, TEXT("T_Sinai_GravelField"), 1.30f);    // SS7 mountain pass (was bare dark terrain)
	AddStrips(7, 46.f, 14.f, TEXT("T_PH_DuneSand"), 1.00f);          // SS8 maze dunes (P3: 14 m tile)
	AddStrips(8, 42.f, 14.f, TEXT("T_Sinai_GravelField"), 1.30f);    // SS9 gravel shelf
	AddStrips(9, 40.f, 6.f, TEXT("T_Sinai_CityPaving"), 1.00f);      // SS10 city paving

	// SS1 start apron: a paved grid pad under the start grid so the highway prologue launches from asphalt.
	// P1: 4 m x 4 m quads (was 16 m x 12 m) riding the rendered terrain + 3.2 cm with the ridge guard. No edge drops any
	// more (the old outer ring sank 55 cm and left the terrain poking through the pad in several places).
	{
		const FVector C = RS.PosAt(0, 46.f);
		FVector D = FVector::ForwardVector;
		RS.PosAt(0, 46.f, &D);
		D = FVector(D.X, D.Y, 0.f).GetSafeNormal();
		const FVector R(-D.Y, D.X, 0.f);
		const float HL = 64.f, HW = 24.f, TileM = 5.5f; // 4K brick pavers tiled every 5.5 m (~745 px/m) so the apron reads as real paving
		const int32 NX = 32, NY = 12;
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(D.X, D.Y, 0.f), (NX + 1) * (NY + 1));
		for (int32 IY = 0; IY <= NY; ++IY)
		{
			for (int32 IX = 0; IX <= NX; ++IX)
			{
				const float FX = (static_cast<float>(IX) / NX) * 2.f - 1.f;
				const float FY = (static_cast<float>(IY) / NY) * 2.f - 1.f;
				const FVector Q = C + D * (FX * HL * 100.f) + R * (FY * HW * 100.f);
				const float Z = SinaiSheetZCm(Q.X, Q.Y, D, R, HL * 100.f / NX * 0.5f, HW * 100.f / NY * 0.5f) + 3.2f; // under the +4.0..6.6 cm road ribbon
				Verts.Add(FVector(Q.X, Q.Y, Z));
				Normals.Add(FFuelTerrain::NormalAt(Q.X, Q.Y));
				UVs.Add(FVector2D((FX * HL + HL) / TileM, (FY * HW + HW) / TileM));
				Colors.Add(FLinearColor::White);
			}
		}
		const int32 VX = NX + 1;
		for (int32 IY = 0; IY < NY; ++IY)
		{
			for (int32 IX = 0; IX < NX; ++IX)
			{
				const int32 A = IY * VX + IX, B = A + 1, Cc = A + VX, Dd = Cc + 1;
				// Grid rows run along +R, columns along +D; keep the winding upward-facing like the ribbon.
				Tris.Add(A); Tris.Add(Cc); Tris.Add(B);
				Tris.Add(B); Tris.Add(Cc); Tris.Add(Dd);
			}
		}
		OverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		// P3: desert prologue is a packed sand/gravel pad now, not city paving (no asphalt / brick pavers in the desert).
		if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TEXT("T_Sinai_GravelField"), TEXT("ovr|startpad"), 1.f, nullptr))
		{
			MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.30f, 1.28f, 1.24f, 1.f));
			OverlayMesh->SetMaterial(Section, MID);
		}
		++Section;
	}
	// P0: raised kerb + paved sidewalk along the SS10 finish boulevard (both sides) and the SS1 start straight (right side).
	{
		const float L10 = RS.StageLen(9);
		const float HW10 = FFuelTerrain::SinaiRoadHalfWidthCm(9) * 0.01f;
		AddSidewalk(9, 4.f, L10 - 4.f, HW10 + 2.6f, 4.2f, 5.0f);
		// P3: SS1 is a desert stage now - its paved kerb walk is removed (paving stays on the SS10 city boulevard only).
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Overlays rebuilt P1: %d sections, feathered blend master=%d"), Section, (GroundBlendMaster && GroundBlendMaster != GroundMaster) ? 1 : 0);
}

// =================================================================================================
// Dev-only QA grid matrix (never in Shipping): 100 m cells A1..S20 across the Sinai route region
// =================================================================================================
void AFuelSinaiMap::BuildDevGrid()
{
#if !UE_BUILD_SHIPPING
	if (bDevGridBuilt) return;
	bDevGridBuilt = true;
	if (FParse::Param(FCommandLine::Get(), TEXT("NoDevGrid"))) return;
	if (!DevGridMesh) return;
	const float CellCm = FuelConst::SinaiGridCellCm;
	const int32 Cols = FuelConst::SinaiGridCols;
	const int32 Rows = FuelConst::SinaiGridRows;
	const float X0 = FuelConst::SinaiOriginXCm + FuelConst::SinaiGridMinLxM * 100.f;
	const float Y1 = FuelConst::SinaiGridMaxLyM * 100.f;
	const float X1 = X0 + Cols * CellCm;
	const float Y0 = Y1 - Rows * CellCm;

	TArray<FVector> Verts, Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<int32> Tris;
	TArray<FProcMeshTangent> Tangents;
	auto AddLine = [&](const FVector2D& A, const FVector2D& B, float WidthCm, const FLinearColor& Col, float LiftCm)
	{
		const float LenCm = static_cast<float>(FVector2D::Distance(A, B));
		const int32 Segs = FMath::Max(1, FMath::CeilToInt(LenCm / 900.f));
		const FVector2D Dir = (B - A) / LenCm;
		const FVector2D Side(-Dir.Y, Dir.X);
		const float HW = WidthCm * 0.5f;
		for (int32 S = 0; S < Segs; ++S)
		{
			const FVector2D P0 = FMath::Lerp(A, B, static_cast<float>(S) / Segs);
			const FVector2D P1 = FMath::Lerp(A, B, static_cast<float>(S + 1) / Segs);
			const FVector2D Corners[4] = { P0 - Side * HW, P0 + Side * HW, P1 + Side * HW, P1 - Side * HW };
			float MaxZ = -1e9f;
			for (int32 K = 0; K < 4; ++K) MaxZ = FMath::Max(MaxZ, FFuelTerrain::SinaiMeshHeightCm(Corners[K].X, Corners[K].Y));
			const int32 Base = Verts.Num();
			for (int32 K = 0; K < 4; ++K)
			{
				Verts.Add(FVector(Corners[K].X, Corners[K].Y, MaxZ + LiftCm));
				Normals.Add(FVector::UpVector);
				UVs.Add(FVector2D((K == 1 || K == 2) ? 1.f : 0.f, (K >= 2) ? 1.f : 0.f));
				Colors.Add(Col);
				Tangents.Add(FProcMeshTangent(1.f, 0.f, 0.f));
			}
			// Up-facing winding (C0 -> C2 -> C1 / C0 -> C3 -> C2).
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		}
	};
	const FLinearColor MinorCol(1.f, 0.80f, 0.12f, 0.50f);
	const FLinearColor MajorCol(0.15f, 0.95f, 1.f, 0.95f);
	for (int32 C = 0; C <= Cols; ++C)
	{
		const bool bMajor = (C % 5 == 0) || C == 0 || C == Cols;
		const float X = X0 + C * CellCm;
		AddLine(FVector2D(X, Y0), FVector2D(X, Y1), bMajor ? 280.f : 90.f, bMajor ? MajorCol : MinorCol, bMajor ? 36.f : 24.f);
	}
	for (int32 R = 0; R <= Rows; ++R)
	{
		const bool bMajor = (R % 5 == 0) || R == 0 || R == Rows;
		const float Y = Y1 - R * CellCm;
		AddLine(FVector2D(X0, Y), FVector2D(X1, Y), bMajor ? 280.f : 90.f, bMajor ? MajorCol : MinorCol, bMajor ? 36.f : 24.f);
	}
	DevGridMesh->ClearAllMeshSections();
	DevGridMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (UMaterialInterface* GridMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_DevGrid.M_DevGrid")))
		DevGridMesh->SetMaterial(0, GridMat);
	DevGridMesh->SetVisibility(bDevGridVisible);

	UFont* GridFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
	UMaterialInterface* GridTextMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/AntiAliasedTextMaterialTranslucent.AntiAliasedTextMaterialTranslucent"));
	if (!GridTextMat) GridTextMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialOpaque.DefaultTextMaterialOpaque"));
	if (GridTextMat) GridTextMat->AddToRoot(); // keep alive for runtime-built text components in -game
	if (GridFont) GridFont->AddToRoot();
	// UTextRender geometry lies in its local YZ plane (text right = +Y, text up = +Z, faces +X). Flat-on-the-ground
	// text is unreadable from the chase camera, so every cell id is an upright sign rotated to face the oncoming
	// driver: normal = -route tangent, up = world Z, right = cross(up, normal).
	TArray<FVector> AllSamples;
	{
		static const int32 GridEvents[4] = { 0, 3, 4, 5 };
		for (int32 E = 0; E < 4; ++E) AllSamples.Append(FFuelTracks::Get(GridEvents[E]).Samples);
	}
	const TArray<FVector>& RSamples = AllSamples;
	const int32 RSampleCount = RSamples.Num();
	for (int32 R = 0; R < Rows; ++R)
	{
		for (int32 C = 0; C < Cols; ++C)
		{
			const float CX = X0 + (C + 0.5f) * CellCm;
			const float CY = Y1 - (R + 0.5f) * CellCm;
			FVector Dir(1.f, 0.f, 0.f);
			if (RSampleCount > 4)
			{
				int32 BestI = 0;
				float BestD2 = TNumericLimits<float>::Max();
				for (int32 I = 0; I < RSampleCount; ++I)
				{
					const float DDX = RSamples[I].X - CX, DDY = RSamples[I].Y - CY;
					const float D2 = DDX * DDX + DDY * DDY;
					if (D2 < BestD2) { BestD2 = D2; BestI = I; }
				}
				const FVector Tan = (RSamples[FMath::Min(BestI + 2, RSampleCount - 1)] - RSamples[FMath::Max(BestI - 2, 0)]).GetSafeNormal2D();
				if (!Tan.IsNearlyZero()) Dir = Tan;
			}
			const FVector XAxis = -Dir;
			const FVector ZAxis(0.f, 0.f, 1.f);
			const FVector YAxis = FVector::CrossProduct(ZAxis, XAxis);
			const FRotator SignRot = FMatrix(XAxis, YAxis, ZAxis, FVector::ZeroVector).Rotator();
			FString ColName;
				if (C < 26) ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + C));
				else { ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (C / 26) - 1)); ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (C % 26))); }
				const FString Name = FString::Printf(TEXT("%s%d"), *ColName, R + 1);
			UTextRenderComponent* Tx = NewObject<UTextRenderComponent>(this);
			AddInstanceComponent(Tx);
			Tx->SetMobility(EComponentMobility::Movable);
			Tx->SetupAttachment(SceneRoot);
			Tx->SetText(FText::FromString(Name));
			Tx->SetTextRenderColor(FColor(255, 236, 70));
			Tx->SetHorizontalAlignment(EHTA_Center);
			Tx->SetVerticalAlignment(EVRTA_TextCenter);
			Tx->SetWorldSize(320.f); // 3.2 m glyphs: readable ~20-100 m ahead, never blocking the chase camera
			Tx->SetCastShadow(false);
			Tx->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Tx->SetCanEverAffectNavigation(false);
			if (GridTextMat) Tx->SetTextMaterial(GridTextMat);
			if (GridFont) Tx->SetFont(GridFont);
			Tx->SetWorldLocationAndRotation(FVector(CX, CY, FFuelTerrain::SinaiMeshHeightCm(CX, CY) + 360.f), SignRot);
			Tx->RegisterComponent();
			Tx->SetVisibility(false);
			DevGridLabels.Add(Tx);
		}
	}
	DevGridLabelOn.Init(0, DevGridLabels.Num());
	DevGridCurCell = -1;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] DevGrid built: %dx%d cells (%d labels, %d line verts), origin=(%.0f,%.0f) cell=%.0fcm"), Cols, Rows, DevGridLabels.Num(), Verts.Num(), X0, Y0, CellCm);
#endif
}

// Per-frame dev grid label LOD: only cells within 210 m of the chase camera show their id sign (the cell the camera
// is over is highlighted cyan), so screenshots stay clean and the overlay costs a few dozen visibility checks.
void AFuelSinaiMap::UpdateDevGridLabels()
{
#if !UE_BUILD_SHIPPING
	const int32 Num = DevGridLabels.Num();
	if (Num == 0 || DevGridLabelOn.Num() != Num) return;
	if (!bDevGridVisible)
	{
		for (int32 I = 0; I < Num; ++I)
		{
			if (DevGridLabelOn[I]) { DevGridLabelOn[I] = 0; if (DevGridLabels[I]) DevGridLabels[I]->SetVisibility(false); }
		}
		DevGridCurCell = -1;
		return;
	}
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector Cam = PCM ? PCM->GetCameraLocation() : LastDevCamPos;
	if (PCM) LastDevCamPos = Cam;
	const float CellCm = FuelConst::SinaiGridCellCm;
	const int32 Cols = FuelConst::SinaiGridCols;
	const int32 Rows = FuelConst::SinaiGridRows;
	const float X0 = FuelConst::SinaiOriginXCm + FuelConst::SinaiGridMinLxM * 100.f;
	const float Y1 = FuelConst::SinaiGridMaxLyM * 100.f;
	const int32 CurCol = FMath::FloorToInt((Cam.X - X0) / CellCm);
	const int32 CurRow = FMath::FloorToInt((Y1 - Cam.Y) / CellCm);
	const int32 CurCell = (CurCol >= 0 && CurCol < Cols && CurRow >= 0 && CurRow < Rows) ? CurRow * Cols + CurCol : -1;
	if (CurCell != DevGridCurCell)
	{
		if (DevGridCurCell >= 0 && DevGridLabels.IsValidIndex(DevGridCurCell) && DevGridLabels[DevGridCurCell])
			DevGridLabels[DevGridCurCell]->SetTextRenderColor(FColor(255, 236, 70));
		if (CurCell >= 0 && DevGridLabels.IsValidIndex(CurCell) && DevGridLabels[CurCell])
			DevGridLabels[CurCell]->SetTextRenderColor(FColor(40, 235, 255));
		DevGridCurCell = CurCell;
	}
	const float ShowR2 = 21000.f * 21000.f; // 210 m
	for (int32 I = 0; I < Num; ++I)
	{
		const int32 R = I / Cols, C = I % Cols;
		const float DX = X0 + (C + 0.5f) * CellCm - Cam.X;
		const float DY = Y1 - (R + 0.5f) * CellCm - Cam.Y;
		const float D2 = DX * DX + DY * DY;
		// 18 m..210 m from the camera: the cell the camera is parked in never covers its own shot (that id is in the
		// dev HUD readout), neighbours stay readable as small signposts.
		const uint8 bOn = (D2 < ShowR2 && D2 > 1800.f * 1800.f) ? 1 : 0;
		if (bOn != DevGridLabelOn[I])
		{
			DevGridLabelOn[I] = bOn;
			if (DevGridLabels[I]) DevGridLabels[I]->SetVisibility(bOn != 0);
		}
	}
#endif
}

// =================================================================================================
// Instanced-mesh batches
// =================================================================================================
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant)
{
	if (Xf.Num() == 0 || !Host) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing Sinai ISM mesh: %s"), MeshName);
		return nullptr;
	}
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	Host->ApplyPalette(ISM, RockColor, FuelSinaiLocal::OrangeNeon, false, SignVariant);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale)
{
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing Sinai textured ISM mesh: %s"), MeshName);
		return nullptr;
	}
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// Tiled PBR material: M_SinaiGround with Tex + Tex_N (e.g. T_Sinai_Cliff / T_Sinai_Cliff_N, or Poly Haven
	// T_PH_Cliff02_diff / _N with their own baked UVs at UVScale 1).
	const FString Key = FString::Printf(TEXT("cliff|%s|%.2f"), TexName, UVScale);
	if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TexName, *Key, UVScale))
	{
		const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
		for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
	}
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

// =================================================================================================
// Sinai desert rally props: 10 stage gates, boards, grandstands, barriers, flag rows, dune markers,
// lamps, tents, tires, palms, Sharm El-Sheikh city blocks, boulders and sponsor hoardings.
// =================================================================================================
void AFuelSinaiMap::BuildProps()
{
	using namespace FuelSinaiLocal;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	FFuelSinaiRouteSampler RS;
	RS.Init(0);
	auto YawOf = [](const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); };
	const FLinearColor GateSteel(0.30f, 0.29f, 0.28f, 1.f);
	const FLinearColor StandRock(0.42f, 0.39f, 0.35f, 1.f);
	const FLinearColor RedRockS(0.42f, 0.15f, 0.07f, 1.f);
	const FLinearColor WadiRock(0.32f, 0.27f, 0.21f, 1.f);
	const FLinearColor CityRock(0.62f, 0.55f, 0.44f, 1.f);
	const FLinearColor PalmRock(0.30f, 0.24f, 0.17f, 1.f);

	auto AddProp = [&](const TCHAR* MeshName, const FVector& P, float YawDeg, float Scale, const FLinearColor& Rock, int32 Variant) -> UStaticMeshComponent*
	{
		return Host->SpawnPropAt(Path(MeshName), P, FRotator(0.f, YawDeg, 0.f), Scale, Rock, OrangeNeon, false, Variant);
	};
	auto Xf = [](const FVector& P, float YawDeg, float Scale) { return FTransform(FRotator(0.f, YawDeg, 0.f), P, FVector(Scale)); };
	// Route-clearance guard: a point must keep ExtraM metres beyond the half-width of EVERY stage's road corridor
	// (not just the leg it was laid out from). Switchbacks / hairpins put another leg of the same stage right next to
	// a point that looks 15 m "off-road" in local coordinates, which is how boulders used to end up on the raceline.
	auto RouteClear = [](const FVector& Q, float ExtraM)
	{
		int32 Sg; float Dcm; FFuelTerrain::SinaiNearest(Q.X, Q.Y, Sg, Dcm);
		const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
		return Dcm > Hw + ExtraM * 100.f;
	};

	// ---------------------------------------------------------------- Gates (1 start gantry + 9 stage gates + finish arch)
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0);
		if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P0.X, P0.Y, FFuelTerrain::SinaiMeshHeightCm(P0.X, P0.Y) - 12.f), YawOf(D0), 1.0f, GateSteel, 0))
			Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		for (int32 B = 1; B <= 9; ++B)
		{
			const int32 Ctrl = FFuelTracks::GateControl(0, B - 1);
			const FVector P = FFuelTracks::ControlPosCm(0, Ctrl);
			const FVector D = FFuelTracks::ControlDir(0, Ctrl);
			const float Sc = (B == 9) ? 1.34f : 1.0f; // SS10 boulevard is 17 m wide: wider gate frame
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), Sc, GateSteel, B))
				Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		}
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, 9));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, 9));
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_FinishGate"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), 1.0f, GateSteel, 9))
				Host->RegisterGantryLegs(G, 11.0f, 1.32f, 1.45f, 4.6f);
		}
	}

	// Road boards are roadside furniture with light bracing: a car hit knocks them flying.
	auto AddBoard = [&](const FVector& P, float YawDeg, float Scale, int32 Variant)
	{
		if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_RoadBoard"), P, YawDeg, Scale, GateSteel, Variant))
			Host->RegisterPropKnockable(C, 85.f);
	};

	// ---------------------------------------------------------------- Stage road boards (SS2..SS9) + sponsor hoardings
	{
		for (int32 Stage = 1; Stage <= 8; ++Stage)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			FVector D1, D2;
			const FVector P1 = RS.PosAt(Stage, FMath::Min(14.f, Len * 0.2f), &D1, HW + 4.6f);
			const FVector P2 = RS.PosAt(Stage, FMath::Min(Len * 0.5f, Len - 25.f), &D2, -(HW + 4.6f));
			AddBoard(FVector(P1.X, P1.Y, P1.Z - 6.f), YawOf(D1), 1.0f, Stage);
			AddBoard(FVector(P2.X, P2.Y, P2.Z - 6.f), YawOf(D2), 1.0f, Stage);
		}
		// Sponsor hoarding rows: SS9 gravel attack, salt flat straight, dune highway.
		auto SponsorRow = [&](int32 Stage, float StartM, float StepM, int32 Count, int32 Seed)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			for (int32 I = 0; I < Count; ++I)
			{
				const float At = StartM + I * StepM;
				if (At > Len - 6.f) break;
				const float Side = ((I + Seed) & 1) ? 1.f : -1.f;
				FVector D;
				const FVector P = RS.PosAt(Stage, At, &D, Side * (HW + 4.4f));
				AddBoard(FVector(P.X, P.Y, P.Z - 6.f), YawOf(D), 1.05f, 100 + ((I + Seed) % 6));
			}
		};
		SponsorRow(8, 10.f, 34.f, 16, 0);     // SS9 gravel attack: dense hoarding line
		SponsorRow(1, 120.f, 150.f, 6, 2);    // SS2 dune highway
		SponsorRow(5, 60.f, 80.f, 5, 1);      // SS6 salt flat
		SponsorRow(3, 380.f, 110.f, 8, 3);    // SS4 coastal road
	}

	// ---------------------------------------------------------------- Grandstands
	{
		auto AddStand = [&](int32 Stage, float AtM, float LateralM, float Scale)
		{
			FVector D;
			const FVector P = RS.PosAt(Stage, AtM, &D, LateralM);
			if (!RouteClear(P, 6.f)) return;
			const float Yaw = YawOf(D) + (LateralM > 0.f ? -90.f : 90.f);
			// Concrete grandstand block: solid oriented box collider.
			if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_Grandstand"), FVector(P.X, P.Y, P.Z - 16.f), Yaw, Scale, StandRock, -1))
				Host->RegisterPropCollider(C);
		};
		// SS1 start arena
		AddStand(0, 16.f, 21.f, 1.0f);
		AddStand(0, 46.f, 21.f, 1.0f);
		AddStand(0, 30.f, -21.f, 1.0f);
		// One stand beside every stage gate SS2..SS9 (alternating sides)
		for (int32 Stage = 1; Stage <= 8; ++Stage)
		{
			const float Side = (Stage & 1) ? 1.f : -1.f;
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage - 1) * 0.01f;
			AddStand(Stage, 20.f, Side * (HW + 9.2f), 1.0f);
		}
		// SS10 finish boulevard arena
		{
			const float Len = RS.StageLen(9);
			AddStand(9, Len - 112.f, 15.4f, 1.0f);
			AddStand(9, Len - 76.f, 15.4f, 1.0f);
			AddStand(9, Len - 40.f, 15.4f, 1.0f);
			AddStand(9, Len - 94.f, -15.4f, 1.0f);
			AddStand(9, Len - 58.f, -15.4f, 1.0f);
			AddStand(9, Len - 24.f, -15.4f, 1.0f);
		}
	}

	// ---------------------------------------------------------------- Instanced batches
	TArray<FTransform> XBarrier, XFlag, XMarker, XTent, XTire, XPalm; // P11: XLamp (street lamps) removed — out of place in the desert
	TArray<FTransform> XRock1, XRock2, XRock3, XRock4, XRock5, XScrub;
	TArray<FTransform> XCliffA, XCliffB, XMesa, XSpire;
	TArray<FTransform> XBldA, XBldB, XBldC, XBldD, XMosque;
	FRandomStream Rng(20261220);

	// Flag poles flanking every gate.
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0);
		for (int32 Sd = -1; Sd <= 1; Sd += 2)
		{
			XFlag.Add(Xf(P0 + FVector(-D0.Y, D0.X, 0.f) * (Sd * 1040.f), YawOf(D0) - 90.f, 1.0f));
		}
		for (int32 B = 0; B <= 9; ++B)
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, B));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, B));
			const FVector R(-D.Y, D.X, 0.f);
			const float Span = (B == 8) ? 1500.f : (B == 9 ? 1450.f : 1040.f);
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				const FVector Q = P + R * (Sd * Span);
				XFlag.Add(Xf(FVector(Q.X, Q.Y, FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y)), YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Flag rows along SS1 start straight and the SS10 finish boulevard.
	{
		for (float At = 2.f; At <= 200.f; At += 24.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				const FVector P = RS.PosAt(0, At, &D, Sd * 9.4f);
				XFlag.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
			}
		}
		const float Len = RS.StageLen(9);
		for (float At = 8.f; At <= Len - 4.f; At += 32.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				const FVector P = RS.PosAt(9, At, &D, Sd * 12.4f);
				XFlag.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Dune markers on SS2 (alternating) and SS8 maze (both sides).
	{
		const float L2 = RS.StageLen(1);
		int32 N = 0;
		for (float At = 26.f; At <= L2 - 14.f; At += 31.f, ++N)
		{
			FVector D;
			const float Side = (N & 1) ? 1.f : -1.f;
			XMarker.Add(Xf(RS.PosAt(1, At, &D, Side * 6.7f), YawOf(D) - 90.f, 1.0f));
		}
		const float L8 = RS.StageLen(7);
		for (float At = 14.f; At <= L8 - 10.f; At += 27.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				XMarker.Add(Xf(RS.PosAt(7, At, &D, Sd * 6.6f), YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Water barriers: SS1 start straight, SS4 coast road, SS10 finish boulevard.
	{
		auto BarrierLine = [&](int32 Stage, float A0, float A1, float Step, int32 SideFilter, int32 GapEvery = 0)
		{
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			int32 N = 0;
			for (float At = A0; At <= A1; At += Step, ++N)
			{
				// Optional breathable gaps (every Nth unit missing) so long straights don't read as an endless red-white tunnel.
				if (GapEvery > 0 && (N % GapEvery) == (GapEvery - 1)) continue;
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					if (SideFilter != 0 && Sd != SideFilter) continue;
					FVector D;
					const FVector P = RS.PosAt(Stage, At, &D, Sd * (HW + 1.05f));
					XBarrier.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
				}
			}
		};
		BarrierLine(0, 2.f, 164.f, 3.15f, 0);
		// SS4 coastal gravel: two shorter barrier runs with regular gaps instead of a wall-to-wall tunnel.
		{
			const float L4 = RS.StageLen(3);
			BarrierLine(3, 30.f, 104.f, 3.3f, 0, 6);
			BarrierLine(3, L4 - 100.f, L4 - 26.f, 3.3f, 0, 6);
		}
		{
			const float L10 = RS.StageLen(9);
			BarrierLine(9, 0.f, L10 - 2.f, 3.3f, 0);
		}
	}
	// P11: street lamps on SS1 / SS10 removed (user: `移除赛道旁的路灯和摆件（违和）`) — no XF_LampPost row.
	// Tents, tire stacks, palms.
	{
		FVector D;
		FVector // P0: paddock tents moved in from ~30-36 m to sit just behind the grandstand / barrier line (~22-28 m).
		P = RS.PosAt(0, 34.f, &D, 26.5f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		P = RS.PosAt(0, 58.f, &D, 27.8f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		const float L10 = RS.StageLen(9);
		P = RS.PosAt(9, L10 - 62.f, &D, -23.5f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(9, L10 - 98.f, &D, -24.8f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(0, 24.f, &D, 29.f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(0, 68.f, &D, 29.5f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(9, L10 - 3.f, &D, 13.6f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(9, L10 - 3.f, &D, -13.6f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(2, 40.f, &D, 8.2f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(2, 46.f, &D, -8.2f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		// Palms: finish boulevard rows + start beach side + city plaza accents.
		for (float At = 30.f; At <= L10 - 24.f; At += 21.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector Dd;
				const FVector Q = RS.PosAt(9, At, &Dd, Sd * 11.2f);
				XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
			}
		}
		for (float At = 8.f; At <= 168.f; At += 23.f)
		{
			FVector Dd;
			const FVector Q = RS.PosAt(0, At, &Dd, -10.2f);
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.8f, 1.1f)));
		}
		// SS4 Red Sea coast: palm clusters on both verges (scattered gaps) turn the coast road into an oasis strip.
		{
			const float L4 = RS.StageLen(3);
			const float HW4 = FFuelTerrain::SinaiRoadHalfWidthCm(3) * 0.01f;
			for (float At = 40.f; At <= L4 - 36.f; At += 17.f)
			{
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					if (Rng.FRand() < 0.30f) continue; // natural gaps, not a hedge
					FVector Dd4;
					const float Lat = Sd * (HW4 + Rng.FRandRange(8.0f, 12.5f));
					const FVector Q4 = RS.PosAt(3, At + Rng.FRandRange(-4.f, 4.f), &Dd4, Lat);
					int32 Sg4; float Dcm4; FFuelTerrain::SinaiNearest(Q4.X, Q4.Y, Sg4, Dcm4);
					if (Dcm4 < (HW4 + 6.0f) * 100.f) continue; // skip palms that land near another road segment on a switchback
					XPalm.Add(Xf(FVector(Q4.X, Q4.Y, Q4.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.8f, 1.25f)));
				}
			}
		}
		// Mid-stage service camps SS2..SS9: two rally service halts per stage (tent pair + tyre stack + flag pairs + container)
		// so the long desert stages no longer read as empty sand between gates.
		{
			// Guard: keep camp furniture clear of EVERY route segment (switchbacks/hairpins put another leg of the stage nearby).
			auto CampOk = [](const FVector& Q, float MinM)
			{
				int32 Sg; float Dcm; FFuelTerrain::SinaiNearest(Q.X, Q.Y, Sg, Dcm);
				return Dcm > MinM * 100.f;
			};
			for (int32 Stage = 1; Stage <= 8; ++Stage)
			{
				if (Stage == 2) continue; // SS3 canyon slot: rock walls already at 22 m, no room for service camps
				const float CLen = RS.StageLen(Stage);
				const float CHW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
				for (int32 Camp = 0; Camp < 2; ++Camp)
				{
					// Only plant the camp on a straight-ish stretch (cars running wide out of a bend at 150+ km/h must not be
					// speared by solid tents / container). Search +-100 m around the nominal spot, skip the camp if none.
					float At = CLen * (Camp == 0 ? 0.30f : 0.68f) + Rng.FRandRange(-12.f, 12.f);
					bool bCampStraight = false;
					const float CampShifts[13] = { 0.f, 24.f, -24.f, 48.f, -48.f, 72.f, -72.f, 96.f, -96.f, 120.f, -120.f, 144.f, -144.f };
					for (int32 CTry = 0; CTry < 13 && !bCampStraight; ++CTry)
					{
						const float Cand = FMath::Clamp(At + CampShifts[CTry], 75.f, CLen - 75.f);
						FVector Dca, Dcb;
						const FVector Pa = RS.PosAt(Stage, Cand - 55.f, &Dca, 0.f);
						const FVector Pb = RS.PosAt(Stage, Cand + 55.f, &Dcb, 0.f);
						if (FVector::DotProduct(Dca.GetSafeNormal2D(), Dcb.GetSafeNormal2D()) < 0.985f) continue;
						// the whole 110 m window must hug its chord within 1.3 m, i.e. the camp sits mid-leg, >55 m from any
						// control point, so cars that run wide out of a bend rejoin long before reaching the solid props.
						const FVector Chord = (Pb - Pa).GetSafeNormal2D();
						bool bCampFlat = true;
						for (int32 CK = 1; CK <= 4 && bCampFlat; ++CK)
						{
							FVector Dcm;
							const FVector Pm = RS.PosAt(Stage, Cand - 55.f + CK * 22.f, &Dcm, 0.f);
							const FVector Rel = Pm - Pa;
							const float Along = FVector::DotProduct(Rel.GetSafeNormal2D(), Chord) * Rel.Size2D();
							const float Dev = FMath::Sqrt(FMath::Max(0.f, Rel.SizeSquared2D() - Along * Along));
							if (Dev > 130.f) bCampFlat = false;
						}
						if (bCampFlat) { At = Cand; bCampStraight = true; }
					}
					if (!bCampStraight) continue;
					const float Side = ((Stage + Camp) & 1) ? 1.f : -1.f;
					FVector DCamp;
					{
						// Dev QA: record where each camp landed (cell id + real distance to the nearest racing line).
						FVector DC0;
						const FVector C0 = RS.PosAt(Stage, At, &DC0, Side * (CHW + 26.0f));
						int32 SgC = 0; float DcmC = 0.f;
						FFuelTerrain::SinaiNearest(C0.X, C0.Y, SgC, DcmC);
						UE_LOG(LogTemp, Display, TEXT("[FuelRace] Camp SS%d#%d At=%.0f side=%.0f cell=%s tentOffRoute=%.1fm (road %.1fm) nearestStage=%d"),
							Stage + 1, Camp, At, Side, *FFuelTerrain::SinaiGridNameCm(C0.X, C0.Y), DcmC * 0.01f, CHW, SgC + 1);
					}
					// two tents, slightly staggered along the road, set well back from the run-off zone
					for (int32 T = 0; T < 2; ++T)
					{
						const FVector PT = RS.PosAt(Stage, At + T * 9.f, &DCamp, Side * (CHW + 15.5f + T * 3.2f));
						if (!CampOk(PT, CHW + 11.5f)) continue;
						XTent.Add(Xf(FVector(PT.X, PT.Y, PT.Z - 8.f), YawOf(DCamp) + (Side > 0 ? -90.f : 90.f), Rng.FRandRange(0.95f, 1.1f)));
					}
					// tyre stack + a pair of flag poles framing the camp entrance
					{
						FVector Dt;
						const FVector PTire = RS.PosAt(Stage, At - 6.f, &Dt, Side * (CHW + 10.4f));
						if (CampOk(PTire, CHW + 6.8f)) XTire.Add(Xf(FVector(PTire.X, PTire.Y, PTire.Z), YawOf(Dt), 1.0f));
					}
					for (int32 F = 0; F < 2; ++F)
					{
						FVector Df;
						const float A2 = At + (F == 0 ? -14.f : 26.f);
						const FVector PFlag = RS.PosAt(Stage, A2, &Df, Side * (CHW + 11.0f));
						if (CampOk(PFlag, CHW + 8.0f)) XFlag.Add(Xf(PFlag, YawOf(Df) - 90.f, 1.0f));
					}
					// sea container shelter (solid oriented-box collider), furthest out of all camp furniture
					{
						FVector Dc;
						const FVector PCont = RS.PosAt(Stage, At + 20.f, &Dc, Side * (CHW + 21.5f));
						if (CampOk(PCont, CHW + 15.5f))
						{
							if (UStaticMeshComponent* C = AddProp(TEXT("SM_Container"), FVector(PCont.X, PCont.Y, PCont.Z - 10.f),
								YawOf(Dc) + (Side > 0 ? -90.f : 90.f) + Rng.FRandRange(-14.f, 14.f), 1.0f, GateSteel, 0))
							{
								Host->RegisterPropCollider(C);
							}
						}
					}
					// a single palm to finish the vignette
					{
						FVector Dp;
						const FVector PPalm = RS.PosAt(Stage, At + 4.f, &Dp, Side * (CHW + 12.5f));
						if (CampOk(PPalm, CHW + 9.0f)) XPalm.Add(Xf(FVector(PPalm.X, PPalm.Y, PPalm.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
					}
				}
			}
		}
		// SS10 palm promenade: palm crowns line the outer edge of the sidewalk (16.4-17.4 m) between the kerb
		// (sidewalk ends at 15.3 m) and the 21.5 m building line; skip the six grandstand bays (13.6-18.6 m).
		for (int32 I = 0; I < 68; ++I)
		{
			const float DistB = 12.f + I * 6.6f;
			if (DistB > L10 - 10.f) break;
			const float Side = (I & 1) ? 1.f : -1.f;
			const float StandB[3] = { Side > 0.f ? 40.f : 24.f, Side > 0.f ? 76.f : 58.f, Side > 0.f ? 112.f : 94.f };
			bool bClash = false;
			for (int32 S = 0; S < 3; ++S) if (FMath::Abs(DistB - StandB[S]) < 9.5f) bClash = true;
			if (bClash) continue;
			FVector Dd;
			const FVector Q = RS.PosAt(9, L10 - DistB, &Dd, Side * Rng.FRandRange(16.4f, 17.4f));
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.9f, 1.2f)));
		}
	}
	// Sharm El-Sheikh city blocks along the final boulevard (both sides), mosque landmark.
	// Street section (SS10 road half width 8.5 m): road 8.5 | verge 2.6 | sidewalk 4.2 (11.1..15.3) | palm promenade
	// 16.4..17.4 | building line 21.5 m. Front-row facades sit on that line, second row is staggered behind at 48.5 m.
	// Frontages are the rebuilt mesh sizes (A 24.7, B 16.9, C 24.6, D 15.7, Mosque 20.5 m) spaced with 3.5-5 m gaps.
	{
		const float L10 = RS.StageLen(9);
		const float FrontLine = 21.5f, BackLine = 48.5f;
		auto AddBld = [&](TArray<FTransform>& Arr, float BackM, float Side, float FaceExtM, float YawOff, float Scale, float LineM)
		{
			FVector D;
			const float Lat = Side * (LineM + FaceExtM * Scale);
			const float AtM = FMath::Clamp(L10 - BackM, 8.f, L10 - 8.f);
			const FVector P = RS.PosAt(9, AtM, &D, Lat);
			const float Yaw = YawOf(D) + (Side > 0.f ? -90.f : 90.f) + YawOff;
			Arr.Add(Xf(FVector(P.X, P.Y, P.Z - 20.f), Yaw, Scale));
		};
		// Mesh front extent measured from the pivot towards the road: A balconies, B awning, C colonnade, D canopy, Mosque steps.
		const float ExtA = 9.4f, ExtB = 10.2f, ExtC = 8.3f, ExtD = 10.4f, ExtM = 12.6f;
		struct FBldSlot { TCHAR Type; float BackM; };
		// Right side (inland): C A B D repeating, 17 blocks from 18 m before the finish line to ~430 m.
		static const FBldSlot RSeq[] = {
			{ 'C', 30.3f }, { 'A', 59.0f }, { 'B', 83.3f }, { 'D', 103.0f }, { 'A', 127.2f }, { 'C', 155.8f }, { 'B', 180.0f },
			{ 'D', 199.8f }, { 'A', 224.0f }, { 'C', 252.6f }, { 'B', 276.8f }, { 'D', 296.6f }, { 'A', 320.8f }, { 'C', 349.4f },
			{ 'B', 373.6f }, { 'D', 393.4f }, { 'A', 417.6f },
		};
		// Left side (seaward): B A C [Mosque @112 m] D A C B D A C B D A C B, 16 blocks.
		static const FBldSlot LSeq[] = {
			{ 'B', 30.4f }, { 'A', 55.2f }, { 'C', 83.8f }, { 'M', 112.4f }, { 'D', 135.5f }, { 'A', 159.7f }, { 'C', 188.3f },
			{ 'B', 212.5f }, { 'D', 232.3f }, { 'A', 256.5f }, { 'C', 285.1f }, { 'B', 309.3f }, { 'D', 329.1f }, { 'A', 353.3f },
			{ 'C', 381.9f }, { 'B', 406.1f },
		};
		auto Place = [&](TCHAR Type, float BackM, float Side, float YawOff, float Scale, float LineM)
		{
			switch (Type)
			{
			case 'A': AddBld(XBldA, BackM, Side, ExtA, YawOff, Scale, LineM); break;
			case 'B': AddBld(XBldB, BackM, Side, ExtB, YawOff, Scale, LineM); break;
			case 'C': AddBld(XBldC, BackM, Side, ExtC, YawOff, Scale, LineM); break;
			case 'D': AddBld(XBldD, BackM, Side, ExtD, YawOff, Scale, LineM); break;
			default: AddBld(XMosque, BackM, Side, ExtM, YawOff, Scale, LineM); break;
			}
		};
		for (const FBldSlot& S : RSeq) Place(S.Type, S.BackM, 1.f, 0.f, 1.0f, FrontLine);
		for (const FBldSlot& S : LSeq) Place(S.Type, S.BackM, -1.f, 0.f, 1.0f, FrontLine);
		// Second-row skyline (16 blocks): 48.5 m facade line, yaw nudged +-6..11 deg and 1.00-1.04 scale for depth.
		static const FBldSlot R2[] = {
			{ 'D', 52.0f }, { 'A', 98.0f }, { 'B', 144.0f }, { 'D', 188.0f }, { 'C', 234.0f }, { 'A', 290.0f }, { 'D', 344.0f }, { 'B', 398.0f },
		};
		static const FBldSlot L2[] = {
			{ 'A', 50.0f }, { 'D', 94.0f }, { 'B', 138.0f }, { 'C', 182.0f }, { 'A', 236.0f }, { 'D', 292.0f }, { 'B', 348.0f }, { 'C', 402.0f },
		};
		static const float R2Yaw[8] = { 8.f, -10.f, 6.f, -8.f, 10.f, -6.f, 9.f, -7.f };
		static const float R2Scale[8] = { 1.04f, 1.02f, 1.00f, 1.03f, 1.04f, 1.00f, 1.02f, 1.00f };
		static const float L2Yaw[8] = { -9.f, 7.f, -11.f, 8.f, -6.f, 10.f, -8.f, 7.f };
		static const float L2Scale[8] = { 1.02f, 1.04f, 1.00f, 1.02f, 1.00f, 1.03f, 1.00f, 1.04f };
		for (int32 I = 0; I < 8; ++I)
		{
			Place(R2[I].Type, R2[I].BackM, 1.f, R2Yaw[I], R2Scale[I], BackLine);
			Place(L2[I].Type, L2[I].BackM, -1.f, L2Yaw[I], L2Scale[I], BackLine);
		}
	}
	// Boulders & crags: SS3 canyon walls, SS7 mountain, SS5 wadi, SS9 gravel shelf, SS4 coast.
	{
		auto Rocks = [&](int32 Stage, int32 Count, float LatMin, float LatMax, int32 SideMode, float SMin, float SMax, float StartM, float EndM)
		{
			const float Len = RS.StageLen(Stage);
			const float A0 = FMath::Clamp(StartM, 6.f, Len - 6.f), A1 = FMath::Clamp(EndM, A0 + 1.f, Len - 6.f);
			for (int32 I = 0; I < Count; ++I)
			{
				// Pick a candidate, reject it if it lands on ANY road leg, retry a few times with fresh samples.
				for (int32 Try = 0; Try < 6; ++Try)
				{
					const float At = FMath::Lerp(A0, A1, (I + Rng.FRand()) / Count);
					const float Side = SideMode == 0 ? ((I & 1) ? 1.f : -1.f) : SideMode;
					const float Lat = Side * Rng.FRandRange(LatMin, LatMax);
					FVector Dr;
					const FVector Pr = RS.PosAt(Stage, At, &Dr, Lat);
					const float Sc = Rng.FRandRange(SMin, SMax);
					const float Yaw = Rng.FRandRange(0.f, 360.f);
					if (!RouteClear(Pr, 5.0f + 1.6f * Sc)) continue;
					const FTransform Tr = Xf(FVector(Pr.X, Pr.Y, Pr.Z - 25.f * Sc), Yaw, Sc);
					// 西奈巨石改用高精度砂岩 Boulder_A/B (8k tris, box-UV, T_Sinai_Cliff PBR)；旧 PR SM_Rock_01..05 不再散布。
					const int32 Pick = Rng.RandRange(0, 1);
					(Pick == 0 ? XRock1 : XRock2).Add(Tr);
					break;
				}
			}
		};
		Rocks(2, 16, 11.f, 26.f, 0, 1.1f, 2.6f, 20.f, 980.f);
		Rocks(6, 14, 11.f, 24.f, 0, 1.2f, 3.2f, 20.f, 920.f);
		Rocks(4, 18, 9.f, 28.f, 0, 0.6f, 1.5f, 15.f, 800.f);
		Rocks(8, 16, 8.f, 22.f, 0, 0.7f, 1.7f, 12.f, 630.f);
		Rocks(3, 12, 8.f, 20.f, -1, 0.9f, 2.2f, 120.f, 1600.f);
		// The last few entries in XRock1..3 that are larger than 3 m are moved to the giant rock meshes.
		auto UpgradeGiants = [&](TArray<FTransform>& Src, TArray<FTransform>& Dst, int32 Want)
		{
			for (int32 I = Src.Num() - 1; I >= 0 && Want > 0; --I)
			{
				if (Src[I].GetScale3D().X >= 3.0f) { Dst.Add(Src[I]); Src.RemoveAtSwap(I); --Want; }
			}
		};
		// (SM_Rock_04/05 旧的平滑巨型团块在西奈不再使用：远景岩体改由高精度砂岩 mesa / cliff / spire 承担。)
		(void)UpgradeGiants;
	}
	// High-precision layered sandstone cliffs, mesas and spires (icosphere subdiv 5-6, box-projected UVs), textured
	// with the tiled PBR rock T_Sinai_Cliff / T_Sinai_Cliff_N through SpawnTexturedISM.
	{
		// SS3 red-rock canyon: interlocking cliff modules line both rims of the slot. Each module is seated ~40% of
		// its height into the carved sandstone shelf, so fluted strata faces rise out of the canyon flank to 42-56 m
		// above the road and read as continuous towering slot walls.
		const float Len3 = RS.StageLen(2);
		for (int32 SideI = 0; SideI < 2; ++SideI)
		{
			const float Side = SideI == 0 ? 1.f : -1.f;
			int32 K = 0;
			for (float At = 16.f; At < Len3 - 14.f; At += 21.f, ++K)
			{
				FVector D;
				const bool bMesa = (K % 4) == 3;
				// mesas are ~50 m wide, so they sit further out; cliff slabs hug the slot rim closer in.
				const float Lat = Side * (bMesa ? 46.f + Rng.FRandRange(-3.0f, 4.0f) : 33.f + Rng.FRandRange(-3.0f, 4.0f));
				const FVector P = RS.PosAt(2, At, &D, Lat);
				const float Sc = bMesa ? Rng.FRandRange(0.85f, 1.05f) : Rng.FRandRange(0.95f, 1.28f);
				const float Yaw = YawOf(D) + 90.f + Rng.FRandRange(-16.f, 16.f);
				const FVector Q(P.X, P.Y, P.Z - (bMesa ? 1450.f : 1320.f) * Sc);
				if (!RouteClear(P, bMesa ? 16.f : 11.f)) continue; // never let a rim block land on a neighbouring leg
				if (bMesa) XMesa.Add(Xf(Q, Yaw + 180.f, Sc)); // wider flat-topped block breaks the rhythm
				else ((K & 1) == 0 ? XCliffA : XCliffB).Add(Xf(Q, Yaw, Sc));
			}
		}
		// SS7 mountain climb: sandstone crags, spires and buttes stud the shoulders below the ridge (>= 30 m off the road).
		{
			const float Len7 = RS.StageLen(6);
			for (int32 I = 0; I < 12; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(30.f, Len7 - 30.f, (I + Rng.FRand()) / 12.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(30.f, 62.f));
				const float Sc = Rng.FRandRange(0.62f, 1.05f);
				if (!RouteClear(P, 8.f + 5.f * Sc)) continue;
				XSpire.Add(Xf(FVector(P.X, P.Y, P.Z - 380.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
			for (int32 I = 0; I < 5; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(40.f, Len7 - 40.f, (I + Rng.FRand()) / 5.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(34.f, 58.f));
				const float Sc = Rng.FRandRange(0.55f, 0.9f);
				if (!RouteClear(P, 8.f + 6.f * Sc)) continue;
				XCliffB.Add(Xf(FVector(P.X, P.Y, P.Z - 850.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
			for (int32 I = 0; I < 4; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(60.f, Len7 - 60.f, (I + Rng.FRand()) / 4.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(90.f, 150.f));
				const float Sc = Rng.FRandRange(0.8f, 1.3f);
				if (!RouteClear(P, 14.f + 12.f * Sc)) continue;
				XMesa.Add(Xf(FVector(P.X, P.Y, P.Z - 700.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
		}
		// Distant buttes and spires framing the SS5 wadi, SS9 gravel shelf and SS2 dune highway horizons.
		{
			auto Backdrop = [&](int32 Stage, int32 Mesas, int32 Spires, float LatMin, float LatMax)
			{
				const float Len = RS.StageLen(Stage);
				const int32 Count = Mesas + Spires;
				for (int32 I = 0; I < Count; ++I)
				{
					FVector D;
					const float At = FMath::Lerp(40.f, Len - 40.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					const FVector P = RS.PosAt(Stage, At, &D, Side * Rng.FRandRange(LatMin, LatMax));
					const float Yaw = Rng.FRandRange(0.f, 360.f);
					if (I < Mesas)
					{
						const float Sc = Rng.FRandRange(1.0f, 1.7f);
						XMesa.Add(Xf(FVector(P.X, P.Y, P.Z - 800.f * Sc), Yaw, Sc));
					}
					else
					{
						const float Sc = Rng.FRandRange(0.9f, 1.5f);
						XSpire.Add(Xf(FVector(P.X, P.Y, P.Z - 350.f * Sc), Yaw, Sc));
					}
				}
			};
			Backdrop(4, 3, 5, 120.f, 220.f);   // SS5 dry riverbed
			Backdrop(8, 4, 6, 110.f, 210.f);   // SS9 gravel attack
			Backdrop(1, 2, 2, 230.f, 330.f);   // SS2 dune highway far horizon, clear of the crests
		}
	}
	// ---------------------------------------------------------------- P0: stage landmarks (one signature structure per stage)
	{
		auto AddLandmark = [&](const TCHAR* Mesh, int32 Stage, float Frac, float Side, float RadiusM, float Scale, float YawOff, int32 Var)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			FVector D;
			const FVector P = RS.PosAt(Stage, Len * Frac, &D, Side * (HW + RadiusM * 0.55f + 6.f));
			if (!RouteClear(P, RadiusM * 0.55f + 5.f)) return;
			const float Yaw = YawOf(D) + (Side > 0 ? -90.f : 90.f) + YawOff;
			if (UStaticMeshComponent* C = AddProp(Mesh, FVector(P.X, P.Y, P.Z - 14.f), Yaw, Scale, CityRock, Var))
				Host->RegisterPropCollider(C);
		};
		AddLandmark(TEXT("SM_Arch_01"), 2, 0.52f, 1.f, 9.f, 1.15f, 0.f, 0);         // SS3 canyon gate arch
		AddLandmark(TEXT("SM_Observatory"), 3, 0.74f, -1.f, 12.f, 1.0f, 0.f, 0);    // SS4 Red Sea observatory on the seaward shelf
		AddLandmark(TEXT("SM_WindTurbine"), 5, 0.58f, 1.f, 8.f, 1.05f, 0.f, 0);     // SS6 salt-flat turbine
		AddLandmark(TEXT("SM_WindTurbine"), 5, 0.74f, -1.f, 8.f, 1.05f, 0.f, 0);
		AddLandmark(TEXT("SM_RadioTower"), 6, 0.50f, 1.f, 10.f, 1.0f, 0.f, 0);      // SS7 summit relay mast
		AddLandmark(TEXT("SM_Container"), 7, 0.42f, 1.f, 6.f, 1.0f, 12.f, 0);      // SS8 dune-maze service container
		AddLandmark(TEXT("SM_Container"), 7, 0.44f, -1.f, 6.f, 1.0f, -15.f, 0);
		AddLandmark(TEXT("SM_Refuel"), 8, 0.30f, 1.f, 10.f, 1.0f, 0.f, 0);         // SS9 gravel service point
		AddLandmark(TEXT("SM_Observatory"), 3, 0.80f, 1.f, 12.f, 0.9f, 25.f, 0);   // SS4 inland hill outpost
	}
	// ---------------------------------------------------------------- Poly Haven CC0 scanned cliffs & boulders
	// Photogrammetry meshes from polyhaven.com (namaqualand collection): real 2K PBR albedo/normal, 60k-194k tris,
	// built with Nanite. They replace hand-made shapes wherever the route passes close to rock.
	TArray<FTransform> XPHCliff01, XPHCliff02, XPHB1, XPHB2, XPHB3, XPHB4, XPHB5;
	{
		// PH cliffs: long axis on local X (Cliff01 8.3x4.4x5.0 m, Cliff02 20.2x6.6x7.2 m), origin at the base.
		auto PHCliff = [&](int32 Stage, int32 Count, float LatMin, float LatMax, float ScMin, float ScMax, float SinkM, bool bAlongRoad, int32 MeshPick)
		{
			const float Len = RS.StageLen(Stage);
			for (int32 I = 0; I < Count; ++I)
			{
				for (int32 Try = 0; Try < 6; ++Try)
				{
					const float At = FMath::Lerp(30.f, Len - 30.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					FVector Dc;
					const FVector Pc = RS.PosAt(Stage, At, &Dc, Side * Rng.FRandRange(LatMin, LatMax));
					const float Sc = Rng.FRandRange(ScMin, ScMax);
					const float Yaw = bAlongRoad ? (YawOf(Dc) + Rng.FRandRange(-12.f, 12.f) + ((I & 1) ? 180.f : 0.f)) : Rng.FRandRange(0.f, 360.f);
					const int32 Pick = MeshPick >= 0 ? MeshPick : Rng.RandRange(0, 1);
					// Long scanned cliffs (~8-20 m half length at scale 1): keep them well clear of every road leg.
					if (!RouteClear(Pc, 8.0f + (Pick == 1 ? 6.0f : 3.0f) * Sc)) continue;
					(Pick == 0 ? XPHCliff01 : XPHCliff02).Add(Xf(FVector(Pc.X, Pc.Y, Pc.Z - SinkM * Sc), Yaw, Sc));
					break;
				}
			}
		};
		// SS3 canyon: tall Cliff02 walls flanking both rims along the slot + Cliff01 outcrops at the slot foot.
		PHCliff(2, 14, 34.f, 46.f, 2.2f, 3.1f, 280.f, true, 1);
		PHCliff(2, 10, 22.f, 32.f, 1.5f, 2.3f, 180.f, true, 0);
		// SS3 slot foot: a dense, staggered row of Cliff02 standing on the flat canyon bed (lat ~22 m, 18-23 m tall, 52-65 m
		// long) so the scanned red rock walls rise straight out of the gravel floor on both sides of the road.
		{
			const float Len3 = RS.StageLen(2);
			int32 K = 0;
			for (float At = 22.f; At < Len3 - 18.f; At += 46.f, ++K)
			{
				for (int32 SideI = 0; SideI < 2; ++SideI)
				{
					const float Side = SideI == 0 ? 1.f : -1.f;
					FVector D;
					const float Lat = Side * (22.f + Rng.FRandRange(-1.5f, 1.5f));
					const FVector P = RS.PosAt(2, At + (SideI == 0 ? 0.f : 23.f) + Rng.FRandRange(-4.f, 4.f), &D, Lat);
					const float Sc = Rng.FRandRange(2.6f, 3.2f);
					const float Yaw = YawOf(D) + (((K + SideI) & 1) ? 180.f : 0.f) + Rng.FRandRange(-7.f, 7.f);
					if (!RouteClear(P, 10.f)) continue;
					XPHCliff02.Add(Xf(FVector(P.X, P.Y, P.Z - 150.f * Sc), Yaw, Sc));
				}
			}
		}
		// SS5 wadi banks, SS4 coast inland, SS2 dune horizon, SS9 gravel shelf.
		PHCliff(4, 8, 22.f, 38.f, 1.2f, 1.9f, 280.f, false, 0);
		PHCliff(3, 5, 55.f, 95.f, 1.4f, 2.2f, 300.f, false, -1);
		PHCliff(1, 5, 140.f, 240.f, 2.2f, 3.4f, 520.f, false, -1);
		PHCliff(8, 4, 75.f, 125.f, 1.4f, 2.2f, 300.f, false, 0);

		// PH boulders (2.5 m scan rocks): B1 2.5x1.2x0.9, B2 2.4x3.1x1.5, B3 2.5x2.5x1.9, B4 1.4x0.8x0.5, B5 0.7x1.2x0.7 m.
		auto PHBoulders = [&](int32 Stage, int32 Count, float LatMin, float LatMax, float ScMin, float ScMax, float SinkM)
		{
			const float Len = RS.StageLen(Stage);
			for (int32 I = 0; I < Count; ++I)
			{
				for (int32 Try = 0; Try < 6; ++Try)
				{
					FVector Db;
					const float At = FMath::Lerp(8.f, Len - 8.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					const FVector Pb = RS.PosAt(Stage, At, &Db, Side * Rng.FRandRange(LatMin, LatMax));
					const float Sc = Rng.FRandRange(ScMin, ScMax);
					// Scanned boulders reach ~2.5 m half width at scale 1: keep them + 4.5 m clear of every road leg.
					if (!RouteClear(Pb, 4.5f + 1.1f * Sc)) continue;
					const FTransform Tb = Xf(FVector(Pb.X, Pb.Y, Pb.Z - SinkM * Sc), Rng.FRandRange(0.f, 360.f), Sc);
					switch (Rng.RandRange(0, 4))
					{
					case 0: XPHB1.Add(Tb); break;
					case 1: XPHB2.Add(Tb); break;
					case 2: XPHB3.Add(Tb); break;
					case 3: XPHB4.Add(Tb); break;
					default: XPHB5.Add(Tb); break;
					}
					break;
				}
			}
		};
		PHBoulders(2, 10, 14.5f, 26.f, 1.0f, 2.2f, 18.f);   // SS3 canyon floor (kept off the racing-line shoulders)
		PHBoulders(6, 10, 10.f, 28.f, 0.9f, 2.2f, 18.f);   // SS7 mountain
		PHBoulders(4, 14, 8.f, 30.f, 1.0f, 2.4f, 18.f);    // SS5 wadi
		PHBoulders(3, 10, 7.5f, 30.f, 0.7f, 1.8f, 12.f);   // SS4 coast
		PHBoulders(1, 8, 8.f, 42.f, 0.7f, 1.7f, 14.f);     // SS2 dunes
		PHBoulders(7, 8, 7.5f, 36.f, 0.7f, 1.8f, 14.f);    // SS8 maze
		PHBoulders(8, 14, 7.f, 26.f, 0.8f, 2.2f, 14.f);    // SS9 gravel
		PHBoulders(5, 5, 55.f, 105.f, 0.8f, 1.6f, 14.f);   // SS6 salt pan rim
		// (西奈不再散布 PR 的低模 SM_Scrub 灌木：轮廓与高精度道具不协调。)
		// ---- Scene collision: every instanced prop type gets colliders (solid statics vs knockable small props) --------
		// Knockable small props (launched flying on impact): water barriers, flag poles, dune markers, tire stacks.
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Barrier"), XBarrier, GateSteel)) Host->RegisterISMKnockables(M, XBarrier, 55.f);
		BuildClothFlags(XFlag);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_FlagPole"), XFlag, GateSteel)) Host->RegisterISMKnockables(M, XFlag, 38.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_DuneMarker"), XMarker, GateSteel)) Host->RegisterISMKnockables(M, XMarker, 10.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_TireStack"), XTire, GateSteel)) Host->RegisterISMKnockables(M, XTire, 70.f);
		// Solid statics: thin round colliders for posts / trunks, oriented boxes for buildings, tents and rocks.
		// P11: SM_Sinai_LampPost spawn removed along with the street-lamp rows above.
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Tent"), XTent, CityRock)) Host->RegisterISMColliders(M, XTent, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Palm"), XPalm, PalmRock)) Host->RegisterISMColliders(M, XPalm, true, 52.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_A"), XBldA, CityRock)) Host->RegisterISMColliders(M, XBldA, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_B"), XBldB, CityRock)) Host->RegisterISMColliders(M, XBldB, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_C"), XBldC, CityRock)) Host->RegisterISMColliders(M, XBldC, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_D"), XBldD, CityRock)) Host->RegisterISMColliders(M, XBldD, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Mosque"), XMosque, CityRock)) Host->RegisterISMColliders(M, XMosque, false, 0.f, 1.f);
		// UVScale converts the box UV baked into each mesh (Cliff 13 m / Mesa 18 m / Spire 12 m / Boulder 3 m) to the
		// world tile of T_Sinai_Cliff. The CLIFF_SIDE source photo covers only 1.83 m per repeat, so the old 4.5x on the
		// cliffs (2.9 m/tile) and 4.0x on the spires (3.0 m/tile) printed ~20 strata repeats down every 36 m wall and
		// read as dense noise. v8 (2026-12-22): 1.25x cliffs (10.4 m/tile), 1.2x mesa (15 m/tile), 1.2x spire (10 m/tile),
		// 0.9x boulders (3.3 m/tile) - strata now read as massive sandstone bands.
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Boulder_A"), XRock1, TEXT("T_Sinai_Cliff"), 0.9f)) Host->RegisterISMColliders(M, XRock1, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Boulder_B"), XRock2, TEXT("T_Sinai_Cliff"), 0.9f)) Host->RegisterISMColliders(M, XRock2, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Rock_04"), XRock4, RedRockS)) Host->RegisterISMColliders(M, XRock4, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Rock_05"), XRock5, RedRockS)) Host->RegisterISMColliders(M, XRock5, true, 0.f, 0.76f);
		// Slot-wall slabs must never cut across a hairpin apex: nudge any slab whose (terrain-clipped, car-height) footprint
		// comes within 8.8 m of the racing line straight outwards, so the road corridor stays drivable with a bit of run-off.
		Host->NudgeRocksClearOfRoute(XCliffA, TEXT("SM_Sinai_Cliff_A"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XCliffB, TEXT("SM_Sinai_Cliff_B"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XMesa, TEXT("SM_Sinai_Mesa"), 6, 880.f);
		Host->NudgeRocksClearOfRoute(XSpire, TEXT("SM_Sinai_Spire"), 3, 880.f);
		Host->NudgeRocksClearOfRoute(XPHCliff01, TEXT("SM_PH_Cliff01"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XPHCliff02, TEXT("SM_PH_Cliff02"), 4, 880.f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Cliff_A"), XCliffA, TEXT("T_Sinai_Cliff"), 1.25f)) Host->RegisterRockISM(M, XCliffA, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Cliff_B"), XCliffB, TEXT("T_Sinai_Cliff"), 1.25f)) Host->RegisterRockISM(M, XCliffB, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Mesa"), XMesa, TEXT("T_Sinai_Cliff"), 1.2f)) Host->RegisterRockISM(M, XMesa, 6);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Spire"), XSpire, TEXT("T_Sinai_Cliff"), 1.2f)) Host->RegisterRockISM(M, XSpire, 3);
		// Poly Haven scanned models (own UVs + 2K photo textures, UVScale 1).
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Cliff01"), XPHCliff01, TEXT("T_PH_Cliff01_diff"))) Host->RegisterRockISM(M, XPHCliff01, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Cliff02"), XPHCliff02, TEXT("T_PH_Cliff02_diff"))) Host->RegisterRockISM(M, XPHCliff02, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder1"), XPHB1, TEXT("T_PH_Boulder1_diff"))) Host->RegisterISMColliders(M, XPHB1, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder2"), XPHB2, TEXT("T_PH_Boulder2_diff"))) Host->RegisterISMColliders(M, XPHB2, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder3"), XPHB3, TEXT("T_PH_Boulder3_diff"))) Host->RegisterISMColliders(M, XPHB3, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder4"), XPHB4, TEXT("T_PH_Boulder4_diff"))) Host->RegisterISMColliders(M, XPHB4, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder5"), XPHB5, TEXT("T_PH_Boulder5_diff"))) Host->RegisterISMColliders(M, XPHB5, true, 0.f, 0.72f);

		// ---- Multi-event start / finish dressing: Endurance (3), Sprint Cup (4), Khamsin Rush (5) --------------------
		// Event 0's full 10-stage dressing above is unchanged; the other three Sinai events get their own start
		// gantry, finish arch and flag chute at the first / last control of their independent routes.
		{
			static const int32 ExtraEvents[3] = { 3, 4, 5 };
			TArray<FTransform> XEvFlag;
			for (int32 Ei = 0; Ei < 3; ++Ei)
			{
				const int32 Ev = ExtraEvents[Ei];
				const int32 LastCtrl = FFuelEvents::Get(Ev).ControlMeters.Num() - 1;
				const FVector PS = FFuelTracks::ControlPosCm(Ev, 0);
				const FVector DS = FFuelTracks::ControlDir(Ev, 0);
				const FVector PSg(PS.X, PS.Y, FFuelTerrain::SinaiMeshHeightCm(PS.X, PS.Y) - 12.f);
				if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), PSg, YawOf(DS), 1.0f, GateSteel, 0))
					Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
				const FVector PF = FFuelTracks::ControlPosCm(Ev, LastCtrl);
				const FVector DF = FFuelTracks::ControlDir(Ev, LastCtrl);
				const FVector PFg(PF.X, PF.Y, FFuelTerrain::SinaiMeshHeightCm(PF.X, PF.Y) - 12.f);
				AddProp(TEXT("SM_Sinai_FinishGate"), PFg, YawOf(DF), 1.0f, GateSteel, 0);
				for (int32 Fi = 0; Fi < 10; ++Fi)
				{
					const float AtM = 12.f + Fi * 14.f;
					const FVector R(-DS.Y, DS.X, 0.f);
					for (int32 Side = -1; Side <= 1; Side += 2)
					{
						const FVector Q = PS + DS * (AtM * 100.f) + R * (Side * 950.f);
						const float Z = FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y);
						XEvFlag.Add(FTransform(FRotator(0.f, YawOf(DS), 0.f), FVector(Q.X, Q.Y, Z), FVector(1.f)));
					}
				}
			}
			if (XEvFlag.Num() > 0)
			{
				if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_FlagPole"), XEvFlag, GateSteel))
					Host->RegisterISMKnockables(M, XEvFlag, 38.f);
			}
		}
	}
}

// =================================================================================================
// P2: Verlet cloth flags (Jakobsen 2001) + roadside pebble / desert-plant dressing
// =================================================================================================
void AFuelSinaiMap::BuildClothFlags(const TArray<FTransform>& PoleXf)
{
	if (!Host || PoleXf.Num() == 0) return;
	if (!ClothMesh)
	{
		ClothMesh = NewObject<UProceduralMeshComponent>(this, TEXT("ClothFlagMesh"));
		AddInstanceComponent(ClothMesh);
		ClothMesh->SetupAttachment(SceneRoot);
		ClothMesh->RegisterComponent();
		ClothMesh->SetMobility(EComponentMobility::Movable);
		ClothMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ClothMesh->SetCastShadow(true);
		ClothMesh->bUseAsyncCooking = false;
		ClothMesh->SetBoundsScale(6.f);
	}
	float PoleH = 430.f;
	if (UStaticMesh* PM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(TEXT("SM_Sinai_FlagPole"))))
	{
		const FBoxSphereBounds B = PM->GetBounds();
		const float H = static_cast<float>(B.BoxExtent.Z) * 2.f;
		if (H > 120.f && H < 2000.f) PoleH = H;
	}
	const int32 MaxFlags = FMath::Min(PoleXf.Num(), 96);
	const float W = 150.f, Hf = 92.f;
	const float SegW = W / ClothNX, SegH = Hf / ClothNY;
	ClothFlagCount = MaxFlags;
	const int32 Total = MaxFlags * ClothVertsPerFlag;
	ClothPos.SetNumZeroed(Total);
	ClothPrev.SetNumZeroed(Total);
	ClothPhase.SetNumZeroed(MaxFlags);
	ClothPinTop.SetNumZeroed(MaxFlags);
	ClothPoleXY.SetNumZeroed(MaxFlags);
	ClothWindDir.Init(FVector(0.848f, 0.530f, 0.f), MaxFlags);
	ClothSimTime = 0.f;
	ClothNormals.Init(FVector::UpVector, Total);
	ClothUVs.SetNumZeroed(Total);
	ClothColors.Init(FLinearColor::White, Total);
	ClothTangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), Total);
	TArray<int32> Tris;
	for (int32 F = 0; F < MaxFlags; ++F)
	{
		const FTransform& X = PoleXf[F];
		const FVector Base = X.GetLocation();
		ClothPoleXY[F] = FVector2D(Base.X, Base.Y);
		const FVector Top(Base.X, Base.Y, Base.Z + PoleH - 16.f);
		ClothPinTop[F] = Top;
		ClothPhase[F] = FMath::Frac(F * 0.6180339f) * 6.28f;
		// P3: start unfurled down a per-flag mean wind so the very first frames already carry travelling folds
		const float A0 = 0.9f + 0.35f * FMath::Sin(F * 1.71f);
		const FVector D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
		const FVector Side0(-D0.Y, D0.X, 0.f);
		ClothWindDir[F] = D0;
		for (int32 J = 0; J <= ClothNY; ++J)
		{
			for (int32 I = 0; I <= ClothNX; ++I)
			{
				const int32 K = F * ClothVertsPerFlag + J * (ClothNX + 1) + I;
				const float S = static_cast<float>(I) / ClothNX;
				ClothPos[K] = Top + D0 * (S * W * 0.94f) + Side0 * (FMath::Sin(S * 6.0f + F * 1.3f) * 5.0f * S) + FVector(0.f, 0.f, -J * SegH);
				ClothPrev[K] = ClothPos[K];
				ClothUVs[K] = FVector2D(S, static_cast<float>(J) / ClothNY);
			}
		}
		const int32 B0 = F * ClothVertsPerFlag;
		for (int32 J = 0; J < ClothNY; ++J)
		{
			for (int32 I = 0; I < ClothNX; ++I)
			{
				const int32 A = B0 + J * (ClothNX + 1) + I, B = A + 1, C = A + (ClothNX + 1), Dd = C + 1;
				Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd);
			}
		}
	}
	ClothMesh->CreateMeshSection_LinearColor(0, ClothPos, Tris, ClothNormals, ClothUVs, ClothColors, ClothTangents, false, false);
	if (UMaterialInterface* FlagMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FlagCloth.M_FlagCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FlagMat, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 0.97f, 0.93f, 1.f));
		ClothMesh->SetMaterial(0, MID);
		MapMIDs.Add(MID);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] M_FlagCloth missing — cloth flags use the default material"));
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-CLOTH] flags=%d grid=%dx%d poleH=%.0f (P3: aero-elastic, 6-iter bend/shear constraints)"), MaxFlags, ClothNX, ClothNY, PoleH);
}

void AFuelSinaiMap::UpdateClothFlags(float Dt)
{
	if (!ClothMesh || ClothFlagCount <= 0 || Dt <= 0.f) return;
	const float T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	ClothSimTime += Dt;
	FVector Wind = Host ? Host->GetWindVectorCm() : FVector::ZeroVector;
	Wind.Z = 0.f;
	float WSpd = Wind.Size();
	// ambient desert breeze with travelling gusts when no storm front is active
	const float Gust = 1.f + 0.35f * FMath::Sin(T * 0.63f) + 0.22f * FMath::Sin(T * 1.71f + 1.7f);
	const float BreezeAng = 0.9f + 0.22f * FMath::Sin(T * 0.13f);
	const FVector BreezeDir(FMath::Cos(BreezeAng), FMath::Sin(BreezeAng), 0.f);
	const FVector WindBase = WSpd > 80.f ? FVector(Wind.X, Wind.Y, 0.f) : BreezeDir * (430.f * Gust);
	WSpd = WindBase.Size();
	const float W = 150.f, Hf = 92.f;
	const float SegW = W / ClothNX, SegH = Hf / ClothNY;
	const float Diag = FMath::Sqrt(SegW * SegW + SegH * SegH);
	// P3 cloth: fixed ~1/120 s substeps (max 4) so the explicit integrator is stable at any frame rate
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.0085f), 1, 4);
	const float H = FMath::Min(Dt, 0.034f) / static_cast<float>(Sub);
	const float H2 = H * H;
	const float Damp = FMath::Clamp(1.f - 0.30f * H, 0.93f, 0.999f);
	// quadratic face-normal drag (0.5*rho*Cd folded in) + tangential skin friction; a 5 m/s gust gives ~550 cm/s^2.
	const float KA = 2.2e-3f;
	const float KT = 0.0045f;
	const float Gravity = 980.f;
	const float PoleR = 6.0f;
	const float AMax = 3200.f;
	const FVector Up(0.f, 0.f, 1.f);
	const int32 RowV = ClothNX + 1;

	for (int32 F = 0; F < ClothFlagCount; ++F)
	{
		const int32 B0 = F * ClothVertsPerFlag;
		const float Ph = ClothPhase[F];
		const FVector PinTop = ClothPinTop[F];
		const FVector2D Pole = ClothPoleXY[F];
		// smoothed per-flag mean wind direction: flags swing toward a shift in wind instead of snapping
		ClothWindDir[F] = FMath::Lerp(ClothWindDir[F], WindBase.GetSafeNormal(), FMath::Clamp(Dt * 1.8f, 0.f, 1.f)).GetSafeNormal();
		const float PoleZLo = PinTop.Z - Hf - 8.f, PoleZHi = PinTop.Z + 8.f;

		for (int32 S = 0; S < Sub; ++S)
		{
			const float Ts = T - Dt + (S + 1) * H;
			// NOTE: AccBuf is indexed per-flag (0..ClothVertsPerFlag-1); ClothPos/ClothPrev use the global offset K = B0 + local.
			FVector AccBuf[ClothVertsPerFlag];
			for (int32 K = 0; K < ClothVertsPerFlag; ++K) AccBuf[K] = FVector(0.f, 0.f, -Gravity);
			// ---- per-quad aerodynamic force from the face normal and the local relative wind ----
			for (int32 J = 0; J < ClothNY; ++J)
			{
				for (int32 I = 0; I < ClothNX; ++I)
				{
					const int32 A = B0 + J * RowV + I, B = A + 1, Cc = A + RowV, Dd = Cc + 1;
					const FVector& PA = ClothPos[A]; const FVector& PB = ClothPos[B];
					const FVector& PC = ClothPos[Cc]; const FVector& PD = ClothPos[Dd];
					FVector Nrm = FVector::CrossProduct(PC - PA, PB - PA);
					const float A2 = Nrm.Size();
					if (A2 < 1e-3f) continue;
					Nrm /= A2;
					const FVector Cen = (PA + PB + PC + PD) * 0.25f;
					const FVector Vel = ((PA - ClothPrev[A]) + (PB - ClothPrev[B]) + (PC - ClothPrev[Cc]) + (PD - ClothPrev[Dd])) * (0.25f / H);
					// spatial gust noise + vertical turbulence (seeds travelling folds on an otherwise flat sheet)
					const float G1 = 0.24f * FMath::Sin(Cen.X * 0.0021f + Cen.Y * 0.0017f + Ts * 2.3f + Ph) + 0.13f * FMath::Sin(Cen.Y * 0.0057f - Cen.X * 0.0043f - Ts * 5.1f + Ph * 2.3f);
					const float G2 = 0.11f * FMath::Sin(Cen.X * 0.0037f + Cen.Z * 0.0049f + Ts * 3.9f + Ph * 1.7f);
					const FVector WLocal = WindBase * (1.f + G1) + Up * (WSpd * G2);
					const FVector VRel = WLocal - Vel;
					const float Vn = FVector::DotProduct(VRel, Nrm);
					FVector Aero = Nrm * (KA * FMath::Abs(Vn) * Vn) + (VRel - Nrm * Vn) * KT;
					if (Aero.SizeSquared() > AMax * AMax) Aero = Aero.GetSafeNormal() * AMax;
					AccBuf[A - B0] += Aero; AccBuf[B - B0] += Aero; AccBuf[Cc - B0] += Aero; AccBuf[Dd - B0] += Aero;
				}
			}
			// ---- Verlet integration (hoist column stays pinned) ----
			for (int32 J = 0; J <= ClothNY; ++J)
			{
				for (int32 I = 0; I <= ClothNX; ++I)
				{
					const int32 K = B0 + J * RowV + I;
					if (I == 0) continue;
					FVector& P = ClothPos[K];
					const FVector Vel = (P - ClothPrev[K]) * Damp;
					const FVector NewP = P + Vel + AccBuf[K - B0] * H2;
					ClothPrev[K] = P;
					P = NewP;
				}
			}
			// ---- constraint relaxation: structural + shear (both diagonals) + bend (2-step), pinned hoist, pole cylinder ----
			for (int32 It = 0; It < 6; ++It)
			{
				auto Satisfy = [&](int32 A, int32 B, float Rest, float Stiff)
				{
					const bool PA0 = ((A - B0) % RowV) == 0;
					const bool PB0 = ((B - B0) % RowV) == 0;
					if (PA0 && PB0) return;
					FVector& Va = ClothPos[A]; FVector& Vb = ClothPos[B];
					const FVector D = Vb - Va;
					const float L = D.Size();
					if (L < 1e-4f) return;
					const FVector Corr = D * ((L - Rest) / L * Stiff);
					if (PA0) { Vb -= Corr; }
					else if (PB0) { Va += Corr; }
					else { Vb -= Corr * 0.5f; Va += Corr * 0.5f; }
				};
				for (int32 J = 0; J <= ClothNY; ++J)
				{
					for (int32 I = 0; I <= ClothNX; ++I)
					{
						const int32 A = B0 + J * RowV + I;
						if (I < ClothNX) Satisfy(A, A + 1, SegW, 1.0f);
						if (J < ClothNY) Satisfy(A, A + RowV, SegH, 1.0f);
						if (I < ClothNX && J < ClothNY) { Satisfy(A, A + RowV + 1, Diag, 0.85f); Satisfy(A + 1, A + RowV, Diag, 0.85f); }
						if (I + 2 <= ClothNX) Satisfy(A, A + 2, SegW * 2.f, 0.22f);
						if (J + 2 <= ClothNY) Satisfy(A, A + 2 * RowV, SegH * 2.f, 0.22f);
					}
				}
				// pinned hoist column (straight vertical line on the pole) + pole cylinder collision for the rest
				for (int32 J = 0; J <= ClothNY; ++J)
				{
					const int32 K = B0 + J * RowV;
					ClothPos[K] = PinTop + FVector(0.f, 0.f, -J * SegH);
				}
				for (int32 K = B0; K < B0 + ClothVertsPerFlag; ++K)
				{
					if (((K - B0) % RowV) == 0) continue;
					FVector& P = ClothPos[K];
					if (P.Z < PoleZLo || P.Z > PoleZHi) continue;
					const float DX = P.X - Pole.X, DY = P.Y - Pole.Y;
					const float D2 = DX * DX + DY * DY;
					if (D2 < PoleR * PoleR)
					{
						const float DL = FMath::Sqrt(FMath::Max(D2, 0.01f));
						const float Push = (PoleR - DL) / DL;
						P.X += DX * Push; P.Y += DY * Push;
					}
				}
			}
			for (int32 J = 0; J <= ClothNY; ++J)
			{
				const int32 K = B0 + J * RowV;
				ClothPrev[K] = ClothPos[K];
			}
		}
	}
	// ---- per-vertex normals / tangents + single mesh upload ----
	for (int32 F = 0; F < ClothFlagCount; ++F)
	{
		const int32 B0 = F * ClothVertsPerFlag;
		for (int32 J = 0; J <= ClothNY; ++J)
		{
			for (int32 I = 0; I <= ClothNX; ++I)
			{
				const int32 K = B0 + J * RowV + I;
				const int32 Ir = B0 + J * RowV + FMath::Min(I + 1, ClothNX);
				const int32 Il = B0 + J * RowV + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, ClothNY) * RowV + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * RowV + I;
				const FVector Tx = ClothPos[Ir] - ClothPos[Il];
				const FVector Ty = ClothPos[Ju] - ClothPos[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector::UpVector;
				ClothNormals[K] = N;
				ClothTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}
	ClothMesh->UpdateMeshSection_LinearColor(0, ClothPos, ClothNormals, ClothUVs, ClothColors, ClothTangents, false);
}

// =================================================================================================
// Sculta ground props (SM_Prop_*): high-detail rally paddock / trackside clutter modelled in Sculta
// (ArtSource/Sculta/props/*.sculta) with dedicated PBR instances MI_Prop_* (Tools/import_sculta_props.py).
// Kept out of ApplyPalette so their authored albedo / normal / roughness textures survive intact.
// =================================================================================================
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnPropISM(const TCHAR* MeshName, const TArray<FTransform>& Xf)
{
	if (Xf.Num() == 0 || !Host) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-SCULTA] Missing Sculta prop mesh: %s"), MeshName);
		return nullptr;
	}
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	ISM->SetCullDistances(0, 42000);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

void AFuelSinaiMap::BuildScultaProps()
{
	if (!Host) return;
	using namespace FuelSinaiLocal;
	auto YawOf = [](const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); };
	auto RightOf = [](const FVector& D) { return FVector(-D.Y, D.X, 0.f); };
	TMap<FString, TArray<FTransform>> X;
	auto GroundZ = [](const FVector& P) { return FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y); };
	// Put: world position (XY cm, Z evaluated on the terrain mesh), yaw, uniform scale, optional sink in cm.
	auto Put = [&X, &GroundZ](const TCHAR* Mesh, const FVector2D& XY, float YawDeg, float Scale, float SinkCm = 2.f, float Pitch = 0.f, float Roll = 0.f)
	{
		const float Z = GroundZ(FVector(XY.X, XY.Y, 0.f));
		if (Z < 30.f) return; // sea / below water line
		X.FindOrAdd(FString(Mesh)).Add(FTransform(FRotator(Pitch, YawDeg, Roll), FVector(XY.X, XY.Y, Z - SinkCm), FVector(Scale)));
	};
	FFuelSinaiRouteSampler RS; RS.Init(0);
	FRandomStream Rng(90211);

	// ------------------------------------------------------------ paddock / service park at the start line
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0).GetSafeNormal2D();
		const FVector R0 = RightOf(D0);
		const float Yaw0 = YawOf(D0);
		const FVector2D S(P0.X - D0.X * 1150.f + R0.X * 1500.f, P0.Y - D0.Y * 1150.f + R0.Y * 1500.f);
		auto Park = [&](const TCHAR* Mesh, float FwdM, float RightM, float YawOff, float Scale = 1.f, float Sink = 1.f)
		{
			const FVector2D XY(S.X + D0.X * FwdM * 100.f + R0.X * RightM * 100.f, S.Y + D0.Y * FwdM * 100.f + R0.Y * RightM * 100.f);
			Put(Mesh, XY, Yaw0 + YawOff, Scale, Sink);
		};
		// fuel & fluid corner
		Park(TEXT("SM_Prop_OilDrumSilver"), 0.00f, 0.00f, 12.f);
		Park(TEXT("SM_Prop_OilDrumSilver"), 0.72f, 0.04f, 47.f);
		Park(TEXT("SM_Prop_OilDrumSilver"), 1.44f, -0.03f, 88.f);
		Park(TEXT("SM_Prop_YellowDrum"), 0.36f, 0.86f, 25.f);
		Park(TEXT("SM_Prop_YellowDrum"), 1.12f, 0.90f, -18.f);
		Park(TEXT("SM_Prop_JerryCan"), 1.86f, -0.34f, 20.f);
		Park(TEXT("SM_Prop_JerryCan"), 1.84f, -0.78f, -35.f);
		Park(TEXT("SM_Prop_JerryCan"), 2.42f, -0.62f, 68.f);
		// tool bench
		Park(TEXT("SM_Prop_Toolbox"), 2.20f, 0.28f, 14.f);
		Park(TEXT("SM_Prop_Toolbox"), 2.24f, 0.94f, -9.f, 0.92f);
		Park(TEXT("SM_Prop_PartsTray"), 2.78f, 0.20f, 6.f);
		Park(TEXT("SM_Prop_PartsTray"), 2.78f, 0.78f, -12.f);
		Park(TEXT("SM_Prop_WorkGloves"), 3.26f, 0.42f, 24.f);
		Park(TEXT("SM_Prop_TireGauge"), 3.24f, 0.92f, 40.f);
		Park(TEXT("SM_Prop_TapeRollYellow"), 3.10f, -0.16f, 0.f);
		Park(TEXT("SM_Prop_WebbingRoll"), 3.44f, -0.28f, 18.f);
		Park(TEXT("SM_Prop_Crowbar"), 3.52f, 0.58f, 72.f);
		Park(TEXT("SM_Prop_FireExtinguisher"), 0.18f, 1.52f, 0.f);
		Park(TEXT("SM_Prop_FireExtinguisher"), 2.10f, 1.62f, 35.f);
		Park(TEXT("SM_Prop_DuffelBag"), 0.86f, 1.34f, 8.f);
		Park(TEXT("SM_Prop_DuffelBag"), 2.72f, 1.86f, -22.f);
		Park(TEXT("SM_Prop_WheelChock"), 3.70f, 1.02f, 90.f);
		Park(TEXT("SM_Prop_WheelChock"), 3.98f, 0.76f, 82.f);
		Park(TEXT("SM_Prop_BeaconLight"), 0.06f, 2.26f, 0.f);
		Park(TEXT("SM_Prop_BeaconLight"), 3.44f, 2.24f, 0.f);
		Park(TEXT("SM_Prop_TireStack"), -0.92f, 0.62f, 15.f);
		Park(TEXT("SM_Prop_OldTire"), -0.92f, 1.62f, 0.f);
		Park(TEXT("SM_Prop_OldTire"), -0.34f, 2.28f, 0.f);
		Park(TEXT("SM_Prop_RustWheel"), -0.42f, -0.02f, 90.f);
		Park(TEXT("SM_Prop_RustWheel"), -0.46f, -0.70f, 78.f);
		Park(TEXT("SM_Prop_RecoveryBoard"), 1.24f, 2.92f, 4.f);
		Park(TEXT("SM_Prop_TractionMat"), 2.10f, 3.02f, 8.f);
		Park(TEXT("SM_Prop_SpeedBump"), 4.10f, 3.86f, 0.f);
		Park(TEXT("SM_Prop_CheckSign"), 2.94f, -1.62f, 180.f);
		Park(TEXT("SM_Prop_TriWarn"), 4.36f, -1.84f, 25.f);
		Park(TEXT("SM_Prop_ReflectorSign"), 4.96f, -2.56f, 10.f);
		Park(TEXT("SM_Prop_ConcreteBlock"), 5.30f, 2.04f, 14.f);
		Park(TEXT("SM_Prop_ConcreteBlock"), 4.72f, 2.36f, -8.f);
		Park(TEXT("SM_Prop_ConcreteJerseyLow"), 5.02f, -1.16f, 0.f);
		Park(TEXT("SM_Prop_ConcreteJerseyLow"), 5.02f, 0.28f, 0.f);
		Park(TEXT("SM_Prop_WaterBarrier"), 6.24f, -2.36f, 0.f);
		Park(TEXT("SM_Prop_WaterBarrier"), 6.24f, -0.92f, 0.f);
		Park(TEXT("SM_Prop_AFrameBarrierRed"), 6.56f, 1.42f, 4.f);
		Park(TEXT("SM_Prop_BarricadeBoard"), 4.24f, 3.26f, 10.f);
		Park(TEXT("SM_Prop_BarricadeBoard"), 5.84f, 3.22f, -8.f);
		Park(TEXT("SM_Prop_Sandbag"), 5.62f, 2.66f, 10.f);
		Park(TEXT("SM_Prop_Sandbag"), 5.66f, 2.94f, -4.f);
		Park(TEXT("SM_Prop_Sandbag"), 5.90f, 2.80f, 22.f);
	}
	// ------------------------------------------------------------ stage-side dressing
	for (int32 Stage = 0; Stage < FuelConst::SinaiStageCount; ++Stage)
	{
		const float Len = RS.StageLen(Stage);
		if (Len < 40.f) continue;
		const float HWm = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		// (1) cone taper at the stage start, both shoulders
		for (float At = 5.f; At < 30.f; At += 3.2f)
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				FVector P = RS.PosAt(Stage, At + (Side > 0 ? 0.9f : 0.f), nullptr, Side * (HWm + 0.86f));
				Put(TEXT("SM_Prop_TrafficCone"), FVector2D(P.X, P.Y), Rng.FRandRange(0.f, 360.f), 1.f);
			}
		}
		// (2) W-beam guardrail runs along the outside of tighter bends
		for (float At = 30.f; At < Len - 26.f; At += 9.f)
		{
			FVector D1, D2;
			RS.PosAt(Stage, At, &D1, 0.f);
			RS.PosAt(Stage, At + 10.f, &D2, 0.f);
			const float Cross = FVector::CrossProduct(D1, D2).Z;
			if (FMath::Abs(Cross) < 0.17f) continue;
			const int32 Side = (Cross > 0.f) ? 1 : -1; // outside of the bend
			const float Yaw = YawOf(D1) + 90.f;
			for (int32 K = 0; K < 4; ++K)
			{
				FVector P = RS.PosAt(Stage, At + K * 1.96f, &D1, 0.f);
				const FVector R = RightOf(D1);
				const FVector2D XY(P.X + R.X * Side * (HWm + 1.55f) * 100.f, P.Y + R.Y * Side * (HWm + 1.55f) * 100.f);
				Put(TEXT("SM_Prop_WBeamGuardrail"), XY, Yaw + (Side < 0 ? 180.f : 0.f), 1.f, 3.f);
			}
			At += 4.f;
		}
		// (3) reflector posts + instruction boards
		int32 SignIdx = 0;
		for (float At = 22.f; At < Len - 12.f; At += 58.f, ++SignIdx)
		{
			const int32 Side = (SignIdx % 2 == 0) ? 1 : -1;
			FVector D;
			FVector P = RS.PosAt(Stage, At, &D, Side * (HWm + 1.55f));
			Put(TEXT("SM_Prop_ReflectorSign"), FVector2D(P.X, P.Y), YawOf(D) + (Side > 0 ? 180.f : 0.f) + 12.f, 1.f, 3.f);
			if (SignIdx % 2 == 1)
			{
				FVector P2 = RS.PosAt(Stage, At + 14.f, &D, -Side * (HWm + 1.95f));
				Put(TEXT("SM_Prop_CheckSign"), FVector2D(P2.X, P2.Y), YawOf(D) + 168.f, 1.f, 2.f);
			}
		}
		// (4) roadside scatter: tyres, concrete, drums, barriers, warning signage
		static const TCHAR* Scatter[] = {
			TEXT("SM_Prop_GreenCone"), TEXT("SM_Prop_ConcreteBlock"), TEXT("SM_Prop_ConcreteBollard"), TEXT("SM_Prop_ConcreteJerseyLow"),
			TEXT("SM_Prop_OldTire"), TEXT("SM_Prop_TireStack"), TEXT("SM_Prop_RustWheel"), TEXT("SM_Prop_Sandbag"),
			TEXT("SM_Prop_BarricadeBoard"), TEXT("SM_Prop_AFrameBarrierRed"), TEXT("SM_Prop_WaterBarrier"), TEXT("SM_Prop_RecoveryBoard"),
			TEXT("SM_Prop_TractionMat"), TEXT("SM_Prop_TriWarn"), TEXT("SM_Prop_TrafficCone"), TEXT("SM_Prop_ConcreteBollard") };
		const int32 NumScatter = UE_ARRAY_COUNT(Scatter);
		for (float At = 18.f + Rng.FRandRange(0.f, 8.f); At < Len - 14.f; At += Rng.FRandRange(8.5f, 15.f))
		{
			const int32 Side = Rng.FRand() < 0.5f ? -1 : 1;
			FVector D;
			const float Off = Side * (HWm + Rng.FRandRange(1.9f, 4.4f));
			FVector P = RS.PosAt(Stage, At, &D, Off);
			const TCHAR* Mesh = Scatter[Rng.RandRange(0, NumScatter - 1)];
			// heavy snow-cap objects: skip cluster spam by nudging duplicates apart
			Put(Mesh, FVector2D(P.X, P.Y), YawOf(D) + Rng.FRandRange(-25.f, 25.f) + (Rng.FRand() < 0.5f ? 0.f : 180.f), Rng.FRandRange(0.94f, 1.08f), 2.f);
			if (Rng.FRand() < 0.35f)
			{
				FVector P2 = RS.PosAt(Stage, At + Rng.FRandRange(0.8f, 1.6f), &D, Off + Side * Rng.FRandRange(0.7f, 1.2f));
				Put(Scatter[Rng.RandRange(0, NumScatter - 1)], FVector2D(P2.X, P2.Y), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.92f, 1.06f), 2.f);
			}
		}
		}
	// stage gates share the single Sinai route (index 0) -> dress both sides of every gate once
	for (int32 B = 1; B <= 9; ++B)
	{
		const int32 Ctrl = FFuelTracks::GateControl(0, B - 1);
		const FVector P = FFuelTracks::ControlPosCm(0, Ctrl);
		const FVector D = FFuelTracks::ControlDir(0, Ctrl);
		const FVector R = RightOf(D);
		const float Yaw = YawOf(D);
		auto Side2 = [&](float LatM, float AlongM) { return FVector2D(P.X + R.X * LatM * 100.f + D.X * AlongM * 100.f, P.Y + R.Y * LatM * 100.f + D.Y * AlongM * 100.f); };
		for (int32 S = -1; S <= 1; S += 2)
		{
			Put(TEXT("SM_Prop_Sandbag"), Side2(S * 11.2f, -2.6f), Yaw + 16.f * S, 1.f, 2.f);
			Put(TEXT("SM_Prop_Sandbag"), Side2(S * 11.5f, -1.8f), Yaw - 10.f * S, 0.96f, 2.f);
			Put(TEXT("SM_Prop_Sandbag"), Side2(S * 11.1f, -1.1f), Yaw + 24.f * S, 1.02f, 2.f);
			Put(TEXT("SM_Prop_TriWarn"), Side2(S * 11.9f, 3.6f), Yaw + (S > 0 ? 180.f : 0.f) - 14.f * S, 1.f, 2.f);
			Put(TEXT("SM_Prop_AFrameBarrierRed"), Side2(S * 12.2f, 8.4f), Yaw + 90.f, 1.f, 2.f);
			Put(TEXT("SM_Prop_WaterBarrier"), Side2(S * 12.4f, 12.2f), Yaw + 90.f, 1.f, 2.f);
			Put(TEXT("SM_Prop_BeaconLight"), Side2(S * 10.9f, 2.4f), Yaw, 1.f, 2.f);
		}
	}
	// ------------------------------------------------------------ push buckets into ISMs
	int32 Total = 0, Meshes = 0;
	for (auto& KV : X)
	{
		if (SpawnPropISM(*KV.Key, KV.Value)) { ++Meshes; Total += KV.Value.Num(); }
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SCULTA] prop ISMs=%d instances=%d"), Meshes, Total);
}

void AFuelSinaiMap::BuildDecor()
{
	if (!Host) return;
	using namespace FuelSinaiLocal;
	FFuelSinaiRouteSampler RS; RS.Init(0);
	FRandomStream Rng(77123);
	TArray<FTransform> XPlant, XRockBig, XRockSmall;
	for (int32 Stage = 0; Stage < FuelConst::SinaiStageCount; ++Stage)
	{
		const float Len = RS.StageLen(Stage);
		if (Len < 10.f) continue;
		const float HWm = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		// --- desert plants: scrub / cactus / dry brush on the sandy and rocky stages, sparse on salt & city ---
		const bool bPlantStage = (Stage == 1 || Stage == 2 || Stage == 3 || Stage == 4 || Stage == 6 || Stage == 7 || Stage == 8);
		if (bPlantStage)
		{
			const float Step = (Stage == 4) ? 30.f : 16.f;
			for (float At = Rng.FRandRange(0.f, Step); At < Len - 4.f; At += Step * Rng.FRandRange(0.55f, 1.5f))
			{
				for (int32 Side = -1; Side <= 1; Side += 2)
				{
					if (Rng.FRand() < 0.30f) continue;
					FVector D;
					const FVector P = RS.PosAt(Stage, At + Rng.FRandRange(-4.f, 4.f), &D, Side * (HWm + Rng.FRandRange(3.2f, 16.f)));
					const float Z = FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y);
					if (Z < 35.f) continue; // sea
					const float Sc = Rng.FRandRange(0.55f, 1.25f);
					XPlant.Add(FTransform(FRotator(Rng.FRandRange(-4.f, 4.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-4.f, 4.f)), FVector(P.X, P.Y, Z - 2.f), FVector(Sc)));
				}
			}
		}
		// --- loose pebbles / gravel chunks along the shoulders: dense small grit (2.5x wider on gravel & rock stages) ---
		const float PebbleStep = (Stage == 5 || Stage == 9) ? 3.4f : ((Stage == 2 || Stage == 3 || Stage == 6 || Stage == 8) ? 1.5f : 2.2f);
		for (float At = 0.f; At < Len; At += PebbleStep * Rng.FRandRange(0.5f, 1.5f))
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				if (Rng.FRand() < 0.15f) continue;
				FVector D;
				const float OffM = HWm + 0.75f + FMath::Pow(Rng.FRand(), 1.7f) * 9.5f;
				const FVector P = RS.PosAt(Stage, At, &D, Side * OffM);
				const float Z = FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y);
				if (Z < 25.f) continue;
				const float R = Rng.FRandRange(0.030f, 0.115f); // radius 3 .. 11.5 cm (engine sphere is 100 cm diameter -> scale = 2R)
				const FVector Sc(R * 2.f * Rng.FRandRange(0.85f, 1.2f), R * 2.f * Rng.FRandRange(0.7f, 1.1f), R * 2.f * Rng.FRandRange(0.5f, 0.8f));
				const FTransform Xf(FRotator(Rng.FRandRange(-25.f, 25.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-25.f, 25.f)), FVector(P.X, P.Y, Z + Sc.Z * 22.f), Sc);
				if (Rng.FRand() < 0.14f)
				{
					const float RB = Rng.FRandRange(0.16f, 0.40f); // 16 .. 40 cm rocks
					const FVector Sb(RB * 2.f, RB * 1.7f * Rng.FRandRange(0.8f, 1.15f), RB * 1.25f * Rng.FRandRange(0.8f, 1.1f));
					XRockBig.Add(FTransform(FRotator(Rng.FRandRange(-18.f, 18.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-18.f, 18.f)), FVector(P.X + Rng.FRandRange(-60.f, 60.f), P.Y + Rng.FRandRange(-60.f, 60.f), Z + Sb.Z * 18.f), Sb));
				}
				else
				{
					XRockSmall.Add(Xf);
				}
			}
		}
	}
	// Plants: SM_Cactus on rocky/canyon/gravel stages. Low-poly PR SM_Scrub tufts retired: they were textured
	// with T_Sinai_Cliff (canyon rock) and read as glowing orange blobs — replaced by the PolyForge FH shrubs/bushes.
	if (XPlant.Num() > 0)
	{
		TArray<FTransform> XCactus;
		for (int32 I = 0; I < XPlant.Num(); ++I) if ((I % 5) == 0) XCactus.Add(XPlant[I]);
		if (XCactus.Num() > 0) SpawnISM(TEXT("SM_Cactus"), XCactus, FLinearColor(0.30f, 0.36f, 0.20f));
	}
	// Pebbles / loose rocks: engine sphere + rubble photo material (M_SinaiGround) on a dedicated ISM (no collision, no shadow for grit).
	if (XRockSmall.Num() > 0 || XRockBig.Num() > 0)
	{
		if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
		{
			if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
			UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, TEXT("SinaiPebbleISM"));
			AddInstanceComponent(ISM);
			ISM->SetupAttachment(SceneRoot);
			ISM->RegisterComponent();
			ISM->SetStaticMesh(Sphere);
			ISM->SetMobility(EComponentMobility::Movable);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetGenerateOverlapEvents(false);
			const int32 SmallCount = XRockSmall.Num();
			TArray<FTransform> All; All.Reserve(XRockSmall.Num() + XRockBig.Num());
			All.Append(XRockSmall); All.Append(XRockBig);
			const FLinearColor Tint(0.95f, 0.82f, 0.64f, 1.f);
			if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TEXT("T_PH_Rubble"), TEXT("decor|pebble"), 1.0f, &Tint))
			{
				for (int32 I = 0; I < ISM->GetNumMaterials(); ++I) ISM->SetMaterial(I, MID);
			}
			ISM->AddInstances(All, false, true, false);
			ISM->SetCastShadow(true);
			ISM->SetCullDistances(0, 16000);
			SinaiISMs.Add(ISM);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-DECOR] plants=%d pebbles=%d bigRocks=%d"), XPlant.Num(), XRockSmall.Num(), XRockBig.Num());
	// P11: BuildScultaProps() retired (`移除赛道旁的路灯和摆件（违和）`; the SM_Prop_* assets / function stay for later use).
	// Replaced by the PolyForge Poly Haven desert scatter (rocks / plants / items, grounded + randomly rotated + HISM culled).
	BuildDesertScatter();
}

// =================================================================================================
// P11: PolyForge / Poly Haven CC0 desert scatter — scanned rocks, desert plants and rally-outpost items
//   * SM_FH_* meshes are converted bottom-centre pivots (ArtSource/Blender/ph_forge_gltf2fbx.py), so every
//     instance is planted at the lowest terrain sample under its footprint minus a sink fraction -> never floats
//   * uniform random yaw + bounded pitch/roll -> no two instances face the same way
//   * UHierarchicalInstancedStaticMeshComponent batches with SetCullDistances -> cluster (view-frustum) culling
//     plus per-component max draw distance for far-away instances.
// =================================================================================================
namespace
{
	struct FFHScatterDef
	{
		const TCHAR* Mesh;
		float W, H, D;   // mesh bbox in metres (Tools/ph_forge_models.json)
		float Weight;
		float MinSc, MaxSc;
		float Sink;      // fraction of the scaled height buried under the terrain surface
		float CullCm;    // end cull distance (cm)
		int32 TexCount;  // material slots / diffuse textures (1 = T_FH_<Name>_diff, extra _diff1..)
		bool bFoliage;   // masked foliage master (has T_FH_<Name>_diff_alpha)
	};

	const FFHScatterDef GFH_Rocks[] = {
		{ TEXT("SM_FH_NamaqualandBoulder02"), 2.53f, 0.88f, 1.23f, 1.15f, 0.75f, 1.40f, 0.16f, 75000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder03"), 2.41f, 1.47f, 3.07f, 1.15f, 0.60f, 1.20f, 0.18f, 80000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder04"), 2.52f, 1.90f, 2.50f, 1.05f, 0.55f, 1.15f, 0.16f, 80000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder05"), 1.36f, 0.54f, 0.75f, 1.25f, 0.75f, 1.60f, 0.18f, 60000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder06"), 0.67f, 0.65f, 1.21f, 1.20f, 0.75f, 1.70f, 0.20f, 55000.f, 1, false },
		{ TEXT("SM_FH_Boulder01"),            1.27f, 1.00f, 1.83f, 1.05f, 0.70f, 1.40f, 0.16f, 70000.f, 1, false },
		{ TEXT("SM_FH_RockFace02"),           2.71f, 2.47f, 2.13f, 0.65f, 0.80f, 1.50f, 0.20f, 80000.f, 1, false },
		{ TEXT("SM_FH_RockFace01"),           4.95f, 3.56f, 3.83f, 0.35f, 0.80f, 1.55f, 0.20f, 90000.f, 1, false },
		{ TEXT("SM_FH_SandRocksSmall01"),     4.63f, 0.53f, 3.88f, 0.75f, 0.80f, 1.60f, 0.24f, 65000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulders01"), 1.06f, 0.25f, 0.59f, 0.95f, 0.85f, 1.80f, 0.22f, 35000.f, 1, false },
	};

	const FFHScatterDef GFH_Cliffs[] = {
		{ TEXT("SM_FH_NamaqualandCliff01"),   8.28f, 4.96f, 4.39f, 1.0f, 0.85f, 1.55f, 0.22f, 115000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandCliff02"),  20.23f, 7.18f, 6.59f, 1.0f, 0.80f, 1.30f, 0.24f, 140000.f, 1, false },
	};

	// medium / large desert plants (alpha-masked foliage where Poly Haven ships an opacity map)
	const FFHScatterDef GFH_Plants[] = {
		{ TEXT("SM_FH_Shrub02"),              6.05f, 1.70f, 2.29f, 1.10f, 0.60f, 1.25f, 0.05f, 42000.f, 1, true },
		{ TEXT("SM_FH_WildRooibosBush"),      2.28f, 0.54f, 0.84f, 1.35f, 0.75f, 1.50f, 0.05f, 32000.f, 1, true },
		{ TEXT("SM_FH_SearsiaLucida"),        4.78f, 2.34f, 2.84f, 0.95f, 0.60f, 1.25f, 0.05f, 48000.f, 1, true },
		{ TEXT("SM_FH_OthonnaCerarioides"),   3.97f, 1.97f, 1.80f, 0.95f, 0.65f, 1.30f, 0.05f, 48000.f, 1, true },
		{ TEXT("SM_FH_DideltaSpinosa"),       2.12f, 2.07f, 4.56f, 0.55f, 0.55f, 1.10f, 0.05f, 65000.f, 1, true },
		{ TEXT("SM_FH_SearsiaBurchellii"),    8.36f, 3.25f, 5.05f, 0.40f, 0.55f, 1.00f, 0.05f, 80000.f, 1, true },
		{ TEXT("SM_FH_LeipoldtiaSchultzei"),  2.31f, 0.32f, 0.81f, 0.65f, 0.65f, 1.20f, 0.05f, 52000.f, 1, true },
		{ TEXT("SM_FH_QuiverTree01"),         1.18f, 2.72f, 0.97f, 1.00f, 0.60f, 1.25f, 0.04f, 75000.f, 2, false },
		{ TEXT("SM_FH_QuiverTree02"),         0.87f, 1.47f, 0.88f, 0.90f, 0.70f, 1.40f, 0.04f, 55000.f, 1, true },
		{ TEXT("SM_FH_FlowerGazania"),        1.48f, 0.17f, 0.70f, 0.60f, 0.60f, 1.10f, 0.04f, 42000.f, 1, true },
		{ TEXT("SM_FH_DeadTreeTrunk02"),      4.05f, 1.06f, 1.06f, 0.40f, 0.60f, 1.10f, 0.08f, 52000.f, 1, false },
		{ TEXT("SM_FH_TreeStump01"),          1.43f, 0.57f, 1.59f, 0.50f, 0.60f, 1.10f, 0.08f, 38000.f, 1, false },
		{ TEXT("SM_FH_DeadTreeTrunk"),        3.05f, 0.29f, 0.28f, 0.55f, 0.70f, 1.20f, 0.08f, 38000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverTrunk"),      0.31f, 1.99f, 0.27f, 0.85f, 0.70f, 1.20f, 0.06f, 34000.f, 1, false },
		{ TEXT("SM_FH_DryBranchesMedium01"),  1.06f, 0.34f, 1.30f, 0.75f, 0.70f, 1.30f, 0.08f, 24000.f, 1, false },
	};

	// low ground cover: tiny stones / leaves / succulents / flowers (cheap, short cull distance, no shadow)
	const FFHScatterDef GFH_Clutter[] = {
		{ TEXT("SM_FH_NamaqualandRocks01"),   1.45f, 0.15f, 0.22f, 1.10f, 0.80f, 1.90f, 0.25f, 18000.f, 1, false },
		{ TEXT("SM_FH_Rock07"),               0.17f, 0.14f, 0.32f, 0.95f, 0.80f, 1.80f, 0.25f, 16000.f, 1, false },
		{ TEXT("SM_FH_Rock09"),               0.07f, 0.03f, 0.14f, 0.80f, 0.80f, 2.00f, 0.25f, 12000.f, 1, false },
		{ TEXT("SM_FH_Stone01"),              0.15f, 0.07f, 0.09f, 0.85f, 0.80f, 1.80f, 0.25f, 12000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandStones01"),  1.02f, 0.08f, 0.11f, 0.65f, 0.70f, 1.50f, 0.35f, 25000.f, 1, false },
		{ TEXT("SM_FH_BarkDebris01"),         1.21f, 0.11f, 0.67f, 0.55f, 0.80f, 1.40f, 0.15f, 20000.f, 1, false },
		{ TEXT("SM_FH_CheiridopsisSucculent"), 2.16f, 0.27f, 0.96f, 0.90f, 0.80f, 1.60f, 0.05f, 18000.f, 1, true },
		{ TEXT("SM_FH_CrystallineIceplant"),  1.69f, 0.08f, 0.74f, 0.80f, 0.80f, 1.80f, 0.06f, 13000.f, 1, true },
		{ TEXT("SM_FH_DryQuiverLeaf"),        0.40f, 0.42f, 0.19f, 0.60f, 0.80f, 1.50f, 0.08f, 12000.f, 1, false },
		{ TEXT("SM_FH_FlowerEmpodium"),       1.32f, 0.27f, 0.28f, 0.70f, 0.80f, 1.60f, 0.05f, 12000.f, 1, true },
		{ TEXT("SM_FH_FlowerHeliophila"),     2.75f, 0.40f, 1.42f, 0.45f, 0.80f, 1.40f, 0.07f, 16000.f, 1, true },
		{ TEXT("SM_FH_FlowerStinkkruid"),     1.71f, 0.18f, 0.30f, 0.70f, 0.80f, 1.60f, 0.06f, 12000.f, 1, true },
		{ TEXT("SM_FH_FlowerUrsinia"),        2.19f, 0.17f, 0.34f, 0.70f, 0.80f, 1.60f, 0.06f, 12000.f, 1, true },
		{ TEXT("SM_FH_Shrub03"),              1.37f, 0.40f, 0.15f, 0.55f, 0.70f, 1.40f, 0.08f, 14000.f, 1, true },
		{ TEXT("SM_FH_Shrub01"),              2.59f, 0.40f, 0.22f, 0.45f, 0.70f, 1.20f, 0.08f, 28000.f, 1, true },
		{ TEXT("SM_FH_DeadQuiverBranch01"),   0.25f, 0.44f, 0.23f, 0.65f, 0.70f, 1.30f, 0.08f, 18000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverBranch02"),   0.29f, 0.53f, 0.20f, 0.65f, 0.70f, 1.30f, 0.08f, 18000.f, 1, false },
	};

	// desert-rally outpost items (crates / barrels / pots), placed in small camps off the road
	const FFHScatterDef GFH_Items[] = {
		{ TEXT("SM_FH_WoodenCrate01"),        0.83f, 0.35f, 0.41f, 1.00f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenCrate02"),        0.53f, 0.46f, 1.17f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenBarrels01"),      4.44f, 0.96f, 3.34f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 3, false },
		{ TEXT("SM_FH_OldMilitaryCrate"),     1.82f, 0.30f, 0.98f, 0.65f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_Barrel03"),             0.63f, 0.93f, 0.64f, 0.70f, 0.80f, 1.20f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_CeramicPot"),           0.66f, 0.37f, 0.50f, 0.60f, 0.80f, 1.30f, 0.03f, 30000.f, 1, false },
		{ TEXT("SM_FH_BrassPot01"),           0.30f, 0.29f, 0.30f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
		{ TEXT("SM_FH_WoodenBucket01"),       0.37f, 0.55f, 0.34f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
	};
}

UHierarchicalInstancedStaticMeshComponent* AFuelSinaiMap::SpawnFHScatter(const TCHAR* MeshName, const TArray<FTransform>& Xf, int32 TexCount, bool bFoliage, float CullCm, bool bCastShadow)
{
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing FH scatter mesh: %s"), MeshName);
		return nullptr;
	}
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	UMaterialInterface* FoliageMaster = bFoliage ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiFoliage.M_SinaiFoliage"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (!FoliageMaster && !GroundMaster) return nullptr;

	UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(HISM);
	HISM->SetupAttachment(SceneRoot);
	HISM->RegisterComponent();
	HISM->SetStaticMesh(SM);
	HISM->SetMobility(EComponentMobility::Movable);
	HISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HISM->SetGenerateOverlapEvents(false);
	HISM->SetCastShadow(bCastShadow);

	// one MID per material slot: slot i samples T_FH_<Name>_diff (+ suffix 1, 2, ... for multi-material models)
	const FString ShortName = FString(MeshName);
	const FString BaseTex = FString::Printf(TEXT("T_FH_%s_diff"), *ShortName.RightChop(6));
	const int32 NumSlots = FMath::Max(1, HISM->GetNumMaterials());
	for (int32 Slot = 0; Slot < NumSlots; ++Slot)
	{
		const int32 TI = FMath::Clamp(Slot, 0, FMath::Max(0, TexCount - 1));
		const FString TexName = TI == 0 ? BaseTex : FString::Printf(TEXT("%s%d"), *BaseTex, TI);
		UMaterialInstanceDynamic* MID = nullptr;
		if (FoliageMaster)
		{
			const FString Key = FString::Printf(TEXT("fhf|%s"), *TexName);
			if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(Key)) MID = Found->Get();
			if (!MID)
			{
				MID = UMaterialInstanceDynamic::Create(FoliageMaster, this);
				auto LoadTex = [](const FString& N) -> UTexture*
				{
					return LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
				};
				if (UTexture* T = LoadTex(TexName)) MID->SetTextureParameterValue(TEXT("Tex"), T);
				if (UTexture* N = LoadTex(TexName + TEXT("_N"))) MID->SetTextureParameterValue(TEXT("NormalTex"), N);
				if (UTexture* A = LoadTex(TexName + TEXT("_alpha"))) MID->SetTextureParameterValue(TEXT("AlphaTex"), A);
				MID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
				MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
				MIDCache.Add(Key, MID);
				MapMIDs.Add(MID);
			}
		}
		else
		{
			const FString Key = FString::Printf(TEXT("fh|%s"), *TexName);
			MID = MakeSurfaceMID(GroundMaster, *TexName, *Key, 1.0f);
		}
		if (MID) HISM->SetMaterial(Slot, MID);
	}

	HISM->AddInstances(Xf, false, true, false);
	HISM->SetCullDistances(0, FMath::RoundToInt(CullCm)); // view-frustum cluster culling + max draw distance
	SinaiISMs.Add(HISM);
	return HISM;
}

void AFuelSinaiMap::BuildDesertScatter()
{
	if (!Host) return;
	using namespace FuelSinaiLocal;
	FFuelSinaiRouteSampler RS; RS.Init(0);
	const double T0 = FPlatformTime::Seconds();
	FRandomStream Rng(60417); // deterministic build

	auto MakeCum = [](const FFHScatterDef* Defs, int32 Num) -> TArray<float>
	{
		TArray<float> Cum; float S = 0.f;
		for (int32 I = 0; I < Num; ++I) { S += Defs[I].Weight; Cum.Add(S); }
		return Cum;
	};
	const int32 NRock = UE_ARRAY_COUNT(GFH_Rocks), NCliff = UE_ARRAY_COUNT(GFH_Cliffs), NPlant = UE_ARRAY_COUNT(GFH_Plants);
	const int32 NClut = UE_ARRAY_COUNT(GFH_Clutter), NItem = UE_ARRAY_COUNT(GFH_Items);
	const TArray<float> CumRock = MakeCum(GFH_Rocks, NRock), CumCliff = MakeCum(GFH_Cliffs, NCliff), CumPlant = MakeCum(GFH_Plants, NPlant);
	const TArray<float> CumClut = MakeCum(GFH_Clutter, NClut), CumItem = MakeCum(GFH_Items, NItem);
	TArray<TArray<FTransform>> RockXf, CliffXf, PlantXf, ClutXf, ItemXf;
	RockXf.SetNum(NRock); CliffXf.SetNum(NCliff); PlantXf.SetNum(NPlant); ClutXf.SetNum(NClut); ItemXf.SetNum(NItem);
	auto Pick = [&Rng](const TArray<float>& Cum) -> int32
	{
		const float R = Rng.FRand() * Cum.Last();
		for (int32 I = 0; I < Cum.Num(); ++I) if (R <= Cum[I]) return I;
		return Cum.Num() - 1;
	};
	const float MinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 3000.f, MaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 3000.f;
	const float MinY = -FuelConst::SinaiPlayHalfCm + 3000.f, MaxY = FuelConst::SinaiPlayHalfCm - 3000.f;

	// lowest / highest terrain sample under the footprint (+-R, 8 rim directions + centre): the lowest sample anchors
	// the instance (no corner or centre ever hovers on a slope) and the spread gate keeps wide multi-object sets off steep ground.
	auto SampleGround = [](float X, float Y, float R, float& OutMin, float& OutMax)
	{
		float Lo = FFuelTerrain::SinaiMeshHeightCm(X, Y), Hi = Lo;
		auto S = [&](float PX, float PY)
		{
			const float Z = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
			Lo = FMath::Min(Lo, Z); Hi = FMath::Max(Hi, Z);
		};
		S(X + R, Y); S(X - R, Y); S(X, Y + R); S(X, Y - R);
		const float D = R * 0.7071f;
		S(X + D, Y + D); S(X - D, Y - D); S(X + D, Y - D); S(X - D, Y + D);
		OutMin = Lo; OutMax = Hi;
	};
	auto Place = [&](const FFHScatterDef& Df, TArray<FTransform>& Out, float X, float Y, float MinClearCm) -> bool
	{
		if (X < MinX || X > MaxX || Y < MinY || Y > MaxY) return false;
		int32 Sg; float Dcm;
		FFuelTerrain::SinaiNearest(X, Y, Sg, Dcm);
		const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
		if (Dcm < Hw + MinClearCm) return false;
		const float FootprintM = FMath::Max(Df.W, Df.D);
		const bool bWide = FootprintM > 3.0f; // Poly Haven multi-object set (row / grove / barrel pile)
		const float Sc = Rng.FRandRange(Df.MinSc, bWide ? FMath::Min(Df.MaxSc, 1.0f) : Df.MaxSc);
		const float Rad = 0.40f * FootprintM * Sc * 100.f;
		float ZLo, ZHi;
		SampleGround(X, Y, Rad, ZLo, ZHi);
		if (ZLo < 30.f) return false; // sea / shoreline
		if (ZHi - ZLo > FMath::Max(38.f, 0.30f * Df.H * Sc * 100.f)) return false; // too steep for this asset
		FRotator Rot;
		Rot.Yaw = Rng.FRandRange(0.f, 360.f);
		const float Tilt = (Df.Sink >= 0.10f) ? 11.f : 4.f;
		Rot.Pitch = Rng.FRandRange(-Tilt, Tilt);
		Rot.Roll = Rng.FRandRange(-Tilt, Tilt);
		Out.Add(FTransform(Rot, FVector(X, Y, ZLo - Df.Sink * Df.H * Sc * 100.f), FVector(Sc)));
		return true;
	};

	// per-stage density (SS1..SS10: coast, dunes, canyon, coral coast, wadi, salt pan, mountain, maze, gravel, city)
	static const float RockDens[10] = { 0.55f, 0.55f, 1.15f, 0.85f, 0.40f, 0.28f, 1.20f, 0.70f, 0.95f, 0.35f };
	static const float PlantDens[10] = { 0.30f, 0.85f, 0.80f, 0.45f, 0.35f, 0.10f, 0.50f, 0.70f, 0.45f, 0.15f };
	int32 NearRocks = 0, NearPlants = 0, Clutters = 0, WideN = 0, ItemN = 0, CliffN = 0;

	for (int32 Stage = 0; Stage < FuelConst::SinaiStageCount; ++Stage)
	{
		const float Len = RS.StageLen(Stage);
		if (Len < 20.f) continue;
		const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		const float RD = RockDens[Stage], PD = PlantDens[Stage];

		// ---- A. roadside rocks (both sides), with occasional 2-4 rock clusters --------------------------------
		for (float At = Rng.FRandRange(0.f, 6.f); At < Len; At += 6.2f * Rng.FRandRange(0.6f, 1.4f))
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				if (Rng.FRand() > 0.62f * RD) continue;
				FVector D;
				const float OffM = Hwm + 0.9f + FMath::Pow(Rng.FRand(), 1.55f) * 21.f;
				const FVector P = RS.PosAt(Stage, At + Rng.FRandRange(-2.5f, 2.5f), &D, Side * OffM);
				const int32 Idx = Pick(CumRock);
				if (Place(GFH_Rocks[Idx], RockXf[Idx], P.X, P.Y, 150.f))
				{
					++NearRocks;
					if (Rng.FRand() < 0.28f) // satellite boulders around the first one
					{
						const int32 Extra = Rng.RandRange(1, 3);
						for (int32 E = 0; E < Extra; ++E)
						{
							const int32 J = Pick(CumRock);
							const float Ang = Rng.FRandRange(0.f, 6.2832f), Dist = Rng.FRandRange(140.f, 420.f) * GFH_Rocks[Idx].MinSc;
							Place(GFH_Rocks[J], RockXf[J], P.X + FMath::Cos(Ang) * Dist, P.Y + FMath::Sin(Ang) * Dist, 150.f);
						}
					}
				}
			}
		}

		// ---- B. roadside desert plants (clustered 1-3) ----------------------------------------------------------
		for (float At = Rng.FRandRange(0.f, 4.5f); At < Len; At += 4.5f * Rng.FRandRange(0.6f, 1.4f))
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				if (Rng.FRand() > 0.60f * PD) continue;
				FVector D;
				const float OffM = Hwm + 1.4f + FMath::Pow(Rng.FRand(), 1.35f) * 27.f;
				const FVector P = RS.PosAt(Stage, At + Rng.FRandRange(-2.f, 2.f), &D, Side * OffM);
				const int32 Idx = Pick(CumPlant);
				if (Place(GFH_Plants[Idx], PlantXf[Idx], P.X, P.Y, 170.f))
				{
					++NearPlants;
					if (Rng.FRand() < 0.34f)
					{
						const int32 Extra = Rng.RandRange(1, 2);
						for (int32 E = 0; E < Extra; ++E)
						{
							const int32 J = Pick(CumPlant);
							const float Ang = Rng.FRandRange(0.f, 6.2832f), Dist = Rng.FRandRange(110.f, 360.f);
							Place(GFH_Plants[J], PlantXf[J], P.X + FMath::Cos(Ang) * Dist, P.Y + FMath::Sin(Ang) * Dist, 170.f);
						}
					}
				}
			}
		}

		// ---- C. ground cover: small stones / leaves / succulents / flowers right on the shoulders ---------------
		for (float At = Rng.FRandRange(0.f, 2.4f); At < Len; At += 2.6f * Rng.FRandRange(0.6f, 1.5f))
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				if (Rng.FRand() > 0.42f * FMath::Max(RD, PD)) continue;
				FVector D;
				const float OffM = Hwm + 0.9f + FMath::Pow(Rng.FRand(), 1.3f) * 9.5f;
				const FVector P = RS.PosAt(Stage, At, &D, Side * OffM);
				const int32 Idx = Pick(CumClut);
				if (Place(GFH_Clutter[Idx], ClutXf[Idx], P.X, P.Y, 110.f)) ++Clutters;
			}
		}

		// ---- D. wide desert band: boulders, cliffs, big plants out to ~110 m (vistas / hillsides) --------------
		for (float At = Rng.FRandRange(0.f, 10.f); At < Len; At += 10.5f * Rng.FRandRange(0.65f, 1.4f))
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				if (Rng.FRand() > 0.62f) continue;
				FVector D;
				const float OffM = Hwm + 13.f + FMath::Pow(Rng.FRand(), 1.25f) * 100.f;
				const FVector P = RS.PosAt(Stage, At + Rng.FRandRange(-4.f, 4.f), &D, Side * OffM);
				const float Kind = Rng.FRand();
				bool bDone = false;
				if (Kind < 0.07f) // cliff outcrop (canyon / mountain / maze stages get more)
				{
					const bool bHill = (Stage == 2 || Stage == 6 || Stage == 7);
					if (bHill || Rng.FRand() < 0.45f)
					{
						const int32 CIdx = (Rng.FRand() < (bHill ? 0.72f : 0.9f)) ? 0 : 1;
						if (Place(GFH_Cliffs[CIdx], CliffXf[CIdx], P.X, P.Y, 600.f)) { ++CliffN; ++WideN; bDone = true; }
					}
				}
				if (!bDone && Kind < 0.56f)
				{
					const int32 Idx = Pick(CumRock);
					if (Place(GFH_Rocks[Idx], RockXf[Idx], P.X, P.Y, 240.f)) { ++NearRocks; ++WideN; bDone = true; }
				}
				if (!bDone)
				{
					const int32 Idx = Pick(CumPlant);
					if (Place(GFH_Plants[Idx], PlantXf[Idx], P.X, P.Y, 260.f)) { ++NearPlants; ++WideN; bDone = true; }
				}
			}
		}

		// ---- E. outpost item clusters: 2 camps per stage + small stacks at both stage gates ----------------------
		for (int32 Camp = 0; Camp < 2; ++Camp)
		{
			FVector D;
			const int32 Side = Rng.FRand() < 0.5f ? -1 : 1;
			const float At = Rng.FRandRange(Len * 0.12f, Len * 0.88f);
			const float OffM = Hwm + Rng.FRandRange(8.f, 17.f);
			const FVector P = RS.PosAt(Stage, At, &D, Side * OffM);
			const int32 Count = Rng.RandRange(2, 4);
			for (int32 I = 0; I < Count; ++I)
			{
				const int32 Idx = Pick(CumItem);
				const float Ang = Rng.FRandRange(0.f, 6.2832f), Dist = Rng.FRandRange(40.f, 190.f);
				if (Place(GFH_Items[Idx], ItemXf[Idx], P.X + FMath::Cos(Ang) * Dist, P.Y + FMath::Sin(Ang) * Dist, 300.f)) ++ItemN;
			}
		}
		for (int32 Gate = 0; Gate < 2; ++Gate)
		{
			FVector D;
			const int32 Side = Rng.FRand() < 0.5f ? -1 : 1;
			const float At = Gate == 0 ? Rng.FRandRange(3.f, 9.f) : Len - Rng.FRandRange(3.f, 9.f);
			const float OffM = Hwm + Rng.FRandRange(5.f, 10.f);
			const FVector P = RS.PosAt(Stage, At, &D, Side * OffM);
			const int32 Count = Rng.RandRange(1, 2);
			for (int32 I = 0; I < Count; ++I)
			{
				const int32 Idx = Pick(CumItem);
				const float Ang = Rng.FRandRange(0.f, 6.2832f), Dist = Rng.FRandRange(30.f, 130.f);
				if (Place(GFH_Items[Idx], ItemXf[Idx], P.X + FMath::Cos(Ang) * Dist, P.Y + FMath::Sin(Ang) * Dist, 380.f)) ++ItemN;
			}
		}
	}

	// ---- spawn HISM batches --------------------------------------------------------------------------------------
	int32 Comps = 0, Inst = 0, CompRocks = 0, CompPlants = 0, CompItems = 0, CompCliffs = 0;
	auto SpawnBucket = [&](const FFHScatterDef& Df, const TArray<FTransform>& Xf, bool bShadow)
	{
		if (Xf.Num() == 0) return;
		if (SpawnFHScatter(Df.Mesh, Xf, Df.TexCount, Df.bFoliage, Df.CullCm, bShadow)) { ++Comps; Inst += Xf.Num(); }
	};
	for (int32 I = 0; I < NRock; ++I) { CompRocks += RockXf[I].Num(); SpawnBucket(GFH_Rocks[I], RockXf[I], true); }
	for (int32 I = 0; I < NCliff; ++I) { CompCliffs += CliffXf[I].Num(); SpawnBucket(GFH_Cliffs[I], CliffXf[I], true); }
	for (int32 I = 0; I < NPlant; ++I) { CompPlants += PlantXf[I].Num(); SpawnBucket(GFH_Plants[I], PlantXf[I], true); }
	for (int32 I = 0; I < NClut; ++I) SpawnBucket(GFH_Clutter[I], ClutXf[I], false); // tiny ground cover: no shadow cost
	for (int32 I = 0; I < NItem; ++I) { CompItems += ItemXf[I].Num(); SpawnBucket(GFH_Items[I], ItemXf[I], true); }
	UE_LOG(LogTemp, Display, TEXT("[FR-FHSCATTER] HISM comps=%d instances=%d (rocks=%d cliffs=%d plants=%d clutter=%d items=%d) time=%.2fs"),
		Comps, Inst, CompRocks, CompCliffs, CompPlants, Clutters, CompItems, FPlatformTime::Seconds() - T0);
}
