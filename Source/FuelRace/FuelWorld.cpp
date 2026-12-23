#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelPrimeMap.h"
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
#include "Components/VolumetricCloudComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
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
	FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		S.ReplaceInline(TEXT("."), TEXT(""));
		return S;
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

	namespace
	{
		// Astronomical sun position for a 24h clock (low-precision NOAA/meeus-style formula used by Simple Day/Night Cycle):
		// hour angle H = (Hour - 12) * 15 deg; sin(elev) = sin(lat) sin(dec) + cos(lat) cos(dec) cos(H);
		// azimuth from north, clockwise (+X east, +Y north, +Z up).  OutDirToSun points from the ground toward the sun.
		void SunDirectionFromHour(float Hour, float LatitudeDeg, float DeclDeg, FVector& OutDirToSun, float& OutElevDeg)
		{
			const float H = FMath::DegreesToRadians((Hour - 12.f) * 15.f);
			const float Lat = FMath::DegreesToRadians(LatitudeDeg);
			const float Dec = FMath::DegreesToRadians(DeclDeg);
			const float SinElev = FMath::Clamp(FMath::Sin(Lat) * FMath::Sin(Dec) + FMath::Cos(Lat) * FMath::Cos(Dec) * FMath::Cos(H), -1.f, 1.f);
			const float Elev = FMath::Asin(SinElev);
			const float CosAz = FMath::Clamp((FMath::Sin(Dec) - SinElev * FMath::Sin(Lat)) / FMath::Max(1e-4f, FMath::Cos(Elev) * FMath::Cos(Lat)), -1.f, 1.f);
			float Az = FMath::Acos(CosAz);
			if (H > 0.f) Az = 2.f * PI - Az; // afternoon -> western sky
			OutDirToSun = FVector(FMath::Cos(Elev) * FMath::Sin(Az), FMath::Cos(Elev) * FMath::Cos(Az), FMath::Sin(Elev));
			OutElevDeg = FMath::RadiansToDegrees(Elev);
		}

		// Deterministic per-day, per-4h-slot weather pick (Sinai: Clear / Sandstorm / Thunder; no blizzard in the desert).
		EFuelWeather PickAutoWeather(int32 SlotStartHour, int32 InDayIndex)
		{
			uint32 Hash = ::GetTypeHash(InDayIndex * 2654435761u + SlotStartHour * 40503u + 0x5bd1e995u);
			Hash ^= Hash >> 13; Hash *= 0x85ebca6bu; Hash ^= Hash >> 16;
			const float R = static_cast<float>(Hash & 0xffffu) / 65535.f;
			switch (SlotStartHour)
			{
			case 0: return EFuelWeather::Clear;                                              // 00-04 clear desert night
			case 4: return R < 0.10f ? EFuelWeather::Sandstorm : EFuelWeather::Clear;        // 04-08 dawn haze
			case 8: return R < 0.78f ? EFuelWeather::Clear : (R < 0.93f ? EFuelWeather::Sandstorm : EFuelWeather::Thunder);   // 08-12
			case 12: return R < 0.52f ? EFuelWeather::Clear : (R < 0.82f ? EFuelWeather::Sandstorm : EFuelWeather::Thunder);  // 12-16 afternoon khamsin
			case 16: return R < 0.50f ? EFuelWeather::Clear : (R < 0.72f ? EFuelWeather::Sandstorm : EFuelWeather::Thunder);  // 16-20
			default: return R < 0.72f ? EFuelWeather::Clear : EFuelWeather::Thunder;         // 20-24 evening storms
			}
		}
	}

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
}

AFuelWorld::AFuelWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	SunLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunLight"));
	SunLight->SetupAttachment(SceneRoot);
	SunLight->SetMobility(EComponentMobility::Movable);
	SunLight->SetRelativeRotation(FRotator(-21.f, -58.f, 0.f));
	SunLight->SetIntensity(8.5f);
	SunLight->SetAtmosphereSunLight(true);
	SunLight->SetCastShadows(true);

	// Night fill / moon: opposite the sun, no atmosphere coupling, fades in as the sun drops below the horizon.
	MoonLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("MoonLight"));
	MoonLight->SetupAttachment(SceneRoot);
	MoonLight->SetMobility(EComponentMobility::Movable);
	MoonLight->SetRelativeRotation(FRotator(-48.f, 118.f, 0.f));
	MoonLight->SetIntensity(0.f);
	MoonLight->SetLightColor(FLinearColor(0.52f, 0.67f, 1.f));
	MoonLight->SetAtmosphereSunLight(false);
	MoonLight->SetCastShadows(true);
	MoonLight->SetVisibility(false);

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
	// P4 depth layering: second fog layer = long-range suspended haze (slow height falloff) above the ground dust layer;
	// directional inscattering = warm forward-scattered glow toward the sun so back-lit dune ridges separate from shadowed sand.
	HeightFog->SetSecondFogDensity(0.0001f);
	HeightFog->SetSecondFogHeightFalloff(0.0012f);
	HeightFog->SetSecondFogHeightOffset(0.f);
	HeightFog->SetDirectionalInscatteringExponent(12.f);
	HeightFog->SetDirectionalInscatteringStartDistance(5000.f);
	HeightFog->SetDirectionalInscatteringColor(FLinearColor(0.85f, 0.72f, 0.55f));

	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->bUnbound = true;

	// P10: volumetric cloud deck (engine sample material, physically lit by SunLight + SkyAtmosphere). Defaults are the
	// desert fair-weather deck; UpdateWeatherVisuals re-tints / thickens it per weather and time of day.
	CloudLayer = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("CloudLayer"));
	CloudLayer->SetupAttachment(SceneRoot);
	CloudLayer->SetMobility(EComponentMobility::Movable);
	CloudLayer->LayerBottomAltitude = 4.2f;      // km - keeps the deck well above the 1.2 km dunes / 2 km mesas
	CloudLayer->LayerHeight = 5.5f;              // km
	CloudLayer->TracingMaxDistance = 32.f;       // km - clouds only exist in the top band of the sky; saves samples
	CloudLayer->TracingStartMaxDistance = 250.f;
	CloudLayer->ShadowTracingDistance = 2.5f;    // km - short shadow rays (gives the self-shadowed cloud relief)
	CloudLayer->bUsePerSampleAtmosphericLightTransmittance = true; // orange / red clouds at sunset + blue night clouds
	CloudLayer->SkyLightCloudBottomOcclusion = 0.45f;
	CloudLayer->ViewSampleCountScale = 0.45f;    // perf: half the 96 base view samples still resolves the deck cleanly
	CloudLayer->ShadowViewSampleCountScale = 0.5f;
	CloudLayer->SetReflectionViewSampleCountScale(0.25f);       // cloud reflections: low sample scale (sky/water only)
	CloudLayer->SetShadowReflectionViewSampleCountScale(0.25f);
	CloudLayer->StopTracingTransmittanceThreshold = 0.002f;
}

void AFuelWorld::BeginPlay()
{
	Super::BeginPlay();
	if (!bManualBuild) BuildWorld();
}

const TArray<FVector>& AFuelWorld::GetCachePositions() const
{
	static const TArray<FVector> Empty;
	return PrimeMap ? PrimeMap->GetCachePositions() : Empty;
}

FVector AFuelWorld::GetCachePosition(int32 Index) const
{
	return PrimeMap ? PrimeMap->GetCachePosition(Index) : FVector::ZeroVector;
}

