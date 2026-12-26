#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelPrimeMap.h"
#include "FuelSandstorm.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Sound/SoundBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "FuelWorldInternal.h"
#include "FuelGraphics.h"

void AFuelWorld::BuildPuffPools()
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	// P0/P11: pooled dust / flare puffs are engine spheres, so they use the rim-feathered M_SoftPuffBall
	// (Opacity = Tex.R * Opacity * saturate(N.V)^RimPower) — no hard sphere silhouette, reads as a soft dust ball.
	// Falls back to M_SoftSprite then to the old particle master.
	UMaterialInterface* SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftPuffBall.M_SoftPuffBall"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!SoftMaster) SoftMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SoftSprite.M_SoftSprite"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* SoftTex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_SoftPuff.T_SoftPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// P27: M_SoftPuffBall now blends four noise volumes (A silhouette / B lumps / C wisps / D grain) instead of the
	// flat radial T_SoftPuff blob that read as a white half-disc.  Missing ones fall back to T_SoftPuff.
	UTexture* PuffA = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseA.T_PuffNoiseA"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* PuffB = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseB.T_PuffNoiseB"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* PuffC = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseC.T_PuffNoiseC"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UTexture* PuffD = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PuffNoiseD.T_PuffNoiseD"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!PuffA) PuffA = SoftTex;
	if (!PuffB) PuffB = SoftTex;
	if (!PuffC) PuffC = SoftTex;
	if (!PuffD) PuffD = SoftTex;
	if (!ParticleMaster) ParticleMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FuelParticle.M_FuelParticle"));
	UMaterialInterface* PuffMaster = SoftMaster ? SoftMaster : ParticleMaster.Get();
	auto MakeMID = [this, SoftTex, PuffA, PuffB, PuffC, PuffD, PuffMaster](const FLinearColor& C, float Op)
	{
		if (!PuffMaster) return static_cast<UMaterialInstanceDynamic*>(nullptr);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(PuffMaster, this);
		if (SoftTex || PuffA)
		{
			if (PuffA) M->SetTextureParameterValue(TEXT("Tex"), PuffA);
			if (PuffB) M->SetTextureParameterValue(TEXT("TexB"), PuffB);
			if (PuffC) M->SetTextureParameterValue(TEXT("TexC"), PuffC);
			if (PuffD) M->SetTextureParameterValue(TEXT("TexD"), PuffD);
			// Soft sprite colour is driven through Emissive; slightly lift the sand hue so sun-lit dust stays warm.
			M->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(C.R * 1.08f, C.G * 1.04f, C.B * 1.0f, 1.f));
			M->SetScalarParameterValue(TEXT("Opacity"), Op);
		}
		else
		{
			M->SetVectorParameterValue(TEXT("BaseColor"), C);
			M->SetScalarParameterValue(TEXT("Opacity"), Op);
		}
		ParticleMIDs.Add(M);
		return M;
	};
	auto MakePoolISM = [this, Sphere](const TCHAR* Name, UMaterialInterface* Mat, int32 Count)
	{
		if (!Sphere) return static_cast<UInstancedStaticMeshComponent*>(nullptr);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(SceneRoot);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Sphere);
		if (Mat) ISM->SetMaterial(0, Mat);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(false);
		ISM->bAffectDistanceFieldLighting = false;
		TArray<FTransform> Init;
		Init.Init(FTransform(FVector(0.f, 0.f, -50000.f)), Count);
		ISM->AddInstances(Init, false, true, false);
		return ISM;
	};

	const int32 DustCount = 880, FlareCount = 144; // P11: 128 -> 384 so every car can carry a continuous wheel dust trail
	// P19: 384 -> 512 -> 640 so the denser roostertail plume + gravel impact puffs never starve each other
	// soft radial sprite: lower opacity + smaller footprint than the old opaque-looking spheres
	// P11: brighter, denser warm dust so the wheel trail reads against sun-lit sand (was 0.30 opacity, too faint).
	DustPuffMID = MakeMID(FLinearColor(0.92f, 0.84f, 0.72f), 0.95f);
	DustPuffISM = MakePoolISM(TEXT("DustPuffISM"), DustPuffMID, DustCount);
	FlarePuffISM = MakePoolISM(TEXT("FlarePuffISM"), MakeMID(FLinearColor(0.80f, 0.62f, 0.42f), 0.34f), FlareCount);
	DustPool.SetNum(DustCount); FlarePool.SetNum(FlareCount);
	DustPoolTransforms.SetNum(DustCount); FlarePoolTransforms.SetNum(FlareCount);
	for (int32 I = 0; I < DustCount; ++I) DustPoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	for (int32 I = 0; I < FlareCount; ++I) FlarePoolTransforms[I] = FTransform(FVector(0.f, 0.f, -50000.f));
	// P19: gravel-chunk pools (4 tumbling scanned-stone ISMs) + sand-grain streak pool (FuelWorldWheelSpray.cpp)
	BuildWheelSprayPools();
}

