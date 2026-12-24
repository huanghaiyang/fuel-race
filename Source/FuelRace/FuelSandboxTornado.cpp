#include "FuelSandbox.h"
#include "FuelTypes.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "FuelSandboxInternal.h"

void AFuelSandboxActor::InitTornadoSchedule(const FVector& CamLoc, const FVector& FwdFlat)
{
	// P14 (user): "龙卷风不要在车辆近处生成，最少1km远" + "另龙卷风在地图游走，不要刻意出现在车辆附近".
	// The single tornado of the session forms somewhere on the playable map at least ~1 km away from the car
	// (first half of the attempts: in a wide cone ahead of the driving direction so it reads as a funnel on the
	// horizon) and then lives out the whole session roaming the desert on its own heading.  Nothing pulls it toward
	// the vehicle; when the car does come close it veers away.
	FRandomStream Rng(static_cast<int32>(FPlatformTime::Cycles64() & 0x7fffffff) ^ ((++TornadoAnchorCounter) * 7919 + 13));
	const float MapMinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 70000.f;
	const float MapMaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 70000.f;
	const float MapMinY = -FuelConst::SinaiPlayHalfCm + 70000.f;
	const float MapMaxY = FuelConst::SinaiPlayHalfCm - 70000.f;
	const float BaseAng = FMath::Atan2(FwdFlat.Y, FwdFlat.X);
	const float Side = (Rng.RandRange(0, 1) == 0) ? -1.f : 1.f;
	FVector2D Pick(CamLoc.X, CamLoc.Y);
	bool bFound = false;
	for (int32 Try = 0; Try < 28 && !bFound; ++Try)
	{
		if (Try < 12)
		{
			// wide cone ahead of the car: bearing within +-72 deg of the driving direction, 1.3 .. 2.2 km out
			const float Ang = BaseAng + Rng.FRandRange(-1.26f, 1.26f);
			const float Dist = Rng.FRandRange(130000.f, 220000.f);
			Pick = FVector2D(CamLoc.X + FMath::Cos(Ang) * Dist, CamLoc.Y + FMath::Sin(Ang) * Dist);
		}
		else
		{
			Pick = FVector2D(Rng.FRandRange(MapMinX, MapMaxX), Rng.FRandRange(MapMinY, MapMaxY));
		}
		if (Pick.X < MapMinX || Pick.X > MapMaxX || Pick.Y < MapMinY || Pick.Y > MapMaxY) continue;
		if (FVector2D::Distance(Pick, FVector2D(CamLoc.X, CamLoc.Y)) < 105000.f) continue; // hard >= 1.05 km floor
		if (FFuelTerrain::SinaiMeshHeightCm(Pick.X, Pick.Y) < 90.f) continue;                // never born in the sea
		bFound = true;
	}
	if (!bFound)
	{
		Pick = FVector2D(CamLoc.X + FMath::Cos(BaseAng) * 140000.f, CamLoc.Y + FMath::Sin(BaseAng) * 140000.f);
		Pick.X = FMath::Clamp(Pick.X, MapMinX, MapMaxX); Pick.Y = FMath::Clamp(Pick.Y, MapMinY, MapMaxY);
	}
	TornadoXY = Pick;
	TornadoSpawnDist = FVector2D::Distance(TornadoXY, FVector2D(CamLoc.X, CamLoc.Y));
	TornadoAngStart = FMath::Atan2(TornadoXY.Y - CamLoc.Y, TornadoXY.X - CamLoc.X) - BaseAng;
	TornadoAngHold = TornadoAngStart;
	TornadoHoldDist = TornadoSpawnDist;
	TornadoApproachDur = TornadoBirthDur; TornadoHoldDur = 1.e9f; TornadoRecedeDur = 1.e9f;
	TornadoBaseZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
	TornadoState = 0; TornadoStateT = 0.f; bTornadoDone = false;
	TornadoRoamYaw = Rng.FRandRange(0.f, 2.f * PI);
	TornadoHeading = TornadoRoamYaw;
	TornadoWanderSeed = Rng.FRandRange(0.f, 100.f);
	TornadoPhase = Rng.FRandRange(0.f, 6.28f);
	TornadoLife = 0.f; TornadoSpawnAge = 0.f;
	TornadoLifeSpan = 1.e9f; // single tornado per session: it stays for the whole session
	TornadoSpeed = Rng.FRandRange(650.f, 950.f); // roaming ground speed cm/s (~23-34 km/h)
	ProdSide = Side;
	bTornadoAnchorValid = true;
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado #%d forms %.0f m from camera (>=1 km), heading %.0f deg, spin x%.2f, free roam speed %.0f cm/s"),
		TornadoAnchorCounter, TornadoSpawnDist * 0.01f, FMath::RadiansToDegrees(TornadoRoamYaw), TornadoSpinScale, TornadoSpeed);
}