const TCHAR* AFuelWorld::BuildStepName(int32 Step)
{
	// Captions are ASCII & language-neutral (the loading screen shows them verbatim under the progress bar).
	switch (Step)
	{
	case 0: return TEXT("INITIALIZING RALLY DATA");
	case 1: return TEXT("PRIME RIDGE  //  TERRAIN & ROUTES");
	case 2: return TEXT("PRIME RIDGE  //  PROPS & CACHES");
	case 3: return TEXT("LIGHTING & ATMOSPHERE");
	case 4: return TEXT("SINAI  //  40 KM TERRAIN");
	case 5: return TEXT("SINAI  //  HORIZON & RED SEA");
	case 6: return TEXT("SINAI  //  RALLY ROAD RIBBON");
	case 7: return TEXT("SINAI  //  GROUND OVERLAYS");
	case 8: return TEXT("SINAI  //  STAGES, PROPS & FLAGS");
	case 9: return TEXT("SINAI  //  SCATTER & QA GRID");
	case 10: return TEXT("WEATHER & PARTICLE FX");
	default: return TEXT("FINALIZING SCENE");
	}
}

void AFuelWorld::BuildWorld()
{
	// Synchronous legacy path (automated capture tours): identical result to running every step back-to-back.
	for (int32 Step = 0; Step < NumBuildSteps(); ++Step) RunBuildStep(Step);
}

// P5: the former monolithic BuildWorld() split into 12 ordered steps so the interactive loading screen can advance
// its progress bar and repaint between the heavy phases (same order as before: prime -> lighting -> sinai -> fx).
void AFuelWorld::RunBuildStep(int32 Step)
{
	if (bWeatherBuilt) return;
	switch (Step)
	{
	case 0:
	{
		FFuelTracks::EnsureInit();
		ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
		ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
		ThunderSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Thunder.SFX_Thunder"));
		// Each map lives in its own actor / file: AFuelPrimeMap = Prime Ridge hub + Storm / Whiteout circuits,
		// AFuelSinaiMap = Sinai desert rally (Event 0). This actor only provides shared services (lighting, weather,
		// particles, sandstorm engine, prop material factory, scene-collision registry).
		if (UWorld* W = GetWorld())
		{
			if (!PrimeMap) PrimeMap = W->SpawnActor<AFuelPrimeMap>();
			if (!SinaiMap) SinaiMap = W->SpawnActor<AFuelSinaiMap>();
		}
		break;
	}
	case 1:
		if (PrimeMap)
		{
			const double T0 = FPlatformTime::Seconds();
			PrimeMap->Host = this;
			PrimeMap->BuildTerrain();
			const double T1 = FPlatformTime::Seconds();
			for (int32 I = 0; I < FFuelEvents::Count() && I < PrimeMap->RouteMeshes.Num(); ++I) PrimeMap->BuildRouteRibbon(I);
			const double T2 = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF Prime terrain %.2fs, route ribbons %.2fs"), T1 - T0, T2 - T1);
		}
		break;
	case 2:
		if (PrimeMap)
		{
			PrimeMap->BuildProps();
			PrimeMap->BuildCaches();
			PrimeMap->BuildScatter();
		}
		break;
	case 3:
		BuildLighting();
		break;
	case 4:
		if (SinaiMap)
		{
			SinaiMap->Host = this;
			SinaiMap->BuildTerrain();
			SinaiMap->BuildCorridorMesh();
		}
		break;
	case 5:
		if (SinaiMap)
		{
			const double T0 = FPlatformTime::Seconds();
			SinaiMap->BuildHorizonLand();
			const double T1 = FPlatformTime::Seconds();
			SinaiMap->BuildSea();
			const double T2 = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF Sinai horizon %.2fs, sea %.2fs"), T1 - T0, T2 - T1);
		}
		break;
	case 6:
		if (SinaiMap) SinaiMap->BuildRoad();
		break;
	case 7:
		if (SinaiMap) SinaiMap->BuildOverlays();
		break;
	case 8:
		if (SinaiMap) SinaiMap->BuildProps();
		break;
	case 9:
		if (SinaiMap)
		{
			const double T0 = FPlatformTime::Seconds();
			SinaiMap->BuildDecor();
			const double T1 = FPlatformTime::Seconds();
			if (FParse::Param(FCommandLine::Get(), TEXT("BuildDevGrid"))) SinaiMap->BuildDevGrid();
			const double T2 = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF Sinai decor %.2fs, devgrid %.2fs"), T1 - T0, T2 - T1);
		}
		break;
	case 10:
	{
		// Sandstorm engine + weather particles (puff pools / thunder sound are owned by this actor).
		BuildWeatherFX();
		BuildPuffPools();
		Sandstorm = NewObject<UFuelSandstormComponent>(this, TEXT("SandstormEngine"));
		AddInstanceComponent(Sandstorm);
		Sandstorm->RegisterComponent();
		Sandstorm->Build(this);
		break;
	}
	default:
	{
		// Finalize: 24h schedule hooks, initial clear weather, hide caches/route, flip bWeatherBuilt (Tick starts).
		{
			const TCHAR* CmdTxt = FCommandLine::Get();
			FParse::Value(CmdTxt, TEXT("DayMinutes="), DayMinutes);
			DayMinutes = FMath::Clamp(DayMinutes, 0.5f, 600.f);
			FParse::Value(CmdTxt, TEXT("StartHour="), TimeOfDayHours);
			TimeOfDayHours = FMath::Fmod(FMath::Max(0.f, TimeOfDayHours), 24.f);
			if (FParse::Param(CmdTxt, TEXT("NoDynamicWeather"))) bDynamicWeather = false;
			WeatherSlotIndex = FMath::FloorToInt(TimeOfDayHours / 4.f);
		}
		SetWeather(EFuelWeather::Clear, true);
		ShowRoute(-1);
		SetCachesVisible(false);
		bWeatherBuilt = true;
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] World built: %d terrain cells, %d props, %d scatter comps, %d caches, %d colliders (%d knockable props)."),
			FuelConst::TerrainCells, PropComponents.Num(), PrimeMap ? PrimeMap->NumScatterComponents() : 0, PrimeMap ? PrimeMap->NumCaches() : 0,
			Colliders.Num(), Knockables.Num());
		// Optional machine-readable diagnostics file for packaged (log-less) builds: `-AutoDiag=<absolute path>`.
		FString DiagPath;
		if (FParse::Value(FCommandLine::Get(), TEXT("AutoDiag="), DiagPath) && !DiagPath.IsEmpty())
		{
			const FString Text = FString::Printf(
				TEXT("colliders=%d knockables=%d rockMeshes=%d rockInstances=%d rockVerts=%d rockNoCpuData=%d rockCircles=%d\n"),
				Colliders.Num(), Knockables.Num(), DiagRockMeshes, DiagRockInstances, DiagRockVerts, DiagRockNoCpuData, DiagRockCircles);
			FFileHelper::SaveStringToFile(Text, *FPaths::ConvertRelativePathToFull(DiagPath));
		}
		break;
	}
	}
}

// =================================================================================================
// Map facades — the actual map content lives in FuelSinaiMap.cpp / FuelPrimeMap.cpp
// =================================================================================================
FVector AFuelWorld::SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir) const
{
	return SinaiMap ? SinaiMap->StagePointCm(Stage, Fraction, OutDir) : FVector::ZeroVector;
}

float AFuelWorld::SinaiStageLengthM(int32 Stage) const
{
	return SinaiMap ? SinaiMap->StageLengthM(Stage) : 0.f;
}

void AFuelWorld::SetDevGridVisible(bool bVisible)
{
	if (SinaiMap) SinaiMap->SetDevGridVisible(bVisible);
}

bool AFuelWorld::IsDevGridVisible() const
{
	return SinaiMap ? SinaiMap->IsDevGridVisible() : false;
}

