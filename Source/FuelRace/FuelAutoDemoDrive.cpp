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
#include "Camera/CameraComponent.h"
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




	// Direct race capture mode: skip menus, start the chosen event with autopilot.
void AFuelGameMode::AutoDemoRace(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(AutoEvent);
		if (Player) Player->SetAutoPilot(true);
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0; AutoShotEveryTimer = 0.f;
		return;
	}
	if (Flow == EFuelFlow::Racing)
	{
		AutoStageTime += Dt;
		// P23 QA telemetry: speed / gear / rpm / crash + crush counters once a second.
		{
			AutoStatB += Dt;
			if (AutoStatB >= 1.f && Player)
			{
				AutoStatB = 0.f;
				const FVector PMT = Player->GetChassisWorldPosM();
				UE_LOG(LogTemp, Log, TEXT("[FR-P23] t=%.1f kmh=%.0f gear=%d rpm=%.2f crush=%d static=%d knocked=%d seq=%d pos=(%.0f,%.0f)"),
					AutoStageTime, Player->GetSpeedKmh(), Player->GetGear(), Player->GetGearRatio(),
					Player->QaCrushHits, Player->QaStaticHits, Player->QaKnockHits, Player->RaceSeq, PMT.X, PMT.Y);
			}
		}
		// Debug: periodic drive screenshots (`-AutoShotEvery=<sec>`): Drive_NNN_SEC.
		if (AutoShotEvery > 0.1f)
		{
			AutoShotEveryTimer += Dt;
			if (AutoShotEveryTimer >= AutoShotEvery)
			{
				AutoShotEveryTimer = 0.f;
				const FVector PM = Player ? Player->GetChassisWorldPosM() : FVector::ZeroVector;
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] DRIVESHOT t=%.1f seq=%d pos=(%.0f,%.0f) cell=%s"),
					AutoStageTime, Player ? Player->RaceSeq : -1, PM.X, PM.Y,
					*FFuelTerrain::SinaiGridNameCm(PM.X * 100.f, PM.Y * 100.f));
				TakeShot(FString::Printf(TEXT("Drive_%02d"), FMath::RoundToInt(AutoStageTime)));
			}
		}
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

	// Free ride weather tour
void AFuelGameMode::AutoDemoFreeRide(float Dt)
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

void AFuelGameMode::AutoDemoSinai(float Dt)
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
			const FVector RPM = Player->GetChassisWorldPosM();
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] sinai RESET seq=%d cell=%s pos=(%.0f,%.0f,%.0f) flipTime=%.2f stuckTime=%.2f spd=%.1f"),
				Player->RaceSeq, *FFuelTerrain::SinaiGridNameCm(RPM.X * 100.f, RPM.Y * 100.f), RPM.X, RPM.Y, RPM.Z, Player->FlipTimer, Player->StuckTimer, Player->GetForwardSpeed());
			if (World) World->LogCollidersNear(FVector(RPM.X * 100.f, RPM.Y * 100.f, RPM.Z * 100.f), 1600.f);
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

	// Sinai 10-stage autopilot tour: drive Event 0 end to end, one shot at the start grid and one whenever a gate is cleared.
	// Pitch / stability measurement on one Sinai stage: -AutoMode=pitch -AutoEvent=<stage 0..9> [-NoPitchFix].
	// Teleports the player to the stage entry, hands control to the QA autopilot for 16 s and logs peak/mean body pitch.
