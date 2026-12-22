#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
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
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"

namespace VehicleLocal
{
	const FVector2D AxleSigns[4] = { FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, -1), FVector2D(-1, 1) };

	// Rough-road pitch guard: (1) an active pitch damper while >= 2 wheels are planted (damps the suspension's
	// fore/aft rocking mode, the lateral twin of the anti-roll bar, without adding spring stiffness) and (2) an
	// airborne auto-level that gently aligns the chassis with the slope it is about to land on, so dune launches
	// and ridge jumps land flat instead of tail-first / nose-first. The QA pitch test can pass -NoPitchFix to
	// measure the unguarded behaviour as an A/B reference; normal play always keeps it enabled. Every gain can be
	// overridden from the command line so a tuning sweep does not need a rebuild:
	// -PitchK= -PitchC= -PitchDead= -PitchAirK= -PitchAirC= -PitchLoadG= -PitchCap= -PitchFilter=1
	struct FPitchFixParams
	{
		bool bEnabled = true;
		float GainK = 0.f;       // grounded attitude stiffness (rad/s^2 per unit excess sin(pitch)); 0 = pure damper
		float GainC = 10.f;      // grounded pitch-rate damping (1/s), halved on 2-wheel contact
		float DeadSin = 0.045f;  // attitude dead-zone in sin(pitch): ~2.6 degrees of free chassis pitch (GainK / AirK only)
		float MaxLoadG = 3.2f;   // per-wheel suspension bump-stop ceiling in g (3.2 = stock value)
		float RateCap = 0.f;     // hard cap on grounded pitch rate (rad/s); 0 disables
		float AirK = 16.f;       // airborne auto-level stiffness toward the landing slope (0 = leave the car free)
		float AirC = 4.f;        // airborne pitch-rate damping (1/s)
		bool bFilter = false;    // optional zero-phase terrain pre-filter (off: it unloaded wheels in dune dips)
	};
	const FPitchFixParams& PitchFix()
	{
		static FPitchFixParams P = []()
		{
			FPitchFixParams Q;
			const TCHAR* Cmd = FCommandLine::Get();
			Q.bEnabled = !FParse::Param(Cmd, TEXT("NoPitchFix"));
			FParse::Value(Cmd, TEXT("PitchK="), Q.GainK);
			FParse::Value(Cmd, TEXT("PitchC="), Q.GainC);
			FParse::Value(Cmd, TEXT("PitchDead="), Q.DeadSin);
			FParse::Value(Cmd, TEXT("PitchLoadG="), Q.MaxLoadG);
			FParse::Value(Cmd, TEXT("PitchCap="), Q.RateCap);
			FParse::Value(Cmd, TEXT("PitchAirK="), Q.AirK);
			FParse::Value(Cmd, TEXT("PitchAirC="), Q.AirC);
			int32 F = 0; FParse::Value(Cmd, TEXT("PitchFilter="), F); Q.bFilter = F != 0;
			return Q;
		}();
		return P;
	}
	bool bPitchFilterOn()
	{
		const FPitchFixParams& P = PitchFix();
		return P.bEnabled && P.bFilter;
	}

	FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		return S;
	}
}

AFuelVehicle::AFuelVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	RootScene->SetMobility(EComponentMobility::Movable);
	RootComponent = RootScene;

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(RootScene);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetGenerateOverlapEvents(false);
	BodyMesh->SetMobility(EComponentMobility::Movable);
	BodyMesh->SetCastShadow(true);
	BodyMesh->SetRelativeLocation(FVector(0.f, 0.f, -43.f));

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
	CameraComp->SetUsingAbsoluteLocation(true);
	CameraComp->SetUsingAbsoluteRotation(true);
	CameraComp->bUsePawnControlRotation = false;
	CameraComp->SetFieldOfView(74.f);

	HeadlightL = CreateDefaultSubobject<USpotLightComponent>(TEXT("HeadlightL"));
	HeadlightL->SetupAttachment(RootScene);
	HeadlightL->SetMobility(EComponentMobility::Movable);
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

	EngineAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineAudio"));
	EngineAudio->SetupAttachment(RootScene);
	EngineAudio->bAutoActivate = false;
	EngineAudio->bAllowSpatialization = false;
	EngineAudio->bIsUISound = false;

	WindAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("WindAudio"));
	WindAudio->SetupAttachment(RootScene);
	WindAudio->bAutoActivate = false;
	WindAudio->bAllowSpatialization = false;

	BoostAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("BoostAudio"));
	BoostAudio->SetupAttachment(RootScene);
	BoostAudio->bAutoActivate = false;
	BoostAudio->bAllowSpatialization = false;
}

const FVehicleSpec& AFuelVehicle::GetSpec() const
{
	return FFuelVehicles::Get(VehicleType);
}

void AFuelVehicle::BeginPlay()
{
	Super::BeginPlay();

	// Runtime boost flame meshes (simple stretched emissive lobes).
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
	UpdateHeadlights();
}

void AFuelVehicle::SetupAudio()
{
	USoundBase* Eng = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Engine.SFX_Engine"));
	USoundBase* Wnd = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Wind.SFX_Wind"));
	USoundBase* Bst = LoadObject<USoundBase>(nullptr, TEXT("/Game/FuelRace/Audio/SFX_Boost.SFX_Boost"));
	if (Eng) { EngineAudio->SetSound(Eng); }
	if (Wnd) { WindAudio->SetSound(Wnd); }
	if (Bst) { BoostAudio->SetSound(Bst); }
	bAudioReady = true;
}

UMaterialInstanceDynamic* AFuelVehicle::MakeParamMaterial(const FLinearColor& Color, float Metallic, float Roughness, float Emissive, FName ParamSet)
{
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	if (!Master) return nullptr;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, this);
	MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	MID->SetVectorParameterValue(TEXT("EmissiveColor"), Color);
	MID->SetScalarParameterValue(TEXT("EmissiveStrength"), Emissive);
	return MID;
}

