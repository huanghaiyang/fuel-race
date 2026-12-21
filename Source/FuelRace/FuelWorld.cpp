#include "FuelWorld.h"
#include "FuelSandstorm.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Sound/SoundBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"

namespace FuelWorldLocal
{
	const FLinearColor OrangeNeon(1.f, 0.22f, 0.02f, 1.f);
	const FLinearColor SandRock(0.46f, 0.255f, 0.13f, 1.f);
	const FLinearColor RedRock(0.43f, 0.115f, 0.042f, 1.f);
	const FLinearColor DarkRock(0.05f, 0.055f, 0.065f, 1.f);
	const FLinearColor AlpineRock(0.09f, 0.105f, 0.13f, 1.f);
	const FLinearColor AlpineRockSnow(0.25f, 0.29f, 0.35f, 1.f);

	FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		S.ReplaceInline(TEXT("."), TEXT(""));
		return S;
	}

	float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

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

	// Samples the Sinai rally ribbon (Event 0, open route) by stage and metres travelled into that stage.
	struct FSinaiRouteSampler
	{
		const FTrackData* T = nullptr;
		int32 GateSample[FuelConst::SinaiStageCount + 1]; // sample index of the stage start / finish boundaries
		void Init()
		{
			T = &FFuelTracks::Get(0);
			GateSample[0] = T->ControlToSample.IsValidIndex(0) ? T->ControlToSample[0] : 0;
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
			{
				const int32 Ctrl = FFuelTracks::GateControl(0, K);
				GateSample[K + 1] = T->ControlToSample.IsValidIndex(Ctrl) ? T->ControlToSample[Ctrl] : T->Samples.Num() - 1;
			}
		}
		float StageStartDist(int32 Stage) const { return T->SampleDistances[GateSample[FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)]]; }
		float StageLen(int32 Stage) const
		{
			const int32 K = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
			return T->SampleDistances[GateSample[K + 1]] - T->SampleDistances[GateSample[K]];
		}
		// World cm on the centreline (or LateralM to the right) at AtM metres into Stage; snaps Z to the carved terrain.
		FVector PosAt(int32 Stage, float AtM, FVector* OutDir = nullptr, float LateralM = 0.f) const
		{
			const int32 K = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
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
	};

	// A single plan-view collision circle derived from a rock mesh's terrain-clipped vertex footprint (mesh-local cm).
	struct FFootCircle { float X = 0.f; float Y = 0.f; float R = 0.f; };

	// Plan-view footprint of ONE rock instance: the mesh vertices are binned into a grid and clipped to the band
	// [terrain + 30 cm, terrain + 420 cm] (terrain = carved Sinai mesh height), so the buried lower half of canyon-rim
	// slabs (seated ~13 m deep) never produces colliders. Occupied cells are grouped into <= MaxC compact circles.
	void RockFootprintCircles(const FTransform& T, const FBoxSphereBounds& LB, const FPositionVertexBuffer* PB, int32 MaxC, TArray<FFootCircle>& Out)
	{
		Out.Reset();
		if (!PB || !PB->GetVertexData()) return;
		const uint32 NV = PB->GetNumVertices();
		if (NV == 0) return;
		const float HalfX = FMath::Max(LB.BoxExtent.X, 50.f), HalfY = FMath::Max(LB.BoxExtent.Y, 50.f);
		const FVector Origin = LB.Origin;
		const float Cell = FMath::Max(25.f, FMath::Max(HalfX, HalfY) / 16.f);
		const int32 NX = FMath::Clamp(FMath::CeilToInt(2.f * HalfX / Cell), 4, 48);
		const int32 NY = FMath::Clamp(FMath::CeilToInt(2.f * HalfY / Cell), 4, 48);
		const float CellX = 2.f * HalfX / NX, CellY = 2.f * HalfY / NY;
		TArray<float> CellH; CellH.SetNumUninitialized(NX * NY);
		for (int32 IY = 0; IY < NY; ++IY)
		{
			for (int32 IX = 0; IX < NX; ++IX)
			{
				const FVector W = T.TransformPosition(FVector(Origin.X - HalfX + (IX + 0.5f) * CellX, Origin.Y - HalfY + (IY + 0.5f) * CellY, Origin.Z));
				CellH[IY * NX + IX] = FFuelTerrain::SinaiMeshHeightCm(W.X, W.Y);
			}
		}
		TArray<uint8> Occ; Occ.SetNumZeroed(NX * NY);
		for (uint32 V = 0; V < NV; ++V)
		{
			const FVector3f P = PB->VertexPosition(V);
			const int32 IX = FMath::Clamp(FMath::FloorToInt((P.X - Origin.X + HalfX) / (2.f * HalfX) * NX), 0, NX - 1);
			const int32 IY = FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y + HalfY) / (2.f * HalfY) * NY), 0, NY - 1);
			if (Occ[IY * NX + IX]) continue;
			const FVector W = T.TransformPosition(FVector(P.X, P.Y, P.Z));
			const float H = CellH[IY * NX + IX];
			if (W.Z > H + 30.f && W.Z < H + 420.f) Occ[IY * NX + IX] = 1;
		}
		// Connected components (4-neighbour) of occupied cells.
		TArray<int32> Comp; Comp.Init(-1, NX * NY);
		TArray<TArray<int32>> Cells;
		for (int32 I = 0; I < NX * NY; ++I)
		{
			if (!Occ[I] || Comp[I] >= 0) continue;
			const int32 CI = Cells.AddDefaulted();
			Comp[I] = CI;
			TArray<int32> Stack; Stack.Add(I);
			while (Stack.Num())
			{
				const int32 C = Stack.Pop(EAllowShrinking::No);
				Cells[CI].Add(C);
				const int32 CX = C % NX, CY = C / NX;
				for (int32 K = 0; K < 4; ++K)
				{
					const int32 X2 = CX + (K == 0 ? 1 : (K == 1 ? -1 : 0));
					const int32 Y2 = CY + (K == 2 ? 1 : (K == 3 ? -1 : 0));
					if (X2 < 0 || Y2 < 0 || X2 >= NX || Y2 >= NY) continue;
					const int32 I2 = Y2 * NX + X2;
					if (Occ[I2] && Comp[I2] < 0) { Comp[I2] = CI; Stack.Add(I2); }
				}
			}
		}
		auto BoundsOf = [NX](const TArray<int32>& CL, float& MinX, float& MaxX, float& MinY, float& MaxY)
		{
			MinX = MinY = 1e9f; MaxX = MaxY = -1e9f;
			for (int32 C : CL)
			{
				const float X = (C % NX) + 0.5f, Y = (C / NX) + 0.5f;
				MinX = FMath::Min(MinX, X); MaxX = FMath::Max(MaxX, X); MinY = FMath::Min(MinY, Y); MaxY = FMath::Max(MaxY, Y);
			}
		};
		const int32 MaxCClamp = FMath::Max(1, MaxC);
		for (const TArray<int32>& CC : Cells)
		{
			TArray<TArray<int32>> Clusters; Clusters.Add(CC);
			while (Clusters.Num() < MaxCClamp)
			{
				int32 Pick = -1; float BestR = -1.f;
				for (int32 Q = 0; Q < Clusters.Num(); ++Q)
				{
					if (Clusters[Q].Num() < 4) continue;
					float MinX, MaxX, MinY, MaxY; BoundsOf(Clusters[Q], MinX, MaxX, MinY, MaxY);
					const float R = FMath::Max(MaxX - MinX, MaxY - MinY);
					if (R > BestR) { BestR = R; Pick = Q; }
				}
				if (Pick < 0 || BestR < 1.5f) break;
				TArray<int32> CL = Clusters[Pick];
				Clusters.RemoveAtSwap(Pick);
				float MinX, MaxX, MinY, MaxY; BoundsOf(CL, MinX, MaxX, MinY, MaxY);
				const bool bSplitX = (MaxX - MinX) >= (MaxY - MinY);
				const float Mid = bSplitX ? (MinX + MaxX) * 0.5f : (MinY + MaxY) * 0.5f;
				TArray<int32> A, B;
				for (int32 C : CL)
				{
					const float V = bSplitX ? (C % NX) + 0.5f : (C / NX) + 0.5f;
					(V < Mid ? A : B).Add(C);
				}
				if (A.Num() == 0 || B.Num() == 0) { Clusters.Add(CL); break; }
				Clusters.Add(MoveTemp(A)); Clusters.Add(MoveTemp(B));
			}
			for (const TArray<int32>& CL : Clusters)
			{
				float SX = 0.f, SY = 0.f;
				for (int32 C : CL) { SX += (C % NX) + 0.5f; SY += (C / NX) + 0.5f; }
				SX /= CL.Num(); SY /= CL.Num();
				float R = 0.f;
				for (int32 C : CL)
				{
					const float DX = (C % NX) + 0.5f - SX, DY = (C / NX) + 0.5f - SY;
					R = FMath::Max(R, FMath::Sqrt(DX * DX + DY * DY));
				}
				FFootCircle F;
				F.X = Origin.X - HalfX + SX * CellX;
				F.Y = Origin.Y - HalfY + SY * CellY;
				F.R = (R + 0.55f) * FMath::Max(CellX, CellY);
				Out.Add(F);
			}
		}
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

AFuelWorld::AFuelWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	TerrainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TerrainMesh"));
	TerrainMesh->SetupAttachment(SceneRoot);
	TerrainMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TerrainMesh->SetMobility(EComponentMobility::Movable);
	TerrainMesh->bUseAsyncCooking = false;

	const TCHAR* RibbonNames[3] = { TEXT("RouteRibbon0"), TEXT("RouteRibbon1"), TEXT("RouteRibbon2") };
	for (int32 I = 0; I < 3; ++I)
	{
		UProceduralMeshComponent* R = CreateDefaultSubobject<UProceduralMeshComponent>(RibbonNames[I]);
		R->SetupAttachment(SceneRoot);
		R->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		R->SetMobility(EComponentMobility::Movable);
		RouteMeshes.Add(R);
	}

	SinaiTerrainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiTerrainMesh"));
	SinaiTerrainMesh->SetupAttachment(SceneRoot);
	SinaiTerrainMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SinaiTerrainMesh->SetMobility(EComponentMobility::Movable);
	SinaiTerrainMesh->bUseAsyncCooking = false;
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
	SinaiSeaMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiSeaMesh"));
	SinaiSeaMesh->SetupAttachment(SceneRoot);
	SinaiSeaMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SinaiSeaMesh->SetMobility(EComponentMobility::Movable);
	SinaiSeaMesh->SetCastShadow(false);
	SinaiSeaMesh->bUseAsyncCooking = false;
	SinaiOverlayMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiOverlayMesh"));
	SinaiOverlayMesh->SetupAttachment(SceneRoot);
	SinaiOverlayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SinaiOverlayMesh->SetMobility(EComponentMobility::Movable);
	SinaiOverlayMesh->bUseAsyncCooking = false;

	SunLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunLight"));
	SunLight->SetupAttachment(SceneRoot);
	SunLight->SetMobility(EComponentMobility::Movable);
	SunLight->SetRelativeRotation(FRotator(-21.f, -58.f, 0.f));
	SunLight->SetIntensity(8.5f);
	SunLight->SetAtmosphereSunLight(true);
	SunLight->SetCastShadows(true);

	SkyAtmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphere"));
	SkyAtmosphere->SetupAttachment(SceneRoot);

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(SceneRoot);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	SkyLight->SetIntensity(1.25f);

	HeightFog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("HeightFog"));
	HeightFog->SetupAttachment(SceneRoot);
	HeightFog->SetMobility(EComponentMobility::Movable);
	HeightFog->SetFogDensity(0.011f);
	HeightFog->SetFogHeightFalloff(0.16f);
	HeightFog->SetFogMaxOpacity(0.98f);
	HeightFog->SetStartDistance(1200.f);
	HeightFog->SetFogCutoffDistance(0.f);
	HeightFog->SetVolumetricFog(true);
	HeightFog->SetVolumetricFogScatteringDistribution(0.35f);
	HeightFog->SetVolumetricFogExtinctionScale(1.2f);
	HeightFog->SetVolumetricFogDistance(12000.f);

	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->bUnbound = true;

	GatePylonL = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GatePylonL"));
	GatePylonL->SetupAttachment(SceneRoot);
	GatePylonL->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GatePylonL->SetMobility(EComponentMobility::Movable);
	GatePylonR = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GatePylonR"));
	GatePylonR->SetupAttachment(SceneRoot);
	GatePylonR->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GatePylonR->SetMobility(EComponentMobility::Movable);
}

void AFuelWorld::BeginPlay()
{
	Super::BeginPlay();
	BuildWorld();
}

FVector AFuelWorld::GetCachePosition(int32 Index) const
{
	return CachePositions.IsValidIndex(Index) ? CachePositions[Index] : FVector::ZeroVector;
}

void AFuelWorld::BuildWorld()
{
	if (bWeatherBuilt) return;
	FFuelTracks::EnsureInit();

	ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	ThunderSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Thunder.SFX_Thunder"));

	BuildTerrain();
	BuildSinaiTerrain();
	BuildSinaiSea();
	for (int32 I = 0; I < FFuelEvents::Count() && I < RouteMeshes.Num(); ++I) BuildRouteRibbon(I);
	BuildSinaiOverlays();
	BuildLighting();
	BuildProps();
	BuildSinaiProps();
	BuildSinaiDevGrid();
	BuildCaches();
	BuildScatter();
	BuildWeatherFX();
	BuildPuffPools();
	Sandstorm = NewObject<UFuelSandstormComponent>(this, TEXT("SandstormEngine"));
	AddInstanceComponent(Sandstorm);
	Sandstorm->RegisterComponent();
	Sandstorm->Build(this);
	SetWeather(EFuelWeather::Clear, true);
	ShowRoute(-1);
	SetCachesVisible(false);
	bWeatherBuilt = true;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] World built: %d terrain cells, %d props, %d scatter comps, %d caches, %d colliders (%d knockable props)."), FuelConst::TerrainCells, PropComponents.Num(), ScatterISMs.Num(), CacheComponents.Num(), Colliders.Num(), Knockables.Num());
	// Optional machine-readable diagnostics file for packaged (log-less) builds: `-AutoDiag=<absolute path>`.
	FString DiagPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("AutoDiag="), DiagPath) && !DiagPath.IsEmpty())
	{
		const FString Text = FString::Printf(
			TEXT("colliders=%d knockables=%d rockMeshes=%d rockInstances=%d rockVerts=%d rockNoCpuData=%d rockCircles=%d\n"),
			Colliders.Num(), Knockables.Num(), DiagRockMeshes, DiagRockInstances, DiagRockVerts, DiagRockNoCpuData, DiagRockCircles);
		FFileHelper::SaveStringToFile(Text, *FPaths::ConvertRelativePathToFull(DiagPath));
	}
}

void AFuelWorld::BuildTerrain()
{
	using namespace FuelWorldLocal;
	UProceduralMeshComponent* P = TerrainMesh;
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Terrain.M_Terrain"));
	if (TerrainMat) P->SetMaterial(0, TerrainMat);

	const int32 Cells = FuelConst::TerrainCells;
	const int32 V = Cells + 1;
	const float Half = FuelConst::WorldHalfCm;
	const float Step = (Half * 2.f) / static_cast<float>(Cells);
	TArray<float> Zs;
	Zs.SetNumZeroed(V * V);
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<int32> Tris;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(V * V); Normals.Reserve(V * V); Colors.Reserve(V * V); UVs.Reserve(V * V);
	Tris.Reserve(Cells * Cells * 6);

	for (int32 IY = 0; IY < V; ++IY)
	{
		for (int32 IX = 0; IX < V; ++IX)
		{
			const float X = -Half + IX * Step;
			const float Y = -Half + IY * Step;
			const float Z = FFuelTerrain::HeightCm(X, Y);
			const int32 Idx = IY * V + IX;
			Zs[Idx] = Z;
			Verts.Add(FVector(X, Y, Z));
			UVs.Add(FVector2D(X / 800.f, Y / 800.f));
			Colors.Add(FFuelTerrain::ColorAt(X, Y));
		}
	}
	for (int32 IY = 0; IY < V; ++IY)
	{
		for (int32 IX = 0; IX < V; ++IX)
		{
			const int32 IXL = FMath::Max(IX - 1, 0), IXR = FMath::Min(IX + 1, V - 1);
			const int32 IYD = FMath::Max(IY - 1, 0), IYU = FMath::Min(IY + 1, V - 1);
			const float DZx = (Zs[IY * V + IXR] - Zs[IY * V + IXL]) / (Step * (IXR - IXL));
			const float DZy = (Zs[IYU * V + IX] - Zs[IYD * V + IX]) / (Step * (IYU - IYD));
			Normals.Add(FVector(-DZx, -DZy, 1.f).GetSafeNormal());
		}
	}
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const int32 A = IY * V + IX;
			const int32 B = A + 1;
			const int32 C = A + V;
			const int32 D = C + 1;
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	P->ClearAllMeshSections();
	P->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (TerrainMat) P->SetMaterial(0, TerrainMat);
}

