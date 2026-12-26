// P28 (user: "沿途可以每隔一段距离，用枯树枝加红色丝带进行标记放到路边，需要强化实现布料模拟"):
// dead-branch roadside route markers with a Verlet-simulated red cloth ribbon tied to the tip of every branch.
//   * every Sinai stage gets a marker roughly every 110 m, alternating sides, 1.6-3.4 m outside the carriageway edge
//   * the branch is the PolyForge dead-trunk mesh (SM_FH_DeadQuiverTrunk, authored FBX size, never scaled > 1)
//   * the ribbon is a 13 x 88 cm strip (3 x 13 grid) pinned at ONE top-centre vertex -> a free streamer that
//     flutters / coils with travelling gusts.  It reuses the P3 cloth model (quadratic face-normal drag + surface
//     friction, Verlet substeps ~120 Hz, 5 relaxation passes) but is tuned LIGHTER than the rally flags:
//     stronger drag, higher bend compliance and a pinched single-point hoist, so it snaps and ripples like silk.
//   * only ribbons within 130 m of the camera are simulated (max 48); the rest keep their last pose.
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"

namespace
{
	constexpr float RibW = 13.f;            // ribbon width (cm)
	constexpr float RibL = 88.f;            // ribbon length (cm)
	constexpr float RibSegW = RibW / AFuelSinaiMap::RibNX;
	constexpr float RibSegH = RibL / AFuelSinaiMap::RibNY;
	constexpr float RibPinRadiusCm = 18000.f; // simulate ribbons within 180 m of the camera
	constexpr int32 RibMaxActive = 48;
}

