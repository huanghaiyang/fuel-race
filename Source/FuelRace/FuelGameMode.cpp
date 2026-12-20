#include "FuelGameMode.h"
#include "FuelWorld.h"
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

namespace
{
	int32 CountSetBits(int32 Value)
	{
		int32 C = 0;
		for (int32 i = 0; i < 16; ++i) { if (Value & (1 << i)) ++C; }
		return C;
	}

	const TCHAR* GDriverNames[3] = { TEXT("K. VOLKOV"), TEXT("S. ROURKE"), TEXT("M. ADEYEMI") };
	const int32 GDriverVehicles[3] = { 0, 2, 1 };
	const float GDriverSkill[3] = { 0.915f, 0.975f, 1.025f };
}

float AFuelGameMode::GetWeatherGrip() const { return World ? World->GetWeatherGrip() : 1.f; }
float AFuelGameMode::GetHeadlightFactor() const { return World ? World->GetHeadlightFactor() : 0.f; }
FVector AFuelGameMode::GetWindVector() const { return World ? World->GetWindVectorCm() : FVector::ZeroVector; }

AFuelGameMode::AFuelGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AFuelPlayerController::StaticClass();
	bStartPlayersAsSpectators = true;
	HUDClass = AFuelHUD::StaticClass();
}

void AFuelGameMode::BeginPlay()
{
	Super::BeginPlay();

	const TCHAR* Cmd = FCommandLine::Get();
	bAutoDemo = FParse::Param(Cmd, TEXT("AutoDemo"));
	FString ModeStr;
	if (FParse::Value(Cmd, TEXT("AutoMode="), ModeStr))
	{
		ModeStr = ModeStr.ToLower();
		if (ModeStr == TEXT("race")) AutoMode = 1;
		else if (ModeStr == TEXT("free")) AutoMode = 2;
		else if (ModeStr == TEXT("sinai")) AutoMode = 3;
		else if (ModeStr == TEXT("photo")) AutoMode = 4;
		else if (ModeStr == TEXT("ui")) AutoMode = 5;
		else AutoMode = 0;
	}
	FParse::Value(Cmd, TEXT("AutoEvent="), AutoEvent);
	FParse::Value(Cmd, TEXT("AutoRaceTime="), AutoRaceCaptureTime);
	AutoEvent = FMath::Clamp(AutoEvent, 0, FMath::Max(0, FFuelEvents::Count() - 1));
	AutoRaceCaptureTime = FMath::Clamp(AutoRaceCaptureTime, 6.f, 400.f);
	if (bAutoDemo)
	{
		AutoShotDir = FPaths::ProjectDir() / TEXT("Screenshots");
		FString DirArg;
		if (FParse::Value(Cmd, TEXT("AutoShotDir="), DirArg)) AutoShotDir = DirArg;
		AutoShotDir = FPaths::ConvertRelativePathToFull(AutoShotDir);
		IFileManager::Get().MakeDirectory(*AutoShotDir, true);
		SaveSlotName = TEXT("FuelProfile_Auto");
		// Keep engine notices ("Preparing shaders…") out of the automatic capture frames.
		if (APlayerController* AutoPC = GetWorld()->GetFirstPlayerController()) AutoPC->ConsoleCommand(TEXT("DisableAllScreenMessages"), false);
	}

	// Load or create profile
	Save = Cast<UFuelSaveGame>(UGameplayStatics::LoadGameFromSlot(SaveSlotName, 0));
	if (!Save)
	{
		Save = Cast<UFuelSaveGame>(UGameplayStatics::CreateSaveGameObject(UFuelSaveGame::StaticClass()));
	}
	const int32 EventCount = FFuelEvents::Count();
	if (Save->BestTimes.Num() != EventCount) Save->BestTimes.Init(-1.f, EventCount);
	if (Save->Medals.Num() != EventCount) Save->Medals.Init(0, EventCount);
	Save->SelectedVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
	GarageVehicle = Save->SelectedVehicle;
	GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);

	// Graphics / display profile. Captures always run on a fixed preset at the command-line resolution
	// so screenshots stay deterministic: the Sinai photo tour (AutoMode 4) renders on ULTRA for the hero
	// shots, every other automated capture runs on HIGH. The interactive game restores the player's saved setup.
	if (bAutoDemo && AutoMode != 5)
	{
		FFuelGraphics::ResetDefaults(Save);
		if (AutoMode == 4) FFuelGraphics::CyclePreset(Save, 1); // HIGH -> ULTRA
		FFuelGraphics::Apply(Save, false);
	}
	else
	{
		const bool bUpgraded = FFuelGraphics::EnsureValid(Save);
		FFuelGraphics::Apply(Save, !bAutoDemo || AutoMode == 5);
		if (bUpgraded) SaveProfile();
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Graphics profile loaded (upgraded=%d preset=%s)"), bUpgraded ? 1 : 0, *FFuelGraphics::PresetName(Save->QualityPreset));
	}

	// UI language: -Lang=en / -Lang=zh overrides everything; automated capture tours default to English so
	// their screenshots stay deterministic; the interactive game follows the saved profile / system locale.
	const int32 CmdLang = FFuelLoc::ParseCommandLineLanguage();
	if (CmdLang >= 0) FFuelLoc::SetLanguage(CmdLang);
	else if (bAutoDemo && AutoMode >= 1 && AutoMode <= 4) FFuelLoc::SetLanguage(FFuelLoc::EN);
	else FFuelLoc::SetLanguage(Save->Language >= 0 ? Save->Language : FFuelLoc::DetectSystemLanguage());
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Language: %s (cmd=%d profile=%d)"), *FFuelLoc::LanguageName(FFuelLoc::GetLanguage()), CmdLang, Save->Language);

	// Build the open world
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World = GetWorld()->SpawnActor<AFuelWorld>(AFuelWorld::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp);

	// Spawn the player vehicle in the showroom
	const FVector ShowPos = GetShowcasePos();
	const FVector Forward = GetShowcaseForward();
	Player = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(ShowPos.X, ShowPos.Y, 20000.f), FRotator::ZeroRotator, Sp);
	if (Player)
	{
		Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent);
		Player->PlaceAtWorld(ShowPos, Forward, true);
		Player->SetShowroomMode(true, false);
		Player->SetControlsEnabled(false);
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (PC->GetPawn() != Player) PC->Possess(Player);
			PC->SetViewTarget(Player);
		}
	}
	SpawnAIVehicles();

	// Initial state: title screen over the hub showcase
	Flow = EFuelFlow::Menu;
	Page = EFuelPage::Root;
	RootIndex = 0;
	if (World)
	{
		World->ShowRoute(-1);
		World->SetWeather(EFuelWeather::Clear, true);
		World->SetCachesVisible(false);
		World->SetCheckpointMarker(0, 0, false);
	}
	ConfigureShowroom(false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] GameMode ready. Events=%d Vehicles=%d"), EventCount, FFuelVehicles::Count());
}

