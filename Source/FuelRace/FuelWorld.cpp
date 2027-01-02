// ============================================================================
// 文件：FuelWorld.cpp
// 所属模块：世界（World 生命周期、分步构建入口与对外门面）
// 文件职责：
//   1. AFuelWorld 构造函数：创建场景根、太阳光/月亮补光、天空大气、天光、指数高度雾（含第二层远霾与定向内散射）、
//      无界后处理体积、体积云层等默认组件与参数；
//   2. BeginPlay：非手动构建模式直接调用 BuildWorld()；
//   3. BuildStepName / BuildWorld / RunBuildStep：P5 把原单体 BuildWorld() 拆成 12 步（数据初始化与地图生成 ->
//      主世界地形/路线/摆件 -> 光照 -> 西奈地形/地平线/海/道路/叠加层/摆件/装饰 -> 天气粒子与沙暴引擎 -> 收尾），
//      交互式加载界面逐帧调用；也支持 -DayMinutes / -StartHour / -NoDynamicWeather / -BuildDevGrid / -AutoDiag 命令行；
//   4. 门面转发：西奈赛段点/长度、QA 网格开关、路线显示 ShowRoute 等转给 SinaiMap / PrimeMap；
//   5. Tick：固定顺序驱动 昼夜 -> 天气外观 -> 天气粒子 -> 沙暴引擎（含对每辆车的风推力/龙卷风吸力）->
//      信号弹烟雾 -> 轮尘拖尾 -> 车轮抛射 -> 尘烟池 -> 被撞飞道具 -> 被撞断树 -> 被碾飞碎石 -> 屏幕沙粒。
// ============================================================================

