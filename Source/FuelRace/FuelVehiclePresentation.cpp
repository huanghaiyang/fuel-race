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

void AFuelVehicle::UpdateWheelVisual(int32 Index)
{
	if (!WheelMeshes.IsValidIndex(Index) || !WheelMeshes[Index]) return;
	const FVehicleSpec& Spec = GetSpec();
	const bool bFront = Index < 2;
	const float SideSign = VehicleLocal::AxleSigns[Index].Y;
	const float AxleX = bFront ? Spec.FrontAxle : Spec.RearAxle;
	const FVector RelLoc(AxleX * 100.f, SideSign * Spec.TrackHalf * 100.f, -WheelSusp[Index] * 100.f);
	const FQuat SteerQ(FVector(0.f, 0.f, 1.f), bFront ? SteerAngleRad : 0.f);
	const FQuat SpinQ(FVector(0.f, 1.f, 0.f), WheelSpin[Index]);
	WheelMeshes[Index]->SetRelativeLocationAndRotation(RelLoc, SteerQ * SpinQ);
}

void AFuelVehicle::UpdateVisuals(float Dt)
{
	if (bFrozen && !bShowroom) { SteerAngleRad = 0.f; }
	const FVehicleSpec& Spec = GetSpec();
	for (int32 I = 0; I < 4; ++I)
	{
		float SpinRate = 0.f;
		if (bWheelContact[I] || bShowroom)
		{
			SpinRate = ForwardSpeed / FMath::Max(Spec.WheelRadius, 0.1f);
			if (InThrottle > 0.4f && SpeedKmh < 75.f && !bShowroom)
			{
				SpinRate += InThrottle * 4.5f * (1.f - SpeedKmh / 75.f);
			}
		}
		WheelSpin[I] = FMath::Fmod(WheelSpin[I] + SpinRate * Dt, PI * 2.f);
		UpdateWheelVisual(I);
	}

	for (int32 I = 0; I < FlameMeshes.Num(); ++I)
	{
		if (!FlameMeshes[I]) continue;
		const bool bShow = bBoosting && !bShowroom;
		FlameMeshes[I]->SetVisibility(bShow);
		if (bShow)
		{
			const float Pulse = 0.9f + 0.35f * FMath::Sin(GetWorld()->GetTimeSeconds() * 47.f + I * 2.1f) + FMath::FRandRange(-0.1f, 0.15f);
			FlameMeshes[I]->SetRelativeScale3D(FVector(0.62f * Pulse, 0.15f * (0.9f + 0.2f * Pulse), 0.15f));
		}
	}
}

void AFuelVehicle::UpdateCamera(float Dt)
{
	if (!CameraComp) return;
	const FVector CarPosCm = PosM * 100.f;
	float FOV = 74.f;
	FVector CamPos, CamTarget;
	const float GZCar = FFuelTerrain::HeightCm(CarPosCm.X, CarPosCm.Y);

	if (bShowroom)
	{
		const float Ang = bGarageOrbit ? (0.62f + 0.32f * FMath::Sin(ShowroomTime * 0.38f)) : (0.72f + ShowroomTime * 0.055f);
		const float Radius = bGarageOrbit ? 760.f : 890.f;
		const float Height = bGarageOrbit ? 150.f : 225.f;
		const float CarGround = GZCar;
		const FVector Pivot(CarPosCm.X, CarPosCm.Y, CarGround + 72.f);
		CamPos = Pivot + FVector(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius, Height);
		CamPos.Z = FMath::Max(CamPos.Z, FFuelTerrain::HeightCm(CamPos.X, CamPos.Y) + 120.f);
		CamTarget = Pivot + FVector(0.f, 0.f, 8.f);
		FOV = 52.f;
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;
	}
	else if (CameraMode == 2)
	{
		const FVector Fwd = RotQ.GetForwardVector();
		const FVector Up = RotQ.GetUpVector();
		CamPos = CarPosCm + Fwd * (SpecFrontSafe() + 10.f) + Up * 55.f;
		CamTarget = CamPos + Fwd * 1200.f - Up * 35.f;
		FOV = (TunedFOV + 4.f) + (bBoosting ? 6.f : 0.f);
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;
	}
	else
	{
		const float Speed = VelM.Size();
		const float SpeedFrac = FMath::Clamp(Speed / 55.f, 0.f, 1.3f);
		float Dist = CameraMode == 0 ? 830.f : 1250.f;
		float Height = CameraMode == 0 ? 305.f : 480.f;
		float Ahead = CameraMode == 0 ? 440.f : 220.f;
		Dist += SpeedFrac * 95.f;
		// P1: player-tunable FOV (default 82 reproduces the original 76 / 67 chase framing exactly).
		FOV = (CameraMode == 0 ? TunedFOV - 6.f : TunedFOV - 15.f) + SpeedFrac * 5.f + (bBoosting ? 9.f : 0.f);

		FVector Heading = GetForward2D();
		if (Speed > 5.f && ForwardSpeed > 0.f)
		{
			Heading = (Heading * 0.72f + VelM.GetSafeNormal2D() * 0.28f).GetSafeNormal();
		}
		FVector DesiredPos = CarPosCm - Heading * Dist + FVector(0.f, 0.f, Height);
		const float TerrainAtCam = FFuelTerrain::HeightCm(DesiredPos.X, DesiredPos.Y);
		DesiredPos.Z = FMath::Max(DesiredPos.Z, TerrainAtCam + 135.f);
		FVector DesiredTarget = CarPosCm + Heading * Ahead + FVector(0.f, 0.f, 105.f);

		if (!bHasCamState || bSnapCamera)
		{
			SmoothedCamPos = DesiredPos;
			SmoothedCamTarget = DesiredTarget;
		}
		else
		{
			SmoothedCamPos = FMath::VInterpTo(SmoothedCamPos, DesiredPos, Dt, 5.4f);
			SmoothedCamTarget = FMath::VInterpTo(SmoothedCamTarget, DesiredTarget, Dt, 8.0f);
		}
		CamPos = SmoothedCamPos;
		CamTarget = SmoothedCamTarget;

		// Speed / boost / landing shake
		const float T = GetWorld()->GetTimeSeconds();
		float ShakeAmp = (bBoosting ? 3.2f : 0.f) + (SpeedFrac > 0.8f ? (SpeedFrac - 0.8f) * 6.f : 0.f);
		if (LastLanding > 0.f && LastLanding < 0.6f) { ShakeAmp += 10.f * (1.f - LastLanding / 0.6f); }
		if (CameraShakeTime > 0.f) { ShakeAmp += 13.f * FMath::Clamp(CameraShakeTime / 0.35f, 0.f, 1.f); }
		if (ShakeAmp > 0.01f)
		{
			CamPos += FVector(FMath::Sin(T * 43.f), FMath::Sin(T * 37.f + 1.3f), FMath::Sin(T * 51.f + 2.1f)) * ShakeAmp;
			CamTarget += FVector(FMath::Sin(T * 61.f + 0.4f), FMath::Sin(T * 47.f + 2.2f), FMath::Sin(T * 53.f)) * (ShakeAmp * 1.5f);
		}
		LastLanding = 0.f;
	}

	CameraComp->SetWorldLocationAndRotation(CamPos, (CamTarget - CamPos).Rotation());
	CameraComp->SetFieldOfView(FOV);
	bHasCamState = true;
	bSnapCamera = false;
}