void AFuelSinaiMap::BuildRouteMarkers(int32 EvIdx)
{
	if (!RibbonMesh) return;
	RibbonMesh->ClearAllMeshSections();
	RibbonCount = 0;
	RibbonPos.Reset(); RibbonPrev.Reset(); RibbonPin.Reset(); RibbonPhase.Reset(); RibbonWindDir.Reset();
	RibbonNormals.Reset(); RibbonUVs.Reset(); RibbonColors.Reset(); RibbonTangents.Reset(); RibbonActive.Reset();
	RibbonActiveTimer = -1.f;

	// dead-trunk marker sticks (one pooled HISM, shared by all stages; rebuilt per event like the ruts)
	UStaticMesh* StickMesh = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(TEXT("SM_FH_DeadQuiverTrunk")));
	if (!StickMesh) return;
	FVector PinLocal(0.f, 0.f, 170.f);
	{
		const FBoxSphereBounds B = StickMesh->GetBounds();
		PinLocal = FVector(B.Origin.X, B.Origin.Y, B.Origin.Z + B.BoxExtent.Z * 0.90f);
	}
	if (!MarkerStickISM)
	{
		MarkerStickISM = CreateFHScatterComponent(TEXT("SM_FH_DeadQuiverTrunk"), 1, false, 80000.f, true);
	}
	if (!MarkerStickISM) return;
	MarkerStickISM->ClearInstances();

	TArray<FTransform> Sticks;
	TArray<FVector> Pins;
	FRandomStream Rng(6180 + EvIdx * 131);
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	{
		FFuelSinaiRouteSampler RS;
		RS.Init(EvIdx);
		for (int32 Stage = 0; Stage < RS.NumStages; ++Stage)
		{
			const float Len = RS.StageLen(Stage);
			if (Len < 80.f) continue;
			const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)) * 0.01f;
			float At = 26.f;
			int32 Idx = 0;
			while (At < Len - 26.f)
			{
				const float Side = (Idx & 1) ? 1.f : -1.f;
				FVector Dir;
				const float LatM = Hwm + Rng.FRandRange(1.6f, 3.4f);
				const FVector P = RS.PosAt(Stage, At + Rng.FRandRange(-14.f, 14.f), &Dir, Side * LatM);
				// P29: route-marker poles are deliberate roadside signs — they keep a modest 0.84..1.71 scale (do NOT get
				// the 5x scatter-object cap; a 10 m pole with a 0.88 m ribbon would be absurd); the pin rides the transform.
				const float Sc = Rng.FRandRange(0.84f, 1.7099759f);
				const FRotator Rot(Rng.FRandRange(-13.f, 13.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-13.f, 13.f));
				const FTransform T(Rot, FVector(P.X, P.Y, P.Z - 9.f * Sc), FVector(Sc));
				Sticks.Add(T);
				Pins.Add(T.TransformPosition(PinLocal));
				At += Rng.FRandRange(92.f, 132.f);
				++Idx;
			}
		}
	}
	if (Sticks.Num() == 0) return;
	MarkerStickISM->AddInstances(Sticks, false, true, false);

	// ---- ribbon grid -----------------------------------------------------------------------------------------
	const int32 RowV = RibNX + 1;
	RibbonCount = Sticks.Num();
	const int32 Total = RibbonCount * RibVerts;
	RibbonPos.SetNumZeroed(Total);
	RibbonPrev.SetNumZeroed(Total);
	RibbonPin.SetNumZeroed(RibbonCount);
	RibbonPhase.SetNumZeroed(RibbonCount);
	RibbonWindDir.Init(FVector(0.85f, 0.53f, 0.f), RibbonCount);
	RibbonNormals.Init(FVector::UpVector, Total);
	RibbonUVs.SetNumZeroed(Total);
	RibbonColors.Init(FLinearColor::White, Total);
	RibbonTangents.Init(FProcMeshTangent(1.f, 0.f, 0.f), Total);
	RibbonActive.SetNumZeroed(RibbonCount);
	TArray<int32> Tris;
	Tris.Reserve(RibbonCount * RibNX * RibNY * 6);
	for (int32 F = 0; F < RibbonCount; ++F)
	{
		const FVector Pin = Pins[F];
		RibbonPin[F] = Pin;
		RibbonPhase[F] = FMath::Frac(F * 0.6180339f) * 6.28f;
		// initial pose: hanging down, pushed sideways by a deterministic breeze so the first frame already has flow
		const float A0 = 0.9f + 0.5f * FMath::Sin(F * 1.37f);
		const FVector D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
		const FVector Side0(-D0.Y, D0.X, 0.f);
		RibbonWindDir[F] = D0;
		for (int32 J = 0; J <= RibNY; ++J)
		{
			const float Ty = (float)J / (float)RibNY;
			for (int32 I = 0; I <= RibNX; ++I)
			{
				const int32 K = F * RibVerts + J * RowV + I;
				const float Sx = (float)I / (float)RibNX - 0.5f;
				// pinched scale: the strip is narrow at the knot (t=0) and fans out to full width below
				const float WidthT = 0.35f + 0.65f * FMath::Min(1.f, Ty * 3.5f);
				const FVector P = Pin + Side0 * (Sx * RibW * WidthT) + FVector(0.f, 0.f, -Ty * RibL)
					+ D0 * (Ty * Ty * RibL * 0.30f) + Side0 * (FMath::Sin(Ty * 5.2f + F * 0.9f) * 2.4f * Ty);
				RibbonPos[K] = P;
				RibbonPrev[K] = P;
				RibbonUVs[K] = FVector2D((float)I / (float)RibNX, Ty);
			}
		}
		const int32 B0 = F * RibVerts;
		for (int32 J = 0; J < RibNY; ++J)
		{
			for (int32 I = 0; I < RibNX; ++I)
			{
				const int32 A = B0 + J * RowV + I, B = A + 1, C = A + RowV, Dd = C + 1;
				Tris.Add(A); Tris.Add(B); Tris.Add(C); Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
			}
		}
	}
	RibbonMesh->CreateMeshSection_LinearColor(0, RibbonPos, Tris, RibbonNormals, RibbonUVs, RibbonColors, RibbonTangents, false, false);
	UMaterialInterface* RibMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RibbonCloth.M_RibbonCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!RibMat) RibMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_FlagCloth.M_FlagCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (RibMat)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RibMat, this);
		MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.72f, 0.035f, 0.025f, 1.f)); // signal red
		RibbonMesh->SetMaterial(0, MID);
		MapMIDs.Add(MID);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-RIBBON] route markers=%d (ribbons %dx%d, pinned single-point silk)"), RibbonCount, RibNX + 1, RibNY + 1);
}