#include "FuelWorld.h"
#include "FuelAudio.h"
#include "FuelGraphics.h"
#include "FuelShadowLOD.h"
#include "FuelSandbox.h"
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
#include "Components/AudioComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Engine/Texture.h"
double GFuelP96ActSec[FP96A_COUNT] = {0};
int32 GFuelP96ActCalls[FP96A_COUNT] = {0};
#include "Engine/TextureCube.h"
#include "UObject/ConstructorHelpers.h"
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

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::AFuelWorld
// 作用：构造世界 Actor 并创建全部默认场景组件与初始参数（均挂在 SceneRoot 下）：
//   - SunLight 太阳平行光（Movable、大气太阳、投影；P28 动态阴影距离 320m 让中景散布岩石/树/路标也能投影）；
//   - MoonLight 夜间冷色补光（背对太阳、不参与大气、不投影，太阳落山后淡入）；
//   - SkyAtmosphere 天空大气、SkyLight 实时捕获天光、HeightFog 指数高度雾（体积雾 + P4 第二层远霾 + 定向内散射）；
//   - PostProcess 无界后处理体积；CloudLayer P10 体积云（4.2km 底高、5.5km 厚、32km 追踪，半采样数保性能）。
// 说明：此时不加载任何资产、不生成地图；真正的构建在 BeginPlay/BuildWorld/RunBuildStep 中进行。
// ----------------------------------------------------------------------------
AFuelWorld::AFuelWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	// ── 太阳光：初始角度 (-21°, -58°)，强度 8.5，参与大气散射，投射阴影；Tick 后由昼夜循环实时改写 ──
	SunLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunLight"));
	SunLight->SetupAttachment(SceneRoot);
	SunLight->SetMobility(EComponentMobility::Movable);
	SunLight->SetRelativeRotation(FRotator(-21.f, -58.f, 0.f));
	SunLight->SetIntensity(8.5f);
	SunLight->SetAtmosphereSunLight(true);
	SunLight->SetCastShadows(true);
	// P28 ("实现物件阴影"): CSM range 200 m -> 320 m so the streamed rocks / trees / markers in the mid field cast
	// shadows too (the far silhouette layer stays lit by GTAO/atmosphere only, as its instances are sub-pixel there).
	// ── P28 物件阴影：动态阴影距离由 200m 提到 320m，让流式散布的中景岩石/树/路标也投射阴影 ──
	SunLight->SetDynamicShadowDistanceMovableLight(32000.f);

	// ── P70-B 体积云在大地上的动态云影：UE 5.9 机制（DirectionalLightComponent.h:199-235）：
	//    bCastCloudShadows 开启后，引擎按太阳光方向生成体积云阴影贴图，把云团遮挡投到不透明地表与大气上；
	//    前提是 bAtmosphereSunLight=true（上面已设置，DirectionalLightComponent.cpp:466 的启用条件）。
	//    强度取中档偏柔：大块云影扫过沙丘但不压成雷雨天；大气端影调压得更轻，避免蓝天被云影带灰。
	//    云影贴图围绕相机取 40km 半径（40km 地图够用），分辨率倍率 0.5（基准 512，受 r.VolumetricCloud.ShadowMap.MaxResolution 封顶），
	//    采样倍率 0.75，配合 FuelGraphics.cpp 里已按低档压过的 ShadowMap.RaySampleMaxCount，Low 档开销可控。
	//    夜间/低角度太阳直接光本就按 SunUpF 淡出（UpdateWeatherVisuals），地表云影随之被动消失，无需逐帧改代理缓存。
	SunLight->bCastCloudShadows = true;
	SunLight->CloudShadowStrength = 0.70f;
	SunLight->CloudShadowOnSurfaceStrength = 0.70f;
	SunLight->CloudShadowOnAtmosphereStrength = 0.30f;
	SunLight->CloudShadowExtent = 40.0f;
	SunLight->CloudShadowMapResolutionScale = 0.5f;
	SunLight->CloudShadowRaySampleCountScale = 0.75f;
	// ── P70-B 接触（屏幕空间）阴影：岩石/车底/道具贴地更实。引擎主开关 r.ContactShadows 已在 FuelGraphics.cpp 全档打开；
	//    这里给太阳光配屏幕空间接触阴影长度 0.08（屏幕高度比例，引擎默认 UIMax 0.1），投射强度 0.85；
	//    非投射接触阴影贡献保持引擎默认 0（仅 bCastContactShadow=true 的网格参与，默认即为 true）。──
	SunLight->ContactShadowLength = 0.08f;
	SunLight->ContactShadowLengthInWS = false;
	SunLight->ContactShadowCastingIntensity = 0.85f;

	// Night fill / moon: opposite the sun, no atmosphere coupling, fades in as the sun drops below the horizon.
	// ── 夜间补光/月光：初始不可见、强度 0，颜色偏冷蓝，不参与大气光照；入夜后由 UpdateDayCycle/UpdateWeatherVisuals 淡入 ──
	MoonLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("MoonLight"));
	MoonLight->SetupAttachment(SceneRoot);
	MoonLight->SetMobility(EComponentMobility::Movable);
	MoonLight->SetRelativeRotation(FRotator(-48.f, 118.f, 0.f));
	MoonLight->SetIntensity(0.f);
	MoonLight->SetLightColor(FLinearColor(0.52f, 0.67f, 1.f));
	MoonLight->SetAtmosphereSunLight(false);
	MoonLight->SetCastShadows(true);
	// P53：月光动态阴影距离与太阳对齐到 320m，夜间散布的花草树木岩石在月光下同样投影（默认仅 200m）。
	// P53: match the sun's 320 m dynamic shadow range so scatter objects also cast moon shadows at night.
	MoonLight->SetDynamicShadowDistanceMovableLight(32000.f);
	MoonLight->SetVisibility(false);

	SkyAtmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphere"));
	SkyAtmosphere->SetupAttachment(SceneRoot);

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(SceneRoot);
	SkyLight->SetMobility(EComponentMobility::Movable);
	// P86：天空颜色与地面材质解耦——天光不再实时捕获 SkyAtmosphere 的蓝色天空/夜空，改用中性灰白环境立方体贴图
	// （GrayLightTextureCube）+ 中性偏暖 LightColor，地面只受太阳/月亮方向光与环境亮度影响，不会被蓝天染蓝；
	// 同时省掉每帧天空捕获开销。可见天空（SkyAtmosphere/云/星）外观不变。
	SkyLight->bRealTimeCapture = false;
	SkyLight->SourceType = ESkyLightSourceType::SLS_SpecifiedCubemap;
	{
		static ConstructorHelpers::FObjectFinder<UTextureCube> NeutralSkyCube(TEXT("/Engine/EngineResources/GrayLightTextureCube.GrayLightTextureCube"));
		if (NeutralSkyCube.Succeeded()) SkyLight->Cubemap = NeutralSkyCube.Object;
	}
	SkyLight->SetIntensity(1.35f);

	// ── 指数高度雾：开启体积雾（散射分布 0.35、消光 1.2、距离 120m），起始距离 12m，最大不透明度 0.98 ──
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
	// ── P4 纵深分层：第二层雾 = 远距离悬浮霾（高度衰减极慢），定向内散射 = 面向太阳的暖色前向散射辉光，让逆光沙丘与阴影沙地分开 ──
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
	// ── P10 体积云：默认参数为沙漠晴好云层（底高 4.2km、厚 5.5km、追踪 32km、阴影追踪 2.5km、逐采样大气透射，日落橙红/夜晚蓝），
	// 各天气与时刻的覆盖度/密度/反照率/风暴云由 UpdateWeatherVisuals 每帧写入 ──
	CloudLayer = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("CloudLayer"));
	CloudLayer->SetupAttachment(SceneRoot);
	CloudLayer->SetMobility(EComponentMobility::Movable);
	CloudLayer->LayerBottomAltitude = 3.1f;      // P69：4.2 → 3.1 km（云底仍在 1.2km 沙丘之上，但常速视角仰角 15–30° 就能看到大片云团压在远山上方，而不是只在头顶）
	CloudLayer->LayerHeight = 4.6f;              // P69：5.5 → 4.6 km（更紧凑的云层厚度，云体更密实有体积）
	CloudLayer->TracingMaxDistance = 38.f;       // P69：32 → 38 km（超远云带贴地平线）
	CloudLayer->TracingStartMaxDistance = 250.f;
	CloudLayer->ShadowTracingDistance = 2.5f;    // km - short shadow rays (gives the self-shadowed cloud relief)
	CloudLayer->bUsePerSampleAtmosphericLightTransmittance = true; // orange / red clouds at sunset + blue night clouds
	CloudLayer->SkyLightCloudBottomOcclusion = 0.45f;
	CloudLayer->ViewSampleCountScale = 0.45f;    // perf: half the 96 base view samples still resolves the deck cleanly
	CloudLayer->ShadowViewSampleCountScale = 0.5f;
	CloudLayer->SetReflectionViewSampleCountScale(0.25f);       // cloud reflections: low sample scale (sky/water only)
	CloudLayer->SetShadowReflectionViewSampleCountScale(0.25f);
	CloudLayer->StopTracingTransmittanceThreshold = 0.002f;

	// ── P62 环境/天气循环音频组件（沙漠风 / 沙暴 / 雨 / 龙卷风）：挂 SceneRoot、不自动激活、2D 非空间化（由 UpdateAmbientAudio 按天气/距离混音）──
	auto MakeAmbComp = [this](const TCHAR* CompName) -> UAudioComponent*
	{
		UAudioComponent* C = CreateDefaultSubobject<UAudioComponent>(CompName);
		C->SetupAttachment(SceneRoot);
		C->bAutoActivate = false;
		C->bAllowSpatialization = false;
		C->bIsUISound = false;
		return C;
	};
	AmbWindAudio = MakeAmbComp(TEXT("AmbWindAudio"));
	AmbSandstormAudio = MakeAmbComp(TEXT("AmbSandstormAudio"));
	AmbRainAudio = MakeAmbComp(TEXT("AmbRainAudio"));
	AmbTornadoAudio = MakeAmbComp(TEXT("AmbTornadoAudio"));
}

