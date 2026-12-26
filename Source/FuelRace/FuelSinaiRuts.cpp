// P22: procedural route ruts (印痕) — wheel scars that weave across every Sinai stage to guide the racing line.
// Roughly 10 ruts per event, all generated procedurally (deterministic seed, no hand-placed assets):
//   * every rut weaves laterally with 3 incommensurate sine octaves in normalised road coordinates, so neighbouring
//     ruts cross each other (交错弯曲) and none of them is ever a straight rule
//   * spans differ (long "racing line" scars vs random partial windows), widths 0.8-1.8 m, strengths 0.26-0.68 (深浅不一)
//   * vertices ride the rendered terrain: max(analytic height, coarse base-mesh plane, ridge-guard stencil) + 3 cm
//   * translucent material M_RouteRuts: twin wheel grooves + compacted bed, soft feathered edges, noise along the scar
// The ruts belong to the route view of the active event (hidden together with the road ribbon, rebuilt on ShowRoute).
#include "FuelSinaiMap.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "FuelSinaiInternal.h"
#include "FuelTypesInternal.h"

namespace
{
	struct FRutDef
	{
		float CenterN = 0.f;         // normalised lateral offset across the carriageway (-1..1)
		float AmpN = 0.5f;           // normalised weave amplitude (signed)
		float Lam[3] = { 1200.f, 520.f, 190.f }; // weave wavelengths (m)
		float Ph[3] = { 0.f, 0.f, 0.f };
		float HalfWCm = 55.f;        // half width of the scar (cm)
		float Strength = 0.40f;      // opacity scale (深浅)
		float T0 = 0.f, T1 = 1.f;    // normalised start / end along the whole route
		float Dark = 0.72f;          // base-colour darkening of the compacted sand
	};

	FORCEINLINE float RutWeaveN(const FRutDef& D, float GlobalM)
	{
		return D.AmpN * (0.62f * FMath::Sin(6.2831853f * GlobalM / D.Lam[0] + D.Ph[0])
			+ 0.26f * FMath::Sin(6.2831853f * GlobalM / D.Lam[1] + D.Ph[1])
			+ 0.12f * FMath::Sin(6.2831853f * GlobalM / D.Lam[2] + D.Ph[2]));
	}
}

