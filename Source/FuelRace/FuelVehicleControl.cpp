#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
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

void AFuelVehicle::ApplyExternalPush(const FVector& DirXY, float SpeedMps, float YawKick)
{
	FVector D(DirXY.X, DirXY.Y, 0.f);
	if (!D.Normalize()) return;
	VelM += D * SpeedMps;
	VelM.Z += FMath::Abs(SpeedMps) * 0.08f;
	OmegaW.Z += YawKick;
	CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(FMath::Abs(SpeedMps) / 9.f, 0.15f, 0.35f));
}

void AFuelVehicle::ApplyContactSeparate(const FVector& OffsetM)
{
	PosM.X += OffsetM.X;
	PosM.Y += OffsetM.Y;
}

void AFuelVehicle::ResetVehicleState()
{
	VelM = FVector::ZeroVector;
	OmegaW = FVector::ZeroVector;
	InThrottle = InBrake = InSteer = 0.f;
	SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
	bInHandbrake = false;
	bInBoost = false;
	bBoosting = false;
	Gear = 1; GearRatio = 0.f; GearShiftT = 0.f; GearShiftDir = 0.f;
	CamLookYawDeg = 0.f; PadLookX = 0.f;
	FlipTimer = StuckTimer = WrongWayTimer = AirborneTimer = IdleTime = 0.f;
	AirTime = 0.f;
	LastLanding = 0.f;
	NumGrounded = 0;
	SpeedKmh = ForwardSpeed = EngineRPM = 0.f;
	SlipAmount = 0.f;
	bHasCamState = false;
	const FVehicleSpec& Spec = GetSpec();
	MaxBoost = Spec.BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = MaxBoost;
	for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = Spec.RestLength; WheelSpin[I] = 0.f; bWheelContact[I] = false; WheelLoad[I] = 0.f; bWheelGroundValid[I] = false; WheelGroundFiltered[I] = 0.f; }
}

void AFuelVehicle::PlaceOnGround(float Xcm, float Ycm, const FVector& ForwardXY, bool bSnapCamNow)
{
	const FVehicleSpec& Spec = GetSpec();
	FVector F2D(ForwardXY.X, ForwardXY.Y, 0.f);
	if (!F2D.Normalize()) F2D = FVector::ForwardVector;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F2D.Y, F2D.X));
	RotQ = FRotator(0.f, Yaw, 0.f).Quaternion();
	const float GZ = FFuelTerrain::HeightCm(Xcm, Ycm) * 0.01f;
	PosM = FVector(Xcm * 0.01f, Ycm * 0.01f, GZ + EffRestLength() + Spec.WheelRadius + 0.04f);
	VelM = FVector::ZeroVector;
	OmegaW = FVector::ZeroVector;
	FlipTimer = 0.f;
	StuckTimer = 0.f;
	WrongWayTimer = 0.f;
	AirborneTimer = 0.f;
	for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = EffRestLength(); bWheelContact[I] = false; bWheelGroundValid[I] = false; WheelGroundFiltered[I] = 0.f; }
	ResetQaStats();
	SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
	if (bSnapCamNow) bHasCamState = false;
}

void AFuelVehicle::PlaceAtWorld(const FVector& GroundPosCm, const FVector& ForwardXY, bool bSnapCamNow)
{
	PlaceOnGround(GroundPosCm.X, GroundPosCm.Y, ForwardXY, bSnapCamNow);
}

void AFuelVehicle::RecoverToTrack(bool bBehind)
{
	const int32 Evt = FMath::Clamp(EventIdx, 0, FFuelEvents::Count() - 1);
	const FTrackData& T = FFuelTracks::Get(Evt);
	const int32 N = T.Samples.Num();
	if (N == 0) return;
	int32 Idx = FFuelTracks::NearestSampleIndex(Evt, FVector(PosM.X * 100.f, PosM.Y * 100.f, 0.f));
	// Open rally routes are a chain, not a loop: clamp instead of wrapping back to the start grid.
	Idx = FFuelTracks::IsOpen(Evt) ? FMath::Clamp(Idx + (bBehind ? -3 : 2), 0, N - 1) : (Idx + (bBehind ? -3 : 2) + N) % N;
	const FVector& P = T.Samples[Idx];
	const FVector& Dir = T.SampleDirs[Idx];
	PlaceOnGround(P.X, P.Y, Dir, true);
	AirTime = 0.f;
	bHasCamState = false;
}

void AFuelVehicle::SetControlsEnabled(bool bEnabled)
{
	bControlsEnabled = bEnabled;
	if (!bEnabled)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = true;
		bBoosting = false;
	}
}