void AFuelGameMode::SpawnAIVehicles()
{
	if (!GetWorld()) return;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 i = 0; i < 3; ++i)
	{
		AFuelVehicle* V = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(0.f, 0.f, 20000.f), FRotator::ZeroRotator, Sp);
		if (!V) continue;
		V->SetAIControlled(true);
		V->ConfigureVehicle(GDriverVehicles[i], i % 3, true, GDriverNames[i], GDriverSkill[i], SelectedEvent);
		V->SetShowroomMode(false);
		V->SetControlsEnabled(false);
		V->SetFrozen(true);
		V->SetActorHiddenInGame(true);
		V->SetActorTickEnabled(false);
		V->PlaceAtWorld(GetShowcasePos() + FVector(i * 900.f, -1500.f, 0.f), GetShowcaseForward(), false);
		AIVehicles.Add(V);
	}
}

FVector AFuelGameMode::GetShowcasePos() const
{
	const FVector H0 = FFuelTracks::ControlPosCm(0, 0);
	const FVector D0 = FFuelTracks::ControlDir(0, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	return H0 + R0 * 2700.f + D0 * 150.f;
}

FVector AFuelGameMode::GetShowcaseForward() const
{
	return FFuelTracks::ControlDir(0, 0);
}

void AFuelGameMode::ConfigureShowroom(bool bGarageOrbit)
{
	if (!Player) return;
	if (!bGarageOrbit)
	{
		GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : GarageVehicle;
		GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : GarageColor;
	}
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetAutoPilot(false);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent);
	Player->PlaceAtWorld(GetShowcasePos(), GetShowcaseForward(), true);
	Player->SetShowroomMode(true, bGarageOrbit);
	Player->SetControlsEnabled(false);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
}

void AFuelGameMode::PlayUISound(const TCHAR* SoundName, float Volume)
{
	const FString Key(SoundName);
	USoundBase* S = nullptr;
	if (TObjectPtr<USoundBase>* Found = SoundCache.Find(Key)) S = Found->Get();
	if (!S)
	{
		S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Audio/%s.%s"), SoundName, SoundName));
		if (S) SoundCache.Add(Key, S);
	}
	if (S) UGameplayStatics::PlaySound2D(this, S, Volume);
}

void AFuelGameMode::ShowBanner(const FString& Title, const FString& Sub, float Duration, FLinearColor Color)
{
	BannerTitle = Title;
	BannerSub = Sub;
	BannerDuration = FMath::Max(0.1f, Duration);
	BannerTime = BannerDuration;
	BannerColor = Color;
}

void AFuelGameMode::SaveProfile()
{
	if (Save) UGameplayStatics::SaveGameToSlot(Save, SaveSlotName, 0);
}

int32 AFuelGameMode::GetNextControlForSeq(int32 Seq) const
{
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	if (Def.bOpen && Def.GateControls.Num() > 0)
	{
		return Def.GateControls[FMath::Clamp(Seq, 0, Def.GateControls.Num() - 1)];
	}
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());
	return (Seq + 1) % N;
}

int32 AFuelGameMode::GetCheckpointTotal() const
{
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	if (Def.bOpen && Def.GateControls.Num() > 0) return Def.GateControls.Num();
	return FMath::Max(1, Def.ControlMeters.Num() - 1);
}

void AFuelGameMode::ReturnToMenu(EFuelPage InPage)
{
	Flow = EFuelFlow::Menu;
	Page = InPage;
	PauseIndex = 0;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	GoFlash = 0.f;
	WrongWayTime = 0.f;
	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->SetAutoPilot(false);
		AI->SetControlsEnabled(false);
		AI->SetFrozen(true);
		AI->SetShowroomMode(false);
		AI->SetActorHiddenInGame(true);
		AI->SetActorTickEnabled(false);
	}
	if (World)
	{
		World->SetCheckpointMarker(0, 0, false);
		World->SetWeather(EFuelWeather::Clear, true);
		World->SetCachesVisible(false);
		World->ShowRoute(InPage == EFuelPage::Events ? EventIndex : -1);
	}
	if (InPage == EFuelPage::Garage)
	{
		GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : 0;
		GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : 0;
		ConfigureShowroom(true);
	}
	else if (InPage == EFuelPage::Events)
	{
		EventIndex = FMath::Clamp(SelectedEvent, 0, FFuelEvents::Count() - 1);
		ConfigureShowroom(false);
	}
	else
	{
		ConfigureShowroom(false);
	}
}

