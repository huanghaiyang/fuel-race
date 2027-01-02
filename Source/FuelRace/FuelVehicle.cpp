// ============================================================================
// 文件：FuelVehicle.cpp
// 所属模块：载具（AFuelVehicle 构造与默认组件、外观/材质/模块化零件装配、车辆单独画质、音频初始化、调校与零件配置）
// 文件职责：
//   - AFuelVehicle()：开启 Tick、禁用自动 AI 附身；根 SceneRoot → BodyRoot（P16 车身承载节点，初始 Z=-43cm，离地高度调校经
//     UpdateBodyHeight 改它的 Z）→ BodyMesh（无碰撞、Movable、投影）→ 4 个车轮组件 WheelFL/FR/RL/RR（挂 RootScene，不跟
//     BodyRoot 升降）→ CameraComp（使用绝对位置/旋转、不受 Pawn 控制旋转、FOV 74）→ 左右前大灯 SpotLight（90000 强度、7.5m
//     衰减、内 15°/外 38° 锥角、暖白 1/0.88/0.70、不投影）→ 引擎/风噪/氮气三个 2D 音频组件（不自动激活）。
//   - GetSpec()：按 VehicleType 取 FFuelVehicles 规格表。
//   - BeginPlay()：运行时用引擎球体创建 2 个氮气火焰网格（Boosting 时拉伸发光）→ SetupAudio → ApplyAppearance →
//     ApplyVehicleQuality → UpdateHeadlights。
//   - ApplyVehicleQuality()（P27 第 11 条：车辆单独画质，独立于世界画质预设；轮尘/碎石/沙粒发射预算另由
//     FFuelGraphics::GetVehicleFxScale 缩放）：0 LOW 车轮/车身/零件都不投动态影、车灯不投影；1 MEDIUM 车身+车轮投影、零件不投影；
//     2 HIGH 车身+车轮+零件都投影（默认出厂）；3 ULTRA 额外开启车灯阴影（聚光灯阴影贴图）。结果记入 AppliedVehQuality。
//   - SetupAudio()：加载 SFX_Engine / SFX_Wind / SFX_Boost 到三个音频组件并置 bAudioReady。
//   - MakeParamMaterial()：基于 M_FuelParam 生成参数化车身材质 MID（BaseColor/Metallic/Roughness/EmissiveColor/EmissiveStrength）。
//   - ApplyAppearance()：完整外观装配：
//     * 车身：加载 Spec.BodyAsset（缺失回退引擎 Cube 并放大 4.4×1.9×1.0、抬高到 RestLength 上方）；先 UpdateBodyHeight；
//     * 材质优先走 PBR 贴图路径（M_FuelVehiclePBR + T_Car<Car>_BC_<涂装序号> / _N / _ORM / _E），由 BuildPBR 创建 MID；
//       否则逐材质槽按槽名关键字（vehicleLocal::SlotKey 归一化）匹配：玻璃/前灯/尾灯/橡胶/镀铬/饰条/黑色塑料/车漆等分别
//       给参数（Paint 取 Spec.Colors[ColorIndex]；轮毂 Rim 由车漆提亮推导）；
//     * P16 模块化零件装配：销毁旧 PartMeshes；若非回退车身且环境变量 FR_NO_PARTS 未设置（QA 对照用），按 FuelParts 槽表
//       依次加载 SM_<Car>_<Slot>（Chassis/Suspension/Body/FrontEnd/Cabin/Deck/RearEnd/Accessory），挂 BodyRoot 并套同一
//       BodyPBR；至少装到 3 件才认为 bPartAssembled，此时隐藏整车身 BodyMesh；Accessory 槽按 AeroPackOption 决定显隐
//       （轻量化空气动力套件隐藏车顶附件/尾翼）；零件不足时退回整车身；
//     * 车轮：加载 Spec.WheelAsset（缺失回退引擎 Cylinder），优先 T_Wheel<Key>_BC/_N/_ORM PBR，否则按槽名（rim/chrome/brake/
//       橡胶）给参数材质；四个车轮共享同一 MID；
//     * 氮气火焰：两个半透明拉伸椭圆位于后轴附近（±0.34m 横移、离地约 28cm），蓝色强自发光（EmissiveStrength 26）；
//     * 车灯：前轴前方 20cm、轮距内侧 18cm、高 10cm、下俯 7°。
//   - ConfigureVehicle()：写入车型/颜色/AI/车手/技能/车损清零/赛事，按氮气升级算 MaxBoost 并回满，ResetVehicleState，
//     ApplyAppearance，UpdateHeadlights。
//   - SetUpgrades()：设置引擎/轮胎/氮气升级等级 0..3，刷新 MaxBoost 并夹紧当前氮气量。
//   - UpdateBodyHeight()：BodyRoot.Z = -(RestLength + RideHeightCm/100)×100（紧跟弹簧自由长与离地高度调校）。
//   - SetTuning()：应用手动调校 → 更新车身高度；展厅/未启用控制时把未接地车轮的悬挂长度同步为新自由长（静态姿态正确）。
//   - SetPartsConfig()：夹紧空气动力套件选项并显隐 Accessory 零件网格。
// ============================================================================

