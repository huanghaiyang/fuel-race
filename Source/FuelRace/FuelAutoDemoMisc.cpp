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




	// Sinai deterministic photo tour: park the player at each stage's signature point and capture it.
void AFuelGameMode::AutoDemoPhoto(float Dt)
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
					// P2: every shot rides the re-laid Sinai route via the stage sampler. The old control-point table
					// (indices 39..64) was stale after the Gaea re-layout and clamped to the last control for four shots,
					// which is why SS06 / SS08 / SS09 / SS10 all parked on the same off-route flat and showed a grid floor.
					static const float ShotFrac[12] = { 0.012f, 0.12f, 0.30f, 0.92f, 0.35f, 0.45f, 0.52f, 0.40f, 0.42f, 0.56f, 0.90f, 0.86f };
					if (World) { P = World->SinaiStagePointCm(ShotStage[AutoShotIdx], ShotFrac[AutoShotIdx], &D); if (AutoShotIdx == 3) D = FRotator(0.f, -46.f, 0.f).RotateVector(D); }
					else { P = FFuelTracks::ControlPosCm(0, Ctrl); D = FFuelTracks::ControlDir(0, Ctrl); }

					Player->PlaceOnGround(P.X, P.Y, D, true);
					// Keep the HUD stage strip in sync with the stage the shot belongs to.
					Player->RaceSeq = ShotStage[AutoShotIdx];
					// P1: 3.2 s settle so freshly revealed 4K ground / road textures finish streaming before the capture
					// (1.6 s caught low mips on teleports to a brand-new stage: SS03 / SS05 came out blurry).
					AutoStageTime = 3.2f;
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

	// QA: static collider clearance audit against the Sinai racing line (logs BLOCK / TIGHT entries, then exits).
void AFuelGameMode::AutoDemoCol(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1;
		if (World) World->LogRouteClearance(6.0f, 1.15f);
	}
	AutoStageTime += Dt;
	if (AutoStageTime > 0.6f) ExitAutoDemo();
	return;
}

	// Dev cell jump: park on one QA-matrix cell and take a single shot, so a defect inside one 100 m cell can be
	// inspected in ~20 s instead of replaying the whole 10-stage rally.
void AFuelGameMode::AutoDemoCell(float Dt)
{
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (World) World->SetDevGridVisible(true); // P8: builds the lazy dev grid for cell QA
		if (Player)
		{
			Player->SetAutoPilot(false);
			Player->SetControlsEnabled(false);
			Player->SetFrozen(true);
		}
		AutoStage = 1; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 1)
	{
		// Wait out the 3.9 s start countdown; only then teleport and let the camera/HUD settle for a couple of seconds.
		if (Flow != EFuelFlow::Racing || !Player) return;
		if (AutoStageTime <= 0.f)
		{
			AutoStageTime = 2.4f;
			float CX = 0.f, CY = 0.f;
			if (!FFuelTerrain::SinaiGridCenterCm(AutoCellName, CX, CY))
			{
				UE_LOG(LogTemp, Error, TEXT("[FuelRace] cell jump: bad -Cell=%s (expected A1..S20)"), *AutoCellName);
				ExitAutoDemo();
				return;
			}
			const FVector P(CX + AutoCellOffM.X * 100.f, CY + AutoCellOffM.Y * 100.f, 0.f);
			// Face along the nearest point of the Sinai racing line unless -CellYaw overrides it.
			FVector Dir(1.f, 0.f, 0.f);
			const TArray<FVector>& Samples = FFuelTracks::Get(0).Samples;
			if (Samples.Num() > 4)
			{
				int32 BestI = 0;
				float BestD2 = TNumericLimits<float>::Max();
				for (int32 I = 0; I < Samples.Num(); ++I)
				{
					const float DDX = Samples[I].X - P.X, DDY = Samples[I].Y - P.Y;
					const float D2 = DDX * DDX + DDY * DDY;
					if (D2 < BestD2) { BestD2 = D2; BestI = I; }
				}
				Dir = (Samples[FMath::Min(BestI + 2, Samples.Num() - 1)] - Samples[FMath::Max(BestI - 2, 0)]).GetSafeNormal2D();
			}
			if (AutoCellYaw != 0.f) Dir = FRotator(0.f, AutoCellYaw, 0.f).RotateVector(FVector(1.f, 0.f, 0.f));
			int32 NearStage = 0; float NearDist = 0.f;
			FFuelTerrain::SinaiNearest(P.X, P.Y, NearStage, NearDist);
			Player->PlaceOnGround(P.X, P.Y, Dir, true);
			Player->RaceSeq = NearStage;
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] cell jump cell=%s pos=(%.0f,%.0f,%.0f) yaw=%.0f stage=%d offRoute=%.1fm"), *AutoCellName, P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y), FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), NearStage + 1, NearDist * 0.01f);
			return;
		}
		AutoStageTime -= Dt;
		if (AutoStageTime <= 0.f)
		{
			TakeShot(FString::Printf(TEXT("Cell_%s"), *AutoCellName));
			AutoStage = 9; AutoStageTime = 0.f;
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.0f) ExitAutoDemo();
	}
	return;
}