void AFuelGameMode::MenuInput(int32 DX, int32 DY, bool bConfirm, bool bBack)
{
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
				Page = EFuelPage::Events;
				EventIndex = FMath::Clamp(SelectedEvent, 0, FFuelEvents::Count() - 1);
				if (World) World->ShowRoute(EventIndex);
				ConfigureShowroom(false);
			}
			else if (RootIndex == 1)
			{
				StartFreeRide();
			}
			else if (RootIndex == 2)
			{
				Page = EFuelPage::Garage;
				GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
				GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
				if (World) World->ShowRoute(-1);
				ConfigureShowroom(true);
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
	case EFuelPage::Events:
	{
		const int32 Count = FFuelEvents::Count();
		if (DY != 0)
		{
			EventIndex = (EventIndex + DY + Count) % Count;
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			StartEvent(EventIndex);
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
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

void AFuelGameMode::StartEvent(int32 EventIdx)
{
	if (!World || !Player) return;
	const int32 Count = FFuelEvents::Count();
	SelectedEvent = FMath::Clamp(EventIdx, 0, Count - 1);
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	Page = EFuelPage::Events;
	Flow = EFuelFlow::Countdown;
	CountdownTime = 3.9f;
	CountdownInt = 3;
	LastCountdownBeep = 0;
	RaceTime = 0.f;
	GoFlash = 0.f;
	WrongWayTime = 0.f;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	LastResultTime = 0.f;
	LastResultMedal = 0;
	LastResultReward = 0.f;
	bLastNewBest = false;
	ResultNames.Reset();
	ResultTimes.Reset();
	ResultFinished.Reset();
	ResultVehicles.Reset();
	ResultIsPlayer.Reset();

	// Weather, route visuals, caches
	World->SetWeather(Def.Weather, false);
	World->ShowRoute(SelectedEvent);
	World->SetCachesVisible(false);

	// Grid slots: AI1=0, AI2=1, PLAYER=2, AI3=3
	const FVector CP0 = FFuelTracks::ControlPosCm(SelectedEvent, 0);
	const FVector D0 = FFuelTracks::ControlDir(SelectedEvent, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	auto GridPos = [&](int32 Slot) -> FVector
	{
		const int32 Row = Slot / 2;
		const int32 Col = Slot % 2;
		const float Lateral = (Col == 0) ? -235.f : 235.f;
		return CP0 - D0 * (120.f + Row * 720.f) + R0 * Lateral;
	};

	// Player
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetShowroomMode(false);
	Player->SetAutoPilot(bAutoDemo);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent);
	const FVector PStart = GridPos(2);
	Player->PlaceOnGround(PStart.X, PStart.Y, D0, true);
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->LastLapStart = 0.f; Player->BestLap = -1.f; Player->CheckpointFlash = 0.f;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(GetNextControlForSeq(0));
	Player->SetControlsEnabled(false);

	// AI opponents
	const int32 AISlots[3] = { 0, 1, 3 };
	for (int32 i = 0; i < AIVehicles.Num() && i < 3; ++i)
	{
		AFuelVehicle* AI = AIVehicles[i];
		if (!AI) continue;
		AI->SetActorHiddenInGame(false);
		AI->SetActorTickEnabled(true);
		AI->SetShowroomMode(false);
		AI->SetAutoPilot(false);
		AI->SetAIControlled(true);
		AI->SetFrozen(false);
		AI->ConfigureVehicle(GDriverVehicles[i], (i + SelectedEvent) % 3, true, GDriverNames[i], GDriverSkill[i], SelectedEvent);
		const FVector AStart = GridPos(AISlots[i]);
		AI->PlaceOnGround(AStart.X, AStart.Y, D0, true);
		AI->RaceLap = 0; AI->RaceSeq = 0; AI->bRaceFinished = false; AI->FinishTime = -1.f;
		AI->RaceProgress = 0.f; AI->CheckpointCount = 0; AI->Resets = 0;
		AI->LastLapStart = 0.f; AI->BestLap = -1.f; AI->CheckpointFlash = 0.f;
		AI->bWrongWay = false; AI->WrongWayTimer = 0.f; AI->StuckTimer = 0.f; AI->FlipTimer = 0.f;
		AI->SetTargetControl(GetNextControlForSeq(0));
		AI->SetControlsEnabled(false);
	}

	// First gate marker + flare
	const int32 FirstTarget = GetNextControlForSeq(0);
	World->SetCheckpointMarker(SelectedEvent, FirstTarget, true);
	World->SetFlarePositions({ FFuelTracks::ControlPosCm(SelectedEvent, FirstTarget) });

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Event %d (%s) starting: laps=%d weather=%s"), SelectedEvent, *Def.Name, Def.Laps, *Def.WeatherName);
}

void AFuelGameMode::StartFreeRide()
{
	if (!World || !Player) return;
	SelectedEvent = 0;
	Flow = EFuelFlow::FreeRide;
	Page = EFuelPage::Events;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	GoFlash = 0.f;
	FreeRideCaches = CountSetBits(Save ? Save->CollectedMask : 0);
	FreeRideWeatherIdx = 0;

	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->SetControlsEnabled(false);
		AI->SetFrozen(true);
		AI->SetActorHiddenInGame(true);
		AI->SetActorTickEnabled(false);
	}

	World->ShowRoute(-1);
	World->SetWeather(EFuelWeather::Clear, true);
	World->SetCachesVisible(true);
	World->SetCacheCollectedMask(Save ? Save->CollectedMask : 0);
	World->SetCheckpointMarker(0, 0, false);

	GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : 0;
	GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : 0;
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetAutoPilot(false);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->SetShowroomMode(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, 0);
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(0);

	// Prime Ridge hub anchor (Event 0 is the Sinai rally map, far east of the Ridge).
	const FVector H0(0.f, -2600.f, 0.f);
	const FVector D0 = FVector(140.f, -110.f, 0.f).GetSafeNormal();
	Player->PlaceOnGround(H0.X, H0.Y, D0, true);
	Player->SetControlsEnabled(true);

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
	ShowBanner(FFuelLoc::T(TEXT("FREE RIDE")), FFuelLoc::Tf(TEXT("EXPLORE PRIME RIDGE  //  SECURE FUEL CACHES  //  %d / 12"), FreeRideCaches), 3.4f, FLinearColor(0.15f, 0.85f, 1.f));
	PlayUISound(TEXT("SFX_Checkpoint"), 0.8f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Free ride started. Caches already collected: %d"), FreeRideCaches);
}

void AFuelGameMode::CycleFreeRideWeather()
{
	if (!World) return;
	const int32 Next = (FreeRideWeatherIdx + 1) % 4;
	FreeRideWeatherIdx = Next;
	static const EFuelWeather W[4] = { EFuelWeather::Clear, EFuelWeather::Sandstorm, EFuelWeather::Thunder, EFuelWeather::Blizzard };
	static const TCHAR* Desc[4] = { TEXT("GOLDEN HOUR ABOVE PRIME RIDGE"), TEXT("SANDSTORM WARNING  //  GRIP -7%"), TEXT("SUPERCELL OVERHEAD  //  VISIBILITY LOW"), TEXT("BLIZZARD  //  GRIP -22%") };
	const FLinearColor Cols[4] = { FLinearColor(1.f, 0.42f, 0.08f), FLinearColor(1.f, 0.62f, 0.2f), FLinearColor(0.45f, 0.55f, 1.f), FLinearColor(0.7f, 0.92f, 1.f) };
	World->SetWeather(W[Next], false);
	ShowBanner(FFuelText::WeatherName(W[Next]), FFuelLoc::T(Desc[Next]), 2.4f, Cols[Next]);
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Free ride weather -> %s"), *FFuelText::WeatherName(W[Next]));
}

void AFuelGameMode::OpenOptions(bool bFromPause)
{
	bOptionsFromPause = bFromPause;
	Page = EFuelPage::Options;
	OptionsIndex = 0;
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

void AFuelGameMode::BuildStandings(TArray<AFuelVehicle*>& Out) const
{
	Out.Reset();
	if (Player) Out.Add(Player);
	for (AFuelVehicle* AI : AIVehicles) { if (AI) Out.Add(AI); }
	Out.Sort([](const AFuelVehicle& A, const AFuelVehicle& B)
	{
		if (A.bRaceFinished != B.bRaceFinished) return A.bRaceFinished;
		if (A.bRaceFinished && B.bRaceFinished) return A.FinishTime < B.FinishTime;
		return A.RaceProgress > B.RaceProgress;
	});
}

int32 AFuelGameMode::GetPlayerPlace() const
{
	TArray<AFuelVehicle*> List;
	BuildStandings(List);
	for (int32 i = 0; i < List.Num(); ++i)
	{
		if (List[i] == Player) return i + 1;
	}
	return 1;
}

bool AFuelGameMode::GetNearestCacheInfo(FVector& OutPos, float& OutDistM) const
{
	bool bFound = false;
	float BestD2 = 1e12f;
	if (World && Player)
	{
		const FVector PP = Player->GetActorLocation();
		const TArray<FVector>& Caches = World->GetCachePositions();
		const int32 Mask = Save ? Save->CollectedMask : 0;
		for (int32 i = 0; i < Caches.Num(); ++i)
		{
			if (Mask & (1 << i)) continue;
			const FVector D = Caches[i] - PP;
			const float D2 = D.X * D.X + D.Y * D.Y;
			if (D2 < BestD2) { BestD2 = D2; OutPos = Caches[i]; bFound = true; }
		}
	}
	OutDistM = bFound ? FMath::Sqrt(BestD2) * 0.01f : 0.f;
	return bFound;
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

void AFuelGameMode::CheckRacerCheckpoint(AFuelVehicle* V)
{
	if (!V || V->bRaceFinished || !World) return;
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const int32 N = Def.ControlMeters.Num();
	if (N < 2) return;
	const int32 Target = GetNextControlForSeq(V->RaceSeq);
	const FVector CP = FFuelTracks::ControlPosCm(SelectedEvent, Target);
	const FVector PP = V->GetActorLocation();
	const float DX = CP.X - PP.X;
	const float DY = CP.Y - PP.Y;
	const bool bOpen = Def.bOpen && Def.GateControls.Num() > 0;
	const float Radius = bOpen ? FMath::Max(Def.GateRadiusCm, 3400.f) : ((Target == 0) ? 3300.f : 3600.f);
	if (DX * DX + DY * DY > Radius * Radius) return;

	V->OnBoostPickup(18.f);
	V->CheckpointCount++;
	V->CheckpointFlash = 1.f;
	const bool bIsPlayer = (V == Player);

	// Open point-to-point rally: every gate advances one stage, the final gate is the finish line.
	if (bOpen)
	{
		V->RaceSeq++;
		const int32 GateN = Def.GateControls.Num();
		if (V->RaceSeq >= GateN)
		{
			V->RaceSeq = GateN;
			if (bIsPlayer) FinishRaceForPlayer();
			else FinishRacer(V);
			return;
		}
		if (bIsPlayer)
		{
			ShowBanner(FFuelLoc::Tf(TEXT("CHECKPOINT %d / %d"), V->RaceSeq, GateN), FFuelText::StageName(V->RaceSeq), 1.5f, Def.Accent);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.8f);
			World->SpawnBurst(CP, 16, 1.15f);
		}
		const int32 NextCtrl = GetNextControlForSeq(V->RaceSeq);
		V->SetTargetControl(NextCtrl);
		if (bIsPlayer)
		{
			World->SetCheckpointMarker(SelectedEvent, NextCtrl, true);
			World->SetFlarePositions({ FFuelTracks::ControlPosCm(SelectedEvent, NextCtrl) });
		}
		return;
	}

	if (Target == 0)
	{
		V->RaceLap++;
		if (V->RaceLap >= Def.Laps)
		{
			V->RaceSeq = 0;
			if (bIsPlayer) FinishRaceForPlayer();
			else FinishRacer(V);
			return;
		}
		V->RaceSeq = 0;
		if (bIsPlayer)
		{
			const float LapTime = RaceTime - V->LastLapStart;
			if (V->BestLap < 0.f || LapTime < V->BestLap) V->BestLap = LapTime;
			V->LastLapStart = RaceTime;
			ShowBanner(FFuelLoc::Tf(TEXT("LAP %d / %d"), V->RaceLap + 1, Def.Laps), FFuelLoc::Tf(TEXT("LAP TIME %s  //  +18 BOOST"), *FFuelText::FormatTime(LapTime)), 1.9f, Def.Accent);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.85f);
			World->SpawnBurst(CP, 18, 1.4f);
		}
	}
	else
	{
		V->RaceSeq++;
		if (bIsPlayer)
		{
			ShowBanner(FFuelLoc::Tf(TEXT("CHECKPOINT %d / %d"), V->RaceSeq, FMath::Max(1, N - 1)), FFuelLoc::T(TEXT("+18 BOOST  //  KEEP THE PEDAL DOWN")), 1.3f, Def.Accent);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.8f);
			World->SpawnBurst(CP, 12, 1.05f);
		}
	}

	const int32 NextCtrl = GetNextControlForSeq(V->RaceSeq);
	V->SetTargetControl(NextCtrl);
	if (bIsPlayer)
	{
		World->SetCheckpointMarker(SelectedEvent, NextCtrl, true);
		if (NextCtrl != 0) World->SetFlarePositions({ FFuelTracks::ControlPosCm(SelectedEvent, NextCtrl) });
	}
}

void AFuelGameMode::FinishRacer(AFuelVehicle* V)
{
	if (!V) return;
	V->bRaceFinished = true;
	V->FinishTime = RaceTime;
	V->SetControlsEnabled(false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] AI %s finished in %.2fs"), *V->GetDriverName(), RaceTime);
}

void AFuelGameMode::FinishRaceForPlayer()
{
	if (!Player || !World || !Save) return;
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	Player->bRaceFinished = true;
	Player->FinishTime = RaceTime;
	Player->SetControlsEnabled(false);
	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->SetControlsEnabled(false);
		// Keep AIs coasting to a stop, frozen in place after a short natural deceleration is fine.
	}
	World->SetCheckpointMarker(SelectedEvent, 0, false);
	World->SetFlarePositions({});

	LastResultTime = RaceTime;
	const float PrevBest = Save->BestTimes.IsValidIndex(SelectedEvent) ? Save->BestTimes[SelectedEvent] : -1.f;
	LastResultPrevBest = PrevBest;
	bLastNewBest = (PrevBest < 0.f) || (RaceTime < PrevBest);
	if (bLastNewBest && Save->BestTimes.IsValidIndex(SelectedEvent)) Save->BestTimes[SelectedEvent] = RaceTime;

	int32 Medal = 0;
	float Reward = Def.RewardGold * 0.2f;
	if (RaceTime <= Def.ParGold) { Medal = 3; Reward = Def.RewardGold; }
	else if (RaceTime <= Def.ParSilver) { Medal = 2; Reward = Def.RewardGold * 0.65f; }
	else if (RaceTime <= Def.ParBronze) { Medal = 1; Reward = Def.RewardGold * 0.4f; }
	int32 PrevMedal = Save->Medals.IsValidIndex(SelectedEvent) ? Save->Medals[SelectedEvent] : 0;
	if (Medal > PrevMedal && Save->Medals.IsValidIndex(SelectedEvent)) Save->Medals[SelectedEvent] = Medal;
	LastResultMedal = Medal;
	LastResultReward = FMath::RoundToFloat(Reward);
	Save->Credits += FMath::RoundToInt(LastResultReward);

	TArray<AFuelVehicle*> Sorted;
	BuildStandings(Sorted);
	ResultNames.Reset(); ResultTimes.Reset(); ResultFinished.Reset(); ResultVehicles.Reset(); ResultIsPlayer.Reset();
	for (AFuelVehicle* V : Sorted)
	{
		if (!V) continue;
		ResultNames.Add(V->GetDriverName());
		ResultTimes.Add(V->bRaceFinished ? V->FinishTime : -1.f);
		ResultFinished.Add(V->bRaceFinished);
		ResultVehicles.Add(V->GetVehicleType());
		ResultIsPlayer.Add(V == Player ? 1 : 0);
	}
	LastResultPlace = GetPlayerPlace();
	SaveProfile();

	Flow = EFuelFlow::Results;
	Page = EFuelPage::Results;
	GoFlash = 0.f;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	LastCountdownBeep = 0;
	if (Player)
	{
		Player->SetShowroomMode(true, false);
	}
	PlayUISound(TEXT("SFX_Finish"), 0.95f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RESULT event=%d time=%.2f place=%d medal=%d reward=%.0f newBest=%d"), SelectedEvent, LastResultTime, LastResultPlace, LastResultMedal, LastResultReward, bLastNewBest ? 1 : 0);
}

void AFuelGameMode::UpdateRace(float Dt)
{
	if (!Player) return;
	RaceTime += Dt;
	if (GoFlash > 0.f) GoFlash = FMath::Max(0.f, GoFlash - Dt);
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());

	TArray<AFuelVehicle*> Racers;
	Racers.Add(Player);
	for (AFuelVehicle* AI : AIVehicles) { if (AI) Racers.Add(AI); }

	for (AFuelVehicle* V : Racers)
	{
		if (!V) continue;
		if (V->CheckpointFlash > 0.f) V->CheckpointFlash = FMath::Max(0.f, V->CheckpointFlash - Dt * 1.8f);
		if (V->bRaceFinished) continue;
		const int32 Target = GetNextControlForSeq(V->RaceSeq);
		const FVector CP = FFuelTracks::ControlPosCm(SelectedEvent, Target);
		const FVector PP = V->GetActorLocation();
		const float Dist = FVector2D::Distance(FVector2D(PP.X, PP.Y), FVector2D(CP.X, CP.Y));
		const float Frac = FMath::Clamp(1.f - Dist / 32000.f, 0.f, 0.96f);
		V->RaceProgress = Def.bOpen ? ((float)V->RaceSeq + Frac) : ((float)V->RaceLap * N + (float)V->RaceSeq + Frac);
		CheckRacerCheckpoint(V);
		if (Flow != EFuelFlow::Racing) return; // player just finished
	}

	// Track wrong-way timer (used for HUD flash severity)
	if (Player)
	{
		WrongWayTime = Player->bWrongWay ? WrongWayTime + Dt : 0.f;
	}
}

void AFuelGameMode::UpdateFreeRide(float Dt)
{
	if (!World || !Player || !Save) return;
	World->SetCacheCollectedMask(Save->CollectedMask);
	const TArray<FVector>& Caches = World->GetCachePositions();
	const FVector PP = Player->GetActorLocation();
	for (int32 i = 0; i < Caches.Num(); ++i)
	{
		if (Save->CollectedMask & (1 << i)) continue;
		const FVector D = Caches[i] - PP;
		const float D2 = D.X * D.X + D.Y * D.Y;
		if (D2 < 2500.f * 2500.f)
		{
			Save->CollectedMask |= (1 << i);
			World->CollectCache(i);
			FreeRideCaches = CountSetBits(Save->CollectedMask);
			Save->Credits += 250;
			SaveProfile();
			World->SpawnBurst(Caches[i], 22, 1.4f);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.85f);
			FString Sub = FFuelLoc::Tf(TEXT("+250 CREDITS  //  CACHE %d / 12"), FreeRideCaches);
			if (FreeRideCaches >= Caches.Num() && Caches.Num() > 0) Sub = FFuelLoc::T(TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE"));
			ShowBanner(FFuelLoc::T(TEXT("FUEL CACHE SECURED")), Sub, 2.3f, FLinearColor(1.f, 0.38f, 0.04f));
		}
	}
}

void AFuelGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	HudBlink += Dt;
	if (BannerTime > 0.f) BannerTime = FMath::Max(0.f, BannerTime - Dt);
	if (GoFlash > 0.f) GoFlash = FMath::Max(0.f, GoFlash - Dt);

	if (Flow == EFuelFlow::Countdown && Player)
	{
		CountdownTime -= Dt;
		const int32 NewInt = FMath::Clamp(FMath::CeilToInt(CountdownTime), 0, 3);
		if (NewInt != LastCountdownBeep && NewInt > 0)
		{
			LastCountdownBeep = NewInt;
			PlayUISound(TEXT("SFX_UIBump"), 0.85f);
		}
		CountdownInt = NewInt;
		if (CountdownTime <= 0.f)
		{
			Flow = EFuelFlow::Racing;
			RaceTime = 0.f;
			CountdownInt = 0;
			GoFlash = 1.25f;
			const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
			Player->SetControlsEnabled(true);
			for (AFuelVehicle* AI : AIVehicles) { if (AI) AI->SetControlsEnabled(true); }
			ShowBanner(FFuelLoc::T(TEXT("GO!")), FFuelLoc::T(Def.Subtitle), 1.05f, Def.Accent);
			PlayUISound(TEXT("SFX_Finish"), 0.9f);
		}
	}
	else if (Flow == EFuelFlow::Racing)
	{
		UpdateRace(Dt);
	}
	else if (Flow == EFuelFlow::FreeRide)
	{
		UpdateFreeRide(Dt);
	}

	if (bAutoDemo)
	{
		TickAutoDemo(Dt);
	}
}

