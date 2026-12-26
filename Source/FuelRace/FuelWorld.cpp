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
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "FuelWorldInternal.h"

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
	// P28 ("实现物件阴影"): CSM range 200 m -> 320 m so the streamed rocks / trees / markers in the mid field cast
	// shadows too (the far silhouette layer stays lit by GTAO/atmosphere only, as its instances are sub-pixel there).
	SunLight->SetDynamicShadowDistanceMovableLight(32000.f);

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
	UpdateWheelSpray(Dt);
	UpdatePuffPool(DustPool, DustPuffISM, Dt);
	UpdatePuffPool(FlarePool, FlarePuffISM, Dt);
	UpdateKnockables(Dt);
	UpdateTreeKnocks(Dt);   // P26: uprooted scatter trees
	UpdateFlyingRocks(Dt);  // P26: pebbles flicked sideways while cornering
	UpdateScreenSand(Dt);   // P26: sandstorm grains stinging across the lens
}
