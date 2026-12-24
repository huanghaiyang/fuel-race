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
#include "FuelAutoDemoPad.h"


// ---------------------------------------------------------------------------------------------
// Automated capture / QA tour (-AutoDemo [-AutoMode=race|free] [-AutoEvent=N] [-AutoShotDir=...])
// ---------------------------------------------------------------------------------------------




	// P16 tour (`-AutoDemo -AutoMode=20|garage2`): Event Setup (time / weather / clouds / wind / tornado), then the
	// garage tuning workshop (preset + slider adjust), parts bin (lightweight aero pack hides the roof kit), then starts
	// the event with the custom environment to prove the setup reaches the world.
void AFuelGameMode::AutoDemoGarage2(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
		for (int32 i = 0; i < FuelTune::NumSliders; ++i) Save->VehicleTune[GarageVehicle * FuelTune::NumSliders + i] = FuelTune::DefaultNorm;
		for (int32 s = 0; s < FuelParts::Count; ++s) SetPartOption(GarageVehicle, s, 0);
		Save->bEnvCustom = false; Save->EnvCloudBias = 0.f; Save->EnvWindScale = 1.f; Save->EnvTornado = 1;
		Page = EFuelPage::Root; RootIndex = 0; Flow = EFuelFlow::Menu; LocationIndex = 0; EventIndex = 0;
		ConfigureShowroom(false);
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Garage2QA start: partAssembled=%d partComponents=%d"), Player && Player->IsPartAssembled() ? 1 : 0, Player ? Player->GetPartComponentCount() : 0);
		return;
	}
	if (Flow == EFuelFlow::Countdown || Flow == EFuelFlow::Racing)
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 0 && Flow == EFuelFlow::Racing && AutoStageTime >= 1.0f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] Garage2QA race start: hour=%.2f weather=%d sunElev=%.1f"), World ? World->GetTimeOfDayHours() : -1.f, World ? (int32)World->GetWeather() : -1, World ? World->GetSunElevationDeg() : 0.f);
			TakeShot(TEXT("G14_Race_EnvApplied")); ++AutoShotIdx;
		}
		else if (AutoShotIdx == 1 && AutoStageTime >= 4.4f)
		{
			TakeShot(TEXT("G15_Race_EnvApplied_2")); ++AutoShotIdx;
		}
		else if (AutoShotIdx >= 2 && AutoStageTime >= 6.2f)
		{
			ExitAutoDemo();
		}
		return;
	}
	AutoStageTime += Dt;
	switch (AutoShotIdx)
	{
	case 0: if (AutoStageTime >= 1.4f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Root -> Locations
	case 1: if (AutoStageTime >= 2.2f) { TakeShot(TEXT("G01_Locations")); ++AutoShotIdx; } break;
	case 2: if (AutoStageTime >= 2.8f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Locations -> Events
	case 3: if (AutoStageTime >= 3.8f) { TakeShot(TEXT("G02_Events")); ++AutoShotIdx; } break;
	case 4: if (AutoStageTime >= 4.4f) { MenuAuxKey(0); ++AutoShotIdx; } break;                   // T -> Event Setup
	case 5: if (AutoStageTime >= 5.4f) { TakeShot(TEXT("G03_EventSetup_EventDefault")); ++AutoShotIdx; } break;
	case 6:
		if (AutoStageTime >= 6.0f)
		{
			// custom environment: golden-hour sandstorm, heavier cloud deck, stronger wind
			Save->bEnvCustom = true;
			Save->EnvHour = 17.1f;
			Save->EnvWeather = static_cast<int32>(EFuelWeather::Sandstorm);
			Save->EnvCloudBias = 0.1f;
			Save->EnvWindScale = 1.2f;
			Save->EnvTornado = 1;
			ApplyEventEnvPreview(true);
			++AutoShotIdx;
		}
		break;
	case 7: if (AutoStageTime >= 7.2f) { TakeShot(TEXT("G04_EventSetup_Custom")); ++AutoShotIdx; } break;
	case 8: if (AutoStageTime >= 7.8f) { EnvRow = 4; MenuInput(0, 0, true, false); ++AutoShotIdx; } break; // TORNADO standard -> strong
	case 9: if (AutoStageTime >= 9.0f) { TakeShot(TEXT("G05_EventSetup_StrongTornado")); ++AutoShotIdx; } break;
	case 10: if (AutoStageTime >= 9.6f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;   // back -> Events
	case 11: if (AutoStageTime >= 10.4f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Locations
	case 12: if (AutoStageTime >= 11.2f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Root
	case 13: if (AutoStageTime >= 11.8f) { MenuInput(0, 1, false, false); MenuInput(0, 1, false, false); MenuInput(0, 0, true, false); ++AutoShotIdx; } break; // Root -> Garage
	case 14: if (AutoStageTime >= 13.2f) { TakeShot(TEXT("G06_Garage_Stock")); ++AutoShotIdx; } break;
	case 15: if (AutoStageTime >= 13.8f) { MenuAuxKey(0); ++AutoShotIdx; } break;                 // T -> Tuning Workshop
	case 16: if (AutoStageTime >= 14.8f) { TakeShot(TEXT("G07_Tune_Stock")); ++AutoShotIdx; } break;
	case 17: if (AutoStageTime >= 15.4f) { MenuAuxKey(2); ++AutoShotIdx; } break;                 // Tab -> next preset (DUNE SPRINT)
	case 18: if (AutoStageTime >= 16.4f) { TakeShot(TEXT("G08_Tune_PresetDuneSprint")); ++AutoShotIdx; } break;
	case 19: if (AutoStageTime >= 17.0f) { TuneSlider = 4; AdjustTuneSlider(-0.10f); TuneSlider = 0; AdjustTuneSlider(0.10f); ++AutoShotIdx; } break;
	case 20: if (AutoStageTime >= 18.0f) { TakeShot(TEXT("G09_Tune_Adjusted")); ++AutoShotIdx; } break;
	case 21: if (AutoStageTime >= 18.6f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Garage
	case 22: if (AutoStageTime >= 19.2f) { MenuAuxKey(1); ++AutoShotIdx; } break;                 // P -> Parts bin
	case 23: if (AutoStageTime >= 20.2f) { TakeShot(TEXT("G10_Parts_Bin")); ++AutoShotIdx; } break;
	case 24: if (AutoStageTime >= 20.8f) { PartsSlot = FuelParts::AeroKit; MenuInput(1, 0, false, false); ++AutoShotIdx; } break; // -> LIGHTWEIGHT pack
	case 25: if (AutoStageTime >= 21.8f) { TakeShot(TEXT("G11_Parts_Lightweight")); ++AutoShotIdx; } break;
	case 26: if (AutoStageTime >= 22.4f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Garage
	case 27: if (AutoStageTime >= 23.6f) { TakeShot(TEXT("G12_Garage_LightweightPack")); ++AutoShotIdx; } break;
	case 28: if (AutoStageTime >= 24.2f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // Garage -> Root
	case 29: if (AutoStageTime >= 24.6f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Root -> Locations
	case 30: if (AutoStageTime >= 25.0f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Locations -> Events
	case 31: if (AutoStageTime >= 25.4f) { MenuAuxKey(0); ++AutoShotIdx; } break;                 // T -> Event Setup
	case 32: if (AutoStageTime >= 25.8f) { EnvRow = EnvRowCount() - 1; ++AutoShotIdx; } break;    // highlight START RACE
	case 33: if (AutoStageTime >= 26.6f) { TakeShot(TEXT("G13_EventSetup_ReadyToStart")); ++AutoShotIdx; } break;
	case 34:
		if (AutoStageTime >= 27.2f)
		{
			const FVehicleTuning Tn = GetTuningFor(GarageVehicle);
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] Garage2QA start race: tuning power=%.2f top=%.2f grip=%.2f steer=%.2f ride=%+.1fcm spring=%.2f arb=%.2f boost=%.2f mass=%.3f aero=%d env(custom=%d hour=%.2f weather=%d cloud=%+.1f wind=%.1f tornado=%d)"),
				Tn.Power, Tn.TopSpeed, Tn.Grip, Tn.Steering, Tn.RideHeightCm, Tn.SpringRate, Tn.AntiRoll, Tn.Boost, Tn.MassScale,
				GetPartOption(GarageVehicle, FuelParts::AeroKit), Save->bEnvCustom ? 1 : 0, Save->EnvHour, Save->EnvWeather, Save->EnvCloudBias, Save->EnvWindScale, Save->EnvTornado);
			MenuInput(0, 0, true, false); // confirm START RACE -> StartEvent(EventIndex)
			// Hand over to the race-capture branch above (Flow == Countdown/Racing): restart its shot counter/timer.
			AutoShotIdx = 0; AutoStageTime = 0.f;
		}
		break;
	default: break;
	}
	return;
}

	// P5: deferred-boot tour (`-AutoDemo -AutoMode=16|boot`): proves the title/location/event menus run with NO world
	// (World == nullptr), then walks the loading pipeline (registry -> async prefetch -> stepwise world build ->
	// spawn -> ready gate) and captures the loading screen, then confirms the race starts with a ready world.
void AFuelGameMode::AutoDemoBoot(float Dt)
{
	if (AutoStage == 0) { AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0; UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA start: world=%d player=%d"), World ? 1 : 0, Player ? 1 : 0); return; }
	if (AutoStage == 1)
	{
		AutoStageTime += Dt;
		switch (AutoShotIdx)
		{
		case 0: if (AutoStageTime >= 2.2f) { UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA title shot: world=%d player=%d"), World ? 1 : 0, Player ? 1 : 0); TakeShot(TEXT("B01_Title_NoWorld")); ++AutoShotIdx; } break;
		case 1: if (AutoStageTime >= 3.3f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
		case 2: if (AutoStageTime >= 4.9f) { TakeShot(TEXT("B02_Locations_NoWorld")); ++AutoShotIdx; } break;
		case 3: if (AutoStageTime >= 5.8f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
		case 4: if (AutoStageTime >= 7.4f) { TakeShot(TEXT("B03_Events_NoWorld")); ++AutoShotIdx; } break;
		case 5: if (AutoStageTime >= 8.3f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
		default: break;
		}
		if (AutoShotIdx >= 6 && Flow == EFuelFlow::Loading)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA loading started t=%.2f world=%d"), AutoStageTime, World ? 1 : 0);
			AutoStage = 2; AutoShotIdx = 0; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 2)
	{
		if (AutoShotIdx == 0 && LoadShownProgress >= 0.12f) { TakeShot(TEXT("B04_Loading_Assets")); ++AutoShotIdx; }
		else if (AutoShotIdx == 1 && LoadShownProgress >= 0.62f) { TakeShot(TEXT("B05_Loading_World")); ++AutoShotIdx; }
		else if (AutoShotIdx == 2 && LoadShownProgress >= 0.93f) { TakeShot(TEXT("B06_Loading_Ready")); ++AutoShotIdx; }
		else if (AutoShotIdx == 3 && Flow == EFuelFlow::Countdown && IsCountdownWarmup())
		{
			// P7: loading screen still covers the start-grid view while the entry gate drains/during render settle
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA warmup shot: gate jobs=%d stage=%d resourcesReady=%d"), GetEntryGateJobs(), GateStage, IsEntryResourcesReady() ? 1 : 0);
			TakeShot(TEXT("B06b_Warmup_TrackView"));
			++AutoShotIdx;
		}
		if (Flow == EFuelFlow::Countdown && IsCountdownArmed())
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA loading finished: flow=%d world=%d player=%d shots=%d"), (int32)Flow, World ? 1 : 0, Player ? 1 : 0, AutoShotIdx);
			AutoStage = 3; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.5f) { TakeShot(TEXT("B07_Race_Ready")); AutoStage = 4; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 4)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.6f) ExitAutoDemo();
		return;
	}
	return;
}

	// P2: scripted location -> event menu walk (verifies the two-step flow + the new UI pages with real screenshots).
void AFuelGameMode::AutoDemoMenuTour(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		Page = EFuelPage::Root; RootIndex = 0; Flow = EFuelFlow::Menu; LocationIndex = 0; EventIndex = 0;
		ConfigureShowroom(false);
		return;
	}
	AutoStageTime += Dt;
	switch (AutoShotIdx)
	{
	case 0: if (AutoStageTime >= 1.6f) { TakeShot(TEXT("M01_Root")); AutoShotIdx++; } break;
	case 1: if (AutoStageTime >= 2.3f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break;
	case 2: if (AutoStageTime >= 4.0f) { TakeShot(TEXT("M02_Locations_Sinai")); AutoShotIdx++; } break;
	case 3: if (AutoStageTime >= 4.7f) { MenuInput(0, 1, false, false); AutoShotIdx++; } break;
	case 4: if (AutoStageTime >= 6.3f) { TakeShot(TEXT("M03_Locations_Prime")); AutoShotIdx++; } break;
	case 5: if (AutoStageTime >= 7.0f) { MenuInput(0, 1, false, false); MenuInput(0, 0, true, false); AutoShotIdx++; } break;
	case 6: if (AutoStageTime >= 8.8f) { TakeShot(TEXT("M04_Events_Sinai")); AutoShotIdx++; } break;
	case 7: if (AutoStageTime >= 9.5f) { MenuInput(0, 1, false, false); AutoShotIdx++; } break;
	case 8: if (AutoStageTime >= 11.1f) { TakeShot(TEXT("M05_Events_Sinai_2")); AutoShotIdx++; } break;
	case 9: if (AutoStageTime >= 11.8f) { MenuInput(1, 0, false, false); AutoShotIdx++; } break;
	case 10: if (AutoStageTime >= 13.4f) { TakeShot(TEXT("M06_Events_Prime")); AutoShotIdx++; } break;
	case 11: if (AutoStageTime >= 14.2f) { MenuInput(0, 0, false, true); AutoShotIdx++; } break;
	case 12: if (AutoStageTime >= 15.9f) { TakeShot(TEXT("M07_Locations_Back")); AutoShotIdx++; } break;
	case 13: if (AutoStageTime >= 17.5f) { ExitAutoDemo(); AutoShotIdx++; } break;
	default: break;
	}
	return;
}

	// UI + gamepad tour: options page driven by a synthetic XInput pad, then a gamepad-driven Free Ride.
void AFuelGameMode::AutoDemoUI(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0;
		FFuelGraphics::ResetDefaults(Save);
		FFuelGraphics::Apply(Save, true);
		// Keep the profile's language in sync with the running UI (-Lang= override or the saved choice).
		Save->Language = FFuelLoc::GetLanguage();
		SaveProfile();
		Page = EFuelPage::Root;
		RootIndex = 0;
		Flow = EFuelFlow::Menu;
		ConfigureShowroom(false);
		bAutoPadActive = true;
		AutoPadRaw = FFuelPadRaw();
		return;
	}
	AutoStageTime += Dt;
	bAutoPadActive = true;
	AutoPadRaw = FuelAutoPad::BuildAutoUiPad(AutoStageTime);
	struct FUiShot { float T; const TCHAR* Name; };
	static const FUiShot Shots[] =
	{
		{ 1.70f, TEXT("UI01_Root_Keyboard") },
		{ 3.60f, TEXT("UI02_Root_Gamepad") },
		{ 7.30f, TEXT("UI03_Options_High") },
		{ 12.30f, TEXT("UI04_Options_Low") },
		{ 14.80f, TEXT("UI05_Options_Ultra") },
		{ 20.80f, TEXT("UI06_Options_Windowed") },
		{ 24.85f, TEXT("UI12_Options_Advanced") },
		{ 30.60f, TEXT("UI13_Options_AdvancedOff") },
		{ 40.50f, TEXT("UI07_FreeRide_GamepadDrive") },
		{ 43.20f, TEXT("UI08_Root_AfterGamepad") },
		{ 52.80f, TEXT("UI09_Pause_Gamepad") },
		{ 55.80f, TEXT("UI10_Options_FromPause") },
		{ 58.50f, TEXT("UI11_Race_GamepadHud") },
	};
	const int32 ShotCount = UE_ARRAY_COUNT(Shots);
	if (AutoShotIdx < ShotCount && AutoStageTime >= Shots[AutoShotIdx].T)
	{
		TakeShot(Shots[AutoShotIdx].Name);
		AutoShotIdx++;
	}
	if (AutoStageTime > 59.5f)
	{
		ExitAutoDemo();
	}
	return;
}

	// P15 HUD redesign capture tour (`-AutoDemo -AutoMode=hud`): countdown -> GO banner -> racing cluster -> checkpoint edge flash -> results card.
void AFuelGameMode::AutoDemoHud(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (Flow == EFuelFlow::Loading || !Player) return;
	AutoStageTime += Dt;
	if (AutoPhase == 0)
	{
		if (Flow == EFuelFlow::Countdown && AutoStageTime >= 0.75f) { TakeShot(TEXT("HUD01_Countdown")); AutoPhase = 1; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 1)
	{
		if (Flow == EFuelFlow::Racing && BannerTime > 0.f && BannerTime <= BannerDuration - 0.18f) { TakeShot(TEXT("HUD02_GoBanner")); AutoPhase = 2; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 2)
	{
		if (AutoStageTime >= 4.5f) { TakeShot(TEXT("HUD03_Racing")); Player->CheckpointFlash = 0.95f; AutoPhase = 3; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 3)
	{
		if (AutoStageTime >= 0.14f) { TakeShot(TEXT("HUD04_CheckpointFlash")); AutoPhase = 4; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 4)
	{
		if (AutoStageTime >= 0.8f) { FinishRaceForPlayer(); AutoPhase = 5; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 5)
	{
		if (AutoStageTime >= 1.1f) { TakeShot(TEXT("HUD05_Results")); AutoPhase = 6; AutoStageTime = 0.f; }
	}
	else if (AutoStageTime >= 0.5f) { ExitAutoDemo(); }
	return;
}