void AFuelWorld::BuildRouteRibbon(int32 EventIdx)
{
	if (!RouteMeshes.IsValidIndex(EventIdx)) return;
	if (EventIdx == 0 && FFuelTracks::IsOpen(0)) { BuildSinaiRoad(); return; }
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
		const float ZL = FFuelTerrain::HeightCm(Lft.X, Lft.Y) + 15.f + EventIdx * 5.f;
		const float ZR = FFuelTerrain::HeightCm(Rgt.X, Rgt.Y) + 15.f + EventIdx * 5.f;
		Verts.Add(FVector(Lft.X, Lft.Y, ZL));
		Verts.Add(FVector(Rgt.X, Rgt.Y, ZR));
		Normals.Add(FFuelTerrain::NormalAt(Lft.X, Lft.Y));
		Normals.Add(FFuelTerrain::NormalAt(Rgt.X, Rgt.Y));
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
		Tris.Add(B); Tris.Add(D); Tris.Add(C);
	}
	UProceduralMeshComponent* M = RouteMeshes[EventIdx];
	M->ClearAllMeshSections();
	M->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Track.M_Track"));
	if (Mat)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, this);
		const FLinearColor Tints[3] = { FLinearColor(0.82f, 0.64f, 0.42f), FLinearColor(0.31f, 0.31f, 0.30f), FLinearColor(0.78f, 0.85f, 0.95f) };
		MID->SetVectorParameterValue(TEXT("Tint"), Tints[FMath::Clamp(EventIdx, 0, 2)]);
		M->SetMaterial(0, MID);
		RouteMIDs.Add(MID);
	}
}

// =================================================================================================
// Sinai desert rally map (Event 0): terrain, Red Sea, 10-stage road ribbon and ground overlays.
// =================================================================================================

FVector AFuelWorld::SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir) const
{
	FuelWorldLocal::FSinaiRouteSampler RS;
	RS.Init();
	const int32 K = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
	return RS.PosAt(K, RS.StageLen(K) * FMath::Clamp(Fraction, 0.f, 1.f), OutDir);
}

float AFuelWorld::SinaiStageLengthM(int32 Stage) const
{
	FuelWorldLocal::FSinaiRouteSampler RS;
	RS.Init();
	const int32 K = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
	return RS.StageLen(K);
}

void AFuelWorld::BuildSinaiTerrain()
{
	using namespace FuelWorldLocal;
	UProceduralMeshComponent* P = SinaiTerrainMesh;
	// Sinai terrain uses its own vertex-colour x neutral sand-grain material (the PR M_Terrain detail is cracked
	// mud, which made every Sinai lowland read as a wadi).
	UMaterialInterface* TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiTerrain.M_SinaiTerrain"));
	const int32 Cells = FuelConst::SinaiTerrainCells;
	const int32 V = Cells + 1;
	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float Step = (Half * 2.f) / static_cast<float>(Cells);
	TArray<float> Zs;
	Zs.SetNumZeroed(V * V);
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<int32> Tris;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(V * V); Normals.Reserve(V * V); Colors.Reserve(V * V); UVs.Reserve(V * V);
	Tris.Reserve(Cells * Cells * 6);
	for (int32 IY = 0; IY < V; ++IY)
	{
		for (int32 IX = 0; IX < V; ++IX)
		{
			const float X = OX - Half + IX * Step;
			const float Y = -Half + IY * Step;
			const float Z = FFuelTerrain::HeightCm(X, Y);
			Zs[IY * V + IX] = Z;
			Verts.Add(FVector(X, Y, Z));
			UVs.Add(FVector2D(X / 2200.f, Y / 2200.f)); // world-planar 22 m seamless grain tiles (4K T_Sinai_Grain -> 186 px/m); larger tile + periodic texture hides repetition
			Colors.Add(FFuelTerrain::ColorAt(X, Y));
		}
	}
	for (int32 IY = 0; IY < V; ++IY)
	{
		for (int32 IX = 0; IX < V; ++IX)
		{
			const int32 IXL = FMath::Max(IX - 1, 0), IXR = FMath::Min(IX + 1, V - 1);
			const int32 IYD = FMath::Max(IY - 1, 0), IYU = FMath::Min(IY + 1, V - 1);
			const float DZx = (Zs[IY * V + IXR] - Zs[IY * V + IXL]) / (Step * (IXR - IXL));
			const float DZy = (Zs[IYU * V + IX] - Zs[IYD * V + IX]) / (Step * (IYU - IYD));
			Normals.Add(FVector(-DZx, -DZy, 1.f).GetSafeNormal());
		}
	}
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const int32 A = IY * V + IX;
			const int32 B = A + 1;
			const int32 C = A + V;
			const int32 D = C + 1;
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	// 4x4 chunks: each gets its own bounds so the GPU/CPU frustum culling drops everything behind / beside the camera
	// and the shadow pass only rasterises the chunks that can contribute. Replaces the single 1M-vertex section.
	for (UProceduralMeshComponent* Chunk : SinaiTerrainChunks) { if (Chunk) Chunk->DestroyComponent(); }
	SinaiTerrainChunks.Reset();
	P->ClearAllMeshSections();
	const int32 CPS = 4;
	const int32 ChunkCells = Cells / CPS;
	const int32 CV = ChunkCells + 1;
	const int32 ChunkVerts = CV * CV;
	for (int32 CY = 0; CY < CPS; ++CY)
	{
		for (int32 CX = 0; CX < CPS; ++CX)
		{
			TArray<FVector> CVerts; TArray<FVector> CNormals; TArray<int32> CTris; TArray<FVector2D> CUVs; TArray<FLinearColor> CColors; TArray<FProcMeshTangent> CTangents;
			CVerts.Reserve(ChunkVerts); CNormals.Reserve(ChunkVerts); CUVs.Reserve(ChunkVerts); CColors.Reserve(ChunkVerts);
			CTris.Reserve(ChunkCells * ChunkCells * 6);
			const int32 X0 = CX * ChunkCells, Y0 = CY * ChunkCells;
			for (int32 LY = 0; LY < CV; ++LY)
			{
				for (int32 LX = 0; LX < CV; ++LX)
				{
					const int32 GI = (Y0 + LY) * V + (X0 + LX);
					CVerts.Add(Verts[GI]);
					CNormals.Add(Normals[GI]);
					CUVs.Add(UVs[GI]);
					CColors.Add(Colors[GI]);
				}
			}
			for (int32 LY = 0; LY < ChunkCells; ++LY)
			{
				for (int32 LX = 0; LX < ChunkCells; ++LX)
				{
					const int32 A = LY * CV + LX, B = A + 1, C = A + CV, Dc = C + 1;
					CTris.Add(A); CTris.Add(C); CTris.Add(B);
					CTris.Add(B); CTris.Add(C); CTris.Add(Dc);
				}
			}
			UProceduralMeshComponent* ChunkComp = NewObject<UProceduralMeshComponent>(this, NAME_None);
			AddInstanceComponent(ChunkComp);
			ChunkComp->SetupAttachment(SceneRoot);
			ChunkComp->RegisterComponent();
			ChunkComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ChunkComp->SetMobility(EComponentMobility::Movable);
			ChunkComp->bUseAsyncCooking = false;
			ChunkComp->CreateMeshSection_LinearColor(0, CVerts, CTris, CNormals, CUVs, CColors, CTangents, false, false);
			ChunkComp->SetMaterial(0, TerrainMat);
			SinaiTerrainChunks.Add(ChunkComp);
		}
	}
	(void)TerrainMat;
}

void AFuelWorld::BuildSinaiSea()
{
	using namespace FuelWorldLocal;
	UProceduralMeshComponent* P = SinaiSeaMesh;
	if (!SeaMaster) SeaMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Sea.M_Sea"));
	const float OX = FuelConst::SinaiOriginXCm;
	const float HalfM = FuelConst::SinaiHalfCm * 0.01f;
	const int32 Cells = 64;
	const float StepCm = (HalfM * 2.f * 100.f) / static_cast<float>(Cells);
	const FLinearColor Deep(0.012f, 0.11f, 0.26f, 1.f);
	const FLinearColor Shallow(0.045f, 0.60f, 0.56f, 1.f);
	const FLinearColor Foam(0.82f, 0.90f, 0.90f, 1.f);
	auto SeaColor = [&](float LXm, float LYm) -> FLinearColor
	{
		const float CoastD = (LXm + LYm) * 0.70710678f;
		const float Shal = FMath::Clamp(1.f - SS(-640.f, 0.f, CoastD), 0.f, 1.f);
		FLinearColor C = FMath::Lerp(Deep, Shallow, FMath::Pow(Shal, 1.5f));
		const float F = SS(-30.f, -5.f, CoastD) * (1.f - SS(5.f, 30.f, CoastD));
		return FMath::Lerp(C, Foam, F * 0.72f);
	};
	TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
	// Inner grid over the playable square: only cells touching the sea side are emitted.
	TMap<int32, int32> VM;
	auto VertIdx = [&](int32 IX, int32 IY) -> int32
	{
		const int32 Key = IY * (Cells + 1) + IX;
		if (int32* Found = VM.Find(Key)) return *Found;
		const float LXM = -HalfM + IX * StepCm * 0.01f;
		const float LYM = -HalfM + IY * StepCm * 0.01f;
		const int32 Idx = Verts.Num();
		Verts.Add(FVector(OX + LXM * 100.f, LYM * 100.f, 0.f));
		Normals.Add(FVector::UpVector);
		UVs.Add(FVector2D(LXM / 500.f, LYM / 500.f));
		Colors.Add(SeaColor(LXM, LYM));
		VM.Add(Key, Idx);
		return Idx;
	};
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const float LX0 = -HalfM + IX * StepCm * 0.01f, LY0 = -HalfM + IY * StepCm * 0.01f;
			const float LX1 = LX0 + StepCm * 0.01f, LY1 = LY0 + StepCm * 0.01f;
			const float MinCoast = (LX0 + LY0) * 0.70710678f; // smallest corner (south-west)
			const float MaxCoast = (LX1 + LY1) * 0.70710678f;
			if (MinCoast > 35.f) continue;  // fully inland cell
			const int32 A = VertIdx(IX, IY), B = VertIdx(IX + 1, IY), C = VertIdx(IX, IY + 1), D = VertIdx(IX + 1, IY + 1);
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	// Outer deep-water ring so the sea runs all the way to the horizon.
	{
		const float OutM = 14000.f;
		auto AddQuad = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Col)
		{
			const int32 A = Verts.Num();
			Verts.Add(FVector(X0, Y0, 0.f)); Verts.Add(FVector(X1, Y0, 0.f)); Verts.Add(FVector(X0, Y1, 0.f)); Verts.Add(FVector(X1, Y1, 0.f));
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
	P->ClearAllMeshSections();
	P->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
	if (SeaMaster)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SeaMaster, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f, 1.f));
		P->SetMaterial(0, MID);
	}
}

void AFuelWorld::BuildSinaiRoad()
{
	using namespace FuelWorldLocal;
	if (!RouteMeshes.IsValidIndex(0)) return;
	UProceduralMeshComponent* M = RouteMeshes[0];
	if (!RoadMaster) RoadMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiRoad.M_SinaiRoad"));
	const FTrackData& T = FFuelTracks::Get(0);
	FSinaiRouteSampler RS; RS.Init();
	M->ClearAllMeshSections();
	InitTireTrackMesh();
	for (int32 Stage = 0; Stage < FuelConst::SinaiStageCount; ++Stage)
	{
		const int32 S0 = RS.GateSample[Stage], S1 = RS.GateSample[Stage + 1];
		if (S1 <= S0) continue;
		const float HalfW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage);
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		const float ShoulderCm = 190.f;
		const int32 Cols = 5;
		const float Offs[5] = { -HalfW - ShoulderCm, -HalfW, 0.f, HalfW, HalfW + ShoulderCm };
		const float VCoord[5] = { -0.17f, 0.f, 0.5f, 1.f, 1.17f };
		const int32 Count = S1 - S0 + 1;
		Verts.Reserve(Count * Cols); Normals.Reserve(Count * Cols); UVs.Reserve(Count * Cols); Colors.Reserve(Count * Cols);
		for (int32 I = S0; I <= S1; ++I)
		{
			const FVector& P = T.Samples[I];
			const FVector& D = T.SampleDirs[I];
			const FVector R(-D.Y, D.X, 0.f);
			const float U = T.SampleDistances[I] / 24.f;
			for (int32 J = 0; J < Cols; ++J)
			{
				const FVector Q = P + R * Offs[J];
				// Glue the ribbon to the *rendered* terrain triangles (not the analytic surface) and float it a few
				// centimetres clear so the coarse 8.9 m terrain mesh can never poke through the road.
				const float BaseZ = FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y);
				const bool bShoulder = (J == 0 || J == Cols - 1);
				// Road keeps a slight crown; the 1.9 m shoulder columns tuck down to the ground and blend to local sand.
				const float Z = BaseZ + (bShoulder ? 0.4f : 1.2f + (J == 2 ? 1.8f : 0.f));
				Verts.Add(FVector(Q.X, Q.Y, Z));
				Normals.Add(J == 2 ? FVector::UpVector : FFuelTerrain::NormalAt(Q.X, Q.Y));
				UVs.Add(FVector2D(U, VCoord[J]));
				Colors.Add(bShoulder ? FFuelTerrain::ColorAt(Q.X, Q.Y) : FLinearColor::White);
			}
		}
		for (int32 I = 0; I < Count - 1; ++I)
		{
			for (int32 J = 0; J < Cols - 1; ++J)
			{
				const int32 A = I * Cols + J, B = A + 1, C = (I + 1) * Cols + J, Dd = C + 1;
				Tris.Add(A); Tris.Add(B); Tris.Add(C);
				Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
			}
		}
		M->CreateMeshSection_LinearColor(Stage, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		if (RoadMaster)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RoadMaster, this);
			const FString TexName = FString::Printf(TEXT("T_Sinai_RoadSS%d"), Stage + 1);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName)))
			{
				MID->SetTextureParameterValue(TEXT("Tex"), Tex);
			}
			// Optional per-stage relief map (T_Sinai_RoadSS2_N .. SS9_N); asphalt stages keep the flat normal.
			const FString NrmName = TexName + TEXT("_N");
			UTexture* Nrm = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *NrmName, *NrmName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Nrm) Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_Sinai_Flat_N.T_Sinai_Flat_N"));
			if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
			MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
			M->SetMaterial(Stage, MID);
			RouteMIDs.Add(MID);
		}
	}
}

void AFuelWorld::InitTireTrackMesh()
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

void AFuelWorld::ClearTireTracks()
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
void AFuelWorld::UpdateTireTracks(float Dt)
{
	if (!bTireTrackReady || !TireTrackMesh || ActiveRouteView != 0) return;
	const int32 Cap = 512;
	const int32 VertsPerSlot = 16;
	bool bWrote = false;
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
			const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
			if (Dcm > Hw + 60.f) continue; // off the road ribbon (open sand): nothing to stamp
			const FVector Dir = Delta / Len;
			const FVector Perp(-Dir.Y, Dir.X, 0.f);
			const float HalfTrack = 11.5f;
			FVector V0 = A - Perp * HalfTrack, V1 = A + Perp * HalfTrack, V2 = Cur - Perp * HalfTrack, V3 = Cur + Perp * HalfTrack;
			V0.Z = FFuelTerrain::SinaiMeshHeightCm(V0.X, V0.Y) + 4.6f;
			V1.Z = FFuelTerrain::SinaiMeshHeightCm(V1.X, V1.Y) + 4.6f;
			V2.Z = FFuelTerrain::SinaiMeshHeightCm(V2.X, V2.Y) + 4.6f;
			V3.Z = FFuelTerrain::SinaiMeshHeightCm(V3.X, V3.Y) + 4.6f;
			const int32 Base = TireTrackHead * VertsPerSlot + W * 4;
			TireTrackVerts[Base] = V0; TireTrackVerts[Base + 1] = V1; TireTrackVerts[Base + 2] = V2; TireTrackVerts[Base + 3] = V3;
			TireTrackUVs[Base] = FVector2D(0.f, 0.f); TireTrackUVs[Base + 1] = FVector2D(1.f, 0.f);
			TireTrackUVs[Base + 2] = FVector2D(0.f, 1.f); TireTrackUVs[Base + 3] = FVector2D(1.f, 1.f);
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

UMaterialInstanceDynamic* AFuelWorld::MakeSinaiSurfaceMID(UMaterialInterface* Master, const TCHAR* TexName, const TCHAR* CacheKey, float UVScale)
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
	if (Nrm) MID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
	MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
	MID->SetScalarParameterValue(TEXT("UVScale"), UVScale); // tiles Poly Haven photo textures denser on box-mapped rocks
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	return MID;
}