// P21 hollow-scatter close-up probe (`-AutoDemo -AutoMode=fhprobe [-ProbeStage=7] [-ProbeFracs=0.42,0.44,0.46]`):
// parks on the stage centreline at several fractions around the SS8 maze hollows and captures the FH rock / plant
// scatter at reading distance, so the albedo calibration / AO can be checked instead of only far silhouettes.
void AFuelGameMode::AutoDemoFHProbe(float Dt)
{
	static TArray<float> Fracs;
	static int32 ProbeStage = 7;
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
		Fracs.Reset();
		FString FracStr;
		if (FParse::Value(FCommandLine::Get(), TEXT("ProbeFracs="), FracStr, false))
		{
			TArray<FString> Parts;
			FracStr.ParseIntoArray(Parts, TEXT(","));
			for (const FString& P : Parts) Fracs.Add(FCString::Atof(*P));
		}
		if (Fracs.Num() == 0)
		{
			for (float F : { 0.40f, 0.43f, 0.45f, 0.47f, 0.49f, 0.52f }) Fracs.Add(F);
		}
		FParse::Value(FCommandLine::Get(), TEXT("ProbeStage="), ProbeStage);
		ProbeStage = FMath::Clamp(ProbeStage, 0, FuelConst::SinaiStageCount - 1);
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player && World)
		{
			if (AutoShotIdx < Fracs.Num())
			{
				if (AutoStageTime <= 0.f)
				{
					FVector D;
					const FVector P = World->SinaiStagePointCm(ProbeStage, Fracs[AutoShotIdx], &D);
					Player->PlaceOnGround(P.X, P.Y, D, true);
					Player->RaceSeq = ProbeStage;
					AutoStageTime = 2.6f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					TakeShot(FString::Printf(TEXT("FH_S%d_f%03d"), ProbeStage, FMath::RoundToInt(Fracs[AutoShotIdx] * 1000.f)));
					++AutoShotIdx; AutoStageTime = 0.f;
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
}

	// P1: fixed-vantage performance audit (`-AutoDemo -AutoMode=perf [-AutoRaceTime=12]`): drives the SS2 hero
// straight on autopilot for N seconds, logs average frame time / FPS and exits.
void AFuelGameMode::AutoDemoPerf(float Dt)
{
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		AutoStage = 1; AutoShotIdx = 0;
		AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoStage == 1)
	{
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.16f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->SetFrozen(false);
		Player->SetAutoPilot(true);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	AutoStageTime += Dt;
	// P10: measure the RAW frame delta (UWorld delta, not the 50 ms gameplay-clamped Dt). The old metric saturated at
	// 50.00 ms / 20.0 fps whenever the frame took longer, which hid every change in the slow (>50 ms) regime.
	const float RawDt = GetWorld() ? GetWorld()->GetDeltaSeconds() : Dt;
	AutoStatA += RawDt * 1000.f;
	AutoStatB += 1.f;
	AutoPhaseTime += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()); // GPU frame time (last completed frame)
	// P10 QA-only: env FR_PROFILE_GPU=1 → fire the engine's ProfileGPU table ~3 s into the perf window (needs WITH_PROFILEGPU).
	if (AutoShotIdx < 2 && AutoStageTime >= 3.0f + 0.5f * AutoShotIdx)
	{
		++AutoShotIdx;
		if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PROFILE_GPU")).IsEmpty())
		{
			GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PROFILE_GPU requested #%d"), AutoShotIdx);
		}
	}
	// P11 QA: optional driving screenshots (`FR_PERF_SHOTS=1`) to inspect wheel dust trails / scatter while moving.
	// Env-gated so the plain perf metric path stays untouched (no screenshot hitch in the timing window).
	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PERF_SHOTS")).IsEmpty())
	{
		static float PerfShotNext = 2.6f;
		static int32 PerfShotN = 0;
		if (PerfShotN < 4 && AutoStageTime >= PerfShotNext)
		{
			TakeShot(FString::Printf(TEXT("PERF_drive%d"), ++PerfShotN));
			PerfShotNext = AutoStageTime + 1.7f;
		}
	}
	if (AutoStageTime >= FMath::Max(5.f, AutoRaceCaptureTime))
	{
		const float AvgMs = AutoStatA / FMath::Max(1.f, AutoStatB);
		const float GpuMs = AutoPhaseTime / FMath::Max(1.f, AutoStatB);
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF avg=%.2f ms (%.1f fps) gpu=%.2f ms cpu=%.2f ms frames=%.0f window=%.1fs mode=perf raw=1"),
			AvgMs, 1000.f / FMath::Max(0.001f, AvgMs), GpuMs, AvgMs - GpuMs, AutoStatB, AutoStageTime);
		ExitAutoDemo();
	}
	return;
}

	// 40 km map scale tour (`-AutoMode=overview`): high free cameras showing the Red Sea shelf, far ergs,
	// Gaea mountain rim and the rally corridor footprint. Uses the same single-instance QA harness.