void AFuelVehicle::ApplyAppearance()
{
	const FVehicleSpec& Spec = GetSpec();
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParam.M_FuelParam"));
	const FLinearColor Paint = Spec.Colors.IsValidIndex(ColorIndex) ? Spec.Colors[ColorIndex] : FLinearColor(1.f, 0.2f, 0.02f);
	const FLinearColor Accent(0.86f, 0.86f, 0.82f, 1.f);
	const FLinearColor Rim(0.46f + Paint.R * 0.25f, 0.46f + Paint.G * 0.25f, 0.48f + Paint.B * 0.2f, 1.f);

	UStaticMesh* BodySM = LoadObject<UStaticMesh>(nullptr, *Spec.BodyAsset);
	if (!BodySM) BodySM = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	BodyMesh->SetStaticMesh(BodySM);
	const bool bBodyFallback = (BodySM && BodySM->GetPathName().Contains(TEXT("/Engine/")));
	BodyMesh->SetRelativeLocation(FVector(0.f, 0.f, -Spec.RestLength * 100.f));
	BodyMesh->SetRelativeScale3D(bBodyFallback ? FVector(4.4f, 1.9f, 1.0f) : FVector(1.f));
	if (bBodyFallback)
	{
		BodyMesh->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
	}

	BodyMesh->EmptyOverrideMaterials();
	PaintMIDs.Reset();

	// --- PBR texture path: baked BaseColor / Normal / ORM / Emissive atlases (text & livery painted in texture) ---
	UMaterialInterface* PBRMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelVehiclePBR.M_FuelVehiclePBR"));
	auto TexPath = [](const FString& TexName) { return FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *TexName, *TexName); };
	auto BuildPBR = [&](const FString& BCPath, const FString& NPath, const FString& ORMPath, const FString& EPath) -> UMaterialInstanceDynamic*
	{
		if (!PBRMaster) return nullptr;
		UTexture2D* TBC = LoadObject<UTexture2D>(nullptr, *BCPath);
		UTexture2D* TN = LoadObject<UTexture2D>(nullptr, *NPath);
		UTexture2D* TORM = LoadObject<UTexture2D>(nullptr, *ORMPath);
		if (!TBC || !TN || !TORM) return nullptr;
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(PBRMaster, this);
		MID->SetTextureParameterValue(TEXT("BaseColorTex"), TBC);
		MID->SetTextureParameterValue(TEXT("NormalTex"), TN);
		MID->SetTextureParameterValue(TEXT("ORMTex"), TORM);
		UTexture2D* TE = EPath.IsEmpty() ? nullptr : LoadObject<UTexture2D>(nullptr, *EPath);
		if (TE) MID->SetTextureParameterValue(TEXT("EmissiveTex"), TE);
		MID->SetScalarParameterValue(TEXT("EmissiveStrength"), TE ? 6.0f : 0.0f);
		return MID;
	};
	FString CarKey;
	if (Spec.BodyAsset.Contains(TEXT("DuneReaper"))) CarKey = TEXT("DuneReaper");
	else if (Spec.BodyAsset.Contains(TEXT("RidgeBreaker"))) CarKey = TEXT("RidgeBreaker");
	else if (Spec.BodyAsset.Contains(TEXT("SandViper"))) CarKey = TEXT("SandViper");
	FString WheelKey;
	if (Spec.WheelAsset.Contains(TEXT("Wheel_Dune"))) WheelKey = TEXT("Dune");
	else if (Spec.WheelAsset.Contains(TEXT("Wheel_Ridge"))) WheelKey = TEXT("Ridge");
	else if (Spec.WheelAsset.Contains(TEXT("Wheel_Viper"))) WheelKey = TEXT("Viper");

	const int32 LiveryIdx = FMath::Clamp(ColorIndex, 0, 3);
	UMaterialInstanceDynamic* BodyPBR = nullptr;
	if (CarKey.Len() > 0)
	{
		const FString BCName = FString::Printf(TEXT("T_Car%s_BC_%d"), *CarKey, LiveryIdx);
		BodyPBR = BuildPBR(TexPath(BCName),
			TexPath(FString::Printf(TEXT("T_Car%s_N"), *CarKey)),
			TexPath(FString::Printf(TEXT("T_Car%s_ORM"), *CarKey)),
			TexPath(FString::Printf(TEXT("T_Car%s_E"), *CarKey)));
	}

	TArray<FName> Slots = BodyMesh->GetMaterialSlotNames();
	if (BodyPBR)
	{
		for (int32 I = 0; I < Slots.Num(); ++I)
		{
			BodyMesh->SetMaterial(I, BodyPBR);
		}
		PaintMIDs.Add(BodyPBR);
	}
	else if (Slots.Num() == 0)
	{
		UMaterialInstanceDynamic* MID = MakeParamMaterial(Paint, 0.62f, 0.3f, 0.f);
		BodyMesh->SetMaterial(0, MID);
		PaintMIDs.Add(MID);
	}
	else
	{
		for (int32 I = 0; I < Slots.Num(); ++I)
		{
			const FString Key = VehicleLocal::SlotKey(Slots[I]);
			UMaterialInstanceDynamic* MID = nullptr;
			if (Key.Contains(TEXT("glass")) || Key.Contains(TEXT("window")) || Key.Contains(TEXT("visor")))
			{
				MID = MakeParamMaterial(FLinearColor(0.012f, 0.028f, 0.052f), 0.86f, 0.07f, 0.f);
			}
			else if (Key.Contains(TEXT("headlight")) || Key.Contains(TEXT("lightwhite")) || Key.Contains(TEXT("lampwhite")))
			{
				MID = MakeParamMaterial(FLinearColor(1.f, 0.93f, 0.78f), 0.05f, 0.18f, 9.f);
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
			else if (Key.Contains(TEXT("paint")) || Key.Contains(TEXT("body")))
			{
				MID = MakeParamMaterial(Paint, 0.58f, 0.26f, 0.02f);
				PaintMIDs.Add(MID);
			}
			else
			{
				MID = MakeParamMaterial(Paint, 0.58f, 0.28f, 0.015f);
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

	UStaticMesh* WheelSM = LoadObject<UStaticMesh>(nullptr, *Spec.WheelAsset);
	if (!WheelSM) WheelSM = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	WheelMIDs.Reset();
	UMaterialInstanceDynamic* WheelPBR = nullptr;
	if (WheelKey.Len() > 0)
	{
		WheelPBR = BuildPBR(TexPath(FString::Printf(TEXT("T_Wheel%s_BC"), *WheelKey)),
			TexPath(FString::Printf(TEXT("T_Wheel%s_N"), *WheelKey)),
			TexPath(FString::Printf(TEXT("T_Wheel%s_ORM"), *WheelKey)), FString());
	}
	for (int32 W = 0; W < 4; ++W)
	{
		if (!WheelMeshes.IsValidIndex(W)) continue;
		UStaticMeshComponent* WC = WheelMeshes[W];
		WC->SetStaticMesh(WheelSM);
		WC->EmptyOverrideMaterials();
		TArray<FName> WSlots = WC->GetMaterialSlotNames();
		if (WSlots.Num() == 0) WSlots.Add(TEXT("Rubber"));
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
}

void AFuelVehicle::ConfigureVehicle(int32 InVehicleType, int32 InColorIndex, bool bInAI, const FString& InDriverName, float InSkill, int32 InEventIdx)
{
	WindAccelM = FVector::ZeroVector;
	VehicleType = FMath::Clamp(InVehicleType, 0, FFuelVehicles::Count() - 1);
	ColorIndex = FMath::Clamp(InColorIndex, 0, FFuelVehicles::Get(VehicleType).Colors.Num() - 1);
	bAIControlled = bInAI;
	DriverName = InDriverName;
	Skill = FMath::Clamp(InSkill, 0.75f, 1.08f);
	Damage = 0.f;
	EventIdx = FMath::Clamp(InEventIdx, 0, FFuelEvents::Count() - 1);
	MaxBoost = GetSpec().BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = MaxBoost;
	ResetVehicleState();
	ApplyAppearance();
	UpdateHeadlights();
}

void AFuelVehicle::SetUpgrades(int32 EngineLv, int32 TiresLv, int32 NitroLv)
{
	UpgEngine = FMath::Clamp(EngineLv, 0, 3);
	UpgTires = FMath::Clamp(TiresLv, 0, 3);
	UpgNitro = FMath::Clamp(NitroLv, 0, 3);
	MaxBoost = GetSpec().BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = FMath::Min(BoostMeter, MaxBoost);
}

void AFuelVehicle::ApplyExternalPush(const FVector& DirXY, float SpeedMps, float YawKick)
{
	FVector D(DirXY.X, DirXY.Y, 0.f);
	if (!D.Normalize()) return;
	VelM += D * SpeedMps;
	VelM.Z += FMath::Abs(SpeedMps) * 0.08f;
	OmegaW.Z += YawKick;
	CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(FMath::Abs(SpeedMps) / 9.f, 0.15f, 0.35f));
}

void AFuelVehicle::ApplyContactSeparate(const FVector& OffsetM)
{
	PosM.X += OffsetM.X;
	PosM.Y += OffsetM.Y;
}

void AFuelVehicle::ResetVehicleState()
{
	VelM = FVector::ZeroVector;
	OmegaW = FVector::ZeroVector;
	InThrottle = InBrake = InSteer = 0.f;
	SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
	bInHandbrake = false;
	bInBoost = false;
	bBoosting = false;
	FlipTimer = StuckTimer = WrongWayTimer = AirborneTimer = IdleTime = 0.f;
	AirTime = 0.f;
	LastLanding = 0.f;
	NumGrounded = 0;
	SpeedKmh = ForwardSpeed = EngineRPM = 0.f;
	SlipAmount = 0.f;
	bHasCamState = false;
	const FVehicleSpec& Spec = GetSpec();
	MaxBoost = Spec.BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = MaxBoost;
	for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = Spec.RestLength; WheelSpin[I] = 0.f; bWheelContact[I] = false; WheelLoad[I] = 0.f; bWheelGroundValid[I] = false; WheelGroundFiltered[I] = 0.f; }
}

void AFuelVehicle::PlaceOnGround(float Xcm, float Ycm, const FVector& ForwardXY, bool bSnapCamNow)
{
	const FVehicleSpec& Spec = GetSpec();
	FVector F2D(ForwardXY.X, ForwardXY.Y, 0.f);
	if (!F2D.Normalize()) F2D = FVector::ForwardVector;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F2D.Y, F2D.X));
	RotQ = FRotator(0.f, Yaw, 0.f).Quaternion();
	const float GZ = FFuelTerrain::HeightCm(Xcm, Ycm) * 0.01f;
	PosM = FVector(Xcm * 0.01f, Ycm * 0.01f, GZ + Spec.RestLength + Spec.WheelRadius + 0.04f);
	VelM = FVector::ZeroVector;
	OmegaW = FVector::ZeroVector;
	FlipTimer = 0.f;
	StuckTimer = 0.f;
	WrongWayTimer = 0.f;
	AirborneTimer = 0.f;
	for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = Spec.RestLength; bWheelContact[I] = false; bWheelGroundValid[I] = false; WheelGroundFiltered[I] = 0.f; }
	ResetQaStats();
	SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
	if (bSnapCamNow) bHasCamState = false;
}

void AFuelVehicle::PlaceAtWorld(const FVector& GroundPosCm, const FVector& ForwardXY, bool bSnapCamNow)
{
	PlaceOnGround(GroundPosCm.X, GroundPosCm.Y, ForwardXY, bSnapCamNow);
}