void AFuelSinaiMap::BuildRouteRuts(int32 EvIdx)
{
	if (!RutsMesh) return;
	RutsMesh->ClearAllMeshSections();
	if (!RouteRutsMaster)
	{
		RouteRutsMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_RouteRuts.M_RouteRuts"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!RouteRutsMaster) RouteRutsMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_TireTrack.M_TireTrack"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	EvIdx = FFuelTracks::IsSinaiEvent(EvIdx) ? EvIdx : 0;
	FFuelSinaiRouteSampler RS;
	RS.Init(EvIdx);
	const int32 NumStages = RS.NumStages;
	float StageStart[FuelConst::SinaiStageCount];
	float StageLen[FuelConst::SinaiStageCount];
	float Total = 0.f;
	for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
	{
		StageStart[K] = Total;
		StageLen[K] = K < NumStages ? RS.StageLen(K) : 0.f;
		Total += StageLen[K];
	}
	if (Total < 100.f) return;

	// P26 ("车辙感觉过浅、且悬浮于地面之上、增加车辙数量、加宽路线痕迹"):
	//   * 10 -> 12 ruts per event, half-width 0.40-0.90 m -> 0.70-1.50 m (scar = 1.4-3.0 m wide), darker + more opaque;
	//   * 4 columns across the scar at 4.5 m rows (same vertex budget as the old 3 cols x 3.5 m x 10 ruts) hugging the
	//     exact rendered mesh height (+0.9 cm), so the scar reads as pressed INTO the sand instead of a plane hovering
	//     above it (the old +2.8..3.6 cm analytic-sheet lift is gone).
	FRandomStream Rng(9100 + EvIdx * 37);
	const int32 NumRuts = 12;
	const int32 RutCols = 4;
	TArray<FRutDef> Ruts;
	Ruts.SetNum(NumRuts);
	for (int32 R = 0; R < NumRuts; ++R)
	{
		FRutDef& D = Ruts[R];
		D.CenterN = Rng.FRandRange(-0.50f, 0.50f);
		D.AmpN = Rng.FRandRange(0.24f, 0.95f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
		D.Lam[0] = Rng.FRandRange(900.f, 1700.f);
		D.Lam[1] = Rng.FRandRange(330.f, 640.f);
		D.Lam[2] = Rng.FRandRange(140.f, 260.f);
		D.Ph[0] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[1] = Rng.FRandRange(0.f, 6.2832f);
		D.Ph[2] = Rng.FRandRange(0.f, 6.2832f);
		D.HalfWCm = Rng.FRandRange(70.f, 150.f);
		D.Strength = Rng.FRandRange(0.42f, 0.78f);
		D.Dark = Rng.FRandRange(0.40f, 0.60f);
		if ((R & 1) == 0)
		{
			// long scar: runs most of the route with a random head / tail trim
			D.T0 = Rng.FRandRange(0.0f, 0.22f);
			D.T1 = Rng.FRandRange(0.80f, 1.0f);
			D.Strength = FMath::Min(0.92f, D.Strength + 0.12f);
		}
		else
		{
			// partial scar: roughly 16-36 % of the route inside a random window
			const float Span = Rng.FRandRange(0.16f, 0.36f);
			D.T0 = Rng.FRandRange(0.0f, 1.f - Span);
			D.T1 = D.T0 + Span;
		}
	}

	int32 Section = 0, TotalVerts = 0, TotalTris = 0;
	for (int32 R = 0; R < NumRuts; ++R)
	{
		const FRutDef& D = Ruts[R];
		const float S0 = D.T0 * Total, S1 = D.T1 * Total;
		TArray<FVector> Verts; TArray<FVector> Normals; TArray<int32> Tris;
		TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
		float UAccum = 0.f;
		FVector PrevMid = FVector::ZeroVector;
		bool bHavePrev = false;
		for (int32 Stage = 0; Stage < NumStages; ++Stage)
		{
			const float GS = StageStart[Stage], GL = StageLen[Stage];
			if (GL < 1.f) continue;
			const float A0 = FMath::Max(0.f, S0 - GS), A1 = FMath::Min(GL, S1 - GS);
			if (A1 - A0 < 12.f) continue;
			const int32 Rows = FMath::Max(2, FMath::CeilToInt((A1 - A0) / 4.5f) + 1);
			const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1)) * 0.01f;
			const float MarginM = FMath::Max(0.2f, Hwm - D.HalfWCm * 0.01f - 0.35f);
			const int32 BaseRow = Verts.Num();
			for (int32 I = 0; I < Rows; ++I)
			{
				const float At = FMath::Lerp(A0, A1, static_cast<float>(I) / static_cast<float>(Rows - 1));
				const float GM = GS + At;
				FVector Dir;
				const FVector P = RS.PosAt(Stage, At, &Dir, 0.f);
				Dir = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
				const FVector Rt(-Dir.Y, Dir.X, 0.f);
				const float FN = FMath::Clamp(D.CenterN + RutWeaveN(D, GM), -0.95f, 0.95f);
				const float LatCm = FN * MarginM * 100.f;
				if (bHavePrev) UAccum += static_cast<float>(FVector::Dist2D(P, PrevMid));
				PrevMid = P; bHavePrev = true;
				// feather the two ends over 26 m + slow strength breathing so the scar never reads as a uniform stripe
				float Fade = FMath::SmoothStep(0.f, 26.f, GM - S0) * FMath::SmoothStep(0.f, 26.f, S1 - GM);
				Fade *= 0.78f + 0.22f * FMath::Sin(GM * 0.031f + D.Ph[1] * 1.7f);
				const float Wa = FMath::Clamp(Fade, 0.f, 1.f) * D.Strength;
				for (int32 J = 0; J < RutCols; ++J)
				{
					const float T = static_cast<float>(J) / static_cast<float>(RutCols - 1); // 0..1 across the scar
					const float Off = LatCm + (T * 2.f - 1.f) * D.HalfWCm;
					const float QX = P.X + Rt.X * Off, QY = P.Y + Rt.Y * Off;
					// P26: hug the rendered terrain mesh (+0.9 cm only) -> the scar reads as pressed into the sand.
					const float ZMesh = FFuelTerrain::SinaiMeshHeightCm(QX, QY);
					const float ZCoarse = SinaiCoarseMeshZCm(QX, QY) + 0.4f;
					Verts.Add(FVector(QX, QY, FMath::Max(ZMesh, ZCoarse) + 0.9f));
					Normals.Add(FFuelTerrain::NormalAt(QX, QY));
					UVs.Add(FVector2D(T, UAccum / 600.f));
					// cross-section darkening baked into the vertex colour: darkest in the two wheel grooves, lighter on
					// the pushed-up lips -> sells depth even before the material's own profile is applied.
					const float Groove = FMath::Exp(-FMath::Square((T - 0.28f) / 0.10f)) + FMath::Exp(-FMath::Square((T - 0.72f) / 0.10f));
					const float Lip = FMath::Exp(-FMath::Square((T - 0.06f) / 0.07f)) + FMath::Exp(-FMath::Square((T - 0.94f) / 0.07f))
						+ 0.5f * (FMath::Exp(-FMath::Square((T - 0.50f) / 0.06f)));
					const float Shade = FMath::Clamp(D.Dark * (1.f - 0.45f * FMath::Min(Groove, 1.f)) + 0.14f * Lip, 0.12f, 1.05f);
					const FLinearColor C = FFuelTerrain::ColorAt(QX, QY);
					const float EdgeFade = 1.f - 0.65f * FMath::Square(T * 2.f - 1.f) * FMath::Square(T * 2.f - 1.f);
					Colors.Add(FLinearColor(C.R * Shade, C.G * Shade, C.B * Shade, Wa * EdgeFade));
					Tangents.Add(FProcMeshTangent(Dir.X, Dir.Y, Dir.Z));
				}
			}
			for (int32 I = 0; I < Rows - 1; ++I)
			{
				for (int32 J = 0; J < RutCols - 1; ++J)
				{
					const int32 A = BaseRow + I * RutCols + J, B = A + 1, C = BaseRow + (I + 1) * RutCols + J, Dd = C + 1;
					// same up-facing winding as the road ribbon (R x D = -Z -> A,B,C is the front face)
					Tris.Add(A); Tris.Add(B); Tris.Add(C);
					Tris.Add(B); Tris.Add(Dd); Tris.Add(C);
				}
			}
		}
		if (Tris.Num() == 0) continue;
		RutsMesh->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, Tangents, false, false);
		if (RouteRutsMaster) RutsMesh->SetMaterial(Section, RouteRutsMaster);
		TotalVerts += Verts.Num();
		TotalTris += Tris.Num() / 3;
		++Section;
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-RUTS] event=%d ruts=%d sections=%d verts=%d tris=%d routeLen=%.0fm mat=%d"),
		EvIdx, NumRuts, Section, TotalVerts, TotalTris, Total, RouteRutsMaster != nullptr);
}