void AFuelWorld::BuildLighting()
{
	FPostProcessSettings& S = PostProcess->Settings;
	S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.2f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.48f;
	S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.26f;
	S.bOverride_FilmSlope = true; S.FilmSlope = 0.9f;
	S.bOverride_FilmToe = true; S.FilmToe = 0.55f;
	S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.05, 1.05, 1.05, 1.0);
	S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.06, 1.06, 1.06, 1.0);
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = 0.0f;
	S.bOverride_MotionBlurMax = true; S.MotionBlurMax = 0.4f;
	// P1 clarity pass: stronger tonemapper sharpen, no film grain (grain read as mush over the sand at 1440p) and very low
	// chromatic fringe. FFuelGraphics::Apply() now runs TSR at its top history-update permutation + -0.4 mip bias at 4K.
	S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.02f;
	S.bOverride_Sharpen = true; S.Sharpen = 1.18f;
	S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.0f;
	S.bOverride_WhiteTemp = true; S.WhiteTemp = 6250.f;
	S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.12f;
	// ---- P3 3A cinematic grade: filmic tonemap with split-toned shadows (cool) / highlights (warm), optical sun flare,
	// tight exposure window so day / storm / sunset keep consistent contrast, SSAO contact grounding, Lumen quality.
	S.bOverride_LensFlareBokehSize = true; S.LensFlareBokehSize = 4.5f;
	S.bOverride_LensFlareThreshold = true; S.LensFlareThreshold = 8.0f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.58f;
	S.bOverride_BloomSizeScale = true; S.BloomSizeScale = 1.6f;
	S.bOverride_ToneCurveAmount = true; S.ToneCurveAmount = 1.0f;
	S.bOverride_ExpandGamut = true; S.ExpandGamut = 0.85f;
	S.bOverride_BlueCorrection = true; S.BlueCorrection = 0.7f;
	S.bOverride_FilmShoulder = true; S.FilmShoulder = 0.34f;
	S.bOverride_ColorGainShadows = true; S.ColorGainShadows = FVector4(0.94, 0.99, 1.07, 1.0);
	S.bOverride_ColorGainHighlights = true; S.ColorGainHighlights = FVector4(1.05, 1.0, 0.94, 1.0);
	S.bOverride_ColorSaturationShadows = true; S.ColorSaturationShadows = FVector4(0.94, 0.94, 0.98, 1.0);
	S.bOverride_AutoExposureMinBrightness = true; S.AutoExposureMinBrightness = 0.86f;
	S.bOverride_AutoExposureMaxBrightness = true; S.AutoExposureMaxBrightness = 1.15f;
	S.bOverride_AutoExposureSpeedUp = true; S.AutoExposureSpeedUp = 2.4f;
	S.bOverride_AutoExposureSpeedDown = true; S.AutoExposureSpeedDown = 1.6f;
	S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.68f;
	S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 120.f;
	S.bOverride_AmbientOcclusionQuality = true; S.AmbientOcclusionQuality = 100.f;
	// P10 perf: Lumen quality multipliers back to the engine default (1.0). The 1.5-2.0 bumps doubled final-gather and
	// reflection trace resolution (4x the rays) for detail TSR + the desert albedo never resolves; card detail stays 1.0.
	S.bOverride_LumenSceneDetail = true; S.LumenSceneDetail = 1.0f;
	S.bOverride_LumenSceneLightingQuality = true; S.LumenSceneLightingQuality = 1.0f;
	S.bOverride_LumenSceneViewDistance = true; S.LumenSceneViewDistance = 32000.f;
	S.bOverride_LumenFinalGatherQuality = true; S.LumenFinalGatherQuality = 1.0f;
	S.bOverride_LumenReflectionQuality = true; S.LumenReflectionQuality = 1.0f;

	// ---- P4 desert heat shimmer: full-screen post-process blendable (M_HeatHaze), weight fixed at 1 and effect
	// amount driven per frame through its "Strength" scalar (0 at night / rain -> identity pass-through).
	HeatHazeMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_HeatHaze.M_HeatHaze"));
	if (HeatHazeMat)
	{
		HeatHazeMID = UMaterialInstanceDynamic::Create(HeatHazeMat, this);
		HeatHazeMID->SetScalarParameterValue(TEXT("Strength"), 0.f);
		PostProcess->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, HeatHazeMID));
		UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] M_HeatHaze post-process blendable attached (weight=1, Strength MID)"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-ATMO] M_HeatHaze missing - desert heat shimmer disabled"));
	}

	// ---- P6 wind-driven terrain flow: MPC_FuelWind is sampled by M_SinaiTerrain (and any other material that opts in)
	// for ripple creep / gust sheets / saltation streaks / spindrift. The values are written every frame from the weather
	// wind vector inside UpdateWeatherVisuals, so the sandstorm particles and the ground share one wind. ----
	WindMPC = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/FuelRace/Materials/MPC_FuelWind.MPC_FuelWind"));
	if (WindMPC)
	{
		WindMPCInst = GetWorld() ? GetWorld()->GetParameterCollectionInstance(WindMPC) : nullptr;
		UE_LOG(LogTemp, Display, TEXT("[FR-WIND] MPC_FuelWind bound (%s)"), WindMPCInst ? TEXT("instance ok") : TEXT("instance FAILED"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-WIND] MPC_FuelWind missing - terrain sand flow disabled"));
	}

	// ---- P10 volumetric cloud deck: engine-provided "Simple Volumetric Cloud" sample material --------------------
	// /Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst (Epic's engine content, Volume-domain material with
	// Cloud_GlobalCoverage / Cloud_GlobalDensity / Cloud_AlbedoColor / StormClouds parameters). Wrapped in a MID so
	// UpdateWeatherVisuals can drive cloud amount + colour from the 24h weather state; lighting is physical
	// (SunLight + SkyAtmosphere transmittance), so sunset / night / storm colours follow automatically.
	CloudMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst"));
	if (CloudMat && CloudLayer)
	{
		CloudMID = UMaterialInstanceDynamic::Create(CloudMat, this);
		CloudLayer->SetMaterial(CloudMID);
		CloudLayer->SetVisibility(true);
		UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] VolumetricCloud bound: %s (bottom %.1f km, height %.1f km, trace %.0f km, viewScale %.2f)"),
			*CloudMat->GetName(), CloudLayer->LayerBottomAltitude, CloudLayer->LayerHeight, CloudLayer->TracingMaxDistance, CloudLayer->ViewSampleCountScale);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-ATMO] VolumetricCloud material missing (%s) - cloud deck disabled"), CloudMat ? TEXT("no component") : TEXT("asset not found"));
	}
}

void AFuelWorld::ShowRoute(int32 EventIdx)
{
	ActiveRouteView = EventIdx;
	// Sinai road network: shown for every Sinai event (Rally Raid / Endurance / Sprint Cup / Khamsin) and free-roam (-1).
	if (SinaiMap)
	{
		SinaiMap->SetRoadVisible(EventIdx == -1 || FFuelTracks::IsSinaiEvent(EventIdx));
		// Only the active event's ribbon is built: drawing all four routes at once made overlapping ribbons z-fight (black streaks).
		SinaiMap->BuildRoadForEvent(FFuelTracks::IsSinaiEvent(EventIdx) ? EventIdx : 0);
		SinaiMap->BuildCorridorMeshForEvent(FFuelTracks::IsSinaiEvent(EventIdx) ? EventIdx : 0);
	}
	// Prime Ridge / Storm / Whiteout ribbons lived in AFuelWorld before the map split; now owned by AFuelPrimeMap.
	if (PrimeMap) PrimeMap->ShowRoute(EventIdx);
}

