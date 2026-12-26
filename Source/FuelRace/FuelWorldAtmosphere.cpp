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

	// ---- P14 night sky: procedural starfield post-process blendable (M_FuelStars) --------------------------------
	// Same linear-space Before-Bloom slot as M_HeatHaze. "Night" is driven per frame (0 by day, cloud/storm dimmed at
	// night) and the camera basis (CamFwd/CamRight/CamUp/TanH/TanV) is written each frame in UpdateParticles so every
	// pixel can reconstruct its world-space view ray and sample the celestial cell-hash starfield.
	StarMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelStars.M_FuelStars"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (StarMat)
	{
		StarMID = UMaterialInstanceDynamic::Create(StarMat, this);
		StarMID->SetScalarParameterValue(TEXT("Night"), 0.f);
		PostProcess->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, StarMID));
		UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] M_FuelStars post-process blendable attached (weight=1, Night MID)"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-ATMO] M_FuelStars missing - night starfield disabled"));
	}

	// ---- P27 celestial bodies: post-process sun + moon discs and the facing-sun screen vignette (M_FuelCelestial).
	// Same Before-Bloom blendable slot as the starfield; AFuelWorld drives camera basis (UpdateParticles) and the
	// sun/moon vectors + visibility + lunar phase (UpdateWeatherVisuals) per frame.
	CelestialMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelCelestial.M_FuelCelestial"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (CelestialMat)
	{
		CelestialMID = UMaterialInstanceDynamic::Create(CelestialMat, this);
		CelestialMID->SetScalarParameterValue(TEXT("SunOcc"), 1.f);
		CelestialMID->SetScalarParameterValue(TEXT("MoonOcc"), 0.f);
		CelestialMID->SetScalarParameterValue(TEXT("SunVignette"), 0.f);
		PostProcess->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, CelestialMID));
		UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] M_FuelCelestial post-process blendable attached"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-ATMO] M_FuelCelestial missing - sun/moon discs disabled"));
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
	// P16: pre-event environment override (cloud coverage bias + wind multiplier) rides on every target rebuild.
	TgtParams.CloudCoverage = FMath::Clamp(TgtParams.CloudCoverage + EnvCloudBias, -0.95f, 0.95f);
	TgtParams.WindX *= EnvWindScale;
	TgtParams.WindY *= EnvWindScale;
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

void AFuelWorld::SetEnvOverride(float InCloudBias, float InWindScale, int32 InTornadoMode)
{
	// P16: pre-event environment override (Event Setup screen). Cloud bias and wind scale are re-applied to the
	// weather target (and therefore survive later SetWeather / timetable changes); the tornado mode drives the
	// sandstorm engine's single funnel (0 = never forms, 1 = standard, 2 = strong).
	EnvCloudBias = FMath::Clamp(InCloudBias, -0.5f, 0.5f);
	EnvWindScale = FMath::Clamp(InWindScale, 0.5f, 1.5f);
	EnvTornadoMode = FMath::Clamp(InTornadoMode, 0, 2);
	if (Sandstorm) Sandstorm->SetTornadoMode(EnvTornadoMode);
	TgtParams = MakeWeatherParams(TargetWeather);
	TgtParams.CloudCoverage = FMath::Clamp(TgtParams.CloudCoverage + EnvCloudBias, -0.95f, 0.95f);
	TgtParams.WindX *= EnvWindScale;
	TgtParams.WindY *= EnvWindScale;
	UpdateWeatherVisuals(0.f);
	UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] env override cloudBias=%.2f windScale=%.2f tornadoMode=%d"), EnvCloudBias, EnvWindScale, EnvTornadoMode);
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
	// P28: EnvTimeScale is the Event Setup "TIME SPEED" multiplier (0 = clock frozen, up to 32x time-lapse).
	TimeOfDayHours += Dt * (24.f / FMath::Max(0.25f, DayMinutes * 60.f)) * EnvTimeScale;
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
	// Weather look cross-fade (P28: slowed to ~6 s so a weather change reads as a front rolling in — the whole
	// rig incl. clouds / fog / wind / sandstorm ramps gradually instead of snapping).
	// P28: the cross-fade must only advance with real frame time.  A Dt = 0 call (SetTimeOfDayHours / SetEnvOverride