void AFuelWorld::BuildSinaiOverlays()
{
	using namespace FuelWorldLocal;
	if (!SinaiOverlayMesh) return;
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	const FTrackData& T = FFuelTracks::Get(0);
	FSinaiRouteSampler RS; RS.Init();
	SinaiOverlayMesh->ClearAllMeshSections();

	int32 Section = 0;
	// Tiling ground sheets flanking the stage road (left + right strips): the inner column sits 25 cm outside
	// the road edge, 6 cm above the asphalt so the road ribbon stays clean and visible; the outer column sinks
	// under the soil. Every vertex rides the rendered terrain mesh so each sheet follows the visible triangles.
	auto AddStrips = [&](int32 Stage, float HalfWidthM, float TileM, const TCHAR* TexName)
	{
		const int32 S0 = RS.GateSample[Stage], S1 = RS.GateSample[Stage + 1];
		if (S1 <= S0) return;
		const float RoadHalfM = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		const float InnerM = RoadHalfM + 0.25f;
		if (HalfWidthM <= InnerM + 6.f) return;
		const float D0 = T.SampleDistances[S0];
		const float Cols[3] = { InnerM, FMath::Lerp(InnerM, HalfWidthM, 0.45f), HalfWidthM };
		const float ZOff[3] = { 6.f, 2.5f, -55.f };
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
			const int32 Count = S1 - S0 + 1;
			Verts.Reserve(Count * 3); Normals.Reserve(Count * 3); UVs.Reserve(Count * 3); Colors.Reserve(Count * 3);
			for (int32 I = S0; I <= S1; ++I)
			{
				const FVector& P = T.Samples[I];
				const FVector& D = T.SampleDirs[I];
				const FVector R(-D.Y, D.X, 0.f);
				const float U = (T.SampleDistances[I] - D0) / TileM;
				for (int32 J = 0; J < 3; ++J)
				{
					const float OffM = Side * Cols[J];
					const FVector Q = P + R * (OffM * 100.f);
					// Ride the rendered terrain but never climb the map-edge rim / interior massifs: wide sheets on tight
					// hairpins used to reach those walls and stretch into a huge curtain, so clamp to the road datum.
					const float Zv = FMath::Clamp(FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y) + ZOff[J], P.Z - 1000.f, P.Z + 1600.f);
					Verts.Add(FVector(Q.X, Q.Y, Zv));
					Normals.Add(FFuelTerrain::NormalAt(Q.X, Q.Y));
					UVs.Add(FVector2D(U, OffM / TileM));
					Colors.Add(FLinearColor::White);
				}
			}
			for (int32 I = 0; I < Count - 1; ++I)
			{
				for (int32 J = 0; J < 2; ++J)
				{
					const int32 A = I * 3 + J, B = A + 1, C = (I + 1) * 3 + J, Dd = C + 1;
					if (Side > 0)
					{
						Tris.Add(A); Tris.Add(B); Tris.Add(C);
						Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
					}
					else
					{
						Tris.Add(A); Tris.Add(C); Tris.Add(B);
						Tris.Add(B); Tris.Add(C); Tris.Add(Dd);
					}
				}
			}
			SinaiOverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
			const FString Key = FString::Printf(TEXT("ovr|%s"), TexName);
			if (UMaterialInstanceDynamic* MID = MakeSinaiSurfaceMID(GroundMaster, TexName, *Key))
			{
				// The wind-rippled aerial sand photo is far paler/creamier than the Sinai vertex-coloured dunes;
				// tint it down to the dune palette so the flanking sheet melts into the ground instead of reading as a pale mat.
				if (FCString::Stricmp(TexName, TEXT("T_PH_DuneSand")) == 0)
					MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.80f, 0.68f, 0.52f));
				SinaiOverlayMesh->SetMaterial(Section, MID);
			}
			++Section;
		}
	};

	// Poly Haven CC0 photo textures (cracked mud, salt crust, crushed rock, brick pavers, wind-rippled dune sand,
	// gravelly beach, red canyon floor) tile in real-world metres (see Tools/build_ph_textures.py for the coverage).
	// SS3 canyon floor, SS2 dune highway, SS4 shoreline, SS5 wadi mud, SS6 salt pan, SS8 maze dunes, SS9 gravel, SS10 paving.
	// v6 (4K textures): every photo layer is 4096^2 now, so the tiling distances were pulled in to ~170-1100 px/m.
	AddStrips(2, 15.f, 4.6f, TEXT("T_PH_CanyonFloor"));
	AddStrips(1, 74.f, 46.f, TEXT("T_PH_DuneSand"));
	AddStrips(3, 70.f, 24.f, TEXT("T_PH_CoastSand"));
	AddStrips(4, 36.f, 5.0f, TEXT("T_Sinai_WadiMud"));
	AddStrips(5, 74.f, 6.0f, TEXT("T_Sinai_SaltPan"));
	AddStrips(7, 74.f, 46.f, TEXT("T_PH_DuneSand"));
	AddStrips(8, 62.f, 5.0f, TEXT("T_Sinai_GravelField"));
	AddStrips(9, 46.f, 4.0f, TEXT("T_Sinai_CityPaving"));

	// SS1 start apron: a paved grid pad under the start grid so the highway prologue launches from asphalt.
	{
		const FVector C = RS.PosAt(0, 46.f);
		FVector D = FVector::ForwardVector;
		RS.PosAt(0, 46.f, &D);
		const FVector R(-D.Y, D.X, 0.f);
		const float HL = 64.f, HW = 24.f, TileM = 4.0f; // 4K brick pavers tiled every 4 m (~1024 px/m) so the apron reads as real paving
		const int32 NX = 8, NY = 4;
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		for (int32 IY = 0; IY <= NY; ++IY)
		{
			for (int32 IX = 0; IX <= NX; ++IX)
			{
				const float FX = (static_cast<float>(IX) / NX) * 2.f - 1.f;
				const float FY = (static_cast<float>(IY) / NY) * 2.f - 1.f;
				const bool bEdge = (IX == 0 || IX == NX || IY == 0 || IY == NY);
				const FVector Q = C + D * (FX * HL * 100.f) + R * (FY * HW * 100.f);
				const float Z = FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y) + 2.f - (bEdge ? 55.f : 0.f); // under the +4..7 cm road ribbon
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
		SinaiOverlayMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		if (UMaterialInstanceDynamic* MID = MakeSinaiSurfaceMID(GroundMaster, TEXT("T_Sinai_CityPaving"), TEXT("ovr|startpad"))) SinaiOverlayMesh->SetMaterial(Section, MID);
		++Section;
	}
}

void AFuelWorld::SetDevGridVisible(bool bVisible)
{
	bDevGridVisible = bVisible;
	if (DevGridMesh) DevGridMesh->SetVisibility(bVisible);
	for (UTextRenderComponent* Tx : DevGridLabels)
	{
		if (Tx) Tx->SetVisibility(bVisible);
	}
}

// Dev-only QA matrix (never in Shipping): 100 m cells across the whole Sinai route region, drawn as ground-hugging
// glow lines (1600+ terrain-conforming quads in one procedural section) with a 3D id label (A1..S20) in every cell.
// Any defect can then be named as a cell (e.g. "Q10") and jumped to with `-AutoDemo -AutoMode=cell -Cell=Q10`.
void AFuelWorld::BuildSinaiDevGrid()
{
#if !UE_BUILD_SHIPPING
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
	const TArray<FVector>& RSamples = FFuelTracks::Get(0).Samples;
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
			const FString Name = FString::Printf(TEXT("%c%d"), static_cast<TCHAR>(TEXT('A') + C), R + 1);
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
void AFuelWorld::UpdateDevGridLabels()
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
	const FVector Cam = PCM ? PCM->GetCameraLocation() : LastCamPos;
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

void AFuelWorld::BuildLighting()
{
	FPostProcessSettings& S = PostProcess->Settings;
	S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.2f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.32f;
	S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.26f;
	S.bOverride_FilmSlope = true; S.FilmSlope = 0.9f;
	S.bOverride_FilmToe = true; S.FilmToe = 0.55f;
	S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(0.97, 0.97, 0.97, 1.0);
	S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.03, 1.03, 1.03, 1.0);
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = 0.05f;
	S.bOverride_MotionBlurMax = true; S.MotionBlurMax = 0.8f;
	// v6 sharpness pass: the 0.3 chromatic fringe + 0.4 bloom + TSR were reading as "out of focus" over the 4K ground.
	// A tuned tonemapper sharpen (post-process Sharpen) restores crisp aggregate / gravel edges without haloing.
	S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.06f;
	S.bOverride_Sharpen = true; S.Sharpen = 0.5f;
	S.bOverride_WhiteTemp = true; S.WhiteTemp = 6250.f;
	S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.0f;
}

void AFuelWorld::ShowRoute(int32 EventIdx)
{
	ActiveRouteView = EventIdx;
	for (int32 I = 0; I < RouteMeshes.Num(); ++I)
	{
		if (!RouteMeshes[I]) continue;
		bool bShow = false;
		if (EventIdx == -1) bShow = (I == 0);   // free roam / menu backdrop: show the primary canyon road only
		else if (EventIdx >= 0) bShow = (I == EventIdx);
		RouteMeshes[I]->SetVisibility(bShow);
	}
}

UMaterialInstanceDynamic* AFuelWorld::GetPaletteMID(const FString& InKey, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap)
{
	const FString Key = InKey.ToLower();
	const FString CacheKey = FString::Printf(TEXT("%s|%.2f%.2f%.2f%.2f|%.2f%.2f%.2f|%d"), *Key, RockColor.R, RockColor.G, RockColor.B, RockColor.A, NeonColor.R, NeonColor.G, NeonColor.B, bSnowCap ? 1 : 0);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	if (!ParamMaster) ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	if (!ParamMaster) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ParamMaster, this);
	FLinearColor C(0.3f, 0.28f, 0.24f, 1.f);
	float Metallic = 0.f, Rough = 0.82f, Emissive = 0.f;

	if (Key.Contains(TEXT("neon")) || Key.Contains(TEXT("glow")) || Key.Contains(TEXT("emissive")))
	{
		C = NeonColor; Metallic = 0.1f; Rough = 0.25f; Emissive = 18.f;
	}
	else if (Key.Contains(TEXT("light")))
	{
		C = FLinearColor(1.f, 0.9f, 0.72f); Metallic = 0.f; Rough = 0.22f; Emissive = 11.f;
	}
	else if (Key.Contains(TEXT("rockcap")) || Key.Contains(TEXT("snow")))
	{
		C = bSnowCap ? FLinearColor(0.80f, 0.86f, 0.95f) : RockColor; Metallic = 0.f; Rough = bSnowCap ? 0.72f : 0.88f;
	}
	else if (Key.Contains(TEXT("rock")))
	{
		C = RockColor; Metallic = 0.f; Rough = 0.88f;
	}
	else if (Key.Contains(TEXT("foliage")) || Key.Contains(TEXT("leaf")) || Key.Contains(TEXT("pine")))
	{
		C = bSnowCap ? FLinearColor(0.28f, 0.4f, 0.43f) : FLinearColor(0.028f, 0.125f, 0.04f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("cactus")) || Key.Contains(TEXT("scrub")) || Key.Contains(TEXT("plant")))
	{
		C = FLinearColor(0.075f, 0.22f, 0.065f); Metallic = 0.f; Rough = 0.78f;
	}
	else if (Key.Contains(TEXT("trunk")) || Key.Contains(TEXT("wood")))
	{
		C = FLinearColor(0.115f, 0.058f, 0.025f); Metallic = 0.f; Rough = 0.86f;
	}
	else if (Key.Contains(TEXT("rust")))
	{
		C = FLinearColor(0.275f, 0.068f, 0.018f); Metallic = 0.55f; Rough = 0.68f;
	}
	else if (Key.Contains(TEXT("metal")) || Key.Contains(TEXT("steel")) || Key.Contains(TEXT("iron")))
	{
		C = FLinearColor(0.065f, 0.075f, 0.085f); Metallic = 0.9f; Rough = 0.38f;
	}
	else if (Key.Contains(TEXT("concrete")) || Key.Contains(TEXT("cement")))
	{
		C = FLinearColor(0.33f, 0.31f, 0.27f); Metallic = 0.f; Rough = 0.9f;
	}
	else if (Key.Contains(TEXT("plaster")))
	{
		C = FLinearColor(0.78f, 0.64f, 0.44f); Metallic = 0.f; Rough = 0.86f;
	}
	else if (Key.Contains(TEXT("terracotta")))
	{
		C = FLinearColor(0.56f, 0.25f, 0.12f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("awn")) || Key.Contains(TEXT("canvas")))
	{
		C = FLinearColor(0.82f, 0.78f, 0.68f); Metallic = 0.f; Rough = 0.85f;
	}
	else if (Key.Contains(TEXT("palm")))
	{
		C = FLinearColor(0.12f, 0.30f, 0.09f); Metallic = 0.f; Rough = 0.78f;
	}
	else if (Key.Contains(TEXT("white")))
	{
		C = FLinearColor(0.82f, 0.82f, 0.78f); Metallic = 0.1f; Rough = 0.42f;
	}
	else if (Key.Contains(TEXT("glass")) || Key.Contains(TEXT("solar")))
	{
		C = FLinearColor(0.015f, 0.035f, 0.07f); Metallic = 0.85f; Rough = 0.12f;
	}
	else if (Key.Contains(TEXT("yellow")))
	{
		C = FLinearColor(0.86f, 0.56f, 0.02f); Metallic = 0.25f; Rough = 0.42f;
	}
	else if (Key.Contains(TEXT("fabric")) || Key.Contains(TEXT("tarp")))
	{
		C = FLinearColor(NeonColor.R * 0.55f + 0.12f, NeonColor.G * 0.45f + 0.02f, NeonColor.B * 0.4f + 0.01f); Metallic = 0.f; Rough = 0.82f;
	}
	else if (Key.Contains(TEXT("tire")) || Key.Contains(TEXT("rubber")))
	{
		C = FLinearColor(0.015f, 0.015f, 0.017f); Metallic = 0.f; Rough = 0.9f;
	}
	else if (Key.Contains(TEXT("cable")))
	{
		C = FLinearColor(0.03f, 0.03f, 0.035f); Metallic = 0.4f; Rough = 0.6f;
	}

	MID->SetVectorParameterValue(TEXT("BaseColor"), C);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
	MID->SetVectorParameterValue(TEXT("EmissiveColor"), C);
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), Emissive);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	return MID;
}

UMaterialInstanceDynamic* AFuelWorld::GetSignMID(const FString& InSlotKey, int32 Variant)
{
	FString TexName;
	if (InSlotKey.StartsWith(TEXT("signbanner")))
	{
		const int32 K = FMath::Clamp(Variant, 0, FuelConst::SinaiStageCount - 1);
		TexName = FString::Printf(TEXT("T_Sinai_Banner_SS%d"), K + 1);
	}
	else if (InSlotKey.StartsWith(TEXT("signboard")))
	{
		if (Variant >= 100)
		{
			TexName = FString::Printf(TEXT("T_Sinai_Sponsor_%d"), FMath::Clamp(Variant - 100, 0, 5));
		}
		else
		{
			const int32 K = FMath::Clamp(Variant < 0 ? 1 : Variant, 1, 8); // boards exist for SS2..SS9
			TexName = FString::Printf(TEXT("T_Sinai_Board_SS%d"), K + 1);
		}
	}
	else if (InSlotKey.StartsWith(TEXT("signsponsor")))
	{
		int32 Sp = 0;
		for (int32 I = 0; I < InSlotKey.Len(); ++I)
		{
			if (InSlotKey[I] >= TEXT('0') && InSlotKey[I] <= TEXT('9')) Sp = InSlotKey[I] - TEXT('0');
		}
		TexName = FString::Printf(TEXT("T_Sinai_Sponsor_%d"), FMath::Clamp(Sp, 0, 5));
	}
	else if (InSlotKey.StartsWith(TEXT("signcrowd"))) TexName = TEXT("T_Sinai_Crowd");
	else if (InSlotKey.StartsWith(TEXT("signcheck"))) TexName = TEXT("T_Sinai_CheckFlag");
	else if (InSlotKey.StartsWith(TEXT("signstripe"))) TexName = TEXT("T_Sinai_Barrier");
	else if (InSlotKey.StartsWith(TEXT("signflag"))) TexName = TEXT("T_Sinai_Flag");
	else return nullptr;

	const FString CacheKey = FString::Printf(TEXT("sign|%s"), *TexName);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	if (!SignMaster) SignMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_Sign.M_Sign"));
	if (!SignMaster) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SignMaster, this);
	if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName)))
	{
		MID->SetTextureParameterValue(TEXT("Tex"), Tex);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing sign texture: %s"), *TexName);
	}
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), 0.35f);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	return MID;
}

void AFuelWorld::ApplyPalette(UStaticMeshComponent* Comp, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant)
{
	if (!Comp) return;
	TArray<FName> Slots = Comp->GetMaterialSlotNames();
	if (Slots.Num() == 0)
	{
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(TEXT("Rock"), RockColor, NeonColor, bSnowCap)) Comp->SetMaterial(0, MID);
		return;
	}
	for (int32 I = 0; I < Slots.Num(); ++I)
	{
		const FString Key = FuelWorldLocal::SlotKey(Slots[I]);
		if (Key.StartsWith(TEXT("sign")))
		{
			if (UMaterialInstanceDynamic* SMID = GetSignMID(Key, SignVariant)) Comp->SetMaterial(I, SMID);
			continue;
		}
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(Key, RockColor, NeonColor, bSnowCap))
		{
			Comp->SetMaterial(I, MID);
		}
	}
}

UStaticMeshComponent* AFuelWorld::SpawnPropAt(const FString& AssetPath, const FVector& PosCm, const FRotator& Rot, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant)
{
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *AssetPath);
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing prop mesh: %s"), *AssetPath);
		return nullptr;
	}
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None);
	C->SetStaticMesh(SM);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCastShadow(true);
	AddInstanceComponent(C);
	C->SetupAttachment(SceneRoot);
	C->RegisterComponent();
	C->SetWorldLocationAndRotation(PosCm, Rot);
	C->SetWorldScale3D(FVector(Scale));
	ApplyPalette(C, RockColor, NeonColor, bSnowCap, SignVariant);
	PropComponents.Add(C);
	return C;
}