#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
#include "FuelGraphics.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Logging/LogMacros.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "FuelAudio.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "FuelVehicleInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::AFuelVehicle
// 作用：构造车辆 Pawn 的默认子对象与属性（见文件头说明）：RootScene/BodyRoot/BodyMesh、四轮、绝对空间镜头、左右前大灯、
//   引擎/风噪/氮气三个非空间化音频组件（均不自动激活）。
// ----------------------------------------------------------------------------
AFuelVehicle::AFuelVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	RootScene->SetMobility(EComponentMobility::Movable);
	RootComponent = RootScene;

	// P16: BodyRoot carries the body mesh + modular part components; its Z is driven by the ride-height tuning.
	BodyRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyRoot"));
	BodyRoot->SetupAttachment(RootScene);
	BodyRoot->SetMobility(EComponentMobility::Movable);
	// ── P16：BodyRoot 承载车身网格与模块化零件，Z 由离地高度调校驱动；默认位于轮心下方 43cm（车身 Z=-43cm）──
	BodyRoot->SetRelativeLocation(FVector(0.f, 0.f, -43.f));

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(BodyRoot);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetGenerateOverlapEvents(false);
	BodyMesh->SetMobility(EComponentMobility::Movable);
	BodyMesh->SetCastShadow(true);
	BodyMesh->SetRelativeLocation(FVector::ZeroVector);

	const TCHAR* WheelNames[4] = { TEXT("WheelFL"), TEXT("WheelFR"), TEXT("WheelRL"), TEXT("WheelRR") };
	for (int32 I = 0; I < 4; ++I)
	{
		UStaticMeshComponent* W = CreateDefaultSubobject<UStaticMeshComponent>(WheelNames[I]);
		W->SetupAttachment(RootScene);
		W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		W->SetGenerateOverlapEvents(false);
		W->SetMobility(EComponentMobility::Movable);
		W->SetCastShadow(true);
		WheelMeshes.Add(W);
	}

	CameraComp = CreateDefaultSubobject<UCameraComponent>(TEXT("CameraComp"));
	CameraComp->SetupAttachment(RootScene);
	// ── 镜头组件使用绝对位置与旋转（由 UpdateCamera 每帧写入），不跟随 Pawn 控制旋转，FOV 74 ──
	CameraComp->SetUsingAbsoluteLocation(true);
	CameraComp->SetUsingAbsoluteRotation(true);
	CameraComp->bUsePawnControlRotation = false;
	CameraComp->SetFieldOfView(74.f);

	HeadlightL = CreateDefaultSubobject<USpotLightComponent>(TEXT("HeadlightL"));
	HeadlightL->SetupAttachment(RootScene);
	HeadlightL->SetMobility(EComponentMobility::Movable);
	// ── 前大灯（左右各一）：强度 90000、衰减半径 7.5m、内锥 15°/外锥 38°、暖白色、不投影 ──
	HeadlightL->SetIntensity(90000.f);
	HeadlightL->SetAttenuationRadius(7500.f);
	HeadlightL->SetInnerConeAngle(15.f);
	HeadlightL->SetOuterConeAngle(38.f);
	HeadlightL->SetLightColor(FLinearColor(1.f, 0.88f, 0.70f), true);
	HeadlightL->SetCastShadows(false);

	HeadlightR = CreateDefaultSubobject<USpotLightComponent>(TEXT("HeadlightR"));
	HeadlightR->SetupAttachment(RootScene);
	HeadlightR->SetMobility(EComponentMobility::Movable);
	HeadlightR->SetIntensity(90000.f);
	HeadlightR->SetAttenuationRadius(7500.f);
	HeadlightR->SetInnerConeAngle(15.f);
	HeadlightR->SetOuterConeAngle(38.f);
	HeadlightR->SetLightColor(FLinearColor(1.f, 0.88f, 0.70f), true);
	HeadlightR->SetCastShadows(false);

	// ── 引擎/风噪/氮气音频组件：挂 RootScene、不自动激活、不做空间化（车内 2D 音效）──
	// P62：引擎怠速层沿用 EngineAudio，新增低/中/高转速层、真实燃烧颗粒层、轮胎路面层、侧滑层（共 9 个循环组件）
	auto MakeAudioComp = [this](const TCHAR* CompName) -> UAudioComponent*
	{
		UAudioComponent* C = CreateDefaultSubobject<UAudioComponent>(CompName);
		C->SetupAttachment(RootScene);
		C->bAutoActivate = false;
		C->bAllowSpatialization = false;
		C->bIsUISound = false;
		return C;
	};
	EngineAudio = MakeAudioComp(TEXT("EngineAudio"));
	EngineLowAudio = MakeAudioComp(TEXT("EngineLowAudio"));
	EngineMidAudio = MakeAudioComp(TEXT("EngineMidAudio"));
	EngineHighAudio = MakeAudioComp(TEXT("EngineHighAudio"));
	EngineGritAudio = MakeAudioComp(TEXT("EngineGritAudio"));
	WindAudio = MakeAudioComp(TEXT("WindAudio"));
	BoostAudio = MakeAudioComp(TEXT("BoostAudio"));
	TireAudio = MakeAudioComp(TEXT("TireAudio"));
	SkidAudio = MakeAudioComp(TEXT("SkidAudio"));
	// P80：风沙/雨滴击打车身循环层
	SandBodyAudio = MakeAudioComp(TEXT("SandBodyAudio"));
	RainBodyAudio = MakeAudioComp(TEXT("RainBodyAudio"));
}

// 函数：GetSpec —— 按当前 VehicleType 返回 FFuelVehicles 规格表项（质量、引擎、极速、轴距/轮距、悬挂、轮胎、涂装颜色等）──
const FVehicleSpec& AFuelVehicle::GetSpec() const
{
	return FFuelVehicles::Get(VehicleType);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::BeginPlay
// 作用：运行时创建 2 个氮气火焰网格（加载引擎球体，无碰撞、不投影、初始隐藏，挂 RootScene，记入 FlameMeshes）→ SetupAudio →
//   ApplyAppearance → ApplyVehicleQuality → UpdateHeadlights。
// ----------------------------------------------------------------------------
void AFuelVehicle::BeginPlay()
{
	Super::BeginPlay();

	// Runtime boost flame meshes (simple stretched emissive lobes).
	// ── 氮气火焰：用引擎内置球体拉伸成两团发光椭圆（Boosting 时由 UpdateVisuals 显隐与抖动），不用资产因此运行时创建 ──
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere)
	{
		for (int32 I = 0; I < 2; ++I)
		{
			UStaticMeshComponent* Flame = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("BoostFlame%d"), I));
			Flame->SetStaticMesh(Sphere);
			Flame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Flame->SetGenerateOverlapEvents(false);
			Flame->SetCastShadow(false);
			Flame->SetMobility(EComponentMobility::Movable);
			Flame->AttachToComponent(RootScene, FAttachmentTransformRules::KeepRelativeTransform);
			Flame->RegisterComponent();
			Flame->SetVisibility(false);
			FlameMeshes.Add(Flame);
		}
	}

	SetupAudio();
	ApplyAppearance();
	ApplyVehicleQuality();
	UpdateHeadlights();
}