void AFuelVehicle::RecoverToTrack(bool bBehind)
{
	const int32 Evt = FMath::Clamp(EventIdx, 0, FFuelEvents::Count() - 1);
	const FTrackData& T = FFuelTracks::Get(Evt);
	const int32 N = T.Samples.Num();
	if (N == 0) return;
	int32 Idx = FFuelTracks::NearestSampleIndex(Evt, FVector(PosM.X * 100.f, PosM.Y * 100.f, 0.f));
	// Open rally routes are a chain, not a loop: clamp instead of wrapping back to the start grid.
	Idx = FFuelTracks::IsOpen(Evt) ? FMath::Clamp(Idx + (bBehind ? -3 : 2), 0, N - 1) : (Idx + (bBehind ? -3 : 2) + N) % N;
	const FVector& P = T.Samples[Idx];
	const FVector& Dir = T.SampleDirs[Idx];
	PlaceOnGround(P.X, P.Y, Dir, true);
	AirTime = 0.f;
	bHasCamState = false;
}

void AFuelVehicle::SetControlsEnabled(bool bEnabled)
{
	bControlsEnabled = bEnabled;
	if (!bEnabled)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = true;
		bBoosting = false;
	}
}

void AFuelVehicle::SetAIControlled(bool bAI)
{
	bAIControlled = bAI;
}

void AFuelVehicle::SetFrozen(bool bInFrozen)
{
	bFrozen = bInFrozen;
	if (bFrozen)
	{
		VelM = FVector::ZeroVector;
		OmegaW = FVector::ZeroVector;
		InThrottle = InBrake = InSteer = 0.f;
		bInBoost = false;
		bInHandbrake = true;
		bBoosting = false;
	}
}

void AFuelVehicle::SetShowroomMode(bool bInShowroom, bool bInGarageOrbit)
{
	bShowroom = bInShowroom;
	bGarageOrbit = bInGarageOrbit;
	bFrozen = bInShowroom;
	if (bInShowroom)
	{
		ShowroomTime = 0.f;
		VelM = FVector::ZeroVector;
		OmegaW = FVector::ZeroVector;
		bHasCamState = false;
		bBoosting = false;
		InThrottle = InBrake = InSteer = 0.f;
		const FVehicleSpec& Spec = GetSpec();
		for (int32 I = 0; I < 4; ++I) WheelSusp[I] = Spec.RestLength;
	}
}

void AFuelVehicle::CycleCamera()
{
	CameraMode = (CameraMode + 1) % 3;
	bHasCamState = false;
}

void AFuelVehicle::SetTargetControl(int32 InControlIdx)
{
	TargetControlIdx = InControlIdx;
}

void AFuelVehicle::OnBoostPickup(float Amount)
{
	BoostMeter = FMath::Clamp(BoostMeter + Amount, 0.f, MaxBoost);
}

void AFuelVehicle::SetScriptedInput(float InTh, float InBr, float InSt, bool bInHb, bool bInBst)
{
	bScriptedDrive = true;
	ScriptTh = FMath::Clamp(InTh, 0.f, 1.f);
	ScriptBr = FMath::Clamp(InBr, 0.f, 1.f);
	ScriptSt = FMath::Clamp(InSt, -1.f, 1.f);
	bScriptHb = bInHb;
	bScriptBst = bInBst;
}

void AFuelVehicle::ResetQaStats()
{
	QaPitchPeakDeg = 0.f;
	QaPitchSumDeg = 0.f;
	QaPitchTime = 0.f;
	QaPitchRatePeak = 0.f;
	QaAirTimePeak = 0.f;
	QaStaticHits = 0;
	QaKnockHits = 0;
	QaMaxImpactMps = 0.f;
	QaTopSpeedMps = 0.f;
	QaMaxBodyPenCm = 0.f;
}

FVector AFuelVehicle::GetForward2D() const
{
	FVector F = RotQ.GetForwardVector();
	F.Z = 0.f;
	return F.Normalize() ? F : FVector::ForwardVector;
}

FVector AFuelVehicle::GetRight2D() const
{
	FVector R = RotQ.GetRightVector();
	R.Z = 0.f;
	return R.Normalize() ? R : FVector::RightVector;
}

FVector AFuelVehicle::GetWheelContactWorld(int32 Index) const
{
	return (Index >= 0 && Index < 4) ? WheelContactWorld[Index] : PosM * 100.f;
}

FVector AFuelVehicle::GetWheelWorldLocation(int32 Index) const
{
	if (WheelMeshes.IsValidIndex(Index) && WheelMeshes[Index]) return WheelMeshes[Index]->GetComponentLocation();
	return PosM * 100.f;
}

void AFuelVehicle::SetPadInput(float InPadThrottle, float InPadBrake, float InPadSteer, bool bInPadHandbrake, bool bInPadBoost)
{
	PadThrottle = FMath::Clamp(InPadThrottle, 0.f, 1.f);
	PadBrake = FMath::Clamp(InPadBrake, 0.f, 1.f);
	PadSteer = FMath::Clamp(InPadSteer, -1.f, 1.f);
	bPadHandbrake = bInPadHandbrake;
	bPadBoost = bInPadBoost;
}

void AFuelVehicle::ReadPlayerInput(float Dt)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !bControlsEnabled || bFrozen)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = true;
		return;
	}
	if (bScriptedDrive)
	{
		// QA scripted drive (AutoMode 6 / 7): deterministic throttle / brake / steer regardless of input devices.
		InThrottle = ScriptTh; InBrake = ScriptBr; InSteer = ScriptSt; bInHandbrake = bScriptHb; bInBoost = bScriptBst;
		return;
	}
	auto Down = [PC](const FKey& Key) { return PC->IsInputKeyDown(Key); };
	const float KeyThrottle = (Down(EKeys::W) || Down(EKeys::Up)) ? 1.f : 0.f;
	const float KeyBrake = (Down(EKeys::S) || Down(EKeys::Down)) ? 1.f : 0.f;
	const float KeySteer = ((Down(EKeys::D) || Down(EKeys::Right)) ? 1.f : 0.f) - ((Down(EKeys::A) || Down(EKeys::Left)) ? 1.f : 0.f);
	// Keyboard is digital, the pad is analog: take whichever source is asking for more.
	InThrottle = FMath::Clamp(FMath::Max(KeyThrottle, PadThrottle), 0.f, 1.f);
	InBrake = FMath::Clamp(FMath::Max(KeyBrake, PadBrake), 0.f, 1.f);
	InSteer = FMath::Abs(PadSteer) > 0.001f ? PadSteer : KeySteer;
	bInHandbrake = Down(EKeys::SpaceBar) || bPadHandbrake;
	bInBoost = Down(EKeys::LeftShift) || Down(EKeys::RightShift) || bPadBoost;
}

void AFuelVehicle::UpdateAIInput(float Dt)
{
	if (!bControlsEnabled || bFrozen || bRaceFinished)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = false;
		return;
	}
	const FTrackData& T = FFuelTracks::Get(EventIdx);
	const int32 N = T.Samples.Num();
	if (N == 0) return;
	const int32 Idx = FFuelTracks::NearestSampleIndex(EventIdx, FVector(PosM.X * 100.f, PosM.Y * 100.f, 0.f));
	const float Speed = VelM.Size();
	const int32 Look = 4 + FMath::Clamp(FMath::FloorToInt(Speed / 16.f), 0, 4);
	const FVector& Aim = FFuelTracks::IsOpen(EventIdx) ? T.Samples[FMath::Clamp(Idx + Look, 0, N - 1)] : T.Samples[(Idx + Look) % N];
	const FVector To(Aim.X * 0.01f - PosM.X, Aim.Y * 0.01f - PosM.Y, 0.f);
	const float Dist = To.Size();
	const FVector ToN = Dist > 0.01f ? To / Dist : GetForward2D();
	const FVector Fwd = GetForward2D();
	const float Delta = FMath::Atan2(Fwd.X * ToN.Y - Fwd.Y * ToN.X, Fwd.X * ToN.X + Fwd.Y * ToN.Y);
	const float AbsA = FMath::Abs(Delta);
	InSteer = FMath::Clamp(Delta / 0.55f, -1.f, 1.f);
	float Th = 1.f - FMath::SmoothStep(0.22f, 1.15f, AbsA) * 0.72f;
	if (AbsA > 0.95f && Speed > 16.f) Th = 0.15f;
	if (bAutoPilot && !bAIControlled)
	{
		// Demo / QA driver: ease off earlier when entering fast corners so the capture car stays planted.
		const float CornerEase = FMath::Clamp((AbsA - 0.16f) / 0.40f, 0.f, 1.f);
		Th *= FMath::Lerp(1.f, 0.62f, CornerEase);
		// ...but never lift so far that the car stalls on the steep mountain switchbacks (SS7).
		if (Speed < 11.f) Th = FMath::Max(Th, 0.95f);
	}
	Th *= FMath::Lerp(0.90f, 1.0f, FMath::Clamp((Skill - 0.85f) / 0.15f, 0.f, 1.f));
	InThrottle = FMath::Clamp(Th, 0.f, 1.f);
	InBrake = (AbsA > 0.72f && Speed > 25.f) ? 0.55f : 0.f;
	bInHandbrake = false;
	const float Phase = FMath::Fmod(FMath::Max(0.f, GetWorld()->GetTimeSeconds() * 0.16f + GetUniqueID() * 0.37f), 1.f);
	bInBoost = (AbsA < 0.14f && Speed > 14.f && Speed < GetSpec().TopSpeed * 0.85f * Skill && BoostMeter > 16.f && Phase < 0.55f);
}