UStaticMeshComponent* AFuelWorld::SpawnProp(const FString& AssetPath, const FVector& PosCm, float YawDeg, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bOnGround, float ExtraYaw, bool bSnowCap, int32 SignVariant)
{
	const float GZ = FFuelTerrain::IsSinaiX(PosCm.X) ? FFuelTerrain::SinaiMeshHeightCm(PosCm.X, PosCm.Y) : FFuelTerrain::HeightCm(PosCm.X, PosCm.Y);
	const FVector P(PosCm.X, PosCm.Y, bOnGround ? GZ + PosCm.Z : PosCm.Z);
	return SpawnPropAt(AssetPath, P, FRotator(0.f, YawDeg + ExtraYaw, 0.f), Scale, RockColor, NeonColor, bSnowCap, SignVariant);
}

UInstancedStaticMeshComponent* AFuelWorld::SpawnSinaiISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant)
{
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelWorldLocal::MeshPath(MeshName));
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
	ApplyPalette(ISM, RockColor, FuelWorldLocal::OrangeNeon, false, SignVariant);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

UInstancedStaticMeshComponent* AFuelWorld::SpawnSinaiTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale)
{
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelWorldLocal::MeshPath(MeshName));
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
	if (UMaterialInstanceDynamic* MID = MakeSinaiSurfaceMID(GroundMaster, TexName, *Key, UVScale))
	{
		const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
		for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
	}
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

void AFuelWorld::BuildProps()
{
	using namespace FuelWorldLocal;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	const FLinearColor Cyan(0.1f, 0.65f, 1.0f, 1.f);
	const FLinearColor Red(1.0f, 0.05f, 0.02f, 1.f);

	// Prime Ridge hub anchor (fixed: Event 0 is now the Sinai rally map, far east of the Ridge).
	const FVector D0 = FVector(140.f, -110.f, 0.f).GetSafeNormal();
	const FVector H0 = FVector(0.f, -2000.f, FFuelTerrain::HeightCm(0.f, -2000.f));
	const FVector R0(-D0.Y, D0.X, 0.f);
	const float Yaw0 = FMath::RadiansToDegrees(FMath::Atan2(D0.Y, D0.X));

	// Festival hub / start-finish gantry
	SpawnPropAt(Path(TEXT("SM_StartGate")), H0, FRotator(0.f, Yaw0, 0.f), 1.0f, DarkRock, OrangeNeon, false);

	// Hero showcase backdrop: a huge FUEL billboard and a refuel outpost behind the display pad.
	const FVector HeroPos = H0 + R0 * 2700.f + D0 * 150.f;
	const FVector BillboardPos = H0 + R0 * 6100.f + D0 * 750.f;
	{
		FVector F = (H0 - BillboardPos).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F.Y, F.X));
		SpawnProp(Path(TEXT("SM_Billboard_01")), BillboardPos, Yaw, 1.08f, SandRock, OrangeNeon, true);
	}
	{
		const FVector StationPos = H0 + R0 * 4500.f - D0 * 3700.f;
		FVector F = (H0 - StationPos).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F.Y, F.X));
		SpawnProp(Path(TEXT("SM_Refuel")), StationPos, Yaw, 1.05f, SandRock, OrangeNeon, true);
	}
	// Cargo containers and concrete barriers around camp
	SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 3900.f - D0 * 1100.f, Yaw0 + 200.f, 1.0f, SandRock, OrangeNeon);
	SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 4220.f - D0 * 1250.f, Yaw0 + 245.f, 1.0f, SandRock, Cyan);
	SpawnProp(Path(TEXT("SM_Container")), H0 + R0 * 1250.f - D0 * 2700.f, Yaw0 + 120.f, 1.0f, SandRock, Red);
	for (int32 I = 0; I < 6; ++I)
	{
		const float Side = (I < 3) ? -1.f : 1.f;
		const int32 K = I % 3;
		const FVector P = H0 + D0 * (900.f + K * 850.f) + R0 * (Side * 1250.f);
		SpawnProp(Path(TEXT("SM_Container")), P, Yaw0 + 90.f + K * 12.f, 0.28f, SandRock, (I & 1) ? Cyan : OrangeNeon);
	}

	// World landmarks
	SpawnProp(Path(TEXT("SM_Arch_01")), FVector(-59000.f, -23000.f, 0.f), 38.f, 2.5f, RedRock, OrangeNeon, true);
	SpawnProp(Path(TEXT("SM_Arch_01")), FVector(43000.f, -61000.f, 0.f), -25.f, 2.15f, SandRock, OrangeNeon, true);
	SpawnProp(Path(TEXT("SM_RadioTower")), FVector(-33000.f, 98000.f, 0.f), 15.f, 1.65f, AlpineRock, Red, true, 0.f, true);
	SpawnProp(Path(TEXT("SM_Observatory")), FVector(52000.f, 85000.f, 0.f), 205.f, 1.35f, AlpineRockSnow, Cyan, true, 0.f, true);
	SpawnProp(Path(TEXT("SM_RadioTower")), FVector(69500.f, 25500.f, 0.f), -40.f, 1.05f, DarkRock, Red, true, 0.f, false);

	// Wind turbines along ridges
	const FVector2D Turbines[] = { {-690, 300}, {-730, -40}, {620, 900}, {680, 150}, {-100, -680}, {-610, 470} };
	for (int32 I = 0; I < 6; ++I)
	{
		const bool bAlpine = Turbines[I].Y > 360.f;
		SpawnProp(Path(TEXT("SM_WindTurbine")), FVector(Turbines[I].X * 100.f, Turbines[I].Y * 100.f, 0.f), 20.f + I * 57.f, bAlpine ? 1.35f : 1.15f, bAlpine ? AlpineRock : SandRock, Cyan, true, 0.f, bAlpine);
	}

	// Trackside billboards, facing approaching racers
	auto TrackBillboard = [&](int32 EventIdx, int32 Ctrl, float SideMeters, const TCHAR* Mesh, float Scale, const FLinearColor& Rock)
	{
		const FVector CP = FFuelTracks::ControlPosCm(EventIdx, Ctrl);
		const FVector D = FFuelTracks::ControlDir(EventIdx, Ctrl);
		const FVector Rt(-D.Y, D.X, 0.f);
		const FVector P = CP + Rt * (SideMeters * 100.f) - D * 3500.f;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(-D.Y, -D.X));
		SpawnProp(Path(Mesh), P, Yaw, Scale, Rock, OrangeNeon, true);
	};
	TrackBillboard(1, 4, 32.f, TEXT("SM_Billboard_02"), 0.95f, RedRock);
	TrackBillboard(1, 7, -31.f, TEXT("SM_Billboard_03"), 0.95f, RedRock);
	TrackBillboard(1, 3, 33.f, TEXT("SM_Billboard_02"), 0.95f, DarkRock);
	TrackBillboard(2, 7, -30.f, TEXT("SM_Billboard_01"), 0.95f, DarkRock);
	TrackBillboard(2, 3, 31.f, TEXT("SM_Billboard_03"), 0.95f, AlpineRock);
	TrackBillboard(2, 8, -30.f, TEXT("SM_Billboard_02"), 0.95f, AlpineRock);

	// Checkpoint pylons
	if (UStaticMesh* PylonMesh = LoadObject<UStaticMesh>(nullptr, *Path(TEXT("SM_FlarePylon"))))
	{
		GatePylonL->SetStaticMesh(PylonMesh);
		GatePylonR->SetStaticMesh(PylonMesh);
		ApplyPalette(GatePylonL, SandRock, OrangeNeon, false);
		ApplyPalette(GatePylonR, SandRock, OrangeNeon, false);
		GatePylonL->SetWorldScale3D(FVector(1.25f));
		GatePylonR->SetWorldScale3D(FVector(1.25f));
	}
	GatePylonL->SetVisibility(false);
	GatePylonR->SetVisibility(false);

	// ---------------------------------------------------------------------------------------------------------
	// Scene collision for every Prime Ridge prop (this function only creates PR props; Sinai props come later).
	// ---------------------------------------------------------------------------------------------------------
	for (int32 I = 0; I < PropComponents.Num(); ++I)
	{
		UStaticMeshComponent* C = PropComponents[I];
		if (!C || !C->GetStaticMesh()) continue;
		const FString Name = C->GetStaticMesh()->GetName();
		const FBoxSphereBounds LB = C->GetStaticMesh()->GetBounds();
		const FTransform Xf = C->GetComponentTransform();
		const FVector S = Xf.GetScale3D().GetAbs();
		const float Sc = FMath::Max3(S.X, S.Y, S.Z);
		if (Name == TEXT("SM_StartGate"))
		{
			// Festival start gantry: only the two pylon legs (plinth 3x3 m at span 15.2 m) are solid.
			RegisterGantryLegs(C, 15.2f, 1.55f, 1.70f, 11.0f);
		}
		else if (Name == TEXT("SM_Arch_01"))
		{
			// Natural sandstone arch: two rock legs at half-span 9.5 m; the opening stays drivable.
			RegisterGantryLegs(C, 8.9f, 2.3f, 2.3f, 8.6f);
		}
		else if (Name.StartsWith(TEXT("SM_Billboard")))
		{
			// Elevated billboards: the support posts are solid, the space under the panel stays open.
			RegisterBillboardPosts(C);
		}
		else if (Name == TEXT("SM_WindTurbine"))
		{
			// Tower base only (the rotor radius is huge and must not become an invisible wall).
			const float HalfZ = LB.BoxExtent.Z * S.Z;
			const FVector Base = Xf.GetLocation();
			AddRoundCollider(FVector(Base.X, Base.Y, Base.Z + HalfZ), 250.f * FMath::Max(S.X, S.Y), HalfZ);
		}
		else if (Name == TEXT("SM_RadioTower"))
		{
			const float R = FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y) * 0.72f;
			RegisterPropRoundCollider(C, R);
		}
		else if (Name == TEXT("SM_Container") && Sc < 0.5f)
		{
			// The 0.28-scale cargo boxes lining the hub lane are small enough to be sent flying.
			RegisterPropKnockable(C, 85.f);
		}
		else
		{
			// Refuel station, cargo containers, observatory: solid oriented boxes from their mesh bounds.
			RegisterPropCollider(C);
		}
	}
	// Checkpoint flare pylons: colliders follow the active checkpoint (disabled while hidden).
	if (GatePylonL && GatePylonL->GetStaticMesh())
	{
		const FBoxSphereBounds LB = GatePylonL->GetStaticMesh()->GetBounds();
		PylonColliderL = AddRoundCollider(FVector::ZeroVector, LB.BoxExtent.X * 1.25f * 0.9f, LB.BoxExtent.Z * 1.25f, -1, false);
		PylonColliderR = AddRoundCollider(FVector::ZeroVector, LB.BoxExtent.X * 1.25f * 0.9f, LB.BoxExtent.Z * 1.25f, -1, false);
	}
}