// P27 (item 11): vehicle-only quality tier, independent of the world graphics preset.
//   0 LOW    : car casts no dynamic shadow (cheapest), headlight shadows off
//   1 MEDIUM : body + wheels cast shadows, modular parts do not, headlight shadows off
//   2 HIGH   : body + wheels + parts cast shadows (shipped default)
//   3 ULTRA  : HIGH + headlight shadow casting (spot light shadow maps)
// Wheel dust / gravel / grain emission budget is scaled separately in FuelWorldParticles (FFuelGraphics::GetVehicleFxScale).
// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ApplyVehicleQuality（P27 第 11 条：车辆单独画质档位，独立于世界画质预设）
// 作用：按 FFuelGraphics::GetVehicleQuality() 取值设置组件投影：0 LOW 全车不投影、车灯不投影；1 MEDIUM 车身+车轮投影；
//   2 HIGH 车身+车轮+零件投影（默认）；3 ULTRA 再加车灯阴影。记录 AppliedVehQuality；轮尘/碎石等粒子预算另由
//   FFuelGraphics::GetVehicleFxScale 缩放（见 FuelWorldParticles.cpp）。
// ----------------------------------------------------------------------------
void AFuelVehicle::ApplyVehicleQuality()
{
	// ── 读取当前车辆画质档位 0..3，写回 AppliedVehQuality 供其它模块比对──
	const int32 Q = FFuelGraphics::GetVehicleQuality();
	AppliedVehQuality = Q;
	const bool bCarShadow = Q >= 1;
	// ── P77 VSM 溢出修复：分件模式下 8 个 Part_* 各自 SetCastShadow(true) 会把 3 台车变成 ~30 个近景非 Nanite
	//    大投影体（每件 90+ 页 × 多个 clipmap 层级），单个 cull group 的 large marking job 超过
	//    MARKING_JOB_QUEUE_SIZE(64×2) → Non-Nanite Marking Job Queue overflow。改为只让合并车身代理 BodyMesh
	//    （SetRenderInMainPass=false，仍完整投影整车轮廓）+ 4 只车轮投影，零件与挡泥板不再单独投影（轮廓不变）──
	const bool bPartShadow = false;
	for (UStaticMeshComponent* M : WheelMeshes) { if (M) { M->SetCastShadow(bCarShadow); } }
	for (UStaticMeshComponent* P : PartMeshes) { if (P) { P->SetCastShadow(bPartShadow); } }
	// ── P49：挡泥板投影在 P77 一并关闭（尺寸小、轮廓贡献低，避免近景额外 large marking job）──
	if (MudflapMesh) { MudflapMesh->SetCastShadow(false); }
	if (BodyMesh) { BodyMesh->SetCastShadow(bCarShadow); }
	for (UStaticMeshComponent* F : FlameMeshes) { if (F) { F->SetCastShadow(false); } }
	const bool bLampShadow = Q >= 3;
	// ── P81-1 车灯局部阴影 LOD：先按车辆画质档确定基础开关（Q<3 全关，Q=3 先开），随后 AFuelWorld::UpdateShadowLOD 每 0.25s
	//    按到玩家相机距离裁剪（仅玩家车与 60m 内 AI 车保留车灯投影，远处 AI 只留照明锥不建 local VSM）──
	HeadlightShadowLODState = -1;
	SetHeadlightShadowLOD(bLampShadow);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::SetHeadlightShadowLOD（P81-1）
// 作用：车灯局部阴影距离 LOD。原始判定 = 车辆画质 ULTRA(3) && bAllowShadow；状态未变直接跳过（避免每帧 SetCastShadows
//   触发组件重建），变化时才写左右大灯组件。
// ----------------------------------------------------------------------------
void AFuelVehicle::SetHeadlightShadowLOD(bool bAllowShadow)
{
	const bool bWanted = (FFuelGraphics::GetVehicleQuality() >= 3) && bAllowShadow;
	const int8 Wanted = bWanted ? 1 : 0;
	if (HeadlightShadowLODState == Wanted) return;
	HeadlightShadowLODState = Wanted;
	if (HeadlightL) { HeadlightL->SetCastShadows(bWanted); }
	if (HeadlightR) { HeadlightR->SetCastShadows(bWanted); }
}

// 函数：AFuelVehicle::SetupAudio —— P62：通过 FuelAudio 弱缓存加载全部车辆循环音（4 层引擎 + 燃烧颗粒 + 风 + 氮气 + 初始沙地轮胎 + 侧滑）──
void AFuelVehicle::SetupAudio()
{
	auto Bind = [this](UAudioComponent* C, const TCHAR* Name)
	{
		if (!C) return;
		if (USoundBase* S = FuelAudio::Get(Name)) C->SetSound(S);
	};
	Bind(EngineAudio, TEXT("SFX_Engine_Idle"));
	Bind(EngineLowAudio, TEXT("SFX_Engine_Low"));
	Bind(EngineMidAudio, TEXT("SFX_Engine_Mid"));
	Bind(EngineHighAudio, TEXT("SFX_Engine_High"));
	Bind(EngineGritAudio, TEXT("SFX_Engine_Grit"));
	Bind(WindAudio, TEXT("SFX_Wind"));
	Bind(BoostAudio, TEXT("SFX_Boost"));
	Bind(TireAudio, TEXT("SFX_Tire_Sand"));
	Bind(SkidAudio, TEXT("SFX_Skid"));
	// P80：风沙/雨滴击打车身专用循环层
	Bind(SandBodyAudio, TEXT("SFX_BodySand"));
	Bind(RainBodyAudio, TEXT("SFX_BodyRain"));
	// 重置 P62 音频瞬态/冷却状态（车辆重新出生或切换车辆时从干净状态开始）
	PrevGearShiftT = 0.f; PrevGearShiftDir = 0.f; PrevThrottleForAudio = 0.f; bPrevBoostingForAudio = false;
	AudioEngineCut = 1.f; TireSampleTimer = 0.f; TireSprayCooldown = 0.f; SkidGainSmoothed = 0.f;
	ExhaustPopCooldown = 0.f; CollisionSfxCooldown = 0.f; PropSfxCooldown = 0.f; CrushSfxCooldown = 0.f; SlabSfxCooldown = 0.f; OpponentSfxCooldown = 0.f;
	for (int32 I = 0; I < 4; ++I) { TireMix[I] = (I == 0) ? 1.f : 0.f; TireMixTarget[I] = TireMix[I]; }
	TireSurfCurrent = 0; TireSwitchDip = 1.f;
	// ── 音频初始化完成标记（UpdateAudio 据此开始设置音量/音高）──
	bAudioReady = true;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::StopAllAudio（P71-2）—— 退出赛事销毁场景前的车辆音频清理：
//   遍历全部 9 个循环音频组件，Stop() 清掉 ActiveSound、SetSound(nullptr)、音量归零，避免 Actor 销毁后
//   残留发声或指向已销毁组件的野指针。组件本身随 Actor 销毁由引擎回收，这里只做停止与解引用。
// ----------------------------------------------------------------------------
void AFuelVehicle::StopAllAudio()
{
	bAudioReady = false;
	auto Hush = [](UAudioComponent* C)
	{
		if (!C) return;
		if (C->IsPlaying()) C->Stop();
		C->SetSound(nullptr);
		C->SetVolumeMultiplier(0.f);
	};
	Hush(EngineAudio);
	Hush(EngineLowAudio);
	Hush(EngineMidAudio);
	Hush(EngineHighAudio);
	Hush(EngineGritAudio);
	Hush(WindAudio);
	Hush(BoostAudio);
	Hush(TireAudio);
	Hush(SkidAudio);
	Hush(SandBodyAudio);
	Hush(RainBodyAudio);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::MakeParamMaterial
// 作用：以 M_FuelParam 为母材质创建参数化 MID：BaseColor=Color、Metallic、Roughness、EmissiveColor=Color、
//   EmissiveStrength=Emissive；母材质缺失返回 nullptr；ParamSet 预留给材质参数集变体（当前未使用）。
// ----------------------------------------------------------------------------
UMaterialInstanceDynamic* AFuelVehicle::MakeParamMaterial(const FLinearColor& Color, float Metallic, float Roughness, float Emissive, FName ParamSet)
{
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	// ── 母材质 M_FuelParam 缺失返回空 ──
	if (!Master) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, this);
	MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	MID->SetVectorParameterValue(TEXT("EmissiveColor"), Color);
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), Emissive);
	return MID;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ApplyAppearance
// 作用：按当前车型/颜色/零件选项重建整套外观（见文件头“完整外观装配”7 个步骤的详细说明）。
// 流程：车漆颜色 → 车身网格（回退引擎 Cube 时缩放/抬高）→ 优先 PBR 贴图 MID（M_FuelVehiclePBR + T_Car<Car>_BC_<涂装>/
//   _N/_ORM/_E，每个材质槽都套同一个 BodyPBR）→ 无 PBR 时逐槽按槽名关键字（SlotKey）套参数化 MID（玻璃/前灯/尾灯/橡胶/
//   镀铬/饰条/黑色塑料/车漆/兜底）→ 销毁旧零件并按 FuelParts 槽表装配 SM_<Car>_<Slot>（FR_NO_PARTS 环境变量可强制回退整
//   车身，供 QA 对比 8 件装配的帧耗时）→ 至少 3 件则隐藏 BodyMesh 并处理 Accessory 显隐 → 四轮网格与轮毂 MID（PBR 优先）→
//   氮气火焰位置/缩放/材质 → 左右前大灯位置与下俯角。
// ----------------------------------------------------------------------------
void AFuelVehicle::ApplyAppearance()
{
	const FVehicleSpec& Spec = GetSpec();
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	// ── 颜色：车漆取规格表涂装色（越界回退橙红），辅色暖白，轮毂色由车漆各通道 +0.46/+0.46/+0.48 提亮推导 ──
	const FLinearColor Paint = Spec.Colors.IsValidIndex(ColorIndex) ? Spec.Colors[ColorIndex] : FLinearColor(1.f, 0.2f, 0.02f);
	const FLinearColor Accent(0.86f, 0.86f, 0.82f, 1.f);
	const FLinearColor Rim(0.46f + Paint.R * 0.25f, 0.46f + Paint.G * 0.25f, 0.48f + Paint.B * 0.2f, 1.f);

	// ── 车身网格：加载 Spec.BodyAsset，缺失回退引擎立方体（bBodyFallback 时放大到 4.4×1.9×1.0 并抬到弹簧自由长上方）──
	UStaticMesh* BodySM = LoadObject<UStaticMesh>(nullptr, *Spec.BodyAsset);
	if (!BodySM) BodySM = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	BodyMesh->SetStaticMesh(BodySM);
	// P75：按实际车身网格轮廓构建低多边形 2D 碰撞凸包（供场景碰撞与车车碰撞使用）
	BuildCollisionHull();
	// ── 判断是否走了引擎基础形状回退（回退时不做分件装配），并先按调校更新 BodyRoot 高度 ──
	const bool bBodyFallback = (BodySM && BodySM->GetPathName().Contains(TEXT("/Engine/")));
	UpdateBodyHeight();
	BodyMesh->SetRelativeScale3D(bBodyFallback ? FVector(4.4f, 1.9f, 1.0f) : FVector(1.f));
	if (bBodyFallback)
	{
		BodyMesh->SetRelativeLocation(FVector(0.f, 0.f, 60.f + Spec.RestLength * 100.f));
	}
	else
	{
		BodyMesh->SetRelativeLocation(FVector::ZeroVector);
	}

	BodyMesh->EmptyOverrideMaterials();
	PaintMIDs.Reset();
	HeadlightLampMIDs.Reset();
	BodyEmissiveMID = nullptr;
	LastHeadlightEmissiveState = -1;

	// --- PBR texture path: baked BaseColor / Normal / ORM / Emissive atlases (text & livery painted in texture) ---
	// ── PBR 贴图路径母材质 M_FuelVehiclePBR；TexPath 拼 /Game/FuelRace/Textures/<名>；BuildPBR 加载 BC/N/ORM（必需）与 E（可选）并创建 MID（有自发光贴图时 EmissiveStrength=6，否则 0）──
	UMaterialInterface* PBRMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelVehiclePBR.M_FuelVehiclePBR"));
	auto TexPath = [](const FString& TexName) { return FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName); };
	// ── BuildPBR：BaseColor/Normal/ORM 贴图任一缺失即返回 nullptr（回退参数化材质路径）；自发光贴图可选。
	//    P65 金属质感：后 4 个参数写入 M_FuelVehiclePBR 新增的金属/粗糙度调制（MetallicScale/MetallicAdd/RoughnessScale/RoughnessMin），
	//    车漆走“金属漆”（B*Scale+Add），橡胶/高粗糙区由材质内 RoughKeep 自动豁免不被加金属；旧材质没有这些参数时 Set 调用无副作用 ──
	auto BuildPBR = [&](const FString& BCPath, const FString& NPath, const FString& ORMPath, const FString& EPath,
		float MetallicScale, float MetallicAdd, float RoughnessScale, float RoughnessMin) -> UMaterialInstanceDynamic*
	{
		if (!PBRMaster) return nullptr;
		UTexture2D* TBC = LoadObject<UTexture2D>(nullptr, *BCPath);
		UTexture2D* TN = LoadObject<UTexture2D>(nullptr, *NPath);
		UTexture2D* TORM = LoadObject<UTexture2D>(nullptr, *ORMPath);
		if (BCPath.Contains(TEXT("T_Pack")))
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-PACK] BuildPBR %s BC=%d N=%d ORM=%d master=%d"), *BCPath, TBC ? 1 : 0, TN ? 1 : 0, TORM ? 1 : 0, PBRMaster ? 1 : 0);
		}
		if (!TBC || !TN || !TORM) return nullptr;
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(PBRMaster, this);
		MID->SetTextureParameterValue(TEXT("BaseColorTex"), TBC);
		MID->SetTextureParameterValue(TEXT("NormalTex"), TN);
		MID->SetTextureParameterValue(TEXT("ORMTex"), TORM);
		UTexture2D* TE = EPath.IsEmpty() ? nullptr : LoadObject<UTexture2D>(nullptr, *EPath);
		if (TE) MID->SetTextureParameterValue(TEXT("EmissiveTex"), TE);
		MID->SetScalarParameterValue(TEXT("EmissiveStrength"), TE ? 6.0f : 0.0f);
		// P65：金属漆 / 轮毂金属度与抛光（M_FuelVehiclePBR 由 Tools/upgrade_vehicle_metal.py 升级出这四个标量参数）
		MID->SetScalarParameterValue(TEXT("MetallicScale"), MetallicScale);
		MID->SetScalarParameterValue(TEXT("MetallicAdd"), MetallicAdd);
		MID->SetScalarParameterValue(TEXT("RoughnessScale"), RoughnessScale);
		MID->SetScalarParameterValue(TEXT("RoughnessMin"), RoughnessMin);
		return MID;
	};
	// ── 由 BodyAsset 名识别车型键 DuneReaper / RidgeBreaker / SandViper / Pack 五车；同理由 WheelAsset 识别车轮键 Dune / Ridge / Viper ──
	FString CarKey;
	if (Spec.BodyAsset.Contains(TEXT("DuneReaper"))) CarKey = TEXT("DuneReaper");
	else if (Spec.BodyAsset.Contains(TEXT("RidgeBreaker"))) CarKey = TEXT("RidgeBreaker");
	else if (Spec.BodyAsset.Contains(TEXT("SandViper"))) CarKey = TEXT("SandViper");
	else if (Spec.BodyAsset.Contains(TEXT("RallyHatch"))) CarKey = TEXT("RallyHatch");
	else if (Spec.BodyAsset.Contains(TEXT("DuneBuggy"))) CarKey = TEXT("DuneBuggy");
	else if (Spec.BodyAsset.Contains(TEXT("TrailBlazer"))) CarKey = TEXT("TrailBlazer");
	else if (Spec.BodyAsset.Contains(TEXT("MonsterTruck"))) CarKey = TEXT("MonsterTruck");
	else if (Spec.BodyAsset.Contains(TEXT("PickupTruck"))) CarKey = TEXT("PickupTruck");
	// ── P86：VehiclePack 车辆走 /Game/FuelRace/Vehicles/Pack/<Key>/Textures/T_Pack<Key>_{BC,N,ORM} 单套 PBR 贴图 ──
	const bool bPackCar = Spec.BodyAsset.Contains(TEXT("/Vehicles/Pack/"));
	// ── 车轮键（对应 T_Wheel<Key>_BC/_N/_ORM 贴图）；Pack 车与车身共用同一套贴图 ──
	FString WheelKey;
	if (bPackCar) WheelKey = CarKey;
	else if (Spec.WheelAsset.Contains(TEXT("Wheel_Dune"))) WheelKey = TEXT("Dune");
	else if (Spec.WheelAsset.Contains(TEXT("Wheel_Ridge"))) WheelKey = TEXT("Ridge");
	else if (Spec.WheelAsset.Contains(TEXT("Wheel_Viper"))) WheelKey = TEXT("Viper");

	// ── P72：质感参数（0=原厂金属基线，参数与 P65 完全一致）；涂装序号 0..7，图集缺失时 BuildPBR 返回 nullptr 自动回退参数化材质 ──
	const FuelPaint::FFinishEntry& Finish = FuelPaint::GetFinish(FinishIndex);
	constexpr int32 MaxLiveryAtlas = 7;
	// ── 涂装序号；有车型键时加载 T_Car<Car>_BC_<涂装> + 共用 _N/_ORM/_E 组成 BodyPBR（图集缺失回退兜底路径）──
	const int32 LiveryIdx = FMath::Clamp(ColorIndex, 0, MaxLiveryAtlas);
	UMaterialInstanceDynamic* BodyPBR = nullptr;
	if (bPackCar && CarKey.Len() > 0)
	{
		// P86：Pack 车为单张贴图集（原厂涂装烘焙在 BC 内），不走 8 张涂装图集；ORM 为真实贴图，金属度按车漆适度增强。
		const FString Base = FString::Printf(TEXT("/Game/FuelRace/Vehicles/Pack/%s/Textures/T_Pack%s"), *CarKey, *CarKey);
		// LoadObject 需要完整对象路径 /Pkg/Obj.Obj；缺 .Name 会静默返回 nullptr 导致整车回退白色参数材质
		auto PackObj = [&Base](const TCHAR* Suffix) { const FString N = Base + Suffix; return N + TEXT(".") + FPaths::GetCleanFilename(N); };
		BodyPBR = BuildPBR(PackObj(TEXT("_BC")), PackObj(TEXT("_N")), PackObj(TEXT("_ORM")), FString(),
			/*MetallicScale*/ 1.0f, /*MetallicAdd*/ 0.24f, /*RoughnessScale*/ 0.86f, /*RoughnessMin*/ 0.24f);
	}
	else if (CarKey.Len() > 0 && !bPackCar)
	{
		const FString BCName = FString::Printf(TEXT("T_Car%s_BC_%d"), *CarKey, LiveryIdx);
		BodyPBR = BuildPBR(TexPath(BCName),
			TexPath(FString::Printf(TEXT("T_Car%s_N"), *CarKey)),
			TexPath(FString::Printf(TEXT("T_Car%s_ORM"), *CarKey)),
			TexPath(FString::Printf(TEXT("T_Car%s_E"), *CarKey)),
			Finish.MetallicScale, Finish.MetallicAdd, Finish.RoughnessScale, Finish.RoughnessMin);
		// P92-2：内建涂装 PBR 的 _E 自发光图集里烤进了前灯/尾灯光斑，记下 MID 供关灯时把 EmissiveStrength 归零（Pack 车无 _E，不记录）
		if (BodyPBR) BodyEmissiveMID = BodyPBR;
	}

	// ── 材质槽分配：有 BodyPBR 则所有槽统一用它；无槽（引擎立方体）用单个参数化车漆；否则逐槽按部件名匹配材质 ──
	TArray<FName> Slots = BodyMesh->GetMaterialSlotNames();
	if (bPackCar)
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-PACK] key=%s PBR=%d slots=%d sections=%d"), *CarKey, BodyPBR ? 1 : 0, Slots.Num(), BodyMesh->GetStaticMesh() ? BodyMesh->GetStaticMesh()->GetNumSections(0) : -1);
	}
	if (BodyPBR)
	{
		// Pack 车 FBX 以 import_materials=False 导入时槽名数组可能为空（0 槽），此时仍需强制槽 0 套材质，否则显示默认灰白材质
		if (Slots.Num() == 0)
		{
			BodyMesh->SetMaterial(0, BodyPBR);
		}
		for (int32 I = 0; I < Slots.Num(); ++I)
		{
			BodyMesh->SetMaterial(I, BodyPBR);
		}
		PaintMIDs.Add(BodyPBR);
	}
	else if (Slots.Num() == 0)
	{
		UMaterialInstanceDynamic* MID = MakeParamMaterial(Paint, 0.48f, 0.35f, 0.f);
		BodyMesh->SetMaterial(0, MID);
		PaintMIDs.Add(MID);
	}
	else
	{
		for (int32 I = 0; I < Slots.Num(); ++I)
		{
			const FString Key = VehicleLocal::SlotKey(Slots[I]);
			UMaterialInstanceDynamic* MID = nullptr;
			// ── 玻璃/车窗/面罩：深蓝近黑、金属 0.86、粗糙 0.07 ──
			if (Key.Contains(TEXT("glass")) || Key.Contains(TEXT("window")) || Key.Contains(TEXT("visor")))
			{
				MID = MakeParamMaterial(FLinearColor(0.012f, 0.028f, 0.052f), 0.86f, 0.07f, 0.f);
			}
			// ── 前灯组：暖白自发光 9；尾灯/刹车灯/红灯组：红色自发光 7；橡胶/轮胎：近黑、粗糙 0.88；镀铬/金属：高金属低粗糙 ──
			else if (Key.Contains(TEXT("headlight")) || Key.Contains(TEXT("lightwhite")) || Key.Contains(TEXT("lampwhite")))
			{
				MID = MakeParamMaterial(FLinearColor(1.f, 0.93f, 0.78f), 0.05f, 0.18f, 9.f);
				if (MID) HeadlightLampMIDs.Add(MID);
			}
			else if (Key.Contains(TEXT("tail")) || Key.Contains(TEXT("brakelight")) || Key.Contains(TEXT("lightred")))
			{
				MID = MakeParamMaterial(FLinearColor(1.f, 0.035f, 0.015f), 0.05f, 0.22f, 7.f);
			}
			else if (Key.Contains(TEXT("rubber")) || Key.Contains(TEXT("tire")) || Key.Contains(TEXT("tyre")))
			{
				MID = MakeParamMaterial(FLinearColor(0.014f, 0.015f, 0.016f), 0.f, 0.88f, 0.f);
			}
			else if (Key.Contains(TEXT("chrome")) || Key.Contains(TEXT("metal")))
			{
				MID = MakeParamMaterial(FLinearColor(0.58f, 0.59f, 0.62f), 1.f, 0.18f, 0.f);
			}
			else if (Key.Contains(TEXT("accent")) || Key.Contains(TEXT("secondary")) || Key.Contains(TEXT("decal")))
			{
				MID = MakeParamMaterial(Key.Contains(TEXT("decal")) ? Accent : FLinearColor(0.065f, 0.07f, 0.075f), Key.Contains(TEXT("decal")) ? 0.15f : 0.55f, 0.4f, 0.f);
			}
			else if (Key.Contains(TEXT("trim")) || Key.Contains(TEXT("under")) || Key.Contains(TEXT("plastic")) || Key.Contains(TEXT("black")) || Key.Contains(TEXT("carbon")) || Key.Contains(TEXT("cage")))
			{
				MID = MakeParamMaterial(FLinearColor(0.022f, 0.024f, 0.027f), 0.25f, 0.62f, 0.f);
			}
			// ── 车漆/车身：Paint 色 + P72 质感参数（金属/粗糙/自发光）；其它兜底槽：Paint 色略粗糙；仍失败则裸建 MID 只设 BaseColor ──
			else if (Key.Contains(TEXT("paint")) || Key.Contains(TEXT("body")))
			{
				MID = MakeParamMaterial(Paint, Finish.ParamMetallic, Finish.ParamRoughness, Finish.ParamEmissive);
				PaintMIDs.Add(MID);
			}
			else
			{
				MID = MakeParamMaterial(Paint, Finish.ParamMetallic, FMath::Clamp(Finish.ParamRoughness + 0.02f, 0.f, 1.f), Finish.ParamEmissive * 0.75f);
				PaintMIDs.Add(MID);
			}
			if (!MID)
			{
				MID = UMaterialInstanceDynamic::Create(Master, this);
				MID->SetVectorParameterValue(TEXT("BaseColor"), Paint);
			}
			BodyMesh->SetMaterial(I, MID);
		}
	}

	// --- P16: modular part assembly --------------------------------------------------------------------------
	// Each vehicle is authored part-by-part in Blender (SM_<Car>_Chassis / _Suspension / _Body / _FrontEnd /
	// _Cabin / _Deck / _RearEnd / _Accessory) and shares the car's world-space box-UV PBR atlas, so every part
	// component simply gets BodyPBR. The combined SM_<Car> mesh stays as the fallback when parts are missing.
	// ── P16：重建模块化零件前先销毁旧组件、清空列表、复位 bPartAssembled ──
	for (UStaticMeshComponent* OldPart : PartMeshes)
	{
		if (OldPart) OldPart->DestroyComponent();
	}
	PartMeshes.Reset();
	bPartAssembled = false;
	// QA A/B hook: FR_NO_PARTS=1 forces the single combined SM_<Car> mesh (skip modular assembly) so the frame cost of
	// the 8-part assembly can be measured against the legacy merged mesh.
	// ── QA A/B：环境变量 FR_NO_PARTS=1 时强制使用单个合并车身网格（跳过 8 件装配），用于测量分件装配相对旧合并网格的帧开销 ──
	if (CarKey.Len() > 0 && !bPackCar && !bBodyFallback && FPlatformMisc::GetEnvironmentVariable(TEXT("FR_NO_PARTS")).IsEmpty())
	{
		// ── 逐槽加载 SM_<Car>_<Slot> 网格：找到则新建组件挂到 BodyRoot、无碰撞、Movable、投影、套 BodyPBR（否则参数化车漆兜底），失败槽跳过 ──
		const int32 NumSlots = FuelParts::MeshSlotCount();
		for (int32 S = 0; S < NumSlots; ++S)
		{
			const TCHAR* SlotName = FuelParts::MeshSlotName(S);
			const FString PartName = FString::Printf(TEXT("SM_%s_%s"), *CarKey, SlotName);
			const FString PartPath = FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), *PartName, *PartName);
			UStaticMesh* PartSM = LoadObject<UStaticMesh>(nullptr, *PartPath);
			if (!PartSM) continue;
			UStaticMeshComponent* PC = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Part_%s"), SlotName));
			PC->SetStaticMesh(PartSM);
			PC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			PC->SetGenerateOverlapEvents(false);
			PC->SetMobility(EComponentMobility::Movable);
			// ── P77：分件只负责可见外观，不再各自投影（整车影子由下面的合并车身代理 BodyMesh 投）──
			PC->SetCastShadow(false);
			PC->AttachToComponent(BodyRoot, FAttachmentTransformRules::KeepRelativeTransform);
			PC->RegisterComponent();
			PC->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
			const TArray<FName> PSlots = PC->GetMaterialSlotNames();
			for (int32 I = 0; I < PSlots.Num(); ++I)
			{
				if (BodyPBR)
				{
					PC->SetMaterial(I, BodyPBR);
				}
				else
				{
					UMaterialInstanceDynamic* FallbackMID = MakeParamMaterial(Paint, 0.58f, 0.28f, 0.015f);
					if (FallbackMID) { PC->SetMaterial(I, FallbackMID); PaintMIDs.Add(FallbackMID); }
				}
			}
			PartMeshes.Add(PC);
		}
		// ── 至少装配成功 3 件才启用分件模式，否则销毁已建组件退回整车身 ──
		bPartAssembled = PartMeshes.Num() >= 3;
		if (!bPartAssembled)
		{
			for (UStaticMeshComponent* PC : PartMeshes) { if (PC) PC->DestroyComponent(); }
			PartMeshes.Reset();
		}
	}
	if (bPartAssembled)
	{
		// The modular assembly replaces the single combined mesh for color rendering, but P77 keeps the combined
		// SM_<Car> mesh in the scene as a shadow-only proxy (1 primitive per car instead of 8 Part_* primitives):
		// RenderInMainPass/DepthPass=false hides it from the color/depth view while it still feeds the VSM shadow pass.
		// ── P77：合并车身 SM_<Car> 不再清空：作为仅投影代理（主通道与深度预通道关闭，仅保留阴影通道），
		//    把每台车 8 个零件的投影合并成 1 个大投影体，彻底消除 VSM Non-Nanite Marking Job 队列溢出 ──
		BodyMesh->SetVisibility(true);
		BodyMesh->SetRenderInMainPass(false);
		BodyMesh->SetRenderInDepthPass(false);
	}
	else
	{
		BodyMesh->SetVisibility(true);
		BodyMesh->SetRenderInMainPass(true);
		BodyMesh->SetRenderInDepthPass(true);
	}
	// Accessory pack (FuelParts::AeroKit option 1 = lightweight): hide the removable roof kit / wing mesh.
	if (bPartAssembled)
	{
		const int32 AccIdx = FuelParts::AccessoryMeshSlot();
		if (PartMeshes.IsValidIndex(AccIdx) && PartMeshes[AccIdx])
		{
			PartMeshes[AccIdx]->SetVisibility(AeroPackOption <= 0);
		}
	}

	// ── 车轮网格：加载 Spec.WheelAsset，缺失回退引擎圆柱体；清空 WheelMIDs；有车轮键则加载 T_Wheel<Key>_BC/_N/_ORM 的 PBR MID ──
	UStaticMesh* WheelSM = LoadObject<UStaticMesh>(nullptr, *Spec.WheelAsset);
	if (!WheelSM) WheelSM = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	WheelMIDs.Reset();
	UMaterialInstanceDynamic* WheelPBR = nullptr;
	if (WheelKey.Len() > 0)
	{
		if (bPackCar)
		{
			const FString Base = FString::Printf(TEXT("/Game/FuelRace/Vehicles/Pack/%s/Textures/T_Pack%s"), *CarKey, *CarKey);
			auto PackObjW = [&Base](const TCHAR* Suffix) { const FString N = Base + Suffix; return N + TEXT(".") + FPaths::GetCleanFilename(N); };
			WheelPBR = BuildPBR(PackObjW(TEXT("_BC")), PackObjW(TEXT("_N")), PackObjW(TEXT("_ORM")), FString(),
				/*MetallicScale*/ 1.0f, /*MetallicAdd*/ 0.10f, /*RoughnessScale*/ 0.90f, /*RoughnessMin*/ 0.22f);
		}
		else
		{
			WheelPBR = BuildPBR(TexPath(FString::Printf(TEXT("T_Wheel%s_BC"), *WheelKey)),
				TexPath(FString::Printf(TEXT("T_Wheel%s_N"), *WheelKey)),
				TexPath(FString::Printf(TEXT("T_Wheel%s_ORM"), *WheelKey)), FString(),
				/*MetallicScale*/ 0.65f, /*MetallicAdd*/ 0.15f, /*RoughnessScale*/ 0.52f, /*RoughnessMin*/ 0.20f); // P85：轮毂改缎面铝合金（0.77 金属/0.31 粗糙），轮胎区 RoughKeep 仍保持 0 金属 + 0.86 粗糙
		}
	}
	for (int32 W = 0; W < 4; ++W)
	{
		if (!WheelMeshes.IsValidIndex(W)) continue;
		UStaticMeshComponent* WC = WheelMeshes[W];
		WC->SetStaticMesh(WheelSM);
		WC->EmptyOverrideMaterials();
		TArray<FName> WSlots = WC->GetMaterialSlotNames();
		if (WSlots.Num() == 0) WSlots.Add(TEXT("Rubber"));
		// ── 四轮循环：设置网格 → 清空覆盖材质 → 有 WheelPBR 则所有槽统一用它（四轮共享同一 MID），否则按槽名给参数材质：轮毂 Rim 色金属 0.92/粗糙 0.24、镀铬/轮心高金属、刹车盘/金属深灰、其余默认黑色橡胶 ──
		if (WheelPBR)
		{
			for (int32 I = 0; I < WSlots.Num(); ++I)
			{
				WC->SetMaterial(I, WheelPBR);
			}
			WheelMIDs.Add(WheelPBR);
			continue;
		}
		for (int32 I = 0; I < WSlots.Num(); ++I)
		{
			const FString Key = VehicleLocal::SlotKey(WSlots[I]);
			UMaterialInstanceDynamic* MID = nullptr;
			// ── 轮毂槽：Rim 色 ──
			if (Key.Contains(TEXT("rim")) || Key.Contains(TEXT("wheelpaint")))
			{
				MID = MakeParamMaterial(Rim, 0.92f, 0.24f, 0.f);
			}
			else if (Key.Contains(TEXT("chrome")) || Key.Contains(TEXT("hub")))
			{
				MID = MakeParamMaterial(FLinearColor(0.62f, 0.63f, 0.66f), 1.f, 0.17f, 0.f);
			}
			else if (Key.Contains(TEXT("brake")) || Key.Contains(TEXT("disc")) || Key.Contains(TEXT("metal")))
			{
				MID = MakeParamMaterial(FLinearColor(0.21f, 0.20f, 0.19f), 0.86f, 0.42f, 0.f);
			}
			else
			{
				MID = MakeParamMaterial(FLinearColor(0.015f, 0.016f, 0.018f), 0.f, 0.9f, 0.f);
			}
			WC->SetMaterial(I, MID);
			WheelMIDs.Add(MID);
		}
	}

	// Flames and headlights
	// ── 氮气火焰（两个）：按需创建蓝色强自发光 FlameMID（0.12,0.62,1.0，EmissiveStrength 26），摆在后轴前 0.42m、左右 ±0.34m、离地约 28cm，缩放 (0.52,0.14,0.14) ──
	if (FlameMeshes.Num() >= 2)
	{
		if (!FlameMID)
		{
			FlameMID = MakeParamMaterial(FLinearColor(0.12f, 0.62f, 1.0f), 0.f, 0.2f, 26.f);
		}
		for (int32 I = 0; I < 2; ++I)
		{
			FlameMeshes[I]->SetRelativeLocation(FVector((Spec.RearAxle - 0.42f) * 100.f, (I == 0 ? -0.34f : 0.34f) * 100.f, -Spec.RestLength * 100.f + 28.f));
			FlameMeshes[I]->SetRelativeScale3D(FVector(0.52f, 0.14f, 0.14f));
			if (FlameMID) FlameMeshes[I]->SetMaterial(0, FlameMID);
		}
	}
	// ── 前大灯位置：前轴前移 20cm、轮距半宽内收 18cm、高 10cm、下俯 7° ──
	const float FrontX = Spec.FrontAxle * 100.f + 20.f;
	const float SideY = Spec.TrackHalf * 100.f - 18.f;
	if (HeadlightL)
	{
		HeadlightL->SetRelativeLocationAndRotation(FVector(FrontX, -SideY, 10.f), FRotator(-7.f, 0.f, 0.f));
	}
	if (HeadlightR)
	{
		HeadlightR->SetRelativeLocationAndRotation(FVector(FrontX, SideY, 10.f), FRotator(-7.f, 0.f, 0.f));
	}

	// ── P49：后轮软体挡泥板（不改原车建模，程序化网格挂在 BodyRoot 后轮后方；几何/材质随车型重建）──
	BuildMudflaps();
	// P80：外观重建后新车漆/车轮 MID 的参数尚未写入，下一帧污渍节流更新会重新下发完整污渍值
	AppliedDirtDust = -1.f; AppliedDirtMud = -1.f; AppliedWaterStain = -1.f;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ConfigureVehicle