void AFuelGameMode::AutoDemoPitch(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		if (Player) Player->SetAutoPilot(false);
		AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player) return;
	if (AutoPhase == 0)
	{
		int32 Stage = AutoEvent;
		FParse::Value(FCommandLine::Get(), TEXT("PitchStage="), Stage);
		Stage = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
		AutoPitchStage = Stage;
		FVector Dir;
		// Optional -PitchAtM=<metres into stage>: QA teleport point for inspecting a specific spot on the stage.
		float PitchAtM = -1.f;
		FParse::Value(FCommandLine::Get(), TEXT("PitchAtM="), PitchAtM);
		const float StageLenM = FMath::Max(1.f, World->SinaiStageLengthM(Stage));
		const float EntryFrac = PitchAtM >= 0.f ? FMath::Clamp(PitchAtM / StageLenM, 0.004f, 0.985f) : 0.015f;
		const FVector P = World->SinaiStagePointCm(Stage, EntryFrac, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		// Put the QA driver at the entry of this stage with the matching gate target so the autopilot follows the stage.
		Player->RaceSeq = Stage;
		const int32 TargetGate = FFuelTracks::GateControl(0, Stage);
		Player->SetTargetControl(TargetGate);
		World->SetCheckpointMarker(SelectedEvent, TargetGate, true);
		Player->SetAutoPilot(true);
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		Player->ResetQaStats();
		AutoPhase = 1; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] PitchTest start stage=%d pitchFix=%d"), Stage, FParse::Param(FCommandLine::Get(), TEXT("NoPitchFix")) ? 0 : 1);
	}
	else if (AutoPhase == 1)
	{
		AutoPhaseTime += Dt;
		if (Player->FlipTimer > 1.2f || Player->StuckTimer > 2.6f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] PitchTest recover t=%.2f flip=%.2f stuck=%.2f spd=%.2f pos=(%.0f,%.0f,%.0f)"),
				AutoPhaseTime, Player->FlipTimer, Player->StuckTimer, Player->GetVelocity().Size(),
				Player->GetActorLocation().X, Player->GetActorLocation().Y, Player->GetActorLocation().Z);
			Player->RecoverToTrack(true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			++Player->Resets;
		}
		if (AutoPhaseTime >= 5.0f && AutoShotIdx == 0)
		{
			TakeShot(FString::Printf(TEXT("Pitch_S%02d_A"), AutoPitchStage + 1));
			++AutoShotIdx;
		}
		if (AutoPhaseTime >= 11.0f && AutoShotIdx == 1)
		{
			TakeShot(FString::Printf(TEXT("Pitch_S%02d_B"), AutoPitchStage + 1));
			++AutoShotIdx;
		}
		if (AutoPhaseTime >= 16.0f)
		{
			const float Mean = Player->QaPitchTime > 0.05f ? Player->QaPitchSumDeg / Player->QaPitchTime : 0.f;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] PitchTest stage=%d pitchFix=%d time=%.1f peakDeg=%.2f meanDeg=%.2f peakRate=%.2f airPeak=%.2f topMps=%.1f bodyPen=%.1f resets=%d"),
				AutoPitchStage + 1, FParse::Param(FCommandLine::Get(), TEXT("NoPitchFix")) ? 0 : 1, AutoPhaseTime,
				Player->QaPitchPeakDeg, Mean, Player->QaPitchRatePeak, Player->QaAirTimePeak, Player->QaTopSpeedMps, Player->QaMaxBodyPenCm, Player->Resets);
			Player->ClearScriptedInput();
			AutoPhase = 2; AutoPhaseTime = 0.f;
		}
	}
	else
	{
		AutoPhaseTime += Dt;
		if (AutoPhaseTime >= 0.35f) ExitAutoDemo();
	}
	return;
}

	// Collision QA: (A) plough across the SS1 barrier line / flag poles (knockable props),
	// (B) drive into the SS10 finish-gantry tower leg (static collider) and verify the stop/bounce.