void AFuelVehicle::SetAIControlled(bool bAI)
{
	bAIControlled = bAI;
}

void AFuelVehicle::SetFrozen(bool bInFrozen, bool bZeroVelocity)
{
	if (bInFrozen == bFrozen && !bZeroVelocity) return;
	bFrozen = bInFrozen;
	if (bFrozen)
	{
		// P23: freezing (pause menu / cutscene / parked capture) only halts the simulation (Tick skips SimulateStep).
		// It must NOT wipe the momentum: the pause menu used to open through here and zero VelM, so every resume
		// restarted from a standstill.  Only callers that explicitly ask (bZeroVelocity) clear the velocity.
		InThrottle = InBrake = InSteer = 0.f;
		bInBoost = false;
		bInHandbrake = false;
		bBoosting = false;
		SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
		if (bZeroVelocity)
		{
			VelM = FVector::ZeroVector;
			OmegaW = FVector::ZeroVector;
		}
	}
}

void AFuelVehicle::SetPadLook(float InPadLookX)
{
	PadLookX = FMath::Clamp(InPadLookX, -1.f, 1.f);
}

void AFuelVehicle::SetShowroomMode(bool bInShowroom, bool bInGarageOrbit)
{
	bShowroom = bInShowroom;
	bGarageOrbit = bInGarageOrbit;
	bFrozen = bInShowroom;
	if (bInShowroom)
	{
		ShowroomTime = 0.f;
		VelM = FVector::ZeroVector;
		OmegaW = FVector::ZeroVector;
		bHasCamState = false;
		bBoosting = false;
		InThrottle = InBrake = InSteer = 0.f;
		const FVehicleSpec& Spec = GetSpec();
		for (int32 I = 0; I < 4; ++I) WheelSusp[I] = EffRestLength();
	}
}

void AFuelVehicle::CycleCamera()
{
	CameraMode = (CameraMode + 1) % 3;
	bHasCamState = false;
}

void AFuelVehicle::SetTargetControl(int32 InControlIdx)
{
	TargetControlIdx = InControlIdx;
}

void AFuelVehicle::OnBoostPickup(float Amount)
{
	BoostMeter = FMath::Clamp(BoostMeter + Amount, 0.f, MaxBoost);
}

void AFuelVehicle::SetScriptedInput(float InTh, float InBr, float InSt, bool bInHb, bool bInBst)
{
	bScriptedDrive = true;
	ScriptTh = FMath::Clamp(InTh, 0.f, 1.f);
	ScriptBr = FMath::Clamp(InBr, 0.f, 1.f);
	ScriptSt = FMath::Clamp(InSt, -1.f, 1.f);
	bScriptHb = bInHb;
	bScriptBst = bInBst;
}

void AFuelVehicle::ResetQaStats()
{
	QaPitchPeakDeg = 0.f;
	QaPitchSumDeg = 0.f;
	QaPitchTime = 0.f;
	QaPitchRatePeak = 0.f;
	QaAirTimePeak = 0.f;
	QaStaticHits = 0;
	QaKnockHits = 0;
	QaCrushHits = 0;
	QaMaxImpactMps = 0.f;
	QaTopSpeedMps = 0.f;
	QaMaxBodyPenCm = 0.f;
}

FVector AFuelVehicle::GetForward2D() const
{
	FVector F = RotQ.GetForwardVector();
	F.Z = 0.f;
	return F.Normalize() ? F : FVector::ForwardVector;
}

FVector AFuelVehicle::GetRight2D() const
{
	FVector R = RotQ.GetRightVector();
	R.Z = 0.f;
	return R.Normalize() ? R : FVector::RightVector;
}

FVector AFuelVehicle::GetWheelContactWorld(int32 Index) const
{
	return (Index >= 0 && Index < 4) ? WheelContactWorld[Index] : PosM * 100.f;
}

FVector AFuelVehicle::GetWheelWorldLocation(int32 Index) const
{
	if (WheelMeshes.IsValidIndex(Index) && WheelMeshes[Index]) return WheelMeshes[Index]->GetComponentLocation();
	return PosM * 100.f;
}

void AFuelVehicle::SetPadInput(float InPadThrottle, float InPadBrake, float InPadSteer, bool bInPadHandbrake, bool bInPadBoost)
{
	PadThrottle = FMath::Clamp(InPadThrottle, 0.f, 1.f);
	PadBrake = FMath::Clamp(InPadBrake, 0.f, 1.f);
	PadSteer = FMath::Clamp(InPadSteer, -1.f, 1.f);
	bPadHandbrake = bInPadHandbrake;
	bPadBoost = bInPadBoost;
}