// 作用：配置车辆身份与初始状态：清空风阻加速度；夹紧车型/颜色/技能(0.75..1.08)/赛事序号；写 AI 与车手名；车损清零；
//   MaxBoost=规格氮气容量×(1+0.12×氮气升级等级) 并回满；ResetVehicleState → ApplyAppearance → UpdateHeadlights。
// ----------------------------------------------------------------------------
void AFuelVehicle::ConfigureVehicle(int32 InVehicleType, int32 InColorIndex, bool bInAI, const FString& InDriverName, float InSkill, int32 InEventIdx, int32 InFinish)
{
	WindAccelM = FVector::ZeroVector;
	VehicleType = FMath::Clamp(InVehicleType, 0, FFuelVehicles::Count() - 1);
	ColorIndex = FMath::Clamp(InColorIndex, 0, FFuelVehicles::Get(VehicleType).Colors.Num() - 1);
	FinishIndex = FuelPaint::ClampFinish(InFinish);
	bAIControlled = bInAI;
	DriverName = InDriverName;
	// ── 写入车手技能系数（夹 0.75..1.08，AI 难度）──
	Skill = FMath::Clamp(InSkill, 0.75f, 1.08f);
	Damage = 0.f;
	// P80：换车/开赛重置污渍（新外观从洁净车漆开始累积）
	DirtDust = 0.f; DirtMud = 0.f; WaterStain = 0.f; DirtAccum = 0.f; PrevDirtAirTime = 0.f;
	AppliedDirtDust = -1.f; AppliedDirtMud = -1.f; AppliedWaterStain = -1.f;
	EventIdx = FMath::Clamp(InEventIdx, 0, FFuelEvents::Count() - 1);
	MaxBoost = GetSpec().BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = MaxBoost;
	ResetVehicleState();
	ApplyAppearance();
	UpdateHeadlights();
}