void AFuelSinaiMap::UpdateRouteMarkers(float Dt)
{
	if (!RibbonMesh || RibbonCount <= 0 || Dt <= 0.f) return;
	const int32 RowV = RibNX + 1;
	const int32 PinLi = RibNX / 2; // top row centre vertex = the knot on the branch tip
	const float T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	// ---- pick the ribbons near the camera (re-evaluated 3x per second) -----------------------------------------
	RibbonActiveTimer -= Dt;
	if (RibbonActiveTimer <= 0.f)
	{
		RibbonActiveTimer = 0.30f;
		FVector Cam = FVector::ZeroVector;
		bool bHaveCam = false;
		if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			Cam = PCM->GetCameraLocation(); bHaveCam = true;
		}
		for (int32 F = 0; F < RibbonCount; ++F)
		{
			const FVector D = RibbonPin[F] - Cam;
			const float D2 = (float)(D.X * D.X + D.Y * D.Y);
			RibbonActive[F] = (!bHaveCam || D2 < RibPinRadiusCm * RibPinRadiusCm) ? 1 : 0;
		}
	}

	// ---- wind (same source as the cloth flags: storm wind if present, otherwise the ambient desert breeze) ----
	FVector Wind = Host ? Host->GetWindVectorCm() : FVector::ZeroVector;
	Wind.Z = 0.f;
	float WSpd = Wind.Size();
	const float Gust = 1.f + 0.35f * FMath::Sin(T * 0.63f) + 0.22f * FMath::Sin(T * 1.71f + 1.7f);
	const float BreezeAng = 0.9f + 0.22f * FMath::Sin(T * 0.13f);
	const FVector BreezeDir(FMath::Cos(BreezeAng), FMath::Sin(BreezeAng), 0.f);
	const FVector WindBase = WSpd > 80.f ? FVector(Wind.X, Wind.Y, 0.f) : BreezeDir * (430.f * Gust);
	WSpd = WindBase.Size();

	// lighter cloth: 2.3x higher quadratic drag, higher surface friction, lower bend stiffness, stronger gusts
	const float KA = 5.2e-3f;
	const float KT = 0.0060f;
	const float Gravity = 980.f;
	const float AMax = 5200.f;
	// travelling gust field over the route: ribbons 40-60 m apart get different instantaneous wind -> wave-like motion
	const float Diag = FMath::Sqrt(RibSegW * RibSegW + RibSegH * RibSegH);
	const int32 Sub = FMath::Clamp(FMath::CeilToInt(Dt / 0.0085f), 1, 4);
	const float H = FMath::Min(Dt, 0.034f) / static_cast<float>(Sub);
	const float H2 = H * H;
	const float Damp = FMath::Clamp(1.f - 0.22f * H, 0.955f, 0.999f);
	const FVector Up(0.f, 0.f, 1.f);

	int32 ActiveTotal = 0;
	for (int32 F = 0; F < RibbonCount; ++F)
	{
		if (!RibbonActive[F]) continue;
		if (ActiveTotal >= RibMaxActive) break;
		++ActiveTotal;
		const int32 B0 = F * RibVerts;
		const float Ph = RibbonPhase[F];
		const FVector Pin = RibbonPin[F];
		RibbonWindDir[F] = FMath::Lerp(RibbonWindDir[F], WindBase.GetSafeNormal(), FMath::Clamp(Dt * 2.4f, 0.f, 1.f)).GetSafeNormal();

		for (int32 S = 0; S < Sub; ++S)
		{
			const float Ts = T - Dt + (S + 1) * H;
			FVector AccBuf[RibVerts];
			for (int32 K = 0; K < RibVerts; ++K) AccBuf[K] = FVector(0.f, 0.f, -Gravity);
			// ---- aerodynamic force per quad (ribbon = 2 x 12 quads) ----
			for (int32 J = 0; J < RibNY; ++J)
			{
				for (int32 I = 0; I < RibNX; ++I)
				{
					const int32 A = B0 + J * RowV + I, B = A + 1, Cc = A + RowV, Dd = Cc + 1;
					const FVector& PA = RibbonPos[A]; const FVector& PB = RibbonPos[B];
					const FVector& PC = RibbonPos[Cc]; const FVector& PD = RibbonPos[Dd];
					FVector Nrm = FVector::CrossProduct(PC - PA, PB - PA);
					const float A2 = Nrm.Size();
					if (A2 < 1e-4f) continue;
					Nrm /= A2;
					const FVector Cen = (PA + PB + PC + PD) * 0.25f;
					const FVector Vel = ((PA - RibbonPrev[A]) + (PB - RibbonPrev[B]) + (PC - RibbonPrev[Cc]) + (PD - RibbonPrev[Dd])) * (0.25f / H);
					const float G1 = 0.34f * FMath::Sin(Cen.X * 0.0047f + Cen.Y * 0.0039f + Ts * 5.3f + Ph)
						+ 0.20f * FMath::Sin(Cen.Y * 0.0121f - Cen.X * 0.0107f - Ts * 9.7f + Ph * 2.3f);
					const float G2 = 0.18f * FMath::Sin(Cen.X * 0.0083f + Cen.Z * 0.0113f + Ts * 7.9f + Ph * 1.7f);
					const FVector WLocal = WindBase * (1.f + G1) + Up * (WSpd * G2);
					const FVector VRel = WLocal - Vel;
					const float Vn = FVector::DotProduct(VRel, Nrm);
					FVector Aero = Nrm * (KA * FMath::Abs(Vn) * Vn) + (VRel - Nrm * Vn) * KT;
					if (Aero.SizeSquared() > AMax * AMax) Aero = Aero.GetSafeNormal() * AMax;
					AccBuf[A - B0] += Aero; AccBuf[B - B0] += Aero; AccBuf[Cc - B0] += Aero; AccBuf[Dd - B0] += Aero;
				}
			}
			// ---- Verlet integration (single knotted vertex stays pinned) ----
			for (int32 K = 0; K < RibVerts; ++K)
			{
				if (K == PinLi) continue;
				FVector& P = RibbonPos[B0 + K];
				const FVector Vel = (P - RibbonPrev[B0 + K]) * Damp;
				const FVector NewP = P + Vel + AccBuf[K] * H2;
				RibbonPrev[B0 + K] = P;
				P = NewP;
			}
			// ---- relaxation: structural + shear + bend (pinched hoist: only the knot is fixed) ----
			for (int32 It = 0; It < 5; ++It)
			{
				auto Satisfy = [&](int32 La, int32 Lb, float Rest, float Stiff)
				{
					const bool Pa = (La == PinLi), Pb = (Lb == PinLi);
					if (Pa && Pb) return;
					FVector& Va = RibbonPos[B0 + La]; FVector& Vb = RibbonPos[B0 + Lb];
					const FVector D = Vb - Va;
					const float L = D.Size();
					if (L < 1e-4f) return;
					const FVector Corr = D * ((L - Rest) / L * Stiff);
					if (Pa) { Vb -= Corr; }
					else if (Pb) { Va += Corr; }
					else { Vb -= Corr * 0.5f; Va += Corr * 0.5f; }
				};
				for (int32 J = 0; J <= RibNY; ++J)
				{
					for (int32 I = 0; I <= RibNX; ++I)
					{
						const int32 A = J * RowV + I;
						if (I < RibNX) Satisfy(A, A + 1, RibSegW, 0.95f);
						if (J < RibNY) Satisfy(A, A + RowV, RibSegH, 1.0f);
						if (I < RibNX && J < RibNY)
						{
							Satisfy(A, A + RowV + 1, Diag, 0.75f);
							Satisfy(A + 1, A + RowV, Diag, 0.75f);
						}
						if (J + 2 <= RibNY) Satisfy(A, A + 2 * RowV, RibSegH * 2.f, 0.06f); // weak bend -> silky ripple
						if (I + 2 <= RibNX) Satisfy(A, A + 2, RibSegW * 2.f, 0.30f);
					}
				}
				RibbonPos[B0 + PinLi] = Pin; // knot on the branch tip
			}
			RibbonPrev[B0 + PinLi] = RibbonPos[B0 + PinLi];
		}

		// ---- normals / tangents for this ribbon ----
		for (int32 J = 0; J <= RibNY; ++J)
		{
			for (int32 I = 0; I <= RibNX; ++I)
			{
				const int32 K = B0 + J * RowV + I;
				const int32 Ir = B0 + J * RowV + FMath::Min(I + 1, RibNX);
				const int32 Il = B0 + J * RowV + FMath::Max(I - 1, 0);
				const int32 Ju = B0 + FMath::Min(J + 1, RibNY) * RowV + I;
				const int32 Jd = B0 + FMath::Max(J - 1, 0) * RowV + I;
				const FVector Tx = RibbonPos[Ir] - RibbonPos[Il];
				const FVector Ty = RibbonPos[Ju] - RibbonPos[Jd];
				FVector N = FVector::CrossProduct(Ty, Tx).GetSafeNormal();
				if (N.IsNearlyZero()) N = FVector::UpVector;
				RibbonNormals[K] = N;
				RibbonTangents[K] = FProcMeshTangent(Tx.GetSafeNormal(), false);
			}
		}
	}
	if (ActiveTotal > 0)
	{
		RibbonMesh->UpdateMeshSection_LinearColor(0, RibbonPos, RibbonNormals, RibbonUVs, RibbonColors, RibbonTangents, false);
	}
}