void AFuelWorld::UpdateParticles(float Dt)
{
	APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0);
	FVector CamPos = LastCamPos;
	if (PCM) CamPos = PCM->GetCameraLocation();
	else if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) CamPos = Pawn->GetActorLocation() + FVector(0.f, 0.f, 400.f);
	LastCamPos = CamPos;
	// P14 starfield: hand the post-process blendable the live camera basis so each pixel can rebuild its world-space
	// view ray (the material multiplies NDC by TanH/TanV and adds it to CamFwd along CamRight/CamUp).
	// P27: the M_FuelCelestial blendable (sun/moon discs + facing-sun vignette) consumes the same basis.
	if (StarMID || CelestialMID)
	{
		FRotator CamRot = FRotator::ZeroRotator;
		float FovDeg = 75.f; // PlayerCameraManager FOV is the horizontal field of view
		if (PCM) { CamRot = PCM->GetCameraRotation(); FovDeg = PCM->GetFOVAngle(); }
		float Aspect = 16.f / 9.f;
		if (GEngine && GEngine->GameViewport)
		{
			FVector2D VpSz(0.f, 0.f);
			GEngine->GameViewport->GetViewportSize(VpSz);
			if (VpSz.Y > 1.f) Aspect = static_cast<float>(VpSz.X / VpSz.Y);
		}
		const FRotationMatrix RM(CamRot);
		const FVector FwdAxis = RM.GetUnitAxis(EAxis::X), RightAxis = RM.GetUnitAxis(EAxis::Y), UpAxis = RM.GetUnitAxis(EAxis::Z);
		const float TanH = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDeg, 30.f, 140.f) * 0.5f));
		const float TanV = TanH / FMath::Max(Aspect, 0.3f);
		const FLinearColor FwdC(FwdAxis.X, FwdAxis.Y, FwdAxis.Z, 0.f), RightC(RightAxis.X, RightAxis.Y, RightAxis.Z, 0.f), UpC(UpAxis.X, UpAxis.Y, UpAxis.Z, 0.f);
		if (StarMID)
		{
			StarMID->SetVectorParameterValue(TEXT("CamFwd"), FwdC);
			StarMID->SetVectorParameterValue(TEXT("CamRight"), RightC);
			StarMID->SetVectorParameterValue(TEXT("CamUp"), UpC);
			StarMID->SetScalarParameterValue(TEXT("TanH"), TanH);
			StarMID->SetScalarParameterValue(TEXT("TanV"), TanV);
		}
		if (CelestialMID)
		{
			CelestialMID->SetVectorParameterValue(TEXT("CamFwd"), FwdC);
			CelestialMID->SetVectorParameterValue(TEXT("CamRight"), RightC);
			CelestialMID->SetVectorParameterValue(TEXT("CamUp"), UpC);
			CelestialMID->SetScalarParameterValue(TEXT("TanH"), TanH);
			CelestialMID->SetScalarParameterValue(TEXT("TanV"), TanV);
			// P27 facing-sun vignette: ramps up as the view axis turns toward the sun while it is above the horizon
			const float Facing = FMath::Clamp(FVector::DotProduct(FwdAxis, SunDir), 0.f, 1.f);
			const float SunUp = FMath::Clamp(SunElevationDeg / 5.f, 0.f, 1.f);
			const float WxVig = (TargetWeather == EFuelWeather::Clear) ? 1.f : 0.55f;
			const float SunVig = FMath::SmoothStep(0.58f, 0.94f, Facing) * SunUp * WxVig;
			CelestialMID->SetScalarParameterValue(TEXT("SunVignette"), SunVig);
		}
	}
	if (Dt <= 0.f) return;
	ParticleTime += Dt;
	const float T = ParticleTime;
	const FVector Wind(CurWindX, CurWindY, 0.f);

	auto Wrap = [&CamPos](FVector& P, const FVector& Half, const FVector& CenterOffset)
	{
		const FVector C = CamPos + CenterOffset;
		FVector O = P - C;
		if (O.X > Half.X) O.X -= Half.X * 2.f; else if (O.X < -Half.X) O.X += Half.X * 2.f;
		if (O.Y > Half.Y) O.Y -= Half.Y * 2.f; else if (O.Y < -Half.Y) O.Y += Half.Y * 2.f;
		if (O.Z > Half.Z) O.Z -= Half.Z * 2.f; else if (O.Z < -Half.Z) O.Z += Half.Z * 2.f;
		P = C + O;
	};

	if (TargetWeather == EFuelWeather::Thunder && RainISM && RainParts.Num() == 650)
	{
		for (int32 I = 0; I < 650; ++I)
		{
			FParticle& P = RainParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-3800.f, 3800.f), FMath::FRandRange(-1600.f, 1800.f));
			P.Vel = FVector(Wind.X * 0.25f, Wind.Y * 0.25f, -FMath::Lerp(2700.f, 3900.f, P.Seed));
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3800.f, 3800.f, 1800.f), FVector(0.f, 0.f, 250.f));
			const FVector Dir = P.Vel.GetSafeNormal();
			const FQuat Rot = FRotationMatrix::MakeFromZ(Dir).ToQuat();
			RainTransforms[I] = FTransform(Rot, P.Pos, FVector(0.018f, 0.018f, 0.8f * P.Size));
		}
		RainISM->BatchUpdateInstancesTransforms(0, RainTransforms, true, true, true);
	}

	if (TargetWeather == EFuelWeather::Blizzard && SnowISM && SnowParts.Num() == 520)
	{
		for (int32 I = 0; I < 520; ++I)
		{
			FParticle& P = SnowParts[I];
			if (P.Pos.Z < -40000.f) P.Pos = CamPos + FVector(FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-3000.f, 3000.f), FMath::FRandRange(-1400.f, 1600.f));
			const float S = FMath::Sin(T * 1.7f + P.Phase);
			const float C = FMath::Cos(T * 1.3f + P.Phase * 1.3f);
			P.Vel = FVector(CurWindX * 0.42f + S * 55.f, CurWindY * 0.42f + C * 55.f, -FMath::Lerp(230.f, 420.f, P.Seed));
			P.Pos += P.Vel * Dt;
			Wrap(P.Pos, FVector(3000.f, 3000.f, 1550.f), FVector(0.f, 0.f, 200.f));
			const float Sc = P.Size * (0.8f + 0.3f * S);
			SnowTransforms[I] = FTransform(FRotator(0.f, T * 40.f + P.Phase * 57.f, 0.f), P.Pos, FVector(Sc, Sc, Sc));
		}
		SnowISM->BatchUpdateInstancesTransforms(0, SnowTransforms, true, true, true);
	}

	// Sandstorm weather visuals are driven by UFuelSandstormComponent (blowing sand streaks, veils, flying stones,
	// roaming tornado funnels and dynamic surface drifts), integrated in Tick.
}

