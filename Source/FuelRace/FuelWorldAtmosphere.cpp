// ============================================================================
// 文件：FuelWorldAtmosphere.cpp
// 所属模块：世界（World 光照、大气、昼夜、天气与风场）
// 文件职责：
//   1. BuildLighting：配置后处理（P1 清晰度、P3 3A 电影级调色/曝光窗口/SSAO/Lumen）、挂载 5 个后处理混合材质
//      （P4 热浪 M_HeatHaze、P14 星空 M_FuelStars、P27 日月与晕影 M_FuelCelestial）、绑定 P6 风场 MPC 与 P10 体积云材质；
//   2. BuildWeatherFX：创建雨/雪/飞沙三套 ISM 粒子组件与粒子数组（每套固定数量，初始全部藏在 z=-50000cm）；
//   3. MakeWeatherParams：四种天气（晴/沙尘暴/雷雨/暴风雪）的目标参数表（太阳、天光、雾、散射、曝光、大灯、抓地、风、体积云）；
//   4. SetWeather / SetTimeOfDayHours / SetEnvOverride / GetTimeString：天气切换（可瞬间/渐变）、跳时、P16 赛前环境覆盖；
//   5. UpdateDayCycle：推进 24h 时钟（受 EnvTimeScale 时间流速缩放）与 4 小时自动天气日程；
//   6. UpdateWeatherVisuals：每帧把“天气渐变参数 × 太阳高度时刻因子”混合后写入太阳光/月光/天光/天空大气/高度雾/后处理/
//      热浪/体积云/星空/日月晕影/风场 MPC，并驱动雷雨闪电随机闪光。
// ============================================================================

