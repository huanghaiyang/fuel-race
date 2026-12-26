#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
#include "FuelGraphics.h"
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

void AFuelVehicle::SimulateStep(float Dt)
{
	const FVehicleSpec& Spec = GetSpec();
	const FVector BodyFwd = RotQ.GetForwardVector();
	const FVector BodyRight = RotQ.GetRightVector();

	// P16: garage tuning modifiers decoded once per step (all default to the stock spec values at 0.5 norm).
	const float TuneMass = Spec.Mass * Tuning.MassScale;
	const float TuneEngineAccel = Spec.EngineAccel * Tuning.Power;
	const float TuneBoostAccel = Spec.BoostAccel * Tuning.Boost;
	const float TuneTopSpeed = Spec.TopSpeed * Tuning.TopSpeed;
	const float TuneHandling = Spec.Handling * Tuning.Steering;
	const float TuneGrip = Spec.Grip * Tuning.Grip;
	const float TuneSpringK = Spec.SpringK * Tuning.SpringRate;
	const float TuneSpringC = Spec.SpringC * Tuning.SpringCDamp;
	const float TuneRestLen = Spec.RestLength + Tuning.RideHeightCm * 0.01f;

	FVector ForceSum(0.f, 0.f, -9.81f * TuneMass);
	FVector TorqueSum = FVector::ZeroVector;

	FVector Fwd2D(BodyFwd.X, BodyFwd.Y, 0.f);
	if (!Fwd2D.Normalize()) Fwd2D = FVector::ForwardVector;
	const float SpeedAlong = FVector::DotProduct(VelM, Fwd2D);

	const float SpeedAbs = FMath::Abs(SpeedAlong);
	// P26 ("让车辆转弯更容易些"): more lock (34 -> 36 deg), keeps steering effort at speed (7.5 -> 11.5 deg at top speed)
	// and a gentler fall-off exponent (0.7 -> 0.62) so hairpins are still steerable at 100+ km/h.
	const float SteerMaxRad = FMath::DegreesToRadians(FMath::Lerp(36.f, 11.5f, FMath::Pow(FMath::Clamp(SpeedAbs / (TuneTopSpeed * 0.9f), 0.f, 1.f), 0.62f))) * TuneHandling;
	SteerAngleRad = SteerSmoothed * SteerMaxRad * (NumGrounded > 0 ? 1.f : 0.45f);

	// Throttle / brake / reverse arbitration
	float DriveCmd = 0.f;
	float BrakeCmd = 0.f;
	const float Th = bControlsEnabled ? ThrottleSmoothed : 0.f;
	const float Br = bControlsEnabled ? BrakeSmoothed : 1.f;
	if (Th > 0.01f)
	{
		if (SpeedAlong < -1.0f) BrakeCmd = 1.f;
		else DriveCmd = Th;
	}
	if (Br > 0.01f)
	{
		if (SpeedAlong > 1.0f) BrakeCmd = FMath::Max(BrakeCmd, Br);
		else if (Th < 0.05f) DriveCmd = -0.55f * Br;
	}
	if (!bControlsEnabled)
	{
		BrakeCmd = 1.f;
		DriveCmd = 0.f;
	}

	// P23: AI rivals keep their pre-P23 pace (the player's top speed went to 300 km/h; the AI envelope is scaled to ~215
	// so the rally stays racy without the bots overshooting every bend).
	const float AISpeedScale = bAIControlled ? FMath::Lerp(0.68f, 0.72f, FMath::Clamp((Skill - 0.85f) / 0.15f, 0.f, 1.f)) : 1.f;
	const float TopSpeed = TuneTopSpeed * AISpeedScale * (bBoosting ? 1.10f : 1.f);

	// ---- P23: automatic gearbox state machine ------------------------------------------------------------
	// Runs on forward speed: shift up near the redline of the current gear while on throttle, and drop a gear as
	// soon as the car falls below 42 % of the gear below's rpm band (engine braking / braking into a corner).
	{
		const float VRef = FMath::Max(TopSpeed, 1.f);
		const float SpeedPos = FMath::Max(SpeedAlong, 0.f);
		if (GearShiftT <= 0.f)
		{
			if (Gear < FuelGear::NumGears && DriveCmd > 0.05f && SpeedPos > FuelGear::UpShiftR * VRef * FuelGear::TopFrac[Gear - 1])
			{
				++Gear;
				GearShiftT = FuelGear::ShiftCutS;
				GearShiftDir = 1.f;
			}
			else if (Gear > 1 && SpeedPos < FuelGear::DownShiftR * VRef * FuelGear::TopFrac[Gear - 1])
			{
				--Gear;
				GearShiftT = FuelGear::ShiftCutS * 0.6f;
				GearShiftDir = -1.f;
			}
		}
		const int32 Gi = FMath::Clamp(Gear - 1, 0, FuelGear::NumGears - 1);
		GearRatio = FMath::Clamp(SpeedPos / FMath::Max(VRef * FuelGear::TopFrac[Gi], 1.f), 0.f, 1.f);
	}

	float DriveAccel = 0.f;
	if (DriveCmd > 0.f)
	{
		const int32 Gi = FMath::Clamp(Gear - 1, 0, FuelGear::NumGears - 1);
		// Per-gear torque curve: strong at low rpm in a short gear, fading toward that gear's redline, then the
		// up-shift drops the rpm back down and the next gear pulls again.
		const float Envelope = FMath::Max(0.f, 1.f - GearRatio * GearRatio);
		const float ShiftCut = GearShiftT > 0.f ? FuelGear::ShiftCutTorque : 1.f;
		InSteer = FMath::Clamp(InSteer * TunedSens, -1.f, 1.f);
		// Drive assist: gently tames full-lock steering at speed for keyboard players (off = raw steering).
		if (bAssist && InThrottle > 0.1f)
		{
			const float Sp = FMath::Clamp(VelM.Size() / 50.f, 0.f, 1.f);
			InSteer *= FMath::Lerp(1.f, 0.78f, Sp);
		}
		const float Eng = TuneEngineAccel * (bAIControlled ? FMath::Lerp(0.86f, 1.0f, Skill) : (1.f + 0.06f * UpgEngine) * (1.f - 0.22f * Damage)) + (bBoosting ? TuneBoostAccel * (bAIControlled ? 1.f : 1.f + 0.14f * UpgNitro) : 0.f);
		DriveAccel = Eng * FuelGear::Mul[Gi] * Envelope * ShiftCut * DriveCmd;
	}
	else if (DriveCmd < 0.f)
	{
		const float RevRatio = FMath::Clamp(-SpeedAlong / (TuneTopSpeed * 0.40f), 0.f, 1.25f);
		DriveAccel = -TuneEngineAccel * 0.60f * (1.f - RevRatio * RevRatio) * (-DriveCmd) * 2.f;
	}
	else if (SpeedAlong > 1.f)
	{
		// Off-throttle engine braking: short gears brake the car noticeably, top gear just trickles down. This
		// replaces the old oversized aero drag that was only there to cap the top speed.
		const int32 Gi = FMath::Clamp(Gear - 1, 0, FuelGear::NumGears - 1);
		const float EngBrake = TuneEngineAccel * 0.085f * FuelGear::Mul[Gi] * (0.55f + GearRatio);
		ForceSum -= Fwd2D * (TuneMass * EngBrake);
	}

	const float PosXcm = PosM.X * 100.f;
	const float PosYcm = PosM.Y * 100.f;
	const float TerrainGrip = FFuelTerrain::GripAt(PosXcm, PosYcm) * TuneGrip * (bAIControlled ? 1.f : (1.f + 0.05f * UpgTires) * (bAssist ? 1.05f : 1.f));
	float WeatherGrip = 1.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		WeatherGrip = GM->GetWeatherGrip();
	}
	const float SurfaceMu = TerrainGrip * WeatherGrip;
	const float Mu = 1.46f * SurfaceMu; // P26: 1.17 -> 1.32, front tyres bite harder so the car turns in; P28: 1.32 -> 1.46 ("提高车辆抓地力")

	int32 Grounded = 0;
	for (int32 I = 0; I < 4; ++I)
	{
		const bool bFront = I < 2;
		const float SideSign = VehicleLocal::AxleSigns[I].Y;
		const float AxleX = bFront ? Spec.FrontAxle : Spec.RearAxle;
		const FVector AnchorLocalM(AxleX, SideSign * Spec.TrackHalf, 0.f);
		const FVector AnchorW = PosM + RotQ.RotateVector(AnchorLocalM);
		float GroundZ = FFuelTerrain::HeightCm(AnchorW.X * 100.f, AnchorW.Y * 100.f) * 0.01f;
		const FVector GN = FFuelTerrain::NormalAt(AnchorW.X * 100.f, AnchorW.Y * 100.f);
		if (VehicleLocal::bPitchFilterOn())
		{
			// Optional (off by default): wide zero-phase terrain average; kept only for A/B tuning experiments.
			const FVector2D Vel2D(VelM.X, VelM.Y);
			const float Speed2D = Vel2D.Size();
			if (Speed2D > 2.5f)
			{
				const FVector2D Dir = Vel2D / Speed2D;
				const float L = FMath::Clamp(Speed2D * 0.028f, 0.25f, 1.5f);
				const float Hf = FFuelTerrain::HeightCm((AnchorW.X + Dir.X * L) * 100.f, (AnchorW.Y + Dir.Y * L) * 100.f) * 0.01f;
				const float Hb = FFuelTerrain::HeightCm((AnchorW.X - Dir.X * L) * 100.f, (AnchorW.Y - Dir.Y * L) * 100.f) * 0.01f;
				const float AvgZ = GroundZ * 0.5f + (Hf + Hb) * 0.25f;
				const float Residual = FMath::Clamp(AvgZ - GroundZ, -0.22f, 0.30f);
				if (!bWheelGroundValid[I]) { WheelGroundFiltered[I] = Residual; bWheelGroundValid[I] = true; }
				else WheelGroundFiltered[I] += (Residual - WheelGroundFiltered[I]) * (1.f - FMath::Exp(-Dt * 26.f));
				GroundZ += WheelGroundFiltered[I];
			}
			else
			{
				bWheelGroundValid[I] = false;
				WheelGroundFiltered[I] = 0.f;
			}
		}

		// P28: flat slab rocks never move — the wheel rides up over the slab for a moment (suspension jolt)
		GroundZ += SlabBump[I];
		const float RawSuspLen = AnchorW.Z - GroundZ - Spec.WheelRadius;
		const float Compression = TuneRestLen - RawSuspLen;
		const bool bContact = Compression > 0.f && (AnchorW.Z - GroundZ) < (TuneRestLen + Spec.WheelRadius) && AnchorW.Z > GroundZ - 0.25f;
		bWheelContact[I] = bContact;
		WheelSusp[I] = FMath::Clamp(RawSuspLen, 0.06f, TuneRestLen + 0.14f);
		WheelContactWorld[I] = FVector(AnchorW.X, AnchorW.Y, GroundZ) * 100.f;

		if (!bContact)
		{
			WheelLoad[I] = 0.f;
			continue;
		}

		++Grounded;
		const FVector ContactW(AnchorW.X, AnchorW.Y, GroundZ);
		const FVector R = ContactW - PosM;
		const FVector PointVel = VelM + FVector::CrossProduct(OmegaW, R);

		// Suspension spring/damper along the contact normal.
		// P23 suspension tune ("优化车辆悬挂"):
		//   * digressive (two-stage) damper: full low-speed damping for body control over ripples / braking, then a
		//     blow-off knee that only passes ~42 % of the high-speed part so sharp rocks and big landings are
		//     absorbed by the damper instead of spiking into the bump stop and kicking the car into the air;
		//   * asymmetric valving (90 % bump / 115 % rebound) so the car settles after a crest instead of pogo-ing;
		//   * progressive helper spring over the last 18 % of travel: a firm bump stop, but with a rising rate
		//     instead of the old hard load ceiling only.
		const float SuspVel = FVector::DotProduct(PointVel, GN);
		const float CompClamped = FMath::Min(Compression, TuneRestLen + 0.12f);
		const float VComp = -SuspVel; // > 0 while compressing
		const float AbsV = FMath::Abs(VComp);
		// P26 ("车辆减震弹力系数过高，还是容易弹飞"): lower the energy a bump can store and bleed it off faster —
		//   * softer progressive helper spring (4.5 -> 2.4 x K) and a lower single-wheel load ceiling (2.6 g);
		//   * a longer, firmer damper knee: knee speed 0.55 -> 0.90 m/s, only 35 % blow-off above it (was 58 %);
		//   * bump valving 100 % / rebound 150 % (rebound pulls the body back down quickly -> no secondary hop).
		const float KneeVel = 0.90f; // m/s: above this the damper is in blow-off
		const float DampShape = FMath::Min(AbsV, KneeVel) + FMath::Max(0.f, AbsV - KneeVel) * 0.35f;
		const float Damper = TuneSpringC * (VComp > 0.f ? 1.00f : 1.50f) * (VComp >= 0.f ? DampShape : -DampShape);
		float Fz = TuneSpringK * CompClamped + Damper;
		const float BumpStart = TuneRestLen * 0.82f;
		if (CompClamped > BumpStart)
		{
			Fz += TuneSpringK * 2.4f * (CompClamped - BumpStart);
		}
		// Per-wheel load ceiling: a single crest bump can no longer launch the nose with an unlimited spring spike.
		const float LoadCapG = VehicleLocal::PitchFix().bEnabled ? VehicleLocal::PitchFix().MaxLoadG : 2.6f;
		const float MaxWheelLoad = TuneMass * 9.81f * LoadCapG;
		Fz = FMath::Clamp(Fz, 0.f, MaxWheelLoad);
		WheelLoad[I] = Fz;

		FVector WF = FVector::VectorPlaneProject(BodyFwd, GN).GetSafeNormal();
		if (WF.IsNearlyZero()) WF = BodyFwd;
		FVector WR = FVector::CrossProduct(GN, WF).GetSafeNormal();
		const float A = bFront ? SteerAngleRad : 0.f;
		const float CosA = FMath::Cos(A);
		const float SinA = FMath::Sin(A);
		const FVector WF2 = (WF * CosA + WR * SinA).GetSafeNormal();
		const FVector WR2 = (WR * CosA - WF * SinA).GetSafeNormal();
		const float VLong = FVector::DotProduct(PointVel, WF2);
		const float VLat = FVector::DotProduct(PointVel, WR2);

		const bool bHandbrake = bInHandbrake && bControlsEnabled;
		float MuWheel = Mu;
		if (!bFront && bHandbrake) MuWheel *= 0.40f;
		const float MaxLat = MuWheel * Fz;
		const float LatStiff = TuneMass * 7.8f; // P26: 5.8 -> 7.2; P28 (user: "提高车辆抓地力"): 7.2 -> 7.8
		const float FLat = FMath::Clamp(-VLat * LatStiff, -MaxLat, MaxLat);

		float FLong = 0.f;
		if (DriveCmd > 0.f)
		{
			const float Bias = bFront ? 0.24f : 0.26f;
			if (!(bHandbrake && !bFront)) FLong += DriveAccel * TuneMass * Bias;
		}
		else if (DriveCmd < 0.f)
		{
			const float Bias = bFront ? 0.24f : 0.26f;
			if (!(bHandbrake && !bFront)) FLong += DriveAccel * TuneMass * Bias;
		}

		if (BrakeCmd > 0.f)
		{
			const float Bias = bFront ? 0.30f : 0.20f;
			const float StopForce = FMath::Abs(VLong) * TuneMass * 0.25f / FMath::Max(Dt, 1e-4f);
			const float FBrake = FMath::Min(26.f * TuneMass * Bias * BrakeCmd, StopForce + 8.f);
			FLong -= FMath::Sign(VLong) * FBrake;
		}
		if (bHandbrake && !bFront)
		{
			const float StopForce = FMath::Abs(VLong) * TuneMass * 0.25f / FMath::Max(Dt, 1e-4f);
			const float FHand = FMath::Min(FMath::Abs(VLong) * TuneMass * 0.18f / FMath::Max(Dt, 1e-4f), StopForce + 8.f);
			FLong -= FMath::Sign(VLong) * FHand;
		}

		// Rolling resistance keeps a stationary car planted and bleeds a little off-road speed.
		const float RollCap = TuneMass * 0.25f * FMath::Abs(VLong) / FMath::Max(Dt, 1e-4f);
		FLong -= FMath::Sign(VLong) * FMath::Min(RollCap, 0.016f * Fz + 15.f);

		const FVector WheelForce = GN * Fz + WR2 * FLat + WF2 * FLong;
		ForceSum += WheelForce;
		TorqueSum += FVector::CrossProduct(R, WheelForce);
	}
	NumGrounded = Grounded;

	// Anti-roll stabiliser: a soft restoring torque while at least two wheels are planted, so a
	// high-speed slide leans hard without tripping the chassis over onto its side.
	if (Grounded >= 2)
	{
		const FVector GN0 = FFuelTerrain::NormalAt(PosXcm, PosYcm);
		const FVector RightW = RotQ.GetRightVector();
		const float SinRoll = FVector::DotProduct(RightW, GN0); // >0: right side dipped below the ground plane
		const float RollExcess = FMath::Sign(SinRoll) * FMath::Max(0.f, FMath::Abs(SinRoll) - 0.055f);
		const float RollRate = FVector::DotProduct(OmegaW, Fwd2D);
		const float RollK = Spec.RollInertia * 60.f * Tuning.AntiRoll;
		const float RollC = Spec.RollInertia * (Grounded >= 3 ? 7.5f : 3.5f) * FMath::Sqrt(Tuning.AntiRoll);
		TorqueSum += Fwd2D * (-RollExcess * RollK - RollRate * RollC);
	}

	// Pitch stabiliser (rough-road wheelie / nose-dive guard): the lateral-axis twin of the anti-roll bar.
	// While at least two wheels are planted it pulls the chassis back parallel to the terrain plane under the car
	// with strong damping, so gravel chatter, wadi rocks and sharp crests cannot throw the nose skywards or dig it
	// into the ground. Airborne cars (dune launches, jumps) keep their full pitch freedom.
	if (VehicleLocal::PitchFix().bEnabled)
	{
		const VehicleLocal::FPitchFixParams& PF = VehicleLocal::PitchFix();
		const FVector RightAxis = RotQ.GetRightVector();
		const float PitchRate = FVector::DotProduct(OmegaW, RightAxis);
		if (Grounded >= 2)
		{
			// Grounded: active pitch damper (pure damping of the suspension's fore/aft rocking mode, no extra
			// stiffness that would fight the springs) + optional dead-zoned attitude spring if GainK > 0.
			// Sign convention: a positive rotation about the right axis (+Y) tilts the nose DOWN, so SinPitch > 0
			// (nose up relative to the ground plane) needs a positive restoring torque; a nose-up pitch rate is
			// negative about the right axis and must be opposed by a positive damping torque.
			const float DampC = Spec.PitchInertia * PF.GainC * (Grounded >= 3 ? 1.f : 0.5f);
			float TorqueP = -PitchRate * DampC;
			if (PF.GainK > 0.f)
			{
				const FVector GN0 = FFuelTerrain::NormalAt(PosXcm, PosYcm);
				const float SinPitch = FVector::DotProduct(BodyFwd, GN0); // >0: nose up relative to the ground plane
				const float PitchExcess = FMath::Sign(SinPitch) * FMath::Max(0.f, FMath::Abs(SinPitch) - PF.DeadSin);
				TorqueP += PitchExcess * PF.GainK * Spec.PitchInertia;
			}
			TorqueSum += RightAxis * TorqueP;
		}
		else if (Grounded == 0 && PF.AirK > 0.f)
		{
			// Airborne auto-level: gently rotate the chassis toward the slope it is about to land on, so dune
			// launches and ridge jumps land flat instead of tail-first / nose-first.
			const FVector Predict = PosM + VelM * 0.25f;
			const FVector GNA = FFuelTerrain::NormalAt(Predict.X * 100.f, Predict.Y * 100.f);
			const float SinPitch = FVector::DotProduct(BodyFwd, GNA);
			const float PitchExcess = FMath::Sign(SinPitch) * FMath::Max(0.f, FMath::Abs(SinPitch) - PF.DeadSin);
			TorqueSum += RightAxis * ((PitchExcess * PF.AirK - PitchRate * PF.AirC) * Spec.PitchInertia);
		}
	}

	// Aerodynamic drag tuned so the envelope + drag converge around the spec top speed (P23: calibrated for the
	// 300 km/h top gear; off-throttle deceleration now comes mostly from engine braking above).
	const float Speed3D = VelM.Size();
	if (Speed3D > 0.05f)
	{
		const float DragCoeff = TuneMass * TuneEngineAccel / FMath::Max(TuneTopSpeed * TuneTopSpeed, 1.f);
		ForceSum -= VelM * (Speed3D * DragCoeff * FuelGear::DragFactor);
	}

	// Underbody ground guards ("skid plates"): 8 probes on the chassis underside act as very stiff, well-damped
	// bump stops so the body can never sink through the terrain when creasing a sharp dune crest (break-over),
	// landing nose-first after a jump, or sliding sideways into a bank. They sit just above the wheel-bottom plane
	// (local Z = -WheelRadius + 6 cm), so normal suspension travel is untouched and they only engage when the
	// skid plates really reach the surface.
	{
		const float BottomZ = -Spec.WheelRadius + 0.06f;
		const float SideHalf = Spec.TrackHalf + 0.03f;
		const float Fx = Spec.FrontAxle + 0.62f;
		const float Rx = Spec.RearAxle - 0.62f;
		const float Fx2 = Spec.FrontAxle + 0.30f;
		const float Rx2 = Spec.RearAxle - 0.30f;
		const FVector LocalProbes[8] = {
			FVector(Fx, 0.f, BottomZ), FVector(Rx, 0.f, BottomZ),
			FVector(Fx2, -SideHalf, BottomZ), FVector(Fx2, SideHalf, BottomZ),
			FVector(Rx2, -SideHalf, BottomZ), FVector(Rx2, SideHalf, BottomZ),
			FVector(0.f, -SideHalf, BottomZ), FVector(0.f, SideHalf, BottomZ) };
		const float ProbeK = TuneMass * 5200.f;
		const float ProbeC = TuneMass * 150.f;
		const float MaxProbeForce = TuneMass * 9.81f * 10.f;
		float WorstPen = 0.f;
		for (int32 ProbeIdx = 0; ProbeIdx < 8; ++ProbeIdx)
		{
			const FVector OffW = RotQ.RotateVector(LocalProbes[ProbeIdx]);
			const FVector WPos = PosM + OffW;
			const float GZ = FFuelTerrain::HeightCm(WPos.X * 100.f, WPos.Y * 100.f) * 0.01f;
			const float Pen = GZ - WPos.Z;
			WorstPen = FMath::Max(WorstPen, Pen);
			if (Pen <= 0.f) continue;
			const FVector GN = FFuelTerrain::NormalAt(WPos.X * 100.f, WPos.Y * 100.f);
			const FVector PV = VelM + FVector::CrossProduct(OmegaW, OffW);
			const float VN = FVector::DotProduct(PV, GN);
			const float F = FMath::Clamp(ProbeK * Pen - ProbeC * VN, 0.f, MaxProbeForce);
			if (F <= 0.f) continue;
			const FVector PF = GN * F;
			ForceSum += PF;
			TorqueSum += FVector::CrossProduct(OffW, PF);
			// Scrape friction: a grounded belly drags, keeping the car planted instead of skating over ledges.
			const FVector VT = FVector::VectorPlaneProject(PV, GN);
			const FVector FF = VT * (TuneMass * 7.f);
			ForceSum -= FF;
			TorqueSum -= FVector::CrossProduct(OffW, FF);
		}
		(void)WorstPen; // force stage; the durable "no sink" metric is recorded by the post-step clamp below
	}

	// Integrate linear motion (external wind / vortex acceleration from the sandstorm engine, m/s^2)
	const FVector Accel = ForceSum / TuneMass + WindAccelM;
	VelM += Accel * Dt;
	PosM += VelM * Dt;

	// Integrate angular motion using the body-aligned inertia tensor
	const FVector TorqueLocal = RotQ.UnrotateVector(TorqueSum);
	const FVector AngAccLocal(TorqueLocal.X / Spec.RollInertia, TorqueLocal.Y / Spec.PitchInertia, TorqueLocal.Z / Spec.YawInertia);
	const FVector AngAccW = RotQ.RotateVector(AngAccLocal);
	OmegaW += AngAccW * Dt;
	const float AngDamp = Grounded > 0 ? 1.15f : 0.35f;
	OmegaW *= FMath::Exp(-AngDamp * Dt);
	if (OmegaW.SizeSquared() > 36.f) OmegaW = OmegaW.GetSafeNormal() * 6.f;
	if (Grounded >= 2 && VehicleLocal::PitchFix().bEnabled && VehicleLocal::PitchFix().RateCap > 0.f)
	{
		// Safety cap on chassis pitch rate while the wheels are planted (airborne flips are untouched).
		const FVector RightAxis = RotQ.GetRightVector();
		const float PitchOmega = FVector::DotProduct(OmegaW, RightAxis);
		const float MaxPitchOmega = VehicleLocal::PitchFix().RateCap;
		if (FMath::Abs(PitchOmega) > MaxPitchOmega)
		{
			OmegaW -= RightAxis * (PitchOmega - FMath::Clamp(PitchOmega, -MaxPitchOmega, MaxPitchOmega));
		}
	}

	const float OmegaLen = OmegaW.Size();
	if (OmegaLen > 1e-5f)
	{
		const FQuat DQ(OmegaW / OmegaLen, OmegaLen * Dt);
		RotQ = (DQ * RotQ).GetNormalized();
	}

	// Chassis never sinks through the terrain; soft bounce if it bottoms out.
	const float GroundHere = FFuelTerrain::HeightCm(PosM.X * 100.f, PosM.Y * 100.f) * 0.01f;
	const float MinCenter = GroundHere + 0.34f;
	if (PosM.Z < MinCenter)
	{
		PosM.Z = MinCenter;
		if (VelM.Z < 0.f) VelM.Z = -VelM.Z * 0.12f;
		VelM.X *= 0.985f;
		VelM.Y *= 0.985f;
		OmegaW *= 0.94f;
	}

	// Post-integration underbody safety clamp: the spring/damper probes above only limit landing velocity, so a
	// fast nose-first landing on a dune slip face can still carry the chassis >30 cm into the sand within one
	// step. Re-evaluate the same 8 skid-plate probes with the final pose and lift the body out of the terrain
	// (killing downward speed and bleeding spin) until every probe sits on or above the surface. The residual
	// after this clamp is what QaMaxBodyPenCm records, i.e. the worst penetration that can ever be rendered.
	{
		const float BottomZ = -Spec.WheelRadius + 0.06f;
		const float SideHalf = Spec.TrackHalf + 0.03f;
		const float Fx = Spec.FrontAxle + 0.62f;
		const float Rx = Spec.RearAxle - 0.62f;
		const float Fx2 = Spec.FrontAxle + 0.30f;
		const float Rx2 = Spec.RearAxle - 0.30f;
		const FVector LocalProbes[8] = {
			FVector(Fx, 0.f, BottomZ), FVector(Rx, 0.f, BottomZ),
			FVector(Fx2, -SideHalf, BottomZ), FVector(Fx2, SideHalf, BottomZ),
			FVector(Rx2, -SideHalf, BottomZ), FVector(Rx2, SideHalf, BottomZ),
			FVector(0.f, -SideHalf, BottomZ), FVector(0.f, SideHalf, BottomZ) };
		float ResidualPen = 0.f;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			float WorstPen = 0.f;
			for (int32 ProbeIdx = 0; ProbeIdx < 8; ++ProbeIdx)
			{
				const FVector WPos = PosM + RotQ.RotateVector(LocalProbes[ProbeIdx]);
				const float GZ = FFuelTerrain::HeightCm(WPos.X * 100.f, WPos.Y * 100.f) * 0.01f;
				WorstPen = FMath::Max(WorstPen, GZ - WPos.Z);
			}
			if (WorstPen <= 0.004f)
			{
				ResidualPen = FMath::Max(0.f, WorstPen);
				break;
			}
			PosM.Z += WorstPen;
			if (VelM.Z < 0.f) VelM.Z = 0.f;
			OmegaW *= 0.88f;
			ResidualPen = 0.f;
		}
		QaMaxBodyPenCm = FMath::Max(QaMaxBodyPenCm, ResidualPen * 100.f);
		PosM.Z = FMath::Max(PosM.Z, MinCenter);
	}

	// Hard play-area boundary (inside the enclosing mountain wall / Sinai massif rim).
	if (PosM.X > FuelConst::SinaiThresholdXCm * 0.01f)
	{
		const float OX = FuelConst::SinaiOriginXCm * 0.01f;
		const float SL = FuelConst::SinaiPlayHalfCm * 0.01f;
		if (PosM.X > OX + SL) { PosM.X = OX + SL; VelM.X = -FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.X < OX - SL) { PosM.X = OX - SL; VelM.X = FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.Y > SL) { PosM.Y = SL; VelM.Y = -FMath::Abs(VelM.Y) * 0.25f; }
		if (PosM.Y < -SL) { PosM.Y = -SL; VelM.Y = FMath::Abs(VelM.Y) * 0.25f; }
	}
	else
	{
		const float LimM = FuelConst::PlayHalfCm * 0.01f;
		if (PosM.X > LimM) { PosM.X = LimM; VelM.X = -FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.X < -LimM) { PosM.X = -LimM; VelM.X = FMath::Abs(VelM.X) * 0.25f; }
		if (PosM.Y > LimM) { PosM.Y = LimM; VelM.Y = -FMath::Abs(VelM.Y) * 0.25f; }
		if (PosM.Y < -LimM) { PosM.Y = -LimM; VelM.Y = FMath::Abs(VelM.Y) * 0.25f; }
	}

	// Scene collision: solid colliders (terrain ridges, gantry legs, walls, grandstands, cliffs, trees...) push
	// the car out and bounce it; knockable small props (water barriers, markers, flag poles, tire stacks, boards)
	// are launched away and stop blocking the car.
	if (AFuelGameMode* GM2 = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		if (AFuelWorld* W = GM2->World)
		{
			const float HalfW = Spec.TrackHalf + 0.10f;
			const AFuelWorld::FFuelVehicleHit Hit = W->ResolveVehicleCollisions(PosM, VelM, OmegaW, RotQ, HalfW, Spec.FrontAxle, Spec.RearAxle, TuneMass);
			if (Hit.bStaticHit)
			{
				++QaStaticHits;
				QaMaxImpactMps = FMath::Max(QaMaxImpactMps, Hit.ImpactMps);
				if (Hit.ImpactMps > 2.0f) CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(Hit.ImpactMps * 0.035f, 0.12f, 0.42f));
				// P25 QA: player-only solid-hit telemetry (AI cars hit the same colliders but must not be logged here).
				if (!bAIControlled && Hit.ImpactMps > 1.5f)
				{
					UE_LOG(LogTemp, Display, TEXT("[P25QA] PlayerHit t=%.1f impact=%.1f kmh=%.0f pos=(%.1f,%.1f) col#%d center=(%.0f,%.0f,%.0f) R=%.0f Z=[%.0f,%.0f]"),
						GetWorld()->GetTimeSeconds(), Hit.ImpactMps, VelM.Size() * 3.6f, PosM.X, PosM.Y,
						Hit.HitCol, Hit.HitCenterCm.X, Hit.HitCenterCm.Y, Hit.HitCenterCm.Z, Hit.HitRadiusCm, Hit.HitZMinCm, Hit.HitZMaxCm);
				}
			}
			if (Hit.bPropKnocked)
			{
				++QaKnockHits;
				QaMaxImpactMps = FMath::Max(QaMaxImpactMps, Hit.ImpactMps);
				if (Hit.ImpactMps > 3.0f) CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(Hit.ImpactMps * 0.018f, 0.08f, 0.22f));
			}
			// P23: soft scatter (grass / gravel / low scrub / small rocks) gets flattened under the chassis.
			// It never blocks the car — just a light scrub drag plus a faint chassis / camera rumble.
			if (!bAIControlled && !bShowroom && !bFrozen)
			{
				// P26: pass the car's lateral slip + yaw rate so pebbles / gravel get flicked sideways when cornering
				const FVector Right2D = FVector::CrossProduct(FVector::UpVector, Fwd2D);
				const float LatSlipMps = FVector::DotProduct(VelM, Right2D);
				const float CrushYawRate = OmegaW.Z;
				TArray<FVector> SlabHits;
				SlabHits.Reserve(4);
				const int32 Crushed = W->ResolveCrushables(PosM, Fwd2D, HalfW, Spec.FrontAxle, Spec.RearAxle, LatSlipMps, CrushYawRate, &SlabHits);
				if (Crushed > 0)
				{
					QaCrushHits += Crushed;
					const float Slow = 1.f - 0.0035f * FMath::Min(Crushed, 10);
					VelM.X *= Slow; VelM.Y *= Slow;
					CameraShakeTime = FMath::Max(CameraShakeTime, 0.045f);
				}
				// P28: slab rocks (never flung / flattened) kick the suspension at the wheel nearest the touch point.
				for (int32 SI = 0; SI < SlabHits.Num(); ++SI)
				{
					const FVector D = SlabHits[SI] - PosM * 100.f;
					const float AlongM = FVector::DotProduct(D, Fwd2D) * 0.01f;
					const float LatM = FVector::DotProduct(D, Right2D) * 0.01f;
					const int32 WI = (AlongM >= 0.f ? 0 : 2) + (LatM >= 0.f ? 1 : 0);
					const float Hard = FMath::Clamp(VelM.Size() * 0.004f, 0.06f, 0.15f);
					SlabBump[WI] = FMath::Max(SlabBump[WI], Hard * FMath::FRandRange(0.8f, 1.2f));
					CameraShakeTime = FMath::Max(CameraShakeTime, 0.05f);
				}
			}
		}
	}
}

void AFuelVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(FMath::Max(DeltaSeconds, 0.0001f), 0.045f);

	// P27: live-sync the vehicle-only quality tier when it was changed in the options menu.
	if (AppliedVehQuality != FFuelGraphics::GetVehicleQuality()) { ApplyVehicleQuality(); }

	if (bShowroom)
	{
		ShowroomTime += Dt;
		const FVehicleSpec& Spec = GetSpec();
		for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = EffRestLength(); bWheelContact[I] = false; }
		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
		for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
		for (UStaticMeshComponent* Flame : FlameMeshes) if (Flame) Flame->SetVisibility(false);
		SpeedKmh = 0.f; ForwardSpeed = 0.f; EngineRPM = 0.12f; bBoosting = false; NumGrounded = 4; AirTime = 0.f;
		Gear = 1; GearRatio = 0.f; GearShiftT = 0.f; CamLookYawDeg = 0.f;
		UpdateCamera(Dt);
		UpdateAudio(Dt);
		UpdateHeadlights();
		return;
	}

	if (bAIControlled || bAutoPilot) UpdateAIInput(Dt);
	else ReadPlayerInput(Dt);

	// P23: right-stick look-around yaw (smoothed; springs back to centre when the stick is released)
	{
		const float LookTarget = FMath::Clamp(PadLookX, -1.f, 1.f) * 115.f;
		const float LookRate = FMath::Abs(PadLookX) > 0.05f ? 9.f : 5.5f;
		CamLookYawDeg = FMath::FInterpTo(CamLookYawDeg, LookTarget, Dt, LookRate);
		GearShiftT = FMath::Max(0.f, GearShiftT - Dt);
	}

	if (!bFrozen)
	{
		const float SteerRate = (bAIControlled || bAutoPilot) ? 8.0f : 11.0f; // P26: faster steering rack (was 7.0 / 8.5)
		SteerSmoothed = FMath::FInterpTo(SteerSmoothed, InSteer, Dt, SteerRate);
		ThrottleSmoothed = FMath::FInterpTo(ThrottleSmoothed, InThrottle, Dt, 9.f);
		BrakeSmoothed = FMath::FInterpTo(BrakeSmoothed, InBrake, Dt, 12.f);
	}
	else
	{
		InThrottle = InBrake = InSteer = 0.f;
		bInBoost = false;
		SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
	}

	const bool bWantBoost = bControlsEnabled && !bFrozen && bInBoost && InThrottle > 0.1f && BoostMeter > 0.5f;
	bBoosting = bWantBoost;
	if (bBoosting)
	{
		BoostMeter = FMath::Max(0.f, BoostMeter - 23.f * Dt);
	}
	else if (!bFrozen)
	{
		BoostMeter = FMath::Min(MaxBoost, BoostMeter + 8.0f * Dt);
	}

	if (!bFrozen)
	{
		const int32 Steps = 3;
		const float SDt = Dt / static_cast<float>(Steps);
		for (int32 S = 0; S < Steps; ++S) SimulateStep(SDt);
		// P28: let a slab-rock jolt die away (~0.1 s) so the suspension absorbs one clean bump per slab
		for (int32 I = 0; I < 4; ++I) SlabBump[I] = FMath::Max(0.f, SlabBump[I] - Dt * 1.1f);

		// QA telemetry: chassis pitch relative to the terrain plane under the car (wheelie / nose-dive magnitude).
		if (NumGrounded >= 2)
		{
			const FVector GN0 = FFuelTerrain::NormalAt(PosM.X * 100.f, PosM.Y * 100.f);
			const float SinPitch = FVector::DotProduct(RotQ.GetForwardVector(), GN0);
			const float PitchDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinPitch, -1.f, 1.f)));
			QaPitchPeakDeg = FMath::Max(QaPitchPeakDeg, FMath::Abs(PitchDeg));
			QaPitchSumDeg += FMath::Abs(PitchDeg) * Dt;
			QaPitchTime += Dt;
			QaPitchRatePeak = FMath::Max(QaPitchRatePeak, FMath::Abs(FVector::DotProduct(OmegaW, RotQ.GetRightVector())));
		}
		QaTopSpeedMps = FMath::Max(QaTopSpeedMps, VelM.Size());
		QaAirTimePeak = FMath::Max(QaAirTimePeak, AirTime);

		// Telemetry
		const FVector Fwd2D = GetForward2D();
		const FVector Right2D = GetRight2D();
		ForwardSpeed = FVector::DotProduct(VelM, Fwd2D);
		SpeedKmh = FMath::Abs(ForwardSpeed) * 3.6f;
		SlipAmount = FMath::Abs(FVector::DotProduct(VelM, Right2D));
		const FVehicleSpec& Spec = GetSpec();
		// P23: engine rpm follows the gearbox (saw-tooth across shifts) instead of raw road speed.
		EngineRPM = FMath::Clamp(0.16f + GearRatio * 0.74f + ThrottleSmoothed * 0.10f + (bBoosting ? 0.08f : 0.f), 0.1f, 1.05f);

		const float PX = PosM.X * 100.f, PY = PosM.Y * 100.f;
		const EFuelBiome Biome = FFuelTerrain::BiomeAt(PX, PY);
		CurrentZone = FFuelTerrain::BiomeName(Biome);
		const float TM = FFuelTerrain::TrackMaskAt(PX, PY);
		bOnTrack = TM > 0.62f;
		const float Snow = FFuelTerrain::SnowAmountAt(PX, PY);
		SurfaceGrip = Spec.Grip * Tuning.Grip * FFuelTerrain::GripAt(PX, PY);
		if (Snow > 0.35f) SurfaceName = FFuelLoc::T(TEXT("SNOW & ICE"));
		else if (Biome >= EFuelBiome::SinaiStart) SurfaceName = FFuelTerrain::SinaiSurfaceName(PX, PY);
		else if (TM > 0.55f) SurfaceName = FFuelLoc::T(TEXT("PACKED DIRT"));
		else if (Biome == EFuelBiome::Canyon) SurfaceName = FFuelLoc::T(TEXT("SANDSTONE"));
		else if (Biome == EFuelBiome::Basalt) SurfaceName = FFuelLoc::T(TEXT("WET BASALT"));
		else SurfaceName = FFuelLoc::T(TEXT("LOOSE SAND"));

		if (NumGrounded == 0)
		{
			AirborneTimer += Dt;
			AirTime = AirborneTimer;
		}
		else
		{
			if (AirborneTimer > 0.25f) LastLanding = AirborneTimer;
			AirborneTimer = 0.f;
			AirTime = 0.f;
		}

		if (RotQ.GetUpVector().Z < 0.12f) FlipTimer += Dt;
		else FlipTimer = FMath::Max(0.f, FlipTimer - Dt * 2.5f);
		const float FlipThreshold = bAIControlled ? 1.15f : 2.1f;
		if (FlipTimer > FlipThreshold)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] RecoverFlip ai=%d pos=(%.0f,%.0f,%.0f) spd=%.1f"), bAIControlled ? 1 : 0, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f, VelM.Size());
			RecoverToTrack(bAIControlled);
			++Resets;
		}

		const bool bTryingToMove = bControlsEnabled && (InThrottle > 0.3f || InBrake > 0.3f);
		if (bTryingToMove && VelM.Size() < 1.15f && !bBoosting) StuckTimer += Dt;
		else StuckTimer = 0.f;
		if (bAIControlled && StuckTimer > 3.2f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] RecoverStuck ai=%d pos=(%.0f,%.0f,%.0f) spd=%.2f"), 1, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f, VelM.Size());
			RecoverToTrack(false);
			++Resets;
		}

		// Wrong-way detection is relative to the active checkpoint target.
		if (!bAIControlled && bControlsEnabled)
		{
			const FVector AimCm = FFuelTracks::ControlPosCm(EventIdx, TargetControlIdx);
			FVector ToC(AimCm.X - PX, AimCm.Y - PY, 0.f);
			if (ToC.Size() > 6000.f && FVector::DotProduct(ToC.GetSafeNormal(), Fwd2D) < -0.35f)
			{
				WrongWayTimer += Dt;
				bWrongWay = WrongWayTimer > 1.4f;
			}
			else
			{
				WrongWayTimer = FMath::Max(0.f, WrongWayTimer - Dt * 2.f);
				bWrongWay = WrongWayTimer > 1.4f;
			}
		}
		else
		{
			bWrongWay = false;
		}

		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
	}
	else
	{
		// P23: paused / frozen - the simulation is halted but the car keeps its momentum (SetFrozen no longer zeroes
		// VelM), so keep reporting the true forward speed instead of snapping the speedometer to 0.
		const FVector Fwd2D = GetForward2D();
		ForwardSpeed = FVector::DotProduct(VelM, Fwd2D);
		SpeedKmh = FMath::Abs(ForwardSpeed) * 3.6f;
		SlipAmount = FMath::Abs(FVector::DotProduct(VelM, GetRight2D()));
		SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::None);
	}

	UpdateVisuals(Dt);
	UpdateCamera(Dt);
	UpdateAudio(Dt);
	UpdateHeadlights();
	CameraShakeTime = FMath::Max(0.f, CameraShakeTime - Dt);
}
