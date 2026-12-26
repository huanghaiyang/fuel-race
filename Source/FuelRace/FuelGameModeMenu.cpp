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

void AFuelGameMode::MenuInput(int32 DX, int32 DY, bool bConfirm, bool bBack)
{
	if (Flow == EFuelFlow::Loading) return; // P5: input locked while resources load / the world builds
	if (Flow == EFuelFlow::Countdown || Flow == EFuelFlow::Racing || Flow == EFuelFlow::FreeRide) return;

	switch (Page)
	{
	case EFuelPage::Root:
	{
		if (DY != 0)
		{
			RootIndex = (RootIndex + DY + 5) % 5;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			if (RootIndex == 0)
			{
				// P2: race entry now opens the location picker first (location -> track). Both pages are pure 2D,
				// so this works on the world-less title screen; the world only loads once a track is confirmed.
				Page = EFuelPage::Locations;
				LocationIndex = LocationOfEvent(FMath::Clamp(SelectedEvent, 0, FFuelEvents::Count() - 1));
				EventIndex = LocationEventAt(LocationIndex, 0);
				if (World) World->ShowRoute(EventIndex);
				ConfigureShowroom(false);
			}
			else if (RootIndex == 1)
			{
				// P5: free ride triggers the loading pipeline; StartFreeRide() runs when everything is ready.
				if (World && Player) StartFreeRide();
				else BeginLoading(EFuelLoadTarget::FreeRide);
			}
			else if (RootIndex == 2)
			{
				if (World && Player)
				{
					Page = EFuelPage::Garage;
					GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
					GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
					if (World) World->ShowRoute(-1);
					ConfigureShowroom(true);
				}
				else
				{
					// Showroom needs the world: open the garage page through the loading pipeline.
					GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
					GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
					BeginLoading(EFuelLoadTarget::Garage);
				}
			}
			else if (RootIndex == 3)
			{
				OpenOptions(false);
			}
			else
			{
				if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) PC->ConsoleCommand(TEXT("quit"));
			}
		}
		break;
	}
	case EFuelPage::Locations:
	{
		if (DY != 0)
		{
			LocationIndex = (LocationIndex + DY + 2) % 2;
			EventIndex = LocationEventAt(LocationIndex, 0);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			const int32 Loc = LocationIndex;
			const int32 Prev = EventIndex;
			Page = EFuelPage::Events;
			EventIndex = (LocationOfEvent(Prev) == Loc) ? Prev : LocationEventAt(Loc, 0);
			if (World) World->ShowRoute(EventIndex);
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
		}
		break;
	}
	case EFuelPage::Events:
	{
		// P2: events are filtered by the chosen location; left/right switches region, up/down picks the track.
		const int32 Loc = LocationOfEvent(EventIndex);
		const int32 Count = LocationEventCount(Loc);
		if (DY != 0)
		{
			int32 Slot = 0;
			for (int32 I = 0; I < Count; ++I) if (LocationEventAt(Loc, I) == EventIndex) Slot = I;
			Slot = (Slot + DY + Count) % Count;
			EventIndex = LocationEventAt(Loc, Slot);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		else if (DX != 0)
		{
			LocationIndex = (Loc + 1) % 2;
			EventIndex = LocationEventAt(LocationIndex, 0);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			// P26: confirming a track opens the pre-race setup page (time / weather / clouds / wind / tornado + START RACE)
			// instead of dropping straight into the event, so the environment menu is always seen before a race starts.
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			EnvRow = 0;
			Page = EFuelPage::EventEnv;
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			LocationIndex = LocationOfEvent(EventIndex);
			ReturnToMenu(EFuelPage::Locations);
		}
		break;
	}
	case EFuelPage::Garage:
	{
		if (DY != 0)
		{
			const int32 VC = FFuelVehicles::Count();
			GarageVehicle = (GarageVehicle + DY + VC) % VC;
			GarageColor = FMath::Clamp(GarageColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
			ConfigureShowroom(true);
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
		}
		if (DX != 0)
		{
			const int32 CC = FMath::Max(1, FFuelVehicles::Get(GarageVehicle).Colors.Num());
			GarageColor = (GarageColor + DX + CC) % CC;
			ConfigureShowroom(true);
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
		}
		if (bConfirm || bBack)
		{
			if (Save)
			{
				Save->SelectedVehicle = GarageVehicle;
				Save->SelectedColor = GarageColor;
			}
			SaveProfile();
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
		}
		break;
	}
	case EFuelPage::Tune:
	{
		// P16 Tuning Workshop: W/S select slider, A/D adjust, Tab preset, R stock reset, Enter/Esc back to garage.
		if (DY != 0)
		{
			TuneSlider = ((TuneSlider + DY) % FuelTune::NumSliders + FuelTune::NumSliders) % FuelTune::NumSliders;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (DX != 0) AdjustTuneSlider(DX * 0.05f);
		if (bConfirm || bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			Page = EFuelPage::Garage;
			ApplyGarageSetupToShowroom();
		}
		break;
	}
	case EFuelPage::Parts:
	{
		// P16 Parts bin: W/S select slot, A/D cycle option, Enter buy upgrade / toggle pack, Esc back.
		if (DY != 0)
		{
			PartsSlot = ((PartsSlot + DY) % FuelParts::Count + FuelParts::Count) % FuelParts::Count;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (DX != 0) CyclePartOption(PartsSlot, DX);
		if (bConfirm) ConfirmPartSlot(PartsSlot);
		if (bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			Page = EFuelPage::Garage;
		}
		break;
	}
	case EFuelPage::EventEnv:
	{
		// P16 Event Setup: W/S select row, A/D adjust the value, Enter cycle / reset / start, Esc back to events.
		const int32 Rows = EnvRowCount();
		if (DY != 0)
		{
			EnvRow = ((EnvRow + DY) % Rows + Rows) % Rows;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (DX != 0) AdjustEnvRow(EnvRow, DX);
		if (bConfirm) ConfirmEnvRow(EnvRow);
		if (bBack && Flow == EFuelFlow::Menu)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			Page = EFuelPage::Events;
		}
		break;
	}
	case EFuelPage::Pause:
	{
		if (DY != 0)
		{
			PauseIndex = (PauseIndex + DY + 4) % 4;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			if (PauseIndex == 0)
			{
				TogglePause();
			}
			else if (PauseIndex == 1)
			{
				StartEvent(SelectedEvent);
			}
			else if (PauseIndex == 2)
			{
				OpenOptions(true);
			}
			else
			{
				RootIndex = 0;
				ReturnToMenu(EFuelPage::Events);
			}
		}
		else if (bBack)
		{
			TogglePause();
		}
		break;
	}
	case EFuelPage::Options:
	{
		const int32 Rows = FFuelGraphics::RowCount;
		if (DY != 0)
		{
			OptionsIndex = (OptionsIndex + DY + Rows) % Rows;
			// Keep the selected row inside the scrolling window (12 rows visible at once).
			const int32 Visible = FFuelGraphics::VisibleRows;
			const int32 MaxScroll = FMath::Max(0, Rows - Visible);
			if (OptionsIndex == 0 && DY < 0) OptionsScroll = 0;
			else if (OptionsIndex == Rows - 1 && DY > 0) OptionsScroll = MaxScroll;
			else if (OptionsIndex < OptionsScroll) OptionsScroll = OptionsIndex;
			else if (OptionsIndex >= OptionsScroll + Visible) OptionsScroll = OptionsIndex - Visible + 1;
			OptionsScroll = FMath::Clamp(OptionsScroll, 0, MaxScroll);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		bool bChanged = false;
		bool bDisplayRow = false;
		if (DX != 0)
		{
			if (FFuelGraphics::AdjustRow(Save, OptionsIndex, DX))
			{
				bChanged = true;
				bDisplayRow = (OptionsIndex == FFuelGraphics::RowResolution || OptionsIndex == FFuelGraphics::RowWindowMode);
				PlayUISound(TEXT("SFX_UIMove"), 0.6f);
			}
			else
			{
				PlayUISound(TEXT("SFX_UIMove"), 0.42f);
			}
		}
		if (bConfirm && FFuelGraphics::RowConfirmable(OptionsIndex))
		{
			if (OptionsIndex == FFuelGraphics::RowReset)
			{
				FFuelGraphics::ResetDefaults(Save);
				bChanged = true;
				bDisplayRow = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			}
			else if (OptionsIndex == FFuelGraphics::RowPreset)
			{
				FFuelGraphics::CyclePreset(Save, 1);
				bChanged = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.65f);
			}
			else if (FFuelGraphics::RowConfirmToggles(OptionsIndex))
			{
				FFuelGraphics::AdjustRow(Save, OptionsIndex, 1);
				bChanged = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.65f);
			}
		}
		if (bChanged)
		{
			ApplyGraphicsFromOptions(bDisplayRow);
			SaveProfile();
		}
		if (bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			if (bOptionsFromPause)
			{
				Page = EFuelPage::Pause;
				PauseIndex = 2;
			}
			else
			{
				Page = EFuelPage::Root;
				RootIndex = 3;
			}
		}
		break;
	}
	case EFuelPage::Results:
	{
		if (bConfirm || bBack)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			RootIndex = bBack ? 0 : 0;
			ReturnToMenu(EFuelPage::Events);
		}
		break;
	}
	default:
		break;
	}
}

void AFuelGameMode::OpenOptions(bool bFromPause)
{
	bOptionsFromPause = bFromPause;
	Page = EFuelPage::Options;
	OptionsIndex = 0;
	OptionsScroll = 0;
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
}

void AFuelGameMode::ApplyGraphicsFromOptions(bool bDisplayRow)
{
	if (!Save) return;
	// Resolution / window-mode / reset rows may resize the window; capture tours keep their command-line size.
	const bool bDisplay = bDisplayRow && (!bAutoDemo || AutoMode == 5);
	FFuelGraphics::Apply(Save, bDisplay);
	ShowBanner(FFuelLoc::Tf(TEXT("QUALITY  //  %s"), *FFuelGraphics::PresetName(Save->QualityPreset)), FFuelGraphics::PresetDesc(Save->QualityPreset), 1.5f, FLinearColor(0.22f, 0.86f, 1.f));
}

void AFuelGameMode::CycleQualityPreset(int32 Dir)
{
	if (!Save) return;
	FFuelGraphics::CyclePreset(Save, Dir);
	FFuelGraphics::Apply(Save, false);
	SaveProfile();
	ShowBanner(FFuelLoc::Tf(TEXT("QUALITY  //  %s"), *FFuelGraphics::PresetName(Save->QualityPreset)), FFuelGraphics::PresetDesc(Save->QualityPreset), 1.6f, FLinearColor(0.22f, 0.86f, 1.f));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Quality preset cycled -> %s (shadow=%d view=%d fx=%d post=%d scale=%d%% mb=%d)"),
		*FFuelGraphics::PresetName(Save->QualityPreset), Save->ShadowQuality, Save->ViewDistanceQuality, Save->EffectsQuality, Save->PostProcessQuality, Save->ResolutionScale, Save->MotionBlur);
}

