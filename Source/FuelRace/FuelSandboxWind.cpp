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

void AFuelSandboxActor::InitWindField()
{
	WindField.Init(32);
	WindFieldAccum = 0.f;
}

void AFuelSandboxActor::StepWindField(float Dt)
{
	if (WindField.U.size() != static_cast<size_t>(WindField.N) * WindField.N) WindField.Init(32);
	const int32 N = WindField.N;
	const float T = SimTime;
	// Travelling gust packets: moving force dipoles injected along the storm wind, then advected + projected by the
	// Stam stable-fluids solver (incompressible eddies instead of standing sine waves).
	const float WX = bProduction ? FMath::Max(ProdWindCm.X, 500.f) : 2050.f;
	const float WY = bProduction ? ProdWindCm.Y : 520.f;
	for (int32 K = 0; K < 3; ++K)
	{
		const float Ph = T * (0.21f + 0.07f * K) + K * 2.1f;
		const int32 I = static_cast<int32>(N * 0.5f + N * 0.36f * FMath::Sin(Ph + 0.7f * K));
		const int32 J = static_cast<int32>(N * 0.5f + N * 0.36f * FMath::Cos(Ph * 0.83f + 1.3f * K));
		const float Sign = (K % 2 == 0) ? 1.f : -1.f;
		WindField.AddForce(I, J, Sign * (WX / 2000.f) * 2.6f * FMath::Cos(Ph * 1.7f), -Sign * (WY / 2000.f + 0.6f) * 2.6f * FMath::Sin(Ph * 1.3f), Dt);
	}
	WindField.Step(Dt, 0.00002f, 2.4f, 0.975f);
}

FVector2D AFuelSandboxActor::SampleWindField(const FVector& P) const
{
	if (WindField.U.empty()) return FVector2D::ZeroVector;
	// field frame follows the camera (wrapped), 30 m cells
	const float U = (P.X - LastCamLoc.X) / WindFieldSpan + 0.5f;
	const float V = (P.Y - LastCamLoc.Y) / WindFieldSpan + 0.5f;
	if (U < 0.f || U > 1.f || V < 0.f || V > 1.f) return FVector2D::ZeroVector;
	float OutFu, OutFv;
	WindField.Sample(U, V, OutFu, OutFv);
	return FVector2D(FMath::Clamp(OutFu, -1.6f, 1.6f), FMath::Clamp(OutFv, -1.6f, 1.6f));
}

void AFuelSandboxActor::UpdateProdFluidBox()
{
	const FVector NewOrigin(TornadoXY.X - FNx * FCellCm * 0.5f, TornadoXY.Y - FNy * FCellCm * 0.5f, TornadoBaseZ - 220.f);
	if (!bFluidBoxInit || !NewOrigin.Equals(FluidOrigin, 0.25f))
	{
		FluidOrigin = NewOrigin;
		bFluidBoxInit = true;
	}
	if (VolumeBox && VolumeBox->GetStaticMesh())
	{
		const FVector Ext(FNx * FCellCm, FNy * FCellCm, FNz * FCellZCm);
		if (!VolumeBox->GetComponentLocation().Equals(FluidOrigin + Ext * 0.5f, 0.25f))
			VolumeBox->SetWorldLocation(FluidOrigin + Ext * 0.5f);
		if (VolumeMID)
		{
			VolumeMID->SetVectorParameterValue(TEXT("BoxMin"), FLinearColor(FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, 0.f));
			VolumeMID->SetVectorParameterValue(TEXT("BoxMax"), FLinearColor(FluidOrigin.X + Ext.X, FluidOrigin.Y + Ext.Y, FluidOrigin.Z + Ext.Z, 1.f));
		}
	}
}