// re-push the current visuals) used to force A = 1 and snap every weather value to its target, which made a
// weather / sandstorm change jump instead of ramping in.  Instant changes go through SetWeather(bInstant = true).
	const float A = Dt > 0.f ? 1.f - FMath::Exp(-0.50f * Dt) : 0.f;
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
	const FLinearColor NightSkyColor(0.34f, 0.46f, 0.86f, 1.f);
	const FLinearColor GoldenFog(0.86f, 0.52f, 0.32f, 1.f);
	// P14 (user: 黑夜不能太黑，要能看到星星): night palette lifted a few notches — pale moon-blue fog + sky fill so the
	// dunes keep readable silhouettes, depth and a horizon glow instead of collapsing into black.
	const FLinearColor NightFog(0.044f, 0.058f, 0.108f, 1.f);

	CurSunColor = FMath::Lerp(CurParams.SunColor, GoldenSun, GoldF * 0.85f);
	CurSunIntensity = CurParams.SunIntensity * SunUpF;
	CurSkyColor = FMath::Lerp(CurParams.SkyColor, NightSkyColor, NightF * 0.85f);
	CurSkyIntensity = FMath::Lerp(0.30f, CurParams.SkyIntensity, DayF); // P14: night sky fill 0.055 -> 0.115 (moonlit blue, not black; still far below day 0.50)
	const FLinearColor FogCol = FMath::Lerp(CurParams.FogColor, GoldenFog, GoldF * 0.5f);
	CurFogColorFinal = FMath::Lerp(FogCol, NightFog, NightF);
	CurFogDensityFinal = CurParams.FogDensity * FMath::Lerp(1.25f, 1.f, DayF) + NightF * 0.0009f;
	CurExposureFinal = CurParams.ExposureBias - NightF * 0.60f; // P14: night stop-down 2.1 -> 1.3 EV (keeps night dark-blue but readable, stars visible)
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
		const float SunLightI = FMath::Max(CurSunIntensity + Flash, 0.38f * NightF);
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
		float MoonI = 0.85f * NightF; // P14: moon key 0.16 -> 0.30 (readable moonlit dunes; still far below the old 0.65 that washed night out to blue noon)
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

	// ---- P14 starfield visibility: full on a clear night, dimmed by the cloud deck / storm dust, 0 by day ----------
	if (StarMID)
	{
		const float CloudOcc = FMath::Clamp((CurCloudCoverage + 0.30f) * 1.35f, 0.f, 1.f);
		const float WeatherDim = bStormyW ? 0.04f : (bOvercastW ? 0.20f : 1.f);
		const float StarNight = NightF * (1.f - 0.82f * CloudOcc) * WeatherDim;
		StarMID->SetScalarParameterValue(TEXT("Night"), StarNight);
	}

	// ---- P27 celestial bodies: sun / moon direction, visibility occlusion, weather colour, lunar phase ------------
	if (CelestialMID)
	{
		const float CloudOcc = FMath::Clamp((CurCloudCoverage + 0.30f) * 1.35f, 0.f, 1.f);
		float SunOcc = 1.f, MoonOcc = NightF;
		if (TargetWeather == EFuelWeather::Sandstorm) { SunOcc = 0.30f; MoonOcc *= 0.55f; }
		else if (TargetWeather == EFuelWeather::Thunder) { SunOcc = 0.10f; MoonOcc *= 0.25f; }
		else if (TargetWeather == EFuelWeather::Blizzard) { SunOcc = 0.30f; MoonOcc *= 0.45f; }
		SunOcc *= (1.f - 0.45f * CloudOcc) * FMath::SmoothStep(-0.045f, 0.020f, static_cast<float>(SunDir.Z));
		MoonOcc *= (1.f - 0.35f * CloudOcc);
		// lunar phase: slow synodic drift (29.53 days); +-0.95 rad around full -> gibbous with a readable terminator
		const float MoonCycle = FMath::Fmod(static_cast<float>(DayIndex) + TimeOfDayHours / 24.f, 29.53f) / 29.53f;
		MoonPhaseRad = 0.95f * FMath::Sin(2.f * PI * MoonCycle);
		CelestialMID->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(static_cast<float>(SunDir.X), static_cast<float>(SunDir.Y), static_cast<float>(SunDir.Z), 0.f));
		CelestialMID->SetVectorParameterValue(TEXT("MoonDir"), FLinearColor(static_cast<float>(MoonDir.X), static_cast<float>(MoonDir.Y), static_cast<float>(MoonDir.Z), 0.f));
		CelestialMID->SetVectorParameterValue(TEXT("SunColor"), FLinearColor(CurSunColor.R, CurSunColor.G, CurSunColor.B, 1.f));
		CelestialMID->SetScalarParameterValue(TEXT("SunOcc"), SunOcc);
		CelestialMID->SetScalarParameterValue(TEXT("MoonOcc"), MoonOcc);
		CelestialMID->SetScalarParameterValue(TEXT("MoonPhase"), MoonPhaseRad);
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