void AFuelSandboxActor::SetTornadoMode(int32 Mode)
{
	// P16: pre-event environment option — 0 OFF (no funnel this session), 1 STANDARD, 2 STRONG (1.3x wider / taller,
	// 1.7x circulation). Sizes are derived from the coded base values so toggling always lands on the same numbers.
	const int32 M = FMath::Clamp(Mode, 0, 2);
	const int32 Prev = TornadoMode;
	TornadoMode = M;
	const float Mul = (M == 2) ? 1.30f : 1.f;
	TornadoHeightBase = 30000.f * Mul;
	TornadoR0Base = 3400.f * Mul;
	TornadoCoreBase = 1100.f * Mul;
	TornadoGammaBase = 2.6e8f * Mul * Mul;
	if (M == 0)
	{
		TornadoState = 3;
		bTornadoDone = true;
		SetTornadoSize(0.05f);
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado mode -> OFF (no funnel this session)"));
	}
	else if (Prev == 0 && bTornadoDone && bProdHasCam)
	{
		// re-armed from OFF: form a fresh far-away cell for the current camera position
		InitTornadoSchedule(ProdCamLoc, ProdCamFwd);
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado mode -> %s (re-armed)"), M == 2 ? TEXT("STRONG") : TEXT("STANDARD"));
	}
	else if (M != Prev)
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado mode -> %s"), M == 2 ? TEXT("STRONG") : TEXT("STANDARD"));
	}
}

void AFuelSandboxActor::SetTornadoSize(float S)
{
	const float C = FMath::Clamp(S, 0.05f, 1.15f);
	TornadoGrow = C;
	TornadoR0Cm = TornadoR0Base * C;
	TornadoHeightCm = TornadoHeightBase * (0.30f + 0.70f * C);
	TornadoCoreCm = TornadoCoreBase * (0.55f + 0.45f * C);
	TornadoGamma = TornadoGammaBase * (0.25f + 0.75f * C);
}