void AFuelVehicle::ReadPlayerInput(float Dt)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !bControlsEnabled || bFrozen)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = true;
		return;
	}
	if (bScriptedDrive)
	{
		// QA scripted drive (AutoMode 6 / 7): deterministic throttle / brake / steer regardless of input devices.
		InThrottle = ScriptTh; InBrake = ScriptBr; InSteer = ScriptSt; bInHandbrake = bScriptHb; bInBoost = bScriptBst;
		return;
	}
	auto Down = [PC](const FKey& Key) { return PC->IsInputKeyDown(Key); };
	const float KeyThrottle = (Down(EKeys::W) || Down(EKeys::Up)) ? 1.f : 0.f;
	const float KeyBrake = (Down(EKeys::S) || Down(EKeys::Down)) ? 1.f : 0.f;
	const float KeySteer = ((Down(EKeys::D) || Down(EKeys::Right)) ? 1.f : 0.f) - ((Down(EKeys::A) || Down(EKeys::Left)) ? 1.f : 0.f);
	// Keyboard is digital, the pad is analog: take whichever source is asking for more.
	InThrottle = FMath::Clamp(FMath::Max(KeyThrottle, PadThrottle), 0.f, 1.f);
	InBrake = FMath::Clamp(FMath::Max(KeyBrake, PadBrake), 0.f, 1.f);
	InSteer = FMath::Abs(PadSteer) > 0.001f ? PadSteer : KeySteer;
	bInHandbrake = Down(EKeys::SpaceBar) || bPadHandbrake;
	bInBoost = Down(EKeys::LeftShift) || Down(EKeys::RightShift) || bPadBoost;
}

