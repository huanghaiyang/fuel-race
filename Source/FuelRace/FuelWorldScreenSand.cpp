// P26 sandstorm: "沙粒吹打屏幕" — while the Khamsin / sandstorm weather is active, fast sand streaks cross the lens
// in CAMERA space (a slab 30-330 cm in front of the camera) so grains visibly sting past the view instead of only
// blowing around the world. One ISM of engine planes with the existing M_SandTwister streak material (same look as
// the wheel-roostertail grains); the pool lives in a separate translation unit and costs nothing when weather != Sandstorm.
#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelVehicle.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "FuelWorldInternal.h"

void AFuelWorld::UpdateScreenSand(float Dt)
{
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!PCM || Dt <= 0.f) return;
	const FVector CamPos = PCM->GetCameraLocation();
	const FRotator CamRot = PCM->GetCameraRotation();
	const FRotationMatrix RM(CamRot);
	const FVector Fwd = RM.GetUnitAxis(EAxis::X), Right = RM.GetUnitAxis(EAxis::Y), Up = RM.GetUnitAxis(EAxis::Z);

	const float Target = (TargetWeather == EFuelWeather::Sandstorm) ? 1.f : 0.f;
	ScreenSandAlpha = FMath::FInterpTo(ScreenSandAlpha, Target, Dt, 1.1f);
	if (ScreenSandAlpha < 0.02f && !ScreenSandISM) return;

	const int32 N = 110;
	if (!ScreenSandISM)
	{
		UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		UMaterialInterface* StreakMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Plane || !StreakMaster) return;
		ScreenSandISM = NewObject<UInstancedStaticMeshComponent>(this, TEXT("ScreenSandISM"));
		AddInstanceComponent(ScreenSandISM);
		ScreenSandISM->SetupAttachment(SceneRoot);
		ScreenSandISM->RegisterComponent();
		ScreenSandISM->SetStaticMesh(Plane);
		ScreenSandMID = UMaterialInstanceDynamic::Create(StreakMaster, this);
		UTexture* StreakTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (StreakTex) ScreenSandMID->SetTextureParameterValue(TEXT("Tex"), StreakTex);
		ScreenSandMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.60f, 0.45f, 0.28f, 1.f));
		ScreenSandMID->SetScalarParameterValue(TEXT("Opacity"), 0.42f);
		ScreenSandMID->SetScalarParameterValue(TEXT("Gain"), 1.0f);
		ScreenSandISM->SetMaterial(0, ScreenSandMID);
		ScreenSandISM->SetMobility(EComponentMobility::Movable);
		ScreenSandISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ScreenSandISM->SetGenerateOverlapEvents(false);
		ScreenSandISM->SetCastShadow(false);
		ScreenSandISM->SetReceivesDecals(false);
		ScreenSandISM->bAffectDistanceFieldLighting = false;
		ScreenSandISM->SetBoundsScale(400.f);
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), N);
		ScreenSandISM->AddInstances(Init, false, true, false);
		ScreenSandPool.SetNum(N);
		ScreenSandXfs.SetNum(N);
		for (int32 I = 0; I < N; ++I) ScreenSandXfs[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	}
	if (!ScreenSandISM || ScreenSandPool.Num() != N || ScreenSandXfs.Num() != N) return;

	// sun / clock driven brightness so the streaks never glow at night (P26: sand-toned, never white against the haze)
	if (ScreenSandMID)
	{
		const float L = FMath::Lerp(0.22f, 1.0f, CurDayFactor);
		ScreenSandMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.62f * L, 0.45f * L, 0.27f * L, 1.f));
	}

	const float WR = CurWindX * Right.X + CurWindY * Right.Y; // storm wind across the view (cm/s)
	const float StormK = FMath::Clamp(ScreenSandAlpha, 0.f, 1.f);
	bool bAny = false;
	for (int32 I = 0; I < N; ++I)
	{
		FScreenGrain& G = ScreenSandPool[I];
		const bool bShould = (static_cast<float>(I) / static_cast<float>(N)) < StormK;
		if (!G.bActive)
		{
			if (!bShould)
			{
				if (G.RelF != 0.f) { G.RelF = 0.f; ScreenSandXfs[I] = FTransform(FVector(0.f, 0.f, -50000.f)); }
				continue;
			}
			// spawn somewhere in the slab in front of the lens; the streak then rushes at the camera
			G.RelF = FMath::FRandRange(70.f, 240.f);
			G.RelR = FMath::FRandRange(-170.f, 170.f);
			G.RelU = FMath::FRandRange(-90.f, 90.f);
			G.VelF = -FMath::FRandRange(1100.f, 2600.f) * (0.70f + 0.55f * StormK);
			G.VelR = WR * 0.70f + FMath::FRandRange(-280.f, 280.f);
			G.VelU = FMath::FRandRange(-150.f, 150.f);
			G.Len = FMath::FRandRange(8.f, 22.f);
			G.Wid = FMath::FRandRange(1.1f, 2.2f);
			G.bActive = true;
		}
		G.RelF += G.VelF * Dt; G.RelR += G.VelR * Dt; G.RelU += G.VelU * Dt;
		if (G.RelF < 30.f || FMath::Abs(G.RelR) > 215.f || FMath::Abs(G.RelU) > 115.f || !bShould)
		{
			G.bActive = false;
			ScreenSandXfs[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		const FVector Pos = CamPos + Right * G.RelR + Fwd * G.RelF + Up * G.RelU;
		const FVector VelW = Right * G.VelR + Fwd * G.VelF + Up * G.VelU;
		const FVector ToCam = -Fwd;
		FVector Long = VelW - ToCam * FVector::DotProduct(VelW, ToCam);
		if (!Long.Normalize()) Long = Right;
		const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
		const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(Pos, 1.f));
		FTransform Xf(M);
		// shrink out over the last 40 cm so no quad ever clips through the near plane
		const float Env = FMath::Clamp((G.RelF - 30.f) / 42.f, 0.f, 1.f);
		Xf.SetScale3D(FVector(G.Len / 100.f * Env, G.Wid / 100.f * Env, 1.f));
		ScreenSandXfs[I] = Xf;
		bAny = true;
	}
	ScreenSandISM->BatchUpdateInstancesTransforms(0, ScreenSandXfs, true, true, true);
	if (bAny || StormK > 0.01f || ScreenSandAlpha > 0.01f) ScreenSandISM->UpdateBounds();
}