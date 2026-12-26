#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "Engine/Engine.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"
#include "FuelHudInternal.h"

void AFuelPlayerController::FuelCell(const FString& CellName, float YawDeg)
{
#if !UE_BUILD_SHIPPING
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !GM->Player || !GM->World) return;
	float CX = 0.f, CY = 0.f;
	if (!FFuelTerrain::SinaiGridCenterCm(CellName, CX, CY))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] FuelCell: unknown cell '%s' (expected A1..S20)"), *CellName);
		return;
	}
	FVector Dir = YawDeg != 0.f ? FRotator(0.f, YawDeg, 0.f).RotateVector(FVector(1.f, 0.f, 0.f)) : FVector(1.f, 0.f, 0.f);
	GM->Player->PlaceOnGround(CX, CY, Dir, true);
	GM->Player->FlipTimer = 0.f;
	GM->Player->StuckTimer = 0.f;
	int32 NearStage = 0; float NearDist = 0.f;
	FFuelTerrain::SinaiNearest(CX, CY, NearStage, NearDist);
	GM->Player->RaceSeq = NearStage;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] FuelCell %s -> pos=(%.0f,%.0f) stage=%d offRoute=%.1fm"), *CellName, CX, CY, NearStage + 1, NearDist * 0.01f);
#endif
}

void AFuelPlayerController::FuelGrid(int32 Show)
{
#if !UE_BUILD_SHIPPING
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (GM && GM->World) GM->World->SetDevGridVisible(Show != 0);
#endif
}

void AFuelPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM) return;

	// P5/P7: the loading screen owns the frame -- input is locked until the world/resources are ready
	// (the pending action starts automatically from AFuelGameMode::FinishLoading(); the start countdown is armed only
	// after the entry gate passed: resources compiled + streamed + grid view rendered).
	if (GM->Flow == EFuelFlow::Loading || GM->IsCountdownWarmup())
	{
		Pad.Poll(FMath::Clamp(DeltaTime, 0.0005f, 0.1f));
		if (GM->Player) { GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false); GM->Player->SetPadLook(0.f); }
		return;
	}

	const float Dt = FMath::Clamp(DeltaTime, 0.0005f, 0.1f);
	SmoothedFrameMs = FMath::Lerp(SmoothedFrameMs, Dt * 1000.f, 0.07f);
	SmoothedFPS = 1000.f / FMath::Max(0.01f, SmoothedFrameMs);

	// ----- XInput gamepad poll (synthetic pad while the -AutoMode=ui QA tour runs) -----
	if (GM->bAutoDemo)
	{
		if (GM->AutoMode == 5 && GM->bAutoPadActive)
		{
			Pad.SetVirtual(true);
			Pad.ProcessRaw(GM->AutoPadRaw, Dt);
		}
		else
		{
			if (Pad.IsVirtual()) Pad.SetVirtual(false);
			Pad.Poll(Dt);
			return;
		}
	}
	else
	{
		Pad.Poll(Dt);
	}
	// P1: live-apply the saved driving options (deadzone, FOV, sensitivity, assist) every frame.
	if (GM->Save)
	{
		Pad.SetDeadzones(GM->Save->GamepadDeadzone, GM->Save->GamepadDeadzone);
		if (GM->Player && GM->Flow != EFuelFlow::Menu && GM->Flow != EFuelFlow::Results)
		{
			GM->Player->SetPlayerTuning(GM->Save->FOV, GM->Save->SteerSensitivity, GM->Save->DriveAssist != 0);
		}
	}
	const FFuelPadFrame& F = Pad.Get();

	// ----- Keyboard edges (classic controls) -----
	int32 DX = 0, DY = 0;
	const bool bKbW = WasInputKeyJustPressed(EKeys::W) || WasInputKeyJustPressed(EKeys::Up);
	const bool bKbS = WasInputKeyJustPressed(EKeys::S) || WasInputKeyJustPressed(EKeys::Down);
	const bool bKbA = WasInputKeyJustPressed(EKeys::A) || WasInputKeyJustPressed(EKeys::Left);
	const bool bKbD = WasInputKeyJustPressed(EKeys::D) || WasInputKeyJustPressed(EKeys::Right);
	if (bKbW) DY -= 1;
	if (bKbS) DY += 1;
	if (bKbA) DX -= 1;
	if (bKbD) DX += 1;
	const bool bKbConfirm = WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar);
	const bool bKbBack = WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace);

	// ----- Active device detection (drives the HUD button prompts) -----
	static const FKey TrackedKeys[] = {
		EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right,
		EKeys::Enter, EKeys::SpaceBar, EKeys::Escape, EKeys::BackSpace, EKeys::LeftShift, EKeys::RightShift,
		EKeys::P, EKeys::C, EKeys::R, EKeys::V, EKeys::F2, EKeys::T, EKeys::U, EKeys::Q, EKeys::E
	};
	bool bKeyDown = false;
	for (const FKey& K : TrackedKeys)
	{
		if (IsInputKeyDown(K)) { bKeyDown = true; break; }
	}
	if (bKeyDown && bUsingGamepad)
	{
		bUsingGamepad = false;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Active input device -> KEYBOARD"));
	}
	if (F.bDirtyThisFrame && !bUsingGamepad)
	{
		bUsingGamepad = true;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Active input device -> GAMEPAD (XINPUT)"));
	}

	// F2 cycles the quality preset from anywhere (also works mid-race; a banner confirms the level).
	if (WasInputKeyJustPressed(EKeys::F2)) GM->CycleQualityPreset(1);

	// ----- Menu / pause / results: keyboard + gamepad feed the same MenuInput -----
	if (GM->Flow == EFuelFlow::Menu || GM->Flow == EFuelFlow::Paused || GM->Flow == EFuelFlow::Results)
	{
		if (F.bNavUp) DY -= 1;
		if (F.bNavDown) DY += 1;
		if (F.bNavLeft) DX -= 1;
		if (F.bNavRight) DX += 1;
		bool bConfirm = bKbConfirm || F.bA;
		bool bBack = bKbBack || F.bB;
		if (F.bStart)
		{
			if (GM->Page == EFuelPage::Pause || (GM->Page == EFuelPage::Options && GM->bOptionsFromPause)) bBack = true;
			else bConfirm = true;
		}
		if (GM->Player) { GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false); GM->Player->SetPadLook(0.f); }
		Pad.StopRumble();
		RumbleLow = RumbleHigh = RumbleImpulseLow = RumbleImpulseHigh = 0.f;
		if (GM->Page == EFuelPage::Garage && GM->Flow == EFuelFlow::Menu)
		{
			if (WasInputKeyJustPressed(EKeys::Q) || F.bLB) GM->CycleUpgradeSlot(-1);
			if (WasInputKeyJustPressed(EKeys::E) || F.bRB) GM->CycleUpgradeSlot(1);
			if (WasInputKeyJustPressed(EKeys::U) || F.bX) GM->TryBuyUpgrade(-1);
		}
		// P16 page shortcuts: T = tuning workshop (Garage) / event setup (Events), P = parts bin, Tab = preset / option, R = reset.
		if (GM->Flow == EFuelFlow::Menu)
		{
			if (WasInputKeyJustPressed(EKeys::T) || F.bY) GM->MenuAuxKey(0);
			if (WasInputKeyJustPressed(EKeys::P)) GM->MenuAuxKey(1);
			if (WasInputKeyJustPressed(EKeys::Tab)) GM->MenuAuxKey(2);
			if (WasInputKeyJustPressed(EKeys::R)) GM->MenuAuxKey(3);
		}
		if (DX != 0 || DY != 0 || bConfirm || bBack) GM->MenuInput(DX, DY, bConfirm, bBack);
		return;
	}

	// ----- Driving: push analog channels to the vehicle, then dispatch action buttons -----
	if (GM->Player)
	{
		const bool bDriveCtx = (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide || GM->Flow == EFuelFlow::Countdown);
		if (bDriveCtx) GM->Player->SetPadInput(F.Throttle, F.Brake, F.Steer, F.bDriftHeld, F.bBoostHeld);
		else GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
		// P23: right stick X looks around the car (chase camera orbits, hood camera turns its head).
		GM->Player->SetPadLook(bDriveCtx && GM->Flow != EFuelFlow::Countdown ? F.RightX : 0.f);
	}

	if (GM->Flow == EFuelFlow::Racing)
	{
		if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::P) || F.bStart)
		{
			GM->TogglePause();
			UpdatePadFeedback(Dt);
			return;
		}
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
		if (WasInputKeyJustPressed(EKeys::R) || F.bB) GM->ResetPlayerToTrack();
	}
	else if (GM->Flow == EFuelFlow::FreeRide)
	{
		if (WasInputKeyJustPressed(EKeys::Escape) || F.bStart)
		{
			GM->ReturnToMenu(EFuelPage::Root);
			UpdatePadFeedback(Dt);
			return;
		}
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
		if (WasInputKeyJustPressed(EKeys::R) || F.bB) GM->ResetPlayerToTrack();
		if (WasInputKeyJustPressed(EKeys::V) || F.bBack || F.bRB) GM->CycleFreeRideWeather();
		if (WasInputKeyJustPressed(EKeys::T) || F.bX) GM->StartFreeRideSprint();
	}
	else if (GM->Flow == EFuelFlow::Countdown)
	{
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
	}

	UpdatePadFeedback(Dt);
}

