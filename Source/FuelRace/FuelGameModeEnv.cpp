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

FFuelEventEnv AFuelGameMode::BuildEventEnv() const
{
	FFuelEventEnv E;
	if (!Save) return E;
	E.bCustom = Save->bEnvCustom;
	E.Hour = FMath::Clamp(Save->EnvHour, 0.f, 23.75f);
	E.Weather = static_cast<EFuelWeather>(FMath::Clamp(Save->EnvWeather, 0, 3));
	E.CloudBias = FMath::Clamp(Save->EnvCloudBias, -0.4f, 0.5f);
	E.WindScale = FMath::Clamp(Save->EnvWindScale, 0.5f, 1.5f);
	E.Tornado = FMath::Clamp(Save->EnvTornado, 0, 2);
	E.TimeScale = FMath::Clamp(Save->EnvTimeScale, 0.f, 32.f);
	return E;
}

float AFuelGameMode::GetEventDefaultHour(int32 EventIdx) const
{
	if (FFuelTracks::IsSinaiEvent(EventIdx))
	{
		switch (EventIdx)
		{
		case 0: return 8.4f;    // Sinai Rally Raid: clear desert morning
		case 3: return 6.15f;   // Sinai Endurance: sunrise
		case 4: return 12.3f;   // Sinai Sprint Cup: high noon
		case 5: return 16.6f;   // Khamsin Rush: golden-hour sandstorm
		default: return 8.4f;
		}
	}
	return World ? World->GetTimeOfDayHours() : 10.f;
}

void AFuelGameMode::ApplyEventEnvPreview(bool bInstant)
{
	if (!World || !Save) return;
	const FFuelEventEnv E = BuildEventEnv();
	const int32 EI = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	World->SetEnvOverride(E.CloudBias, E.WindScale, E.Tornado);
	// P28: day-cycle speed set on the Event Setup screen (0 = frozen clock, 1 = normal, up to 32x)
	World->SetEnvTimeScale(E.bCustom ? E.TimeScale : 1.f);
	if (E.bCustom)
	{
		World->SetTimeOfDayHours(E.Hour);
		World->SetWeather(E.Weather, bInstant);
	}
	else
	{
		World->SetTimeOfDayHours(GetEventDefaultHour(EI));
		World->SetWeather(Def.Weather, bInstant);
	}
}

void AFuelGameMode::AdjustEnvRow(int32 Row, int32 Dir)
{
	if (!Save) return;
	const int32 EI = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	// First manual edit seeds the custom override from the event's signature environment.
	auto SeedCustom = [&]()
	{
		if (Save->bEnvCustom) return;
		Save->bEnvCustom = true;
		Save->EnvHour = GetEventDefaultHour(EI);
		Save->EnvWeather = static_cast<int32>(Def.Weather);
		Save->EnvCloudBias = 0.f;
		Save->EnvWindScale = 1.f;
		Save->EnvTornado = 1;
		Save->EnvTimeScale = 1.f;
	};
	switch (Row)
	{
	case 0: // TIME (0.25 h steps)
		SeedCustom();
		Save->EnvHour = FMath::Fmod(Save->EnvHour + Dir * 0.25f + 24.f, 24.f);
		break;
	case 1: // WEATHER
		SeedCustom();
		Save->EnvWeather = ((Save->EnvWeather + Dir) % 4 + 4) % 4;
		break;
	case 2: // CLOUDS (coverage bias, 0.1 steps)
		SeedCustom();
		Save->EnvCloudBias = FMath::Clamp(FMath::RoundToFloat((Save->EnvCloudBias + Dir * 0.1f) * 10.f) / 10.f, -0.4f, 0.5f);
		break;
	case 3: // WIND (multiplier, 0.1 steps)
		SeedCustom();
		Save->EnvWindScale = FMath::Clamp(FMath::RoundToFloat((Save->EnvWindScale + Dir * 0.1f) * 10.f) / 10.f, 0.5f, 1.5f);
		break;
	case 4: // TORNADO (0 off / 1 standard / 2 strong)
		SeedCustom();
		Save->EnvTornado = ((Save->EnvTornado + Dir) % 3 + 3) % 3;
		break;
	case 5: // TIME SPEED (day-cycle multiplier: PAUSED, 1x, 2x, 4x, 8x, 16x, 32x)
		SeedCustom();
		{
			const int32 Cur = FuelEnv::TimeScaleStepIndex(Save->EnvTimeScale);
			const int32 N = FuelEnv::TimeScaleStepCount();
			const int32 Next = ((Cur + Dir) % N + N) % N;
			Save->EnvTimeScale = FuelEnv::TimeScaleStep(Next);
		}
		break;
	default:
		return;
	}
	PlayUISound(TEXT("SFX_UIMove"), 0.55f);
	// P28: preview changes fade in gradually (weather front rolling in, sandstorm ramping up) instead of snapping
	ApplyEventEnvPreview(false);
}

void AFuelGameMode::ConfirmEnvRow(int32 Row)
{
	if (!Save) return;
	if (Row >= 0 && Row <= 5)
	{
		AdjustEnvRow(Row, 1);
	}
	else if (Row == 6)
	{
		// RESET: back to the event's signature time + weather
		Save->bEnvCustom = false;
		Save->EnvCloudBias = 0.f;
		Save->EnvWindScale = 1.f;
		Save->EnvTornado = 1;
		Save->EnvTimeScale = 1.f;
		ApplyEventEnvPreview(false);
		SaveProfile();
		PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		ShowBanner(FFuelLoc::T(TEXT("ENVIRONMENT RESET")), FFuelLoc::T(TEXT("EVENT SIGNATURE TIME & WEATHER RESTORED")), 1.6f, FLinearColor(0.22f, 0.86f, 1.f));
	}
	else if (Row == 7)
	{
		// START: commit the setup and enter the event (through the loading pipeline when no world exists yet)
		SaveProfile();
		PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
		EventIndex = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
		if (World && Player) StartEvent(EventIndex);
		else BeginLoading(EFuelLoadTarget::Event);
	}
}