void AFuelSandboxActor::UpdateProdFollow(float Dt)
{
	const FVector Cam = ProdCamLoc;
	FVector F = ProdCamFwd; F.Z = 0.f;
	if (!F.Normalize()) F = FVector::ForwardVector;
	if (!bTornadoAnchorValid) InitTornadoSchedule(Cam, F);
	const FVector R = FVector::CrossProduct(FVector::UpVector, F).GetSafeNormal();
	TornadoLife += Dt;
	TornadoSpawnAge += Dt;
	TornadoStateT += Dt;
	float C = 0.22f;

	if (TornadoState >= 3)
	{
		bProdHasCam = true;
		ProdCamPrev = Cam;
		return;
	}

	if (TornadoState == 0)
	{
		// Birth — condenses where it formed (>= 1 km out) and swells from a dust column to a full funnel.  The
		// slower it grows the longer it reads as a distant funnel building up on the horizon.
		const float P = FMath::Clamp(TornadoStateT / FMath::Max(1.f, TornadoBirthDur), 0.f, 1.f);
		C = 0.22f + 0.78f * FMath::SmoothStep(0.f, 1.f, P);
		if (TornadoStateT >= TornadoBirthDur)
		{
			TornadoState = 1; TornadoStateT = 0.f;
			UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado fully formed at t=%.0fs, %.0f m from where it formed"), TornadoLife, TornadoSpawnDist * 0.01f);
		}
	}

	// Free roam steering (state 1): slow meander + soft repulsors from the map rim and from the car's vicinity.
	// There is no attractor anywhere: the funnel crosses the desert on its own path.
	const float MapMinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 90000.f;
	const float MapMaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 90000.f;
	const float MapMinY = -FuelConst::SinaiPlayHalfCm + 90000.f;
	const float MapMaxY = FuelConst::SinaiPlayHalfCm - 90000.f;
	const float DXc = TornadoXY.X - Cam.X, DYc = TornadoXY.Y - Cam.Y;
	const float DCam = FMath::Sqrt(DXc * DXc + DYc * DYc);
	FVector2D Steer(0.0, 0.0);
	if (TornadoXY.X < MapMinX) Steer.X += 1.0; else if (TornadoXY.X > MapMaxX) Steer.X -= 1.0;
	if (TornadoXY.Y < MapMinY) Steer.Y += 1.0; else if (TornadoXY.Y > MapMaxY) Steer.Y -= 1.0;
	if (DCam < 95000.f && DCam > 1.f)
	{
		// car within 950 m: push the heading away, ramping in to full strength at 700 m
		const float W = FMath::Clamp((95000.f - DCam) / 25000.f, 0.f, 1.f) * 2.2f;
		Steer.X += (DXc / DCam) * W; Steer.Y += (DYc / DCam) * W;
	}
	if (TornadoState >= 1)
	{
		// free wandering: slow heading meander (two incommensurate sine terms -> never repeats the same loop)
		TornadoRoamYaw += (0.30 * FMath::Sin(SimTime * 0.061f + TornadoWanderSeed) + 0.16 * FMath::Sin(SimTime * 0.017f + TornadoWanderSeed * 2.3f)) * Dt;
		if (Steer.SizeSquared() > 0.04)
		{
			const float Want = FMath::Atan2(Steer.Y, Steer.X);
			const float Delta = FMath::FindDeltaAngleRadians(TornadoRoamYaw, Want);
			const float Rate = 0.42f * FMath::Min(1.f, static_cast<float>(Steer.Size()) / 1.6f);
			TornadoRoamYaw += FMath::Clamp(Delta, -Rate * Dt, Rate * Dt);
		}
		const float SpeedNow = TornadoSpeed * (0.86f + 0.14f * FMath::Sin(SimTime * 0.19f + TornadoWanderSeed * 1.7f));
		TornadoXY += FVector2D(FMath::Cos(TornadoRoamYaw), FMath::Sin(TornadoRoamYaw)) * SpeedNow * Dt;
		TornadoXY.X = FMath::Clamp(TornadoXY.X, MapMinX - 20000.f, MapMaxX + 20000.f);
		TornadoXY.Y = FMath::Clamp(TornadoXY.Y, MapMinY - 20000.f, MapMaxY + 20000.f);
		TornadoHeading = TornadoRoamYaw;
		C = 1.0f + 0.035f * FMath::Sin(SimTime * 0.9f + TornadoPhase);
	}
	else
	{
		// still condensing: drift gently on the roaming heading as well so it is already alive while it grows
		TornadoXY += FVector2D(FMath::Cos(TornadoRoamYaw), FMath::Sin(TornadoRoamYaw)) * (TornadoSpeed * 0.30f) * Dt;
	}

	SetTornadoSize(C);
	const float TargetZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
	TornadoBaseZ = FMath::Lerp(TornadoBaseZ, TargetZ, 1.f - FMath::Exp(-Dt * 3.f));

	const float SideDot = (TornadoXY.X - Cam.X) * R.X + (TornadoXY.Y - Cam.Y) * R.Y;
	ProdSide = SideDot >= 0.f ? 1.f : -1.f;
	bProdHasCam = true;
	ProdCamPrev = Cam;

	// The 72 m saltation patch stays around the car (visible roadside sand); it only leans toward the funnel when the
	// tornado actually drifts into it.  A far-away cell no longer drags the patch off the player.
	if (bProduction)
	{
		FVector2D PatchTarget(Cam.X + F.X * 5000.f, Cam.Y + F.Y * 5000.f);
		FVector2D ToT(TornadoXY.X - PatchTarget.X, TornadoXY.Y - PatchTarget.Y);
		const float TD = ToT.Size();
		if (TD < 4200.f && TD > 1.f) PatchTarget += ToT * 0.5;
		if (FVector2D::Distance(PatchTarget, ProdPatchCenter) > 2000.f)
		{
			RollSandTo(PatchTarget);
		}
	}
}