UMaterialInstanceDynamic* AFuelWorld::GetPaletteMID(const FString& InKey, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap)
{
	const FString Key = InKey.ToLower();
	const FString CacheKey = FString::Printf(TEXT("%s|%.2f%.2f%.2f%.2f|%.2f%.2f%.2f|%d"), *Key, RockColor.R, RockColor.G, RockColor.B, RockColor.A, NeonColor.R, NeonColor.G, NeonColor.B, bSnowCap ? 1 : 0);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	// City building wall slots ('BldPlaster', 'BldTerracotta', 'BldWhite', 'BldSandstone', 'BldConcrete') get the
	// textured Poly Haven PBR material instead of the flat palette colour.
	if (Key.StartsWith(TEXT("bld")))
	{
		if (UMaterialInstanceDynamic* BldMID = GetBuildingPBRMID(Key))
		{
			MIDCache.Add(CacheKey, BldMID);
			return BldMID;
		}
	}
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

UMaterialInstanceDynamic* AFuelWorld::GetBuildingPBRMID(const FString& InKey)
{
	// One shared MID per wall set: UVMul converts the 3 m box-UV grid baked into the building meshes to the real
	// world coverage of each Poly Haven texture (3.0 / 2.0 / 2.0 / 3.0 / 2.1 m per tile).
	const FString Key = InKey.ToLower();
	FString SetName, TexPrefix;
	FLinearColor Tint(1.f, 1.f, 1.f, 1.f);
	float UVMul = 1.f, RoughMul = 1.f, Spec = 0.35f, Metallic = 0.f;
	// Tints > 1 lift the weathered Poly Haven albedos (linear mean measured from the 2K diffuse maps: plaster 0.23/0.16/0.09,
	// terracotta 0.31/0.14/0.08, white render 0.44/0.40/0.34, sandstone 0.10/0.10/0.08, concrete 0.18/0.17/0.13) to sun-bleached
	// Sharm El-Sheikh facade values while keeping their grain and normal detail.
	if (Key.Contains(TEXT("plaster")))
	{
		SetName = TEXT("plaster"); TexPrefix = TEXT("T_Sinai_WallPlaster"); Tint = FLinearColor(1.45f, 1.40f, 1.32f); UVMul = 1.0f; Spec = 0.32f;
	}
	else if (Key.Contains(TEXT("terracotta")))
	{
		SetName = TEXT("terracotta"); TexPrefix = TEXT("T_Sinai_WallTerracotta"); Tint = FLinearColor(0.99f, 0.94f, 0.90f); UVMul = 1.5f; Spec = 0.32f;
	}
	else if (Key.Contains(TEXT("sandstone")) || Key.Contains(TEXT("stone")))
	{
		SetName = TEXT("sandstone"); TexPrefix = TEXT("T_Sinai_WallSandstone"); Tint = FLinearColor(2.20f, 2.00f, 1.62f); UVMul = 1.0f; Spec = 0.34f;
	}
	else if (Key.Contains(TEXT("white")))
	{
		SetName = TEXT("white"); TexPrefix = TEXT("T_Sinai_WallWhite"); Tint = FLinearColor(1.0f, 0.99f, 0.96f); UVMul = 1.5f; RoughMul = 1.05f; Spec = 0.38f;
	}
	else if (Key.Contains(TEXT("concrete")) || Key.Contains(TEXT("cement")))
	{
		SetName = TEXT("concrete"); TexPrefix = TEXT("T_Sinai_WallConcrete"); Tint = FLinearColor(1.70f, 1.65f, 1.55f); UVMul = 1.5f; Spec = 0.30f;
	}
	else
	{
		return nullptr;
	}

	const FString CacheKey = FString::Printf(TEXT("bpbr|%s"), *SetName);
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(CacheKey)) return Found->Get();
	if (!BuildingPBRMaster) BuildingPBRMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_BuildingPBR.M_BuildingPBR"));
	if (!BuildingPBRMaster)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing M_BuildingPBR master material"));
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BuildingPBRMaster, this);
	auto SetTex = [MID, &TexPrefix](const TCHAR* Param, const FString& Suffix)
	{
		const FString TexName = TexPrefix + Suffix;
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName)))
		{
			MID->SetTextureParameterValue(Param, Tex);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing building wall texture: %s"), *TexName);
		}
	};
	SetTex(TEXT("BaseTex"), TEXT(""));
	SetTex(TEXT("NormalTex"), TEXT("_N"));
	SetTex(TEXT("RoughTex"), TEXT("_R"));
	SetTex(TEXT("AOTex"), TEXT("_AO"));
	MID->SetVectorParameterValue(TEXT("Tint"), Tint);
	MID->SetScalarParameterValue(TEXT("UVMul"), UVMul);
	MID->SetScalarParameterValue(TEXT("RoughMul"), RoughMul);
	MID->SetScalarParameterValue(TEXT("AOStrength"), 0.78f);
	MID->SetScalarParameterValue(TEXT("Specular"), Spec);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MIDCache.Add(CacheKey, MID);
	PaletteMIDs.Add(MID);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Building PBR MID: set=%s uvMul=%.2f tint=(%.2f,%.2f,%.2f)"), *SetName, UVMul, Tint.R, Tint.G, Tint.B);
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
	// P0/P11: pooled dust / flare puffs are engine spheres, so they use the rim-feathered M_SoftPuffBall
	// (Opacity = Tex.R * Opacity * saturate(N.V)^RimPower) — no hard sphere silhouette, reads as a soft dust ball.
	// Falls back to M_SoftSprite then to the old particle master.
	UMaterialInterface* SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftPuffBall.M_SoftPuffBall"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!SoftMaster) SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftSprite.M_SoftSprite"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* SoftTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_SoftPuff.T_SoftPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	UMaterialInterface* PuffMaster = SoftMaster ? SoftMaster : ParticleMaster.Get();
	auto MakeMID = [this, SoftTex, PuffMaster](const FLinearColor& C, float Op)
	{
		if (!PuffMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(PuffMaster, this);
		if (SoftTex)
		{
			M->SetTextureParameterValue(TEXT("Tex"), SoftTex);
			// Soft sprite colour is driven through Emissive; slightly lift the sand hue so sun-lit dust stays warm.
			M->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(C.R * 1.08f, C.G * 1.04f, C.B * 1.0f, 1.f));
			M->SetScalarParameterValue(TEXT("Opacity"), Op);
		}
		else
		{
			M->SetVectorParameterValue(TEXT("BaseColor"), C);
			M->SetScalarParameterValue(TEXT("Opacity"), Op);
		}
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

	const int32 DustCount = 384, FlareCount = 144; // P11: 128 -> 384 so every car can carry a continuous wheel dust trail
	// soft radial sprite: lower opacity + smaller footprint than the old opaque-looking spheres
	// P11: brighter, denser warm dust so the wheel trail reads against sun-lit sand (was 0.30 opacity, too faint).
	DustPuffISM = MakePoolISM(TEXT("DustPuffISM"), MakeMID(FLinearColor(0.92f, 0.84f, 0.72f), 0.85f), DustCount);
	FlarePuffISM = MakePoolISM(TEXT("FlarePuffISM"), MakeMID(FLinearColor(0.80f, 0.62f, 0.42f), 0.34f), FlareCount);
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
		// P0 canyon lighting: brighter sky fill + slightly lifted exposure so shadowed slot walls (SS3) stop crushing to black.
		P.SunIntensity = 8.0f; P.SunColor = FLinearColor(1.f, 0.92f, 0.82f); P.SunPitch = -33.f; P.SunYaw = -52.f;
		P.SkyIntensity = 1.42f; P.SkyColor = FLinearColor(0.82f, 0.89f, 1.f);
		P.FogDensity = 0.0022f; P.FogColor = FLinearColor(0.66f, 0.73f, 0.84f); P.FogFalloff = 0.16f;
		P.MieScale = 0.5f; P.RayleighScale = 1.35f; P.ExposureBias = 0.30f; P.HeadlightFactor = 0.f; P.Grip = 1.f;
		P.WindX = 80.f; P.WindY = 40.f;
		// P10 fair-weather deck: scattered high cumulus, bright warm-white
		P.CloudCoverage = -0.28f; P.CloudDensity = 0.0075f; P.CloudAlbedo = FLinearColor(0.985f, 0.975f, 0.955f, 0.5f); P.CloudStorm = 0.f;
		break;
	case EFuelWeather::Sandstorm:
		P.SunIntensity = 5.4f; P.SunColor = FLinearColor(1.f, 0.76f, 0.52f); P.SunPitch = -34.f; P.SunYaw = -45.f;
		P.SkyIntensity = 1.0f; P.SkyColor = FLinearColor(1.f, 0.84f, 0.68f);
		P.FogDensity = 0.060f; P.FogColor = FLinearColor(0.60f, 0.43f, 0.27f); P.FogFalloff = 0.085f;
		P.MieScale = 2.6f; P.RayleighScale = 1.1f; P.ExposureBias = 0.35f; P.HeadlightFactor = 0.85f; P.Grip = 0.92f;
		P.WindX = 2200.f; P.WindY = 650.f;
		// P10 haboob: thick rolling dust-laden cloud deck, ochre-brown
		P.CloudCoverage = 0.30f; P.CloudDensity = 0.020f; P.CloudAlbedo = FLinearColor(0.78f, 0.585f, 0.40f, 0.55f); P.CloudStorm = 0.f;
		break;
	case EFuelWeather::Thunder:
		P.SunIntensity = 1.5f; P.SunColor = FLinearColor(0.55f, 0.68f, 0.95f); P.SunPitch = -52.f; P.SunYaw = -35.f;
		P.SkyIntensity = 0.85f; P.SkyColor = FLinearColor(0.45f, 0.55f, 0.75f);
		P.FogDensity = 0.042f; P.FogColor = FLinearColor(0.115f, 0.145f, 0.185f); P.FogFalloff = 0.12f;
		P.MieScale = 2.8f; P.RayleighScale = 0.7f; P.ExposureBias = 0.65f; P.HeadlightFactor = 1.0f; P.Grip = 0.82f;
		P.WindX = 500.f; P.WindY = 220.f;
		// P10 cumulonimbus: near-overcast dark slate anvil deck with the material's storm cell layer enabled
		P.CloudCoverage = 0.78f; P.CloudDensity = 0.034f; P.CloudAlbedo = FLinearColor(0.36f, 0.39f, 0.47f, 0.62f); P.CloudStorm = 1.f;
		break;
	case EFuelWeather::Blizzard:
		P.SunIntensity = 2.4f; P.SunColor = FLinearColor(0.78f, 0.88f, 1.f); P.SunPitch = -33.f; P.SunYaw = 25.f;
		P.SkyIntensity = 1.75f; P.SkyColor = FLinearColor(0.78f, 0.86f, 1.f);
		P.FogDensity = 0.09f; P.FogColor = FLinearColor(0.66f, 0.77f, 0.9f); P.FogFalloff = 0.075f;
		P.MieScale = 3.6f; P.RayleighScale = 1.2f; P.ExposureBias = 0.7f; P.HeadlightFactor = 1.0f; P.Grip = 0.72f;
		P.WindX = -850.f; P.WindY = 450.f;
		// P10 whiteout: solid cold snow deck
		P.CloudCoverage = 0.95f; P.CloudDensity = 0.046f; P.CloudAlbedo = FLinearColor(0.84f, 0.89f, 0.97f, 0.50f); P.CloudStorm = 0.f;
		break;
	}
	return P;
}