// 函数：AFuelVehicle::SetUpgrades —— 设置引擎/轮胎/氮气升级等级（各夹 0..3），按氮气等级重算 MaxBoost 并把当前氮气夹到上限内 ──
void AFuelVehicle::SetUpgrades(int32 EngineLv, int32 TiresLv, int32 NitroLv)
{
	// ── 保存三级升级等级 0..3 ──
	UpgEngine = FMath::Clamp(EngineLv, 0, 3);
	UpgTires = FMath::Clamp(TiresLv, 0, 3);
	UpgNitro = FMath::Clamp(NitroLv, 0, 3);
	MaxBoost = GetSpec().BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = FMath::Min(BoostMeter, MaxBoost);
	if (bBoostLockedEmpty && BoostMeter >= 0.10f * MaxBoost - 1e-3f) bBoostLockedEmpty = false;
}

// 函数：ComputeStaticSagM（P85）—— 车辆静止在平地时四轮弹簧的平均静态压缩量（米）= mg / (4K)，夹在自由长的 55% 内 ──
float AFuelVehicle::ComputeStaticSagM() const
{
	const FVehicleSpec& Spec = GetSpec();
	const float K = FMath::Max(Spec.SpringK * Tuning.SpringRate, 1.f);
	const float Sag = (Spec.Mass * Tuning.MassScale * 9.81f) / (4.f * K);
	const float RestM = Spec.RestLength + Tuning.RideHeightCm * 0.01f;
	return FMath::Clamp(Sag, 0.f, RestM * 0.55f);
}