void AFuelVehicle::SimulateStep(float Dt)
{
	const FVehicleSpec& Spec = GetSpec();
	const FVector BodyFwd = RotQ.GetForwardVector();
	const FVector BodyRight = RotQ.GetRightVector();

	FVector ForceSum(0.f, 0.f, -9.81f * Spec.Mass);
	FVector TorqueSum = FVector::ZeroVector;

	FVector Fwd2D(BodyFwd.X, BodyFwd.Y, 0.f);
	if (!Fwd2D.Normalize()) Fwd2D = FVector::ForwardVector;
	const float SpeedAlong = FVector::DotProduct(VelM, Fwd2D);

	const float SpeedAbs = FMath::Abs(SpeedAlong);
	const float SteerMaxRad = FMath::DegreesToRadians(FMath::Lerp(34.f, 7.5f, FMath::Pow(FMath::Clamp(SpeedAbs / (Spec.TopSpeed * 0.9f), 0.f, 1.f), 0.7f))) * Spec.Handling;
	SteerAngleRad = SteerSmoothed * SteerMaxRad * (NumGrounded > 0 ? 1.f : 0.45f);

	// Throttle / brake / reverse arbitration
	float DriveCmd = 0.f;
	float BrakeCmd = 0.f;
	const float Th = bControlsEnabled ? ThrottleSmoothed : 0.f;
	const float Br = bControlsEnabled ? BrakeSmoothed : 1.f;
	if (Th > 0.01f)
	{
		if (SpeedAlong < -1.0f) BrakeCmd = 1.f;
		else DriveCmd = Th;
	}
	if (Br > 0.01f)
	{
		if (SpeedAlong > 1.0f) BrakeCmd = FMath::Max(BrakeCmd, Br);
		else if (Th < 0.05f) DriveCmd = -0.55f * Br;
	}
	if (!bControlsEnabled)
	{
		BrakeCmd = 1.f;
		DriveCmd = 0.f;
	}

	const float AISpeedScale = bAIControlled ? FMath::Lerp(0.90f, 1.0f, FMath::Clamp((Skill - 0.85f) / 0.15f, 0.f, 1.f)) : 1.f;
	const float TopSpeed = Spec.TopSpeed * AISpeedScale * (bBoosting ? 1.10f : 1.f);
	float DriveAccel = 0.f;
	if (DriveCmd > 0.f)
	{
		const float Ratio = FMath::Clamp(SpeedAlong / FMath::Max(TopSpeed, 1.f), 0.f, 1.35f);
		const float Envelope = 1.f - Ratio * Ratio;
		InSteer = FMath::Clamp(InSteer * TunedSens, -1.f, 1.f);
		// Drive assist: gently tames full-lock steering at speed for keyboard players (off = raw steering).
		if (bAssist && InThrottle > 0.1f)
		{
			const float Sp = FMath::Clamp(VelM.Size() / 50.f, 0.f, 1.f);
			InSteer *= FMath::Lerp(1.f, 0.78f, Sp);
		}
		const float Eng = Spec.EngineAccel * (bAIControlled ? FMath::Lerp(0.86f, 1.0f, Skill) : (1.f + 0.06f * UpgEngine) * (1.f - 0.22f * Damage)) + (bBoosting ? Spec.BoostAccel * (bAIControlled ? 1.f : 1.f + 0.14f * UpgNitro) : 0.f);
		DriveAccel = Eng * Envelope * DriveCmd;
	}
	else if (DriveCmd < 0.f)
	{
		const float RevRatio = FMath::Clamp(-SpeedAlong / (Spec.TopSpeed * 0.40f), 0.f, 1.25f);
		DriveAccel = -Spec.EngineAccel * 0.60f * (1.f - RevRatio * RevRatio) * (-DriveCmd) * 2.f;
	}

	const float PosXcm = PosM.X * 100.f;
	const float PosYcm = PosM.Y * 100.f;
	const float TerrainGrip = FFuelTerrain::GripAt(PosXcm, PosYcm) * Spec.Grip * (bAIControlled ? 1.f : (1.f + 0.05f * UpgTires) * (bAssist ? 1.05f : 1.f));
	float WeatherGrip = 1.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		WeatherGrip = GM->GetWeatherGrip();
	}
	const float SurfaceMu = TerrainGrip * WeatherGrip;
	const float Mu = 1.17f * SurfaceMu;

	int32 Grounded = 0;
	for (int32 I = 0; I < 4; ++I)
	{
		const bool bFront = I < 2;
		const float SideSign = VehicleLocal::AxleSigns[I].Y;
		const float AxleX = bFront ? Spec.FrontAxle : Spec.RearAxle;
		const FVector AnchorLocalM(AxleX, SideSign * Spec.TrackHalf, 0.f);
		const FVector AnchorW = PosM + RotQ.RotateVector(AnchorLocalM);
		float GroundZ = FFuelTerrain::HeightCm(AnchorW.X * 100.f, AnchorW.Y * 100.f) * 0.01f;
		const FVector GN = FFuelTerrain::NormalAt(AnchorW.X * 100.f, AnchorW.Y * 100.f);
		if (VehicleLocal::bPitchFilterOn())
		{
			// Optional (off by default): wide zero-phase terrain average; kept only for A/B tuning experiments.
			const FVector2D Vel2D(VelM.X, VelM.Y);
			const float Speed2D = Vel2D.Size();
			if (Speed2D > 2.5f)
			{
				const FVector2D Dir = Vel2D / Speed2D;
				const float L = FMath::Clamp(Speed2D * 0.028f, 0.25f, 1.5f);
				const float Hf = FFuelTerrain::HeightCm((AnchorW.X + Dir.X * L) * 100.f, (AnchorW.Y + Dir.Y * L) * 100.f) * 0.01f;
				const float Hb = FFuelTerrain::HeightCm((AnchorW.X - Dir.X * L) * 100.f, (AnchorW.Y - Dir.Y * L) * 100.f) * 0.01f;
				const float AvgZ = GroundZ * 0.5f + (Hf + Hb) * 0.25f;
				const float Residual = FMath::Clamp(AvgZ - GroundZ, -0.22f, 0.30f);
				if (!bWheelGroundValid[I]) { WheelGroundFiltered[I] = Residual; bWheelGroundValid[I] = true; }
				else WheelGroundFiltered[I] += (Residual - WheelGroundFiltered[I]) * (1.f - FMath::Exp(-Dt * 26.f));
				GroundZ += WheelGroundFiltered[I];
			}
			else
			{
				bWheelGroundValid[I] = false;
				WheelGroundFiltered[I] = 0.f;
			}
		}

		const float RawSuspLen = AnchorW.Z - GroundZ - Spec.WheelRadius;
		const float Compression = Spec.RestLength - RawSuspLen;
		const bool bContact = Compression > 0.f && (AnchorW.Z - GroundZ) < (Spec.RestLength + Spec.WheelRadius) && AnchorW.Z > GroundZ - 0.25f;
		bWheelContact[I] = bContact;
		WheelSusp[I] = FMath::Clamp(RawSuspLen, 0.06f, Spec.RestLength + 0.14f);
		WheelContactWorld[I] = FVector(AnchorW.X, AnchorW.Y, GroundZ) * 100.f;

		if (!bContact)
		{
			WheelLoad[I] = 0.f;
			continue;
		}

		++Grounded;
		const FVector ContactW(AnchorW.X, AnchorW.Y, GroundZ);
		const FVector R = ContactW - PosM;
		const FVector PointVel = VelM + FVector::CrossProduct(OmegaW, R);

		// Suspension spring/damper along the contact normal.
		const float SuspVel = FVector::DotProduct(PointVel, GN);
		const float CompClamped = FMath::Min(Compression, Spec.RestLength + 0.12f);
		float Fz = Spec.SpringK * CompClamped - Spec.SpringC * SuspVel;
		// Per-wheel load ceiling: a single crest bump can no longer launch the nose with an unlimited spring spike.
		const float LoadCapG = VehicleLocal::PitchFix().bEnabled ? VehicleLocal::PitchFix().MaxLoadG : 3.2f;
		const float MaxWheelLoad = Spec.Mass * 9.81f * LoadCapG;
		Fz = FMath::Clamp(Fz, 0.f, MaxWheelLoad);
		WheelLoad[I] = Fz;

		FVector WF = FVector::VectorPlaneProject(BodyFwd, GN).GetSafeNormal();
		if (WF.IsNearlyZero()) WF = BodyFwd;
		FVector WR = FVector::CrossProduct(GN, WF).GetSafeNormal();
		const float A = bFront ? SteerAngleRad : 0.f;
		const float CosA = FMath::Cos(A);
		const float SinA = FMath::Sin(A);
		const FVector WF2 = (WF * CosA + WR * SinA).GetSafeNormal();
		const FVector WR2 = (WR * CosA - WF * SinA).GetSafeNormal();
		const float VLong = FVector::DotProduct(PointVel, WF2);
		const float VLat = FVector::DotProduct(PointVel, WR2);

		const bool bHandbrake = bInHandbrake && bControlsEnabled;
		float MuWheel = Mu;
		if (!bFront && bHandbrake) MuWheel *= 0.40f;
		const float MaxLat = MuWheel * Fz;
		const float LatStiff = Spec.Mass * 5.8f;
		const float FLat = FMath::Clamp(-VLat * LatStiff, -MaxLat, MaxLat);

		float FLong = 0.f;
		if (DriveCmd > 0.f)
		{
			const float Bias = bFront ? 0.24f : 0.26f;
			if (!(bHandbrake && !bFront)) FLong += DriveAccel * Spec.Mass * Bias;
		}
		else if (DriveCmd < 0.f)
		{
			const float Bias = bFront ? 0.24f : 0.26f;
			if (!(bHandbrake && !bFront)) FLong += DriveAccel * Spec.Mass * Bias;
		}

		if (BrakeCmd > 0.f)
		{
			const float Bias = bFront ? 0.30f : 0.20f;
			const float StopForce = FMath::Abs(VLong) * Spec.Mass * 0.25f / FMath::Max(Dt, 1e-4f);
			const float FBrake = FMath::Min(26.f * Spec.Mass * Bias * BrakeCmd, StopForce + 8.f);
			FLong -= FMath::Sign(VLong) * FBrake;
		}
		if (bHandbrake && !bFront)
		{
			const float StopForce = FMath::Abs(VLong) * Spec.Mass * 0.25f / FMath::Max(Dt, 1e-4f);
			const float FHand = FMath::Min(FMath::Abs(VLong) * Spec.Mass * 0.18f / FMath::Max(Dt, 1e-4f), StopForce + 8.f);
			FLong -= FMath::Sign(VLong) * FHand;
		}

		// Rolling resistance keeps a stationary car planted and bleeds a little off-road speed.
		const float RollCap = Spec.Mass * 0.25f * FMath::Abs(VLong) / FMath::Max(Dt, 1e-4f);
		FLong -= FMath::Sign(VLong) * FMath::Min(RollCap, 0.016f * Fz + 15.f);

		const FVector WheelForce = GN * Fz + WR2 * FLat + WF2 * FLong;
		ForceSum += WheelForce;
		TorqueSum += FVector::CrossProduct(R, WheelForce);
	}
	NumGrounded = Grounded;

	// Anti-roll stabiliser: a soft restoring torque while at least two wheels are planted, so a
	// high-speed slide leans hard without tripping the chassis over onto its side.
	if (Grounded >= 2)
	{
		const FVector GN0 = FFuelTerrain::NormalAt(PosXcm, PosYcm);
		const FVector RightW = RotQ.GetRightVector();
		const float SinRoll = FVector::DotProduct(RightW, GN0); // >0: right side dipped below the ground plane
		const float RollExcess = FMath::Sign(SinRoll) * FMath::Max(0.f, FMath::Abs(SinRoll) - 0.055f);
		const float RollRate = FVector::DotProduct(OmegaW, Fwd2D);
		const float RollK = Spec.RollInertia * 60.f;
		const float RollC = Spec.RollInertia * (Grounded >= 3 ? 7.5f : 3.5f);
		TorqueSum += Fwd2D * (-RollExcess * RollK - RollRate * RollC);
	}

	// Pitch stabiliser (rough-road wheelie / nose-dive guard): the lateral-axis twin of the anti-roll bar.
	// While at least two wheels are planted it pulls the chassis back parallel to the terrain plane under the car
	// with strong damping, so gravel chatter, wadi rocks and sharp crests cannot throw the nose skywards or dig it
	// into the ground. Airborne cars (dune launches, jumps) keep their full pitch freedom.
	if (VehicleLocal::PitchFix().bEnabled)
	{
		const VehicleLocal::FPitchFixParams& PF = VehicleLocal::PitchFix();
		const FVector RightAxis = RotQ.GetRightVector();
		const float PitchRate = FVector::DotProduct(OmegaW, RightAxis);
		if (Grounded >= 2)
		{
			// Grounded: active pitch damper (pure damping of the suspension's fore/aft rocking mode, no extra
			// stiffness that would fight the springs) + optional dead-zoned attitude spring if GainK > 0.
			// Sign convention: a positive rotation about the right axis (+Y) tilts the nose DOWN, so SinPitch > 0
			// (nose up relative to the ground plane) needs a positive restoring torque; a nose-up pitch rate is
			// negative about the right axis and must be opposed by a positive damping torque.
			const float DampC = Spec.PitchInertia * PF.GainC * (Grounded >= 3 ? 1.f : 0.5f);
			float TorqueP = -PitchRate * DampC;
			if (PF.GainK > 0.f)
			{
				const FVector GN0 = FFuelTerrain::NormalAt(PosXcm, PosYcm);
				const float SinPitch = FVector::DotProduct(BodyFwd, GN0); // >0: nose up relative to the ground plane
				const float PitchExcess = FMath::Sign(SinPitch) * FMath::Max(0.f, FMath::Abs(SinPitch) - PF.DeadSin);
				TorqueP += PitchExcess * PF.GainK * Spec.PitchInertia;
			}
			TorqueSum += RightAxis * TorqueP;
		}
		else if (Grounded == 0 && PF.AirK > 0.f)
		{
			// Airborne auto-level: gently rotate the chassis toward the slope it is about to land on, so dune
			// launches and ridge jumps land flat instead of tail-first / nose-first.
			const FVector Predict = PosM + VelM * 0.25f;
			const FVector GNA = FFuelTerrain::NormalAt(Predict.X * 100.f, Predict.Y * 100.f);
			const float SinPitch = FVector::DotProduct(BodyFwd, GNA);
			const float PitchExcess = FMath::Sign(SinPitch) * FMath::Max(0.f, FMath::Abs(SinPitch) - PF.DeadSin);
			TorqueSum += RightAxis * ((PitchExcess * PF.AirK - PitchRate * PF.AirC) * Spec.PitchInertia);
		}
	}

	// Aerodynamic drag tuned so the envelope + drag converge around the spec top speed.
	const float Speed3D = VelM.Size();
	if (Speed3D > 0.05f)
	{
		const float DragCoeff = Spec.Mass * Spec.EngineAccel / FMath::Max(Spec.TopSpeed * Spec.TopSpeed, 1.f);
		ForceSum -= VelM * (Speed3D * DragCoeff * 0.82f);
	}

	// Underbody ground guards ("skid plates"): 8 probes on the chassis underside act as very stiff, well-damped
	// bump stops so the body can never sink through the terrain when creasing a sharp dune crest (break-over),
	// landing nose-first after a jump, or sliding sideways into a bank. They sit just above the wheel-bottom plane
	// (local Z = -WheelRadius + 6 cm), so normal suspension travel is untouched and they only engage when the
	// skid plates really reach the surface.
	{
		const float BottomZ = -Spec.WheelRadius + 0.06f;
		const float SideHalf = Spec.TrackHalf + 0.03f;
		const float Fx = Spec.FrontAxle + 0.62f;
		const float Rx = Spec.RearAxle - 0.62f;
		const float Fx2 = Spec.FrontAxle + 0.30f;
		const float Rx2 = Spec.RearAxle - 0.30f;
		const FVector LocalProbes[8] = {
			FVector(Fx, 0.f, BottomZ), FVector(Rx, 0.f, BottomZ),
			FVector(Fx2, -SideHalf, BottomZ), FVector(Fx2, SideHalf, BottomZ),
			FVector(Rx2, -SideHalf, BottomZ), FVector(Rx2, SideHalf, BottomZ),
			FVector(0.f, -SideHalf, BottomZ), FVector(0.f, SideHalf, BottomZ) };
		const float ProbeK = Spec.Mass * 5200.f;
		const float ProbeC = Spec.Mass * 150.f;
		const float MaxProbeForce = Spec.Mass * 9.81f * 10.f;
		float WorstPen = 0.f;
		for (int32 ProbeIdx = 0; ProbeIdx < 8; ++ProbeIdx)
		{
			const FVector OffW = RotQ.RotateVector(LocalProbes[ProbeIdx]);
			const FVector WPos = PosM + OffW;
			const float GZ = FFuelTerrain::HeightCm(WPos.X * 100.f, WPos.Y * 100.f) * 0.01f;
			const float Pen = GZ - WPos.Z;
			WorstPen = FMath::Max(WorstPen, Pen);
			if (Pen <= 0.f) continue;
			const FVector GN = FFuelTerrain::NormalAt(WPos.X * 100.f, WPos.Y * 100.f);
			const FVector PV = VelM + FVector::CrossProduct(OmegaW, OffW);
			const float VN = FVector::DotProduct(PV, GN);
			const float F = FMath::Clamp(ProbeK * Pen - ProbeC * VN, 0.f, MaxProbeForce);
			if (F <= 0.f) continue;
			const FVector PF = GN * F;
			ForceSum += PF;
			TorqueSum += FVector::CrossProduct(OffW, PF);
			// Scrape friction: a grounded belly drags, keeping the car planted instead of skating over ledges.
			const FVector VT = FVector::VectorPlaneProject(PV, GN);
			const FVector FF = VT * (Spec.Mass * 7.f);
			ForceSum -= FF;
			TorqueSum -= FVector::CrossProduct(OffW, FF);
		}
		(void)WorstPen; // force stage; the durable "no sink" metric is recorded by the post-step clamp below
	}

	// Integrate linear motion (external wind / vortex acceleration from the sandstorm engine, m/s^2)
	const FVector Accel = ForceSum / Spec.Mass + WindAccelM;
	VelM += Accel * Dt;
	PosM += VelM * Dt;

	// Integrate angular motion using the body-aligned inertia tensor
	const FVector TorqueLocal = RotQ.UnrotateVector(TorqueSum);
	const FVector AngAccLocal(TorqueLocal.X / Spec.RollInertia, TorqueLocal.Y / Spec.PitchInertia, TorqueLocal.Z / Spec.YawInertia);
	const FVector AngAccW = RotQ.RotateVector(AngAccLocal);
	OmegaW += AngAccW * Dt;
	const float AngDamp = Grounded > 0 ? 1.15f : 0.35f;
	OmegaW *= FMath::Exp(-AngDamp * Dt);
	if (OmegaW.SizeSquared() > 36.f) OmegaW = OmegaW.GetSafeNormal() * 6.f;
	if (Grounded >= 2 && VehicleLocal::PitchFix().bEnabled && VehicleLocal::PitchFix().RateCap > 0.f)
	{
		// Safety cap on chassis pitch rate while the wheels are planted (airborne flips are untouched).
		const FVector RightAxis = RotQ.GetRightVector();
		const float PitchOmega = FVector::DotProduct(OmegaW, RightAxis);
		const float MaxPitchOmega = VehicleLocal::PitchFix().RateCap;
		if (FMath::Abs(PitchOmega) > MaxPitchOmega)
		{
			OmegaW -= RightAxis * (PitchOmega - FMath::Clamp(PitchOmega, -MaxPitchOmega, MaxPitchOmega));
		}
	}

	const float OmegaLen = OmegaW.Size();
	if (OmegaLen > 1e-5f)
	{
		const FQuat DQ(OmegaW / OmegaLen, OmegaLen * Dt);
		RotQ = (DQ * RotQ).GetNormalized();
	}

	// Chassis never sinks through the terrain; soft bounce if it bottoms out.
	const float GroundHere = FFuelTerrain::HeightCm(PosM.X * 100.f, PosM.Y * 100.f) * 0.01f;
	const float MinCenter = GroundHere + 0.34f;
	if (PosM.Z < MinCenter)
	{
		PosM.Z = MinCenter;
		if (VelM.Z < 0.f) VelM.Z = -VelM.Z * 0.12f;
		VelM.X *= 0.985f;
		VelM.Y *= 0.985f;
		OmegaW *= 0.94f;
	}

	// Post-integration underbody safety clamp: the spring/damper probes above only limit landing velocity, so a
	// fast nose-first landing on a dune slip face can still carry the chassis >30 cm into the sand within one
	// step. Re-evaluate the same 8 skid-plate probes with the final pose and lift the body out of the terrain
	// (killing downward speed and bleeding spin) until every probe sits on or above the surface. The residual
	// after this clamp is what QaMaxBodyPenCm records, i.e. the worst penetration that can ever be rendered.
	{
		const float BottomZ = -Spec.WheelRadius + 0.06f;
		const float SideHalf = Spec.TrackHalf + 0.03f;
		const float Fx = Spec.FrontAxle + 0.62f;
		const float Rx = Spec.RearAxle - 0.62f;
		const float Fx2 = Spec.FrontAxle + 0.30f;
		const float Rx2 = Spec.RearAxle - 0.30f;
		const FVector LocalProbes[8] = {
			FVector(Fx, 0.f, BottomZ), FVector(Rx, 0.f, BottomZ),
			FVector(Fx2, -SideHalf, BottomZ), FVector(Fx2, SideHalf, BottomZ),
			FVector(Rx2, -SideHalf, BottomZ), FVector(Rx2, SideHalf, BottomZ),
			FVector(0.f, -SideHalf, BottomZ), FVector(0.f, SideHalf, BottomZ) };
		float ResidualPen = 0.f;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			float WorstPen = 0.f;
			for (int32 ProbeIdx = 0; ProbeIdx < 8; ++ProbeIdx)
			{
				const FVector WPos = PosM + RotQ.RotateVector(LocalProbes[ProbeIdx]);
				const float GZ = FFuelTerrain::HeightCm(WPos.X * 100.f, WPos.Y * 100.f) * 0.01f;
				WorstPen = FMath::Max(WorstPen, GZ - WPos.Z);
			}
			if (WorstPen <= 0.004f)
			{
				ResidualPen = FMath::Max(0.f, WorstPen);
				break;
			}
			PosM.Z += WorstPen;
			if (VelM.Z < 0.f) VelM.Z = 0.f;
			OmegaW *= 0.88f;
			ResidualPen = 0.f;
		}
		QaMaxBodyPenCm = FMath::Max(QaMaxBodyPenCm, ResidualPen * 100.f);
		PosM.Z = FMath::Max(PosM.Z, MinCenter);
	}

	// Hard play-area boundary (inside the enclosing mountain wall / Sinai massif rim).
	if (PosM.X > FuelConst::SinaiThresholdXCm * 0.01f)
	{
		const float OX = FuelConst::SinaiOriginXCm * 0.01f;
		const float SL = FuelConst::SinaiPlayHalfCm * 0.01f;
		if (PosM.X > OX + SL) { PosM.X = OX + SL; VelM.X = -FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.X < OX - SL) { PosM.X = OX - SL; VelM.X = FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.Y > SL) { PosM.Y = SL; VelM.Y = -FMath::Abs(VelM.Y) * 0.25f; }
		if (PosM.Y < -SL) { PosM.Y = -SL; VelM.Y = FMath::Abs(VelM.Y) * 0.25f; }
	}
	else
	{
		const float LimM = FuelConst::PlayHalfCm * 0.01f;
		if (PosM.X > LimM) { PosM.X = LimM; VelM.X = -FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.X < -LimM) { PosM.X = -LimM; VelM.X = FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.Y > LimM) { PosM.Y = LimM; VelM.Y = -FMath::Abs(VelM.Y) * 0.25f; }
		if (PosM.Y < -LimM) { PosM.Y = -LimM; VelM.Y = FMath::Abs(VelM.Y) * 0.25f; }
	}

	// Scene collision: solid colliders (terrain ridges, gantry legs, walls, grandstands, cliffs, trees...) push
	// the car out and bounce it; knockable small props (water barriers, markers, flag poles, tire stacks, boards)
	// are launched away and stop blocking the car.
	if (AFuelGameMode* GM2 = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		if (AFuelWorld* W = GM2->World)
		{
			const float HalfW = Spec.TrackHalf + 0.10f;
			const AFuelWorld::FFuelVehicleHit Hit = W->ResolveVehicleCollisions(PosM, VelM, OmegaW, RotQ, HalfW, Spec.FrontAxle, Spec.RearAxle, Spec.Mass);
			if (Hit.bStaticHit)
			{
				++QaStaticHits;
				QaMaxImpactMps = FMath::Max(QaMaxImpactMps, Hit.ImpactMps);
				if (Hit.ImpactMps > 2.0f) CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(Hit.ImpactMps * 0.035f, 0.12f, 0.42f));
			}
			if (Hit.bPropKnocked)
			{
				++QaKnockHits;
				QaMaxImpactMps = FMath::Max(QaMaxImpactMps, Hit.ImpactMps);
				if (Hit.ImpactMps > 3.0f) CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(Hit.ImpactMps * 0.018f, 0.08f, 0.22f));
			}
		}
	}
}

void AFuelVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(FMath::Max(DeltaSeconds, 0.0001f), 0.045f);

	if (bShowroom)
	{
		ShowroomTime += Dt;
		const FVehicleSpec& Spec = GetSpec();
		for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = Spec.RestLength; bWheelContact[I] = false; }
		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
		for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
		for (UStaticMeshComponent* Flame : FlameMeshes) if (Flame) Flame->SetVisibility(false);
		SpeedKmh = 0.f; ForwardSpeed = 0.f; EngineRPM = 0.12f; bBoosting = false; NumGrounded = 4; AirTime = 0.f;
		UpdateCamera(Dt);
		UpdateAudio(Dt);
		UpdateHeadlights();
		return;
	}

	if (bAIControlled || bAutoPilot) UpdateAIInput(Dt);
	else ReadPlayerInput(Dt);

	if (!bFrozen)
	{
		const float SteerRate = (bAIControlled || bAutoPilot) ? 7.0f : 8.5f;
		SteerSmoothed = FMath::FInterpTo(SteerSmoothed, InSteer, Dt, SteerRate);
		ThrottleSmoothed = FMath::FInterpTo(ThrottleSmoothed, InThrottle, Dt, 9.f);
		BrakeSmoothed = FMath::FInterpTo(BrakeSmoothed, InBrake, Dt, 12.f);
	}
	else
	{
		InThrottle = InBrake = InSteer = 0.f;
		bInBoost = false;
		SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
	}

	const bool bWantBoost = bControlsEnabled && !bFrozen && bInBoost && InThrottle > 0.1f && BoostMeter > 0.5f;
	bBoosting = bWantBoost;
	if (bBoosting)
	{
		BoostMeter = FMath::Max(0.f, BoostMeter - 23.f * Dt);
	}
	else
	{
		BoostMeter = FMath::Min(MaxBoost, BoostMeter + 8.0f * Dt);
	}

	if (!bFrozen)
	{
		const int32 Steps = 3;
		const float SDt = Dt / static_cast<float>(Steps);
		for (int32 S = 0; S < Steps; ++S) SimulateStep(SDt);

		// QA telemetry: chassis pitch relative to the terrain plane under the car (wheelie / nose-dive magnitude).
		if (NumGrounded >= 2)
		{
			const FVector GN0 = FFuelTerrain::NormalAt(PosM.X * 100.f, PosM.Y * 100.f);
			const float SinPitch = FVector::DotProduct(RotQ.GetForwardVector(), GN0);
			const float PitchDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinPitch, -1.f, 1.f)));
			QaPitchPeakDeg = FMath::Max(QaPitchPeakDeg, FMath::Abs(PitchDeg));
			QaPitchSumDeg += FMath::Abs(PitchDeg) * Dt;
			QaPitchTime += Dt;
			QaPitchRatePeak = FMath::Max(QaPitchRatePeak, FMath::Abs(FVector::DotProduct(OmegaW, RotQ.GetRightVector())));
		}
		QaTopSpeedMps = FMath::Max(QaTopSpeedMps, VelM.Size());
		QaAirTimePeak = FMath::Max(QaAirTimePeak, AirTime);

		// Telemetry
		const FVector Fwd2D = GetForward2D();
		const FVector Right2D = GetRight2D();
		ForwardSpeed = FVector::DotProduct(VelM, Fwd2D);
		SpeedKmh = FMath::Abs(ForwardSpeed) * 3.6f;
		SlipAmount = FMath::Abs(FVector::DotProduct(VelM, Right2D));
		const FVehicleSpec& Spec = GetSpec();
		const float TopMs = FMath::Max(Spec.TopSpeed, 1.f);
		EngineRPM = FMath::Clamp(0.16f + FMath::Abs(ForwardSpeed) / TopMs * 0.74f + ThrottleSmoothed * 0.10f + (bBoosting ? 0.08f : 0.f), 0.1f, 1.05f);

		const float PX = PosM.X * 100.f, PY = PosM.Y * 100.f;
		const EFuelBiome Biome = FFuelTerrain::BiomeAt(PX, PY);
		CurrentZone = FFuelTerrain::BiomeName(Biome);
		const float TM = FFuelTerrain::TrackMaskAt(PX, PY);
		bOnTrack = TM > 0.62f;
		const float Snow = FFuelTerrain::SnowAmountAt(PX, PY);
		SurfaceGrip = Spec.Grip * FFuelTerrain::GripAt(PX, PY);
		if (Snow > 0.35f) SurfaceName = FFuelLoc::T(TEXT("SNOW & ICE"));
		else if (Biome >= EFuelBiome::SinaiStart) SurfaceName = FFuelTerrain::SinaiSurfaceName(PX, PY);
		else if (TM > 0.55f) SurfaceName = FFuelLoc::T(TEXT("PACKED DIRT"));
		else if (Biome == EFuelBiome::Canyon) SurfaceName = FFuelLoc::T(TEXT("SANDSTONE"));
		else if (Biome == EFuelBiome::Basalt) SurfaceName = FFuelLoc::T(TEXT("WET BASALT"));
		else SurfaceName = FFuelLoc::T(TEXT("LOOSE SAND"));

		if (NumGrounded == 0)
		{
			AirborneTimer += Dt;
			AirTime = AirborneTimer;
		}
		else
		{
			if (AirborneTimer > 0.25f) LastLanding = AirborneTimer;
			AirborneTimer = 0.f;
			AirTime = 0.f;
		}

		if (RotQ.GetUpVector().Z < 0.12f) FlipTimer += Dt;
		else FlipTimer = FMath::Max(0.f, FlipTimer - Dt * 2.5f);
		const float FlipThreshold = bAIControlled ? 1.15f : 2.1f;
		if (FlipTimer > FlipThreshold)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] RecoverFlip ai=%d pos=(%.0f,%.0f,%.0f) spd=%.1f"), bAIControlled ? 1 : 0, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f, VelM.Size());
			RecoverToTrack(bAIControlled);
			++Resets;
		}

		const bool bTryingToMove = bControlsEnabled && (InThrottle > 0.3f || InBrake > 0.3f);
		if (bTryingToMove && VelM.Size() < 1.15f && !bBoosting) StuckTimer += Dt;
		else StuckTimer = 0.f;
		if (bAIControlled && StuckTimer > 3.2f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] RecoverStuck ai=%d pos=(%.0f,%.0f,%.0f) spd=%.2f"), 1, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f, VelM.Size());
			RecoverToTrack(false);
			++Resets;
		}

		// Wrong-way detection is relative to the active checkpoint target.
		if (!bAIControlled && bControlsEnabled)
		{
			const FVector AimCm = FFuelTracks::ControlPosCm(EventIdx, TargetControlIdx);
			FVector ToC(AimCm.X - PX, AimCm.Y - PY, 0.f);
			if (ToC.Size() > 6000.f && FVector::DotProduct(ToC.GetSafeNormal(), Fwd2D) < -0.35f)
			{
				WrongWayTimer += Dt;
				bWrongWay = WrongWayTimer > 1.4f;
			}
			else
			{
				WrongWayTimer = FMath::Max(0.f, WrongWayTimer - Dt * 2.f);
				bWrongWay = WrongWayTimer > 1.4f;
			}
		}
		else
		{
			bWrongWay = false;
		}

		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
	}
	else
	{
		SpeedKmh = 0.f; ForwardSpeed = 0.f; SlipAmount = 0.f;
		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
	}

	UpdateVisuals(Dt);
	UpdateCamera(Dt);
	UpdateAudio(Dt);
	UpdateHeadlights();
	CameraShakeTime = FMath::Max(0.f, CameraShakeTime - Dt);
}

