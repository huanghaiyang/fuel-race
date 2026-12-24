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

AFuelSandboxActor::AFuelSandboxActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	SandMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SandMesh"));
	SandMesh->SetupAttachment(Root);
	SandMesh->bUseAsyncCooking = false;
	SandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SandMesh->SetCastShadow(true);
	SandMesh->SetMobility(EComponentMobility::Movable);

	VolumeBox = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VolumeBox"));
	VolumeBox->SetupAttachment(Root);
	VolumeBox->SetMobility(EComponentMobility::Movable);
	VolumeBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VolumeBox->SetCastShadow(false);
	VolumeBox->bReceivesDecals = false;

	TornadoGammaBase = 2.6e8f; TornadoCoreBase = 1100.f; TornadoR0Base = 3400.f; TornadoHeightBase = 30000.f;
	TornadoGamma = TornadoGammaBase; TornadoCoreCm = TornadoCoreBase; TornadoR0Cm = TornadoR0Base; TornadoHeightCm = TornadoHeightBase;
}

float AFuelSandboxActor::SurfaceBaseZ(float WX, float WY, float* OutRoad) const
{
	const float Ground = FFuelTerrain::SinaiMeshHeightCm(WX, WY);
	int32 Stage = 1;
	float Dist = 1e9f;
	FFuelTerrain::SinaiNearest(WX, WY, Stage, Dist);
	const float RoadHalf = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1));
	const float Inner = RoadHalf + 25.f;
	const float Span = 7400.f;
	float ZOff = -999.f;
	if (Dist < Inner + Span)
	{
		const float MidDist = FMath::Lerp(Inner, Inner + Span, 0.45f);
		if (Dist < MidDist) ZOff = FMath::Lerp(6.f, 2.5f, FMath::Clamp((Dist - Inner) / FMath::Max(1.f, MidDist - Inner), 0.f, 1.f));
		else ZOff = FMath::Lerp(2.5f, -55.f, FMath::Clamp((Dist - MidDist) / FMath::Max(1.f, Inner + Span - MidDist), 0.f, 1.f));
	}
	if (OutRoad) *OutRoad = FFuelTerrain::SinaiTrackMaskAt(WX, WY);
	return Ground + (ZOff > 0.f ? ZOff : 0.f);
}