// ---------------------------------------------------------------------------------------------
// Automated capture / QA tour (-AutoDemo [-AutoMode=race|free] [-AutoEvent=N] [-AutoShotDir=...])
// ---------------------------------------------------------------------------------------------

void AFuelGameMode::TakeShot(const FString& Name)
{
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(AutoShotDir, Name + TEXT(".png")));
	IFileManager::Get().MakeDirectory(*AutoShotDir, true);
	FScreenshotRequest::RequestScreenshot(Path, true, false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Screenshot requested: %s (flow=%d page=%d t=%.2f)"), *Path, (int32)Flow, (int32)Page, RaceTime);
}

void AFuelGameMode::ExitAutoDemo()
{
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] AutoDemo finished, exiting. shots=%d"), AutoShotIdx);
	FPlatformMisc::RequestExit(false);
}

namespace
{
	struct FAutoPadPress { float T0; float Dur; uint32 Bits; };
	struct FAutoPadHold { float T0; float T1; int16 LX; int16 LY; uint8 LT; uint8 RT; };

	// Scripted virtual XInput pad for `-AutoDemo -AutoMode=ui`: navigates the whole options flow with the
	// gamepad, changes quality presets / resolution / window mode, then starts Free Ride and drives with
	// the right trigger + left stick. Everything goes through the real FFuelGamepad edge detection.
	FFuelPadRaw BuildAutoUiPad(float T)
	{
		static const FAutoPadPress Presses[] =
		{
			// Root: walk down to OPTIONS (index 3)
			{ 1.95f, 0.12f, 0x0002u }, { 2.40f, 0.12f, 0x0002u }, { 2.85f, 0.12f, 0x0002u },
			// A: open options
			{ 4.00f, 0.12f, 0x1000u },
			// PRESET HIGH -> MEDIUM -> LOW
			{ 5.60f, 0.12f, 0x0004u }, { 6.00f, 0.12f, 0x0004u },
			// LOW -> MEDIUM -> HIGH -> ULTRA
			{ 7.80f, 0.12f, 0x0008u }, { 8.20f, 0.12f, 0x0008u }, { 8.60f, 0.12f, 0x0008u },
			// Row 1 RESOLUTION SCALE: 100 -> 90 -> 100
			{ 10.30f, 0.12f, 0x0002u }, { 10.70f, 0.12f, 0x0004u }, { 11.05f, 0.12f, 0x0008u },
			// Down to row 7 RENDER RESOLUTION
			{ 11.40f, 0.12f, 0x0002u }, { 11.75f, 0.12f, 0x0002u }, { 12.10f, 0.12f, 0x0002u }, { 12.45f, 0.12f, 0x0002u }, { 12.80f, 0.12f, 0x0002u }, { 13.15f, 0.12f, 0x0002u },
			// Resolution 2560x1440 -> 1920x1080
			{ 13.55f, 0.12f, 0x0004u },
			// Down to row 8 DISPLAY MODE: BORDERLESS -> WINDOWED
			{ 14.05f, 0.12f, 0x0002u }, { 14.45f, 0.12f, 0x0008u },
			// ... -> BORDERLESS
			{ 16.20f, 0.12f, 0x0004u },
			// B: back to root
			{ 17.20f, 0.12f, 0x2000u },
			// Up to FREE RIDE (index 1)
			{ 17.80f, 0.12f, 0x0001u }, { 18.15f, 0.12f, 0x0001u },
			// A: start free ride
			{ 19.30f, 0.12f, 0x1000u },
			// Drive: X nitro, A handbrake, Y camera, START pause/menu
			{ 21.20f, 0.70f, 0x4000u },
			{ 23.20f, 0.35f, 0x1000u },
			{ 24.80f, 0.12f, 0x8000u },
			{ 25.40f, 0.12f, 0x0010u },
			// Back at root (FREE RIDE selected): up to EVENTS, open, start Sinai Event 0
			{ 27.30f, 0.12f, 0x0001u },
			{ 27.75f, 0.12f, 0x1000u },
			{ 28.90f, 0.12f, 0x1000u },
			// START pauses the race; D-pad down to GRAPHICS & DISPLAY; A opens options over the paused race
			{ 34.60f, 0.12f, 0x0010u },
			{ 36.60f, 0.12f, 0x0002u },
			{ 37.05f, 0.12f, 0x0002u },
			{ 37.60f, 0.12f, 0x1000u },
			{ 39.40f, 0.12f, 0x2000u },
			// START resumes the race
			{ 40.30f, 0.12f, 0x0010u },
		};
		static const FAutoPadHold Holds[] =
		{
			{ 20.00f, 24.40f, 0, 0, 0, 255 },
			{ 21.00f, 21.60f, 14000, 0, 0, 255 },
			{ 22.40f, 22.90f, -9000, 0, 0, 255 },
			{ 23.00f, 23.50f, 6000, 0, 0, 255 },
		};
		FFuelPadRaw R;
		R.bConnected = true;
		for (const FAutoPadPress& P : Presses)
		{
			if (T >= P.T0 && T < P.T0 + P.Dur) R.Buttons |= P.Bits;
		}
		for (const FAutoPadHold& H : Holds)
		{
			if (T >= H.T0 && T < H.T1)
			{
				R.ThumbLX = H.LX;
				R.ThumbLY = H.LY;
				R.LeftTrigger = FMath::Max(R.LeftTrigger, H.LT);
				R.RightTrigger = FMath::Max(R.RightTrigger, H.RT);
			}
		}
		return R;
	}
}