// ----------------------------------------------------------------------------
// 函数：ComputeBodyRootZCm（P85）—— 车身外壳相对 Actor 的视觉高度（cm）
//   展厅：-(Rest + RideHeight)，车轮与轮拱按建模原始姿态对齐（轮心在车身原点平面）。
//   行驶：补偿静态悬挂压缩（否则 Actor 随 CG 下沉 sag 而车身固定会整圈轮胎缩进轮拱/穿出翼子板），
//         叠加 TerrainProbeStaticLiftCm（静态最低探针保 4cm 离地余量，避免贴地钳制抢走轮胎载荷），
//         再叠加动态压缩超限抬升：任一接地轮比静态压缩再多缩进 5cm 以上时把整车上身抬起，
//         保证轮胎相对轮拱的视觉行程永不超过 5cm（硬落地/过坎也不穿出车体）。
// ----------------------------------------------------------------------------
float AFuelVehicle::ComputeBodyRootZCm() const
{
	const FVehicleSpec& Spec = GetSpec();
	const float RestM = Spec.RestLength + Tuning.RideHeightCm * 0.01f;
	if (bShowroom) return -RestM * 100.f;
	const float SagM = ComputeStaticSagM();
	float LiftM = SagM + TerrainProbeStaticLiftCm * 0.01f;
	const float StaticSuspM = RestM - SagM;
	const float AllowedExtraTuckM = 0.05f;
	float ExtraTuckM = 0.f;
	for (int32 I = 0; I < 4; ++I)
	{
		if (bWheelContact[I])
		{
			ExtraTuckM = FMath::Max(ExtraTuckM, (StaticSuspM - AllowedExtraTuckM) - WheelSusp[I]);
		}
	}
	LiftM += FMath::Max(0.f, ExtraTuckM);
	return -(RestM - LiftM) * 100.f;
}