float AFuelSandboxActor::SampleSandH(float WX, float WY) const
{
	const float FX = FMath::Clamp((WX - SandOrigin.X) / SandCellCm, 0.f, SandN - 1.001f);
	const float FY = FMath::Clamp((WY - SandOrigin.Y) / SandCellCm, 0.f, SandN - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY);
	const float TX = FX - I, TY = FY - J;
	const int32 I1 = FMath::Min(I + 1, SandN - 1), J1 = FMath::Min(J + 1, SandN - 1);
	const float A = SandH[J * SandN + I], B = SandH[J * SandN + I1];
	const float C = SandH[J1 * SandN + I], D = SandH[J1 * SandN + I1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

float AFuelSandboxActor::SampleSandRoad(float WX, float WY) const
{
	const float FX = FMath::Clamp((WX - SandOrigin.X) / SandCellCm, 0.f, SandN - 1.001f);
	const float FY = FMath::Clamp((WY - SandOrigin.Y) / SandCellCm, 0.f, SandN - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY);
	const float TX = FX - I, TY = FY - J;
	const int32 I1 = FMath::Min(I + 1, SandN - 1), J1 = FMath::Min(J + 1, SandN - 1);
	const float A = SandRoad[J * SandN + I], B = SandRoad[J * SandN + I1];
	const float C = SandRoad[J1 * SandN + I], D = SandRoad[J1 * SandN + I1];
	return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
}

void AFuelSandboxActor::InitSandbox(const FVector& CamLoc, const FVector& CamFwd)
{
	LastCamLoc = CamLoc;
	FVector FwdFlat(CamFwd.X, CamFwd.Y, 0.f);
	if (!FwdFlat.Normalize()) FwdFlat = FVector::ForwardVector;
	LastCamRight = FVector::CrossProduct(FVector::UpVector, FwdFlat).GetSafeNormal();

	// P3: single-shot storm cell — born far out on the horizon and driven in by the scheduled approach (InitTornadoSchedule),
	// never popping into existence right next to the vehicle.
	InitTornadoSchedule(CamLoc, FwdFlat);
	// QA only: `-SbTwisterNear=<metres>` pulls the sandbox diorama's funnel onto the camera axis so the (spin x0.5)
	// funnel mesh can be inspected; production storms always keep the >= 1 km formation floor.
	{
		float NearM = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("SbTwisterNear="), NearM) && NearM > 60.f && NearM < 900.f)
		{
			TornadoXY = FVector2D(CamLoc.X + FwdFlat.X * NearM * 100.f, CamLoc.Y + FwdFlat.Y * NearM * 100.f);
			TornadoSpawnDist = NearM * 100.f;
			TornadoAngStart = 0.f; TornadoAngHold = 0.f; TornadoHoldDist = TornadoSpawnDist;
			TornadoBaseZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
		}
	}
	SandOrigin = TornadoXY - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);

	// Sun azimuth inferred from the parked view: key light comes from screen-right, slightly behind camera, high in the sky.
	SunDir = (LastCamRight * 0.78f - FwdFlat * 0.35f + FVector::UpVector * 0.55f).GetSafeNormal();

	InitSand();
	InitTwisterParticles();
	InitFunnelMesh();
	InitFluid();
	InitWindField();
	InitAmbientStorm();
	bProduction = false;
	// Let the sand bed settle a couple of seconds before the first frame is shown so patterns are already readable.
	for (int32 I = 0; I < 40; ++I) { StepWindAndFlux(0.05f); StepSand(0.05f); }
	UploadSandMesh();
	bInited = true;
	ApplyStormFade();
	LogDiag(TEXT("init"));
}

void AFuelSandboxActor::InitProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS)
{
	bProduction = true;
	bProdHasCam = false;
	bFluidBoxInit = false;
	ProdFade = 0.f;
	ProdWindCm = FVector(FMath::Max(WindCmS.X, 500.f), WindCmS.Y, 0.f);
	FVector FwdFlat(CamFwd.X, CamFwd.Y, 0.f);
	if (!FwdFlat.Normalize()) FwdFlat = FVector::ForwardVector;
	LastCamLoc = CamLoc;
	LastCamRight = FVector::CrossProduct(FVector::UpVector, FwdFlat).GetSafeNormal();

	// P3 storm cell: single-shot lifecycle scheduled in camera space — spawns 320-360 m out, closes in to ~115 m while growing,
	// holds at full size beside the racing line, then recedes and dissolves for good.
	InitTornadoSchedule(CamLoc, FwdFlat);
	SunDir = (LastCamRight * 0.70f - FwdFlat * 0.30f + FVector::UpVector * 0.65f).GetSafeNormal();
	// Sand bed centred ~46 m ahead of the camera: roadside drifts stay visible while the funnel stands inside the patch.
	ProdPatchCenter = FVector2D(CamLoc.X + FwdFlat.X * 4600.f, CamLoc.Y + FwdFlat.Y * 4600.f);
	SandOrigin = ProdPatchCenter - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);

	InitSand();
	InitTwisterParticles();
	InitFunnelMesh();
	InitFluid();
	InitAmbientStorm();
	for (int32 I = 0; I < 8; ++I) { StepWindAndFlux(0.05f); StepSand(0.05f); }
	UploadSandMesh();
	bInited = true;
	bFluidBoxInit = true;
	ProdCamPrev = CamLoc;
	UpdateProdFluidBox();
	ApplyStormFade();
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] prod_init anchor=(%.0f,%.0f) side=%.0f baseZ=%.0f wind=(%.0f,%.0f)"),
		TornadoXY.X, TornadoXY.Y, ProdSide, TornadoBaseZ, ProdWindCm.X, ProdWindCm.Y);
	LogDiag(TEXT("prod_init"));
}