void AFuelSandboxActor::RollSandTo(const FVector2D& NewCenter)
{
	const FVector2D CurCenter = SandOrigin + FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);
	const int32 SX = FMath::RoundToInt((NewCenter.X - CurCenter.X) / SandCellCm);
	const int32 SY = FMath::RoundToInt((NewCenter.Y - CurCenter.Y) / SandCellCm);
	const int32 N = SandN;
	if (SX != 0 || SY != 0)
	{
		if (FMath::Abs(SX) >= N || FMath::Abs(SY) >= N)
		{
			SandH.Init(0.f, N * N); SandRoad.Init(0.f, N * N); SandLee.Init(1.f, N * N);
			SandQx.Init(0.f, N * N); SandQy.Init(0.f, N * N); SandDirX.Init(0.f, N * N); SandDirY.Init(0.f, N * N);
		}
		else
		{
			auto Roll = [N, SX, SY](TArray<float>& Arr, float Fill)
			{
				TArray<float> NewA; NewA.SetNumUninitialized(N * N);
				for (int32 J = 0; J < N; ++J)
				{
					for (int32 I = 0; I < N; ++I)
					{
						const int32 OI = I + SX, OJ = J + SY;
						NewA[J * N + I] = (OI >= 0 && OI < N && OJ >= 0 && OJ < N) ? Arr[OJ * N + OI] : Fill;
					}
				}
				Arr = MoveTemp(NewA);
			};
			Roll(SandH, 0.f); Roll(SandRoad, 0.f); Roll(SandLee, 1.f);
			Roll(SandQx, 0.f); Roll(SandQy, 0.f); Roll(SandDirX, 0.f); Roll(SandDirY, 0.f);
		}
	}
	SandOrigin = NewCenter - FVector2D(SandSpanCm * 0.5f, SandSpanCm * 0.5f);
	ProdPatchCenter = NewCenter;

	// Recompute display mesh world coordinates + cached ground height / road mask for the new footprint.
	const int32 VN = DispVertsPerSide;
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			const float FX = static_cast<float>(I) / DispN, FY = static_cast<float>(J) / DispN;
			const float WX = SandOrigin.X + FX * SandSpanCm;
			const float WY = SandOrigin.Y + FY * SandSpanCm;
			float Road = 0.f;
			DispBaseZ[Idx] = SurfaceBaseZ(WX, WY, &Road);
			DispRoad[Idx] = Road;
			DispVerts[Idx].X = WX;
			DispVerts[Idx].Y = WY;
			DispUVs[Idx] = FVector2D(WX / 4600.f, WY / 4600.f);
		}
	}
}