// =================================================================================================
// Sinai desert rally props: 10 stage gates, boards, grandstands, barriers, flag rows, dune markers,
// lamps, tents, tires, palms, Sharm El-Sheikh city blocks, boulders and sponsor hoardings.
// =================================================================================================
void AFuelWorld::BuildSinaiProps()
{
	using namespace FuelWorldLocal;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	FSinaiRouteSampler RS;
	RS.Init();
	auto YawOf = [](const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); };
	const FLinearColor GateSteel(0.30f, 0.29f, 0.28f, 1.f);
	const FLinearColor StandRock(0.42f, 0.39f, 0.35f, 1.f);
	const FLinearColor RedRockS(0.42f, 0.15f, 0.07f, 1.f);
	const FLinearColor WadiRock(0.32f, 0.27f, 0.21f, 1.f);
	const FLinearColor CityRock(0.62f, 0.55f, 0.44f, 1.f);
	const FLinearColor PalmRock(0.30f, 0.24f, 0.17f, 1.f);

	auto AddProp = [&](const TCHAR* MeshName, const FVector& P, float YawDeg, float Scale, const FLinearColor& Rock, int32 Variant) -> UStaticMeshComponent*
	{
		return SpawnPropAt(Path(MeshName), P, FRotator(0.f, YawDeg, 0.f), Scale, Rock, OrangeNeon, false, Variant);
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
			RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		for (int32 B = 1; B <= 9; ++B)
		{
			const int32 Ctrl = FFuelTracks::GateControl(0, B - 1);
			const FVector P = FFuelTracks::ControlPosCm(0, Ctrl);
			const FVector D = FFuelTracks::ControlDir(0, Ctrl);
			const float Sc = (B == 9) ? 1.34f : 1.0f; // SS10 boulevard is 17 m wide: wider gate frame
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), Sc, GateSteel, B))
				RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		}
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, 9));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, 9));
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_FinishGate"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), 1.0f, GateSteel, 9))
				RegisterGantryLegs(G, 11.0f, 1.32f, 1.45f, 4.6f);
		}
	}

	// Road boards are roadside furniture with light bracing: a car hit knocks them flying.
	auto AddBoard = [&](const FVector& P, float YawDeg, float Scale, int32 Variant)
	{
		if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_RoadBoard"), P, YawDeg, Scale, GateSteel, Variant))
			RegisterPropKnockable(C, 85.f);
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
				RegisterPropCollider(C);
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
	TArray<FTransform> XBarrier, XFlag, XMarker, XLamp, XTent, XTire, XPalm;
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
	// Street lamps on SS1 and SS10.
	{
		auto LampRow = [&](int32 Stage, float StartM, float StepM, float EndPad, float LatM)
		{
			const float Len = RS.StageLen(Stage);
			for (float At = StartM; At <= Len - EndPad; At += StepM)
			{
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					FVector D;
					const FVector P = RS.PosAt(Stage, At, &D, Sd * LatM);
					const float Yaw = YawOf(D) + (Sd > 0 ? -90.f : 90.f); // arm (+X) points at the road
					XLamp.Add(Xf(P, Yaw, 1.0f));
				}
			}
		};
		LampRow(0, 18.f, 36.f, 24.f, 8.4f);
		LampRow(9, 20.f, 40.f, 16.f, 11.2f);
	}
	// Tents, tire stacks, palms.
	{
		FVector D;
		FVector P = RS.PosAt(0, 34.f, &D, 35.f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		P = RS.PosAt(0, 58.f, &D, 36.f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		const float L10 = RS.StageLen(9);
		P = RS.PosAt(9, L10 - 62.f, &D, -30.f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(9, L10 - 98.f, &D, -31.f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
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
						const FVector PT = RS.PosAt(Stage, At + T * 9.f, &DCamp, Side * (CHW + 26.0f + T * 3.4f));
						if (!CampOk(PT, CHW + 19.0f)) continue;
						XTent.Add(Xf(FVector(PT.X, PT.Y, PT.Z - 8.f), YawOf(DCamp) + (Side > 0 ? -90.f : 90.f), Rng.FRandRange(0.95f, 1.1f)));
					}
					// tyre stack + a pair of flag poles framing the camp entrance
					{
						FVector Dt;
						const FVector PTire = RS.PosAt(Stage, At - 6.f, &Dt, Side * (CHW + 13.0f));
						if (CampOk(PTire, CHW + 9.0f)) XTire.Add(Xf(FVector(PTire.X, PTire.Y, PTire.Z), YawOf(Dt), 1.0f));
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
						const FVector PCont = RS.PosAt(Stage, At + 20.f, &Dc, Side * (CHW + 31.0f));
						if (CampOk(PCont, CHW + 24.0f))
						{
							if (UStaticMeshComponent* C = AddProp(TEXT("SM_Container"), FVector(PCont.X, PCont.Y, PCont.Z - 10.f),
								YawOf(Dc) + (Side > 0 ? -90.f : 90.f) + Rng.FRandRange(-14.f, 14.f), 1.0f, GateSteel, 0))
							{
								RegisterPropCollider(C);
							}
						}
					}
					// a single palm to finish the vignette
					{
						FVector Dp;
						const FVector PPalm = RS.PosAt(Stage, At + 4.f, &Dp, Side * (CHW + 18.0f));
						if (CampOk(PPalm, CHW + 13.0f)) XPalm.Add(Xf(FVector(PPalm.X, PPalm.Y, PPalm.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
					}
				}
			}
		}
		for (int32 I = 0; I < 14; ++I)
		{
			FVector Dd;
			const float At = L10 - 30.f - I * 16.f;
			const float Side = (I & 1) ? 1.f : -1.f;
			const FVector Q = RS.PosAt(9, FMath::Max(6.f, At), &Dd, Side * Rng.FRandRange(24.f, 34.f));
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.9f, 1.35f)));
		}
	}
	// Sharm El-Sheikh city blocks along the final boulevard (both sides), mosque landmark.
	{
		const float L10 = RS.StageLen(9);
		auto AddBld = [&](TArray<FTransform>& Arr, int32 Stage, float BackM, float LateralM, float YawOff, float Scale)
		{
			FVector D;
			const FVector P = RS.PosAt(Stage, BackM, &D, LateralM);
			const float Yaw = YawOf(D) + (LateralM > 0.f ? -90.f : 90.f) + YawOff;
			Arr.Add(Xf(FVector(P.X, P.Y, P.Z - 20.f), Yaw, Scale));
		};
		// Right side (inland)
		AddBld(XBldC, 9, L10 - 26.f, 42.f, 0.f, 1.0f);
		AddBld(XBldA, 9, L10 - 64.f, 48.f, 0.f, 1.0f);
		AddBld(XBldB, 9, L10 - 108.f, 54.f, 0.f, 1.0f);
		AddBld(XBldD, 9, L10 - 152.f, 46.f, 0.f, 1.0f);
		AddBld(XBldA, 9, L10 - 206.f, 52.f, 0.f, 1.0f);
		AddBld(XBldB, 9, L10 - 262.f, 50.f, 0.f, 1.0f);
		AddBld(XBldD, 9, L10 - 330.f, 60.f, 0.f, 1.0f);
		AddBld(XBldC, 9, L10 - 392.f, 50.f, 0.f, 1.0f);
		// Left side (seaward)
		AddBld(XBldB, 9, L10 - 46.f, -50.f, 0.f, 1.0f);
		AddBld(XBldA, 9, L10 - 92.f, -54.f, 0.f, 1.0f);
		AddBld(XBldC, 9, L10 - 132.f, -46.f, 0.f, 1.0f);
		AddBld(XMosque, 9, L10 - 186.f, -56.f, 25.f, 1.0f);
		AddBld(XBldD, 9, L10 - 244.f, -54.f, 0.f, 1.0f);
		AddBld(XBldB, 9, L10 - 300.f, -48.f, 0.f, 1.0f);
		AddBld(XBldA, 9, L10 - 356.f, -58.f, 0.f, 1.0f);
		AddBld(XBldD, 9, L10 - 420.f, -62.f, 0.f, 1.0f);
		// Second-row skyline blocks (8-10 m further back, taller stagger) so the city has depth instead of a paper-thin street wall.
		AddBld(XBldB, 9, L10 - 30.f, 82.f, 12.f, 1.15f);
		AddBld(XBldD, 9, L10 - 84.f, 88.f, -8.f, 1.2f);
		AddBld(XBldA, 9, L10 - 138.f, 86.f, 6.f, 1.1f);
		AddBld(XBldC, 9, L10 - 196.f, 92.f, -12.f, 1.22f);
		AddBld(XBldB, 9, L10 - 268.f, 88.f, 4.f, 1.18f);
		AddBld(XBldD, 9, L10 - 344.f, 94.f, 10.f, 1.25f);
		AddBld(XBldA, 9, L10 - 60.f, -86.f, -10.f, 1.18f);
		AddBld(XBldC, 9, L10 - 122.f, -90.f, 8.f, 1.12f);
		AddBld(XBldD, 9, L10 - 214.f, -88.f, 0.f, 1.2f);
		AddBld(XBldB, 9, L10 - 300.f, -92.f, -6.f, 1.24f);
		AddBld(XBldC, 9, L10 - 388.f, -96.f, 10.f, 1.15f);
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
	// with the tiled PBR rock T_Sinai_Cliff / T_Sinai_Cliff_N through SpawnSinaiTexturedISM.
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
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Barrier"), XBarrier, GateSteel)) RegisterISMKnockables(M, XBarrier, 55.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_FlagPole"), XFlag, GateSteel)) RegisterISMKnockables(M, XFlag, 38.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_DuneMarker"), XMarker, GateSteel)) RegisterISMKnockables(M, XMarker, 10.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_TireStack"), XTire, GateSteel)) RegisterISMKnockables(M, XTire, 70.f);
	// Solid statics: thin round colliders for posts / trunks, oriented boxes for buildings, tents and rocks.
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_LampPost"), XLamp, GateSteel)) RegisterISMColliders(M, XLamp, true, 34.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Tent"), XTent, CityRock)) RegisterISMColliders(M, XTent, false, 0.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Palm"), XPalm, PalmRock)) RegisterISMColliders(M, XPalm, true, 52.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Building_A"), XBldA, CityRock)) RegisterISMColliders(M, XBldA, false, 0.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Building_B"), XBldB, CityRock)) RegisterISMColliders(M, XBldB, false, 0.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Building_C"), XBldC, CityRock)) RegisterISMColliders(M, XBldC, false, 0.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Building_D"), XBldD, CityRock)) RegisterISMColliders(M, XBldD, false, 0.f, 1.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Sinai_Mosque"), XMosque, CityRock)) RegisterISMColliders(M, XMosque, false, 0.f, 1.f);
	// UVScale densifies the Poly Haven cliff_side photo texture (1.83 m real coverage) over the box-mapped rocks.
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_Sinai_Boulder_A"), XRock1, TEXT("T_Sinai_Cliff"), 1.2f)) RegisterISMColliders(M, XRock1, true, 0.f, 0.76f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_Sinai_Boulder_B"), XRock2, TEXT("T_Sinai_Cliff"), 1.2f)) RegisterISMColliders(M, XRock2, true, 0.f, 0.76f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Rock_04"), XRock4, RedRockS)) RegisterISMColliders(M, XRock4, true, 0.f, 0.76f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiISM(TEXT("SM_Rock_05"), XRock5, RedRockS)) RegisterISMColliders(M, XRock5, true, 0.f, 0.76f);
	// Slot-wall slabs must never cut across a hairpin apex: nudge any slab whose (terrain-clipped, car-height) footprint
// comes within 8.8 m of the racing line straight outwards, so the road corridor stays drivable with a bit of run-off.
	NudgeRocksClearOfRoute(XCliffA, TEXT("SM_Sinai_Cliff_A"), 4, 880.f);
	NudgeRocksClearOfRoute(XCliffB, TEXT("SM_Sinai_Cliff_B"), 4, 880.f);
	NudgeRocksClearOfRoute(XMesa, TEXT("SM_Sinai_Mesa"), 6, 880.f);
	NudgeRocksClearOfRoute(XSpire, TEXT("SM_Sinai_Spire"), 3, 880.f);
	NudgeRocksClearOfRoute(XPHCliff01, TEXT("SM_PH_Cliff01"), 4, 880.f);
	NudgeRocksClearOfRoute(XPHCliff02, TEXT("SM_PH_Cliff02"), 4, 880.f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_Sinai_Cliff_A"), XCliffA, TEXT("T_Sinai_Cliff"), 4.5f)) RegisterRockISM(M, XCliffA, 4);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_Sinai_Cliff_B"), XCliffB, TEXT("T_Sinai_Cliff"), 4.5f)) RegisterRockISM(M, XCliffB, 4);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_Sinai_Mesa"), XMesa, TEXT("T_Sinai_Cliff"), 2.2f)) RegisterRockISM(M, XMesa, 6);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_Sinai_Spire"), XSpire, TEXT("T_Sinai_Cliff"), 4.0f)) RegisterRockISM(M, XSpire, 3);
	// Poly Haven scanned models (own UVs + 2K photo textures, UVScale 1).
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Cliff01"), XPHCliff01, TEXT("T_PH_Cliff01_diff"))) RegisterRockISM(M, XPHCliff01, 4);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Cliff02"), XPHCliff02, TEXT("T_PH_Cliff02_diff"))) RegisterRockISM(M, XPHCliff02, 4);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Boulder1"), XPHB1, TEXT("T_PH_Boulder1_diff"))) RegisterISMColliders(M, XPHB1, true, 0.f, 0.72f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Boulder2"), XPHB2, TEXT("T_PH_Boulder2_diff"))) RegisterISMColliders(M, XPHB2, true, 0.f, 0.72f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Boulder3"), XPHB3, TEXT("T_PH_Boulder3_diff"))) RegisterISMColliders(M, XPHB3, true, 0.f, 0.72f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Boulder4"), XPHB4, TEXT("T_PH_Boulder4_diff"))) RegisterISMColliders(M, XPHB4, true, 0.f, 0.72f);
	if (UInstancedStaticMeshComponent* M = SpawnSinaiTexturedISM(TEXT("SM_PH_Boulder5"), XPHB5, TEXT("T_PH_Boulder5_diff"))) RegisterISMColliders(M, XPHB5, true, 0.f, 0.72f);
	}
}

void AFuelWorld::BuildCaches()
{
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
		UStaticMeshComponent* C = SpawnPropAt(CachePath, P, FRotator(0.f, 25.f + I * 31.f, 0.f), 1.55f, FuelWorldLocal::SandRock, FuelWorldLocal::OrangeNeon, false);
		if (C) { C->SetVisibility(false); CacheComponents.Add(C); }
	}
}

UInstancedStaticMeshComponent* AFuelWorld::MakeScatterISM(const FString& MeshPath, const FString& MatKey, const FLinearColor& RockColor, bool bSnowCap, const FLinearColor& FoliageColor)
{
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *MeshPath);
	if (!SM) return nullptr;
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// Single-slot rocks can skip the slot-name dance and take the exact rock material.
	if (MatKey == TEXT("Rock"))
	{
		if (UMaterialInstanceDynamic* MID = GetPaletteMID(TEXT("Rock"), RockColor, FuelWorldLocal::OrangeNeon, bSnowCap))
		{
			const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
			for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
		}
	}
	else
	{
		ApplyPalette(ISM, RockColor, FuelWorldLocal::OrangeNeon, bSnowCap);
	}
	ScatterISMs.Add(ISM);
	return ISM;
}

void AFuelWorld::ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance, int32 ColliderKind)
{
	if (!ISM) return;
	FRandomStream R(Seed);
	TArray<FTransform> Xf;
	Xf.Reserve(Count);
	int32 Tries = 0;
	const FVector2D Center(0.f, -2000.f);
	while (Xf.Num() < Count && Tries < Count * 40)
	{
		++Tries;
		const float Ang = R.FRandRange(0.f, 2.f * PI);
		const float DistM = FMath::Sqrt(R.FRandRange(MinDistM * MinDistM, MaxDistM * MaxDistM));
		const float X = Center.X + FMath::Cos(Ang) * DistM * 100.f;
		const float Y = Center.Y + FMath::Sin(Ang) * DistM * 100.f;
		if (FMath::Abs(X) > 107000.f || FMath::Abs(Y) > 107000.f) continue;
		const EFuelBiome B = FFuelTerrain::BiomeAt(X, Y);
		if (!FuelWorldLocal::BiomeInMask(B, BiomeMask)) continue;
		// Keep clearings free of oversized scatter around the hub.
		if (FVector2D::Distance(FVector2D(X, Y), Center) < 19000.f) continue;
		if (FuelWorldLocal::DistToTracksCm(X, Y) < MinTrackDistance) continue;
		const float Ground = FFuelTerrain::HeightCm(X, Y);
		const float Scale = R.FRandRange(MinScale, MaxScale) * FMath::Lerp(1.f, 0.55f, FMath::Sqrt(R.FRand()));
		const float Yaw = R.FRandRange(0.f, 360.f);
		const float Sink = (B == EFuelBiome::Alpine ? 18.f : 12.f) * Scale;
		Xf.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, Y, Ground - Sink), FVector(Scale, Scale, Scale * R.FRandRange(0.88f, 1.12f))));
	}
	if (Xf.Num() > 0)
	{
		ISM->AddInstances(Xf, false, true, false);
		// Scene collision for scattered props: 1 = boulder (round, 0.75 x bounds radius), 2 = tree / cactus trunk.
		if (ColliderKind == 1) RegisterISMColliders(ISM, Xf, true, 0.f, 0.75f);
		else if (ColliderKind == 2) RegisterISMColliders(ISM, Xf, true, 0.f, 0.16f);
	}
}

void AFuelWorld::BuildScatter()
{
	using namespace FuelWorldLocal;
	auto MP = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };

	// Sandstone ki
	for (int32 K = 1; K <= 3; ++K)
	{
		const FString P = MP(*FString::Printf(TEXT("SM_Rock_0%d"), K));
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), SandRock, false), 42, 90.f, 1000.f, 1.3f, 5.4f, 1, 100 + K, 2800.f, 1);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), RedRock, false), 30, 160.f, 980.f, 1.8f, 6.2f, 2, 200 + K, 3200.f, 1);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), DarkRock, false), 27, 120.f, 950.f, 1.4f, 5.2f, 4, 300 + K, 3000.f, 1);
		ScatterInstances(MakeScatterISM(P, TEXT("Rock"), AlpineRockSnow, true), 25, 140.f, 1040.f, 1.6f, 5.8f, 8, 400 + K, 3200.f, 1);
	}
	// Hero boulders 04 / 05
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
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Cactus")), TEXT("Plant"), SandRock, false), 95, 80.f, 1000.f, 0.8f, 1.9f, 1, 601, 2300.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Pine")), TEXT("Plant"), AlpineRock, true), 160, 130.f, 1030.f, 0.85f, 1.9f, 8, 602, 2600.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_DeadTree")), TEXT("Plant"), RedRock, false), 42, 100.f, 1000.f, 0.8f, 1.7f, 6, 603, 2500.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_DeadTree")), TEXT("Plant"), SandRock, false), 28, 90.f, 1000.f, 0.7f, 1.4f, 1, 604, 2500.f, 2);
	ScatterInstances(MakeScatterISM(MP(TEXT("SM_Scrub")), TEXT("Plant"), SandRock, false), 170, 60.f, 1000.f, 0.7f, 1.5f, 3, 605, 1700.f, 0);
}

void AFuelWorld::BuildWeatherFX()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	auto MakePartMID = [this](const FLinearColor& Color, float Opacity)
	{
		if (!ParticleMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(ParticleMaster, this);
		M->SetVectorParameterValue(TEXT("BaseColor"), Color);
		M->SetScalarParameterValue(TEXT("Opacity"), Opacity);
		ParticleMIDs.Add(M);
		return M;
	};
	auto MakeISM = [this](const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count)
	{
		if (!Mesh) return static_cast<UInstancedStaticMeshComponent*>(nullptr);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Mesh);
		if (Mat) ISM->SetMaterial(0, Mat);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), Count);
		ISM->AddInstances(Init, false, true, false);
		ISM->SetVisibility(false);
		return ISM;
	};

	UMaterialInstanceDynamic* RainMID = MakePartMID(FLinearColor(0.55f, 0.70f, 0.92f), 0.52f);
	UMaterialInstanceDynamic* SnowMID = MakePartMID(FLinearColor(0.90f, 0.95f, 1.0f), 0.92f);
	UMaterialInstanceDynamic* SandMID = MakePartMID(FLinearColor(0.64f, 0.41f, 0.22f), 0.22f);
	RainISM = MakeISM(TEXT("RainISM"), Cube, RainMID, 650);
	SnowISM = MakeISM(TEXT("SnowISM"), Sphere, SnowMID, 520);
	DustISM = MakeISM(TEXT("DustISM"), Sphere, SandMID, 420);
	// Avoid stretched shadows/normals from cube default material: we only need unlit particle master.

	FRandomStream R(9127);
	RainParts.SetNum(650);
	for (FParticle& P : RainParts)
	{
		P.Pos = FVector(R.FRandRange(-3800.f, 3800.f), R.FRandRange(-3800.f, 3800.f), R.FRandRange(-1800.f, 1800.f));
		P.Seed = R.FRandRange(0.f, 1.f); P.Phase = R.FRandRange(0.f, 6.28f); P.Size = R.FRandRange(0.8f, 1.5f); P.Vel = FVector::ZeroVector;
	}
	SnowParts.SetNum(520);
	for (FParticle& P : SnowParts)
	{
		P.Pos = FVector(R.FRandRange(-3000.f, 3000.f), R.FRandRange(-3000.f, 3000.f), R.FRandRange(-1600.f, 1600.f));
		P.Seed = R.FRandRange(0.f, 1.f); P.Phase = R.FRandRange(0.f, 6.28f); P.Size = R.FRandRange(0.065f, 0.14f); P.Vel = FVector::ZeroVector;
	}
	SandParts.SetNum(420);
	for (FParticle& P : SandParts)
	{
		P.Pos = FVector(R.FRandRange(-3800.f, 3800.f), R.FRandRange(-3800.f, 3800.f), R.FRandRange(-900.f, 900.f));
		P.Seed = R.FRandRange(0.f, 1.f); P.Phase = R.FRandRange(0.f, 6.28f); P.Size = R.FRandRange(0.5f, 1.4f); P.Vel = FVector::ZeroVector;
	}
	RainTransforms.SetNum(650); SnowTransforms.SetNum(520); SandTransforms.SetNum(420);
	for (int32 I = 0; I < 650; ++I) RainTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < 520; ++I) SnowTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < 420; ++I) SandTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
}

void AFuelWorld::BuildPuffPools()
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	auto MakeMID = [this](const FLinearColor& C, float Op)
	{
		if (!ParticleMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(ParticleMaster, this);
		M->SetVectorParameterValue(TEXT("BaseColor"), C);
		M->SetScalarParameterValue(TEXT("Opacity"), Op);
		ParticleMIDs.Add(M);
		return M;
	};
	auto MakePoolISM = [this, Sphere](const TCHAR* Name, UMaterialInterface* Mat, int32 Count)
	{
		if (!Sphere) return static_cast<UInstancedStaticMeshComponent*>(nullptr);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Sphere);
		if (Mat) ISM->SetMaterial(0, Mat);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), Count);
		ISM->AddInstances(Init, false, true, false);
		return ISM;
	};

	const int32 DustCount = 128, FlareCount = 144;
	DustPuffISM = MakePoolISM(TEXT("DustPuffISM"), MakeMID(FLinearColor(0.58f, 0.43f, 0.29f), 0.27f), DustCount);
	FlarePuffISM = MakePoolISM(TEXT("FlarePuffISM"), MakeMID(FLinearColor(0.78f, 0.60f, 0.42f), 0.30f), FlareCount);
	DustPool.SetNum(DustCount); FlarePool.SetNum(FlareCount);
	DustPoolTransforms.SetNum(DustCount); FlarePoolTransforms.SetNum(FlareCount);
	for (int32 I = 0; I < DustCount; ++I) DustPoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < FlareCount; ++I) FlarePoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
}