void AFuelWorld::SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (DustPool.Num() == 0) return;
	FPuff& P = DustPool[DustCursor % DustPool.Num()];
	DustCursor = (DustCursor + 1) % DustPool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

void AFuelWorld::SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm)
{
	if (FlarePool.Num() == 0) return;
	FPuff& P = FlarePool[FlareCursor % FlarePool.Num()];
	FlareCursor = (FlareCursor + 1) % FlarePool.Num();
	P.Pos = Pos; P.Vel = Vel; P.Age = 0.f; P.Life = Life; P.StartSize = StartSizeCm; P.EndSize = EndSizeCm; P.bActive = true;
}

void AFuelWorld::SpawnBurst(const FVector& Pos, int32 Count, float Scale)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const float Ang = FMath::FRandRange(0.f, 2.f * PI);
		const float Spd = FMath::FRandRange(180.f, 620.f) * Scale;
		const FVector V(FMath::Cos(Ang) * Spd, FMath::Sin(Ang) * Spd, FMath::FRandRange(260.f, 700.f) * Scale);
		SpawnFlarePuff(Pos + FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), 60.f), V, FMath::FRandRange(0.8f, 1.5f), 16.f * Scale, 46.f * Scale);
	}
}

void AFuelWorld::UpdatePuffPool(TArray<FPuff>& Pool, UInstancedStaticMeshComponent* ISM, float Dt)
{
	if (!ISM || Pool.Num() == 0) return;
	TArray<FTransform>& Xf = (&Pool == &DustPool) ? DustPoolTransforms : FlarePoolTransforms;
	for (int32 I = 0; I < Pool.Num(); ++I)
	{
		FPuff& P = Pool[I];
		if (!P.bActive)
		{
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			P.bActive = false;
			Xf[I] = FTransform(FVector(0.f, 0.f, -50000.f));
			continue;
		}
		P.Pos += P.Vel * Dt;
		P.Vel *= FMath::Exp(-1.15f * Dt);
		// P26 ("无风的情况下不要扬太高"): thermal lift follows the wind — calm air barely lifts the plume (10 cm/s²
		// vs 70), and with no wind the upward speed is capped while the puff still lingers low over the ground.
		const float WindK = FMath::Clamp(FMath::Sqrt(CurWindX * CurWindX + CurWindY * CurWindY) / 900.f, 0.f, 1.f);
		P.Vel.Z += (8.f + 62.f * WindK) * Dt;
		if (WindK < 0.30f) P.Vel.Z = FMath::Min(P.Vel.Z, FMath::Lerp(50.f, 230.f, WindK / 0.30f));
		const float T = P.Age / P.Life;
		float Size = FMath::Lerp(P.StartSize, P.EndSize, FMath::Sqrt(T)) * 0.78f;
		// P0: near-camera fade - a puff that drifts inside the lens shrinks away instead of blanketing the screen.
		// P11: the chase camera rides inside the wheel-dust plume, so dust only fades within ~3 m of the lens.
		const bool bDustPool = (&Pool == &DustPool);
		const float FadeStart = bDustPool ? 300.f : 750.f;
		const float FadeEnd = bDustPool ? 70.f : 180.f;
		const float CamDist = FVector::Dist(P.Pos, LastCamPos);
		if (CamDist < FadeStart) Size *= FMath::Clamp((CamDist - FadeEnd) / (FadeStart - FadeEnd), 0.f, 1.f);
		const float Fade = (T > 0.72f) ? FMath::Max(0.02f, 1.f - (T - 0.72f) / 0.28f) : 1.f;
		const float S = (Size / 100.f) * Fade;
		Xf[I] = FTransform(FQuat::Identity, P.Pos, FVector(S, S, S * 0.82f));
	}
	ISM->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}