void AFuelSandboxActor::InitAmbientStorm()
{
	AmbRng.Initialize(4471);
	Streaks.SetNum(StreakCount);
	Stones.SetNum(StoneCount);
	StreakXfs.Init(FTransform::Identity, StreakCount);
	StoneXfs.Init(FTransform::Identity, StoneCount);
	const FVector Cam = LastCamLoc;
	const FVector R = LastCamRight;
	FVector F = FVector::CrossProduct(R, FVector::UpVector).GetSafeNormal();
	if (F.IsNearlyZero()) F = FVector::ForwardVector;

	auto RandomPoint = [this, Cam, F, R](float HalfBox, float MinH, float MaxH, float HeightPow) -> FVector
	{
		const float U = AmbRng.FRandRange(-HalfBox, HalfBox);
		const float V = AmbRng.FRandRange(-HalfBox, HalfBox);
		const float PX = Cam.X + F.X * U + R.X * V;
		const float PY = Cam.Y + F.Y * U + R.Y * V;
		const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
		const float H = FMath::Lerp(MinH, MaxH, FMath::Pow(AmbRng.FRand(), HeightPow));
		return FVector(PX, PY, G + H);
	};

	// Blowing sand streaks: wrapped inside a camera-anchored 72 m box and advected by the storm wind field.
	for (int32 I = 0; I < StreakCount; ++I)
	{
		FStreak& S = Streaks[I];
		S.Seed = AmbRng.FRand();
		// P14 (user: 风沙在屏幕上的效果不能是白色条带): shorter, thinner, lower-flying grains born in the saltation layer
		S.Len = AmbRng.FRandRange(55.f, 210.f) * (0.75f + 0.5f * S.Seed);
		S.Wid = AmbRng.FRandRange(3.5f, 11.f) * (0.6f + 0.6f * S.Seed);
		S.ZBias = FMath::Lerp(12.f, 240.f, FMath::Pow(S.Seed, 2.0f));
		S.Pos = RandomPoint(3400.f, 12.f, 240.f, 2.0f);
	}
	// Flying stones: gravel chunks scattered in the same camera box, low to the ground.
	for (int32 I = 0; I < StoneCount; ++I)
	{
		FStone& S = Stones[I];
		S.Seed = AmbRng.FRand();
		S.Radius = FMath::Lerp(2.6f, 14.f, FMath::Pow(S.Seed, 2.2f));
		const float MaxH = S.Seed > 0.88f ? 340.f : 200.f;
		S.Pos = RandomPoint(2400.f, S.Radius + 2.f, MaxH, 2.2f);
		S.Vel = BaseWindAt(S.Pos) * (0.4f + 0.5f * AmbRng.FRand());
		S.AngAxis = FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-0.6f, 0.6f)).GetSafeNormal();
		if (S.AngAxis.IsNearlyZero()) S.AngAxis = FVector::UpVector;
		S.AngSpeed = AmbRng.FRandRange(3.f, 12.f);
		S.Rot = FQuat(FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f)).GetSafeNormal(), AmbRng.FRandRange(0.f, 6.28f));
	}

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// P2: real rock-chunk mesh for flying stones (falls back to a squashed engine sphere if unavailable)
	UStaticMesh* RockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Rock_01.SM_Rock_01"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RockMesh) RockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/FuelRace/Meshes/SM_Rock_02.SM_Rock_02"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UStaticMesh* StoneMesh = RockMesh ? RockMesh : Sphere;
	StoneMeshRadius = 50.f;
	if (RockMesh)
	{
		const float BR = static_cast<float>(RockMesh->GetBounds().SphereRadius);
		StoneMeshRadius = FMath::Clamp(BR > 1.f ? BR : 50.f, 5.f, 400.f);
	}
	UMaterialInterface* PuffMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandTwister.M_SandTwister"));
	UMaterialInterface* GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	const bool bDebug = FParse::Param(FCommandLine::Get(), TEXT("SbDebugTwister"));
	UMaterialInterface* Basic = bDebug ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")) : nullptr;

	auto MakeISM = [this](const TCHAR* Name, UStaticMesh* Mesh, const TArray<FTransform>& Init, bool bShadow) -> UInstancedStaticMeshComponent*
	{
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
		AddInstanceComponent(ISM);
		ISM->SetupAttachment(RootComponent);
		ISM->RegisterComponent();
		ISM->SetStaticMesh(Mesh);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetGenerateOverlapEvents(false);
		ISM->SetCastShadow(bShadow);
		ISM->SetReceivesDecals(false);
		ISM->bAffectDistanceFieldLighting = false;
		ISM->AddInstances(Init, false, true, false);
		ISM->UpdateBounds();
		ISM->SetBoundsScale(1500.f); // camera-wrapped instances: keep the batch out of distance culling
		return ISM;
	};
	if (Plane)
	{
		StreakISM = MakeISM(TEXT("AmbientStreakISM"), Plane, StreakXfs, false);
		if (PuffMaster)
		{
			StreakMID = UMaterialInstanceDynamic::Create(PuffMaster, this);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_TwisterPuff.T_TwisterPuff"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StreakMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			// P14: earthy dust tone instead of glowing cream-white -> reads as wind-blown sand grains, not white strips
			StreakMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.40f, 0.27f, 0.155f, 1.f));
			StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.20f);
			StreakMID->SetScalarParameterValue(TEXT("Gain"), 0.85f);
			StreakISM->SetMaterial(0, StreakMID);
		}
		if (Basic) StreakISM->SetMaterial(0, Basic);
	}
	if (StoneMesh)
	{
		StoneISM = MakeISM(TEXT("AmbientStoneISM"), StoneMesh, StoneXfs, true);
		if (GroundMaster)
		{
			StoneMID = UMaterialInstanceDynamic::Create(GroundMaster, this);
			if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble.T_PH_Rubble"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("Tex"), Tex);
			if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble_N.T_PH_Rubble_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
			if (UTexture* Rgh = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_Rubble_R.T_PH_Rubble_R"), nullptr, LOAD_NoWarn | LOAD_Quiet))
				StoneMID->SetTextureParameterValue(TEXT("RoughTex"), Rgh);
			StoneMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.95f, 0.80f, 0.62f, 1.f));
			StoneMID->SetScalarParameterValue(TEXT("UVScale"), 2.2f);
			StoneISM->SetMaterial(0, StoneMID);
		}
		if (Basic) StoneISM->SetMaterial(0, Basic);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] ambient storm streaks=%d stones=%d streakISM=%d stoneISM=%d"),
		Streaks.Num(), Stones.Num(), StreakISM ? 1 : 0, StoneISM ? 1 : 0);
}