AFuelWorld::FWeatherParams AFuelWorld::MakeWeatherParams(EFuelWeather W) const
{
	FWeatherParams P;
	switch (W)
	{
	case EFuelWeather::Clear:
		P.SunIntensity = 7.6f; P.SunColor = FLinearColor(1.f, 0.92f, 0.82f); P.SunPitch = -33.f; P.SunYaw = -52.f;
		P.SkyIntensity = 1.2f; P.SkyColor = FLinearColor(0.80f, 0.88f, 1.f);
		P.FogDensity = 0.0024f; P.FogColor = FLinearColor(0.66f, 0.73f, 0.84f); P.FogFalloff = 0.16f;
		P.MieScale = 0.5f; P.RayleighScale = 1.35f; P.ExposureBias = 0.2f; P.HeadlightFactor = 0.f; P.Grip = 1.f;
		P.WindX = 80.f; P.WindY = 40.f;
		break;
	case EFuelWeather::Sandstorm:
		P.SunIntensity = 5.4f; P.SunColor = FLinearColor(1.f, 0.76f, 0.52f); P.SunPitch = -34.f; P.SunYaw = -45.f;
		P.SkyIntensity = 1.0f; P.SkyColor = FLinearColor(1.f, 0.84f, 0.68f);
		P.FogDensity = 0.060f; P.FogColor = FLinearColor(0.60f, 0.43f, 0.27f); P.FogFalloff = 0.085f;
		P.MieScale = 2.6f; P.RayleighScale = 1.1f; P.ExposureBias = 0.35f; P.HeadlightFactor = 0.85f; P.Grip = 0.92f;
		P.WindX = 2200.f; P.WindY = 650.f;
		break;
	case EFuelWeather::Thunder:
		P.SunIntensity = 1.5f; P.SunColor = FLinearColor(0.55f, 0.68f, 0.95f); P.SunPitch = -52.f; P.SunYaw = -35.f;
		P.SkyIntensity = 0.85f; P.SkyColor = FLinearColor(0.45f, 0.55f, 0.75f);
		P.FogDensity = 0.042f; P.FogColor = FLinearColor(0.115f, 0.145f, 0.185f); P.FogFalloff = 0.12f;
		P.MieScale = 2.8f; P.RayleighScale = 0.7f; P.ExposureBias = 0.65f; P.HeadlightFactor = 1.0f; P.Grip = 0.82f;
		P.WindX = 500.f; P.WindY = 220.f;
		break;
	case EFuelWeather::Blizzard:
		P.SunIntensity = 2.4f; P.SunColor = FLinearColor(0.78f, 0.88f, 1.f); P.SunPitch = -33.f; P.SunYaw = 25.f;
		P.SkyIntensity = 1.75f; P.SkyColor = FLinearColor(0.78f, 0.86f, 1.f);
		P.FogDensity = 0.09f; P.FogColor = FLinearColor(0.66f, 0.77f, 0.9f); P.FogFalloff = 0.075f;
		P.MieScale = 3.6f; P.RayleighScale = 1.2f; P.ExposureBias = 0.7f; P.HeadlightFactor = 1.0f; P.Grip = 0.72f;
		P.WindX = -850.f; P.WindY = 450.f;
		break;
	}
	return P;
}

void AFuelWorld::SetWeather(EFuelWeather InWeather, bool bInstant)
{
	TargetWeather = InWeather;
	TgtParams = MakeWeatherParams(InWeather);
	if (bInstant)
	{
		CurParams = TgtParams;
		CurFogDensity = TgtParams.FogDensity;
		CurHeadlightFactor = TgtParams.HeadlightFactor;
		CurGrip = TgtParams.Grip;
		CurWindX = TgtParams.WindX;
		CurWindY = TgtParams.WindY;
		if (SkyLight) SkyLight->RecaptureSky();
	}
	LightningTimer = 2.2f;
	FlashTimer = 0.f;
	FlashIntensity = 0.f;
	if (RainISM) RainISM->SetVisibility(InWeather == EFuelWeather::Thunder);
	if (SnowISM) SnowISM->SetVisibility(InWeather == EFuelWeather::Blizzard);
	if (DustISM) DustISM->SetVisibility(false); // basic sphere sandstorm superseded by UFuelSandstormComponent
	UpdateWeatherVisuals(0.f);
}

void AFuelWorld::UpdateWeatherVisuals(float Dt)
{
	const float A = Dt > 0.f ? 1.f - FMath::Exp(-2.4f * Dt) : 1.f;
	CurParams.SunIntensity = FMath::Lerp(CurParams.SunIntensity, TgtParams.SunIntensity, A);
	CurParams.SunColor = FMath::Lerp(CurParams.SunColor, TgtParams.SunColor, A);
	CurParams.SunPitch = FMath::Lerp(CurParams.SunPitch, TgtParams.SunPitch, A);
	CurParams.SunYaw = FMath::Lerp(CurParams.SunYaw, TgtParams.SunYaw, A);
	CurParams.SkyIntensity = FMath::Lerp(CurParams.SkyIntensity, TgtParams.SkyIntensity, A);
	CurParams.SkyColor = FMath::Lerp(CurParams.SkyColor, TgtParams.SkyColor, A);
	CurParams.FogDensity = FMath::Lerp(CurParams.FogDensity, TgtParams.FogDensity, A);
	CurParams.FogColor = FMath::Lerp(CurParams.FogColor, TgtParams.FogColor, A);
	CurParams.FogFalloff = FMath::Lerp(CurParams.FogFalloff, TgtParams.FogFalloff, A);
	CurParams.MieScale = FMath::Lerp(CurParams.MieScale, TgtParams.MieScale, A);
	CurParams.RayleighScale = FMath::Lerp(CurParams.RayleighScale, TgtParams.RayleighScale, A);
	CurParams.ExposureBias = FMath::Lerp(CurParams.ExposureBias, TgtParams.ExposureBias, A);
	CurParams.HeadlightFactor = FMath::Lerp(CurParams.HeadlightFactor, TgtParams.HeadlightFactor, A);
	CurParams.Grip = FMath::Lerp(CurParams.Grip, TgtParams.Grip, A);
	CurParams.WindX = FMath::Lerp(CurParams.WindX, TgtParams.WindX, A);
	CurParams.WindY = FMath::Lerp(CurParams.WindY, TgtParams.WindY, A);

	CurFogDensity = CurParams.FogDensity;
	CurHeadlightFactor = CurParams.HeadlightFactor;
	CurGrip = CurParams.Grip;
	CurWindX = CurParams.WindX;
	CurWindY = CurParams.WindY;

	float Flash = 0.f;
	if (TargetWeather == EFuelWeather::Thunder && Dt > 0.f)
	{
		LightningTimer -= Dt;
		if (LightningTimer <= 0.f)
		{
			LightningTimer = FMath::FRandRange(3.0f, 7.5f);
			FlashTimer = 0.24f;
			FlashIntensity = FMath::FRandRange(9.f, 22.f);
			if (ThunderSound) UGameplayStatics::PlaySound2D(this, ThunderSound, 0.6f);
		}
	}
	if (FlashTimer > 0.f)
	{
		FlashTimer = FMath::Max(0.f, FlashTimer - Dt);
		Flash = FlashIntensity * FMath::Clamp(FlashTimer / 0.24f, 0.f, 1.f);
	}

	if (SunLight)
	{
		SunLight->SetIntensity(CurParams.SunIntensity + Flash);
		SunLight->SetLightColor(FMath::Lerp(CurParams.SunColor, FLinearColor(0.78f, 0.86f, 1.0f), FMath::Clamp(Flash / 24.f, 0.f, 0.8f)), false);
		SunLight->SetWorldRotation(FRotator(CurParams.SunPitch, CurParams.SunYaw, 0.f));
	}
	if (SkyLight)
	{
		SkyLight->SetIntensity(CurParams.SkyIntensity + Flash * 0.06f);
		SkyLight->SetLightColor(CurParams.SkyColor);
	}
	if (SkyAtmosphere)
	{
		// Weather scales are multipliers over Earth defaults (Rayleigh 0.0331 / Mie 0.003996). Feeding the raw multipliers
		// straight in (as an earlier build did) produced a 40-125x over-thick atmosphere: an orange monochrome haze.
		SkyAtmosphere->SetMieScatteringScale(0.003996f * CurParams.MieScale);
		SkyAtmosphere->SetRayleighScatteringScale(0.0331f * CurParams.RayleighScale);
	}
	if (HeightFog)
	{
		HeightFog->SetFogDensity(CurParams.FogDensity);
		HeightFog->SetFogHeightFalloff(CurParams.FogFalloff);
		HeightFog->SetFogInscatteringColor(FMath::Lerp(CurParams.FogColor, FLinearColor(0.62f, 0.7f, 0.84f), FMath::Clamp(Flash / 30.f, 0.f, 0.7f)));
		HeightFog->SetVolumetricFogExtinctionScale(FMath::Clamp(0.8f + CurParams.FogDensity * 8.f, 0.8f, 2.4f));
	}
	if (PostProcess)
	{
		FPostProcessSettings& S = PostProcess->Settings;
		S.AutoExposureBias = CurParams.ExposureBias;
		S.VignetteIntensity = (TargetWeather == EFuelWeather::Clear) ? 0.26f : 0.34f;
	}
}

void AFuelWorld::UpdateParticles(float Dt)
{
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	FVector CamPos = LastCamPos;
	if (PCM) CamPos = PCM->GetCameraLocation();
	else if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) CamPos = Pawn->GetActorLocation() + FVector(0.f, 0.f, 400.f);
	LastCamPos = CamPos;
	if (Dt <= 0.f) return;
	ParticleTime += Dt;
	const float T = ParticleTime;
	const FVector Wind(CurWindX, CurWindY, 0.f);

	auto Wrap = [&CamPos](FVector& P, const FVector& Half, const FVector& CenterOffset)
	{
		const FVector C = CamPos + CenterOffset;
		FVector O = P - C;
		if (O.X > Half.X) O.X -= Half.X * 2.f; else if (O.X < -Half.X) O.X += Half.X * 2.f;
		if (O.Y > Half.Y) O.Y -= Half.Y * 2.f; else if (O.Y < -Half.Y) O.Y += Half.Y * 2.f;
		if (O.Z > Half.Z) O.Z -= Half.Z * 2.f; else if (O.Z < -Half.Z) O.Z += Half.Z * 2.f;
		P = C + O;
	};

	if (TargetWeather == EFuelWeather::Thunder && RainISM && RainParts.Num() == 650)
	{
		for (int32 I = 0; I < 650; ++I)
		{
			FParticle& P = RainParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-1600.f, 1800.f));
			P.Vel = FVector(Wind.X * 0.25f, Wind.Y * 0.25f, -FMath::Lerp(2700.f, 3900.f, P.Seed));
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3800.f, 3800.f, 1800.f), FVector(0.f, 0.f, 250.f));
			const FVector Dir = P.Vel.GetSafeNormal();
			const FQuat Rot = FRotationMatrix::MakeFromZ(Dir).ToQuat();
			RainTransforms[I] = FTransform(Rot, P.Pos, FVector(0.018f, 0.018f, 0.8f * P.Size));
		}
		RainISM->BatchUpdateInstancesTransforms(0, RainTransforms, true, true, true);
	}

	if (TargetWeather == EFuelWeather::Blizzard && SnowISM && SnowParts.Num() == 520)
	{
		for (int32 I = 0; I < 520; ++I)
		{
			FParticle& P = SnowParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-1400.f, 1600.f));
			const float S = FMath::Sin(T * 1.7f + P.Phase);
			const float C = FMath::Cos(T * 1.3f + P.Phase * 1.3f);
			P.Vel = FVector(CurWindX * 0.42f + S * 55.f, CurWindY * 0.42f + C * 55.f, -FMath::Lerp(230.f, 420.f, P.Seed));
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3000.f, 3000.f, 1550.f), FVector(0.f, 0.f, 200.f));
			const float Sc = P.Size * (0.8f + 0.3f * S);
			SnowTransforms[I] = FTransform(FRotator(0.f, T * 40.f + P.Phase * 57.f, 0.f), P.Pos, FVector(Sc, Sc, Sc));
		}
		SnowISM->BatchUpdateInstancesTransforms(0, SnowTransforms, true, true, true);
	}

	// Sandstorm weather visuals are driven by UFuelSandstormComponent (blowing sand streaks, veils, flying stones,
	// roaming tornado funnels and dynamic surface drifts), integrated in Tick.
}

void AFuelWorld::SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (DustPool.Num() == 0) return;
	FPuff& P = DustPool[DustCursor % DustPool.Num()];
	DustCursor = (DustCursor + 1) % DustPool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

void AFuelWorld::SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (FlarePool.Num() == 0) return;
	FPuff& P = FlarePool[FlareCursor % FlarePool.Num()];
	FlareCursor = (FlareCursor + 1) % FlarePool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

void AFuelWorld::SpawnBurst(const FVector& Pos, int32 Count, float Scale)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const float Ang = FMath::FRandRange(0.f, 2.f * PI);
		const float Spd = FMath::FRandRange(180.f, 620.f) * Scale;
		const FVector V(FMath::Cos(Ang) * Spd, FMath::Sin(Ang) * Spd, FMath::FRandRange(260.f, 700.f) * Scale);
		SpawnFlarePuff(Pos + FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), 60.f), V, FMath::FRandRange(0.8f, 1.5f), 16.f * Scale, 46.f * Scale);
	}
}

void AFuelWorld::UpdatePuffPool(TArray<FPuff>& Pool, UInstancedStaticMeshComponent* ISM, float Dt)
{
	if (!ISM || Pool.Num() == 0) return;
	TArray<FTransform>& Xf = (&Pool == &DustPool) ? DustPoolTransforms : FlarePoolTransforms;
	for (int32 I = 0; I < Pool.Num(); ++I)
	{
		FPuff& P = Pool[I];
		if (!P.bActive)
		{
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			P.bActive = false;
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		P.Pos += P.Vel * Dt;
		P.Vel *= FMath::Exp(-1.15f * Dt);
		P.Vel.Z += 40.f * Dt;
		const float T = P.Age / P.Life;
		const float Size = FMath::Lerp(P.StartSize, P.EndSize, FMath::Sqrt(T));
		const float Fade = (T > 0.72f) ? FMath::Max(0.02f, 1.f - (T - 0.72f) / 0.28f) : 1.f;
		const float S = (Size / 100.f) * Fade;
		Xf[I] = FTransform(FQuat::Identity, P.Pos, FVector(S, S, S * 0.82f));
	}
	ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}

void AFuelWorld::SetFlarePositions(const TArray<FVector>& Positions)
{
	FlarePositions = Positions;
	bFlareActive = Positions.Num() > 0;
}

void AFuelWorld::SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	const FVector CP = FFuelTracks::ControlPosCm(EventIdx, ControlIdx);
	const FVector D = FFuelTracks::ControlDir(EventIdx, ControlIdx);
	const FVector Rt(-D.Y, D.X, 0.f);
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
	const bool bGateShow = bVisible && ControlIdx != 0 && !FFuelTracks::IsOpen(EventIdx);
	if (GatePylonL && GatePylonR)
	{
		GatePylonL->SetWorldLocationAndRotation(CP - Rt * 1650.f, FRotator(0.f, Yaw, 0.f));
		GatePylonR->SetWorldLocationAndRotation(CP + Rt * 1650.f, FRotator(0.f, Yaw, 0.f));
		GatePylonL->SetVisibility(bGateShow);
		GatePylonR->SetVisibility(bGateShow);
		// Keep the pylon colliders on the active checkpoint (solid only while the pylons are shown).
		auto SyncPylonCollider = [&](int32 ColIdx, UStaticMeshComponent* Pylon)
		{
			if (!Colliders.IsValidIndex(ColIdx) || !Pylon || !Pylon->GetStaticMesh()) return;
			const FBoxSphereBounds LB = Pylon->GetStaticMesh()->GetBounds();
			const FTransform Xf = Pylon->GetComponentTransform();
			FFuelCollider& C = Colliders[ColIdx];
			C.Center = Xf.TransformPosition(LB.Origin);
			C.ZMin = C.Center.Z - C.HalfExt.Z;
			C.ZMax = C.Center.Z + C.HalfExt.Z;
			C.bEnabled = bGateShow;
		};
		SyncPylonCollider(PylonColliderL, GatePylonL);
		SyncPylonCollider(PylonColliderR, GatePylonR);
	}
	if (bVisible)
	{
		SetFlarePositions({ CP + FVector(0.f, 0.f, 40.f) });
	}
	else
	{
		SetFlarePositions({});
	}
}

void AFuelWorld::SetCachesVisible(bool bVisible)
{
	for (int32 I = 0; I < CacheComponents.Num(); ++I)
	{
		if (CacheComponents[I]) CacheComponents[I]->SetVisibility(bVisible && !(CacheCollected.IsValidIndex(I) && CacheCollected[I]));
	}
}

void AFuelWorld::CollectCache(int32 Index)
{
	if (CacheCollected.IsValidIndex(Index))
	{
		CacheCollected[Index] = true;
		if (CacheComponents.IsValidIndex(Index) && CacheComponents[Index]) CacheComponents[Index]->SetVisibility(false);
	}
}