void AFuelGameMode::TogglePause()
{
	if (Flow == EFuelFlow::Racing)
	{
		Flow = EFuelFlow::Paused;
		Page = EFuelPage::Pause;
		PauseIndex = 0;
		if (Player) { Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		for (AFuelVehicle* AI : AIVehicles) { if (AI) { AI->SetControlsEnabled(false); AI->SetFrozen(true); } }
		PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	}
	else if (Flow == EFuelFlow::Paused)
	{
		Flow = EFuelFlow::Racing;
		Page = EFuelPage::Events;
		PauseIndex = 0;
		if (Player) { Player->SetFrozen(false); Player->SetControlsEnabled(true); }
		for (AFuelVehicle* AI : AIVehicles) { if (AI) { AI->SetFrozen(false); AI->SetControlsEnabled(true); } }
		PlayUISound(TEXT("SFX_UIBack"), 0.6f);
	}
}

void AFuelGameMode::ResetPlayerToTrack()
{
	if (Player && Flow == EFuelFlow::Racing)
	{
		Player->RecoverToTrack(true);
		WrongWayTime = 0.f;
		ShowBanner(FFuelLoc::T(TEXT("VEHICLE RECOVERED")), FFuelLoc::T(TEXT("RESET TO ROUTE  //  +1 RESET")), 1.3f, FLinearColor(0.85f, 0.85f, 0.85f));
		PlayUISound(TEXT("SFX_UIBack"), 0.55f);
	}
	else if (Player && Flow == EFuelFlow::FreeRide)
	{
		Player->RecoverToTrack(false);
		ShowBanner(FFuelLoc::T(TEXT("VEHICLE RECOVERED")), FFuelLoc::T(TEXT("RESET TO NEAREST ROUTE POINT")), 1.5f, FLinearColor(0.85f, 0.85f, 0.85f));
		PlayUISound(TEXT("SFX_UIBack"), 0.55f);
	}
}

FString AFuelGameMode::GetRootLabel(int32 Index) const
{
	switch (Index)
	{
	case 0: return FFuelLoc::T(TEXT("EVENTS  //  CAREER"));
	case 1: return FFuelLoc::T(TEXT("FREE RIDE  //  OPEN WORLD"));
	case 2: return FFuelLoc::T(TEXT("GARAGE  //  VEHICLES & PAINT"));
	case 3: return FFuelLoc::T(TEXT("OPTIONS  //  GRAPHICS & DISPLAY"));
	case 4: return FFuelLoc::T(TEXT("QUIT TO DESKTOP"));
	default: return TEXT("");
	}
}

FString AFuelGameMode::GetPauseLabel(int32 Index) const
{
	switch (Index)
	{
	case 0: return FFuelLoc::T(TEXT("RESUME EVENT"));
	case 1: return FFuelLoc::T(TEXT("RESTART EVENT"));
	case 2: return FFuelLoc::T(TEXT("GRAPHICS & DISPLAY"));
	case 3: return FFuelLoc::T(TEXT("ABANDON TO EVENTS"));
	default: return TEXT("");
	}
}

void AFuelGameMode::MenuAuxKey(int32 Key)
{
	if (Flow != EFuelFlow::Menu) return;
	// Key: 0 = T (Garage -> Tuning Workshop, Events -> Event Setup), 1 = P (Garage -> Parts bin),
	//      2 = Tab (cycle preset / part option), 3 = R (reset tuning / reset environment).
	switch (Page)
	{
	case EFuelPage::Garage:
		if (Key == 0)
		{
			TuneSlider = 0;
			Page = EFuelPage::Tune;
			ApplyGarageSetupToShowroom();
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		}
		else if (Key == 1)
		{
			PartsSlot = 0;
			Page = EFuelPage::Parts;
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		}
		break;
	case EFuelPage::Tune:
		if (Key == 2) ApplyTunePreset(0, true);
		else if (Key == 3) ResetGarageTuning();
		break;
	case EFuelPage::Parts:
		if (Key == 2) CyclePartOption(PartsSlot, 1);
		break;
	case EFuelPage::Events:
		if (Key == 0)
		{
			EnvRow = 0;
			Page = EFuelPage::EventEnv;
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		}
		break;
	case EFuelPage::EventEnv:
		if (Key == 3)
		{
			Save->bEnvCustom = false;
			Save->EnvCloudBias = 0.f;
			Save->EnvWindScale = 1.f;
			Save->EnvTornado = 1;
			Save->EnvTimeScale = 1.f;
			ApplyEventEnvPreview(false); // P28: fade back gradually
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
		}
		break;
	default:
		break;
	}
}