void AFuelSandboxActor::StepAmbientStorm(float Dt, bool bUpload)
{
	if (Streaks.Num() != StreakCount || Stones.Num() != StoneCount) return;
	const FVector Cam = LastCamLoc;
	const FVector R = LastCamRight;
	const FVector F = FVector::CrossProduct(R, FVector::UpVector).GetSafeNormal();
	if (F.IsNearlyZero()) return;
	const float Half = 3600.f;
	const float WrapSpan = Half * 2.f;
	const float T = SimTime;

	// ---- blowing sand streaks ----
	for (int32 I = 0; I < StreakCount; ++I)
	{
		FStreak& S = Streaks[I];
		const FVector V = ParticleWindAt(S.Pos);
		S.Pos += V * Dt * (0.75f + 0.45f * S.Seed);
		if (StreakISM)
		{
			FVector Local = S.Pos - Cam;
			float U = FVector::DotProduct(Local, F);
			float W = FVector::DotProduct(Local, R);
			bool bWrapped = false;
			if (U > Half) { U -= WrapSpan; bWrapped = true; } else if (U < -Half) { U += WrapSpan; bWrapped = true; }
			if (W > Half) { W -= WrapSpan; bWrapped = true; } else if (W < -Half) { W += WrapSpan; bWrapped = true; }
			if (bWrapped)
			{
				const float PX = Cam.X + F.X * U + R.X * W;
				const float PY = Cam.Y + F.Y * U + R.Y * W;
				const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
				S.Pos = FVector(PX, PY, G + S.ZBias);
			}
			else
			{
				// Saltation hop + keep streaks inside the dust layer above the terrain.
				const float G = FFuelTerrain::SinaiMeshHeightCm(S.Pos.X, S.Pos.Y);
				const float Hover = FMath::Sin(T * (2.2f + 2.4f * S.Seed) + S.Seed * 37.f) * 55.f;
				const float TargetZ = G + S.ZBias + Hover;
				S.Pos.Z += (TargetZ - S.Pos.Z) * FMath::Min(1.f, Dt * 3.5f);
			}
		}
		// Build the camera-facing velocity-aligned quad.
		const FVector Vn = V.SizeSquared() > 100.f ? V : F * 1200.f;
		const FVector ToCam = (Cam - S.Pos).GetSafeNormal();
		FVector Long = Vn - ToCam * FVector::DotProduct(Vn, ToCam);
		if (!Long.Normalize()) Long = F;
		const FVector Short = FVector::CrossProduct(ToCam, Long).GetSafeNormal();
		const FMatrix M(FPlane(Long, 0.f), FPlane(Short, 0.f), FPlane(ToCam, 0.f), FPlane(S.Pos, 1.f));
		FTransform Xf(M);
		// P14: fade streaks out as they reach the lens (they used to fill the screen as wide white bands)
		const float CamDist = FVector::Dist(S.Pos, Cam);
		const float NearFade = FMath::Clamp((CamDist - 90.f) / 450.f, 0.f, 1.f) * FMath::Clamp((CamDist - 90.f) / 450.f, 0.f, 1.f);
		Xf.SetScale3D(FVector(S.Len / 100.f * NearFade, S.Wid / 100.f * NearFade, 1.f));
		StreakXfs[I] = Xf;
	}

	// ---- flying stones: ballistic + aerodynamic drag + vortex pickup + bounce ----
	for (int32 I = 0; I < StoneCount; ++I)
	{
		FStone& S = Stones[I];
		FVector Local = S.Pos - Cam;
		float U = FVector::DotProduct(Local, F);
		float W = FVector::DotProduct(Local, R);
		bool bRespawn = (U > 3000.f || U < -3000.f || W > 3000.f || W < -3000.f || Local.Z > 3200.f);
		if (bRespawn)
		{
			const float NU = AmbRng.FRandRange(-2200.f, 2600.f);
			const float NW = AmbRng.FRandRange(-2700.f, 2700.f);
			const float PX = Cam.X + F.X * NU + R.X * NW;
			const float PY = Cam.Y + F.Y * NU + R.Y * NW;
			const float G = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
			const float MaxH = AmbRng.FRand() > 0.88f ? 420.f : 190.f;
			S.Pos = FVector(PX, PY, G + S.Radius + FMath::Lerp(3.f, MaxH, FMath::Pow(AmbRng.FRand(), 2.2f)));
			S.Vel = ParticleWindAt(S.Pos) * (0.35f + 0.45f * AmbRng.FRand());
			S.Vel.Z += AmbRng.FRandRange(-80.f, 220.f);
			S.Rot = FQuat(FVector(AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f), AmbRng.FRandRange(-1.f, 1.f)).GetSafeNormal(), AmbRng.FRandRange(0.f, 6.28f));
			S.AngSpeed = AmbRng.FRandRange(3.f, 12.f);
		}
		else
		{
			const FVector WindP = ParticleWindAt(S.Pos);
			const float Drag = (0.42f + 0.55f * S.Seed);
			S.Vel += (WindP * 0.92f - S.Vel) * FMath::Min(1.f, Drag * Dt);
			S.Vel.Z -= 980.f * Dt * (0.72f + 0.30f * S.Seed);
			S.Vel.X += 320.f * FMath::Sin(S.Pos.Y * 0.011f + T * 2.9f + S.Seed * 23.f) * Dt;
			S.Vel.Y += 320.f * FMath::Cos(S.Pos.X * 0.009f + T * 2.3f + S.Seed * 19.f) * Dt;
			S.Pos += S.Vel * Dt;
			const float G = FFuelTerrain::SinaiMeshHeightCm(S.Pos.X, S.Pos.Y);
			if (S.Pos.Z < G + S.Radius)
			{
				S.Pos.Z = G + S.Radius;
				if (S.Vel.Z < 0.f) S.Vel.Z = -S.Vel.Z * 0.34f;
				if (FMath::Abs(S.Vel.Z) < 70.f) S.Vel.Z = 0.f;
				S.Vel.X *= (1.f - FMath::Min(1.f, Dt * 3.5f));
				S.Vel.Y *= (1.f - FMath::Min(1.f, Dt * 3.5f));
				S.AngSpeed *= (1.f - FMath::Min(1.f, Dt * 2.5f));
			}
			else
			{
				S.AngSpeed = FMath::Min(18.f, S.AngSpeed + 6.f * Dt);
			}
			S.Rot = FQuat(S.AngAxis, S.AngSpeed * Dt) * S.Rot;
			S.Rot.Normalize();
		}
		const float Sc = S.Radius / FMath::Max(StoneMeshRadius, 4.f);
		// irregular chunk proportions (never a perfect ball)
		const FVector Sq(0.72f + 0.5f * S.Seed, 0.62f + 0.42f * FMath::Frac(S.Seed * 7.31f), 0.66f + 0.46f * FMath::Frac(S.Seed * 3.17f));
		StoneXfs[I] = FTransform(S.Rot, S.Pos, Sq * Sc);
	}

	// P2 perf: particle instance matrix uploads alternate frames (streak/stone at half rate, veil at half rate) — same visuals, less CPU.
}