void AFuelGameMode::AutoDemoHit(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		if (Player) Player->SetAutoPilot(false);
		AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player) return;
	switch (AutoPhase)
	{
	case 0:
	{
		// SS2 start straight: barrier rows flank the carriageway from At = 2 m to 164 m (lateral = HW + 1.05 m).
		// SS1 itself (ctrl 0 -> ctrl 4) is the paved Gulf of Suez highway run-in and carries no barrier rows.
		const float LenM = FMath::Max(100.f, World->SinaiStageLengthM(0));
		const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(0) * 0.01f;
		const float LineLat = HW + 1.05f;
		FVector D;
		const FVector P0 = World->SinaiStagePointCm(0, 34.f / LenM, &D);
		D.Z = 0.f; D = D.GetSafeNormal();
		const FVector R(-D.Y, D.X, 0.f);
		const float Ang = FMath::DegreesToRadians(16.f);
		const FVector Aim = (D * FMath::Cos(Ang) + R * FMath::Sin(Ang)).GetSafeNormal();
		const FVector S = P0 + R * ((LineLat - 2.45f) * 100.f);
		Player->SetAutoPilot(false);
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(S.X, S.Y, Aim, true);
		Player->ResetQaStats();
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoBaseProps = World->CountKnockedProps();
		AutoPhase = 1; AutoPhaseTime = 0.f; AutoShotIdx = 0; AutoStatA = 0.f; AutoStatB = 0.f; AutoDiagTimer = 0.f;
		FVector StartNear; FQuat StartNearQ;
		World->GetNearestKnockableInfo(S, 1600.f, StartNear, StartNearQ);
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest A start: colliders=%d knockables=%d knockedProps=%d len=%.0f HW=%.1f start=(%.0f,%.0f) dir=(%.2f,%.2f) right=(%.2f,%.2f) nearProp=(%.0f,%.0f,%.0f)"),
			World->GetColliderCount(), World->GetKnockableCount(), AutoBaseProps, LenM, HW, S.X, S.Y, D.X, D.Y, R.X, R.Y, StartNear.X, StartNear.Y, StartNear.Z);
		World->LogCollidersNear(P0 + R * (LineLat * 100.f), 600.f);
		break;
	}
	case 1:
	{
		AutoPhaseTime += Dt;
		AutoDiagTimer -= Dt;
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoStatA = FMath::Max(AutoStatA, Player->GetForwardSpeed());
		if (AutoPhaseTime >= 1.05f && AutoShotIdx == 0) { TakeShot(TEXT("Hit_A1_Barriers")); ++AutoShotIdx; }
		if (AutoPhaseTime >= 1.70f && AutoShotIdx == 1) { TakeShot(TEXT("Hit_A2_Knock")); ++AutoShotIdx; }
		// QA diagnostic trace (every ~0.25 s): world position, speed, hit counters and what was knocked.
		if (AutoDiagTimer <= 0.f)
		{
			AutoDiagTimer = 0.25f;
			const FVector PM = Player->GetChassisWorldPosM() * 100.f;
			FVector NearC; FQuat NearQ;
			World->GetNearestKnockableInfo(PM, 1600.f, NearC, NearQ);
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest A trace t=%.2f pos=(%.0f,%.0f,%.0f) spd=%.1f knock=%d static=%d knocked=%d nearProp=(%.0f,%.0f,%.0f)"),
				AutoPhaseTime, PM.X, PM.Y, PM.Z, Player->GetForwardSpeed(), Player->QaKnockHits, Player->QaStaticHits, World->CountKnockedProps(),
				NearC.X, NearC.Y, NearC.Z);
		}
		if (AutoPhaseTime >= 2.8f)
		{
			const int32 KnockedNow = World->CountKnockedProps();
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest A done: knockHits=%d staticHits=%d maxImpact=%.2f topMps=%.1f bodyPen=%.1f knockedProps=%d (+%d)"),
				Player->QaKnockHits, Player->QaStaticHits, Player->QaMaxImpactMps, AutoStatA, Player->QaMaxBodyPenCm, KnockedNow, KnockedNow - AutoBaseProps);
			Player->ClearScriptedInput();
			AutoPhase = 2; AutoPhaseTime = 0.f;
		}
		break;
	}
	case 2:
	{
		// Gate 8 (SS10 start, highway gantry, legs at +-8.5 m): the +11.2 m landscape lamps and +10.4 m gate flags
		// flank the finish straight, so line up on the +7.9 m lane that meets only the right-hand tower leg.
		// Finish gantry (SS10 end, stage 9 of the route sampler): follow the real finish-straight tangent so the
		// approach lane is measured against the boulevard instead of the control-point chord.
		const float Len9 = FMath::Max(100.f, World->SinaiStageLengthM(9));
		FVector Dg;
		const FVector Pend = World->SinaiStagePointCm(9, 1.0f, &Dg);
		const FVector S = World->SinaiStagePointCm(9, 1.f - 42.f / Len9, &Dg) + FVector(-Dg.Y, Dg.X, 0.f) * 1100.f;
		Dg.Z = 0.f; Dg = Dg.GetSafeNormal();
		const FVector Pg = Pend;
		World->LogCollidersNear(Pg, 2400.f);
		Player->SetAutoPilot(false);
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(S.X, S.Y, Dg, true);
		Player->ResetQaStats();
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoBaseProps = World->CountKnockedProps();
		AutoPhase = 3; AutoPhaseTime = 0.f; AutoShotIdx = 0; AutoStatA = 0.f; AutoStatB = -1.f;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest B start: gatePos=(%.0f,%.0f) startPos=(%.0f,%.0f)"),
			Pg.X, Pg.Y, S.X, S.Y);
		break;
	}
	case 3:
	{
		AutoPhaseTime += Dt;
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		const float Spd = Player->GetForwardSpeed();
		if (AutoPhaseTime >= 2.10f && AutoShotIdx == 0) { TakeShot(TEXT("Hit_B1_Approach")); ++AutoShotIdx; }
		if (Player->QaStaticHits == 0)
		{
			AutoStatA = Spd; // last frame speed before contact
		}
		else if (AutoShotIdx == 1)
		{
			AutoStatB = Spd; // first frame speed after contact
			TakeShot(TEXT("Hit_B2_Impact"));
			AutoShotIdx = 2;
		}
		if (AutoPhaseTime >= 4.3f)
		{
			const int32 KnockedNow = World->CountKnockedProps();
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest B done: staticHits=%d knockHits=%d maxImpact=%.2f speedBefore=%.1f speedAfter=%.1f bodyPen=%.1f knockedProps=%d (+%d)"),
				Player->QaStaticHits, Player->QaKnockHits, Player->QaMaxImpactMps, AutoStatA, AutoStatB, Player->QaMaxBodyPenCm, KnockedNow, KnockedNow - AutoBaseProps);
			Player->ClearScriptedInput();
			AutoPhase = 4; AutoPhaseTime = 0.f;
		}
		break;
	}
	default:
	{
		AutoPhaseTime += Dt;
		if (AutoPhaseTime >= 0.4f) ExitAutoDemo();
		break;
	}
	}
	return;
}

	// 24h day/night + dynamic weather tour: one parked camera per clock hour (sunrise → noon → golden hour → night).