void AFuelGameMode::AutoDemoOverview(float Dt)
{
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
	APlayerController* OPC = UGameplayStatics::GetPlayerController(this, 0);
	if (!OPC) return;
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing) return;
		if (!OverviewCam)
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			OverviewCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector(FuelConst::SinaiOriginXCm - 1200000.f, -1200000.f, 650000.f), FRotator(-18.f, 45.f, 0.f), SP);
			if (OverviewCam)
			{
				OPC->SetViewTarget(OverviewCam);
				if (AHUD* H = OPC->GetHUD()) H->bShowHUD = false;
			}
		}
		AutoStage = 2; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 2 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 2.2f) { TakeShot(TEXT("Overview_Coast_40km")); AutoStage = 3; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 3 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f)
		{
			OverviewCam->SetActorLocationAndRotation(FVector(FuelConst::SinaiOriginXCm + 200000.f, -500000.f, 880000.f), FRotator(-17.f, 28.f, 0.f));
			AutoStage = 4; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 4 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("Overview_Erg_40km")); AutoStage = 5; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 5 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f)
		{
			OverviewCam->SetActorLocationAndRotation(FVector(FuelConst::SinaiOriginXCm + 80000.f, -180000.f, 300000.f), FRotator(-40.f, 12.f, 0.f));
			AutoStage = 6; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 6 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("Overview_RouteFootprint_40km")); AutoStage = 7; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 7 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f && World)
		{
			FVector P, D;
			P = World->SinaiStagePointCm(1, 0.45f, &D);
			OverviewCam->SetActorLocationAndRotation(P - D * 90000.f + FVector(0.f, 0.f, 80000.f), FRotator(-24.f, D.Rotation().Yaw, 0.f));
			AutoStage = 8; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 8 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("DuneRidge_SS02_Air")); AutoStage = 9; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 9 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f && World)
		{
			FVector P, D;
			P = World->SinaiStagePointCm(7, 0.50f, &D);
			OverviewCam->SetActorLocationAndRotation(P - D * 90000.f + FVector(0.f, 0.f, 75000.f), FRotator(-24.f, D.Rotation().Yaw, 0.f));
			AutoStage = 10; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 10 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("DuneRidge_SS08_Air")); AutoStage = 11; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 11)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.9f) ExitAutoDemo();
	}
	return;
}

	// Sculta prop close-up tour: paddock shots at the start line + one stage-side shot.