void AFuelSandboxActor::TornadoAxisAt(float T, float& OutX, float& OutY) const
{
	const float Tc = FMath::Clamp(T, 0.f, 1.6f);
	const float Pw = FMath::Pow(Tc, 1.75f);
	OutX = (760.f * FMath::Sin(TornadoPhase * 0.47f) + 260.f * FMath::Sin(TornadoPhase * 1.13f + 1.7f)) * Pw + 310.f * Tc * FMath::Sin(TornadoPhase * 1.27f + Tc * 5.6f);
	OutY = (520.f * FMath::Cos(TornadoPhase * 0.39f + 0.6f) + 220.f * FMath::Sin(TornadoPhase * 1.51f + 0.4f)) * Pw + 270.f * Tc * FMath::Cos(TornadoPhase * 0.93f + Tc * 6.4f);
}

void AFuelSandboxActor::UpdateTwisterAxis(float Dt)
{
	TornadoPhase += Dt;
	// Filament helix nodes: gentle lean + breathing wander; the analytical flow below reads Rz from the same profile.
	for (int32 F = 0; F < Filaments; ++F)
	{
		const float T = static_cast<float>(F) / (Filaments - 1);
		const float Z = T * TornadoHeightCm;
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
		float Lean, Sway; TornadoAxisAt(T, Lean, Sway);
		const float Ang = T * 5.5f + TornadoPhase * 1.6f * TornadoSpinScale;
		FilamentNodes[F] = FVector(TornadoXY.X + Lean + FMath::Cos(Ang) * Rw * 0.18f, TornadoXY.Y + Sway + FMath::Sin(Ang) * Rw * 0.18f, TornadoBaseZ + Z);
		FilamentRZ[F] = Rw;
	}
}

FVector AFuelSandboxActor::TwisterFlowAt(const FVector& P, float* OutR, float* OutRw) const
{
	const float ZRel = P.Z - TornadoBaseZ;
	const float T = FMath::Clamp(ZRel / TornadoHeightCm, 0.f, 1.6f);
	const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
	// Lean/sway at this altitude matches the visible particle axis so the flow tilts with the funnel.
	float Lean, Sway; TornadoAxisAt(T, Lean, Sway);
	const float DX = P.X - (TornadoXY.X + Lean), DY = P.Y - (TornadoXY.Y + Sway);
	const float R = FMath::Sqrt(DX * DX + DY * DY) + 1.e-3f;
	if (OutR) *OutR = R;
	if (OutRw) *OutRw = Rw;

	const float Gamma = TornadoGamma, Rc = TornadoCoreCm;
	// P14: tangential speed halved (TornadoSpinScale) -> slower swirl, same funnel size / updraft / suction.
	const float Vt = FuelThirdParty::FFuelAero::LambOseenVt(R, Rc, Gamma * 2.f * PI) * TornadoSpinScale; // Lamb-Oseen vortex (ThirdParty/StableFluids.h)
	const float Rx = -DY / R, Ry = DX / R;
	// Radial: suction toward the funnel wall from outside, weak downdraft inside the core, weak outward splash at the very bottom.
	float Vr;
	if (R > Rw) Vr = -FMath::Min(2400.f, 1.35f * (R - Rw));
	else if (ZRel < 550.f) Vr = 260.f * (1.f - R / FMath::Max(Rw, 1.f));
	else Vr = -0.55f * (Rw - R) * (R / FMath::Max(Rc, 1.f));
	Vr = FMath::Clamp(Vr, -2600.f, 700.f);

	// Updraft belt just inside the wall, downdraft in the very core, capped beyond the top.
	const float Belt = Rw * 0.72f;
	const float BeltW = FMath::Max(Rw * 0.55f, 380.f);
	const float Up = 2500.f * FMath::Exp(-FMath::Square((R - Belt) / BeltW)) * (1.f - T * 0.45f) * FMath::SmoothStep(-200.f, 450.f, ZRel);
	const float BR = FMath::Max(-1500.f, FuelThirdParty::FFuelAero::BurgersRottW(ZRel)); // Burgers-Rott core downdraft
	const float Down = (-520.f * FMath::Exp(-FMath::Square(R / (Rc * 0.55f))) + BR) * FMath::SmoothStep(300.f, 2600.f, ZRel);
	const float W = (Up + Down) * (T > 1.f ? FMath::Max(0.f, 1.f - (T - 1.f) * 3.f) : 1.f);

	// Ambient wind outside the funnel + inward spiral component so debris converges onto the wall.
	const float Outer = Smooth01((R - Rw * 0.85f) / (Rw * 1.6f));
	const float WindX = 950.f * Outer, WindY = 260.f * Outer;
	const float VX = Rx * Vt + (DX / R) * Vr + WindX + 130.f * FMath::Sin(P.Z * 0.004f + P.Y * 0.003f + TornadoPhase * 2.2f) * FMath::Min(1.f, R / 2500.f);
	const float VY = Ry * Vt + (DY / R) * Vr + WindY + 130.f * FMath::Cos(P.Z * 0.0035f + P.X * 0.003f + TornadoPhase * 1.9f) * FMath::Min(1.f, R / 2500.f);
	return FVector(VX, VY, W);
}