void AFuelWorld::SetWeather(EFuelWeather InWeather, bool bInstant)
{
	TargetWeather = InWeather;
	TgtParams = MakeWeatherParams(InWeather);
	// Manual / event weather holds until the next 4-hour schedule boundary, then the 24h timetable takes over again.
	WeatherSlotIndex = FMath::Clamp(FMath::FloorToInt(TimeOfDayHours / 4.f), 0, 5);
	if (bInstant)
	{
		CurParams = TgtParams;
		CurFogDensity = TgtParams.FogDensity;
		CurHeadlightFactor = TgtParams.HeadlightFactor;
		CurGrip = TgtParams.Grip;
		CurWindX = TgtParams.WindX;
		CurWindY = TgtParams.WindY;
		CurCloudCoverage = TgtParams.CloudCoverage;
		CurCloudDensity = TgtParams.CloudDensity;
		CurCloudAlbedo = TgtParams.CloudAlbedo;
		CurCloudStorm = TgtParams.CloudStorm;
		if (SkyLight) SkyLight->RecaptureSky();
	}
	LightningTimer = 2.2f;
	FlashTimer = 0.f;
	FlashIntensity = 0.f;
	if (RainISM) RainISM->SetVisibility(InWeather == EFuelWeather::Thunder);
	if (SnowISM) SnowISM->SetVisibility(InWeather == EFuelWeather::Blizzard);
	if (DustISM) DustISM->SetVisibility(false); // basic sphere sandstorm superseded by UFuelSandstormComponent
	UpdateWeatherVisuals(0.f);
	UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] weather=%d instant=%d fog=%.4f secondFog=%.4f fogColor=(%.2f,%.2f,%.2f) aerial=%.2f heat=%.2f"), (int32)InWeather, bInstant ? 1 : 0, CurFogDensityFinal, CurSecondFogFinal, CurFogColorFinal.R, CurFogColorFinal.G, CurFogColorFinal.B, CurAerialFinal, CurHeatHazeStrength);
}

void AFuelWorld::SetTimeOfDayHours(float Hours)
{
	TimeOfDayHours = FMath::Fmod(FMath::Max(0.f, Hours), 24.f);
	WeatherSlotIndex = FMath::Clamp(FMath::FloorToInt(TimeOfDayHours / 4.f), 0, 5);
	UpdateWeatherVisuals(0.f);
}

FString AFuelWorld::GetTimeString() const
{
	const int32 TotalMin = FMath::FloorToInt(FMath::Fmod(FMath::Max(0.f, TimeOfDayHours), 24.f) * 60.f);
	return FString::Printf(TEXT("%02d:%02d"), (TotalMin / 60) % 24, TotalMin % 60);
}

void AFuelWorld::UpdateDayCycle(float Dt)
{
	if (Dt <= 0.f) return;
	// 24h clock: default 24 real minutes per day -> 1 real second = 1 game minute.
	TimeOfDayHours += Dt * (24.f / FMath::Max(0.25f, DayMinutes * 60.f));
	while (TimeOfDayHours >= 24.f) { TimeOfDayHours -= 24.f; ++DayIndex; }
	if (bDynamicWeather)
	{
		// 4-hour weather blocks (00 / 04 / 08 / 12 / 16 / 20); PickAutoWeather is deterministic per day + slot.
		const int32 Slot = FMath::Clamp(FMath::FloorToInt(TimeOfDayHours / 4.f), 0, 5);
		if (Slot != WeatherSlotIndex)
		{
			WeatherSlotIndex = Slot;
			const EFuelWeather Next = FuelWorldLocal::PickAutoWeather(Slot * 4, DayIndex);
			if (Next != TargetWeather)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] Auto weather -> %d at %s (day %d slot %d)"), static_cast<int32>(Next), *GetTimeString(), DayIndex, Slot);
				SetWeather(Next, false);
			}
		}
	}
}