void AFuelSandboxActor::ApplyStormFade()
{
	const float F = bProduction ? ProdFade : 1.f;
	if (FunnelCoreMID) { FunnelCoreMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f * F); FunnelCoreMID->SetScalarParameterValue(TEXT("Gain"), 2.90f); }
	if (FunnelOuterMID) { FunnelOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.75f * F); FunnelOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.45f); }
	if (FunnelRopeInnerMID) { FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Opacity"), 1.0f * F); FunnelRopeInnerMID->SetScalarParameterValue(TEXT("Gain"), 2.60f); }
	if (FunnelRopeOuterMID) { FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Opacity"), 0.85f * F); FunnelRopeOuterMID->SetScalarParameterValue(TEXT("Gain"), 1.25f); }
	if (TwisterMID) TwisterMID->SetScalarParameterValue(TEXT("Opacity"), 0.36f * F);
	if (VeilMID) VeilMID->SetScalarParameterValue(TEXT("Opacity"), 0.32f * F);
	if (VolumeMID) VolumeMID->SetScalarParameterValue(TEXT("DensityScale"), 0.045f * F);
	if (StreakMID) StreakMID->SetScalarParameterValue(TEXT("Opacity"), 0.20f * F);
}

FVector AFuelSandboxActor::GetWindAccelAt(const FVector& PosCm) const
{
	const float Fade = bProduction ? ProdFade : 1.f;
	if (Fade <= 0.02f) return FVector::ZeroVector;
	FVector Out = FVector::ZeroVector;
	// 1) Ambient storm wind pressure (crosswind push + buffeting).
	const FVector Base = BaseWindAt(PosCm);
	Out += FVector(Base.X, Base.Y, 0.f) * (0.0010f * Fade); // ~2 m/s^2 in a 20 m/s storm wind
	Out.Y += 0.8f * Fade * FMath::Sin(SimTime * 0.9f + PosCm.X * 0.00002f);
	// 2) Tornado vortex: inward suction + tangential swirl + updraft lift.
	const float Dz = PosCm.Z - TornadoBaseZ;
	if (Dz > -400.f && Dz < TornadoHeightCm * 0.8f)
	{
		const float DX = PosCm.X - TornadoXY.X, DY = PosCm.Y - TornadoXY.Y;
		const float D = FMath::Sqrt(DX * DX + DY * DY) + 1.f;
		const float Reach = FMath::Max(5200.f, TornadoR0Cm * 2.6f);
		if (D < Reach)
		{
			const float Q = D / Reach;
			const float Prof = FMath::Square(1.f - Q);
			const float Rx = DX / D, Ry = DY / D;
			const float Suck = 11.0f * Prof * Fade;
			const float Swirl = 10.0f * Prof * Fade;
			Out.X += -Rx * Suck - Ry * Swirl;
			Out.Y += -Ry * Suck + Rx * Swirl;
			Out.Z += 1.3f * Prof * Fade * (1.f - 0.6f * FMath::Clamp(Dz / (TornadoHeightCm * 0.8f), 0.f, 1.f));
		}
	}
	if (Out.SizeSquared() > 144.f) Out = Out.GetSafeNormal() * 12.f;
	return Out;
}

FVector AFuelSandboxActor::BaseWindAt(const FVector& P) const
{
	const float T = SimTime;
	const float Gust = 0.72f + 0.28f * FMath::Sin(T * 1.9f) * FMath::Sin(T * 0.63f + 1.1f) + 0.10f * FMath::Sin(T * 5.1f);
	const float WX = bProduction ? FMath::Max(ProdWindCm.X, 500.f) : 2050.f;
	const float WY = bProduction ? ProdWindCm.Y : 520.f;
	// + Stam stable-fluids eddy field (travelling incompressible gusts)
	const FVector2D Wf = SampleWindField(P);
	return FVector(
		WX * Gust + 260.f * FMath::Sin(P.Y * 0.0016f + T * 1.3f) + Wf.X * WX * 0.80f,
		WY * Gust + 220.f * FMath::Sin(P.X * 0.0019f + T * 0.9f) + Wf.Y * WX * 0.80f,
		0.f);
}

FVector AFuelSandboxActor::ParticleWindAt(const FVector& P) const
{
	// Analytic twister flow (vortex + updraft + its own ambient 950/260) blended with the weather's storm wind.
	const FVector Tf = TwisterFlowAt(P);
	const FVector Base = BaseWindAt(P);
	return Tf + FVector(Base.X - 950.f, Base.Y - 260.f, 0.f);
}

void AFuelSandboxActor::StepWindAndFlux(float Dt)
{
	const int32 N = SandN;
	const float T = SimTime;
	// Gust envelope shared by all cells.
	const float Gust = 0.72f + 0.28f * FMath::Sin(T * 1.9f) * FMath::Sin(T * 0.63f + 1.1f) + 0.10f * FMath::Sin(T * 5.1f);
	const FVector2D Wind0 = bProduction ? FVector2D(FMath::Max(ProdWindCm.X, 500.f), ProdWindCm.Y) : FVector2D(2050.f, 520.f);
	const FVector2D BaseWind(Wind0.X * Gust + 180.f * FMath::Sin(T * 2.3f), Wind0.Y * Gust + 260.f * FMath::Sin(T * 1.3f + 0.7f));
	const float Cd = 0.0035f;
	const float UstarT = 30.f;
	const float Kq = 1.55e-3f;
	// P14: saltation vortex spin halved alongside the visible funnel (same TornadoSpinScale as TwisterFlowAt).
	const float Gamma = TornadoGamma * TornadoSpinScale, Rc = TornadoCoreCm;

	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const float WX = SandOrigin.X + I * SandCellCm;
			const float WY = SandOrigin.Y + J * SandCellCm;
			float UX = BaseWind.X + 320.f * FMath::Sin(WX * 0.0021f + WY * 0.0013f + T * 1.4f);
			float UY = BaseWind.Y + 260.f * FMath::Sin(WX * 0.0016f - WY * 0.0019f + T * 1.1f);
			const float DX = WX - TornadoXY.X, DY = WY - TornadoXY.Y;
			const float R = FMath::Sqrt(DX * DX + DY * DY) + 1.e-3f;
			// Burgers-Lamb tangential profile, strongest inside the core; gentle radial inflow ring around the funnel wall.
			const float Vt = Gamma * R / (R * R + Rc * Rc);
			UX += -DY / R * Vt;
			UY += DX / R * Vt;
			const float Inflow = 420.f * FMath::Exp(-FMath::Square((R - 2400.f) / 1700.f));
			UX += -DX / R * Inflow;
			UY += -DY / R * Inflow;

			const float Speed = FMath::Sqrt(UX * UX + UY * UY);
			const float Ustar = FMath::Sqrt(Cd) * Speed;
			const float Ex = FMath::Max(Ustar * Ustar - UstarT * UstarT, 0.f);
			const float Q = Kq * (Ustar / 100.f) * Ex; // saturated saltation flux magnitude (cm^2/s)
			const float InvS = Speed > 1.f ? 1.f / Speed : 0.f;
			SandQx[J * N + I] = Q * UX * InvS;
			SandQy[J * N + I] = Q * UY * InvS;
			SandDirX[J * N + I] = UX * InvS;
			SandDirY[J * N + I] = UY * InvS;
		}
	}

	// Lee-side shelter: if the bed rises steeply upwind within ~4 cells, the local flux is starved (Werner-type shadow zone).
	const float Travel = 4.f * SandCellCm;
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float WX = SandOrigin.X + I * SandCellCm, WY = SandOrigin.Y + J * SandCellCm;
			const float UX = SandDirX[Idx], UY = SandDirY[Idx];
			const float H0 = SandH[Idx];
			const float HUp = SampleSandH(WX - UX * Travel, WY - UY * Travel);
			const float Rise = H0 - HUp;
			const float Shelter = Rise > 5.f ? FMath::Clamp(1.f - (Rise - 5.f) / 14.f, 0.12f, 1.f) : 1.f;
			SandLee[Idx] = 1.f + (Shelter - 1.f) * FMath::Min(1.f, Dt * 6.f);
			SandQx[Idx] *= SandLee[Idx];
			SandQy[Idx] *= SandLee[Idx];
		}
	}
}

