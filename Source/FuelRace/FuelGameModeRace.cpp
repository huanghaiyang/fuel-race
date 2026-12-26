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

void AFuelGameMode::StartEvent(int32 EventIdx)
{
	if (!World || !Player) return;
	const int32 Count = FFuelEvents::Count();
	SelectedEvent = FMath::Clamp(EventIdx, 0, Count - 1);
	FFuelTracks::SetActiveEvent(SelectedEvent); // routes / stage samplers / terrain layer lookups follow the selected event
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	Page = EFuelPage::Events;
	Flow = EFuelFlow::Countdown;
	CountdownTime = 3.9f;
	CountdownInt = 3;
	LastCountdownBeep = 0;
	// P7: the 3-2-1 countdown may not tick until the entry gate armed it (track view loaded + compiled + streamed +
	// rendered). Automated capture tours that start directly on an eagerly built world skip the warmup; the deferred
	// boot tour (AutoMode 16) goes through it like the real interactive flow.
	ResetEntryGate();
	bCountdownArmed = (bAutoDemo && AutoMode != 16);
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

	// Weather, route visuals, caches. Sinai events start at their signature 24h hour; the clock keeps running during the race.
	// P16: the Event Setup screen can override time / weather / cloud coverage / wind / tornado (Save->bEnvCustom).
	{
		const FFuelEventEnv Env = BuildEventEnv();
		float StartHour = World->GetTimeOfDayHours();
		// P14 QA: an explicit -StartHour=<h> on the command line wins over the event's signature hour (night QA shots).
		float CliHour = 0.f;
		const bool bCliHour = FParse::Value(FCommandLine::Get(), TEXT("StartHour="), CliHour);
		if (!bCliHour)
		{
			if (Env.bCustom) StartHour = Env.Hour;
			else StartHour = GetEventDefaultHour(SelectedEvent);
		}
		EFuelWeather EvWeather = Env.bCustom ? Env.Weather : Def.Weather;
		// P18 QA: -StartWeather=<0 Clear | 1 Sandstorm | 2 Thunder | 3 Blizzard> overrides the event weather for photos.
		int32 CliWeather = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("StartWeather="), CliWeather))
		{
			EvWeather = static_cast<EFuelWeather>(FMath::Clamp(CliWeather, 0, 3));
		}
		World->SetEnvOverride(Env.CloudBias, Env.WindScale, Env.Tornado);
		World->SetEnvTimeScale(Env.bCustom ? Env.TimeScale : 1.f); // P28: Event Setup time-lapse speed
		World->SetTimeOfDayHours(bCliHour ? CliHour : StartHour);
		World->SetWeather(EvWeather, false);
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Event env: custom=%d hour=%.2f weather=%d cloudBias=%.2f wind=%.2f tornado=%d"),
			Env.bCustom ? 1 : 0, bCliHour ? CliHour : StartHour, static_cast<int32>(EvWeather), Env.CloudBias, Env.WindScale, Env.Tornado);
	}
	World->ShowRoute(SelectedEvent);
	World->SetCachesVisible(false);
	World->ResetKnockables();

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
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Player->SetUpgrades(Save->Upgrades[GarageVehicle * 3 + 0], Save->Upgrades[GarageVehicle * 3 + 1], Save->Upgrades[GarageVehicle * 3 + 2]);
		// P16: garage tuning sliders + equipped part packs follow the player's car onto the stage.
		Player->SetTuning(GetTuningFor(GarageVehicle));
		Player->SetPartsConfig(GetPartOption(GarageVehicle, FuelParts::AeroKit));
		Player->SetPlayerTuning(Save->FOV, Save->SteerSensitivity, Save->DriveAssist != 0);
	}
	LastStageSplits.Init(-1.f, FuelConst::SinaiStageCount);
	LastStageDeltas.Init(0.f, FuelConst::SinaiStageCount);
	LastResultNewBests = 0;
	LastResultLocalRank = 0;
	StageStartRaceTime = 0.f;
	CarContactCooldown = 0.f;
	bSprintActive = false;
	const FVector PStart = GridPos(2);
	Player->PlaceOnGround(PStart.X, PStart.Y, D0, true);
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->LastLapStart = 0.f; Player->BestLap = -1.f; Player->CheckpointFlash = 0.f;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(GetNextControlForSeq(0));
	Player->SetControlsEnabled(false);

	// AI opponents
	const float DiffSkill = GetDifficultyScale();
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
		AI->ConfigureVehicle(GDriverVehicles[i], (i + SelectedEvent) % 3, true, GDriverNames[i], GDriverSkill[i] * DiffSkill, SelectedEvent);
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
	FFuelTracks::SetActiveEvent(0);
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
	World->ResetKnockables();

	GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : 0;
	GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : 0;
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetAutoPilot(false);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->SetShowroomMode(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, 0);
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Player->SetUpgrades(Save->Upgrades[GarageVehicle * 3 + 0], Save->Upgrades[GarageVehicle * 3 + 1], Save->Upgrades[GarageVehicle * 3 + 2]);
		// P16: garage tuning sliders + equipped part packs follow the player's car onto the stage.
		Player->SetTuning(GetTuningFor(GarageVehicle));
		Player->SetPartsConfig(GetPartOption(GarageVehicle, FuelParts::AeroKit));
		Player->SetPlayerTuning(Save->FOV, Save->SteerSensitivity, Save->DriveAssist != 0);
	}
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

	// P1: per-stage split + personal-best tracking on every multi-stage Sinai event (4 / 8 / 10 stages).
		float SplitTime = -1.f, SplitDelta = 0.f;
		bool bSinaiRally = (Def.bOpen && Def.GateControls.Num() >= 2 && Save);
		if (bSinaiRally && bIsPlayer && V->RaceSeq >= 1 && V->RaceSeq <= Def.GateControls.Num())
		{
			FFuelGraphics::EnsureValid(Save);
			const int32 StageIdx = V->RaceSeq - 1;
			SplitTime = RaceTime - StageStartRaceTime;
			StageStartRaceTime = RaceTime;
			if (LastStageSplits.Num() != FuelConst::SinaiStageCount) LastStageSplits.Init(-1.f, FuelConst::SinaiStageCount);
			if (LastStageDeltas.Num() != FuelConst::SinaiStageCount) LastStageDeltas.Init(0.f, FuelConst::SinaiStageCount);
			LastStageSplits[StageIdx] = SplitTime;
			const float Best = Save->StageBests.IsValidIndex(StageIdx) ? Save->StageBests[StageIdx] : -1.f;
			SplitDelta = (Best > 0.f) ? (SplitTime - Best) : 0.f;
			LastStageDeltas[StageIdx] = SplitDelta;
			if (Best <= 0.f || SplitTime < Best)
			{
				Save->StageBests[StageIdx] = SplitTime;
				++LastResultNewBests;
				SplitDelta = 0.f;
				LastStageDeltas[StageIdx] = 0.f;
			}
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPLIT SS%d %.2fs delta %+.2fs (best %.2fs)"), StageIdx + 1, SplitTime, SplitDelta, Save->StageBests[StageIdx]);
		}
		// Open point-to-point rally: every gate advances one stage, the final gate is the finish line.
		if (bOpen)
		{
			V->RaceSeq++;
			const int32 GateN2 = Def.GateControls.Num();
			if (V->RaceSeq >= GateN2)
			{
				V->RaceSeq = GateN2;
				if (bIsPlayer) FinishRaceForPlayer();
				else FinishRacer(V);
				return;
			}
			if (bIsPlayer)
			{
				FString Sub = FFuelText::StageName(V->RaceSeq);
				if (SplitTime >= 0.f)
				{
					Sub = (SplitDelta <= -0.005f || SplitDelta == 0.f)
						? FFuelLoc::Tf(TEXT("%s  //  SPLIT %s"), *Sub, *FFuelText::FormatTime(SplitTime))
						: FFuelLoc::Tf(TEXT("%s  //  SPLIT %s  (+%.2fs)"), *Sub, *FFuelText::FormatTime(SplitTime), SplitDelta);
				}
				ShowBanner(FFuelLoc::Tf(TEXT("CHECKPOINT %d / %d"), V->RaceSeq, GateN2), Sub, 1.7f, Def.Accent);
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
		// P1: no more "ON TRACK" rows - unfinished AIs get a projected finish time from their progress ratio.
		if (!AI->bRaceFinished)
		{
			const float Ratio = (Def.bOpen && Def.GateControls.Num() > 0)
				? FMath::Clamp(AI->RaceProgress / (float)Def.GateControls.Num(), 0.08f, 0.99f)
				: (Def.Laps > 0 ? FMath::Clamp(AI->RaceProgress / (float)(Def.Laps * FMath::Max(1, Def.ControlMeters.Num() - 1)), 0.08f, 0.99f) : 0.5f);
			AI->FinishTime = RaceTime / Ratio;
			AI->bRaceFinished = true;
		}
	}
	World->SetCheckpointMarker(SelectedEvent, 0, false);
	World->SetFlarePositions({});

	LastResultTime = RaceTime;
	// P1/P2: local leaderboard (top 5 finish times per save profile, ascending) + rank of this run.
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Save->TopTimes.Add(RaceTime);
		Save->TopTimes.Sort();
		LastResultLocalRank = Save->TopTimes.Find(RaceTime) + 1;
		if (Save->TopTimes.Num() > 5) Save->TopTimes.SetNum(5);
		if (LastResultLocalRank > 5) LastResultLocalRank = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] TOP TIMES: %s | this run rank=%d"), *FString::JoinBy(Save->TopTimes, TEXT(", "), [](float T) { return FString::Printf(TEXT("%.2f"), T); }), LastResultLocalRank);
	}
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

	// P1: vehicle-to-vehicle contact. Two 2D capsules (2.35 m) push apart with momentum transfer, sparks, camera
	// shake and a little body damage for the player; AI keep racing normally.
	CarContactCooldown = FMath::Max(0.f, CarContactCooldown - Dt);
	for (int32 I = 0; I < Racers.Num(); ++I)
	{
		AFuelVehicle* A = Racers[I];
		if (!A) continue;
		for (int32 J = I + 1; J < Racers.Num(); ++J)
		{
			AFuelVehicle* B = Racers[J];
			if (!B) continue;
			const FVector PA = A->GetChassisWorldPosM() * 100.f;
			const FVector PB = B->GetChassisWorldPosM() * 100.f;
			FVector D = PB - PA; D.Z = 0.f;
			// P0 hard 2D capsule separation: every frame, at any speed (including stationary overlap), split the
	// penetration 50/50 between both cars before applying the velocity impulse. Player<->AI and AI<->AI alike.
		const float Dist0 = D.Size();
		const float MinD = 250.f; // 2.5 m centre distance > 2.3 m chassis capsule diameter (no visual overlap)
		if (Dist0 >= MinD) continue;
		const FVector Nrm = Dist0 > 1.f ? D / Dist0 : FVector(1.f, 0.f, 0.f);
		const float Pen = FMath::Min(MinD - Dist0, 45.f) * 0.5f;
		A->ApplyContactSeparate(-Nrm * Pen * 0.01f);
		B->ApplyContactSeparate(Nrm * Pen * 0.01f);
		const float Closing = FVector::DotProduct(A->GetVelocityM() - B->GetVelocityM(), Nrm); // >0: A drives into B
		const float RelSpeed = FMath::Abs(Closing);
		if (Closing > 0.f)
		{
			A->ApplyExternalPush(-Nrm, -Closing * 0.45f, Closing * 0.05f);
			B->ApplyExternalPush(Nrm, Closing * 0.55f, -Closing * 0.05f);
		}
		else
		{
			// resting overlap: push apart gently so cars cannot stick inside each other
			A->ApplyExternalPush(-Nrm, 0.6f, 0.f);
			B->ApplyExternalPush(Nrm, 0.6f, 0.f);
		}
		if (CarContactCooldown <= 0.f && RelSpeed > 1.2f)
		{
			CarContactCooldown = 0.35f;
			if (World) World->SpawnBurst(FVector((PA.X + PB.X) * 0.5f, (PA.Y + PB.Y) * 0.5f, (PA.Z + PB.Z) * 0.5f + 55.f), 6, 0.7f);
			if (Player && (A == Player || B == Player) && RelSpeed > 3.f) Player->AddDamage(FMath::Clamp(RelSpeed * 0.006f, 0.01f, 0.12f));
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] CAR CONTACT %s vs %s rel=%.1f m/s overlap=%.0fcm -> %.0fcm"), *A->GetDriverName(), *B->GetDriverName(), RelSpeed, MinD - Dist0, FMath::Max(0.f, MinD - (Dist0 + 2.f * Pen)));
		}
		}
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
	// P1: 90 s free-ride sprint timer (most caches secured before the clock hits zero).
	if (bSprintActive)
	{
		SprintTimeLeft -= Dt;
		if (SprintTimeLeft <= 0.f)
		{
			bSprintActive = false;
			SprintTimeLeft = 0.f;
			const int32 Gained = FMath::Max(0, CountSetBits(Save->CollectedMask) - SprintStartCaches);
			const bool bNewBest = Gained > Save->FreeRideSprintBest;
			if (bNewBest) Save->FreeRideSprintBest = Gained;
			SaveProfile();
			ShowBanner(FFuelLoc::T(TEXT("SPRINT COMPLETE")), FFuelLoc::Tf(TEXT("%d CACHES  //  BEST %d%s"), Gained, Save->FreeRideSprintBest, bNewBest ? TEXT("  //  NEW BEST") : TEXT("")), 2.8f, FLinearColor(1.f, 0.45f, 0.08f));
			PlayUISound(TEXT("SFX_Finish"), 0.85f);
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPRINT finished: %d caches (best %d)"), Gained, Save->FreeRideSprintBest);
		}
	}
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

	// P5: the loading screen owns the frame while the world is half-built; keep the gameplay flow out of Tick.
	if (Flow == EFuelFlow::Loading)
	{
		TickLoading(Dt);
		if (bAutoDemo) TickAutoDemo(Dt);
		return;
	}

	if (Flow == EFuelFlow::Countdown && Player)
	{
		if (!bCountdownArmed)
		{
			// P7: warmup gate over the start-grid view (the loading screen keeps covering the frame, see DrawFlow).
			// The countdown clock does not run until resources are drained AND the grid view has been rendered.
			if (TickEntryGate(Dt, true))
			{
				bCountdownArmed = true;
				CountdownTime = 3.9f;
				CountdownInt = 3;
				LastCountdownBeep = 0;
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] COUNTDOWN armed: track loaded + rendered (gate jobs=%d)"), GetEntryGateJobs());
			}
		}
		if (bCountdownArmed)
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
	}
	else if (Flow == EFuelFlow::Racing)
	{
		// Deterministic photo tours teleport the player across the whole route; running the race logic then fired the finish
		// (SS9 -> RESULT -> Results flow) and froze the tour at shot 9. The tour keeps its own pacing, so skip race updates.
		if (!(bAutoDemo && (AutoMode == 4 || AutoMode == 14 || AutoMode == 17 || AutoMode == 18))) UpdateRace(Dt);
	}
	else if (Flow == EFuelFlow::FreeRide)
	{
		UpdateFreeRide(Dt);
	}

	// Auto weather shifts from the 24h timetable: announce with a front-arrival banner (photo tours stay clean).
	if (World)
	{
		const EFuelWeather WNow = World->GetWeather();
		if (WNow != LastAnnouncedWeather)
		{
			LastAnnouncedWeather = WNow;
			if (!bAutoDemo && (Flow == EFuelFlow::FreeRide || Flow == EFuelFlow::Racing))
			{
				static const TCHAR* ShiftDesc[4] = { TEXT("CLEAR SKIES  //  OPEN DESERT"), TEXT("SANDSTORM FRONT  //  GRIP -8%"), TEXT("THUNDERCELLS  //  VISIBILITY LOW"), TEXT("BLIZZARD  //  GRIP -28%") };
				const FLinearColor ShiftCol[4] = { FLinearColor(1.f, 0.42f, 0.08f), FLinearColor(1.f, 0.62f, 0.2f), FLinearColor(0.45f, 0.55f, 1.f), FLinearColor(0.7f, 0.92f, 1.f) };
				const int32 WI = FMath::Clamp(static_cast<int32>(WNow), 0, 3);
				ShowBanner(FFuelText::WeatherName(WNow), FFuelLoc::T(ShiftDesc[WI]), 2.4f, ShiftCol[WI]);
			}
		}
	}

	if (bAutoDemo)
	{
		TickAutoDemo(Dt);
	}
}