void AFuelSandboxActor::UpdateProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS, float Fade)
{
	ProdCamLoc = CamLoc;
	FVector F = CamFwd;
	F.Z = 0.f;
	if (F.Normalize()) ProdCamFwd = F;
	ProdCamRight = FVector::CrossProduct(FVector::UpVector, ProdCamFwd).GetSafeNormal();
	if (WindCmS.SizeSquared2D() > 1.f) ProdWindCm = FVector(FMath::Max(WindCmS.X, 500.f), WindCmS.Y, 0.f);
	ProdFade = FMath::Clamp(Fade, 0.f, 1.f);
	LastCamLoc = CamLoc;
	LastCamRight = ProdCamRight;
}

void AFuelSandboxActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bInited) return;
	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	SimTime += Dt;
	const double T0 = FPlatformTime::Seconds();

	// Camera (for billboards); production mode uses the camera passed by UFuelSandstormComponent.
	if (bProduction)
	{
		if (!bProdHasCam) { ProdCamPrev = ProdCamLoc; }
		UpdateProdFollow(Dt);
		UpdateProdFluidBox();
	}
	else if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		LastCamLoc = PCM->GetCameraLocation();
		const FRotationMatrix RM(PCM->GetCameraRotation());
		const FVector Fwd = RM.GetUnitAxis(EAxis::X);
		LastCamRight = FVector::CrossProduct(FVector::UpVector, FVector(Fwd.X, Fwd.Y, 0.f)).GetSafeNormal();
		// P3: diorama / sandbox mode runs the same single-shot tornado lifecycle relative to the player camera.
		ProdCamLoc = LastCamLoc;
		ProdCamFwd = FVector::CrossProduct(LastCamRight, FVector::UpVector);
		if (!bProdHasCam) ProdCamPrev = ProdCamLoc;
		UpdateProdFollow(Dt);
	}

	TwisterLastMs = static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0);
	UpdateTwisterAxis(Dt);

	// Sand bed at 5 Hz.
	SandAccum += Dt;
	if (SandAccum >= 0.24f)
	{
		const double TS = FPlatformTime::Seconds();
		StepWindAndFlux(SandAccum);
		const double TW = FPlatformTime::Seconds();
		StepSand(SandAccum);
		const double TE = FPlatformTime::Seconds();
		WindLastMs = static_cast<float>((TW - TS) * 1000.0);
		SandLastMs = static_cast<float>((TE - TW) * 1000.0);
		WindEmaMs = WindEmaMs * 0.85f + WindLastMs * 0.15f;
		SandEmaMs = SandEmaMs * 0.85f + SandLastMs * 0.15f;
		SandAccum = 0.f;
	}

	// Local 3D fluid at ~10 Hz.
	FluidAccum += Dt;
	if (FluidAccum >= 0.15f)
	{
		const double TF = FPlatformTime::Seconds();
		StepFluid(FluidAccum);
		FluidLastMs = static_cast<float>((FPlatformTime::Seconds() - TF) * 1000.0);
		FluidEmaMs = FluidEmaMs * 0.85f + FluidLastMs * 0.15f;
		FluidAccum = 0.f;
	}

	// Twister particles, funnel shell and ambient storm particles.  P14 perf: the funnel now roams the whole map and
	// is born >= 1 km away, so while it is farther than 2.6 km from the camera its 4.2k particles + funnel shell tick
	// at ~12 Hz and the twister ISMs are not re-uploaded every frame (identical look at that distance, less CPU).
	const double TT = FPlatformTime::Seconds();
	ApplyStormFade();
	TwisterDtAccum += Dt;
	const float TornadoCamDist = FVector2D::Distance(TornadoXY, FVector2D(LastCamLoc.X, LastCamLoc.Y));
	const bool bTwisterDetail = (TornadoState < 3) && (TornadoCamDist < 260000.f);
	if (bTwisterDetail || TwisterDtAccum >= 0.08f)
	{
		StepTwister(TwisterDtAccum);
		UpdateFunnelMesh(TwisterDtAccum);
		TwisterDtAccum = 0.f;
		if (TwisterISM) TwisterISM->BatchUpdateInstancesTransforms(0, TwisterXf, true, true, true);
		if (VeilISM) VeilISM->BatchUpdateInstancesTransforms(0, VeilXf, true, true, true);
	}
	if (StreakISM) StreakISM->BatchUpdateInstancesTransforms(0, StreakXfs, true, true, true);
	if (StoneISM) StoneISM->BatchUpdateInstancesTransforms(0, StoneXfs, true, true, true);
	WindFieldAccum += Dt;
	if (WindFieldAccum >= 0.10f)
	{
		StepWindField(WindFieldAccum);
		WindFieldAccum = 0.f;
	}
	StepAmbientStorm(Dt, false);
	TwisterLastMs = static_cast<float>((FPlatformTime::Seconds() - TT) * 1000.0);
	TwisterEmaMs = TwisterEmaMs * 0.85f + TwisterLastMs * 0.15f;

	// Mesh + volume upload at ~8 Hz.
	UploadAccum += Dt;
	if (UploadAccum >= 0.125f)
	{
		const double TU = FPlatformTime::Seconds();
		UploadSandMesh();
		UploadVolumeAtlas();
		UploadLastMs = static_cast<float>((FPlatformTime::Seconds() - TU) * 1000.0);
		UploadEmaMs = UploadEmaMs * 0.85f + UploadLastMs * 0.15f;
		UploadAccum = 0.f;
	}

	LogAccum += Dt;
	if (LogAccum >= 1.5f)
	{
		LogAccum = 0.f;
		LogDiag(TEXT("tick"));
	}
}