void AFuelSandboxActor::StepSand(float Dt)
{
	const int32 N = SandN;
	const float Inv2C = 1.f / (2.f * SandCellCm);
	const float Burn = 0.0035f; // turbulent diffusion smoothing

	// 1) Flux divergence + tornado source/sink + gentle lateral diffusion.
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float Road = SandRoad[Idx];
			const int32 IL = FMath::Max(I - 1, 0), IR = FMath::Min(I + 1, N - 1);
			const int32 JD = FMath::Max(J - 1, 0), JU = FMath::Min(J + 1, N - 1);
			const float Div = (SandQx[J * N + IR] - SandQx[J * N + IL] + SandQy[JU * N + I] - SandQy[JD * N + I]) * Inv2C;
			float D = -Div * Dt * (1.f - 0.94f * Road);
			// Mobile sand decays onto the road surface but is not allowed to pile up on driving lanes.
			if (Road > 0.5f) D = FMath::Min(D, 0.f);

			const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f);
			const float Eco = SandH[Idx];
			D += Burn * Dt * (SandH[J * N + IL] + SandH[J * N + IR] + SandH[JD * N + I] + SandH[JU * N + I] - 4.f * Eco) / (SandCellCm * SandCellCm) * 60.f;

			const float WX = SandOrigin.X + I * SandCellCm, WY = SandOrigin.Y + J * SandCellCm;
			const float R = FMath::Sqrt(FMath::Square(WX - TornadoXY.X) + FMath::Square(WY - TornadoXY.Y));
			if (R < 5200.f && Edge > 0.01f)
			{
				// Scour inside the core, deposition ring at the eyewall where the radial inflow stalls.
				const float Scour = FMath::Exp(-FMath::Square(R / 850.f));
				const float Ring = FMath::Exp(-FMath::Square((R - 2850.f) / 620.f));
				D += Edge * (1.f - 0.95f * Road) * (-4.0f * Scour + 0.9f * Ring) * Dt;
			}
			if (Road > 0.5f && Eco > 0.5f) D -= (Eco - 0.5f) * FMath::Min(1.f, Dt * 6.f);
			SandTmp[Idx] = SandH[Idx] + D;
		}
	}
	SandH = SandTmp;

	// 2) Angle-of-repose avalanching (Werner 1995 style): two Jacobi relaxation passes, tan(33 deg) * cell ~ 18.3 cm.
	const float Thr = 18.3f;
	const float Rate = 0.22f;
	for (int32 Pass = 0; Pass < 1; ++Pass)
	{
		SandTmp = SandH;
		for (int32 J = 1; J < N - 1; ++J)
		{
			for (int32 I = 1; I < N - 1; ++I)
			{
				const int32 Idx = J * N + I;
				const float Hc = SandH[Idx];
				float Delta = 0.f;
				const int32 Nb[4] = { Idx - 1, Idx + 1, Idx - N, Idx + N };
				for (int32 K = 0; K < 4; ++K)
				{
					const float Diff = Hc - SandH[Nb[K]];
					if (Diff > Thr) Delta -= Rate * (Diff - Thr);
				}
				SandTmp[Idx] = Hc + Delta;
			}
		}
		SandH = SandTmp;
	}

	// 3) Clamp + boundary fade.
	SandDepMean = 0.f; SandDepMax = -1e9f; SandScourMin = 1e9f;
	for (int32 J = 0; J < N; ++J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 Idx = J * N + I;
			const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f);
			float H = FMath::Clamp(SandH[Idx], -34.f, 32.f) * Edge;
			SandH[Idx] = H;
			SandDepMean += H; SandDepMax = FMath::Max(SandDepMax, H); SandScourMin = FMath::Min(SandScourMin, H);
		}
	}
	SandDepMean /= (N * N);
}