void AFuelWorld::UpdateWeatherVisuals(float Dt)
{
	// Weather look cross-fade (slow enough that a weather-slot change reads as a front rolling in: ~3-4 s).
	const float A = Dt > 0.f ? 1.f - FMath::Exp(-0.85f * Dt) : 1.f;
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
	// P10 cloud deck look cross-fade (same front-rolling-in timing as the rest of the weather)
	CurCloudCoverage = FMath::Lerp(CurCloudCoverage, TgtParams.CloudCoverage, A);
	CurCloudDensity = FMath::Lerp(CurCloudDensity, TgtParams.CloudDensity, A);
	CurCloudAlbedo = FMath::Lerp(CurCloudAlbedo, TgtParams.CloudAlbedo, A);
	CurCloudStorm = FMath::Lerp(CurCloudStorm, TgtParams.CloudStorm, A);

	// ---- 24h solar geometry: Sinai 29.5N, December declination -21 deg (sunrise ~06:45, sunset ~17:00 local) ----
	FVector SD;
	float ElevDeg = 0.f;
	FuelWorldLocal::SunDirectionFromHour(TimeOfDayHours, 29.5f, -21.f, SD, ElevDeg);
	SunDir = SD.GetSafeNormal();
	SunElevationDeg = ElevDeg;

	// Sun-elevation driven look factors (reference: Day Sequence's time-slot looks / Simple Day/Night Cycle):
	//   Elev < -6 deg : night  (moon fill, blue fog, raised exposure, headlights on)
	//   -6..+6 deg    : blue-hour / sunrise-sunset blend
	//   +4..+24 deg   : golden hour (warm low sun + amber haze) fading to neutral daylight
	const float DayF = FMath::SmoothStep(-6.f, 6.f, ElevDeg);
	const float NightF = 1.f - DayF;
	const float SunUpF = FMath::SmoothStep(-2.f, 12.f, ElevDeg);
	const float GoldF = (1.f - FMath::SmoothStep(4.f, 24.f, ElevDeg)) * DayF;
	const float HeadlightNight = 1.f - FMath::SmoothStep(-1.f, 7.f, ElevDeg);
	CurDayFactor = DayF;
	CurNightFactor = NightF;
	CurHeadlightNight = HeadlightNight;

	const FLinearColor GoldenSun(1.f, 0.48f, 0.22f, 1.f);
	const FLinearColor NightSkyColor(0.28f, 0.38f, 0.72f, 1.f);
	const FLinearColor GoldenFog(0.86f, 0.52f, 0.32f, 1.f);
	const FLinearColor NightFog(0.026f, 0.038f, 0.078f, 1.f);

	CurSunColor = FMath::Lerp(CurParams.SunColor, GoldenSun, GoldF * 0.85f);
	CurSunIntensity = CurParams.SunIntensity * SunUpF;
	CurSkyColor = FMath::Lerp(CurParams.SkyColor, NightSkyColor, NightF * 0.85f);
	CurSkyIntensity = FMath::Lerp(0.055f, CurParams.SkyIntensity, DayF); // night sky fill must stay dim: 0.50 washed the night out to pale blue daylight
	const FLinearColor FogCol = FMath::Lerp(CurParams.FogColor, GoldenFog, GoldF * 0.5f);
	CurFogColorFinal = FMath::Lerp(FogCol, NightFog, NightF);
	CurFogDensityFinal = CurParams.FogDensity * FMath::Lerp(1.25f, 1.f, DayF) + NightF * 0.0012f;
	CurExposureFinal = CurParams.ExposureBias - NightF * 2.1f; // night: stop down ~2 EV so auto-exposure keeps night dark instead of lifting it to daylight
	CurRayleighFinal = CurParams.RayleighScale * FMath::Lerp(0.85f, 1.f, DayF);
	CurMieFinal = CurParams.MieScale * (1.f + GoldF * 0.35f + NightF * 0.25f);

	// ---- P4 aerial depth layering -----------------------------------------------------------------------------
	// Three distance bands read apart: near sand stays warm & crisp; the ground dust layer (fog 1) veils mid-distance
	// valleys; the suspended haze (fog 2) + scaled sky-atmosphere aerial perspective melt 5-30 km ridges into a cool,
	// pale sky-toned silhouette. Directional inscattering adds a warm forward-scattered glow toward the sun.
	const bool bStormyW = (TargetWeather == EFuelWeather::Sandstorm || TargetWeather == EFuelWeather::Blizzard);
	const bool bOvercastW = (TargetWeather == EFuelWeather::Thunder);
	// far-distance aerial perspective: thicker at noon / golden hour (distant ridges dissolve into sky colour), lighter
	// in storms where the dust fog itself already owns the visibility.
	// NOTE: tuned conservatively - the first pass (aerial 2.15-3.0 + second fog 30% + glow 1.0) white-washed the horizon;
	// p10 pixel probe showed why: the ExponentialHeightFog directional-inscattering glow defaults to BLACK in UE, so any
	// non-trivial luminance (0.30-0.42) stacks on SkyAtmosphere's own Mie sun aureole and clips the whole sun-side sky to
	// white (centre-top pixel 0.66 -> 0.94). Now: aerial only lifts the far band ~5-10%, glow is a faint warm kiss
	// (<= 0.10 luminance) that reads as golden-hour warmth without touching the sky.
	const float AerialDay = bStormyW ? 1.01f : (bOvercastW ? 1.03f : (1.06f + GoldF * 0.08f));
	CurAerialFinal = FMath::Lerp(0.95f, AerialDay, DayF);
	// long-range suspended haze: fraction of the weather fog density; almost height-independent (SecondFogHeightFalloff)
	CurSecondFogFinal = CurFogDensityFinal * (bStormyW ? 0.06f : (bOvercastW ? 0.07f : 0.010f));
	// sun-facing haze glow: pale gold at midday, deep amber at golden hour, dimmed under storm dust / overcast
	const FLinearColor HazeNoon(1.0f, 0.86f, 0.66f, 1.f);
	const FLinearColor HazeGold(1.0f, 0.54f, 0.26f, 1.f);
	const float HazeLum = FMath::Lerp(0.015f, 0.028f, DayF) * (bStormyW ? 0.50f : (bOvercastW ? 0.30f : 1.0f));
	CurDirInscatterFinal = FMath::Lerp(HazeNoon, HazeGold, GoldF) * HazeLum;
	// desert heat shimmer: strongest on clear hot noon, softer at golden hour, hidden by storm dust / rain / night.
	// QA hook: FR_HEAT_BOOST env var amplifies the shimmer (e.g. 3.0) so its refraction is easy to verify in stills.
	static const float HeatBoost = []() { const FString V = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_HEAT_BOOST")); return V.IsEmpty() ? 1.f : FMath::Clamp(FCString::Atof(*V), 0.f, 8.f); }();
	const float NoonHot = FMath::SmoothStep(10.f, 38.f, ElevDeg);
	// P10: gentler shimmer (the P4 noon strength + 0.24 % screen-space UV offset refracted the whole mid-ground into a
	// wobbling blur; the material amplitude was halved as well, so the noon peak is ~28 % of what it was).
	if (TargetWeather == EFuelWeather::Clear) CurHeatHazeStrength = DayF * FMath::Lerp(0.42f, 0.62f, NoonHot) * HeatBoost;
	else if (TargetWeather == EFuelWeather::Sandstorm) CurHeatHazeStrength = DayF * 0.10f * HeatBoost;
	else CurHeatHazeStrength = 0.f;

	CurFogDensity = CurFogDensityFinal;
	CurHeadlightFactor = FMath::Max(CurParams.HeadlightFactor, HeadlightNight);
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
		// At night the direct sun is off, but a faint residual feeds SkyAtmosphere so the sky stays deep blue instead of pure black
		// (it shines from below the horizon, so it contributes no visible diffuse/specular to upward-facing surfaces).
		const float SunLightI = FMath::Max(CurSunIntensity + Flash, 0.18f * NightF);
		SunLight->SetIntensity(SunLightI);
		SunLight->SetLightColor(FMath::Lerp(CurSunColor, FLinearColor(0.78f, 0.86f, 1.0f), FMath::Clamp(Flash / 24.f, 0.f, 0.8f)), false);
		// Directional light travels along its +X axis: aim -X at the sun.
		SunLight->SetWorldRotation(FRotationMatrix::MakeFromX(-SunDir).Rotator());
	}
	// Moon roughly opposite the sun in the sky; clamp its elevation so it stays above the horizon (also drives the HUD moon disc).
	const FVector MoonDirTo = FVector(-SunDir.X, -SunDir.Y, FMath::Max(0.20f, -SunDir.Z)).GetSafeNormal();
	MoonDir = MoonDirTo;
	if (MoonLight)
	{
		float MoonI = 0.16f * NightF; // cool key light: low enough that headlights carve visible pools (was 0.65 = washed-out blue noon)
		if (TargetWeather == EFuelWeather::Thunder) MoonI *= 0.35f;
		else if (TargetWeather == EFuelWeather::Blizzard) MoonI *= 0.5f;
		MoonLight->SetVisibility(MoonI > 0.01f);
		MoonLight->SetIntensity(MoonI);
		MoonLight->SetWorldRotation(FRotationMatrix::MakeFromX(-MoonDirTo).Rotator());
	}
	if (SkyLight)
	{
		SkyLight->SetIntensity(CurSkyIntensity + Flash * 0.06f);
		SkyLight->SetLightColor(CurSkyColor);
	}
	if (SkyAtmosphere)
	{
		// Weather scales are multipliers over Earth defaults (Rayleigh 0.0331 / Mie 0.003996). Feeding the raw multipliers
		// straight in (as an earlier build did) produced a 40-125x over-thick atmosphere: an orange monochrome haze.
		SkyAtmosphere->SetMieScatteringScale(0.003996f * CurMieFinal);
		SkyAtmosphere->SetRayleighScatteringScale(0.0331f * CurRayleighFinal);
		// P4: thicker aerial perspective at distance + warm Mie dust tint (neutral-cool noon -> amber golden hour)
		SkyAtmosphere->SetAerialPespectiveViewDistanceScale(CurAerialFinal);
		SkyAtmosphere->SetMieScattering(FMath::Lerp(FLinearColor(1.f, 0.98f, 0.95f, 1.f), FLinearColor(1.f, 0.84f, 0.64f, 1.f), FMath::Clamp(GoldF, 0.f, 1.f)));
	}
	if (HeightFog)
	{
		HeightFog->SetFogDensity(CurFogDensityFinal);
		HeightFog->SetFogHeightFalloff(CurParams.FogFalloff);
		HeightFog->SetFogInscatteringColor(FMath::Lerp(CurFogColorFinal, FLinearColor(0.62f, 0.7f, 0.84f), FMath::Clamp(Flash / 30.f, 0.f, 0.7f)));
		HeightFog->SetVolumetricFogExtinctionScale(FMath::Clamp(0.8f + CurFogDensityFinal * 8.f, 0.8f, 2.4f));
		// P4 depth layering: long-range suspended haze layer + sun-facing directional glow
		HeightFog->SetSecondFogDensity(CurSecondFogFinal);
		HeightFog->SetSecondFogHeightFalloff(0.0012f);
		HeightFog->SetSecondFogHeightOffset(0.f);
		HeightFog->SetDirectionalInscatteringColor(CurDirInscatterFinal);
	}
	if (PostProcess)
	{
		FPostProcessSettings& S = PostProcess->Settings;
		S.AutoExposureBias = CurExposureFinal;
		S.VignetteIntensity = (TargetWeather == EFuelWeather::Clear) ? 0.26f : 0.34f;
	}
	if (HeatHazeMID)
	{
		HeatHazeMID->SetScalarParameterValue(TEXT("Strength"), CurHeatHazeStrength);
	}

	// ---- P10 volumetric cloud deck: weather coverage / density / albedo, tinted by the 24h clock ----------------------
	// Cloud_AlbedoColor is the material's single scattering albedo: white deck at noon, amber-gold under the low sun,
	// cool blue-grey at night, dusty ochre in a sandstorm, slate in a thunderhead, cold white in a blizzard. The deck is
	// lit physically by SunLight + SkyAtmosphere so it also receives the lightning flash in Thunder weather.
	if (CloudMID)
	{
		FLinearColor CA = CurCloudAlbedo;
		CA = FMath::Lerp(CA, FLinearColor(1.0f, 0.70f, 0.46f, CA.A), GoldF * 0.55f);       // golden hour warmth
		CA = FMath::Lerp(CA, FLinearColor(0.30f, 0.37f, 0.55f, CA.A), NightF * 0.80f);      // moonlit night deck
		CA = FMath::Lerp(CA, FLinearColor(0.88f, 0.92f, 1.0f, CA.A), FMath::Clamp(Flash / 24.f, 0.f, 0.75f));
		// the deck also thins slightly at night so the moon / stars keep some contrast
		const float Cover = FMath::Lerp(CurCloudCoverage, CurCloudCoverage - 0.10f, NightF);
		CloudMID->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), Cover);
		CloudMID->SetScalarParameterValue(TEXT("Cloud_GlobalDensity"), CurCloudDensity);
		CloudMID->SetScalarParameterValue(TEXT("StormClouds"), FMath::Clamp(CurCloudStorm, 0.f, 1.f));
		CloudMID->SetVectorParameterValue(TEXT("Cloud_AlbedoColor"), CA);
	}

	// ---- P6 wind-driven terrain flow (MPC_FuelWind) ------------------------------------------------------------------
	// A slow gust envelope rides on the weather wind vector (same CurWindX/Y that drives the sandstorm fluid field and the
	// blowing-sand particles). WindPhase is the integrated advection distance in metres: the terrain shader translates its
	// ripple field, gust sheets, saltation streaks and spindrift with it, so stronger weather wind = faster ground flow.
	// QA hook: FR_WIND_BOOST amplifies the wind level (e.g. 3.0) so the flow reads clearly in stills.
	static const float WindBoost = []() { const FString V = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_WIND_BOOST")); return V.IsEmpty() ? 1.f : FMath::Clamp(FCString::Atof(*V), 0.f, 6.f); }();
	WindGustT += Dt;
	const float WindMag = FVector2D(CurWindX, CurWindY).Size(); // cm/s
	const float GustEnv = FMath::Clamp(0.62f + 0.26f * FMath::Sin(WindGustT * 0.43f) + 0.16f * FMath::Sin(WindGustT * 1.07f + 1.3f) + 0.09f * FMath::Sin(WindGustT * 2.31f + 2.7f), 0.20f, 1.30f);
	const float WindBase = 0.22f + FMath::Clamp(WindMag / 2300.f, 0.f, 1.6f) * 1.15f;
	CurWindStrength = WindBase * GustEnv * WindBoost;
	WindPhaseM += WindMag * 0.01f * Dt * 0.12f * (0.55f + 0.45f * GustEnv) * FMath::Max(WindBoost, 0.f); // boost 0 freezes the flow (QA control)
	const FVector2D WDir = WindMag > 1.f ? FVector2D(CurWindX, CurWindY) / WindMag : FVector2D(0.848f, 0.530f);
	if (WindMPCInst)
	{
		WindMPCInst->SetScalarParameterValue(TEXT("WindPhase"), WindPhaseM);
		WindMPCInst->SetScalarParameterValue(TEXT("WindStrength"), CurWindStrength);
		WindMPCInst->SetScalarParameterValue(TEXT("WindLight"), 0.08f + 0.92f * DayF);
		WindMPCInst->SetVectorParameterValue(TEXT("WindDir"), FLinearColor(static_cast<float>(WDir.X), static_cast<float>(WDir.Y), 0.f, 0.f));
	}
	// Throttled telemetry so QA logs can confirm the driver is live (phase advancing, strength tracking weather wind).
	static float WindLogT = 0.f;
	WindLogT += Dt;
	if (WindLogT >= 4.f)
	{
		WindLogT = 0.f;
		UE_LOG(LogTemp, Display, TEXT("[FR-WIND] phase=%.2fm strength=%.2f wind=(%.0f,%.0f)cm/s gust=%.2f light=%.2f inst=%d"),
			WindPhaseM, CurWindStrength, CurWindX, CurWindY, GustEnv, 0.08f + 0.92f * DayF, WindMPCInst ? 1 : 0);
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
		float Size = FMath::Lerp(P.StartSize, P.EndSize, FMath::Sqrt(T)) * 0.78f;
		// P0: near-camera fade - a puff that drifts inside the lens shrinks away instead of blanketing the screen.
		// P11: the chase camera rides inside the wheel-dust plume, so dust only fades within ~3 m of the lens.
		const bool bDustPool = (&Pool == &DustPool);
		const float FadeStart = bDustPool ? 300.f : 750.f;
		const float FadeEnd = bDustPool ? 70.f : 180.f;
		const float CamDist = FVector::Dist(P.Pos, LastCamPos);
		if (CamDist < FadeStart) Size *= FMath::Clamp((CamDist - FadeEnd) / (FadeStart - FadeEnd), 0.f, 1.f);
		const float Fade = (T > 0.72f) ? FMath::Max(0.02f, 1.f - (T - 0.72f) / 0.28f) : 1.f;
		const float S = (Size / 100.f) * Fade;
		Xf[I] = FTransform(FQuat::Identity, P.Pos, FVector(S, S, S * 0.82f));
	}
	ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}