void AFuelVehicle::UpdateAIInput(float Dt)
{
	if (!bControlsEnabled || bFrozen || bRaceFinished)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = false;
		return;
	}
	const FTrackData& T = FFuelTracks::Get(EventIdx);
	const int32 N = T.Samples.Num();
	if (N == 0) return;
	const int32 Idx = FFuelTracks::NearestSampleIndex(EventIdx, FVector(PosM.X * 100.f, PosM.Y * 100.f, 0.f));
	const float Speed = VelM.Size();
	int32 Look = 4 + FMath::Clamp(FMath::FloorToInt(Speed / 16.f), 0, 4);
	if (bAutoPilot && !bAIControlled && FFuelTracks::IsOpen(EventIdx))
	{
		// P25: the QA / demo pilot aims by DISTANCE (1.2 s of travel, 40-75 m, at least 2 samples) instead of a
		// fixed sample count.  On the SS1 sample spacing (17-31 m) a 4-8 sample step is 70-250 m of look-ahead:
		// the pilot cut the inside of the SS1 bends by 10-15 m past the ribbon edge and, once the P25 scale-up
		// made the boulders 2-3 m tall, slammed into solid rocks at 200+ km/h.  The AI grid keeps its P23
		// look-ahead untouched.  (0.8 s / 20 m was tried: Look = 1 sample at 30 km/h made the steering weave.)
		const float LookM = FMath::Clamp(Speed * 1.20f, 40.f, 75.f);
		float Acc = 0.f;
		int32 S = 0;
		while (S < 8 && Idx + S + 1 < N)
		{
			Acc += T.SampleDistances[Idx + S + 1] - T.SampleDistances[Idx + S];
			++S;
			if (Acc >= LookM) break;
		}
		Look = FMath::Clamp(S, 2, 8);
	}
	const FVector& Aim = FFuelTracks::IsOpen(EventIdx) ? T.Samples[FMath::Clamp(Idx + Look, 0, N - 1)] : T.Samples[(Idx + Look) % N];
	const FVector To(Aim.X * 0.01f - PosM.X, Aim.Y * 0.01f - PosM.Y, 0.f);
	const float Dist = To.Size();
	const FVector ToN = Dist > 0.01f ? To / Dist : GetForward2D();
	const FVector Fwd = GetForward2D();
	const float Delta = FMath::Atan2(Fwd.X * ToN.Y - Fwd.Y * ToN.X, Fwd.X * ToN.X + Fwd.Y * ToN.Y);
	const float AbsA = FMath::Abs(Delta);
	InSteer = FMath::Clamp(Delta / 0.55f, -1.f, 1.f);
	// P23: corner-speed limiter. With the 300 km/h top speed the bots (and the QA autopilot) need real braking
	// points: estimate the bend radius from the look-ahead chord (curvature ~ 2 * heading error / chord length) and
	// cap the speed so the car can still hold the bend (lateral budget ~ 6.8 m/s^2, lower for the demo pilot).
	const float AheadM = FMath::Max(Dist, 6.f);
	const float Kappa = 2.f * AbsA / AheadM;
	const float LatBudget = (bAutoPilot && !bAIControlled) ? 5.2f : 6.8f;
	const float VCorner = FMath::Clamp(FMath::Sqrt(LatBudget / FMath::Max(Kappa, 1e-4f)), 10.f, 92.f);
	// allow braking over roughly half the look-ahead distance at ~8 m/s^2
	float VAllowed = FMath::Min(FMath::Sqrt(VCorner * VCorner + 16.f * FMath::Max(0.f, AheadM * 0.55f)), 92.f);
	if (bAutoPilot && !bAIControlled && FFuelTracks::IsOpen(EventIdx))
	{
		// P25b (after the suspension sign fix restored the real 300 km/h pace): real braking points.  The 1.2 s
		// steering aim (<= 75 m) is far too late to shed speed for a fast bend - at 83 m/s that is 0.9 s away and a
		// 300 -> 120 km/h brake needs ~300 m.  Scan the next 450 m of the sampled line and cap the speed by the
		// fastest upcoming bend: v_here = sqrt(v_bend^2 + 2 a d).  Curvature per sample = heading change between
		// consecutive chords / mean chord length.  (AI rivals keep their P23 logic - they never reach 300 km/h.)
		const float LatScan = 5.2f;   // same lateral budget as the demo pilot's VCorner
		const float BrakeA = 6.5f;    // planned deceleration (brakes deliver up to ~13 m/s^2)
		float VScan = 92.f;
		const int32 KMax = FMath::Min(N - 2, Idx + 40);
		FVector PPrev(T.Samples[Idx].X * 0.01f, T.Samples[Idx].Y * 0.01f, 0.f);
		FVector PCur(T.Samples[Idx + 1].X * 0.01f, T.Samples[Idx + 1].Y * 0.01f, 0.f);
		for (int32 K = Idx + 1; K <= KMax; ++K)
		{
			const float DK = T.SampleDistances[K] - T.SampleDistances[Idx];
			if (DK > 450.f) break;
			const FVector PNext(T.Samples[K + 1].X * 0.01f, T.Samples[K + 1].Y * 0.01f, 0.f);
			const FVector D1 = PCur - PPrev, D2 = PNext - PCur;
			const float L1 = D1.Size2D(), L2 = D2.Size2D();
			float KappaK = 0.f;
			if (L1 > 1.f && L2 > 1.f)
			{
				const float Ang = FMath::Acos(FMath::Clamp(FVector::DotProduct(D1, D2) / (L1 * L2), -1.f, 1.f));
				KappaK = Ang / (0.5f * (L1 + L2));
			}
			const float VK = FMath::Clamp(FMath::Sqrt(LatScan / FMath::Max(KappaK, 1e-4f)), 10.f, 92.f);
			VScan = FMath::Min(VScan, FMath::Sqrt(VK * VK + 2.f * BrakeA * FMath::Max(0.f, DK - 8.f)));
			PPrev = PCur; PCur = PNext;
		}
		VAllowed = FMath::Min(VAllowed, VScan);
	}
	float Th = FMath::Clamp((VAllowed - Speed) / 6.f + 0.55f, 0.f, 1.f);
	if (bAutoPilot && !bAIControlled)
	{
		// Demo / QA driver: ease off a little earlier when entering fast corners so the capture car stays planted.
		const float CornerEase = FMath::Clamp((AbsA - 0.16f) / 0.40f, 0.f, 1.f);
		Th *= FMath::Lerp(1.f, 0.72f, CornerEase);
		// ...but never lift so far that the car stalls on the steep mountain switchbacks (SS7).
		if (Speed < 11.f) Th = FMath::Max(Th, 0.95f);
	}
	Th *= FMath::Lerp(0.90f, 1.0f, FMath::Clamp((Skill - 0.85f) / 0.15f, 0.f, 1.f));
	InThrottle = FMath::Clamp(Th, 0.f, 1.f);
	InBrake = (Speed > VAllowed + 1.f) ? FMath::Clamp((Speed - VAllowed) / 5.f, 0.25f, 1.f) : 0.f;
	bInHandbrake = false;
	const float Phase = FMath::Fmod(FMath::Max(0.f, GetWorld()->GetTimeSeconds() * 0.16f + GetUniqueID() * 0.37f), 1.f);
	bInBoost = (AbsA < 0.12f && Speed > 14.f && Speed < VAllowed * 0.85f && BoostMeter > 16.f && Phase < 0.55f);
}