void AFuelGameMode::AutoDemoProps(float Dt)
{
	static const TCHAR* PName[4] = { TEXT("SP01_PaddockWide"), TEXT("SP02_PaddockRow"), TEXT("SP03_PaddockFuel"), TEXT("SP04_StageCones") };
	const int32 PCount = 4;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player)
		{
			if (AutoShotIdx < PCount)
			{
				if (AutoStageTime <= 0.f)
				{
					const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
					const FVector D0 = FFuelTracks::ControlDir(0, 0).GetSafeNormal2D();
					const FVector R0(-D0.Y, D0.X, 0.f);
					FVector P, D;
					if (AutoShotIdx == 0) { P = P0 - D0 * 300.f + R0 * 500.f; D = (D0 * 0.7f + R0 * 0.7f).GetSafeNormal2D(); }
					else if (AutoShotIdx == 1) { P = P0 - D0 * 1180.f + R0 * 900.f; D = (D0 * 0.55f + R0 * 0.84f).GetSafeNormal2D(); }
					else if (AutoShotIdx == 2) { P = P0 - D0 * 1500.f + R0 * 1350.f; D = (D0 * 0.85f + R0 * 0.35f).GetSafeNormal2D(); }
					else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5).GetSafeNormal2D(); }
					Player->PlaceOnGround(P.X, P.Y, D, true);
					AutoStageTime = 2.6f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					TakeShot(PName[AutoShotIdx]);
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

	// Sandstorm engine capture: SS2 dunes vantage, parked hero frame while the storm ramps up + tornado approaches,
	// sand drifts / flying stones accumulate, then autopilot drives through the storm. Logs engine + frame metrics.
void AFuelGameMode::AutoDemoStorm(float Dt)
{
	static TArray<double> StormFrameMs;
	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		StormFrameMs.Reset();
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoPhase == 0)
	{
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.22f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->ClearScriptedInput();
		Player->SetFrozen(true);
		Player->SetAutoPilot(false);
		Player->SetControlsEnabled(false);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		World->SetCheckpointMarker(SelectedEvent, FFuelTracks::GateControl(0, 1), true);
		World->SetWeather(EFuelWeather::Sandstorm, true);
		AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA start pos=(%.0f,%.0f,%.0f) fx=%s"), P.X, P.Y, P.Z,
			*World->GetSandstormDiag());
		return;
	}
	AutoStageTime += Dt;
	if (AutoStageTime > 0.8f) StormFrameMs.Add((double)Dt * 1000.0);
	if (AutoPhase == 1 && AutoStageTime >= 15.5f)
	{
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->SetAutoPilot(true);
		AutoPhase = 2;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA autopilot engaged at t=%.1f"), AutoStageTime);
	}
	static const float StormShotTimes[7] = { 2.6f, 6.6f, 10.6f, 14.6f, 18.6f, 22.6f, 26.6f };
	if (AutoShotIdx < 7 && AutoStageTime >= StormShotTimes[AutoShotIdx])
	{
		World->LogSandstormMetrics(FString::Printf(TEXT("storm t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
		TakeShot(FString::Printf(TEXT("Storm_%02d"), AutoShotIdx + 1));
		++AutoShotIdx;
	}
	if (AutoStageTime >= 28.0f)
	{
		World->LogSandstormMetrics(TEXT("storm final"));
		if (StormFrameMs.Num() > 1)
		{
			double Sum = 0.0, Peak = 0.0;
			for (double V : StormFrameMs) { Sum += V; Peak = FMath::Max(Peak, V); }
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA frames=%d avgFrameMs=%.2f avgFps=%.1f worstFrameMs=%.2f"),
				StormFrameMs.Num(), Sum / StormFrameMs.Num(), 1000.0 / FMath::Max(0.01, Sum / StormFrameMs.Num()), Peak);
		}
		ExitAutoDemo();
	}
	return;
}

	// P0 sandstorm algorithm sandbox (AutoMode=sandbox): SS2 dunes vantage, parked car, three side-by-side dioramas
	// (GPU sand bed, local 3D Eulerian dust volume + raymarch, TwisterForge-style tornado particle advection).
void AFuelGameMode::AutoDemoSandbox(float Dt)
{
	static TArray<double> SbFrameMs;
	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		SbFrameMs.Reset();
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoPhase == 0)
	{
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.22f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->ClearScriptedInput();
		Player->SetFrozen(true);
		Player->SetAutoPilot(false);
		Player->SetControlsEnabled(false);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		World->SetCheckpointMarker(SelectedEvent, FFuelTracks::GateControl(0, 1), true);
		World->SetWeather(EFuelWeather::Clear, true);
		AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA start pos=(%.0f,%.0f,%.0f)"), P.X, P.Y, P.Z);
		return;
	}
	AutoStageTime += Dt;
	if (AutoPhase == 1 && AutoStageTime >= 0.6f)
	{
		// Camera has settled on the parked car now; anchor the sandbox diorama in front-right of the view.
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.22f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		FVector CamLoc = P; FVector CamFwd = Dir;
		if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			CamLoc = PCM->GetCameraLocation();
			CamFwd = PCM->GetCameraRotation().Vector();
		}
		FActorSpawnParameters Sp2;
		Sp2.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SandboxActor = GetWorld()->SpawnActor<AFuelSandboxActor>(AFuelSandboxActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp2);
		if (SandboxActor) SandboxActor->InitSandbox(CamLoc, CamFwd);
		AutoPhase = 2; AutoStageTime = 0.f;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA initialized cam=(%.0f,%.0f,%.0f) fwd=(%.2f,%.2f,%.2f)"),
			CamLoc.X, CamLoc.Y, CamLoc.Z, CamFwd.X, CamFwd.Y, CamFwd.Z);
		return;
	}
	if (AutoPhase < 2 || !SandboxActor) return;
	if (AutoStageTime > 1.0f) SbFrameMs.Add((double)Dt * 1000.0);
	static const float SbShotTimes[6] = { 2.5f, 5.5f, 8.5f, 11.5f, 14.5f, 17.5f };
	if (AutoShotIdx < 6 && AutoStageTime >= SbShotTimes[AutoShotIdx])
	{
		SandboxActor->LogDiag(*FString::Printf(TEXT("sandbox t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
		TakeShot(FString::Printf(TEXT("Sandbox_%02d"), AutoShotIdx + 1));
		++AutoShotIdx;
	}
	if (AutoStageTime >= 19.5f)
	{
		SandboxActor->LogDiag(TEXT("sandbox final"));
		if (SbFrameMs.Num() > 1)
		{
			double Sum = 0.0, Peak = 0.0;
			for (double V : SbFrameMs) { Sum += V; Peak = FMath::Max(Peak, V); }
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA frames=%d avgFrameMs=%.2f avgFps=%.1f worstFrameMs=%.2f"),
				SbFrameMs.Num(), Sum / SbFrameMs.Num(), 1000.0 / FMath::Max(0.01, Sum / SbFrameMs.Num()), Peak);
		}
		ExitAutoDemo();
	}
	return;
}

void AFuelGameMode::AutoDemoDefault(float Dt)
{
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

// P19 wheel roostertail QA (`-AutoDemo -AutoMode=spray`): autopilot drives the SS2 dune straight on full throttle.
//   phase A (stage 2): stock chase camera — exactly what the player sees while driving
//   phase B (stage 3): low rear-quarter follow camera (~7.2 m back, 1.9 m up, off to the left) — both rear wheels and
//                      the whole gravel / grain fan in frame, HUD hidden
// Add FR_DUST_LOG=1 in the environment to get [FR-DUST] live-particle counts in Saved/Logs/FuelRace.log.
void AFuelGameMode::AutoDemoSpray(float Dt)
{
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
		if (Flow != EFuelFlow::Racing || !Player || !World) return;
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.16f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->SetFrozen(false);
		Player->SetAutoPilot(true);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (!Player || !World) return;

	if (AutoStage == 2)
	{
		AutoStageTime += Dt;
		static const float ShotAtA[4] = { 1.7f, 3.1f, 4.5f, 5.9f };
		if (AutoShotIdx < 4 && AutoStageTime >= ShotAtA[AutoShotIdx])
		{
			TakeShot(FString::Printf(TEXT("Spray_chase%d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
		if (AutoStageTime >= 7.6f)
		{
			APlayerController* SPC = UGameplayStatics::GetPlayerController(this, 0);
			if (!SprayCam)
			{
				FActorSpawnParameters SP;
				SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				SprayCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Player->GetActorLocation() + FVector(0.f, 0.f, 250.f), FRotator::ZeroRotator, SP);
			}
			if (SprayCam && SPC)
			{
				SPC->SetViewTarget(SprayCam);
				if (AHUD* H = SPC->GetHUD()) H->bShowHUD = false;
			}
			// Second pass: put the car back on the launch point so the rear-quarter pass films the same grounded launch
			FVector Dir2;
			const FVector P2 = World->SinaiStagePointCm(1, 0.16f, &Dir2);
			Dir2.Z = 0.f; Dir2 = Dir2.GetSafeNormal();
			Player->PlaceOnGround(P2.X, P2.Y, Dir2, true);
			Player->RaceSeq = 1;
			Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
			AutoStage = 3; AutoStageTime = 0.f; AutoShotIdx = 0;
		}
		return;
	}
	if (AutoStage == 3 && SprayCam)
	{
		const FVector F = Player->GetForward2D();
		const FVector R = Player->GetRight2D();
		const FVector CarLoc = Player->GetActorLocation();
		const FVector CamLoc = CarLoc - F * 660.f - R * 340.f + FVector(0.f, 0.f, 175.f);
		const FRotator CamRot = (CarLoc + FVector(0.f, 0.f, 42.f) - CamLoc).Rotation();
		SprayCam->SetActorLocationAndRotation(CamLoc, CamRot);
		AutoStageTime += Dt;
		static const float ShotAtB[6] = { 1.5f, 2.3f, 3.1f, 3.9f, 4.7f, 5.5f };
		if (AutoShotIdx < 6 && AutoStageTime >= ShotAtB[AutoShotIdx])
		{
			TakeShot(FString::Printf(TEXT("Spray_rear%d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
		if (AutoStageTime >= 6.4f)
		{
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] SPRAY QA done shots=%d speed=%.1f kmh"), AutoShotIdx + 4, Player->GetSpeedKmh());
			ExitAutoDemo();
		}
		return;
	}
	if (AutoStage == 3)
	{
		// camera actor vanished -> bail out instead of hanging the QA run
		ExitAutoDemo();
	}
}