#include "FuelWorld.h"
#include "FuelShadowRefresh.h"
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
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Sound/SoundBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "FuelWorldInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildLighting
// 作用：一次性配置世界光照与大气（分步构建第 3 步调用）。
//   1) 后处理基础：自动曝光偏移、泛光、暗角、胶片曲线、饱和度/对比度、关闭动态模糊与胶片颗粒、锐化 1.18、白平衡 6250K；
//   2) P3 3A 电影级调色：高光偏暖/阴影偏冷的分离色调、镜头光晕、收紧的自动曝光区间（0.86..1.15）、SSAO 接触阴影、Lumen 质量；
//   3) 把三个后处理材质（热浪/星空/日月）各建一个 MID 以权重 1 加入 WeightedBlendables（同一 Before-Bloom 槽位）；
//   4) 绑定 MPC_FuelWind 参数集合实例（供地形材质共享风场）；绑定体积云示例材质实例到 CloudLayer。
// ----------------------------------------------------------------------------
void AFuelWorld::BuildLighting()
{
	FPostProcessSettings& S = PostProcess->Settings;
	// ── 1) 后处理基础参数（P1 清晰度：强锐化、无颗粒、极低色散；关闭运动模糊只保留少量上限）──
	S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.2f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.46f; // P63：0.48→0.46（最终值在下方 3A 段再次确认）
	S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.26f;
	S.bOverride_FilmSlope = true; S.FilmSlope = 0.9f;
	S.bOverride_FilmToe = true; S.FilmToe = 0.55f;
	// ── P63 清晰度：去色散 0.02→0（边缘不再出现彩边）、锐化 1.24→1.50（补偿 TSR 时间累积的轻微软化）、
	//    对比度 1.09→1.12 / 饱和度 1.08→1.10（沙色更通透不发灰）；泛光 0.58→0.46、尺寸 1.6→1.35（少一层雾蒙蒙的光晕）──
	S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.10, 1.10, 1.10, 1.0);
	S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.12, 1.12, 1.12, 1.0);
	S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = 0.0f;
	S.bOverride_MotionBlurMax = true; S.MotionBlurMax = 0.4f;
	// P1 clarity pass: stronger tonemapper sharpen, no film grain (grain read as mush over the sand at 1440p) and no
	// chromatic fringe. FFuelGraphics::Apply() runs TSR at its top history-update permutation at every TSR tier.
	S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.0f;
	S.bOverride_Sharpen = true; S.Sharpen = 1.50f; // P63 清晰度：1.24 → 1.50
	S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.0f;
	S.bOverride_WhiteTemp = true; S.WhiteTemp = 6250.f;
	S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.12f;
	// ---- P3 3A cinematic grade: filmic tonemap with split-toned shadows (cool) / highlights (warm), optical sun flare,
	// tight exposure window so day / storm / sunset keep consistent contrast, SSAO contact grounding, Lumen quality.
	// ── 2) P3 3A 电影级调色：分离色调（阴影冷/高光暖）、光学太阳光晕、收紧曝光窗口（0.86..1.15，升/降速度 2.4/1.6）、
	// SSAO 接触阴影（强度 0.68、半径 120cm），色调映射加宽色域 ──
	S.bOverride_LensFlareBokehSize = true; S.LensFlareBokehSize = 4.5f;
	S.bOverride_LensFlareThreshold = true; S.LensFlareThreshold = 8.0f;
	S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.46f;
	S.bOverride_BloomSizeScale = true; S.BloomSizeScale = 1.35f;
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
	// ── P46 画面质感：AO 强度 0.68→0.80、半径 120→150cm（动态阴影生效后，接触缝隙/车底更“落地”）──
	S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.80f;
	S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 150.f;
	S.bOverride_AmbientOcclusionQuality = true; S.AmbientOcclusionQuality = 100.f;
	// P10 perf: Lumen quality multipliers back to the engine default (1.0). The 1.5-2.0 bumps doubled final-gather and
	// reflection trace resolution (4x the rays) for detail TSR + the desert albedo never resolves; card detail stays 1.0.
	// ── P10 性能：Lumen 质量倍率全部恢复引擎默认 1.0（此前 1.5-2.0 的倍率让最终汇聚/反射追踪射线量翻倍）──
	// ── P101：Lumen 场景视距收回到引擎默认 200m（此前 320m 让 200–320m 外的岩石/灌木也持续进 Lumen Scene 更新卡片并占
	//    Surface Cache / Radiosity 预算；超过 200m 的地形与远景由屏幕探针的屏幕深度追踪和天光/SkyAtmosphere 负责，观感无差）──
	S.bOverride_LumenSceneDetail = true; S.LumenSceneDetail = 1.0f;
	S.bOverride_LumenSceneLightingQuality = true; S.LumenSceneLightingQuality = 1.0f;
	S.bOverride_LumenSceneViewDistance = true; S.LumenSceneViewDistance = 20000.f;
	S.bOverride_LumenFinalGatherQuality = true; S.LumenFinalGatherQuality = 1.0f;
	S.bOverride_LumenReflectionQuality = true; S.LumenReflectionQuality = 1.0f;

	// ---- P4 desert heat shimmer: full-screen post-process blendable (M_HeatHaze), weight fixed at 1 and effect
	// amount driven per frame through its "Strength" scalar (0 at night / rain -> identity pass-through).
	// ── P4 沙漠热浪：M_HeatHaze 作为后处理混合材质，权重固定 1，强度通过 Strength 标量逐帧驱动（夜间/雨天为 0 等同直通）──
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
	// ── P14 夜空星野：M_FuelStars 程序化星场后处理混合材质，Night 参数由 UpdateWeatherVisuals 按夜晚/云量/天气驱动；
	// 相机基向量（CamFwd/CamRight/CamUp/TanH/TanV）在 UpdateParticles 中逐帧写入，供每个像素重建世界空间视线并采样星点 ──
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
	// ── P27 天体：M_FuelCelestial 负责太阳/月亮圆盘与面向太阳的晕影（SunOcc/MoonOcc/SunVignette 等参数），
	// 方向、可见度与月相由 UpdateWeatherVisuals 逐帧写入 ──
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

	// ---- P102 distant mountain range: heightfield-raymarched post-process blendable (M_FuelMountains).
	// Added AFTER the celestial disc so its sky-composite occludes the sun / stars that sit behind a ridge.
	// Camera basis + CamPos are written every frame in UpdateParticles; SunDir / SunColor / Daylight / WeatherVis /
	// HazeK are written in UpdateWeatherVisuals. Technique: heightfield march + 5-step bisection, 9-tap normal,
	// folded strata + altitude/slope snow, 10-step soft shadow, atmospheric extinction blended against the sky pixel.
	// ── P102 远山：高度场光线步进后处理混合材质 M_FuelMountains（排在日月之后，山脊可遮挡其后的太阳/星辰）——
	// 相机基向量/CamPos 在 UpdateParticles 逐帧写入，太阳方向/颜色/昼间系数/天气可见度/雾消光在 UpdateWeatherVisuals 写入 ──
	MountainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelMountains.M_FuelMountains"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (MountainMat)
	{
		MountainMID = UMaterialInstanceDynamic::Create(MountainMat, this);
		MountainMID->SetScalarParameterValue(TEXT("WeatherVis"), 1.f);
		MountainMID->SetScalarParameterValue(TEXT("Daylight"), 1.f);
		MountainMID->SetScalarParameterValue(TEXT("HazeK"), 0.007f);
		MountainMID->SetVectorParameterValue(TEXT("HazeColor"), FLinearColor(0.66f, 0.75f, 0.88f, 1.f));
		PostProcess->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, MountainMID));
		UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] P102 M_FuelMountains post-process blendable attached (weight=1, distance raymarch MID)"));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-ATMO] M_FuelMountains missing - distant mountain range disabled"));
	}

	// ---- P6 wind-driven terrain flow: MPC_FuelWind is sampled by M_SinaiTerrain (and any other material that opts in)
	// for ripple creep / gust sheets / saltation streaks / spindrift. The values are written every frame from the weather
	// wind vector inside UpdateWeatherVisuals, so the sandstorm particles and the ground share one wind. ----
	// ── P6 风驱动地表流动：绑定 MPC_FuelWind，M_SinaiTerrain 读取它做波纹蠕动/阵风波纹/跃移条纹/飞雪，每帧由 UpdateWeatherVisuals 写入 ──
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
	// ── P10 体积云：使用引擎自带示例体积云材质 m_SimpleVolumetricCloud_Inst（参数 Cloud_GlobalCoverage/Cloud_GlobalDensity/
	// Cloud_AlbedoColor/StormClouds），包一层 MID 后交给 CloudLayer，光照由太阳光 + 天空大气透射物理驱动 ──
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

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildWeatherFX
// 作用：创建三套天气粒子组件与粒子池数据（分步构建第 10 步调用）：
//   RainISM（立方体 650 个，蓝色半透明雨滴）、SnowISM（球体 520 个，白色雪花）、DustISM（球体 420 个，土黄色沙尘——已被
//   UFuelSandstormComponent 取代，仅保留并始终隐藏）。
// 说明：ISM 均为 Movable、无碰撞、不投影、不影响距离场光照；初始实例全部放在 z=-50000cm 并隐藏，粒子数组用固定种子 9127
//   随机初始化在相机周围的盒形体积内（雨 ±38m×±18m、雪 ±30m×±16m、沙尘 ±38m×±9m）。
// ----------------------------------------------------------------------------
void AFuelWorld::BuildWeatherFX()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	// ── 粒子材质工厂：从 M_FuelParticle 母材质创建带 BaseColor/Opacity 的 MID ──
	auto MakePartMID = [this](const FLinearColor& Color, float Opacity)
	{
		if (!ParticleMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(ParticleMaster, this);
		M->SetVectorParameterValue(TEXT("BaseColor"), Color);
		M->SetScalarParameterValue(TEXT("Opacity"), Opacity);
		ParticleMIDs.Add(M);
		return M;
	};
	// ── ISM 工厂：创建并注册粒子实例化网格组件，预分配 Count 个实例（全部藏在 z=-50000cm），初始隐藏，无碰撞不投影 ──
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

	UMaterialInstanceDynamic* SnowMID = MakePartMID(FLinearColor(0.90f, 0.95f, 1.0f), 0.92f);
	UMaterialInstanceDynamic* SandMID = MakePartMID(FLinearColor(0.64f, 0.41f, 0.22f), 0.22f);
	// P47：旧版“650 个立方体雨滴”已废弃，雨丝/雨幕/溅水花改由 BuildRainFX() 用拉长柔边条带 + 专用材质重建
	RainISM = nullptr;
	SnowISM = MakeISM(TEXT("SnowISM"), Sphere, SnowMID, 520);
	DustISM = MakeISM(TEXT("DustISM"), Sphere, SandMID, 420);
	// Avoid stretched shadows/normals from cube default material: we only need unlit particle master.

	// ── 用固定种子初始化雪/沙两组粒子的初始位置、种子、相位与尺寸（雨滴改走 RainStreaks）──
	FRandomStream R(9127);
	RainParts.Reset();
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
	SnowTransforms.SetNum(520); SandTransforms.SetNum(420);
	for (int32 I = 0; I < 520; ++I) SnowTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < 420; ++I) SandTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	// P47：构建雨丝/雨幕/溅水花 ISM、镜头雨滴后处理混合材质、湿润度 MPC 实例
	BuildRainFX();
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::MakeWeatherParams
// 作用：返回某种天气的目标 FWeatherParams（太阳强度/颜色/俯仰/偏航、天光强度/颜色、雾浓度/颜色/衰减、
//   Mie/Rayleigh 散射倍率、曝光偏移、大灯系数、抓地系数、风向量、P10 体积云覆盖度偏移/密度/反照率/风暴云开关）。
// 说明：晴（P0 峡谷光照：更亮天光补光，SS3 背阴岩壁不再压成死黑）、沙尘暴（喀新风琥珀色、高雾、强风 2200/650）、
//   雷雨（暗青蓝、积雨云砧+风暴胞、抓地 0.82）、暴风雪（白化、抓地 0.72，仅主世界雪地赛事使用）。
// ----------------------------------------------------------------------------
AFuelWorld::FWeatherParams AFuelWorld::MakeWeatherParams(EFuelWeather W) const
{
	FWeatherParams P;
	switch (W)
	{
	// ── 晴：{ 太阳 8.0 / (1,0.92,0.82)、天光 1.42、雾 0.0022、风 (80,40)、云覆盖 -0.28 散状高积云 } ──
	case EFuelWeather::Clear:
		// P0 canyon lighting: brighter sky fill + slightly lifted exposure so shadowed slot walls (SS3) stop crushing to black.
		P.SunIntensity = 8.6f; P.SunColor = FLinearColor(1.f, 0.93f, 0.83f); P.SunPitch = -33.f; P.SunYaw = -52.f;
		P.SkyIntensity = 1.52f; P.SkyColor = FLinearColor(0.82f, 0.89f, 1.f);
		P.FogDensity = 0.0017f; P.FogColor = FLinearColor(0.62f, 0.73f, 0.89f); P.FogFalloff = 0.16f; // P63 清晰度：0.0022→0.0017（近中景少一层灰雾）；P69 雾色偏冷蓝，地平线更干净
		// P69 强化天空观感：Rayleigh 1.35 → 1.95（天顶更深邃的钴蓝渐变，越往高处越蓝）、Mie 0.5 → 0.28（压掉整片发白的灰雾感，只在
		// 太阳方向留一圈暖色日晕）、云量 -0.28 → -0.02 且密度 0.0075 → 0.015（晴空出现成团、顶部受光/底部带影的立体积云）。
		P.MieScale = 0.25f; P.RayleighScale = 1.65f; P.ExposureBias = 0.36f; P.HeadlightFactor = 0.f; P.Grip = 1.f;
		P.WindX = 80.f; P.WindY = 40.f;
		// P10 fair-weather deck: scattered high cumulus, bright warm-white
		P.CloudCoverage = -0.34f; P.CloudDensity = 0.016f; P.CloudAlbedo = FLinearColor(1.0f, 1.0f, 1.0f, 0.55f); P.CloudStorm = 0.f;
		break;
	// ── 沙尘暴：{ 太阳 5.4 暖橙、雾 0.060 土黄、Mie 2.6、大灯 0.85、抓地 0.92、强风 (2200,650)、云覆盖 +0.30 赭色沙云 } ──
	case EFuelWeather::Sandstorm:
		P.SunIntensity = 5.4f; P.SunColor = FLinearColor(1.f, 0.76f, 0.52f); P.SunPitch = -34.f; P.SunYaw = -45.f;
		P.SkyIntensity = 1.0f; P.SkyColor = FLinearColor(1.f, 0.84f, 0.68f);
		P.FogDensity = 0.060f; P.FogColor = FLinearColor(0.60f, 0.43f, 0.27f); P.FogFalloff = 0.085f;
		P.MieScale = 2.6f; P.RayleighScale = 1.1f; P.ExposureBias = 0.35f; P.HeadlightFactor = 0.85f; P.Grip = 0.92f;
		P.WindX = 2200.f; P.WindY = 650.f;
		// P10 haboob: thick rolling dust-laden cloud deck, ochre-brown
		// P69 强化天空观感：沙暴云层更厚实压顶
		P.CloudCoverage = 0.40f; P.CloudDensity = 0.026f; P.CloudAlbedo = FLinearColor(0.78f, 0.585f, 0.40f, 0.55f); P.CloudStorm = 0.f;
		break;
	// ── 雷雨：{ 太阳 1.5 冷蓝、天光 0.85、雾 0.042 深灰蓝、曝光 0.65、抓地 0.82、风 (500,220)、云覆盖 +0.78 暗板岩砧 + StormClouds=1 } ──
	case EFuelWeather::Thunder:
		P.SunIntensity = 1.5f; P.SunColor = FLinearColor(0.55f, 0.68f, 0.95f); P.SunPitch = -52.f; P.SunYaw = -35.f;
		P.SkyIntensity = 0.85f; P.SkyColor = FLinearColor(0.45f, 0.55f, 0.75f);
		P.FogDensity = 0.042f; P.FogColor = FLinearColor(0.115f, 0.145f, 0.185f); P.FogFalloff = 0.12f;
		P.MieScale = 2.8f; P.RayleighScale = 0.7f; P.ExposureBias = 0.65f; P.HeadlightFactor = 1.0f; P.Grip = 0.82f;
		P.WindX = 500.f; P.WindY = 220.f;
		// P10 cumulonimbus: near-overcast dark slate anvil deck with the material's storm cell layer enabled
		P.CloudCoverage = 0.92f; P.CloudDensity = 0.050f; P.CloudAlbedo = FLinearColor(0.18f, 0.20f, 0.26f, 0.62f); P.CloudStorm = 1.f; // P69：更暗的板岩积雨云砧，压出暴风雨天空的压迫感
		break;
	// ── 暴风雪：{ 太阳 2.4、天光 1.75、雾 0.09 冷白、抓地 0.72、风 (-850,450)、云覆盖 +0.95 冷白厚雪云 } ──
	case EFuelWeather::Blizzard:
		P.SunIntensity = 2.4f; P.SunColor = FLinearColor(0.78f, 0.88f, 1.f); P.SunPitch = -33.f; P.SunYaw = 25.f;
		P.SkyIntensity = 1.75f; P.SkyColor = FLinearColor(0.78f, 0.86f, 1.f);
		P.FogDensity = 0.09f; P.FogColor = FLinearColor(0.66f, 0.77f, 0.9f); P.FogFalloff = 0.075f;
		P.MieScale = 3.6f; P.RayleighScale = 1.2f; P.ExposureBias = 0.7f; P.HeadlightFactor = 1.0f; P.Grip = 0.72f;
		P.WindX = -850.f; P.WindY = 450.f;
		// P10 whiteout: solid cold snow deck
		P.CloudCoverage = 0.92f; P.CloudDensity = 0.050f; P.CloudAlbedo = FLinearColor(0.84f, 0.89f, 0.97f, 0.50f); P.CloudStorm = 0.f;
		break;
	}
	return P;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SetWeather
// 作用：切换目标天气：重建 TgtParams（叠加 P16 赛前云量偏移与风力倍率）→ 把天气槽同步到当前时刻所在的 4 小时槽 →
//   bInstant=true 时把所有当前参数直接对齐目标（并 RecaptureSky 重捕天光）；重置闪电计时；
//   显示/隐藏雨/雪 ISM（DustISM 始终隐藏，沙尘由沙暴引擎负责）→ 立即调用一次 UpdateWeatherVisuals(0) 应用外观 → 打印日志。
// 说明：非瞬间模式下，手动/赛事天气会保持到下一个 4 小时日程边界，之后 24h 时刻表重新接管。
// ----------------------------------------------------------------------------
void AFuelWorld::SetWeather(EFuelWeather InWeather, bool bInstant)
{
	TargetWeather = InWeather;
	// ── 重建目标参数并叠加 P16 赛前环境覆盖（云量偏移 + 风力倍率）──
	TgtParams = MakeWeatherParams(InWeather);
	// P16: pre-event environment override (cloud coverage bias + wind multiplier) rides on every target rebuild.
	TgtParams.CloudCoverage = FMath::Clamp(TgtParams.CloudCoverage + EnvCloudBias, -0.95f, 0.95f);
	TgtParams.WindX *= EnvWindScale;
	TgtParams.WindY *= EnvWindScale;
	// Manual / event weather holds until the next 4-hour schedule boundary, then the 24h timetable takes over again.
	WeatherSlotIndex = FMath::Clamp(FMath::FloorToInt(TimeOfDayHours / 4.f), 0, 5);
	// ── 瞬间生效：当前参数、雾、大灯、抓地、风、体积云全部直接对齐目标，并重捕天光 ──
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
	// ── 基础球体沙尘粒子被沙暴引擎取代，始终隐藏；雨/雪按天气显隐 ──
	if (DustISM) DustISM->SetVisibility(false); // basic sphere sandstorm superseded by UFuelSandstormComponent
	UpdateWeatherVisuals(0.f);
	UE_LOG(LogTemp, Display, TEXT("[FR-ATMO] weather=%d instant=%d fog=%.4f secondFog=%.4f fogColor=(%.2f,%.2f,%.2f) aerial=%.2f heat=%.2f"), (int32)InWeather, bInstant ? 1 : 0, CurFogDensityFinal, CurSecondFogFinal, CurFogColorFinal.R, CurFogColorFinal.G, CurFogColorFinal.B, CurAerialFinal, CurHeatHazeStrength);
}

// 跳到指定游戏时刻（0..24 取模），同步天气槽并立刻刷新天气外观（Dt=0，不会触发渐变跳变）
void AFuelWorld::SetTimeOfDayHours(float Hours)
{
	TimeOfDayHours = FMath::Fmod(FMath::Max(0.f, Hours), 24.f);
	WeatherSlotIndex = FMath::Clamp(FMath::FloorToInt(TimeOfDayHours / 4.f), 0, 5);
	UpdateWeatherVisuals(0.f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SetEnvOverride
// 作用：P16 赛前环境覆盖（Event Setup 界面）：云量偏移（-0.5..+0.5）、风力倍率（0.5..1.5）、龙卷风模式（0 不生成/1 标准/2 强）。
//   云量与风力会重新叠加到当前天气目标参数上（对后续 SetWeather/时刻表切换持续有效）；龙卷风模式下发给沙暴引擎。
// ----------------------------------------------------------------------------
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

// 把当前游戏时刻格式化为 "HH:MM" 显示字符串（HUD 时钟用）
FString AFuelWorld::GetTimeString() const
{
	const int32 TotalMin = FMath::FloorToInt(FMath::Fmod(FMath::Max(0.f, TimeOfDayHours), 24.f) * 60.f);
	return FString::Printf(TEXT("%02d:%02d"), (TotalMin / 60) % 24, TotalMin % 60);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateDayCycle
// 作用：推进 24 小时时钟：默认 DayMinutes=24 现实分钟走完一天（现实 1 秒 = 游戏 1 分钟），再乘以 P28 环境菜单的
//   时间流速倍率 EnvTimeScale（0 冻结时钟，最高 32 倍加速）；跨过 24 点则 DayIndex++。
//   若开启自动天气（bDynamicWeather），当时刻进入新的 4 小时槽（0/4/8/12/16/20 点）时用 PickAutoWeather 确定性挑选
//   下一时段天气，若与当前目标不同则调用 SetWeather(Next, false) 渐变过去。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateDayCycle(float Dt)
{
	if (Dt <= 0.f) return;
	// 24h clock: default 24 real minutes per day -> 1 real second = 1 game minute.
	// P28: EnvTimeScale is the Event Setup "TIME SPEED" multiplier (0 = clock frozen, up to 32x time-lapse).
	// ── 时钟推进：Dt × (24 / 一天现实秒数) × 时间流速倍率 ──
	TimeOfDayHours += Dt * (24.f / FMath::Max(0.25f, DayMinutes * 60.f)) * EnvTimeScale;
	while (TimeOfDayHours >= 24.f) { TimeOfDayHours -= 24.f; ++DayIndex; }
	// ── 自动天气日程：跨入新的 4 小时时段槽时确定性挑选并切换天气 ──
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

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateWeatherVisuals
// 作用：每帧把天气状态写入渲染组件（本文件的核心函数）。处理流程：
//   1) 用指数平滑系数 A = 1-exp(-0.50·Dt) 把 CurParams 各字段（含体积云）向 TgtParams 渐变（约 6 秒“锋面推进”，Dt=0 时不推进，
//      瞬间切换由 SetWeather(bInstant=true) 负责）；
//   2) 按西奈纬度 29.5°N、12 月赤纬 -21° 计算太阳方向与高度角，派生白昼/黑夜/金色时刻/大灯等因子；
//   3) 把天气外观与时刻外观混合：太阳颜色/强度、天光、雾色/雾浓度、曝光、散射倍率；
//   4) P4 大气纵深三层：远景空气透视倍率、第二层远霾浓度、面阳定向内散射辉光；P4/P10 热浪强度（晴午最强，暴风雨/夜为 0）；
//   5) 雷雨闪电：随机间隔 3..7.5s 触发 0.24s 闪光（同时播放雷声 2D 音效）；
//   6) 写入太阳光（夜间保留 0.38 残余照向天空大气以维持深蓝而非纯黑）、月光（背日、夜晚 0.85·NightF）、天光、天空大气 Mie/Rayleigh/
//      空气透视/尘埃颜色、指数高度雾（浓度、内散射、体积雾消光、第二层雾、定向内散射）、后处理（曝光偏移/暗角）、热浪 Strength；
//   7) P10 体积云：按时刻染色（金色时刻暖橙、夜晚月光蓝、闪电发白），夜间略减覆盖让星月可见；写入太阳/月亮/闪电颜色、覆盖度、密度、StormClouds；
//   8) P14 星空 Night 参数（夜晚 × 云量遮蔽 × 天气衰减）；P27 天体：日月方向/可见度（按天气与云量遮蔽）/月相（29.53 天朔望周期缓漂）；
//   9) P6 风场 MPC：阵风包络 × 风力等级 × FR_WIND_BOOST 调试图层次 → WindStrength；平流距离 WindPhaseM 累加 → 驱动地形沙流动画；
//      每 4 秒打印一次遥测日志。
// 参数：Dt 帧间隔（秒）；Dt=0 表示仅重新推送当前外观（不推进渐变、不触发闪电/风场累加以外的时间相关状态）。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateWeatherVisuals(float Dt)
{
	// Weather look cross-fade (P28: slowed to ~6 s so a weather change reads as a front rolling in — the whole
	// rig incl. clouds / fog / wind / sandstorm ramps gradually instead of snapping).
	// P28: the cross-fade must only advance with real frame time.  A Dt = 0 call (SetTimeOfDayHours / SetEnvOverride
// re-push the current visuals) used to force A = 1 and snap every weather value to its target, which made a
// weather / sandstorm change jump instead of ramping in.  Instant changes go through SetWeather(bInstant = true).
	// ── 1) 天气渐变系数：约 6 秒完成过渡（Dt=0 时 A=0，不改变当前值，避免瞬间跳变）──
	// ── P66（用户："天气切换过于生硬，尤其是雨天，应该先小雨再大雨甚至暴雨"）：过渡再放慢并分目标——雷雨/雨后（RainAmount>0.01）
	//    用 0.22（tau≈4.5s，约 16s 走完 97%），与 FuelWorldRain 的降雨分级（小雨 5.5s → 大雨 5.5s → 暴雨 5.5s）同步推进；
	//    其他天气 0.32（约 12s）；bInstant 的瞬间切换仍由 SetWeather 直接对齐，不受影响。──
	const float FadeRate = (TargetWeather == EFuelWeather::Thunder || RainAmount > 0.01f) ? 0.22f : 0.32f;
	const float A = Dt > 0.f ? 1.f - FMath::Exp(-FadeRate * Dt) : 0.f;
	// ── 逐字段平滑插值：太阳/天光/雾/散射/曝光/大灯/抓地/风 ──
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

	// P91-3 晴日沙漠白昼：赤纬 -21°(12月) 会让太阳 17:00 前落山、上午 8:24 高度角仅 17°，晴天清早/傍晚整体偏暗发灰。
	// 改用西奈春秋季代表赤纬 -12°：日出约 06:25、日落约 17:35、8:24 高度角 23.5°、正午 48°，白昼更长更亮。
	FVector SD;
	float ElevDeg = 0.f;
	FuelWorldLocal::SunDirectionFromHour(TimeOfDayHours, 29.5f, -12.f, SD, ElevDeg);
	SunDir = SD.GetSafeNormal();
	SunElevationDeg = ElevDeg;

	// Sun-elevation driven look factors (reference: Day Sequence's time-slot looks / Simple Day/Night Cycle):
	//   Elev < -6 deg : night  (moon fill, blue fog, raised exposure, headlights on)
	//   -6..+6 deg    : blue-hour / sunrise-sunset blend
	//   +4..+24 deg   : golden hour (warm low sun + amber haze) fading to neutral daylight
	// ── 由太阳高度角派生的时刻因子：Elev<-6° 夜（月光补光/蓝雾/提曝光/大灯）；-6..+6° 蓝调时刻/日出日落混合；
	// +4..+24° 金色时刻（低角度暖阳+琥珀霾）逐渐过渡到中性白昼；HeadlightNight 随太阳升起淡出 ──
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

	// ── 3) 时刻着色：太阳/天光/雾色按金色时刻与夜晚因子混合（P14：夜空与夜雾提亮数档，午夜偏月光蓝而非全黑）──
	CurSunColor = FMath::Lerp(CurParams.SunColor, GoldenSun, GoldF * 0.85f);
	CurSunIntensity = CurParams.SunIntensity * SunUpF;
	CurSkyColor = FMath::Lerp(CurParams.SkyColor, NightSkyColor, NightF * 0.85f);
	CurSkyIntensity = FMath::Lerp(0.44f, CurParams.SkyIntensity, DayF); // P91-3: 夜间天光 0.30 -> 0.44，晴夜沙丘仍保有月光轮廓不再死黑
	const FLinearColor FogCol = FMath::Lerp(CurParams.FogColor, GoldenFog, GoldF * 0.5f);
	// ── P83-1 沙暴黄昏/夜间去蓝：沙尘暴悬浮的是赭色沙尘，不能沿用晴夜/月光的蓝色 NightFog ──
	// 此前 17:26 后 NightF 快速升高，0.060 高密度沙暴雾被混成蓝灰 NightFog(0.044,0.058,0.108)，
	// 把近中景沙地/盐壳整片染蓝（用户反馈“部分沙地贴图发蓝”）；沙暴夜雾改为同亮度/更暗的暖赭尘色，
	// 保持能见度与黄昏压暗观感，仅去掉蓝染色。非沙暴天气仍用原月光蓝 NightFog。
	const FLinearColor DustNightFog(0.105f, 0.078f, 0.055f, 1.f);
	const bool bDustStormNight = (TargetWeather == EFuelWeather::Sandstorm);
	const FLinearColor NightFogUse = bDustStormNight ? DustNightFog : NightFog;
	CurFogColorFinal = FMath::Lerp(FogCol, NightFogUse, NightF);
	CurFogDensityFinal = CurParams.FogDensity * FMath::Lerp(1.25f, 1.f, DayF) + NightF * 0.0009f;
	// ── P14 夜间曝光：压暗 1.3 EV（原 2.1 EV 过暗）——夜晚保持深蓝可读且能看见星星 ──
	CurExposureFinal = CurParams.ExposureBias - NightF * 0.42f; // P91-3: 夜间压暗 0.60 -> 0.42 EV，晴夜仍能看清沙地但明显暗于白昼
	CurRayleighFinal = CurParams.RayleighScale * FMath::Lerp(0.85f, 1.f, DayF);
	CurMieFinal = CurParams.MieScale * (1.f + GoldF * 0.35f + NightF * 0.25f);

	// ---- P4 aerial depth layering -----------------------------------------------------------------------------
	// Three distance bands read apart: near sand stays warm & crisp; the ground dust layer (fog 1) veils mid-distance
	// valleys; the suspended haze (fog 2) + scaled sky-atmosphere aerial perspective melt 5-30 km ridges into a cool,
	// pale sky-toned silhouette. Directional inscattering adds a warm forward-scattered glow toward the sun.
	// ── P68-5 远景层次感优化：在 P63 清晰度基础上适度拉大“近-中-远”三层透视差 ──
	//   近景：地面尘雾层（fog1）保持 P63 的低浓度 0.0017（沙近处依旧锐利）；
	//   中远景：远距离悬浮霾（fog2）从雾浓度的 1.0% 提到 3.4%（仍远低于风暴天 6%/7%，不会冲白地平线），
	//           且把第二层雾高度衰减从 0.0012 提到 0.006：低洼盆地积霾、沙脊与远山顶部更清透 → 远山一层层退开的轮廓；
	//   极远景：天空大气空气透视倍率 1.03 → 1.10（金色时刻再 +0.10），5–30km 山脊向冷色天空渐隐；面阳霾辉光略增 0.028→0.036。
	const bool bStormyW = (TargetWeather == EFuelWeather::Sandstorm || TargetWeather == EFuelWeather::Blizzard);
	const bool bOvercastW = (TargetWeather == EFuelWeather::Thunder);
	// far-distance aerial perspective: thicker at noon / golden hour (distant ridges dissolve into sky colour), lighter
	// in storms where the dust fog itself already owns the visibility.
	// NOTE: tuned conservatively - the first pass (aerial 2.15-3.0 + second fog 30% + glow 1.0) white-washed the horizon;
	// p10 pixel probe showed why: the ExponentialHeightFog directional-inscattering glow defaults to BLACK in UE, so any
	// non-trivial luminance (0.30-0.42) stacks on SkyAtmosphere's own Mie sun aureole and clips the whole sun-side sky to
	// white (centre-top pixel 0.66 -> 0.94). Now: aerial only lifts the far band ~5-10%, glow is a faint warm kiss
	// (<= 0.10 luminance) that reads as golden-hour warmth without touching the sky.
	// ── 4) P4 大气纵深分层：近沙暖而清晰 / 地面尘雾层遮罩中景山谷 / 远距离悬浮霾+空气透视把 5-30km 山脊融进冷色天空；
	// 同时计算第二层雾浓度、面向太阳的霾辉光颜色（正午淡金、金色时刻深琥珀、风暴/阴天减弱）与热浪强度 ──
	const float AerialDay = bStormyW ? 1.01f : (bOvercastW ? 1.03f : (1.10f + GoldF * 0.10f)); // P68-5 远景层次：1.03+0.06 → 1.10+0.10
	CurAerialFinal = FMath::Lerp(0.97f, AerialDay, DayF);
	// long-range suspended haze: P68-5 0.010 → 0.034 (clear/golden), still well below stormy 6%/overcast 7%
	CurSecondFogFinal = CurFogDensityFinal * (bStormyW ? 0.06f : (bOvercastW ? 0.07f : 0.034f));
	// sun-facing haze glow: pale gold at midday, deep amber at golden hour, dimmed under storm dust / overcast
	const FLinearColor HazeNoon(1.0f, 0.86f, 0.66f, 1.f);
	const FLinearColor HazeGold(1.0f, 0.54f, 0.26f, 1.f);
	const float HazeLum = FMath::Lerp(0.020f, 0.036f, DayF) * (bStormyW ? 0.50f : (bOvercastW ? 0.30f : 1.0f)); // P68-5: 0.015/0.028 → 0.020/0.036
	CurDirInscatterFinal = FMath::Lerp(HazeNoon, HazeGold, GoldF) * HazeLum;
	// desert heat shimmer: strongest on clear hot noon, softer at golden hour, hidden by storm dust / rain / night.
	// QA hook: FR_HEAT_BOOST env var amplifies the shimmer (e.g. 3.0) so its refraction is easy to verify in stills.
	static const float HeatBoost = []() { const FString V = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_HEAT_BOOST")); return V.IsEmpty() ? 1.f : FMath::Clamp(FCString::Atof(*V), 0.f, 8.f); }();
	// ── 热浪强度：晴午最热（随太阳高度平滑增强，可用环境变量 FR_HEAT_BOOST 放大便于 QA 观察），沙尘暴降到 0.10，其他天气为 0 ──
	const float NoonHot = FMath::SmoothStep(10.f, 38.f, ElevDeg);
	// P10: gentler shimmer (the P4 noon strength + 0.24 % screen-space UV offset refracted the whole mid-ground into a
	// wobbling blur; the material amplitude was halved as well, so the noon peak is ~28 % of what it was).
	// P63 清晰度：晴午热浪再收敛一档（0.42..0.62 → 0.30..0.44），保留空气蒸腾感但不再把中景烤出明显波纹模糊；沙暴 0.10→0.08 ──
	if (TargetWeather == EFuelWeather::Clear) CurHeatHazeStrength = DayF * FMath::Lerp(0.30f, 0.44f, NoonHot) * HeatBoost;
	else if (TargetWeather == EFuelWeather::Sandstorm) CurHeatHazeStrength = DayF * 0.08f * HeatBoost;
	else CurHeatHazeStrength = 0.f;

	CurFogDensity = CurFogDensityFinal;
	CurHeadlightFactor = FMath::Max(CurParams.HeadlightFactor, HeadlightNight);
	CurGrip = CurParams.Grip;
	CurWindX = CurParams.WindX;
	CurWindY = CurParams.WindY;

	// ── P84：海拔越高风量越大——按玩家所在地形海拔（相对海平面，0..300m 归一）线性放大风速/风场强度/沙尘驱动 ──
	//   0m 处倍率 1.0；300m 及以上倍率 2.25（并保持原风向）。MPC 地形波纹、沙暴流场、飞沙/旗帜/雨丝都读 CurWindX/Y 与 CurWindStrength。
	float AltWindK = 1.f;
	if (APlayerController* WPC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		const APawn* WPawn = WPC->GetPawn();
		const FVector WPos = WPawn ? WPawn->GetActorLocation() : FVector::ZeroVector;
		if (WPawn && (WPos.X != 0.f || WPos.Y != 0.f))
		{
			const float GroundAltM = FMath::Max(0.f, FFuelTerrain::HeightCm(WPos.X, WPos.Y) * 0.01f);
			AltWindK = 1.f + 1.25f * FMath::Clamp(GroundAltM / 300.f, 0.f, 1.f);
		}
	}
	CurWindX *= AltWindK;
	CurWindY *= AltWindK;

	float Flash = 0.f;
	// ── 5) 雷雨闪电：随机 3.0..7.5s 触发一次 0.24s 闪光（强度 9..22），同时播放雷声 2D 音效 ──
	if (TargetWeather == EFuelWeather::Thunder && Dt > 0.f)
	{
		LightningTimer -= Dt;
		if (LightningTimer <= 0.f)
		{
			LightningTimer = FMath::FRandRange(3.0f, 7.5f);
			FlashTimer = 0.24f;
			FlashIntensity = FMath::FRandRange(9.f, 22.f);
			// P62：不再与闪光同帧硬播旧雷声——改为排队近/远雷变体 + 随机延迟（见 AFuelWorld::QueueThunder / UpdateAmbientAudio）
			QueueThunder();
		}
	}
	if (FlashTimer > 0.f)
	{
		FlashTimer = FMath::Max(0.f, FlashTimer - Dt);
		Flash = FlashIntensity * FMath::Clamp(FlashTimer / 0.24f, 0.f, 1.f);
	}

	// ── P81-2 阴影动态刷新频率控制：太阳/月亮方向光旋转按自适应频率节流 ──
	//   引擎 VSM 的 clipmap 缓存键 FClipmapCacheKey{LightDirection, FirstLevel} 对光照方向做精确比较，任何微小旋转都会让整张
	//   方向光缓存失效并在下一帧全量重绘。昼夜时钟每帧推进太阳/月亮方向，以前每帧 SetWorldRotation（哪怕只转 0.004°）都打断缓存；
	//   现在按 ComputeRefreshHz 计算刷新窗口（基准 4Hz，随 EnvTimeScale 升频，帧耗时高时自动降频），窗口之间保持方向不变复用
	//   VSM 缓存；方向变化超过 MaxHoldAngleDeg(0.45°) 或 Dt=0 的即时设置调用（跳时/环境覆盖/瞬时天气）立即刷新，方向未变则不写组件。
	ShadowRefreshHz = FFuelShadowRefresh::ComputeRefreshHz(EnvTimeScale, ShadowFrameMsSmoothed);
	ShadowRefreshInterval = 1.f / FMath::Max(0.25f, ShadowRefreshHz);
	const bool bRealFrame = (Dt > 0.f);
	if (bRealFrame) ShadowRefreshAccum += Dt;
	const bool bShadowRefreshInstant = !bRealFrame;
	const bool bShadowRefreshDue = (ShadowRefreshAccum >= ShadowRefreshInterval);
	bool bAnyLightRotated = false;

	// ── 6) 写入渲染组件：太阳光（夜间保留 0.38·NightF 残余从地平线下照向 SkyAtmosphere，让夜空呈深蓝而非纯黑；-X 轴指向太阳）──
	if (SunLight)
	{
		// At night the direct sun is off, but a faint residual feeds SkyAtmosphere so the sky stays deep blue instead of pure black
		// (it shines from below the horizon, so it contributes no visible diffuse/specular to upward-facing surfaces).
		const float SunLightI = FMath::Max(CurSunIntensity + Flash, 0.38f * NightF);
		SunLight->SetIntensity(SunLightI);
		SunLight->SetLightColor(FMath::Lerp(CurSunColor, FLinearColor(0.78f, 0.86f, 1.0f), FMath::Clamp(Flash / 24.f, 0.f, 0.8f)), false);
		// Directional light travels along its +X axis: aim -X at the sun.
		// ── P81-2：方向未变（<0.002°）不写旋转；窗口到期但方向基本没变也不写（时间冻结时零更新）──
		bool bPushSun = false;
		if (!bSunLightDirApplied)
		{
			bPushSun = true;
		}
		else
		{
			const float SunAngDeg = FFuelShadowRefresh::DirectionAngleDeg(SunDir, AppliedSunLightDir);
			if (SunAngDeg > 0.002f && (bShadowRefreshInstant || bShadowRefreshDue || SunAngDeg > FFuelShadowRefresh::MaxHoldAngleDeg))
			{
				bPushSun = true;
			}
		}
		if (bPushSun)
		{
			SunLight->SetWorldRotation(FRotationMatrix::MakeFromX(-SunDir).Rotator());
			AppliedSunLightDir = SunDir;
			bSunLightDirApplied = true;
			bAnyLightRotated = true;
			if (bRealFrame) ++ShadowSunRotationUpdates;
		}
	}
	// Moon roughly opposite the sun in the sky; clamp its elevation so it stays above the horizon (also drives the HUD moon disc).
	// ── 月光：方向约与太阳相反并夹住高度角 ≥0.20（同时驱动 HUD 月盘）；夜晚强度 0.85·NightF，雷雨/暴风雪再减弱，低于 0.01 隐藏 ──
	const FVector MoonDirTo = FVector(-SunDir.X, -SunDir.Y, FMath::Max(0.20f, -SunDir.Z)).GetSafeNormal();
	MoonDir = MoonDirTo;
	float MoonI = 1.05f * NightF; // P91-3: 月光 0.85 -> 1.05，提升晴夜可见度
	if (TargetWeather == EFuelWeather::Thunder) MoonI *= 0.35f;
	else if (TargetWeather == EFuelWeather::Blizzard) MoonI *= 0.5f;
	if (MoonLight)
	{
		MoonLight->SetVisibility(MoonI > 0.01f);
		MoonLight->SetIntensity(MoonI);
		if (MoonI > 0.01f)
		{
			// ── P81-2：月亮同样按刷新窗口节流；隐藏期间（MoonI<=0.01）不写旋转，下次可见首帧立即对齐（有效标记置 false）──
			bool bPushMoon = false;
			if (!bMoonLightDirApplied)
			{
				bPushMoon = true;
			}
			else
			{
				const float MoonAngDeg = FFuelShadowRefresh::DirectionAngleDeg(MoonDirTo, AppliedMoonLightDir);
				if (MoonAngDeg > 0.002f && (bShadowRefreshInstant || bShadowRefreshDue || MoonAngDeg > FFuelShadowRefresh::MaxHoldAngleDeg))
				{
					bPushMoon = true;
				}
			}
			if (bPushMoon)
			{
				MoonLight->SetWorldRotation(FRotationMatrix::MakeFromX(-MoonDirTo).Rotator());
				AppliedMoonLightDir = MoonDirTo;
				bMoonLightDirApplied = true;
				bAnyLightRotated = true;
				if (bRealFrame) ++ShadowMoonRotationUpdates;
			}
		}
		else
		{
			bMoonLightDirApplied = false;
		}
	}
	// ── P81-1 阴影 LOD · 天体光源阴影重要性筛选（带滞回）──
	//   夜间太阳光仍有 0.38·NightF 残余强度喂 SkyAtmosphere 以维持深蓝夜空，但它已在地平线下、不贡献可见阴影；
	//   以前 SunLight 一直 CastShadows=true，整夜与 MoonLight 各自建一张方向光 VSM（两张 clipmap + 两次深度重绘）。
	//   现在：太阳降到 -2.5° 以下关太阳投影（升到 -0.5° 以上再开）；月亮只在太阳不投影且 MoonI>0.05 时投影（<0.02 关），
	//   夜里只保留一张方向光 VSM；滞回阈值避免黄昏/黎明在阈值附近逐帧切换（SetCastShadows 状态不变时引擎直接早退）。
	{
		const int8 OldSun = SunShadowCasterState;
		if (SunShadowCasterState < 0) SunShadowCasterState = (ElevDeg > -1.0f) ? 1 : 0;
		else if (SunShadowCasterState) { if (ElevDeg < -2.5f) SunShadowCasterState = 0; }
		else if (ElevDeg > -0.5f) SunShadowCasterState = 1;
		if (SunLight) SunLight->SetCastShadows(SunShadowCasterState != 0);
		if (OldSun != SunShadowCasterState)
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-SHADOW] caster sun=%d elev=%.1fdeg"), SunShadowCasterState, ElevDeg);
		}

		const int8 OldMoon = MoonShadowCasterState;
		if (SunShadowCasterState) MoonShadowCasterState = 0;
		else if (MoonShadowCasterState < 0) MoonShadowCasterState = (MoonI > 0.05f) ? 1 : 0;
		else if (MoonShadowCasterState) { if (MoonI < 0.02f) MoonShadowCasterState = 0; }
		else if (MoonI > 0.05f) MoonShadowCasterState = 1;
		if (MoonLight) MoonLight->SetCastShadows(MoonShadowCasterState != 0);
		if (OldMoon != MoonShadowCasterState)
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-SHADOW] caster moon=%d moonI=%.2f sunShadow=%d"), MoonShadowCasterState, MoonI, SunShadowCasterState);
		}
	}
	// ── P81-2 刷新窗口收尾：本帧有任一天体光线旋转则清累积器；否则计入保持帧（VSM 缓存可复用）──
	if (bAnyLightRotated) ShadowRefreshAccum = 0.f;
	if (bRealFrame)
	{
		++ShadowRefreshFrames;
		if (!bAnyLightRotated) ++ShadowLightHeldFrames;
		ShadowRefreshLogTimer -= Dt;
		if (ShadowRefreshLogTimer <= 0.f)
		{
			ShadowRefreshLogTimer = 4.f;
			const float HeldPct = ShadowRefreshFrames > 0 ? (100.f * (float)ShadowLightHeldFrames / (float)ShadowRefreshFrames) : 0.f;
			UE_LOG(LogTemp, Display,
				TEXT("[FR-SHADOW] refresh hz=%.2f intervalMs=%.0f frameMs=%.1f sunUpdates=%u moonUpdates=%u held=%u/%u (%.0f%%) accum=%.3fs"),
				ShadowRefreshHz, ShadowRefreshInterval * 1000.f, ShadowFrameMsSmoothed, ShadowSunRotationUpdates, ShadowMoonRotationUpdates,
				ShadowLightHeldFrames, ShadowRefreshFrames, HeldPct, ShadowRefreshAccum);
		}
	}
	if (SkyLight)
	{
		// ── 天光：强度（叠加闪电微光）与颜色；P83-1 对“照亮地面的天光颜色”做去蓝校正（见下）──
		SkyLight->SetIntensity(CurSkyIntensity + Flash * 0.06f);
		// ── P83-1 沙地发蓝修复（根因：冷色天空光源，不是地形材质/本次 P82 改动）──
		// 天光实时捕获（SkyAtmosphere/夜空）+ CurSkyColor 在黄昏/夜晚/雷雨时被 NightSkyColor(0.34,0.46,0.86) 拉成高饱和蓝，
		// 沙地/盐壳/砾石在低太阳高度或沙暴下几乎只靠天光照明，于是暖色贴图被蓝光染成蓝灰（贴图原始 RGB 均值仍为暖色）。
		// 保留天空大气/云层/曝光的蓝色观感，但把“照亮地面的天光颜色”改为等亮度的暖沙地表反弹色（中性偏暖，保留原亮度）：
		// 去掉天光对地面的蓝染色，使沙地恢复沙漠本色；夜晚/黄昏仍由天光强度与雾色保持偏冷氛围。
		// 仅在沙尘暴的低太阳高度/黄昏阶段生效：非沙暴天气完全保留原 CurSkyColor，不改晴/雨/雪/夜的气氛；
		// 正午沙暴的 CurSkyColor 本身已是暖沙色（1,.84,.68），无需再偏色。
		// 保留天空大气/云层/曝光观感，只把“照亮地面的天光颜色”在天光被 NightSkyColor 拉蓝的阶段，
		// 等亮度混向暖沙反弹色，去掉沙地/盐壳/砾石上的蓝灰染色。
		// P86：天光颜色固定为中性偏暖沙地反弹色（不再跟随 CurSkyColor / 夜空蓝）——天空颜色不影响地面材质，
		// 只有太阳/月亮方向光（以及星光/云层在天空中的可见外观）参与照明；地面亮度仍随 CurSkyIntensity 昼夜/天气变化。
		const FLinearColor SkyLightTint(1.00f, 0.95f, 0.88f, 1.f);
		SkyLight->SetLightColor(SkyLightTint);
	}
	// ── 天空大气：Mie/Rayleigh 以地球默认值为基准乘天气倍率（避免过厚橙色雾霾）；写入空气透视倍率与尘埃散射颜色（正午中性→金色时刻琥珀）──
	if (SkyAtmosphere)
	{
		// Weather scales are multipliers over Earth defaults (Rayleigh 0.0331 / Mie 0.003996). Feeding the raw multipliers
		// straight in (as an earlier build did) produced a 40-125x over-thick atmosphere: an orange monochrome haze.
		SkyAtmosphere->SetMieScatteringScale(0.003996f * CurMieFinal);
		SkyAtmosphere->SetRayleighScatteringScale(0.0331f * CurRayleighFinal);
		// P69 强化天空观感：Rayleigh 散射色改偏饱和蓝（R 0.175→0.06 / G 0.41→0.24）：更少红光/绿光被散射 → 天顶通透钴蓝而不是泛白浅青；
		// SkyLuminanceFactor 压红/绿、保留蓝（0.55,0.70,1.0）：把天空亮度压到不触发 tonemapper 高光去饱和的区间，
		// 蓝通道相对提升 → 即使低画质也得到饱和的蓝天渐变，而云朵依旧被太阳照得亮白反差
		SkyAtmosphere->SetRayleighScattering(FLinearColor(0.055f, 0.20f, 1.0f, 1.f));
		// P69：白天用偏蓝系数（0.52,0.64,1.0）压高光去饱和、提纯蓝天；金色时刻/夜晚渐回中性 1.0，
		// 让日落时天空保留橙紫渐变的自然亮度，不被蓝系数压成灰黑
		const float OvercastF = (TargetWeather == EFuelWeather::Thunder) ? 1.f : ((TargetWeather == EFuelWeather::Blizzard) ? 0.6f : 0.f);
		FLinearColor SkyLum = FMath::Lerp(FLinearColor(0.52f, 0.64f, 1.0f, 1.f), FLinearColor(1.f, 1.f, 1.f, 1.f), FMath::Clamp(GoldF * 1.4f + NightF * 0.85f, 0.f, 1.f));
		SkyLum = FMath::Lerp(SkyLum, FLinearColor(0.60f, 0.62f, 0.68f, 1.f), OvercastF * DayF);
		SkyAtmosphere->SetSkyLuminanceFactor(SkyLum);
		// P4: thicker aerial perspective at distance + warm Mie dust tint (neutral-cool noon -> amber golden hour)
		SkyAtmosphere->SetAerialPespectiveViewDistanceScale(CurAerialFinal);
		SkyAtmosphere->SetMieScattering(FMath::Lerp(FLinearColor(1.f, 0.98f, 0.95f, 1.f), FLinearColor(1.f, 0.84f, 0.64f, 1.f), FMath::Clamp(GoldF, 0.f, 1.f)));
		// ── P69 强化天空观感：前向散射各向异性 0.80 → 0.84（日晕收得更集中、更亮，天空底色不被大范围灰白冲淡）；
		//    地面反照改为暖沙色（168,138,102）：把地平线染成一层暖金尘霭，与天顶深钴蓝形成冷暖渐变；
		//    多次散射 1.0 保持物理通透；高度雾贡献 0.85（近地平线保留一层薄暖霭，高空更纯蓝）──
		SkyAtmosphere->SetMieAnisotropy(0.84f);
		SkyAtmosphere->SetGroundAlbedo(FColor(150, 140, 126));
		SkyAtmosphere->SetMultiScatteringFactor(1.0f);
		SkyAtmosphere->SetHeightFogContribution(0.65f);
	}
	// ── 指数高度雾：浓度/高度衰减/内散射色（闪电时偏冷白）、体积雾消光倍率（随雾浓度 0.8..2.4）、P4 第二层远霾与面阳定向内散射 ──
	if (HeightFog)
	{
		HeightFog->SetFogDensity(CurFogDensityFinal);
		HeightFog->SetFogHeightFalloff(CurParams.FogFalloff);
		HeightFog->SetFogInscatteringColor(FMath::Lerp(CurFogColorFinal, FLinearColor(0.62f, 0.7f, 0.84f), FMath::Clamp(Flash / 30.f, 0.f, 0.7f)));
		HeightFog->SetVolumetricFogExtinctionScale(FMath::Clamp(0.8f + CurFogDensityFinal * 8.f, 0.8f, 2.4f));
		// P4 depth layering: long-range suspended haze layer + sun-facing directional glow
		HeightFog->SetSecondFogDensity(CurSecondFogFinal);
		// P68-5：晴天/金色时刻第二层远霾高度衰减 0.0012 → 0.006（低洼处积霾、脊线清透，远山轮廓分层）；风暴/阴天维持均匀厚霾
		HeightFog->SetSecondFogHeightFalloff((!bStormyW && !bOvercastW) ? 0.006f : 0.0012f);
		HeightFog->SetSecondFogHeightOffset(0.f);
		HeightFog->SetDirectionalInscatteringColor(CurDirInscatterFinal);
	}
	// ── 后处理：自动曝光偏移（CurExposureFinal）；晴日暗角 0.26，其余天气 0.34 ──
	if (PostProcess)
	{
		FPostProcessSettings& S = PostProcess->Settings;
		S.AutoExposureBias = CurExposureFinal;
		S.VignetteIntensity = (TargetWeather == EFuelWeather::Clear) ? 0.26f : 0.34f;
	}
	// ── 热浪材质强度写入（Strength） ──
	if (HeatHazeMID)
	{
		HeatHazeMID->SetScalarParameterValue(TEXT("Strength"), CurHeatHazeStrength);
	}

	// ---- P10 volumetric cloud deck: weather coverage / density / albedo, tinted by the 24h clock ----------------------
	// Cloud_AlbedoColor is the material's single scattering albedo: white deck at noon, amber-gold under the low sun,
	// cool blue-grey at night, dusty ochre in a sandstorm, slate in a thunderhead, cold white in a blizzard. The deck is
	// lit physically by SunLight + SkyAtmosphere so it also receives the lightning flash in Thunder weather.
	// ── 7) P10 体积云：按时刻染色（金色时刻 55% 暖橙、夜晚 80% 月光蓝、闪电偏冷白），夜间覆盖度减 0.10 让星月保留对比；写入覆盖度/密度/StormClouds/AlbedoColor ──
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
	// ── 8) P14 星空可见度：夜晚 × (1-0.82·云量遮蔽) × 天气衰减（沙尘暴 0.04、阴天 0.20）──
	if (StarMID)
	{
		const float CloudOcc = FMath::Clamp((CurCloudCoverage + 0.30f) * 1.35f, 0.f, 1.f);
		const float WeatherDim = bStormyW ? 0.04f : (bOvercastW ? 0.20f : 1.f);
		const float StarNight = NightF * (1.f - 0.82f * CloudOcc) * WeatherDim;
		StarMID->SetScalarParameterValue(TEXT("Night"), StarNight);
	}

	// ---- P27 celestial bodies: sun / moon direction, visibility occlusion, weather colour, lunar phase ------------
	// ── P27 日月天体：按天气与云量计算太阳/月亮遮挡 SunOcc/MoonOcc（沙尘暴、雷雨、暴风雪分别遮蔽），
	// 月相按 29.53 天朔望周期在 ±0.95rad 间缓慢漂移（凸月带可读晨昏线）──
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
		// ── 月相角：已过天数+时刻/24 对 29.53 取模归一化后正弦漂移 ──
		const float MoonCycle = FMath::Fmod(static_cast<float>(DayIndex) + TimeOfDayHours / 24.f, 29.53f) / 29.53f;
		MoonPhaseRad = 0.95f * FMath::Sin(2.f * PI * MoonCycle);
		CelestialMID->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(static_cast<float>(SunDir.X), static_cast<float>(SunDir.Y), static_cast<float>(SunDir.Z), 0.f));
		CelestialMID->SetVectorParameterValue(TEXT("MoonDir"), FLinearColor(static_cast<float>(MoonDir.X), static_cast<float>(MoonDir.Y), static_cast<float>(MoonDir.Z), 0.f));
		CelestialMID->SetVectorParameterValue(TEXT("SunColor"), FLinearColor(CurSunColor.R, CurSunColor.G, CurSunColor.B, 1.f));
		CelestialMID->SetScalarParameterValue(TEXT("SunOcc"), SunOcc);
		CelestialMID->SetScalarParameterValue(TEXT("MoonOcc"), MoonOcc);
		CelestialMID->SetScalarParameterValue(TEXT("MoonPhase"), MoonPhaseRad);
	}

	// ---- P102 distant mountain range: sun lighting, day factor, weather visibility and haze extinction ----------
	// Sandstorm / thunder / blizzard dissolve the range into dust or storm cloud; overcast partly veils it.
	// ── P102 远山光照/天气：太阳方向与颜色直接复用天文太阳；沙尘暴/雷暴/暴风雪时降低可见度并加厚雾消光，夜晚仅保留微弱冷色环境光 ──
	if (MountainMID)
	{
		const float CloudOccM = FMath::Clamp((CurCloudCoverage + 0.30f) * 1.35f, 0.f, 1.f);
		float MtnVis = 1.f;
		float MtnHaze = 0.007f;
		if (TargetWeather == EFuelWeather::Sandstorm) { MtnVis = 0.10f; MtnHaze = 0.085f; }
		else if (TargetWeather == EFuelWeather::Thunder) { MtnVis = 0.50f; MtnHaze = 0.045f; }
		else if (TargetWeather == EFuelWeather::Blizzard) { MtnVis = 0.35f; MtnHaze = 0.050f; }
		MtnVis *= (1.f - 0.40f * CloudOccM);
		MountainMID->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(static_cast<float>(SunDir.X), static_cast<float>(SunDir.Y), static_cast<float>(SunDir.Z), 0.f));
		MountainMID->SetVectorParameterValue(TEXT("SunColor"), FLinearColor(CurSunColor.R, CurSunColor.G, CurSunColor.B, 1.f));
		// distant-haze colour for the range: the live fog/horizon tint scaled into the pre-bloom linear scene range
		const FLinearColor MtnHazeCol((CurFogColorFinal.R * 0.70f + 0.30f) * 0.95f, (CurFogColorFinal.G * 0.70f + 0.24f) * 0.95f, (CurFogColorFinal.B * 0.70f + 0.17f) * 0.95f, 1.f);
		MountainMID->SetVectorParameterValue(TEXT("HazeColor"), MtnHazeCol);
		MountainMID->SetScalarParameterValue(TEXT("Daylight"), 0.10f + 0.90f * FMath::Clamp(1.f - NightF, 0.f, 1.f));
		MountainMID->SetScalarParameterValue(TEXT("WeatherVis"), FMath::Clamp(MtnVis, 0.f, 1.f));
		MountainMID->SetScalarParameterValue(TEXT("HazeK"), MtnHaze);
	}

	// ---- P6 wind-driven terrain flow (MPC_FuelWind) ------------------------------------------------------------------
	// A slow gust envelope rides on the weather wind vector (same CurWindX/Y that drives the sandstorm fluid field and the
	// blowing-sand particles). WindPhase is the integrated advection distance in metres: the terrain shader translates its
	// ripple field, gust sheets, saltation streaks and spindrift with it, so stronger weather wind = faster ground flow.
	// QA hook: FR_WIND_BOOST amplifies the wind level (e.g. 3.0) so the flow reads clearly in stills.
	static const float WindBoost = []() { const FString V = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_WIND_BOOST")); return V.IsEmpty() ? 1.f : FMath::Clamp(FCString::Atof(*V), 0.f, 6.f); }();
	// ── 9) P6 风场 MPC：阵风包络（3 个不同频率正弦叠加）× 风力等级（基础 0.22 + |风|/2300 估算 ×1.15）× FR_WIND_BOOST 调试倍率 ──
	WindGustT += Dt;
	const float WindMag = FVector2D(CurWindX, CurWindY).Size(); // cm/s
	const float GustEnv = FMath::Clamp(0.62f + 0.26f * FMath::Sin(WindGustT * 0.43f) + 0.16f * FMath::Sin(WindGustT * 1.07f + 1.3f) + 0.09f * FMath::Sin(WindGustT * 2.31f + 2.7f), 0.20f, 1.30f);
	const float WindBase = 0.22f + FMath::Clamp(WindMag / 2300.f, 0.f, 1.6f) * 1.15f;
	CurWindStrength = WindBase * GustEnv * WindBoost * AltWindK;
	// ── 平流距离累加（米）：风越大相位推进越快，地形材质的波纹/阵风/跃移/飞雪随 WindPhase 平移 ──
	WindPhaseM += WindMag * 0.01f * Dt * 0.12f * (0.55f + 0.45f * GustEnv) * FMath::Max(WindBoost, 0.f); // boost 0 freezes the flow (QA control)
	const FVector2D WDir = WindMag > 1.f ? FVector2D(CurWindX, CurWindY) / WindMag : FVector2D(0.848f, 0.530f);
	// ── 写入 MPC_FuelWind：WindPhase、WindStrength、WindLight（夜晚 0.08 → 白天 1.0）、WindDir（归一化风向 XY）──
	if (WindMPCInst)
	{
		WindMPCInst->SetScalarParameterValue(TEXT("WindPhase"), WindPhaseM);
		WindMPCInst->SetScalarParameterValue(TEXT("WindStrength"), CurWindStrength);
		WindMPCInst->SetScalarParameterValue(TEXT("WindLight"), 0.08f + 0.92f * DayF);
		WindMPCInst->SetVectorParameterValue(TEXT("WindDir"), FLinearColor(static_cast<float>(WDir.X), static_cast<float>(WDir.Y), 0.f, 0.f));
		// ── P100：植被车辆交互 MPC（车附近的无碰撞草/灌木在 WPO 中被压低摆开，离开后弹回）──
		// 取离镜头最近的一辆车写入 VehPos（世界 cm）/ VehVel（cm/s）/ VehRadius（cm）；没有车时把半径清零（不作用）。
		{
			const TArray<TWeakObjectPtr<AFuelVehicle>>& CachedV = GetCachedVehicles(0.f);
			AFuelVehicle* BestV = nullptr;
			float BestD2 = 1e30f;
			for (const TWeakObjectPtr<AFuelVehicle>& VP : CachedV)
			{
				AFuelVehicle* V = VP.Get();
				if (!V) continue;
				const FVector Pcm = V->GetChassisWorldPosM() * 100.f;
				const float D2 = FVector::DistSquared2D(Pcm, LastCamPos);
				if (D2 < BestD2) { BestD2 = D2; BestV = V; }
			}
			if (BestV)
			{
				const FVector Pcm = BestV->GetChassisWorldPosM() * 100.f;
				const FVector Vcm = BestV->GetVelocityM() * 100.f;
				WindMPCInst->SetVectorParameterValue(TEXT("VehPos"), FLinearColor(static_cast<float>(Pcm.X), static_cast<float>(Pcm.Y), static_cast<float>(Pcm.Z), 0.f));
				WindMPCInst->SetVectorParameterValue(TEXT("VehVel"), FLinearColor(static_cast<float>(Vcm.X), static_cast<float>(Vcm.Y), static_cast<float>(Vcm.Z), 0.f));
				WindMPCInst->SetScalarParameterValue(TEXT("VehRadius"), 260.f);
			}
			else
			{
				WindMPCInst->SetScalarParameterValue(TEXT("VehRadius"), 0.f);
			}
		}
	}
	// Throttled telemetry so QA logs can confirm the driver is live (phase advancing, strength tracking weather wind).
	static float WindLogT = 0.f;
	WindLogT += Dt;
	// ── 每 4 秒打印一次风场遥测（相位/强度/风向量/阵风/光照/MPC 实例是否有效），供 QA 日志确认驱动生效 ──
	if (WindLogT >= 4.f)
	{
		WindLogT = 0.f;
		UE_LOG(LogTemp, Display, TEXT("[FR-WIND] phase=%.2fm strength=%.2f wind=(%.0f,%.0f)cm/s gust=%.2f light=%.2f inst=%d"),
			WindPhaseM, CurWindStrength, CurWindX, CurWindY, GustEnv, 0.08f + 0.92f * DayF, WindMPCInst ? 1 : 0);
	}
}