float AFuelVehicle::SpecFrontSafe() const
{
	return GetSpec().FrontAxle * 80.f;
}

void AFuelVehicle::UpdateAudio(float Dt)
{
	if (!bAudioReady) return;
	const bool bPlayer = !bAIControlled;
	const float SpeedFrac = FMath::Clamp(SpeedKmh / FMath::Max(GetSpec().TopSpeed * 3.6f, 1.f), 0.f, 1.2f);
	const float EngVol = bPlayer ? (bShowroom ? 0.10f : 0.30f + ThrottleSmoothed * 0.20f) : 0.f;
	if (EngineAudio && EngineAudio->Sound)
	{
		if (EngVol > 0.005f)
		{
			if (!EngineAudio->IsPlaying()) EngineAudio->Play();
			EngineAudio->SetVolumeMultiplier(EngVol);
			const float Pitch = 0.58f + SpeedFrac * 0.70f + ThrottleSmoothed * 0.12f + (bBoosting ? 0.09f : 0.f);
			EngineAudio->SetPitchMultiplier(FMath::Clamp(Pitch, 0.45f, 1.85f));
		}
		else if (EngineAudio->IsPlaying())
		{
			EngineAudio->SetVolumeMultiplier(0.f);
		}
	}

	const float WindVol = (bPlayer && !bShowroom) ? FMath::Clamp(SpeedFrac * SpeedFrac * 0.42f + (AirTime > 0.1f ? 0.10f : 0.f), 0.f, 0.55f) : 0.f;
	if (WindAudio && WindAudio->Sound)
	{
		if (WindVol > 0.01f)
		{
			if (!WindAudio->IsPlaying()) WindAudio->Play();
			WindAudio->SetVolumeMultiplier(WindVol);
			WindAudio->SetPitchMultiplier(0.8f + SpeedFrac * 0.4f);
		}
		else if (WindAudio->IsPlaying()) WindAudio->SetVolumeMultiplier(0.f);
	}

	const float BoostVol = (bPlayer && bBoosting && !bShowroom) ? 0.48f : 0.f;
	if (BoostAudio && BoostAudio->Sound)
	{
		if (BoostVol > 0.01f)
		{
			if (!BoostAudio->IsPlaying()) BoostAudio->Play();
			BoostAudio->SetVolumeMultiplier(BoostVol);
			BoostAudio->SetPitchMultiplier(0.95f + SpeedFrac * 0.25f);
		}
		else if (BoostAudio->IsPlaying()) BoostAudio->SetVolumeMultiplier(0.f);
	}
}

void AFuelVehicle::UpdateHeadlights()
{
	float Factor = 0.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		Factor = GM->GetHeadlightFactor();
	}
	const float Intensity = 35000.f + Factor * 160000.f;
	if (HeadlightL) HeadlightL->SetIntensity(Intensity);
	if (HeadlightR) HeadlightR->SetIntensity(Intensity);
}