void AFuelWorld::UpdateWheelDustTrails(float Dt)
{
	if (Dt <= 0.f || DustPool.Num() == 0 || !GetWorld()) return;
	// Sinai surface response SS1..SS10: coastal, dunes, canyon, coral coast, wadi, salt pan, mountain, maze, gravel, city.
	static const float SurfInten[10] = { 0.85f, 1.00f, 0.75f, 0.85f, 0.55f, 0.60f, 0.80f, 1.00f, 0.85f, 0.25f };
	static const float SurfSize[10] = { 0.95f, 1.15f, 0.85f, 0.95f, 0.70f, 0.80f, 0.85f, 1.15f, 0.90f, 0.60f };
	// P19 roostertail: one emitter entry per car carries all three layer rates (soft dust plume / gravel / sand grains).
	struct FTrailVeh { AFuelVehicle* V; float Rate; float GritRate; float GrainRate; float Inten; float Size; };
	TArray<FTrailVeh, TInlineAllocator<12>> Trail;
	float TotalRate = 0.f, TotalGrit = 0.f, TotalGrain = 0.f;
	for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
	{
		AFuelVehicle* V = *It;
		if (!V) continue;
		const float Spd = V->GetVelocityM().Size(); // m/s
		if (Spd < 3.f) continue;                    // < ~11 km/h: no rooster tail
		if (!V->IsWheelGrounded(2) && !V->IsWheelGrounded(3)) continue; // rear axle airborne
		// keep the pool for cars near the camera (far AI cars must not eat the 384 slots)
		if (FVector::DistSquared(V->GetActorLocation(), LastCamPos) > FMath::Square(65000.f)) continue;
		int32 Sg = 0; float Dcm = 0.f;
		const FVector C0 = V->GetWheelContactWorld(V->IsWheelGrounded(2) ? 2 : 3);
		FFuelTerrain::SinaiNearest(C0.X, C0.Y, Sg, Dcm);
		const bool bSinai = FFuelTerrain::IsSinaiX(C0.X);
		Sg = FMath::Clamp(Sg, 0, 9);
		const float Inten = bSinai ? SurfInten[Sg] : 0.80f;
		const float SizeK = bSinai ? SurfSize[Sg] : 0.95f;
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);        // 0 .. ~94 km/h
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f); // lateral slide (m/s)
		// digging force: throttle (+ boost) is what actually rips the surface up (launch / corner exit), coasting is calmer
		const float PowF = FMath::Clamp(FMath::Max(V->ThrottleSmoothed, 0.f) + (V->IsBoostingNow() ? 0.35f : 0.f), 0.f, 1.3f);
		const float CarK = (V->IsAIDriven() ? 0.7f : 1.f) * Inten;
		// open-source style particle emission budget: f(speed, drift, throttle, surface); AI cars kick up a little less
		// P19 pass 2: plume / gravel / grain budgets raised so the roostertail reads at chase-cam distance
		const float Rate = (48.f + 92.f * SpeedF + 82.f * SlipF + 56.f * PowF) * CarK;
		const float GritRate = (9.f + 38.f * SpeedF + 22.f * SlipF + 26.f * PowF) * CarK;
		const float GrainRate = (110.f + 540.f * SpeedF + 175.f * SlipF + 195.f * PowF) * CarK;
		Trail.Add({ V, Rate, GritRate, GrainRate, Inten, SizeK });
		TotalRate += Rate; TotalGrit += GritRate; TotalGrain += GrainRate;
	}
	// QA diag (`FR_DUST_LOG=1`): how many cars emit, emission budget and live puffs.
	{
		static float DustLogAcc = 0.f;
		if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_DUST_LOG")).IsEmpty())
		{
			DustLogAcc += Dt;
			if (DustLogAcc >= 0.5f)
			{
				int32 NearCnt = 0, Active = 0; float MinAge = 1e9f; FVector YP = FVector::ZeroVector; float YSz = 0.f, YD = 0.f;
				for (const FPuff& P : DustPool) if (P.bActive) { ++Active; const float D = FVector::Dist(P.Pos, LastCamPos); if (D < 1500.f) ++NearCnt; if (P.Age < MinAge) { MinAge = P.Age; YP = P.Pos; YSz = P.StartSize; YD = D; } }
				int32 GritActive = 0, GrainActive = 0;
				for (const TArray<FSprayGrit>& GP : GritPools) for (const FSprayGrit& G : GP) if (G.bActive) ++GritActive;
				for (const FSprayGrain& S : GrainPool) if (S.bActive) ++GrainActive;
				int32 GritSlots = 0;
				for (const TArray<FSprayGrit>& GP : GritPools) GritSlots += GP.Num();
				UE_LOG(LogTemp, Display, TEXT("[FR-DUST] trail=%d active=%d near15m=%d young age=%.2f startSz=%.0f camDist=%.0f | grit=%d/%d grain=%d/%d rates=%.0f/%.0f/%.0f"),
					Trail.Num(), Active, NearCnt, MinAge, YSz, YD, GritActive, GritSlots, GrainActive, GrainPool.Num(), TotalRate, TotalGrit, TotalGrain);
				DustLogAcc = 0.f;
			}
		}
	}
	if (Trail.Num() == 0 || TotalRate <= 0.f) { WheelDustAccum = 0.f; WheelGritAccum = 0.f; WheelGrainAccum = 0.f; return; }

	// weighted emitter pick across the nearby cars (Layer: 0 = dust plume, 1 = gravel, 2 = sand grains)
	auto PickTrail = [&Trail](int32 Layer) -> const FTrailVeh&
	{
		float Total = 0.f;
		for (int32 I = 0; I < Trail.Num(); ++I) Total += (Layer == 0) ? Trail[I].Rate : (Layer == 1) ? Trail[I].GritRate : Trail[I].GrainRate;
		float Pick = FMath::FRand() * Total;
		for (int32 I = 0; I < Trail.Num(); ++I)
		{
			Pick -= (Layer == 0) ? Trail[I].Rate : (Layer == 1) ? Trail[I].GritRate : Trail[I].GrainRate;
			if (Pick <= 0.f) return Trail[I];
		}
		return Trail.Last();
	};
	// alternate rear wheels; fall back to the other side / last contact if one wheel is light
	auto PickWheel = [](AFuelVehicle* V, int32& Counter) -> int32
	{
		int32 Wheel = 2 + (Counter++ & 1);
		if (!V->IsWheelGrounded(Wheel)) Wheel = (Wheel == 2) ? 3 : 2;
		if (!V->IsWheelGrounded(Wheel)) Wheel = V->IsWheelGrounded(2) ? 2 : 3;
		return Wheel;
	};

	// ---- layer 1: soft dust plume ----
	// P27: vehicle-only quality tier scales the whole wheel-FX emission budget (LOW 0.5x .. ULTRA 1.25x)
	const float VehFx = FFuelGraphics::GetVehicleFxScale();
	WheelDustAccum = FMath::Min(WheelDustAccum + TotalRate * Dt * VehFx, 12.f * VehFx); // cap the burst after a long frame hitch
	while (WheelDustAccum >= 1.f)
	{
		WheelDustAccum -= 1.f;
		const FTrailVeh& E = PickTrail(0);
		AFuelVehicle* V = E.V;
		const float Spd = V->GetVelocityM().Size();
		const float SpeedF = FMath::Clamp(Spd / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		const int32 Wheel = PickWheel(V, WheelDustWheel);
		const FVector C = V->GetWheelContactWorld(Wheel);
		const FVector Vcm = V->GetVelocityM() * 100.f;
		const FVector FwdCm = V->GetForward2D() * 100.f;
		const FVector Right2D = V->GetRight2D();
		const float LatV = FVector::DotProduct(Vcm, Right2D); // cm/s sideways -> rooster-tail side spray
		const float SizeM = E.Size * (0.85f + 0.35f * SpeedF + 0.25f * SlipF);
		const float StartSz = FMath::FRandRange(92.f, 150.f) * SizeM;
		// P28: the P27 puffs ballooned to 5.8x while living 2.1 s, so the trail thinned into separated blobs seen from
		// behind. Tighter growth (2.6-3.8x) + shorter life (0.95-1.65 s) + calmer upward kick keeps a continuous,
		// low roostertail that hugs the ground under the chase camera.
		const float EndSz = StartSz * FMath::FRandRange(2.6f, 3.8f);
		const float Life = FMath::Lerp(0.95f, 1.65f, SpeedF) * FMath::FRandRange(0.85f, 1.2f);
		const FVector Jit(FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(-24.f, 24.f), 0.f);
		// P19 pass 2: the puff is a depth-tested sphere — if its centre sits lower than its radius the sand slices it into a
		// hard-edged ellipse. Spawn it a full radius above the contact point (displayed radius = 0.78 * StartSz * 0.5).
		const float Lift = StartSz * 0.39f * FMath::FRandRange(0.92f, 1.10f);
		// P19 roostertail: more of the plume is thrown backwards + upwards off the tread, not left flat on the ground
		const float SideFan = FMath::FRandRange(-1.f, 1.f) * (55.f + 70.f * SlipF);
		const FVector PuffVel = Vcm * FMath::FRandRange(0.09f, 0.21f)
			- FwdCm * FMath::FRandRange(100.f, 260.f) * (0.6f + 0.5f * SpeedF)
			+ Right2D * (LatV * 0.35f + SideFan)
			+ FVector(FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(-70.f, 70.f), FMath::FRandRange(180.f, 420.f) * (0.8f + 0.4f * SpeedF + 0.3f * SlipF))
			+ FVector(CurWindX, CurWindY, 0.f) * 0.35f;
		SpawnDustPuff(C + Jit + FVector(0.f, 0.f, Lift), PuffVel, Life, StartSz, EndSz);
	}

	// ---- layer 2: ballistic gravel chunks (FuelWorldWheelSpray.cpp) ----
	WheelGritAccum = FMath::Min(WheelGritAccum + TotalGrit * Dt * VehFx, 8.f * VehFx);
	while (WheelGritAccum >= 1.f)
	{
		WheelGritAccum -= 1.f;
		const FTrailVeh& E = PickTrail(1);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		EmitWheelGrit(V, PickWheel(V, WheelGritWheel), E.Inten, E.Size, SpeedF, SlipF);
	}

	// ---- layer 3: motion-blurred sand grain streaks (FuelWorldWheelSpray.cpp) ----
	WheelGrainAccum = FMath::Min(WheelGrainAccum + TotalGrain * Dt * VehFx, 140.f * VehFx);
	while (WheelGrainAccum >= 1.f)
	{
		WheelGrainAccum -= 1.f;
		const FTrailVeh& E = PickTrail(2);
		AFuelVehicle* V = E.V;
		const float SpeedF = FMath::Clamp(V->GetVelocityM().Size() / 26.f, 0.f, 1.f);
		const float SlipF = FMath::Clamp(V->SlipAmount / 8.f, 0.f, 1.f);
		EmitWheelGrain(V, PickWheel(V, WheelGrainWheel), E.Inten, E.Size, SpeedF, SlipF);
	}
}