void AFuelGameMode::TickAutoDemo(float Dt)
{
	// UI + gamepad tour: options page driven by a synthetic XInput pad, then a gamepad-driven Free Ride.
	if (AutoMode == 5)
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
		AutoPadRaw = BuildAutoUiPad(AutoStageTime);
		struct FUiShot { float T; const TCHAR* Name; };
		static const FUiShot Shots[] =
		{
			{ 1.70f, TEXT("UI01_Root_Keyboard") },
			{ 3.60f, TEXT("UI02_Root_Gamepad") },
			{ 5.20f, TEXT("UI03_Options_High") },
			{ 7.40f, TEXT("UI04_Options_Low") },
			{ 9.90f, TEXT("UI05_Options_Ultra") },
			{ 15.80f, TEXT("UI06_Options_Windowed") },
			{ 23.60f, TEXT("UI07_FreeRide_GamepadDrive") },
			{ 26.30f, TEXT("UI08_Root_AfterGamepad") },
			{ 35.90f, TEXT("UI09_Pause_Gamepad") },
			{ 38.90f, TEXT("UI10_Options_FromPause") },
			{ 41.60f, TEXT("UI11_Race_GamepadHud") },
		};
		const int32 ShotCount = UE_ARRAY_COUNT(Shots);
		if (AutoShotIdx < ShotCount && AutoStageTime >= Shots[AutoShotIdx].T)
		{
			TakeShot(Shots[AutoShotIdx].Name);
			AutoShotIdx++;
		}
		if (AutoStageTime > 42.6f)
		{
			ExitAutoDemo();
		}
		return;
	}

	// Direct race capture mode: skip menus, start the chosen event with autopilot.
	if (AutoMode == 1)
	{
		if (AutoStage == 0)
		{
			StartEvent(AutoEvent);
			if (Player) Player->SetAutoPilot(true);
			AutoStage = 1;
			AutoStageTime = 0.f;
			AutoShotIdx = 0;
			return;
		}
		if (Flow == EFuelFlow::Racing)
		{
			AutoStageTime += Dt;
			static const float Times[4] = { 3.0f, 9.5f, 17.0f, 25.0f };
			if (AutoShotIdx < 4 && AutoStageTime >= Times[AutoShotIdx])
			{
				TakeShot(FString::Printf(TEXT("Auto_Race_%02d"), AutoShotIdx + 1));
				AutoShotIdx++;
			}
			if (AutoStageTime > AutoRaceCaptureTime + 1.6f)
			{
				ExitAutoDemo();
			}
		}
		else if (Flow == EFuelFlow::Results)
		{
			TakeShot(TEXT("Auto_Race_Result"));
			AutoShotIdx++;
			AutoStage = 9;
		}
		else if (AutoStage == 9)
		{
			AutoStageTime += Dt;
			if (AutoStageTime > 1.2f) ExitAutoDemo();
		}
		return;
	}

	// Sinai 10-stage autopilot tour: drive Event 0 end to end, one shot at the start grid and one whenever a gate is cleared.
	if (AutoMode == 3)
	{
		if (AutoStage == 0)
		{
			AutoEvent = 0;
			StartEvent(0);
			if (Player) Player->SetAutoPilot(true);
			if (AutoRaceCaptureTime < 120.f) AutoRaceCaptureTime = 430.f;
			AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0; AutoLastSeq = 0; AutoStartDelay = 4.2f;
			return;
		}
		if (Flow == EFuelFlow::Racing && Player)
		{
			AutoStageTime += Dt;
			// The QA driver behaves like a player pressing R: if it flips or stalls on a steep climb it is put
			// back on the racing line a couple of samples ahead so the tour always completes.
			if (Player->FlipTimer > 1.2f || Player->StuckTimer > 2.6f)
			{
				Player->RecoverToTrack(true);
				Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
				++Player->Resets;
			}
			AutoDiagTimer -= Dt;
			if (AutoDiagTimer <= 0.f)
			{
				AutoDiagTimer = 2.f;
				const FVector PM = Player->GetChassisWorldPosM();
				const int32 NS = FFuelTracks::NearestSampleIndex(0, FVector(PM.X * 100.f, PM.Y * 100.f, 0.f));
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] sinai diag seq=%d sample=%d/%d pos=(%.0f,%.0f,%.0f) spd=%.1f flip=%.1f stuck=%.1f resets=%d"),
					Player->RaceSeq, NS, FFuelTracks::Get(0).Samples.Num(), PM.X, PM.Y, PM.Z,
					Player->GetForwardSpeed(), Player->FlipTimer, Player->StuckTimer, Player->Resets);
			}
			if (AutoShotIdx == 0 && AutoStageTime >= AutoStartDelay)
			{
				TakeShot(TEXT("SS01_Start"));
				AutoShotIdx = 1;
			}
			if (Player->RaceSeq > AutoLastSeq)
			{
				AutoLastSeq = Player->RaceSeq;
				if (AutoLastSeq < FuelConst::SinaiStageCount)
				{
					AutoPendingShotName = FString::Printf(TEXT("SS%02d_Stage"), AutoLastSeq + 1);
					AutoPendingShotTimer = 1.5f;
				}
			}
			if (AutoPendingShotTimer > 0.f)
			{
				AutoPendingShotTimer -= Dt;
				if (AutoPendingShotTimer <= 0.f && !AutoPendingShotName.IsEmpty())
				{
					TakeShot(AutoPendingShotName);
					AutoPendingShotName.Empty();
					AutoShotIdx++;
				}
			}
			if (AutoStageTime > AutoRaceCaptureTime)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] Sinai tour timeout at seq=%d stageTime=%.1f"), Player->RaceSeq, AutoStageTime);
				ExitAutoDemo();
			}
		}
		else if (Flow == EFuelFlow::Results && AutoStage != 9)
		{
			AutoStage = 9;
			AutoStageTime = 0.f;
			TakeShot(TEXT("SS10_Finish_Result"));
		}
		else if (AutoStage == 9)
		{
			AutoStageTime += Dt;
			if (AutoStageTime > 1.5f) ExitAutoDemo();
		}
		return;
	}

	// Sinai deterministic photo tour: park the player at each stage's signature point and capture it.
	if (AutoMode == 4)
	{
		static const int32 ShotCtrl[12] = { 0, 5, 13, 30, 32, 39, 46, 51, 57, 62, 64, 64 };
		static const int32 ShotStage[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9 };
		static const TCHAR* ShotName[12] = {
			TEXT("SS01_Start"), TEXT("SS02_Dunes"), TEXT("SS03_Canyon"), TEXT("SS04_Coast"),
			TEXT("SS05_Wadi"), TEXT("SS06_SaltFlat"), TEXT("SS07_Mountain"), TEXT("SS08_Maze"),
			TEXT("SS09_Gravel"), TEXT("SS10_City"), TEXT("SS10_Finish"), TEXT("SS10_FinishLine")
		};
		const int32 ShotCount = 12;
		if (AutoStage == 0)
		{
			AutoEvent = 0;
			StartEvent(0);
			if (Player)
			{
				Player->SetAutoPilot(false);
				Player->SetControlsEnabled(false);
				Player->SetFrozen(true);
			}
			AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
			return;
		}
		if (AutoStage == 1)
		{
			if (Flow == EFuelFlow::Racing && Player)
			{
				if (AutoShotIdx < ShotCount)
				{
					if (AutoStageTime <= 0.f)
					{
						const int32 Ctrl = ShotCtrl[AutoShotIdx];
						// Shots that must sit exactly on the carved road ribbon use the world's route sampler; the rest
						// park on a control point. SS4 faces diagonally across the coast, the finish shot rolls through the arch.
						FVector P, D;
						if (World && AutoShotIdx == 11) { P = World->SinaiStagePointCm(9, 0.86f, &D); }
						else if (World && AutoShotIdx == 3) { P = World->SinaiStagePointCm(3, 0.92f, &D); D = FRotator(0.f, -46.f, 0.f).RotateVector(D); }
						else if (World && AutoShotIdx == 6) { P = World->SinaiStagePointCm(6, 0.52f, &D); }
						else { P = FFuelTracks::ControlPosCm(0, Ctrl); D = FFuelTracks::ControlDir(0, Ctrl); }

						Player->PlaceOnGround(P.X, P.Y, D, true);
						// Keep the HUD stage strip in sync with the stage the shot belongs to.
						Player->RaceSeq = ShotStage[AutoShotIdx];
						AutoStageTime = 1.6f;
					}
					AutoStageTime -= Dt;
					if (AutoStageTime <= 0.f)
					{
						TakeShot(ShotName[AutoShotIdx]);
						AutoShotIdx++;
						AutoStageTime = 0.f;
					}
				}
				else
				{
					AutoStage = 9; AutoStageTime = 0.f;
				}
			}
		}
		else if (AutoStage == 9)
		{
			AutoStageTime += Dt;
			if (AutoStageTime > 1.2f) ExitAutoDemo();
		}
		return;
	}

	// Free ride weather tour
	if (AutoMode == 2)
	{
		if (AutoStage == 0)
		{
			StartFreeRide();
			if (Player) Player->SetAutoPilot(true);
			AutoStage = 1;
			AutoStageTime = 0.f;
			AutoShotIdx = 0;
			return;
		}
		if (Flow == EFuelFlow::FreeRide)
		{
			AutoStageTime += Dt;
			// Give the engine startup on-screen notices time to clear, and let each weather settle before the next cycle.
			if (AutoShotIdx == 0 && AutoStageTime >= 4.2f)
			{
				TakeShot(TEXT("Auto_Free_Clear"));
				AutoShotIdx = 1;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 1 && AutoStageTime >= 0.5f)
			{
				CycleFreeRideWeather();
				AutoShotIdx = 2;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 2 && AutoStageTime >= 2.4f)
			{
				TakeShot(TEXT("Auto_Free_Sandstorm"));
				AutoShotIdx = 3;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 3 && AutoStageTime >= 0.5f)
			{
				CycleFreeRideWeather();
				AutoShotIdx = 4;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 4 && AutoStageTime >= 2.4f)
			{
				TakeShot(TEXT("Auto_Free_Thunder"));
				AutoShotIdx = 5;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 5 && AutoStageTime >= 0.5f)
			{
				CycleFreeRideWeather();
				AutoShotIdx = 6;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 6 && AutoStageTime >= 2.5f)
			{
				TakeShot(TEXT("Auto_Free_Blizzard"));
				AutoShotIdx = 7;
				AutoStageTime = 0.f;
			}
			else if (AutoShotIdx == 7 && AutoStageTime >= 1.4f)
			{
				ExitAutoDemo();
			}
		}
		return;
	}

	// Default: title -> garage -> events -> race -> results tour
	switch (AutoStage)
	{
	case 0: // Title
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 0 && AutoStageTime >= 2.8f)
		{
			TakeShot(TEXT("01_Title"));
			AutoShotIdx = 1;
		}
		if (AutoStageTime >= 4.4f)
		{
			AutoStage = 1;
			AutoStageTime = 0.f;
			Page = EFuelPage::Garage;
			RootIndex = 2;
			GarageVehicle = 1;
			GarageColor = 1;
			ConfigureShowroom(true);
		}
		break;
	}
	case 1: // Garage
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 1 && AutoStageTime >= 2.4f)
		{
			TakeShot(TEXT("02_Garage"));
			AutoShotIdx = 2;
		}
		if (AutoStageTime >= 4.2f)
		{
			AutoStage = 2;
			AutoStageTime = 0.f;
			Page = EFuelPage::Events;
			RootIndex = 0;
			EventIndex = AutoEvent;
			if (World) World->ShowRoute(EventIndex);
			ConfigureShowroom(false);
		}
		break;
	}
	case 2: // Events route overview
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 2 && AutoStageTime >= 2.2f)
		{
			TakeShot(TEXT("03_Events"));
			AutoShotIdx = 3;
		}
		if (AutoStageTime >= 3.8f)
		{
			StartEvent(AutoEvent);
			if (Player) Player->SetAutoPilot(true);
			AutoStage = 3;
			AutoStageTime = 0.f;
			AutoShotIdx = 0;
		}
		break;
	}
	case 3: // Race
	{
		if (Flow == EFuelFlow::Racing)
		{
			AutoStageTime += Dt;
			static const float Times[4] = { 2.8f, 9.0f, 16.5f, 25.0f };
			if (AutoShotIdx < 4 && AutoStageTime >= Times[AutoShotIdx])
			{
				TakeShot(FString::Printf(TEXT("0%d_Race_Action"), 4 + AutoShotIdx));
				AutoShotIdx++;
			}
			if (AutoStageTime > AutoRaceCaptureTime + 2.0f)
			{
				ExitAutoDemo();
			}
		}
		else if (Flow == EFuelFlow::Results && AutoStage != 8)
		{
			AutoStage = 8;
			AutoStageTime = 0.f;
			TakeShot(TEXT("08_Results"));
			AutoShotIdx = 8;
		}
		break;
	}
	case 8: // Results hold
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.8f) ExitAutoDemo();
		break;
	}
	default:
		break;
	}
}