void AFuelWorld::SetCacheCollectedMask(int32 Mask)
{
	for (int32 I = 0; I < CacheCollected.Num(); ++I) CacheCollected[I] = (Mask & (1 << I)) != 0;
}

void AFuelWorld::LogSandstormMetrics(const FString& Tag) const
{
	if (Sandstorm) Sandstorm->LogMetrics(*Tag);
}

FString AFuelWorld::GetSandstormDiag() const
{
	return Sandstorm ? Sandstorm->GetMetricsLine() : FString();
}

void AFuelWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bWeatherBuilt) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	UpdateWeatherVisuals(Dt);
	UpdateParticles(Dt);

	// High-performance sandstorm engine (blowing sand + flying stones + tornadoes + surface sand accumulation).
	if (Sandstorm)
	{
		APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
		FVector CamPos = LastCamPos;
		FVector CamFwd = FVector::ForwardVector;
		if (PCM)
		{
			CamPos = PCM->GetCameraLocation();
			CamFwd = PCM->GetCameraRotation().Vector();
		}
		Sandstorm->UpdateEngine(Dt, CamPos, CamFwd, FVector(CurWindX, CurWindY, 0.f), TargetWeather == EFuelWeather::Sandstorm);
		// Aerodynamic push + tornado vortex pull on every vehicle (zero when calm).
		for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
		{
			It->SetWindAccelM(Sandstorm->GetVehicleWindAccelM(It->GetActorLocation()));
		}
	}

	// Live tyre tracks behind the player's wheels on the Sinai road ribbon.
	UpdateTireTracks(Dt);
	UpdateDevGridLabels();

	// Flare smoke columns at the active checkpoint(s)
	if (bFlareActive && FlarePositions.Num() > 0)
	{
		FlareAccum += Dt;
		int32 Guard = 0;
		while (FlareAccum >= 0.05f && Guard < 4)
		{
			FlareAccum -= 0.05f;
			++Guard;
			for (const FVector& P : FlarePositions)
			{
				const FVector Off(FMath::FRandRange(-95.f, 95.f), FMath::FRandRange(-95.f, 95.f), 0.f);
				const FVector V(FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(780.f, 1150.f));
				SpawnFlarePuff(P + Off, V, 2.2f, 26.f, 88.f);
			}
		}
	}
	UpdatePuffPool(DustPool, DustPuffISM, Dt);
	UpdatePuffPool(FlarePool, FlarePuffISM, Dt);
	UpdateKnockables(Dt);
}

// =================================================================================================
// Scene collision: analytic colliders + knockable small props
// =================================================================================================

int32 AFuelWorld::AddBoxCollider(const FVector& CenterCm, const FVector& HalfExtCm, float YawRad, float ZMinCm, float ZMaxCm, int32 KnockIdx, bool bEnabled)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(HalfExtCm.X, 6.f), FMath::Max(HalfExtCm.Y, 6.f), FMath::Max(HalfExtCm.Z, 6.f));
	C.YawRad = YawRad;
	C.bRound = false;
	C.ZMin = ZMinCm;
	C.ZMax = ZMaxCm;
	C.BoundRadius = FMath::Sqrt(C.HalfExt.X * C.HalfExt.X + C.HalfExt.Y * C.HalfExt.Y);
	C.KnockIdx = KnockIdx;
	C.bEnabled = bEnabled;
	return Colliders.Add(C);
}

int32 AFuelWorld::AddRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 KnockIdx, bool bEnabled)
{
	FFuelCollider C;
	C.Center = CenterCm;
	C.HalfExt = FVector(FMath::Max(RadiusCm, 6.f), FMath::Max(RadiusCm, 6.f), FMath::Max(HalfHeightCm, 6.f));
	C.YawRad = 0.f;
	C.bRound = true;
	C.ZMin = CenterCm.Z - C.HalfExt.Z;
	C.ZMax = CenterCm.Z + C.HalfExt.Z;
	C.BoundRadius = C.HalfExt.X;
	C.KnockIdx = KnockIdx;
	C.bEnabled = bEnabled;
	return Colliders.Add(C);
}

void AFuelWorld::RegisterPropCollider(UStaticMeshComponent* Comp)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const FVector Center = Xf.TransformPosition(LB.Origin);
	const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
	const float Yaw = FMath::DegreesToRadians(Xf.Rotator().Yaw);
	AddBoxCollider(Center, Half, Yaw, Center.Z - Half.Z, Center.Z + Half.Z);
}

void AFuelWorld::RegisterPropRoundCollider(UStaticMeshComponent* Comp, float RadiusCm)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const FVector Center = Xf.TransformPosition(LB.Origin);
	AddRoundCollider(Center, RadiusCm, LB.BoxExtent.Z * S.Z);
}

void AFuelWorld::RawRegisterKnockable(UInstancedStaticMeshComponent* ISM, UStaticMeshComponent* Comp, int32 InstanceIdx, const FTransform& WorldXf, float MassKg)
{
	UStaticMesh* SM = ISM ? ISM->GetStaticMesh() : (Comp ? Comp->GetStaticMesh() : nullptr);
	if (!SM) return;
	const FBoxSphereBounds LB = SM->GetBounds();
	const FVector S = WorldXf.GetScale3D().GetAbs();
	const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
	FFuelKnockable K;
	K.ISM = ISM;
	K.Comp = Comp;
	K.InstanceIdx = InstanceIdx;
	K.RestXf = WorldXf;
	K.Scale = WorldXf.GetScale3D();
	K.LocalCenterCm = LB.Origin;
	K.HalfExtCm = Half;
	K.RestCenter = WorldXf.TransformPosition(LB.Origin);
	K.RestQ = WorldXf.GetRotation();
	K.CurCenter = K.RestCenter;
	K.CurQ = K.RestQ;
	K.MassKg = MassKg;
	const int32 KnockIdx = Knockables.Add(K);
	const float YawRad = FMath::DegreesToRadians(WorldXf.Rotator().Yaw);
	const int32 ColIdx = AddBoxCollider(K.RestCenter, Half, YawRad, K.RestCenter.Z - Half.Z, K.RestCenter.Z + Half.Z, KnockIdx);
	Knockables[KnockIdx].ColliderIdx = ColIdx;
}

void AFuelWorld::RegisterPropKnockable(UStaticMeshComponent* Comp, float MassKg)
{
	if (!Comp) return;
	RawRegisterKnockable(nullptr, Comp, -1, Comp->GetComponentTransform(), MassKg);
}

void AFuelWorld::RegisterISMColliders(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, bool bRound, float RoundRadiusCm, float RoundFactor)
{
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return;
	const FBoxSphereBounds LB = ISM->GetStaticMesh()->GetBounds();
	for (const FTransform& T : Xf)
	{
		const FVector S = T.GetScale3D().GetAbs();
		const FVector C = T.TransformPosition(LB.Origin);
		if (bRound)
		{
			const float R = RoundRadiusCm > 0.f ? RoundRadiusCm * FMath::Max(S.X, S.Y) : RoundFactor * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
			AddRoundCollider(C, R, LB.BoxExtent.Z * S.Z);
		}
		else
		{
			const FVector Half(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y, LB.BoxExtent.Z * S.Z);
			const float Yaw = FMath::DegreesToRadians(T.Rotator().Yaw);
			AddBoxCollider(C, Half, Yaw, C.Z - Half.Z, C.Z + Half.Z);
		}
	}
}

void AFuelWorld::RegisterISMKnockables(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float MassKg)
{
	if (!ISM) return;
	for (int32 I = 0; I < Xf.Num(); ++I) RawRegisterKnockable(ISM, nullptr, I, Xf[I], MassKg);
}

void AFuelWorld::RegisterRockISM(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, int32 MaxCirclesPerInstance)
{
	using namespace FuelWorldLocal;
	if (!ISM || !ISM->GetStaticMesh() || Xf.Num() == 0) return;
	UStaticMesh* SM = ISM->GetStaticMesh();
	const FBoxSphereBounds LB = SM->GetBounds();
	const FStaticMeshRenderData* RD = SM->GetRenderData();
	const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
	// Cooked (Shipping) builds strip CPU vertex data unless the static mesh asset has AllowCPUAccess=true: the buffer
	// then still reports NumVertices > 0 while GetVertexData() is null -> VertexPosition() would fault. Require both.
	++DiagRockMeshes;
	DiagRockInstances += Xf.Num();
	DiagRockVerts += PB ? (int32)PB->GetNumVertices() : 0;
	if (PB && !PB->GetVertexData())
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] RockISM %s: CPU vertex data stripped in this build (enable AllowCPUAccess on the mesh asset) - footprint colliders skipped"), *SM->GetName());
		DiagRockNoCpuData += Xf.Num();
		PB = nullptr;
	}
	const float HalfZ = FMath::Max(LB.BoxExtent.Z, 50.f);
	TArray<FFootCircle> Foot;
	int32 Emitted = 0, TotalCircles = 0;
	for (const FTransform& T : Xf)
	{
		RockFootprintCircles(T, LB, PB, MaxCirclesPerInstance, Foot);
		if (Foot.Num() == 0) continue; // fully buried under the carved terrain -> nothing to collide with
		const FVector S = T.GetScale3D().GetAbs();
		const float ScaleXY = FMath::Max(S.X, S.Y);
		++Emitted;
		TotalCircles += Foot.Num();
		for (const FFootCircle& F : Foot)
		{
			AddRoundCollider(T.TransformPosition(FVector(F.X, F.Y, LB.Origin.Z)), F.R * ScaleXY, HalfZ * S.Z);
		}
	}
	DiagRockCircles += TotalCircles;
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RockISM %s: instances=%d emitted=%d totalCircles=%d (mesh half %.0f x %.0f, verts=%u)"),
		*SM->GetName(), Xf.Num(), Emitted, TotalCircles, LB.BoxExtent.X, LB.BoxExtent.Y, PB ? PB->GetNumVertices() : 0u);
}

void AFuelWorld::NudgeRocksClearOfRoute(TArray<FTransform>& Xf, const TCHAR* MeshName, int32 MaxCirclesPerInstance, float LaneClearCm)
{
	using namespace FuelWorldLocal;
	if (Xf.Num() == 0) return;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, MeshPath(MeshName));
	if (!SM) return;
	const FBoxSphereBounds LB = SM->GetBounds();
	const FStaticMeshRenderData* RD = SM->GetRenderData();
	const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
	if (PB && !PB->GetVertexData()) PB = nullptr; // stripped CPU vertex data in cooked builds -> skip nudging (and never dereference)
	const auto& T0 = FFuelTracks::Get(0);
	const int32 NS = T0.Samples.Num();
	if (NS < 2) return;
	TArray<FFootCircle> Foot;
	int32 Moved = 0;
	float MaxPush = 0.f;
	for (FTransform& T : Xf)
	{
		float PushTotal = 0.f;
		for (int32 Iter = 0; Iter < 14; ++Iter)
		{
			RockFootprintCircles(T, LB, PB, MaxCirclesPerInstance, Foot);
			if (Foot.Num() == 0) break;
			const FVector S = T.GetScale3D().GetAbs();
			const float ScaleXY = FMath::Max(S.X, S.Y);
			const FVector O = T.GetLocation();
			float MinGap = 1e9f;
			FVector NearP = T0.Samples[0];
			for (int32 Sg = 0; Sg < NS - 1; ++Sg)
			{
				const FVector& A = T0.Samples[Sg];
				const FVector& B = T0.Samples[Sg + 1];
				const FVector Mid = (A + B) * 0.5f;
				if (FVector::Dist2D(Mid, O) > 9000.f) continue; // route segment too far away to touch this slab
				for (int32 K = 0; K <= 4; ++K)
				{
					const FVector P = FMath::Lerp(A, B, K * 0.25f);
					for (const FFootCircle& F : Foot)
					{
						const FVector C = T.TransformPosition(FVector(F.X, F.Y, LB.Origin.Z));
						const float Gap = FVector::Dist2D(P, C) - F.R * ScaleXY;
						if (Gap < MinGap) { MinGap = Gap; NearP = P; }
					}
				}
			}
			if (MinGap >= LaneClearCm) break;
			FVector Dir(O.X - NearP.X, O.Y - NearP.Y, 0.f);
			if (!Dir.Normalize())
			{
				const int32 NearIdx = FFuelTracks::NearestSampleIndex(0, FVector(NearP.X, NearP.Y, 0.f));
				const int32 J0 = FMath::Max(NearIdx - 1, 0), J1 = FMath::Min(NearIdx + 1, NS - 1);
				const FVector Tan = (T0.Samples[J1] - T0.Samples[J0]).GetSafeNormal2D();
				Dir = FVector(-Tan.Y, Tan.X, 0.f);
			}
			const float Step = FMath::Clamp(LaneClearCm - MinGap + 45.f, 45.f, 700.f);
			T.AddToTranslation(Dir * Step);
			PushTotal += Step;
		}
		if (PushTotal > 0.f)
		{
			++Moved;
			MaxPush = FMath::Max(MaxPush, PushTotal);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RockNudge %s: moved=%d/%d maxPush=%.1fm laneClear=%.0fcm"), MeshName, Moved, Xf.Num(), MaxPush * 0.01f, LaneClearCm);
}

void AFuelWorld::RegisterGantryLegs(UStaticMeshComponent* Comp, float HalfSpanM, float LegHalfXM, float LegHalfYM, float LegHeightM)
{
	if (!Comp) return;
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const float K = (S.X + S.Y + S.Z) / 3.f;
	const float Yaw = FMath::DegreesToRadians(Xf.Rotator().Yaw);
	const float HalfZ = LegHeightM * 50.f * K;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const FVector Local(0.f, Side * HalfSpanM * 100.f * K, HalfZ);
		const FVector W = Xf.TransformPosition(Local);
		AddBoxCollider(W, FVector(LegHalfXM * 100.f * K, LegHalfYM * 100.f * K, HalfZ), Yaw, W.Z - HalfZ, W.Z + HalfZ);
	}
}

void AFuelWorld::RegisterBillboardPosts(UStaticMeshComponent* Comp)
{
	if (!Comp || !Comp->GetStaticMesh()) return;
	const FBoxSphereBounds LB = Comp->GetStaticMesh()->GetBounds();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector S = Xf.GetScale3D().GetAbs();
	const float K = (S.X + S.Y + S.Z) / 3.f;
	const float HalfZ = LB.BoxExtent.Z * S.Z;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		for (int32 Row = 0; Row < 2; ++Row)
		{
			const float F = Row == 0 ? 0.55f : 0.72f;
			const FVector Local(LB.Origin.X, LB.Origin.Y + Side * LB.BoxExtent.Y * F, 0.f);
			const FVector W = Xf.TransformPosition(Local);
			const float BaseZ = Comp->GetComponentLocation().Z;
			AddRoundCollider(FVector(W.X, W.Y, BaseZ + HalfZ), 44.f * K, HalfZ);
		}
	}
}

void AFuelWorld::ApplyKnockableTransform(FFuelKnockable& K, const FVector& CenterCm, const FQuat& Q)
{
	// The body rotates around its geometric centre; the mesh pivot sits at -LocalCenter from it.
	const FVector Pivot = CenterCm - Q.RotateVector(K.LocalCenterCm * K.Scale);
	const FTransform Xf(Q, Pivot, K.Scale);
	if (K.ISM && K.ISM->IsValidInstance(K.InstanceIdx))
	{
		K.ISM->UpdateInstanceTransform(K.InstanceIdx, Xf, true, true, true);
	}
	else if (K.Comp)
	{
		K.Comp->SetWorldTransform(Xf, false, nullptr, ETeleportType::None);
	}
}

void AFuelWorld::ResetKnockables()
{
	for (FFuelKnockable& K : Knockables)
	{
		K.bActive = false;
		K.bSettled = false;
		K.CurCenter = K.RestCenter;
		K.CurQ = K.RestQ;
		K.LinVel = FVector::ZeroVector;
		K.AngVel = FVector::ZeroVector;
		if (Colliders.IsValidIndex(K.ColliderIdx)) Colliders[K.ColliderIdx].bEnabled = true;
		if (K.ISM && K.ISM->IsValidInstance(K.InstanceIdx)) K.ISM->UpdateInstanceTransform(K.InstanceIdx, K.RestXf, true, true, true);
		else if (K.Comp) K.Comp->SetWorldTransform(K.RestXf, false, nullptr, ETeleportType::None);
	}
}

void AFuelWorld::LogCollidersNear(const FVector& FromCm, float RadiusCm) const
{
	int32 N = 0;
	for (int32 I = 0; I < Colliders.Num(); ++I)
	{
		const FFuelCollider& C = Colliders[I];
		const float D = FVector::Dist2D(FromCm, C.Center);
		if (D > RadiusCm) continue;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace]   col#%d center=(%.0f,%.0f,%.0f) half=(%.0f,%.0f,%.0f) yaw=%.0f round=%d knock=%d en=%d dist=%.0f"),
			I, C.Center.X, C.Center.Y, C.Center.Z, C.HalfExt.X, C.HalfExt.Y, C.HalfExt.Z, FMath::RadiansToDegrees(C.YawRad), C.bRound ? 1 : 0, C.KnockIdx, C.bEnabled ? 1 : 0, D);
		++N;
		if (N >= 36) break;
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace]   ... %d colliders within %.0f cm of (%.0f,%.0f)"), N, RadiusCm, FromCm.X, FromCm.Y);
}