FString AFuelSandboxActor::GetMetricsLine() const
{
	return FString::Printf(TEXT("prod=%d alpha=%.2f streaks=%d stones=%d tornados=%d depMaxCm=%.1f depMeanCm=%.2f engMs=%.3f | %s"),
		bProduction ? 1 : 0, bProduction ? ProdFade : 1.f, StreakCount, StoneCount, bInited ? 1 : 0,
		SandDepMax, SandDepMean,
		WindEmaMs + SandEmaMs + FluidEmaMs + TwisterEmaMs + UploadEmaMs, *GetDiag());
}

FString AFuelSandboxActor::GetDiag() const
{
	float PTMin = 1.f, PTMax = 0.f, PSizeAvg = 0.f;
	for (const FParticle& P : TwisterParticles)
	{
		PTMin = FMath::Min(PTMin, P.Tp); PTMax = FMath::Max(PTMax, P.Tp);
		PSizeAvg += P.Size;
	}
	PSizeAvg /= FMath::Max(1, TwisterParticles.Num());
	return FString::Printf(TEXT("t=%.1f | ema ms: wind=%.2f sand=%.2f fluid=%.2f twister=%.2f upload=%.2f | total=%.2f | sand mean=%.1f max=%.1f scour=%.1f | dust mean=%.3f max=%.2f | tw Tp=[%.2f..%.2f] size=%.0f"),
		SimTime, WindEmaMs, SandEmaMs, FluidEmaMs, TwisterEmaMs, UploadEmaMs,
		WindEmaMs + SandEmaMs + FluidEmaMs + TwisterEmaMs + UploadEmaMs, SandDepMean, SandDepMax, SandScourMin, FluidMean, FluidMax,
		PTMin, PTMax, PSizeAvg);
}

void AFuelSandboxActor::LogDiag(const TCHAR* Tag) const
{
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] %s %s"), Tag, *GetDiag());
}