// 函数：UpdateBodyHeight —— 按当前姿态刷新 BodyRoot 相对 Z（展厅/行驶两套视觉基准，见 ComputeBodyRootZCm）──
void AFuelVehicle::UpdateBodyHeight()
{
	const float Z = ComputeBodyRootZCm();
	// ── 设置 BodyRoot 高度（唯一驱动车身整体升降的入口）──
	if (BodyRoot) BodyRoot->SetRelativeLocation(FVector(0.f, 0.f, Z));
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::SetTuning（P16 手动车库调校）
// 作用：保存 FVehicleTuning → UpdateBodyHeight；若处于展厅或控制未启用（车辆静止展示），把未接地车轮的悬挂长度统一设为新的
//   有效弹簧自由长，保证静态姿态不塌/不悬空。
// ----------------------------------------------------------------------------
void AFuelVehicle::SetTuning(const FVehicleTuning& InTuning)
{
	Tuning = InTuning;
	UpdateBodyHeight();
	// keep the parked / showroom spring lengths consistent with the new rest length
	// ── 静止展示时同步四轮悬挂长度到新自由长（只改未接地的轮）──
	if (bShowroom || !bControlsEnabled)
	{
		const float Rest = EffRestLength();
		for (int32 I = 0; I < 4; ++I)
		{
			if (!bWheelContact[I]) WheelSusp[I] = Rest;
		}
	}
}

// 函数：AFuelVehicle::SetPartsConfig —— 夹紧空气动力套件选项（0..选项数-1）并立即显隐 Accessory 零件网格（分件装配时）──
void AFuelVehicle::SetPartsConfig(int32 InAeroOption)
{
	// ── 保存选项并同步部件显隐 ──
	AeroPackOption = FMath::Clamp(InAeroOption, 0, FMath::Max(0, FuelParts::OptionCount(FuelParts::AeroKit) - 1));
	if (bPartAssembled)
	{
		const int32 AccIdx = FuelParts::AccessoryMeshSlot();
		if (PartMeshes.IsValidIndex(AccIdx) && PartMeshes[AccIdx])
		{
			PartMeshes[AccIdx]->SetVisibility(AeroPackOption <= 0);
		}
	}
}
