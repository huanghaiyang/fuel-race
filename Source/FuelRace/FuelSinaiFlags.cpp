// Sinai desert rally map (Event 0) — every builder and runtime state that belongs to THIS map only.
// Extracted from FuelWorld.cpp so each map lives in its own file / actor. AFuelWorld keeps shared services
// (prop factory SpawnPropAt/ApplyPalette, scene collider registry, lighting, weather, sandstorm, particles).
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Async/ParallelFor.h"
#include "FuelSinaiInternal.h"


// =================================================================================================
// P2: Verlet cloth flags (Jakobsen 2001) + roadside pebble / desert-plant dressing
// =================================================================================================
void AFuelSinaiMap::BuildClothFlags(const TArray<FTransform>& PoleXf)
{
	if (!Host || PoleXf.Num() == 0) return;
	if (!ClothMesh)
	{
		ClothMesh = NewObject<UProceduralMeshComponent>(this, TEXT("ClothFlagMesh"));
		AddInstanceComponent(ClothMesh);
		ClothMesh->SetupAttachment(SceneRoot);
		ClothMesh->RegisterComponent();
		ClothMesh->SetMobility(EComponentMobility::Movable);
		ClothMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ClothMesh->SetCastShadow(true);
		ClothMesh->bUseAsyncCooking = false;
		ClothMesh->SetBoundsScale(6.f);
	}
	float PoleH = 430.f;
	if (UStaticMesh* PM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(TEXT("SM_Sinai_FlagPole"))))
	{
		const FBoxSphereBounds B = PM->GetBounds();
		const float H = static_cast<float>(B.BoxExtent.Z) * 2.f;
		if (H > 120.f && H < 2000.f) PoleH = H;
	}
	const int32 MaxFlags = FMath::Min(PoleXf.Num(), 96);
	const float W = 150.f, Hf = 92.f;
	const float SegW = W / ClothNX, SegH = Hf / ClothNY;
	ClothFlagCount = MaxFlags;
	const int32 Total = MaxFlags * ClothVertsPerFlag;
	ClothPos.SetNumZeroed(Total);
	ClothPrev.SetNumZeroed(Total);
	ClothPhase.SetNumZeroed(MaxFlags);
	ClothPinTop.SetNumZeroed(MaxFlags);
	ClothPoleXY.SetNumZeroed(MaxFlags);
	ClothWindDir.Init(FVector(0.848f, 0.530f, 0.f), MaxFlags);
	ClothSimTime = 0.f;
	ClothNormals.Init(FVector::UpVector, Total);
	ClothUVs.SetNumZeroed(Total);
	ClothColors.Init(FLinearColor::White, Total);
	ClothTangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), Total);
	TArray<int32> Tris;
	for (int32 F = 0; F < MaxFlags; ++F)
	{
		const FTransform& X = PoleXf[F];
		const FVector Base = X.GetLocation();
		ClothPoleXY[F] = FVector2D(Base.X, Base.Y);
		const FVector Top(Base.X, Base.Y, Base.Z + PoleH - 16.f);
		ClothPinTop[F] = Top;
		ClothPhase[F] = FMath::Frac(F * 0.6180339f) * 6.28f;
		// P3: start unfurled down a per-flag mean wind so the very first frames already carry travelling folds
		const float A0 = 0.9f + 0.35f * FMath::Sin(F * 1.71f);
		const FVector D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
		const FVector Side0(-D0.Y, D0.X, 0.f);
		ClothWindDir[F] = D0;
		for (int32 J = 0; J <= ClothNY; ++J)
		{
			for (int32 I = 0; I <= ClothNX; ++I)
			{
				const int32 K = F * ClothVertsPerFlag + J * (ClothNX + 1) + I;
				const float S = static_cast<float>(I) / ClothNX;
				ClothPos[K] = Top + D0 * (S * W * 0.94f) + Side0 * (FMath::Sin(S * 6.0f + F * 1.3f) * 5.0f * S) + FVector(0.f, 0.f, -J * SegH);
				ClothPrev[K] = ClothPos[K];
				ClothUVs[K] = FVector2D(S, static_cast<float>(J) / ClothNY);
			}
		}
		const int32 B0 = F * ClothVertsPerFlag;
		for (int32 J = 0; J < ClothNY; ++J)
		{
			for (int32 I = 0; I < ClothNX; ++I)
			{
				const int32 A = B0 + J * (ClothNX + 1) + I, B = A + 1, C = A + (ClothNX + 1), Dd = C + 1;
				Tris.Add(A); Tris.Add(C); Tris.Add(B); Tris.Add(B); Tris.Add(C); Tris.Add(Dd);
			}
		}
	}
	ClothMesh->CreateMeshSection_LinearColor(0, ClothPos, Tris, ClothNormals, ClothUVs, ClothColors, ClothTangents, false, false);
	if (UMaterialInterface* FlagMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FlagCloth.M_FlagCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FlagMat, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 0.97f, 0.93f, 1.f));
		ClothMesh->SetMaterial(0, MID);
		MapMIDs.Add(MID);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] M_FlagCloth missing — cloth flags use the default material"));
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-CLOTH] flags=%d grid=%dx%d poleH=%.0f (P3: aero-elastic, 6-iter bend/shear constraints)"), MaxFlags, ClothNX, ClothNY, PoleH);
}

