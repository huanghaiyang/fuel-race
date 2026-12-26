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
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "FuelVehicleInternal.h"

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
	ApplyVehicleQuality();
	UpdateHeadlights();
}

// P27 (item 11): vehicle-only quality tier, independent of the world graphics preset.
//   0 LOW    : car casts no dynamic shadow (cheapest), headlight shadows off
//   1 MEDIUM : body + wheels cast shadows, modular parts do not, headlight shadows off
//   2 HIGH   : body + wheels + parts cast shadows (shipped default)
//   3 ULTRA  : HIGH + headlight shadow casting (spot light shadow maps)
// Wheel dust / gravel / grain emission budget is scaled separately in FuelWorldParticles (FFuelGraphics::GetVehicleFxScale).
void AFuelVehicle::ApplyVehicleQuality()
{
	const int32 Q = FFuelGraphics::GetVehicleQuality();
	AppliedVehQuality = Q;
	const bool bCarShadow = Q >= 1;
	const bool bPartShadow = Q >= 2;
	for (UStaticMeshComponent* M : WheelMeshes) { if (M) { M->SetCastShadow(bCarShadow); } }
	for (UStaticMeshComponent* P : PartMeshes) { if (P) { P->SetCastShadow(bPartShadow); } }
	if (BodyMesh) { BodyMesh->SetCastShadow(bCarShadow); }
	for (UStaticMeshComponent* F : FlameMeshes) { if (F) { F->SetCastShadow(false); } }
	const bool bLampShadow = Q >= 3;
	if (HeadlightL) { HeadlightL->SetCastShadows(bLampShadow); }
	if (HeadlightR) { HeadlightR->SetCastShadows(bLampShadow); }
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

	// --- P16: modular part assembly --------------------------------------------------------------------------
	// Each vehicle is authored part-by-part in Blender (SM_<Car>_Chassis / _Suspension / _Body / _FrontEnd /
	// _Cabin / _Deck / _RearEnd / _Accessory) and shares the car's world-space box-UV PBR atlas, so every part
	// component simply gets BodyPBR. The combined SM_<Car> mesh stays as the fallback when parts are missing.
	for (UStaticMeshComponent* OldPart : PartMeshes)
	{
		if (OldPart) OldPart->DestroyComponent();
	}
	PartMeshes.Reset();
	bPartAssembled = false;
	// QA A/B hook: FR_NO_PARTS=1 forces the single combined SM_<Car> mesh (skip modular assembly) so the frame cost of
	// the 8-part assembly can be measured against the legacy merged mesh.
	if (CarKey.Len() > 0 && !bBodyFallback && FPlatformMisc::GetEnvironmentVariable(TEXT("FR_NO_PARTS")).IsEmpty())
	{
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
			PC->SetCastShadow(true);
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
		bPartAssembled = PartMeshes.Num() >= 3;
		if (!bPartAssembled)
		{
			for (UStaticMeshComponent* PC : PartMeshes) { if (PC) PC->DestroyComponent(); }
			PartMeshes.Reset();
		}
	}
	if (bPartAssembled)
	{
		// The modular assembly replaces the single combined mesh.
		BodyMesh->SetStaticMesh(nullptr);
		BodyMesh->SetVisibility(false);
	}
	else
	{
		BodyMesh->SetVisibility(true);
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

void AFuelVehicle::UpdateBodyHeight()
{
	const FVehicleSpec& Spec = GetSpec();
	const float Z = -(Spec.RestLength + Tuning.RideHeightCm * 0.01f) * 100.f;
	if (BodyRoot) BodyRoot->SetRelativeLocation(FVector(0.f, 0.f, Z));
}

void AFuelVehicle::SetTuning(const FVehicleTuning& InTuning)
{
	Tuning = InTuning;
	UpdateBodyHeight();
	// keep the parked / showroom spring lengths consistent with the new rest length
	if (bShowroom || !bControlsEnabled)
	{
		const float Rest = EffRestLength();
		for (int32 I = 0; I < 4; ++I)
		{
			if (!bWheelContact[I]) WheelSusp[I] = Rest;
		}
	}
}

void AFuelVehicle::SetPartsConfig(int32 InAeroOption)
{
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