void AFuelVehicle::UpdateWheelVisual(int32 Index)
{
	if (!WheelMeshes.IsValidIndex(Index) || !WheelMeshes[Index]) return;
	const FVehicleSpec& Spec = GetSpec();
	const bool bFront = Index < 2;
	const float SideSign = VehicleLocal::AxleSigns[Index].Y;
	const float AxleX = bFront ? Spec.FrontAxle : Spec.RearAxle;
	const FVector RelLoc(AxleX * 100.f, SideSign * Spec.TrackHalf * 100.f, -WheelSusp[Index] * 100.f);
	const FQuat SteerQ(FVector(0.f, 0.f, 1.f), bFront ? SteerAngleRad : 0.f);
	const FQuat SpinQ(FVector(0.f, 1.f, 0.f), WheelSpin[Index]);
	WheelMeshes[Index]->SetRelativeLocationAndRotation(RelLoc, SteerQ * SpinQ);
}

void AFuelVehicle::UpdateVisuals(float Dt)
{
	if (bFrozen && !bShowroom) { SteerAngleRad = 0.f; }
	const FVehicleSpec& Spec = GetSpec();
	for (int32 I = 0; I < 4; ++I)
	{
		float SpinRate = 0.f;
		if (bWheelContact[I] || bShowroom)
		{
			SpinRate = ForwardSpeed / FMath::Max(Spec.WheelRadius, 0.1f);
			if (InThrottle > 0.4f && SpeedKmh < 75.f && !bShowroom)
			{
				SpinRate += InThrottle * 4.5f * (1.f - SpeedKmh / 75.f);
			}
		}
		WheelSpin[I] = FMath::Fmod(WheelSpin[I] + SpinRate * Dt, PI * 2.f);
		UpdateWheelVisual(I);
	}

	for (int32 I = 0; I < FlameMeshes.Num(); ++I)
	{
		if (!FlameMeshes[I]) continue;
		const bool bShow = bBoosting && !bShowroom;
		FlameMeshes[I]->SetVisibility(bShow);
		if (bShow)
		{
			const float Pulse = 0.9f + 0.35f * FMath::Sin(GetWorld()->GetTimeSeconds() * 47.f + I * 2.1f) + FMath::FRandRange(-0.1f, 0.15f);
			FlameMeshes[I]->SetRelativeScale3D(FVector(0.62f * Pulse, 0.15f * (0.9f + 0.2f * Pulse), 0.15f));
		}
	}
}