void AFuelGameMode::AutoDemoDayCycle(float Dt)
{
	static const float DcHour[8] = { 6.05f, 8.5f, 12.4f, 15.4f, 17.05f, 18.25f, 21.0f, 0.4f };
	static const int32 DcStage[8] = { 1, 2, 4, 3, 1, 8, 1, 9 };
	static const float DcT[8] = { 0.5f, 0.5f, 0.5f, 0.92f, 0.62f, 0.5f, 0.5f, 0.35f };
	static const TCHAR* DcName[8] = {
		TEXT("Day_0605_Sunrise"), TEXT("Day_0830_Morning"), TEXT("Day_1230_Noon"), TEXT("Day_1530_Afternoon"),
		TEXT("Day_1705_Golden"), TEXT("Day_1825_Dusk"), TEXT("Day_2100_Night"), TEXT("Day_0030_MidnightCity")
	};
	const int32 N = 8;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (World) { World->SetDayMinutes(720.f); World->SetDynamicWeatherEnabled(false); World->SetWeather(EFuelWeather::Clear, true); }
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player)
		{
			if (AutoShotIdx < N)
			{
				if (AutoStageTime <= 0.f)
				{
					FVector P, D;
					if (World) P = World->SinaiStagePointCm(DcStage[AutoShotIdx], DcT[AutoShotIdx], &D);
					else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5); }
					Player->PlaceOnGround(P.X, P.Y, D, true);
					Player->RaceSeq = DcStage[AutoShotIdx];
					if (World) World->SetTimeOfDayHours(DcHour[AutoShotIdx]);
					AutoStageTime = 3.2f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					TakeShot(DcName[AutoShotIdx]);
					AutoShotIdx++;
					AutoStageTime = 0.f;
				}
			}
			else { AutoStage = 9; AutoStageTime = 0.f; }
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

	// P27 celestial QA (`-AutoDemo -AutoMode=cel`): a free camera aimed straight at the sun / moon, so the
	// M_FuelCelestial discs and the facing-sun scene vignette can be inspected — the chase camera only reaches
	// ~ +6° above the horizon and never frames a daytime sun.