// BeginPlay：非手动构建模式（bManualBuild=false）时同步构建整个世界；手动模式等待加载界面逐帧调用 RunBuildStep
void AFuelWorld::BeginPlay()
{
	Super::BeginPlay();
	if (!bManualBuild) BuildWorld();
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::EndPlay（P71-2）—— 退出赛事销毁场景时的世界清场：
//   1) 停掉 4 条环境循环音频（Stop + 清 Sound/音量），避免世界销毁后残留发声；
//   2) 复位风/湿 MPC 标量到默认（仅本世界写入的 WindPhase/WindStrength/WindLight/WindDir 与 Wetness/VegWetness；
//      Sinai 近场补丁标量由 AFuelSinaiMap::EndPlay 负责，这里不碰）；
//   3) 沙暴组件强制销毁懒生成的独立引擎 Actor；
//   4) 销毁两个独立地图 Actor（SinaiMap/PrimeMap，非组件子对象，必须显式 Destroy；其自身 EndPlay 清场）；
//   5) 显式注销/销毁运行时 NewObject 注册的道具组件与粒子 HISM/ISM；
//   6) 清空全部大数组（粒子池、碰撞/可撞飞/树木/碎石/可碾压批次与网格索引）与 MID 缓存，解引用材质/MPC 指针。
// 说明：半构建状态（RunBuildStep 未跑完，部分成员仍为空）与重复调用均安全——每步都判空；引擎随后回收本 Actor
//   的默认子对象与剩余组件。本工程无 FTimerHandle、无后台线程（沙盒流体/风场为游戏线程帧预算切片，随引擎 Actor 销毁复位）。
// ----------------------------------------------------------------------------
void AFuelWorld::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bEndPlayed) return;
	bEndPlayed = true;

	// 1) 环境循环音频：停止播放并清引用，防止销毁后声道残留发声
	auto HushAmbient = [](UAudioComponent* C)
	{
		if (!C) return;
		if (C->IsPlaying()) C->Stop();
		C->SetSound(nullptr);
		C->SetVolumeMultiplier(0.f);
	};
	HushAmbient(AmbWindAudio);
	HushAmbient(AmbSandstormAudio);
	HushAmbient(AmbRainAudio);
	HushAmbient(AmbTornadoAudio);

	// 2) 复位风/湿 MPC 标量到默认值（MPC 实例随世界销毁，但先复位避免残留标量影响下一世界或全局预览）
	if (WindMPCInst)
	{
		WindMPCInst->SetScalarParameterValue(TEXT("WindPhase"), 0.f);
		WindMPCInst->SetScalarParameterValue(TEXT("WindStrength"), 0.f);
		WindMPCInst->SetScalarParameterValue(TEXT("WindLight"), 1.f);
		WindMPCInst->SetVectorParameterValue(TEXT("WindDir"), FLinearColor(1.f, 0.f, 0.f, 0.f));
	}
	if (WetMPCInst)
	{
		WetMPCInst->SetScalarParameterValue(TEXT("Wetness"), 0.f);
		WetMPCInst->SetScalarParameterValue(TEXT("VegWetness"), 0.f);
	}

	// 3) 沙暴引擎组件：强制销毁懒生成的独立引擎 Actor（不等淡出）
	if (Sandstorm)
	{
		Sandstorm->Teardown();
	}

	// 4) 销毁独立地图 Actor（非组件子对象；其 EndPlay 由各自类负责地形/散布/贴花清场）
	if (SinaiMap) { SinaiMap->Destroy(); SinaiMap = nullptr; }
	if (PrimeMap) { PrimeMap->Destroy(); PrimeMap = nullptr; }

	// 5) 显式注销并销毁运行时注册的道具静态网格组件
	auto TeardownSM = [](UStaticMeshComponent* Comp)
	{
		if (!Comp) return;
		if (Comp->IsRegistered()) Comp->UnregisterComponent();
		Comp->DestroyComponent();
	};
	auto TeardownISM = [](UInstancedStaticMeshComponent* ISM)
	{
		if (!ISM) return;
		if (ISM->IsRegistered()) ISM->UnregisterComponent();
		ISM->DestroyComponent();
	};
	for (UStaticMeshComponent* Comp : PropComponents) TeardownSM(Comp);
	PropComponents.Reset();

	for (UInstancedStaticMeshComponent* ISM : GritISMs) TeardownISM(ISM);
	GritISMs.Reset();
	TeardownISM(GrainISM);
	TeardownISM(ScreenSandISM);
	TeardownISM(RainISM);
	TeardownISM(SnowISM);
	TeardownISM(DustISM);
	TeardownISM(DustPuffISM);
	TeardownISM(FlarePuffISM);
	TeardownISM(RainStreakISM);
	TeardownISM(RainCurtainISM);
	TeardownISM(RainSplashISM);
	TeardownISM(DustVeilISM);
	if (Sandstorm) { Sandstorm->UnregisterComponent(); Sandstorm->DestroyComponent(); Sandstorm = nullptr; }

	// 6) 清空大数组：粒子池 / 变换缓存 / 碰撞注册表 / 可撞飞 / 树木 / 碎石 / 可碾压批次与网格索引 / 信号弹位置
	FlarePositions.Reset();
	GritPools.Reset(); GritXfs.Reset(); GritCursor.Reset();
	GrainPool.Reset(); GrainXfs.Reset();
	ScreenSandPool.Reset(); ScreenSandXfs.Reset();
	RainParts.Reset(); SnowParts.Reset(); SandParts.Reset();
	RainTransforms.Reset(); SnowTransforms.Reset(); SandTransforms.Reset();
	RainStreaks.Reset(); RainStreakXfs.Reset();
	RainSplashPool.Reset(); RainSplashXfs.Reset();
	DustVeilPool.Reset(); DustVeilXfs.Reset();
	DustPool.Reset(); FlarePool.Reset();
	DustPoolTransforms.Reset(); FlarePoolTransforms.Reset();
	DustEddies.Reset();
	Colliders.Reset(); Knockables.Reset(); DynColliderFreeList.Reset();
	ColliderGrid.Reset(); HugeColliderIdx.Reset();
	CrushBatches.Reset(); CrushGrid.Reset();
	TreeKnocks.Reset(); FlyingRocks.Reset(); DeferredTreeFree.Reset();

	// 7) 解引用 MID / 材质 / MPC 缓存（默认子对象光照组件由引擎随 Actor 回收，这里只释放动态创建的引用）
	PaletteMIDs.Reset(); ParticleMIDs.Reset(); GritMIDs.Reset(); MIDCache.Reset();
	CloudMID = nullptr; HeatHazeMID = nullptr; StarMID = nullptr; CelestialMID = nullptr;
	GrainMID = nullptr; DustPuffMID = nullptr; RainStreakMID = nullptr; RainCurtainMID = nullptr;
	RainSplashMID = nullptr; RainScreenMID = nullptr; DustVeilMID = nullptr; ScreenSandMID = nullptr;
	WindMPCInst = nullptr; WetMPCInst = nullptr; WindMPC = nullptr; WetMPC = nullptr;
	ParamMaster = nullptr; ParticleMaster = nullptr; BuildingPBRMaster = nullptr; SignMaster = nullptr;
	CloudMat = nullptr; HeatHazeMat = nullptr; StarMat = nullptr; CelestialMat = nullptr;
	ThunderSound = nullptr; ThunderFarSound = nullptr;

	bWeatherBuilt = false;
	Super::EndPlay(EndPlayReason);
}

