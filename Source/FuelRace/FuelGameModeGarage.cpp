#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/HUD.h"
// P5 loading pipeline
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetCompilingManager.h"
#include "StaticMeshCompiler.h"
#include "TextureCompiler.h"
#include "ShaderCompiler.h"
// P7 strict entry gate
#include "ContentStreaming.h"
#include "ShaderPipelineCache.h"
#include "FuelGameModeLocal.h"

// ---------------------------------------------------------------------------------------------
// P1: difficulty, garage upgrades, free-ride sprint
// ---------------------------------------------------------------------------------------------

float AFuelGameMode::GetDifficultyScale() const
{
	switch (Save ? FMath::Clamp(Save->Difficulty, 0, 2) : 1)
	{
	case 0: return 0.94f;
	case 2: return 1.045f;
	default: return 1.0f;
	}
}

int32 AFuelGameMode::GetUpgradeLevel(int32 Vehicle, int32 Slot) const
{
	if (!Save || !Save->Upgrades.IsValidIndex(Vehicle * 3 + Slot)) return 0;
	return FMath::Clamp(Save->Upgrades[Vehicle * 3 + Slot], 0, 3);
}

int32 AFuelGameMode::GetUpgradeCost(int32 Level) const
{
	static const int32 Costs[3] = { 900, 1800, 3200 };
	return Costs[FMath::Clamp(Level, 0, 2)];
}

void AFuelGameMode::CycleUpgradeSlot(int32 Dir)
{
	GarageUpgradeSlot = ((GarageUpgradeSlot + Dir) % 3 + 3) % 3;
	PlayUISound(TEXT("SFX_UIMove"), 0.7f);
}

bool AFuelGameMode::TryBuyUpgrade(int32 Slot)
{
	if (!Save) return false;
	FFuelGraphics::EnsureValid(Save);
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot >= 0 ? Slot : GarageUpgradeSlot, 0, 2);
	const int32 Idx = V * 3 + S;
	const int32 Lv = Save->Upgrades[Idx];
	static const FLinearColor Gold(1.f, 0.72f, 0.12f);
	const TCHAR* PartName = S == 0 ? TEXT("ENGINE") : (S == 1 ? TEXT("TYRES") : TEXT("NITRO"));
	if (Lv >= 3)
	{
		ShowBanner(FFuelLoc::T(TEXT("UPGRADE MAXED")), FFuelLoc::Tf(TEXT("%s ALREADY LEVEL 3 / 3"), PartName), 1.6f, Gold);
		PlayUISound(TEXT("SFX_UIBack"), 0.7f);
		return false;
	}
	const int32 Cost = GetUpgradeCost(Lv);
	if (Save->Credits < Cost)
	{
		ShowBanner(FFuelLoc::T(TEXT("NOT ENOUGH CREDITS")), FFuelLoc::Tf(TEXT("NEED %d  //  HAVE %d"), Cost, Save->Credits), 1.8f, FLinearColor(1.f, 0.3f, 0.1f));
		PlayUISound(TEXT("SFX_UIBack"), 0.8f);
		return false;
	}
	Save->Credits -= Cost;
	Save->Upgrades[Idx] = Lv + 1;
	SaveProfile();
	if (Player)
	{
		Player->SetUpgrades(Save->Upgrades[V * 3 + 0], Save->Upgrades[V * 3 + 1], Save->Upgrades[V * 3 + 2]);
	}
	ShowBanner(FFuelLoc::Tf(TEXT("%s UPGRADED"), PartName), FFuelLoc::Tf(TEXT("LEVEL %d / 3  //  -%d CREDITS"), Lv + 1, Cost), 2.0f, Gold);
	PlayUISound(TEXT("SFX_UIConfirm"), 0.85f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] UPGRADE vehicle=%d slot=%s -> Lv%d cost=%d credits=%d"), V, PartName, Lv + 1, Cost, Save->Credits);
	return true;
}

void AFuelGameMode::StartFreeRideSprint()
{
	if (!Save || Flow != EFuelFlow::FreeRide || bSprintActive) return;
	bSprintActive = true;
	SprintTimeLeft = 90.f;
	SprintStartCaches = CountSetBits(Save->CollectedMask);
	ShowBanner(FFuelLoc::T(TEXT("90 SECOND SPRINT")), FFuelLoc::Tf(TEXT("SECURE AS MANY CACHES AS POSSIBLE  //  BEST %d"), Save->FreeRideSprintBest), 2.6f, FLinearColor(1.f, 0.45f, 0.08f));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.8f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPRINT start caches=%d best=%d"), SprintStartCaches, Save->FreeRideSprintBest);
}


// =====================================================================================================================
// P16: garage tuning workshop, modular part packs and pre-event environment setup
// =====================================================================================================================

FVehicleTuning AFuelGameMode::GetTuningFor(int32 Vehicle) const
{
	const int32 V = FMath::Clamp(Vehicle, 0, FMath::Max(0, FFuelVehicles::Count() - 1));
	if (!Save || Save->VehicleTune.Num() < (V + 1) * FuelTune::NumSliders) return FuelTune::DecodeTuning(nullptr, 0);
	return FuelTune::DecodeTuning(&Save->VehicleTune[V * FuelTune::NumSliders], GetPartOption(V, FuelParts::AeroKit));
}