void AFuelGameMode::AutoDemoCelestial(float Dt)
{
	static const float CelHour[6] = { 17.0f, 17.0f, 12.4f, 18.15f, 21.0f, 0.4f };
	static const int32 CelAim[6] = { 0, 1, 0, 0, 2, 2 }; // 0 = sun, 1 = horizontally away from the sun, 2 = moon
	static const TCHAR* CelName[6] = {
		TEXT("Cel_1700_Sun"), TEXT("Cel_1700_NoVignette"), TEXT("Cel_1230_NoonSun"),
		TEXT("Cel_1815_Sunset"), TEXT("Cel_2100_Moon"), TEXT("Cel_0030_Moon")
	};
	const int32 N = 6;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (World) { World->SetDayMinutes(720.f); World->SetDynamicWeatherEnabled(false); World->SetWeather(EFuelWeather::Clear, true); }
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	APlayerController* CPC = UGameplayStatics::GetPlayerController(this, 0);
	if (!CPC || !World) return;
	if (AutoStage == 1 && Flow == EFuelFlow::Racing && Player)
	{
		if (AutoShotIdx < N)
		{
			if (AutoStageTime <= 0.f)
			{
				FVector P, D;
				P = World->SinaiStagePointCm(1, 0.5f, &D);
				World->SetTimeOfDayHours(CelHour[AutoShotIdx]);
				FVector Tgt(0.f, 1.f, 0.5f);
				if (CelAim[AutoShotIdx] == 0) Tgt = World->GetSunDirection();
				else if (CelAim[AutoShotIdx] == 2) Tgt = World->GetMoonDirection();
				else { const FVector S = World->GetSunDirection(); Tgt = FVector(-S.X, -S.Y, 0.24f).GetSafeNormal(); }
				Tgt = Tgt.GetSafeNormal();
				const FVector Hn = FVector(-Tgt.X, -Tgt.Y, 0.f).GetSafeNormal();
				const float GZ = FFuelTerrain::HeightCm(P.X, P.Y);
				FVector CamPos(P.X + Hn.X * 1100.f, P.Y + Hn.Y * 1100.f, FFuelTerrain::HeightCm(P.X + Hn.X * 1100.f, P.Y + Hn.Y * 1100.f) + 300.f);
				FActorSpawnParameters SP;
				SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), CamPos, Tgt.Rotation(), SP);
				if (Cam)
				{
					Cam->GetCameraComponent()->SetFieldOfView(76.f);
					CPC->SetViewTarget(Cam);
					if (AHUD* Hh = CPC->GetHUD()) Hh->bShowHUD = false;
				}
				UE_LOG(LogTemp, Display, TEXT("[FR-CEL] shot=%s hour=%.2f sunZ=%.2f moonZ=%.2f camPitch=%.1f groundZ=%.0f"),
					CelName[AutoShotIdx], CelHour[AutoShotIdx], World->GetSunDirection().Z, World->GetMoonDirection().Z, Tgt.Rotation().Pitch, GZ);
				AutoStageTime = 3.2f;
			}
			AutoStageTime -= Dt;
			if (AutoStageTime <= 0.f)
			{
				TakeShot(CelName[AutoShotIdx]);
				AutoShotIdx++;
				AutoStageTime = 0.f;
			}
		}
		else { AutoStage = 9; AutoStageTime = 0.f; }
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

	// P6 wind/sand-flow probe (`-AutoDemo -AutoMode=17|wind`): parked on the SS02 dune vantage, three frames 2.2 s apart.
	// With FR_WIND_BOOST amplifying the wind level, consecutive frames prove the terrain-shader flow is animating (ripple
	// creep, gust sheets, saltation streaks, spindrift) while the camera, car and HUD stay fixed between captures.
void AFuelGameMode::AutoDemoWind(float Dt)
{
	static const TCHAR* WindShot[3] = { TEXT("Wind_A"), TEXT("Wind_B"), TEXT("Wind_C") };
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
	if (AutoStage == 1 && Flow == EFuelFlow::Racing && Player)
	{
		if (AutoShotIdx == 0 && AutoStageTime <= 0.f)
		{
			FVector P, D;
			if (World) { P = World->SinaiStagePointCm(1, 0.12f, &D); } // SS02 dunes hero vantage
			else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5); }
			Player->PlaceOnGround(P.X, P.Y, D, true);
			Player->RaceSeq = 1;
			AutoStageTime = 3.2f; // same settle as the photo tour (texture streaming)
		}
		AutoStageTime -= Dt;
		if (AutoStageTime <= 0.f)
		{
			TakeShot(WindShot[AutoShotIdx]);
			++AutoShotIdx;
			if (AutoShotIdx >= 3) { AutoStage = 9; AutoStageTime = 0.f; }
			else { AutoStageTime = 2.2f; }
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}