void AFuelWorld::LogRouteClearance(float RoadHalfWidthM, float VehicleHalfWidthM) const
{
	using namespace FuelWorldLocal;
	FSinaiRouteSampler RS;
	RS.Init();
	const auto& T = FFuelTracks::Get(0);
	const int32 NS = T.Samples.Num();
	if (NS < 2) return;
	const float RoadCm = RoadHalfWidthM * 100.f;
	const float LaneCm = (RoadHalfWidthM + VehicleHalfWidthM) * 100.f;
	// 2D gap between a world point and the collider footprint (0 = point inside the footprint).
	auto GapToCollider = [](const FFuelCollider& C, const FVector& P) -> float
	{
		if (C.bRound) return FMath::Max(0.f, FVector::Dist2D(P, C.Center) - C.HalfExt.X);
		const float Sn = FMath::Sin(C.YawRad), Cs = FMath::Cos(C.YawRad);
		const FVector D = P - C.Center;
		const float LX = D.X * Cs + D.Y * Sn;
		const float LY = -D.X * Sn + D.Y * Cs;
		const float DX = FMath::Max(FMath::Abs(LX) - C.HalfExt.X, 0.f);
		const float DY = FMath::Max(FMath::Abs(LY) - C.HalfExt.Y, 0.f);
		return FMath::Sqrt(DX * DX + DY * DY);
	};
	int32 Blocked = 0, Tight = 0, Checked = 0;
	for (int32 I = 0; I < Colliders.Num(); ++I)
	{
		const FFuelCollider& C = Colliders[I];
		if (!C.bEnabled) continue;
		++Checked;
		float BestD = 1e9f;
		int32 BestS = -1;
		for (int32 S = 0; S < NS - 1; ++S)
		{
			const FVector& A = T.Samples[S];
			const FVector& B = T.Samples[S + 1];
			const FVector Mid = (A + B) * 0.5f;
			const float SegHalf = FVector::Dist2D(A, B) * 0.5f;
			if (FVector::Dist2D(Mid, C.Center) > SegHalf + C.BoundRadius + LaneCm + 200.f) continue;
			for (int32 K = 0; K <= 4; ++K)
			{
				const FVector P = FMath::Lerp(A, B, K * 0.25f);
				const float D = GapToCollider(C, P);
				if (D < BestD) { BestD = D; BestS = S; }
			}
		}
		if (BestS < 0 || BestD >= LaneCm) continue;
		int32 Stage = 0;
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
		{
			if (BestS >= RS.GateSample[K]) Stage = K;
		}
		const float AtM = T.SampleDistances[BestS] - RS.StageStartDist(Stage);
		// BLOCK = footprint overlaps the road surface itself (gap < road half width); EDGE = just off the road edge but
		// still within reach of a car hugging the edge (gap < road half + vehicle half).
		const bool bBlock = BestD < RoadCm;
		if (bBlock) ++Blocked; else ++Tight;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] RouteClear: %s col#%d cell=%s c=(%.0f,%.0f,%.0f) half=(%.0f,%.0f,%.0f) yaw=%.0f round=%d knock=%d sample=%d stage=%d atM=%.1f gap=%.0fcm"),
			bBlock ? TEXT("BLOCK") : TEXT("EDGE"), I, *FFuelTerrain::SinaiGridNameCm(C.Center.X, C.Center.Y), C.Center.X, C.Center.Y, C.Center.Z, C.HalfExt.X, C.HalfExt.Y, C.HalfExt.Z,
			FMath::RadiansToDegrees(C.YawRad), C.bRound ? 1 : 0, C.KnockIdx, BestS, Stage + 1, AtM, BestD);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RouteClear summary: checked=%d blocked=%d edge=%d road=%.0fcm lane=%.0fcm"), Checked, Blocked, Tight, RoadCm, LaneCm);
}

int32 AFuelWorld::CountKnockedProps() const
{
	int32 N = 0;
	for (const FFuelKnockable& K : Knockables)
	{
		if (K.bActive || K.bSettled) ++N;
	}
	return N;
}

bool AFuelWorld::GetNearestKnockableInfo(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, FQuat& OutRot) const
{
	float Best = MaxDistCm * MaxDistCm;
	int32 BestI = -1;
	for (int32 I = 0; I < Knockables.Num(); ++I)
	{
		const float D2 = FVector::DistSquared2D(FromCm, Knockables[I].CurCenter);
		if (D2 < Best) { Best = D2; BestI = I; }
	}
	if (BestI < 0) return false;
	OutCenterCm = Knockables[BestI].CurCenter;
	OutRot = Knockables[BestI].CurQ;
	return true;
}

void AFuelWorld::KnockProp(int32 KnockIdx, const FVector& Normal, float ImpactCmS, const FVector& ContactCm, const FVector& VehicleVelCmS)
{
	if (!Knockables.IsValidIndex(KnockIdx)) return;
	FFuelKnockable& K = Knockables[KnockIdx];
	if (K.bActive || K.bSettled) return;
	K.bActive = true;
	if (Colliders.IsValidIndex(K.ColliderIdx)) Colliders[K.ColliderIdx].bEnabled = false;
	// Lighter props fly further; the car keeps most of its momentum.
	const float Lightness = FMath::Clamp(45.f / FMath::Max(K.MassKg, 8.f), 0.45f, 1.35f);
	FVector V = VehicleVelCmS * 0.78f + Normal * FMath::Clamp(ImpactCmS * 0.5f, 160.f, 900.f) * Lightness;
	V.Z = FMath::Clamp(120.f + ImpactCmS * 0.30f, 160.f, 720.f) * Lightness;
	K.LinVel = V;
	const FVector Travel = VehicleVelCmS.GetSafeNormal2D();
	FVector SpinAxis = FVector::CrossProduct(FVector::UpVector, Travel.IsNearlyZero() ? -Normal : Travel).GetSafeNormal();
	SpinAxis = (SpinAxis + FVector(FMath::FRandRange(-0.25f, 0.25f), FMath::FRandRange(-0.25f, 0.25f), FMath::FRandRange(-0.30f, 0.30f))).GetSafeNormal();
	if (SpinAxis.IsNearlyZero()) SpinAxis = FVector::RightVector;
	const float Spin = FMath::Clamp(1.4f + ImpactCmS * 0.05f, 2.0f, 10.f) * Lightness;
	K.AngVel = SpinAxis * Spin;
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector Off(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(10.f, 60.f));
		const FVector PV = K.LinVel * 0.18f + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(40.f, 130.f));
		SpawnDustPuff(ContactCm + Off, PV, FMath::FRandRange(0.6f, 1.1f), 26.f, FMath::FRandRange(130.f, 210.f));
	}
}

void AFuelWorld::UpdateKnockables(float Dt)
{
	if (Dt <= 0.f || Knockables.Num() == 0) return;
	for (FFuelKnockable& K : Knockables)
	{
		if (!K.bActive) continue;
		K.LinVel.Z -= 980.f * Dt;
		K.LinVel *= FMath::Exp(-0.10f * Dt);
		K.AngVel *= FMath::Exp(-0.45f * Dt);
		FVector C = K.CurCenter + K.LinVel * Dt;
		const float W = K.AngVel.Size();
		if (W > 1e-4f)
		{
			const FQuat DQ(K.AngVel / W, W * Dt);
			K.CurQ = (DQ * K.CurQ).GetNormalized();
		}
		// Half height of the oriented box along world Z: gives the lowest corner so tumbling props rest on the ground.
		const FVector QX = K.CurQ.RotateVector(FVector::ForwardVector);
		const FVector QY = K.CurQ.RotateVector(FVector::RightVector);
		const FVector QZ = K.CurQ.RotateVector(FVector::UpVector);
		const float EZ = FMath::Abs(QX.Z) * K.HalfExtCm.X + FMath::Abs(QY.Z) * K.HalfExtCm.Y + FMath::Abs(QZ.Z) * K.HalfExtCm.Z;
		const bool bSinai = FFuelTerrain::IsSinaiX(C.X);
		const float GZ = bSinai ? FFuelTerrain::SinaiMeshHeightCm(C.X, C.Y) : FFuelTerrain::HeightCm(C.X, C.Y);
		const float RestZ = GZ + EZ;
		if (C.Z <= RestZ)
		{
			C.Z = RestZ;
			if (K.LinVel.Z < 0.f)
			{
				const float Impact = -K.LinVel.Z;
				K.LinVel.Z = Impact * 0.26f;
				K.LinVel.X *= 0.70f;
				K.LinVel.Y *= 0.70f;
				K.AngVel *= 0.62f;
				if (Impact > 180.f && bSinai)
				{
					SpawnDustPuff(FVector(C.X, C.Y, GZ + 14.f), FVector(K.LinVel.X * 0.2f, K.LinVel.Y * 0.2f, 70.f), 0.8f, 38.f, 170.f);
				}
			}
			const float Fr = FMath::Exp(-2.4f * Dt);
			K.LinVel.X *= Fr;
			K.LinVel.Y *= Fr;
			K.AngVel *= FMath::Exp(-1.9f * Dt);
			if (K.LinVel.SizeSquared2D() < 900.f && FMath::Abs(K.LinVel.Z) < 55.f && K.AngVel.SizeSquared() < 0.16f)
			{
				K.bActive = false;
				K.bSettled = true;
				K.LinVel = FVector::ZeroVector;
				K.AngVel = FVector::ZeroVector;
			}
		}
		K.CurCenter = C;
		ApplyKnockableTransform(K, K.CurCenter, K.CurQ);
	}
}

AFuelWorld::FFuelVehicleHit AFuelWorld::ResolveVehicleCollisions(FVector& PosM, FVector& VelM, FVector& OmegaW, const FQuat& RotQ,
	float HalfWidthM, float FrontM, float RearM, float MassKg)
{
	FFuelVehicleHit Hit;
	if (Colliders.Num() == 0) return Hit;
	const float CarRadiusCm = FMath::Clamp(HalfWidthM, 0.55f, 1.35f) * 100.f * 0.90f;
	const FVector PosCm = PosM * 100.f;
	const FVector VelCm = VelM * 100.f;
	FVector Fwd = RotQ.GetForwardVector();
	Fwd.Z = 0.f;
	if (!Fwd.Normalize()) Fwd = FVector::ForwardVector;
	const float Offsets[3] = { FrontM * 100.f * 0.62f, 0.f, RearM * 100.f * 0.62f };
	const float CarZLow = PosCm.Z - 85.f;
	const float CarZHigh = PosCm.Z + 105.f;
	const float ReachExtra = FMath::Max(FMath::Abs(FrontM), FMath::Abs(RearM)) * 100.f;

	float BestPen = 0.f;
	FVector BestNormal = FVector::ZeroVector;
	int32 BestCol = -1;
	FVector BestContact = FVector::ZeroVector;

	for (int32 CI = 0; CI < Colliders.Num(); ++CI)
	{
		const FFuelCollider& C = Colliders[CI];
		if (!C.bEnabled) continue;
		if (C.ZMax < CarZLow || C.ZMin > CarZHigh) continue;
		const float DX = PosCm.X - C.Center.X;
		const float DY = PosCm.Y - C.Center.Y;
		const float Reach = C.BoundRadius + CarRadiusCm + ReachExtra;
		if (DX * DX + DY * DY > Reach * Reach) continue;
		for (int32 W = 0; W < 3; ++W)
		{
			const FVector Circle = PosCm + Fwd * Offsets[W];
			float Pen = 0.f;
			FVector N = FVector::ZeroVector;
			FVector Contact = FVector::ZeroVector;
			if (C.bRound)
			{
				const float R = C.HalfExt.X;
				const float EX = Circle.X - C.Center.X;
				const float EY = Circle.Y - C.Center.Y;
				const float D2 = EX * EX + EY * EY;
				const float Sum = R + CarRadiusCm;
				if (D2 >= Sum * Sum) continue;
				const float D = FMath::Sqrt(D2);
				if (D > 1.f)
				{
					N = FVector(EX / D, EY / D, 0.f);
					Pen = Sum - D;
					Contact = FVector(C.Center.X + N.X * R, C.Center.Y + N.Y * R, 0.f);
				}
				else
				{
					N = Fwd;
					Pen = Sum;
					Contact = FVector(C.Center.X, C.Center.Y, 0.f);
				}
			}
			else
			{
				const float cs = FMath::Cos(C.YawRad);
				const float sn = FMath::Sin(C.YawRad);
				const float RX = Circle.X - C.Center.X;
				const float RY = Circle.Y - C.Center.Y;
				// world -> collider local (inverse yaw)
				const float LX = RX * cs + RY * sn;
				const float LY = -RX * sn + RY * cs;
				const float HX = C.HalfExt.X;
				const float HY = C.HalfExt.Y;
				const float QX = FMath::Clamp(LX, -HX, HX);
				const float QY = FMath::Clamp(LY, -HY, HY);
				const float DiffX = LX - QX;
				const float DiffY = LY - QY;
				const float D2 = DiffX * DiffX + DiffY * DiffY;
				float NLX = 0.f, NLY = 0.f;
				if (D2 > 1.f)
				{
					if (D2 >= CarRadiusCm * CarRadiusCm) continue;
					const float D = FMath::Sqrt(D2);
					NLX = DiffX / D;
					NLY = DiffY / D;
					Pen = CarRadiusCm - D;
				}
				else
				{
					// Circle centre is inside the box: leave through the nearest face.
					const float PX = HX - FMath::Abs(LX);
					const float PY = HY - FMath::Abs(LY);
					if (PX < PY) { NLX = LX >= 0.f ? 1.f : -1.f; Pen = PX + CarRadiusCm; }
					else { NLY = LY >= 0.f ? 1.f : -1.f; Pen = PY + CarRadiusCm; }
				}
				// local -> world (forward yaw)
				N = FVector(NLX * cs - NLY * sn, NLX * sn + NLY * cs, 0.f);
				Contact = FVector(C.Center.X + QX * cs - QY * sn, C.Center.Y + QX * sn + QY * cs, 0.f);
			}
			if (Pen > BestPen)
			{
				BestPen = Pen;
				BestNormal = N;
				BestCol = CI;
				BestContact = Contact;
			}
		}
	}
	if (BestCol < 0 || BestPen <= 0.f || BestNormal.IsNearlyZero()) return Hit;

	FFuelCollider& C = Colliders[BestCol];
	BestContact.Z = FMath::Clamp(PosCm.Z - 5.f, C.ZMin, C.ZMax);

	// Push the chassis out of the collider.
	PosM += BestNormal * (BestPen * 0.01f);
	const FVector ContactM = BestContact * 0.01f;
	const FVector R = ContactM - PosM;
	const FVector Vc = VelM + FVector::CrossProduct(OmegaW, R);
	const float Vn = FVector::DotProduct(Vc, BestNormal);
	const float ImpactMps = FMath::Max(0.f, -Vn);
	Hit.ImpactMps = ImpactMps;
	if (Vn >= 0.f) return Hit;

	if (C.KnockIdx >= 0 && Knockables.IsValidIndex(C.KnockIdx))
	{
		// Small knockable prop: launch it and let the car carry on with a small speed penalty.
		const float PropMass = Knockables[C.KnockIdx].MassKg;
		KnockProp(C.KnockIdx, BestNormal, ImpactMps * 100.f, BestContact, VelCm);
		const float Slow = FMath::Clamp(PropMass / (PropMass + MassKg) * 0.55f, 0.01f, 0.30f);
		VelM *= (1.f - Slow);
		OmegaW.Z += FMath::Clamp(FVector::CrossProduct(R, BestNormal).Z, -1.f, 1.f) * ImpactMps * 0.02f;
		Hit.bPropKnocked = true;
		if (ImpactMps > 2.f)
		{
			for (int32 I = 0; I < 2; ++I)
			{
				SpawnDustPuff(BestContact + FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-25.f, 25.f), 20.f),
					VelCm * 0.15f + FVector(FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(50.f, 140.f)), 0.8f, 26.f, 150.f);
			}
		}
	}
	else
	{
		// Solid collider: bounce, scrub speed and (for off-centre hits) spin the car.
		const float Restitution = 0.22f;
		const FVector Vt = Vc - BestNormal * Vn;
		VelM -= BestNormal * ((1.f + Restitution) * Vn);
		VelM -= Vt * 0.12f;
		const FVector TorqueImp = FVector::CrossProduct(R, BestNormal) * (ImpactMps * MassKg * 0.20f);
		const FVector TorqueLocal = RotQ.UnrotateVector(TorqueImp);
		const float InertiaScalar = FMath::Max(MassKg * 1.5f, 100.f);
		FVector DL = RotQ.RotateVector(TorqueLocal / InertiaScalar);
		const float DLMax = 2.4f;
		if (DL.SizeSquared() > DLMax * DLMax) DL = DL.GetSafeNormal() * DLMax;
		OmegaW += DL;
		Hit.bStaticHit = true;
		if (ImpactMps > 3.f)
		{
			const int32 Puffs = 3 + FMath::Clamp((int32)(ImpactMps * 0.25f), 0, 4);
			for (int32 I = 0; I < Puffs; ++I)
			{
				const FVector PV = BestNormal * FMath::FRandRange(60.f, 220.f) + VelCm * 0.12f + FVector(0.f, 0.f, FMath::FRandRange(60.f, 200.f));
				SpawnDustPuff(BestContact + FVector(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(5.f, 40.f)),
					PV, FMath::FRandRange(0.6f, 1.1f), 34.f, FMath::FRandRange(170.f, 280.f));
			}
		}
	}
	return Hit;
}