int32 AFuelGameMode::GetPartOption(int32 Vehicle, int32 Slot) const
{
	if (!Save) return 0;
	const int32 V = FMath::Clamp(Vehicle, 0, FMath::Max(0, FFuelVehicles::Count() - 1));
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Idx = V * FuelParts::Count + S;
	if (!Save->VehicleParts.IsValidIndex(Idx)) return 0;
	return FMath::Clamp(Save->VehicleParts[Idx], 0, FMath::Max(0, FuelParts::OptionCount(S) - 1));
}

void AFuelGameMode::SetPartOption(int32 Vehicle, int32 Slot, int32 Option)
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(Vehicle, 0, FMath::Max(0, FFuelVehicles::Count() - 1));
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Idx = V * FuelParts::Count + S;
	if (Save->VehicleParts.IsValidIndex(Idx))
	{
		Save->VehicleParts[Idx] = FMath::Clamp(Option, 0, FMath::Max(0, FuelParts::OptionCount(S) - 1));
	}
}

void AFuelGameMode::ApplyGarageSetupToShowroom()
{
	if (!Save || !Player) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	Player->SetUpgrades(GetUpgradeLevel(V, 0), GetUpgradeLevel(V, 1), GetUpgradeLevel(V, 2));
	Player->SetTuning(GetTuningFor(V));
	Player->SetPartsConfig(GetPartOption(V, FuelParts::AeroKit));
}

void AFuelGameMode::AdjustTuneSlider(float Delta)
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(TuneSlider, 0, FuelTune::NumSliders - 1);
	const int32 Idx = V * FuelTune::NumSliders + S;
	const float Before = Save->VehicleTune[Idx];
	Save->VehicleTune[Idx] = FMath::Clamp(FMath::RoundToFloat((Before + Delta) * 100.f) / 100.f, 0.f, 1.f);
	if (!FMath::IsNearlyEqual(Before, Save->VehicleTune[Idx]))
	{
		if (Player) Player->SetTuning(GetTuningFor(V));
		PlayUISound(TEXT("SFX_UIMove"), 0.55f);
	}
	else
	{
		PlayUISound(TEXT("SFX_UIMove"), 0.35f);
	}
}

void AFuelGameMode::ApplyTunePreset(int32 PresetIdx, bool bCycle)
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	int32 Idx = FMath::Clamp(PresetIdx, 0, FuelTune::PresetCount() - 1);
	if (bCycle)
	{
		const int32 Cur = FuelTune::MatchPreset(&Save->VehicleTune[V * FuelTune::NumSliders]);
		Idx = ((Cur < 0 ? -1 : Cur) + 1 + FuelTune::PresetCount()) % FuelTune::PresetCount();
	}
	float Vals[FuelTune::NumSliders];
	FuelTune::PresetValues(Idx, Vals);
	for (int32 i = 0; i < FuelTune::NumSliders; ++i) Save->VehicleTune[V * FuelTune::NumSliders + i] = Vals[i];
	if (Player) Player->SetTuning(GetTuningFor(V));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
	ShowBanner(FFuelLoc::Tf(TEXT("TUNING PRESET  //  %s"), *FuelTune::PresetName(Idx)), FFuelLoc::T(TEXT("APPLIED TO YOUR SETUP")), 1.5f, FLinearColor(0.22f, 0.86f, 1.f));
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] TUNE vehicle=%d preset=%s"), V, *FuelTune::PresetName(Idx));
}

void AFuelGameMode::ResetGarageTuning()
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	for (int32 i = 0; i < FuelTune::NumSliders; ++i) Save->VehicleTune[V * FuelTune::NumSliders + i] = FuelTune::DefaultNorm;
	if (Player) Player->SetTuning(GetTuningFor(V));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
	ShowBanner(FFuelLoc::T(TEXT("STOCK TUNING RESTORED")), FFuelLoc::Tf(TEXT("%s  //  FACTORY SETUP"), *FFuelLoc::T(FFuelVehicles::Get(V).Name)), 1.5f, FLinearColor(0.85f, 0.85f, 0.85f));
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] TUNE vehicle=%d reset to stock"), V);
}

void AFuelGameMode::CyclePartOption(int32 Slot, int32 Dir)
{
	if (!Save) return;
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Opts = FMath::Max(1, FuelParts::OptionCount(S));
	if (Opts <= 1) return; // single-option slots (stock parts) cannot be cycled here
	const int32 Cur = GetPartOption(V, S);
	SetPartOption(V, S, (Cur + Dir + Opts) % Opts);
	ApplyGarageSetupToShowroom();
	SaveProfile();
	PlayUISound(TEXT("SFX_UIMove"), 0.6f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] PART vehicle=%d slot=%s -> %s"), V, *FuelParts::SlotName(S), *FuelParts::OptionName(S, GetPartOption(V, S)));
}

void AFuelGameMode::ConfirmPartSlot(int32 Slot)
{
	if (!Save) return;
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Track = FuelParts::UpgradeTrackForSlot(S);
	if (Track >= 0)
	{
		TryBuyUpgrade(Track);
		ApplyGarageSetupToShowroom();
		return;
	}
	// pack slots (aero kit / body kit): confirm toggles to the next option
	if (FuelParts::OptionCount(S) > 1) CyclePartOption(S, 1);
}