void AFuelWorld::SetFlarePositions(const TArray<FVector>& Positions)
{
	FlarePositions = Positions;
	bFlareActive = Positions.Num() > 0;
}

void AFuelWorld::SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible)
{
	const FVector CP = FFuelTracks::ControlPosCm(EventIdx, ControlIdx);
	// Checkpoint flare pylons belong to the Prime Ridge / circuit maps (own actor + colliders).
	if (PrimeMap) PrimeMap->UpdateCheckpointPylons(EventIdx, ControlIdx, bVisible);
	if (bVisible)
	{
		SetFlarePositions({ CP + FVector(0.f, 0.f, 40.f) });
	}
	else
	{
		SetFlarePositions({});
	}
}

void AFuelWorld::SetCachesVisible(bool bVisible)
{
	if (PrimeMap) PrimeMap->SetCachesVisible(bVisible);
}

void AFuelWorld::CollectCache(int32 Index)
{
	if (PrimeMap) PrimeMap->CollectCache(Index);
}

void AFuelWorld::SetCacheCollectedMask(int32 Mask)
{
	if (PrimeMap) PrimeMap->SetCacheCollectedMask(Mask);
}

void AFuelWorld::LogSandstormMetrics(const FString& Tag) const
{
	if (Sandstorm) Sandstorm->LogMetrics(*Tag);
}

FString AFuelWorld::GetSandstormDiag() const
{
	return Sandstorm ? Sandstorm->GetMetricsLine() : FString();
}