void AFuelVehicle::UpdateCamera(float Dt)
{
	if (!CameraComp) return;
	const FVector CarPosCm = PosM * 100.f;
	float FOV = 74.f;
	FVector CamPos, CamTarget;
	const float GZCar = FFuelTerrain::HeightCm(CarPosCm.X, CarPosCm.Y);

	if (bShowroom)
	{
		const float Ang = bGarageOrbit ? (0.62f + 0.32f * FMath::Sin(ShowroomTime * 0.38f)) : (0.72f + ShowroomTime * 0.055f);
		const float Radius = bGarageOrbit ? 760.f : 890.f;
		const float Height = bGarageOrbit ? 150.f : 225.f;
		const float CarGround = GZCar;
		const FVector Pivot(CarPosCm.X, CarPosCm.Y, CarGround + 72.f);
		CamPos = Pivot + FVector(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius, Height);
		CamPos.Z = FMath::Max(CamPos.Z, FFuelTerrain::HeightCm(CamPos.X, CamPos.Y) + 120.f);
		CamTarget = Pivot + FVector(0.f, 0.f, 8.f);
		FOV = 52.f;
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;
	}
	else if (CameraMode == 2)
	{
		const FVector Fwd = RotQ.GetForwardVector();
		const FVector Up = RotQ.GetUpVector();
		CamPos = CarPosCm + Fwd * (SpecFrontSafe() + 10.f) + Up * 55.f;
		CamTarget = CamPos + Fwd * 1200.f - Up * 35.f;
		FOV = (TunedFOV + 4.f) + (bBoosting ? 6.f : 0.f);
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;
	}
	else
	{
		const float Speed = VelM.Size();
		const float SpeedFrac = FMath::Clamp(Speed / 55.f, 0.f, 1.3f);
		float Dist = CameraMode == 0 ? 830.f : 1250.f;
		float Height = CameraMode == 0 ? 305.f : 480.f;
		float Ahead = CameraMode == 0 ? 440.f : 220.f;
		Dist += SpeedFrac * 95.f;
		// P1: player-tunable FOV (default 82 reproduces the original 76 / 67 chase framing exactly).
		FOV = (CameraMode == 0 ? TunedFOV - 6.f : TunedFOV - 15.f) + SpeedFrac * 5.f + (bBoosting ? 9.f : 0.f);

		FVector Heading = GetForward2D();
		if (Speed > 5.f && ForwardSpeed > 0.f)
		{
			Heading = (Heading * 0.72f + VelM.GetSafeNormal2D() * 0.28f).GetSafeNormal();
		}
		FVector DesiredPos = CarPosCm - Heading * Dist + FVector(0.f, 0.f, Height);
		const float TerrainAtCam = FFuelTerrain::HeightCm(DesiredPos.X, DesiredPos.Y);
		DesiredPos.Z = FMath::Max(DesiredPos.Z, TerrainAtCam + 135.f);
		FVector DesiredTarget = CarPosCm + Heading * Ahead + FVector(0.f, 0.f, 105.f);

		if (!bHasCamState || bSnapCamera)
		{
			SmoothedCamPos = DesiredPos;
			SmoothedCamTarget = DesiredTarget;
		}
		else
		{
			SmoothedCamPos = FMath::VInterpTo(SmoothedCamPos, DesiredPos, Dt, 5.4f);
			SmoothedCamTarget = FMath::VInterpTo(SmoothedCamTarget, DesiredTarget, Dt, 8.0f);
		}
		CamPos = SmoothedCamPos;
		CamTarget = SmoothedCamTarget;

		// Speed / boost / landing shake
		const float T = GetWorld()->GetTimeSeconds();
		float ShakeAmp = (bBoosting ? 3.2f : 0.f) + (SpeedFrac > 0.8f ? (SpeedFrac - 0.8f) * 6.f : 0.f);
		if (LastLanding > 0.f && LastLanding < 0.6f) { ShakeAmp += 10.f * (1.f - LastLanding / 0.6f); }
		if (CameraShakeTime > 0.f) { ShakeAmp += 13.f * FMath::Clamp(CameraShakeTime / 0.35f, 0.f, 1.f); }
		if (ShakeAmp > 0.01f)
		{
			CamPos += FVector(FMath::Sin(T * 43.f), FMath::Sin(T * 37.f + 1.3f), FMath::Sin(T * 51.f + 2.1f)) * ShakeAmp;
			CamTarget += FVector(FMath::Sin(T * 61.f + 0.4f), FMath::Sin(T * 47.f + 2.2f), FMath::Sin(T * 53.f)) * (ShakeAmp * 1.5f);
		}
		LastLanding = 0.f;
	}

	CameraComp->SetWorldLocationAndRotation(CamPos, (CamTarget - CamPos).Rotation());
	CameraComp->SetFieldOfView(FOV);
	bHasCamState = true;
	bSnapCamera = false;
}