void AFuelWorld::UpdateWheelDustTrails(float Dt)
{
	if (Dt <= 0.f || DustPool.Num() == 0 || !GetWorld()) return;
	// Sinai surface response SS1..SS10: coastal, dunes, canyon, coral coast, wadi, salt pan, mountain, maze, gravel, city.
	static const float SurfInten[10] = { 0.85f, 1.00f, 0.75f, 0.85f, 0.55f, 0.60f, 0.80f, 1.00f, 0.85f, 0.25f };
	static const float SurfSize[10] = { 0.95f, 1.15f, 0.85f, 0.95f, 0.70f, 0.80f, 0.85f, 1.15f, 0.90f, 0.60f };
	struct FTrailVeh { AFuelVehicle* V; float Rate; float Inten; float Size; };
	TArray<FTrailVeh, TInlineAllocator<12>> Trail;
	float TotalRate = 0.f;
	for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
	{
		AFuelVehicle* V = *It;
		if (!V) continue;
		const float Spd = V->GetVelocityM().Size(); // m/s
		if (Spd < 3.f) continue;                    // < ~11 km/h: no rooster tail
		if (!V->IsWheelGrounded(2) && !V->IsWheelGrounded(3)) continue; // rear axle airborne
		// keep the pool for cars near the camera (far AI cars must not eat the 384 slots)
		if (FVector::DistSquared(V->GetActorLocation(), LastCamPos) > FMath::Square(65000.f)) continue;
		int32 Sg = 0; float Dcm = 0.f;
		const FVector C0 = V->GetWheelContactWorld(V->IsWheelGrounded(2) ? 2 : 3);
		FFuelTerrain::SinaiNearest(C0.X, C0.Y, Sg, Dcm);
		const bool bSinai = FFuelTerrain::IsSinaiX(C0.X);
		Sg = FMath::Clamp(Sg, 0, 9);
		const float Inten = bSinai ? SurfInten[Sg] : 0.80f;
		const float SizeK = bSinai ? SurfSize[Sg] : 0.95f;
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);        // 0 .. ~94 km/h
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f); // lateral slide (m/s)
		// open-source style particle emission budget: f(speed, drift, surface); AI cars kick up a little less
		const float Rate = (20.f + 42.f * SpeedF + 45.f * SlipF) * Inten * (V->IsAIDriven() ? 0.6f : 1.f);
		Trail.Add({ V, Rate, Inten, SizeK });
		TotalRate += Rate;
	}
	// QA diag (`FR_DUST_LOG=1`): how many cars emit, emission budget and live puffs.
	{
		static float DustLogAcc = 0.f;
		if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_DUST_LOG")).IsEmpty())
		{
			DustLogAcc += Dt;
			if (DustLogAcc >= 0.5f)
			{
				int32 NearCnt = 0, Active = 0; float MinAge = 1e9f; FVector YP = FVector::ZeroVector; float YSz = 0.f, YD = 0.f;
				for (const FPuff& P : DustPool) if (P.bActive) { ++Active; const float D = FVector::Dist(P.Pos, LastCamPos); if (D < 1500.f) ++NearCnt; if (P.Age < MinAge) { MinAge = P.Age; YP = P.Pos; YSz = P.StartSize; YD = D; } }
				UE_LOG(LogTemp, Display, TEXT("[FR-DUST] trail=%d active=%d near15m=%d young age=%.2f startSz=%.0f camDist=%.0f"), Trail.Num(), Active, NearCnt, MinAge, YSz, YD);
				DustLogAcc = 0.f;
			}
		}
	}
	if (Trail.Num() == 0 || TotalRate <= 0.f) { WheelDustAccum = 0.f; return; }
	WheelDustAccum = FMath::Min(WheelDustAccum + TotalRate * Dt, 12.f); // cap the burst after a long frame hitch
	while (WheelDustAccum >= 1.f)
	{
		WheelDustAccum -= 1.f;
		float Pick = FMath::FRand() * TotalRate;
		int32 Sel = Trail.Num() - 1;
		for (int32 I = 0; I < Trail.Num(); ++I) { Pick -= Trail[I].Rate; if (Pick <= 0.f) { Sel = I; break; } }
		const FTrailVeh& E = Trail[Sel];
		AFuelVehicle* V = E.V;
		const float Spd = V->GetVelocityM().Size();
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		// alternate rear wheels; fall back to the other side / last contact if one wheel is light
		int32 Wheel = 2 + (WheelDustWheel++ & 1);
		if (!V->IsWheelGrounded(Wheel)) Wheel = (Wheel == 2) ? 3 : 2;
		if (!V->IsWheelGrounded(Wheel)) Wheel = V->IsWheelGrounded(2) ? 2 : 3;
		const FVector C = V->GetWheelContactWorld(Wheel);
		const FVector Vcm = V->GetVelocityM() * 100.f;
		const FVector FwdCm = V->GetForward2D() * 100.f;
		const FVector Right2D = V->GetRight2D();
		const float LatV = FVector::DotProduct(Vcm, Right2D); // cm/s sideways -> rooster-tail side spray
		const float SizeM = E.Size * (0.85f + 0.35f * SpeedF + 0.25f * SlipF);
		const float StartSz = FMath::FRandRange(72.f, 115.f) * SizeM;
		const float EndSz = StartSz * FMath::FRandRange(3.2f, 5.0f);
		const float Life = FMath::Lerp(1.15f, 2.10f, SpeedF) * FMath::FRandRange(0.85f, 1.2f);
		const FVector Jit(FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(24.f, 62.f));
		// A fraction of the car velocity (trail hangs in the air behind the car) + rearward ejecta + rooster-tail lift + side fan + wind shear
		const float SideFan = FMath::FRandRange(-1.f, 1.f) * (55.f + 70.f * SlipF);
		const FVector PuffVel = Vcm * FMath::FRandRange(0.10f, 0.22f)
			- FwdCm * FMath::FRandRange(40.f, 120.f) * (0.6f + 0.5f * SpeedF)
			+ Right2D * (LatV * 0.35f + SideFan)
			+ FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(130.f, 290.f) * (0.8f + 0.4f * SpeedF + 0.3f * SlipF))
			+ FVector(CurWindX, CurWindY, 0.f) * 0.35f;
		SpawnDustPuff(C + Jit, PuffVel, Life, StartSz, EndSz);
	}
}

void AFuelWorld::SetFlarePositions(const TArray<FVector>& Positions)
{
	FlarePositions = Positions;
	bFlareActive = Positions.Num() > 0;
}

void AFuelWorld::SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	const FVector CP = FFuelTracks::ControlPosCm(EventIdx, ControlIdx);
	// Checkpoint flare pylons belong to the Prime Ridge / circuit maps (own actor + colliders).
	if (PrimeMap) PrimeMap->UpdateCheckpointPylons(EventIdx, ControlIdx, bVisible);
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
	if (PrimeMap) PrimeMap->SetCachesVisible(bVisible);
}

void AFuelWorld::CollectCache(int32 Index)
{
	if (PrimeMap) PrimeMap->CollectCache(Index);
}

void AFuelWorld::SetCacheCollectedMask(int32 Mask)
{
	if (PrimeMap) PrimeMap->SetCacheCollectedMask(Mask);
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
	UpdateDayCycle(Dt);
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

	// Live tyre tracks + dev QA grid label LOD are ticked by AFuelSinaiMap itself (its own actor Tick).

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
	UpdateWheelDustTrails(Dt);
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
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const auto& T = FFuelTracks::Get(RS.EventIdx);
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
		for (int32 K = 0; K < RS.NumStages; ++K)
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