void AFuelPlayerController::UpdatePadFeedback(float Dt)
{
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	AFuelVehicle* Pl = GM ? GM->Player : nullptr;
	const bool bDriving = Pl && (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide);

	float TargetLow = 0.f, TargetHigh = 0.f;
	if (bDriving)
	{
		const float Spd = FMath::Clamp(FMath::Abs(Pl->GetForwardSpeed()) / 45.f, 0.f, 1.f);
		// Surface vibration: light on hard-pack, heavy when off the racing line or sliding.
		TargetLow = 0.08f + 0.20f * Spd * Spd;
		if (!Pl->bOnTrack) TargetLow = FMath::Max(TargetLow, 0.16f + 0.42f * Spd);
		if (Pl->SlipAmount > 0.35f) TargetLow = FMath::Max(TargetLow, 0.24f + 0.26f * FMath::Min(1.f, Pl->SlipAmount));
		// Nitro buzz on the high-frequency motor, faint rumble at speed otherwise.
		TargetHigh = Pl->IsBoostingNow() ? 0.58f : 0.07f * Spd;

		// Landing thump
		if (PrevAirTime > 0.22f && Pl->AirTime < 0.02f)
		{
			RumbleImpulseLow = FMath::Max(RumbleImpulseLow, FMath::Clamp(PrevAirTime / 1.1f, 0.35f, 1.f));
		}
		// Impact: a hard hit scrubs forward speed within a single frame
		const float CurFwd = Pl->GetForwardSpeed();
		const float Drop = PrevFwdSpeed - CurFwd;
		if (Drop > 4.5f)
		{
			RumbleImpulseLow = FMath::Max(RumbleImpulseLow, FMath::Clamp(Drop / 13.f, 0.25f, 1.f));
			// P1: hard impacts add body damage (penalises engine output, drawn on the HUD).
			Pl->AddDamage(FMath::Clamp((Drop - 4.5f) / 34.f, 0.004f, 0.10f));
		}
		// Checkpoint confirmation
		if (Pl->CheckpointFlash > LastCheckpointFlash + 0.2f)
		{
			RumbleImpulseHigh = FMath::Max(RumbleImpulseHigh, 0.68f);
		}
		PrevAirTime = Pl->AirTime;
		PrevFwdSpeed = CurFwd;
		LastCheckpointFlash = Pl->CheckpointFlash;
	}
	else
	{
		PrevAirTime = 0.f;
		PrevFwdSpeed = 0.f;
		LastCheckpointFlash = 0.f;
	}

	RumbleImpulseLow = FMath::Max(0.f, RumbleImpulseLow - Dt * 3.4f);
	RumbleImpulseHigh = FMath::Max(0.f, RumbleImpulseHigh - Dt * 3.8f);
	const float L = FMath::Clamp(FMath::Max(TargetLow, RumbleImpulseLow), 0.f, 1.f);
	const float H = FMath::Clamp(FMath::Max(TargetHigh, RumbleImpulseHigh), 0.f, 1.f);
	const float A = FMath::Clamp(Dt * 14.f, 0.f, 1.f);
	RumbleLow = FMath::Lerp(RumbleLow, L, A);
	RumbleHigh = FMath::Lerp(RumbleHigh, H, A);
	const float RInt = (GM && GM->Save) ? FMath::Clamp(GM->Save->RumbleIntensity, 0.f, 1.f) : 1.f;
	Pad.SetRumble(RumbleLow * RInt, RumbleHigh * RInt);
}