float AFuelVehicle::SpecFrontSafe() const
{
	return GetSpec().FrontAxle * 80.f;
}

void AFuelVehicle::UpdateAudio(float Dt)
{
	if (!bAudioReady) return;
	const bool bPlayer = !bAIControlled;
	const float SpeedFrac = FMath::Clamp(SpeedKmh / FMath::Max(GetSpec().TopSpeed * 3.6f, 1.f), 0.f, 1.2f);
	const float EngVol = bPlayer ? (bShowroom ? 0.10f : 0.30f + ThrottleSmoothed * 0.20f) : 0.f;
	if (EngineAudio && EngineAudio->Sound)
	{
		if (EngVol > 0.005f)
		{
			if (!EngineAudio->IsPlaying()) EngineAudio->Play();
			EngineAudio->SetVolumeMultiplier(EngVol);
			const float Pitch = 0.58f + SpeedFrac * 0.70f + ThrottleSmoothed * 0.12f + (bBoosting ? 0.09f : 0.f);
			EngineAudio->SetPitchMultiplier(FMath::Clamp(Pitch, 0.45f, 1.85f));
		}
		else if (EngineAudio->IsPlaying())
		{
			EngineAudio->SetVolumeMultiplier(0.f);
		}
	}

	const float WindVol = (bPlayer && !bShowroom) ? FMath::Clamp(SpeedFrac * SpeedFrac * 0.42f + (AirTime > 0.1f ? 0.10f : 0.f), 0.f, 0.55f) : 0.f;
	if (WindAudio && WindAudio->Sound)
	{
		if (WindVol > 0.01f)
		{
			if (!WindAudio->IsPlaying()) WindAudio->Play();
			WindAudio->SetVolumeMultiplier(WindVol);
			WindAudio->SetPitchMultiplier(0.8f + SpeedFrac * 0.4f);
		}
		else if (WindAudio->IsPlaying()) WindAudio->SetVolumeMultiplier(0.f);
	}

	const float BoostVol = (bPlayer && bBoosting && !bShowroom) ? 0.48f : 0.f;
	if (BoostAudio && BoostAudio->Sound)
	{
		if (BoostVol > 0.01f)
		{
			if (!BoostAudio->IsPlaying()) BoostAudio->Play();
			BoostAudio->SetVolumeMultiplier(BoostVol);
			BoostAudio->SetPitchMultiplier(0.95f + SpeedFrac * 0.25f);
		}
		else if (BoostAudio->IsPlaying()) BoostAudio->SetVolumeMultiplier(0.f);
	}
}

void AFuelVehicle::UpdateHeadlights()
{
	float Factor = 0.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		Factor = GM->GetHeadlightFactor();
	}
	const float Intensity = 35000.f + Factor * 160000.f;
	if (HeadlightL) HeadlightL->SetIntensity(Intensity);
	if (HeadlightR) HeadlightR->SetIntensity(Intensity);
}