// 转发给 PrimeMap：获取全部自由探索燃料缓存点世界坐标（PrimeMap 为空时返回静态空数组）
const TArray<FVector>& AFuelWorld::GetCachePositions() const
{
	static const TArray<FVector> Empty;
	return PrimeMap ? PrimeMap->GetCachePositions() : Empty;
}

// 转发给 PrimeMap：按索引取单个缓存点位置（无 PrimeMap 返回零向量）
FVector AFuelWorld::GetCachePosition(int32 Index) const
{
	return PrimeMap ? PrimeMap->GetCachePosition(Index) : FVector::ZeroVector;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::BuildStepName
// 作用：返回分步构建某一步（0..11）在加载界面进度条下方显示的说明文本（ASCII、语言中立，直接逐字显示，不经过本地化表）。
// ----------------------------------------------------------------------------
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

// 同步旧路径：按顺序一次性执行全部 12 个构建步（自动化截图巡回使用），结果与逐帧分步完全一致
void AFuelWorld::BuildWorld()
{
	// Synchronous legacy path (automated capture tours): identical result to running every step back-to-back.
	for (int32 Step = 0; Step < NumBuildSteps(); ++Step) RunBuildStep(Step);
}


// P5: the former monolithic BuildWorld() split into 12 ordered steps so the interactive loading screen can advance
// its progress bar and repaint between the heavy phases (same order as before: prime -> lighting -> sinai -> fx).
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RunBuildStep
// 作用：执行第 Step 步构建（0..11，每步只应执行一次、按升序；阻塞执行，重步骤可能耗时数秒）。
// 说明：bWeatherBuilt 为 true（已收尾）后直接返回；各步内容见各分支内的中文注释。
// 收尾步（default）还会解析命令行 -DayMinutes/-StartHour/-NoDynamicWeather，初始化天气为晴、隐藏缓存与路线，
// 打印世界统计日志，并在指定 -AutoDiag=<路径> 时写出机器可读的碰撞诊断文件（供无日志的 Shipping 包排查）。
// ----------------------------------------------------------------------------
void AFuelWorld::RunBuildStep(int32 Step)
{
	if (bWeatherBuilt) return;
	switch (Step)
	{
	case 0:
	{
		// ── 步 0：初始化赛事赛道采样；加载共享母材质（道具参数材质/粒子材质）与雷声音效；生成主世界地图与西奈地图两个子 Actor ──
		FFuelTracks::EnsureInit();
		ParamMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
		ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
		ThunderSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Thunder.SFX_Thunder"));
		// P62：预加载远雷变体与四条环境循环（FuelAudio 弱缓存，供 UpdateAmbientAudio 驱动）
		ThunderFarSound = FuelAudio::Get(TEXT("SFX_Thunder_Far"));
		if (AmbWindAudio) AmbWindAudio->SetSound(FuelAudio::Get(TEXT("AMB_Desert_Wind")));
		if (AmbSandstormAudio) AmbSandstormAudio->SetSound(FuelAudio::Get(TEXT("AMB_Sandstorm")));
		if (AmbRainAudio) AmbRainAudio->SetSound(FuelAudio::Get(TEXT("AMB_Rain")));
		if (AmbTornadoAudio) AmbTornadoAudio->SetSound(FuelAudio::Get(TEXT("AMB_Tornado")));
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
			// ── 步 1：主世界 Prime Ridge 地形 + 全部赛事路线带（并打印耗时）──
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
			// ── 步 2：主世界摆件、燃料缓存、静态散布 ──
			PrimeMap->BuildProps();
			PrimeMap->BuildCaches();
			PrimeMap->BuildScatter();
		}
		break;
	case 3:
		// ── 步 3：光照 / 天空 / 雾 / 后处理配置 ──
		BuildLighting();
		break;
	case 4:
		if (SinaiMap)
		{
			SinaiMap->Host = this;
			// ── 步 4：西奈 40km 地形（2049² 顶点）与走廊细化网格 ──
			SinaiMap->BuildTerrain();
			SinaiMap->BuildCorridorMesh();
		}
		break;
	case 5:
		if (SinaiMap)
		{
			const double T0 = FPlatformTime::Seconds();
			// ── 步 5：西奈远景陆地（地平线外圈）与红海海面（并打印耗时）──
			SinaiMap->BuildHorizonLand();
			const double T1 = FPlatformTime::Seconds();
			SinaiMap->BuildSea();
			const double T2 = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF Sinai horizon %.2fs, sea %.2fs"), T1 - T0, T2 - T1);
		}
		break;
	case 6:
		// ── 步 6：西奈拉力道路带（路面网格/材质）──
		if (SinaiMap) SinaiMap->BuildRoad();
		break;
	case 7:
		// ── 步 7：地表叠加层（车辙、程序化印痕、盐碱/过渡贴花等）──
		if (SinaiMap) SinaiMap->BuildOverlays();
		break;
	case 8:
		// ── 步 8：西奈路标、旗帜、建筑、固定摆件 ──
		if (SinaiMap) SinaiMap->BuildProps();
		break;
	case 9:
		if (SinaiMap)
		{
			const double T0 = FPlatformTime::Seconds();
			// ── 步 9：西奈装饰（低洼植被/碎石等）；命令行带 -BuildDevGrid 时额外构建 QA 网格 ──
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
		// ── 步 10：天气粒子组件 + 尘烟/信号弹粒子池 + 沙暴引擎组件（AddInstanceComponent 并 Build）──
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
		// ── 收尾步：解析命令行环境参数 -> 设置初始晴天 -> 隐藏路线/缓存 -> 置 bWeatherBuilt=true 让 Tick 开始工作 -> 打印统计与诊断 ──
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
// 西奈门面：第 Stage 赛段中心线上 Fraction 处的世界坐标（转发 SinaiMap::StagePointCm；无地图返回零向量）
FVector AFuelWorld::SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir) const
{
	return SinaiMap ? SinaiMap->StagePointCm(Stage, Fraction, OutDir) : FVector::ZeroVector;
}

// 西奈门面：第 Stage 赛段长度（米）（转发 SinaiMap::StageLengthM）
float AFuelWorld::SinaiStageLengthM(int32 Stage) const
{
	return SinaiMap ? SinaiMap->StageLengthM(Stage) : 0.f;
}

// 开发 QA 网格显示开关（转发 SinaiMap；Shipping 版内为空操作）；IsDevGridVisible 读取
void AFuelWorld::SetDevGridVisible(bool bVisible)
{
	if (SinaiMap) SinaiMap->SetDevGridVisible(bVisible);
}

// 是否显示 QA 网格（无西奈地图时返回 false）
bool AFuelWorld::IsDevGridVisible() const
{
	return SinaiMap ? SinaiMap->IsDevGridVisible() : false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::ShowRoute
// 作用：切换当前显示的赛事路线（EventIdx，-1 表示自由探索/全部道路）。
// 说明：西奈地图始终显示路网；但只构建“当前赛事”的路线带与走廊网格（四场西奈赛事路线重叠，
//   若同时绘制会互相 z-fighting 出现黑色条纹）；主世界路线带交由 PrimeMap::ShowRoute。
// ----------------------------------------------------------------------------
void AFuelWorld::ShowRoute(int32 EventIdx)
{
	ActiveRouteView = EventIdx;
	// ── P67-2（"修复游戏中切到菜单再切回会严重掉帧"）：路线视图（道路印痕 RutsMesh / 走廊网格 / 枯枝红丝带）只在赛事真正变化时重建；
	//    以前每次切菜单页/暂停/进入选项都会 ShowRoute 同一个赛事，重复 Clear+Create 上千顶点的 ProceduralMesh 与枯枝标记 ISM，
	//    来回几次后残留组件/网格越积越多 → 切回游戏严重掉帧。现在同赛事直接跳过重建，仅刷新可见性 ──
	const bool bSameRoute = (EventIdx == LastRouteBuiltFor);
	// Sinai road network: shown for every Sinai event (Rally Raid / Endurance / Sprint Cup / Khamsin) and free-roam (-1).
	if (SinaiMap)
	{
		SinaiMap->SetRoadVisible(EventIdx == -1 || FFuelTracks::IsSinaiEvent(EventIdx));
		if (!bSameRoute)
		{
			const int32 Ev = FFuelTracks::IsSinaiEvent(EventIdx) ? EventIdx : 0;
			// Only the active event's ribbon is built: drawing all four routes at once made overlapping ribbons z-fight (black streaks).
			// ── 只构建当前激活赛事的路线带与走廊网格（非西奈赛事回退 Event 0）──
			SinaiMap->BuildRoadForEvent(Ev);
			SinaiMap->BuildCorridorMeshForEvent(Ev);
		}
	}
	// Prime Ridge / Storm / Whiteout ribbons lived in AFuelWorld before the map split; now owned by AFuelPrimeMap.
	if (PrimeMap && !bSameRoute) PrimeMap->ShowRoute(EventIdx);
	if (SinaiMap) LastRouteBuiltFor = EventIdx;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::Tick
// 作用：世界每帧更新（仅 bWeatherBuilt 后运行；Dt 上限 0.05s 防止卡顿导致物理爆炸）。
// 顺序：昼夜/天气日程 -> 天气外观 -> 天气粒子 -> 沙暴引擎（用玩家相机位置/朝向更新，并把风推力/龙卷风吸力
//   通过 SetWindAccelM 施加给所有 AFuelVehicle）-> 信号弹烟雾柱（每 0.05s 每处位置喷 1 个上升烟雾，
//   上限每帧 4 批）-> 轮尘拖尾 -> 车轮砂石抛射 -> 尘烟池/信号弹池 -> 被撞飞道具 -> 被撞断树 -> 被碾飞碎石 ->
//   屏幕沙粒（沙暴吹打镜头）。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::GetCachedVehicles / GetCachedPlayerVehicle（P76-2）
// 作用：缓存场景内全部 AFuelVehicle 的 weak 指针（0.5s 刷新一次）。原 Tick/环境音/轮尘/雨滴/车辙各自每帧做一次
//   TActorIterator<AFuelVehicle> 全场景扫描，改为共享同一份缓存，避免每帧多次遍历所有 Actor。
// ----------------------------------------------------------------------------
const TArray<TWeakObjectPtr<AFuelVehicle>>& AFuelWorld::GetCachedVehicles(float Dt)
{
	VehicleCacheTimer -= Dt;
	if (VehicleCacheTimer <= 0.f || VehicleCache.Num() == 0)
	{
		VehicleCacheTimer = 0.5f;
		VehicleCache.Reset();
		if (UWorld* W = GetWorld())
		{
			for (TActorIterator<AFuelVehicle> It(W); It; ++It)
			{
				if (IsValid(*It)) VehicleCache.Add(*It);
			}
		}
	}
	return VehicleCache;
}

AFuelVehicle* AFuelWorld::GetCachedPlayerVehicle(float Dt)
{
	for (const TWeakObjectPtr<AFuelVehicle>& VP : GetCachedVehicles(Dt))
	{
		AFuelVehicle* V = VP.Get();
		if (V && !V->IsAIDriven()) return V;
	}
	return nullptr;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateShadowLOD（P81-1 阴影 LOD 运行时层）
// 作用：
//   1) 画质设置变化（FFuelShadowLOD::GetGeneration 变化）时把基础档位的 CSM 级联数/动态阴影距离同步到 SunLight/MoonLight；
//      VSM 的 clipmap First/LastLevel、粗页层级与方向光/局部光分辨率偏置已由 FFuelShadowLOD::ApplyFromSettings 在 Apply 时下发；
//   2) 每 0.25s 采样玩家相机高度（相机 Z − 玩家车 Z）与车速，按带迟滞（18m/12m、150/120 km/h）与 1s 冷却的状态机
//      叠加运行时 LOD：航拍 +1 层 FirstLevel、高速 +0.25 方向光分辨率偏置（只在状态变化时写 CVar，避免 VSM 缓存反复全失效）；
//   3) 车辆 ULTRA 档（Q=3=车灯投影开启）时做车灯局部阴影距离 LOD：仅玩家车与 60m 内 AI 车保留车灯投影阴影，
//      远处 AI 只保留照明光锥不建 local VSM，避免夜间多辆 AI 车灯各建两张局部阴影贴图。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateShadowLOD(float Dt)
{
	const uint32 Gen = FFuelShadowLOD::GetGeneration();
	const FFuelShadowLOD::FSettings& Base = FFuelShadowLOD::GetBaseSettings();
	// ── 1) 画质/设置变化：同步 CSM 级联数与距离，并强制下一段重新应用运行时状态 ──
	if (Gen != AppliedShadowLODGeneration)
	{
		AppliedShadowLODGeneration = Gen;
		ShadowLODStateKey = -1;
		ShadowLODCooldown = 0.f;
		UDirectionalLightComponent* Lights[2] = { SunLight, MoonLight };
		for (UDirectionalLightComponent* L : Lights)
		{
			if (!L) continue;
			L->SetDynamicShadowCascades(Base.CSMCascades);
			L->SetDynamicShadowDistanceMovableLight(Base.CSMDistanceCm);
		}
	}

	ShadowLODCooldown = FMath::Max(0.f, ShadowLODCooldown - Dt);
	ShadowLODCheckTimer -= Dt;
	if (ShadowLODCheckTimer > 0.f) return;
	ShadowLODCheckTimer = 0.25f;

	FVector CamPos = LastCamPos;
	if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		CamPos = PCM->GetCameraLocation();
	}
	// 传 0 避免重复消耗共享车辆缓存计时器（本帧其它系统仍会用缓存）
	AFuelVehicle* PV = GetCachedPlayerVehicle(0.f);
	const float AltM = PV ? FMath::Max(0.f, (CamPos.Z - PV->GetActorLocation().Z) * 0.01f) : 0.f;
	const float SpeedKmh = PV ? PV->GetSpeedKmh() : 0.f;

	// ── 2) 迟滞状态机：航拍（>18m 进 / <12m 出）与高速（>150 km/h 进 / <120 km/h 出）──
	const int32 NewAlt = ShadowAltitudeLOD ? (AltM > 12.f ? 1 : 0) : (AltM > 18.f ? 1 : 0);
	const int32 NewSpeedStep = ShadowSpeedBiasStep ? (SpeedKmh > 120.f ? 1 : 0) : (SpeedKmh > 150.f ? 1 : 0);
	const int32 NewKey = (NewAlt << 8) | NewSpeedStep;
	if (NewKey != ShadowLODStateKey && (ShadowLODCooldown <= 0.f || ShadowLODStateKey < 0))
	{
		ShadowAltitudeLOD = NewAlt;
		ShadowSpeedBiasStep = NewSpeedStep;
		ShadowLODStateKey = NewKey;
		ShadowLODCooldown = 1.0f; // 状态切换冷却，防止高度/车速抖动导致 VSM 缓存频繁失效
		FFuelShadowLOD::ApplyRuntimeLOD(ShadowAltitudeLOD, ShadowSpeedBiasStep * 0.25f);
		const FFuelShadowLOD::FSettings& RT = FFuelShadowLOD::GetRuntimeSettings();
		UE_LOG(LogTemp, Display,
			TEXT("[FR-SHADOW] LOD runtime alt=%.0fm speed=%.0fkmh state=%d FirstLevel=%d DirBias=%.2f"),
			AltM, SpeedKmh, NewKey, RT.FirstLevel, RT.DirBias);
	}

	// ── 3) 车灯局部阴影距离 LOD（仅车辆画质 ULTRA=3 时车灯投影有效；其它档位 ApplyVehicleQuality 已关闭全部车灯阴影）──
	if (FFuelGraphics::GetVehicleQuality() >= 3)
	{
		for (const TWeakObjectPtr<AFuelVehicle>& VP : GetCachedVehicles(0.f))
		{
			if (AFuelVehicle* V = VP.Get())
			{
				const bool bNear = (V == PV) || FVector::DistSquared(V->GetActorLocation(), CamPos) <= FMath::Square(6000.f);
				V->SetHeadlightShadowLOD(bNear);
			}
		}
	}
}

void AFuelWorld::Tick(float DeltaSeconds)
{
	FFuelP96Scope P96ActScope(FP96A_WORLD);
	Super::Tick(DeltaSeconds);
	if (!bWeatherBuilt) return;
	if (bSimPaused) return;
	// P75：暂停菜单期间冻结整个世界模拟（昼夜时钟/自动天气/雨雪沙暴/粒子/尘效/残留物/环境音），恢复后从暂停瞬间原样继续
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	// ── P81-2：平滑帧耗时（ms，用未截断的 DeltaSeconds，EMA 0.08）供阴影动态刷新频率控制按帧预算自适应升降频 ──
	const float RawFrameMs = FMath::Clamp(DeltaSeconds * 1000.f, 1.f, 250.f);
	ShadowFrameMsSmoothed = FMath::Lerp(ShadowFrameMsSmoothed, RawFrameMs, 0.08f);
	// ── 1) 昼夜时钟与天气日程  2) 阴影 LOD（画质档位/相机高度/车速/车灯距离）  3) 天气外观混合写入组件  4) 天气粒子（雨/雪/沙）──
	// ── P96 QA：FR_P96_WORLDTICK=1 时逐秒打印 AFuelWorld::Tick 各子项耗时（ms/tick），用于定位游戏线程瓶颈 ──
	static const bool bP96WT = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_WORLDTICK")) == TEXT("1");
	static double P96Tot[16] = { 0 };
	static int32 P96N = 0;
	static double P96LastLog = 0.0;
	const double P96Start = bP96WT ? FPlatformTime::Seconds() : 0.0;
	double P96M[16] = { 0 };
	auto P96Mark = [&P96M, &P96Start](int32 Idx, double Mark0)
	{
		if (!bP96WT) return Mark0;
		const double Now = FPlatformTime::Seconds();
		P96M[Idx] += Now - Mark0;
		return Now;
	};
	double P96T = P96Start;
	UpdateDayCycle(Dt);
	P96T = P96Mark(1, P96T);
	UpdateShadowLOD(Dt);
	P96T = P96Mark(2, P96T);
	UpdateWeatherVisuals(Dt);
	P96T = P96Mark(3, P96T);
	UpdateParticles(Dt);
	P96T = P96Mark(4, P96T);

	// High-performance sandstorm engine (blowing sand + flying stones + tornadoes + surface sand accumulation).
	// ── 4) 沙暴引擎：传入相机位置/前方、风向（XY）、是否处于沙尘暴天气；若为沙尘暴则对每辆车施加气动推力与龙卷风吸力（无风时为 0）──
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
		for (const TWeakObjectPtr<AFuelVehicle>& VP : GetCachedVehicles(Dt))
		{
			// ── 把风场计算出的加速度（cm/s² 换算后的 m/s²）施加给车辆 ──
			if (AFuelVehicle* V = VP.Get()) V->SetWindAccelM(Sandstorm->GetVehicleWindAccelM(V->GetActorLocation()));
		}
	}
	P96T = P96Mark(5, P96T);

	// Live tyre tracks + dev QA grid label LOD are ticked by AFuelSinaiMap itself (its own actor Tick).

	// Flare smoke columns at the active checkpoint(s)
	// ── 5) 信号弹烟雾柱：沿所有激活检查点持续喷出上升的发光烟雾（每 0.05s 一次，单帧最多补 4 次）──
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
	P96T = P96Mark(6, P96T);
	// ── 6) 轮尘拖尾与车轮砂石/沙粒抛射  7) 尘烟池与信号弹池  8) 可撞飞道具/树/碎石的物理推进  9) 屏幕沙粒 ──
	UpdateWheelDustTrails(Dt);
	P96T = P96Mark(7, P96T);
	UpdateWheelSpray(Dt);
	P96T = P96Mark(8, P96T);
	UpdatePuffPool(DustPool, DustPuffISM, Dt);
	UpdatePuffPool(FlarePool, FlarePuffISM, Dt);
	UpdatePuffPool(WaterPool, WaterPuffISM, Dt);
	P96T = P96Mark(9, P96T);
	UpdateKnockables(Dt);
	UpdateTreeKnocks(Dt);   // P26: uprooted scatter trees
	UpdateFlyingRocks(Dt);  // P26: pebbles flicked sideways while cornering
	P96T = P96Mark(10, P96T);
	UpdateScreenSand(Dt);   // P26: sandstorm grains stinging across the lens
	P96T = P96Mark(11, P96T);
	// ── P47 10) 雨天视觉（雨丝/雨幕/水花/镜头雨滴/湿润度 MPC，见 FuelWorldRain.cpp）  11) 贴地竖直尘幕（见 FuelWorldDustVeil.cpp）──
	UpdateRainFX(Dt);
	P96T = P96Mark(12, P96T);
	// ── P62 环境/天气音频混音（风 / 沙暴 / 雨 / 龙卷风 / 延迟雷声；依赖 UpdateRainFX 更新后的 RainAmount 与沙暴引擎当前状态）──
	UpdateAmbientAudio(Dt);
	P96T = P96Mark(13, P96T);
	UpdateDustVeils(Dt);
	P96T = P96Mark(14, P96T);
	if (bP96WT)
	{
		for (int32 I = 1; I < 15; ++I) P96Tot[I] += P96M[I];
		if (P96LastLog <= 0.0) P96LastLog = P96Start;
		++P96N;
		const double NowT = P96T;
		if (NowT - P96LastLog >= 1.0)
		{
			const double Inv = 1000.0 / FMath::Max(1, P96N);
			UE_LOG(LogTemp, Display, TEXT("[P96WT] n=%d day=%.2f shadow=%.2f weather=%.2f particles=%.2f storm=%.2f flare=%.2f dust=%.2f spray=%.2f puff=%.2f knock=%.2f screen=%.2f rain=%.2f audio=%.2f veil=%.2f total=%.2f ms/tick"),
				P96N, P96Tot[1]*Inv, P96Tot[2]*Inv, P96Tot[3]*Inv, P96Tot[4]*Inv, P96Tot[5]*Inv, P96Tot[6]*Inv,
				P96Tot[7]*Inv, P96Tot[8]*Inv, P96Tot[9]*Inv, P96Tot[10]*Inv, P96Tot[11]*Inv, P96Tot[12]*Inv, P96Tot[13]*Inv, P96Tot[14]*Inv,
				(P96Tot[1]+P96Tot[2]+P96Tot[3]+P96Tot[4]+P96Tot[5]+P96Tot[6]+P96Tot[7]+P96Tot[8]+P96Tot[9]+P96Tot[10]+P96Tot[11]+P96Tot[12]+P96Tot[13]+P96Tot[14])*Inv);
			for (int32 I = 1; I < 15; ++I) P96Tot[1 + I - 1] = 0.0;
			P96N = 0;
			P96LastLog = NowT;
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::QueueThunder
// 作用：P62 闪电触发时调用——按 62% 远雷 / 38% 近雷随机选择变体，并给 0.15..2.4s 的随机延迟（远雷更晚更轻）与音量，
//   置 bThunderPending 由 UpdateAmbientAudio 到点播放（不再与闪光同一帧硬播）。
// ----------------------------------------------------------------------------
void AFuelWorld::QueueThunder()
{
	const bool bFar = FMath::FRand() < 0.62f;
	bThunderPending = true;
	bThunderPendingFar = bFar;
	ThunderPendingTime = bFar ? FMath::FRandRange(0.9f, 2.4f) : FMath::FRandRange(0.15f, 0.45f);
	ThunderPendingVol = bFar ? FMath::FRandRange(0.55f, 0.72f) : FMath::FRandRange(0.80f, 1.0f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateAmbientAudio
// 作用：P62 世界环境/天气音频每帧混音（全部经 FuelAudio::DriveLoop 自动乘全局主音量×音效音量）：
//   1) 延迟雷声到点播放（近雷 SFX_Thunder / 远雷 SFX_Thunder_Far，随机音高 ±3%）；
//   2) 沙漠风底层循环：随 CurWindStrength 与玩家车速、天气（晴/雷/暴雪/沙暴）调整音量与音高；
//   3) 沙暴循环：按 UFuelSandstormComponent::GetStormAlpha 淡入淡出；
//   4) 雨循环：按 RainAmount（0..1）线性淡入；
//   5) 龙卷风循环：仅沙暴 + 龙卷风模式>0 且生产模式引擎存在时，按 12m..110m 距离平方衰减 × 龙卷风生长系数驱动。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::SetSimulationPaused
// 作用：P75 暂停菜单冻结/恢复整个世界模拟。World::Tick 在 bSimPaused 时直接返回；西奈地图 Tick 同步检查该标志；
//   沙暴引擎 AFuelSandboxActor 自己 Tick（独立于 World Tick），暂停时停掉其 Actor Tick，恢复时重新启用。
// ----------------------------------------------------------------------------
void AFuelWorld::SetSimulationPaused(bool bPaused)
{
	if (bSimPaused == bPaused) return;
	bSimPaused = bPaused;
	if (Sandstorm)
	{
		if (AFuelSandboxActor* Eng = Sandstorm->GetEngineActor())
		{
			Eng->SetActorTickEnabled(!bPaused);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] World simulation %s at hour=%.2f weather=%d"), bPaused ? TEXT("PAUSED") : TEXT("RESUMED"), TimeOfDayHours, (int32)TargetWeather);
}

void AFuelWorld::UpdateAmbientAudio(float Dt)
{
	UWorld* W = GetWorld();
	if (!W) return;
	FVector CamPos = LastCamPos;
	if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0)) CamPos = PCM->GetCameraLocation();

	// 1) 延迟雷声
	if (bThunderPending)
	{
		ThunderPendingTime -= Dt;
		if (ThunderPendingTime <= 0.f)
		{
			bThunderPending = false;
			FuelAudio::Play2D(W, bThunderPendingFar ? TEXT("SFX_Thunder_Far") : TEXT("SFX_Thunder"), ThunderPendingVol, 1.f, 0.03f);
		}
	}

	// 玩家车速（自由驾驶/比赛时高速风噪叠加）
	float SpeedFrac = 0.f;
	if (AFuelVehicle* PV = GetCachedPlayerVehicle(Dt)) SpeedFrac = FMath::Clamp(PV->GetSpeedKmh() / 260.f, 0.f, 1.2f);

	// 2) 沙漠风底层
	const float WindN = FMath::Clamp(CurWindStrength / 1.15f, 0.f, 1.4f);
	float WindVol = 0.12f + 0.22f * WindN;
	float WindPitch = 0.85f + 0.18f * WindN + 0.10f * SpeedFrac;
	if (TargetWeather == EFuelWeather::Sandstorm)
	{
		WindVol = 0.10f + 0.12f * WindN + 0.14f * SpeedFrac;
		WindPitch = 1.02f + 0.15f * WindN + 0.06f * SpeedFrac;
	}
	else if (TargetWeather == EFuelWeather::Blizzard)
	{
		WindVol = 0.34f + 0.18f * WindN + 0.12f * SpeedFrac;
		WindPitch = 1.04f + 0.12f * WindN;
	}
	else if (TargetWeather == EFuelWeather::Thunder)
	{
		WindVol = 0.26f + 0.16f * WindN + 0.10f * SpeedFrac;
		WindPitch = 0.92f + 0.14f * WindN + 0.08f * SpeedFrac;
	}
	else
	{
		WindVol += 0.10f * SpeedFrac + 0.04f * WindN * WindN;
	}
	FuelAudio::DriveLoop(AmbWindAudio, TEXT("AMB_Desert_Wind"), FMath::Clamp(WindVol, 0.f, 0.64f), FMath::Clamp(WindPitch, 0.70f, 1.38f));

	// 3) 沙暴循环
	const float StormAlpha = (Sandstorm && TargetWeather == EFuelWeather::Sandstorm) ? Sandstorm->GetStormAlpha() : 0.f;
	FuelAudio::DriveLoop(AmbSandstormAudio, TEXT("AMB_Sandstorm"), FMath::Clamp(StormAlpha * 0.64f, 0.f, 0.70f), 0.94f + 0.08f * WindN);

	// 4) 雨循环（更新于 UpdateRainFX 的 RainAmount；雷雨最强，雪/沙暴时由 RainAmount 自然为 0）
	FuelAudio::DriveLoop(AmbRainAudio, TEXT("AMB_Rain"), FMath::Clamp(RainAmount, 0.f, 1.f) * 0.58f, 1.0f + 0.04f * RainAmount);

	// 5) 龙卷风循环：距相机 12m..110m 衰减，生长系数与风暴 alpha 相乘
	float TornVol = 0.f;
	float TornPitch = 1.f;
	if (StormAlpha > 0.02f && TargetWeather == EFuelWeather::Sandstorm && Sandstorm && Sandstorm->GetTornadoMode() > 0)
	{
		if (AFuelSandboxActor* Eng = Sandstorm->GetEngineActor())
		{
			if (Eng->IsProduction())
			{
				const float Grow = FMath::Clamp(Eng->GetTornadoGrow(), 0.f, 1.f);
				const FVector2D T2 = Eng->GetTornadoXY();
				const float DX = CamPos.X - T2.X;
				const float DY = CamPos.Y - T2.Y;
				const float Dist = FMath::Sqrt(DX * DX + DY * DY); // cm
				const float Near = FMath::Clamp(1.f - (Dist - 1200.f) / 9800.f, 0.f, 1.f);
				const float GrowVol = FMath::Clamp(Grow * 1.25f, 0.f, 1.f);
				TornVol = 0.80f * StormAlpha * GrowVol * Near * Near;
				TornPitch = FMath::Clamp(0.86f + 0.22f * Grow + 0.10f * (1.f - FMath::Clamp(Dist / 11000.f, 0.f, 1.f)), 0.72f, 1.25f);
			}
		}
	}
	FuelAudio::DriveLoop(AmbTornadoAudio, TEXT("AMB_Tornado"), TornVol, TornPitch);
}