void AFuelSandboxActor::StepTwister(float Dt)
{
	const FVector CamLoc = LastCamLoc;
	const float Rc = TornadoCoreCm;
	const float K2PI = 2.f * PI;
	const float H = TornadoHeightCm;

	// 1) Filament-surface advection (TwisterForge analogue). Omega = Gamma / (Rw^2 + Rc^2) is the Rankine angular
	//    velocity at wall radius Rw(z); height-stratified Omega shears the helical arms into spirals by themselves.
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		const float Tp = FMath::Clamp(P.Tp, 0.f, 1.f);
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tp, 0.58f) + 0.8f * FMath::Pow(Tp, 6.f));
		const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f) * TornadoSpinScale;
		if (P.Kind == 2)
		{
			// Ground debris skirt: fast orbit near the surface; particles recycle inside the low 8.5% band.
			P.Phase += 8.6f * Dt * (0.75f + 0.5f * P.Seed) * TornadoSpinScale;
			P.Tp += (430.f + 300.f * P.Seed) * Dt / H;
			if (P.Tp >= 0.085f)
			{
				P.Tp = 0.004f + 0.01f * FMath::Frac(P.Seed * 5.1f + TornadoPhase * 0.13f);
				P.Seed = FMath::Frac(P.Seed * 1.61f + 0.37f + I * 0.0037f);
			}
		}
		else if (P.Kind == 1)
		{
			// Outer envelope: slower updraft, swirls at 0.82x wall rate so the sleeve lags the dense core.
			P.Phase += Omega * 0.82f * Dt;
			// Strong updraft (~24 m/s) so particles visibly stream UP while orbiting.
			const float Rise = 2450.f + 520.f * FMath::Sin(P.Seed * 11.f + TornadoPhase * 1.1f + P.Strand * 2.0f);
			P.Tp += Rise * Dt / H;
			if (P.Tp >= 1.f)
			{
				P.Tp -= 1.f;
				P.Seed = FMath::Frac(P.Seed * 1.43f + 0.61803f + I * 0.0053f);
			}
		}
		else
		{
			P.Phase += Omega * Dt;
			// Core updraft ~38 m/s: strands climb fast along helices instead of loitering at one height.
			const float Rise = 3800.f + 800.f * FMath::Sin(P.Seed * 9.f + TornadoPhase * 1.2f + P.Strand * 1.1f);
			P.Tp += Rise * Dt / H;
			if (P.Tp >= 1.f)
			{
				P.Tp -= 1.f;
				P.Seed = FMath::Frac(P.Seed * 1.37f + 0.61803f + I * 0.0071f);
				P.Strand = (P.Strand + 1 + (I % 4)) % 5;
			}
		}
	}

	// 2) Billboard transforms (core wall -> TwisterXf, envelope/skirt -> VeilXf).
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		const bool bVeil = I >= CoreCount;
		const float Tp = P.Tp;
		const float Tc = FMath::Clamp(Tp, 0.f, 1.f);
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tc, 0.58f) + 0.8f * FMath::Pow(Tc, 6.f));
		const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f) * TornadoSpinScale;
		// Funnel axis bend shared with the fluid forcing (TornadoAxisAt) so everything tilts together.
		float Lean, Sway; TornadoAxisAt(Tc, Lean, Sway);

		float Rad, Ang, ZOff, Size, Stretch, VertScale = 0.95f;
		if (P.Kind == 0)
		{
			// 5-arm helical wall: 1.35 turns base->top, narrow radial band, particles hug the radius profile.
			const float Wob = 1.0f + 0.075f * FMath::Sin(P.Phase * 1.4f + P.Strand * 2.1f) + 0.10f * (P.Seed - 0.5f);
			Rad = Rw * FMath::Max(0.3f, Wob);
			Ang = P.Phase + P.Strand * (K2PI / 5.f) + Tc * 14.5f + 0.12f * (P.Seed - 0.5f);
			ZOff = Tc * H + 120.f * FMath::Sin(P.Phase * 1.2f + P.Strand * 1.7f + P.Seed * 6.28f) * (0.4f + Tc);
			const float EndFade = Smooth01(Tp / 0.025f) * Smooth01((1.f - Tp) / 0.05f);
			const float Pulse = 0.86f + 0.24f * FMath::Sin(P.Phase * 2.1f + P.Seed * 9.f);
			Size = FMath::Max(2.f, FMath::Lerp(130.f, 430.f, Tc) * (0.60f + 0.80f * P.Seed) * EndFade * Pulse);
			Stretch = 1.15f + 0.55f * FMath::Min(1.f, Omega * Rad / 2400.f);
		}
		else if (P.Kind == 1)
		{
			// Outer dust sleeve: 1.12..1.75x wall radius, loose 3-arm phase, large soft puffs.
			const float Wob = (1.12f + 0.62f * P.Seed) * (1.f + 0.12f * FMath::Sin(P.Phase * 0.9f + Tc * 7.f));
			Rad = Rw * Wob;
			Ang = P.Phase + P.Strand * (K2PI / 3.f) + Tc * 9.2f + 0.55f * (P.Seed - 0.5f);
			ZOff = Tc * H * 1.04f + 260.f * FMath::Sin(P.Phase * 0.9f + P.Strand * 1.3f + P.Seed * 6.28f) * (0.35f + Tc);
			const float EndFade = Smooth01(Tp / 0.055f) * Smooth01((1.f - Tp) / 0.09f);
			const float Pulse = 0.84f + 0.30f * FMath::Sin(P.Phase * 1.3f + P.Seed * 7.f);
			Size = FMath::Max(2.f, FMath::Lerp(240.f, 640.f, Tc) * (0.65f + 0.70f * P.Seed) * EndFade * Pulse);
			Stretch = 1.05f + 0.35f * FMath::Min(1.f, Omega * Rad / 2600.f);
		}
		else
		{
			// Ground skirt: wide low swirling collar (1.15..2.1x local radius), flattened puffs hugging the terrain.
			const float Sk = FMath::Clamp(Tp / 0.085f, 0.f, 1.f);
			Rad = Rw * (1.15f + 0.95f * P.Seed + 0.18f * FMath::Sin(P.Phase * 1.6f + P.Seed * 9.f));
			Ang = P.Phase + 0.45f * (P.Seed - 0.5f);
			ZOff = 40.f + Sk * (140.f + 180.f * P.Seed) + 70.f * FMath::Sin(P.Phase * 1.8f + P.Seed * 11.f);
			const float EndFade = Smooth01(Sk / 0.12f) * Smooth01((1.f - Sk) / 0.30f);
			Size = FMath::Max(2.f, P.Size * (0.75f + 0.35f * Sk) * EndFade);
			Stretch = 1.35f + 0.35f * (1.f - Sk);
			VertScale = 0.55f;
		}
		const FVector Pos(TornadoXY.X + Lean + FMath::Cos(Ang) * Rad, TornadoXY.Y + Sway + FMath::Sin(Ang) * Rad, TornadoBaseZ + ZOff);
		const FVector Facing = (CamLoc - Pos).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Facing).GetSafeNormal();
		const FVector Up = FVector::CrossProduct(Facing, Right);
		const FMatrix M(FPlane(Right, 0.f), FPlane(Up, 0.f), FPlane(Facing, 0.f), FPlane(Pos, 1.f));
		FTransform Xf(M);
		Xf.SetScale3D(FVector(Size / 100.f * Stretch, Size / 100.f * VertScale, 1.f));
		P.Size = Size;
		if (bVeil) VeilXf[I - CoreCount] = Xf; else TwisterXf[I] = Xf;
	}
}