void AFuelSinaiMap::UpdateClothFlags(float Dt)
{
	if (!ClothMesh || ClothFlagCount <= 0 || Dt <= 0.f) return;
	const float T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	ClothSimTime += Dt;
	FVector Wind = Host ? Host->GetWindVectorCm() : FVector::ZeroVector;
	Wind.Z = 0.f;
	float WSpd = Wind.Size();
	// ambient desert breeze with travelling gusts when no storm front is active
	const float Gust = 1.f + 0.35f * FMath::Sin(T * 0.63f) + 0.22f * FMath::Sin(T * 1.71f + 1.7f);
	const float BreezeAng = 0.9f + 0.22f * FMath::Sin(T * 0.13f);
	const FVector BreezeDir(FMath::Cos(BreezeAng), FMath::Sin(BreezeAng), 0.f);
	const FVector WindBase = WSpd > 80.f ? FVector(Wind.X, Wind.Y, 0.f) : BreezeDir * (430.f * Gust);
	WSpd = WindBase.Size();
	const float W = 150.f, Hf = 92.f;
	const float SegW = W / ClothNX, SegH = Hf / ClothNY;
	const float Diag = FMath::Sqrt(SegW * SegW + SegH * SegH);
	// P3 cloth: fixed ~1/120 s substeps (max 4) so the explicit integrator is stable at any frame rate
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.0085f), 1, 4);
	const float H = FMath::Min(Dt, 0.034f) / static_cast<float>(Sub);
	const float H2 = H * H;
	const float Damp = FMath::Clamp(1.f - 0.30f * H, 0.93f, 0.999f);
	// quadratic face-normal drag (0.5*rho*Cd folded in) + tangential skin friction; a 5 m/s gust gives ~550 cm/s^2.
	const float KA = 2.2e-3f;
	const float KT = 0.0045f;
	const float Gravity = 980.f;
	const float PoleR = 6.0f;
	const float AMax = 3200.f;
	const FVector Up(0.f, 0.f, 1.f);
	const int32 RowV = ClothNX + 1;

	for (int32 F = 0; F < ClothFlagCount; ++F)
	{
		const int32 B0 = F * ClothVertsPerFlag;
		const float Ph = ClothPhase[F];
		const FVector PinTop = ClothPinTop[F];
		const FVector2D Pole = ClothPoleXY[F];
		// smoothed per-flag mean wind direction: flags swing toward a shift in wind instead of snapping
		ClothWindDir[F] = FMath::Lerp(ClothWindDir[F], WindBase.GetSafeNormal(), FMath::Clamp(Dt * 1.8f, 0.f, 1.f)).GetSafeNormal();
		const float PoleZLo = PinTop.Z - Hf - 8.f, PoleZHi = PinTop.Z + 8.f;

		for (int32 S = 0; S < Sub; ++S)
		{
			const float Ts = T - Dt + (S + 1) * H;
			// NOTE: AccBuf is indexed per-flag (0..ClothVertsPerFlag-1); ClothPos/ClothPrev use the global offset K = B0 + local.
			FVector AccBuf[ClothVertsPerFlag];
			for (int32 K = 0; K < ClothVertsPerFlag; ++K) AccBuf[K] = FVector(0.f, 0.f, -Gravity);
			// ---- per-quad aerodynamic force from the face normal and the local relative wind ----
			for (int32 J = 0; J < ClothNY; ++J)
			{
				for (int32 I = 0; I < ClothNX; ++I)
				{
					const int32 A = B0 + J * RowV + I, B = A + 1, Cc = A + RowV, Dd = Cc + 1;
					const FVector& PA = ClothPos[A]; const FVector& PB = ClothPos[B];
					const FVector& PC = ClothPos[Cc]; const FVector& PD = ClothPos[Dd];
					FVector Nrm = FVector::CrossProduct(PC - PA, PB - PA);
					const float A2 = Nrm.Size();
					if (A2 < 1e-3f) continue;
					Nrm /= A2;
					const FVector Cen = (PA + PB + PC + PD) * 0.25f;
					const FVector Vel = ((PA - ClothPrev[A]) + (PB - ClothPrev[B]) + (PC - ClothPrev[Cc]) + (PD - ClothPrev[Dd])) * (0.25f / H);
					// spatial gust noise + vertical turbulence (seeds travelling folds on an otherwise flat sheet)
					const float G1 = 0.24f * FMath::Sin(Cen.X * 0.0021f + Cen.Y * 0.0017f + Ts * 2.3f + Ph) + 0.13f * FMath::Sin(Cen.Y * 0.0057f - Cen.X * 0.0043f - Ts * 5.1f + Ph * 2.3f);
					const float G2 = 0.11f * FMath::Sin(Cen.X * 0.0037f + Cen.Z * 0.0049f + Ts * 3.9f + Ph * 1.7f);
					const FVector WLocal = WindBase * (1.f + G1) + Up * (WSpd * G2);
					const FVector VRel = WLocal - Vel;
					const float Vn = FVector::DotProduct(VRel, Nrm);
					FVector Aero = Nrm * (KA * FMath::Abs(Vn) * Vn) + (VRel - Nrm * Vn) * KT;
					if (Aero.SizeSquared() > AMax * AMax) Aero = Aero.GetSafeNormal() * AMax;
					AccBuf[A - B0] += Aero; AccBuf[B - B0] += Aero; AccBuf[Cc - B0] += Aero; AccBuf[Dd - B0] += Aero;
				}
			}
			// ---- Verlet integration (hoist column stays pinned) ----
			for (int32 J = 0; J <= ClothNY; ++J)
			{
				for (int32 I = 0; I <= ClothNX; ++I)
				{
					const int32 K = B0 + J * RowV + I;
					if (I == 0) continue;
					FVector& P = ClothPos[K];
					const FVector Vel = (P - ClothPrev[K]) * Damp;
					const FVector NewP = P + Vel + AccBuf[K - B0] * H2;
					ClothPrev[K] = P;
					P = NewP;
				}
			}
			// ---- constraint relaxation: structural + shear (both diagonals) + bend (2-step), pinned hoist, pole cylinder ----
			for (int32 It = 0; It < 6; ++It)
			{
				auto Satisfy = [&](int32 A, int32 B, float Rest, float Stiff)
				{
					const bool PA0 = ((A - B0) % RowV) == 0;
					const bool PB0 = ((B - B0) % RowV) == 0;
					if (PA0 && PB0) return;
					FVector& Va = ClothPos[A]; FVector& Vb = ClothPos[B];
					const FVector D = Vb - Va;
					const float L = D.Size();
					if (L < 1e-4f) return;
					const FVector Corr = D * ((L - Rest) / L * Stiff);
					if (PA0) { Vb -= Corr; }
					else if (PB0) { Va += Corr; }
					else { Vb -= Corr * 0.5f; Va += Corr * 0.5f; }
				};
				for (int32 J = 0; J <= ClothNY; ++J)
				{
					for (int32 I = 0; I <= ClothNX; ++I)
					{
						const int32 A = B0 + J * RowV + I;
						if (I < ClothNX) Satisfy(A, A + 1, SegW, 1.0f);
						if (J < ClothNY) Satisfy(A, A + RowV, SegH, 1.0f);
						if (I < ClothNX && J < ClothNY) { Satisfy(A, A + RowV + 1, Diag, 0.85f); Satisfy(A + 1, A + RowV, Diag, 0.85f); }
						if (I + 2 <= ClothNX) Satisfy(A, A + 2, SegW * 2.f, 0.22f);
						if (J + 2 <= ClothNY) Satisfy(A, A + 2 * RowV, SegH * 2.f, 0.22f);
					}
				}
				// pinned hoist column (straight vertical line on the pole) + pole cylinder collision for the rest
				for (int32 J = 0; J <= ClothNY; ++J)
				{
					const int32 K = B0 + J * RowV;
					ClothPos[K] = PinTop + FVector(0.f, 0.f, -J * SegH);
				}
				for (int32 K = B0; K < B0 + ClothVertsPerFlag; ++K)
				{
					if (((K - B0) % RowV) == 0) continue;
					FVector& P = ClothPos[K];
					if (P.Z < PoleZLo || P.Z > PoleZHi) continue;
					const float DX = P.X - Pole.X, DY = P.Y - Pole.Y;
					const float D2 = DX * DX + DY * DY;
					if (D2 < PoleR * PoleR)
					{
						const float DL = FMath::Sqrt(FMath::Max(D2, 0.01f));
						const float Push = (PoleR - DL) / DL;
						P.X += DX * Push; P.Y += DY * Push;
					}
				}
			}
			for (int32 J = 0; J <= ClothNY; ++J)
			{
				const int32 K = B0 + J * RowV;
				ClothPrev[K] = ClothPos[K];
			}
		}
	}
	// ---- per-vertex normals / tangents + single mesh upload ----
	for (int32 F = 0; F < ClothFlagCount; ++F)
	{
		const int32 B0 = F * ClothVertsPerFlag;
		for (int32 J = 0; J <= ClothNY; ++J)
		{
			for (int32 I = 0; I <= ClothNX; ++I)
			{
				const int32 K = B0 + J * RowV + I;
				const int32 Ir = B0 + J * RowV + FMath::Min(I + 1, ClothNX);
				const int32 Il = B0 + J * RowV + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, ClothNY) * RowV + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * RowV + I;
				const FVector Tx = ClothPos[Ir] - ClothPos[Il];
				const FVector Ty = ClothPos[Ju] - ClothPos[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector::UpVector;
				ClothNormals[K] = N;
				ClothTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}
	ClothMesh->UpdateMeshSection_LinearColor(0, ClothPos, ClothNormals, ClothUVs, ClothColors, ClothTangents, false);
}
