#include "FuelGarageScene.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

AFuelGarageScene::AFuelGarageScene()
{
	PrimaryActorTick.bCanEverTick = false;
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GarageRoot"));
	RootComponent = SceneRoot;
}

void AFuelGarageScene::BuildGarage()
{
	if (bBuilt) return;
	UWorld* W = GetWorld();
	if (!W) return;

	// --- Workshop shell mesh (all 29 material slots already bound to MI_Prop_* at import) ---
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Garage_Workshop.SM_Garage_Workshop"));
	if (Mesh)
	{
		Shell = NewObject<UStaticMeshComponent>(this, TEXT("GarageShell"));
		Shell->SetMobility(EComponentMobility::Movable);
		Shell->SetupAttachment(SceneRoot);
		Shell->SetStaticMesh(Mesh);
		Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shell->SetCastShadow(true);
		Shell->SetReceivesDecals(false);
		Shell->bAffectDistanceFieldLighting = false;
		Shell->bAffectDynamicIndirectLighting = false;
		Shell->RegisterComponent();
		Shell->SetWorldTransform(FTransform::Identity);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("[FuelRace] GARAGE shell mesh SM_Garage_Workshop missing!"));
	}

	// --- Decor from a project prop that was previously unused in gameplay: SM_Prop_MudFlap (spare mudflaps) ---
	if (UStaticMesh* FlapMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Prop_MudFlap.SM_Prop_MudFlap")))
	{
		auto AddFlap = [this, FlapMesh](FVector Loc, FRotator Rot, float Scale)
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetMobility(EComponentMobility::Movable);
			C->SetupAttachment(SceneRoot);
			C->SetStaticMesh(FlapMesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(true);
			C->RegisterComponent();
			C->SetWorldLocationAndRotation(Loc, Rot);
			C->SetWorldScale3D(FVector(Scale));
			Props.Add(C);
		};
		// hanging on the pegboard header above the workbench (back wall, facing +X)
		AddFlap(FVector(-611.5f, 435.f, 236.f), FRotator(0.f, 90.f, 0.f), 1.18f);
		// spare lying flat on the parts crate near the engine stand
		AddFlap(FVector(-405.f, -345.f, 71.f), FRotator(0.f, 18.f, 0.f), 1.0f);
	}

	// --- Unbound post process: fixed interior exposure (EV100) + clean bloom/vignette; hides any menu/race grading ---
	PostProcess = NewObject<UPostProcessComponent>(this, TEXT("GaragePostProcess"));
	PostProcess->bUnbound = true;
	PostProcess->Priority = 60.f;
	FPostProcessSettings& PS = PostProcess->Settings;
	PS.bOverride_AutoExposureMinBrightness = true; PS.AutoExposureMinBrightness = 7.1f;
	PS.bOverride_AutoExposureMaxBrightness = true; PS.AutoExposureMaxBrightness = 7.1f;
	PS.bOverride_AutoExposureBias = true; PS.AutoExposureBias = 0.0f;
	PS.bOverride_AutoExposureApplyPhysicalCameraExposure = true; PS.AutoExposureApplyPhysicalCameraExposure = false;
	PS.bOverride_BloomIntensity = true; PS.BloomIntensity = 0.12f; // P85：0.26 会把金属车漆高光糊成一片光晕，降到 0.12 保留车漆层次
	PS.bOverride_VignetteIntensity = true; PS.VignetteIntensity = 0.30f;
	PS.bOverride_MotionBlurAmount = true; PS.MotionBlurAmount = 0.0f;
	PS.bOverride_ToneCurveAmount = true; PS.ToneCurveAmount = 1.0f;
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->RegisterComponent();

	// --- Recessed high-bay pendant lights (6, warm tungsten) ---
	const float LampX[3] = { -420.f, 0.f, 420.f };
	for (int32 ix = 0; ix < 3; ++ix)
	{
		for (int32 iy = 0; iy < 2; ++iy)
		{
			const float Ly = iy == 0 ? -230.f : 230.f;
			USpotLightComponent* S = NewObject<USpotLightComponent>(this);
			S->SetMobility(EComponentMobility::Movable);
			S->SetupAttachment(SceneRoot);
			S->RegisterComponent();
			S->SetWorldLocation(FVector(LampX[ix], Ly, 452.f));
			S->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
			S->SetIntensityUnits(ELightUnits::Lumens);
			S->SetIntensity(16500.f);
			S->SetLightColor(FLinearColor(1.0f, 0.86f, 0.70f), false);
			S->SetAttenuationRadius(1450.f);
			S->SetOuterConeAngle(72.f);
			S->SetInnerConeAngle(40.f);
			S->SetSourceRadius(16.f);
			S->SetSoftSourceRadius(24.f);
			S->SetCastShadows(ix == 0 || ix == 1); // 4 shadowed bays over the car / rear, front pair unshadowed (cheap)
			Spots.Add(S);
		}
	}

	// --- Large overhead softbox over the car: broad paint / glass speculars, no shadow cost ---
	{
		URectLightComponent* R = NewObject<URectLightComponent>(this, TEXT("GarageSoftbox"));
		R->SetMobility(EComponentMobility::Movable);
		R->SetupAttachment(SceneRoot);
		R->RegisterComponent();
		R->SetWorldLocation(FVector(20.f, 0.f, 535.f));
		R->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
		R->SetIntensityUnits(ELightUnits::Lumens);
		R->SetIntensity(5200.f);
		R->SetLightColor(FLinearColor(1.0f, 0.95f, 0.88f), false);
		R->SetAttenuationRadius(1500.f);
		R->SetSourceWidth(460.f);
		R->SetSourceHeight(170.f);
		R->SetCastShadows(false);
		Softboxes.Add(R);
	}

	// --- Hero key (front-right high, near camera side) + cool rim (rear-left) ---
	auto AddSpot = [this](FVector Pos, FVector Target, float Lumens, FLinearColor Col, float Outer, float Inner, float Radius) -> USpotLightComponent*
	{
		USpotLightComponent* S = NewObject<USpotLightComponent>(this);
		S->SetMobility(EComponentMobility::Movable);
		S->SetupAttachment(SceneRoot);
		S->RegisterComponent();
		S->SetWorldLocation(Pos);
		S->SetWorldRotation((Target - Pos).Rotation());
		S->SetIntensityUnits(ELightUnits::Lumens);
		S->SetIntensity(Lumens);
		S->SetLightColor(Col, false);
		S->SetAttenuationRadius(Radius);
		S->SetOuterConeAngle(Outer);
		S->SetInnerConeAngle(Inner);
		S->SetSourceRadius(14.f);
		S->SetSoftSourceRadius(20.f);
		S->SetCastShadows(false);
		Spots.Add(S);
		return S;
	};
	AddSpot(FVector(265.f, 195.f, 410.f), FVector(0.f, 0.f, 62.f), 20000.f, FLinearColor(1.0f, 0.93f, 0.84f), 48.f, 24.f, 1300.f);
	AddSpot(FVector(-330.f, -175.f, 330.f), FVector(0.f, 0.f, 70.f), 14000.f, FLinearColor(0.62f, 0.78f, 1.0f), 46.f, 22.f, 1300.f);

	// --- Soft cool fill to lift the room shadows without flattening the warm bays ---
	{
		UPointLightComponent* P = NewObject<UPointLightComponent>(this, TEXT("GarageFill"));
		P->SetMobility(EComponentMobility::Movable);
		P->SetupAttachment(SceneRoot);
		P->RegisterComponent();
		P->SetWorldLocation(FVector(60.f, 0.f, 290.f));
		P->SetIntensityUnits(ELightUnits::Lumens);
		P->SetIntensity(1400.f);
		P->SetLightColor(FLinearColor(0.70f, 0.82f, 1.0f), false);
		P->SetAttenuationRadius(1900.f);
		P->SetSourceRadius(80.f);
		P->SetCastShadows(false);
		Fills.Add(P);
	}

	bBuilt = true;
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] GARAGE built: shell=%d spots=%d rects=%d fills=%d"), Shell ? 1 : 0, Spots.Num(), Softboxes.Num(), Fills.Num());
}

void AFuelGarageScene::SetGarageVisible(bool bVisible)
{
	SetActorHiddenInGame(!bVisible);
	SetActorTickEnabled(bVisible);
	if (Shell) Shell->SetVisibility(bVisible, true);
	for (UStaticMeshComponent* C : Props) { if (C) C->SetVisibility(bVisible, true); }
	for (USpotLightComponent* S : Spots) { if (S) S->SetVisibility(bVisible); }
	for (URectLightComponent* R : Softboxes) { if (R) R->SetVisibility(bVisible); }
	for (UPointLightComponent* P : Fills) { if (P) P->SetVisibility(bVisible); }
}