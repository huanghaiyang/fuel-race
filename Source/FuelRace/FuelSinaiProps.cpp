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
// Instanced-mesh batches
// =================================================================================================
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant)
{
	if (Xf.Num() == 0 || !Host) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing Sinai ISM mesh: %s"), MeshName);
		return nullptr;
	}
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	Host->ApplyPalette(ISM, RockColor, FuelSinaiLocal::OrangeNeon, false, SignVariant);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}

UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale)
{
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing Sinai textured ISM mesh: %s"), MeshName);
		return nullptr;
	}
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	// Tiled PBR material: M_SinaiGround with Tex + Tex_N (e.g. T_Sinai_Cliff / T_Sinai_Cliff_N, or Poly Haven
	// T_PH_Cliff02_diff / _N with their own baked UVs at UVScale 1).
	const FString Key = FString::Printf(TEXT("cliff|%s|%.2f"), TexName, UVScale);
	if (UMaterialInstanceDynamic* MID = MakeSurfaceMID(GroundMaster, TexName, *Key, UVScale))
	{
		const int32 NumMats = FMath::Max(1, ISM->GetNumMaterials());
		for (int32 I = 0; I < NumMats; ++I) ISM->SetMaterial(I, MID);
	}
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}


// =================================================================================================
// Sinai desert rally props: 10 stage gates, boards, grandstands, barriers, flag rows, dune markers,
// lamps, tents, tires, palms, Sharm El-Sheikh city blocks, boulders and sponsor hoardings.
// =================================================================================================
void AFuelSinaiMap::BuildProps()
{
	// P14 (user): "去掉赛道上的所有地面以上物体，按照以下规则重新布置" -> the whole legacy prop pass is retired:
	// stage gantries/gates, sponsor boards, grandstands, barriers, flag rows + cloth flags, dune markers, tents, tires,
	// boulevard palms, Sharm El-Sheikh city blocks / mosque / service camps / landmarks / mesas / spires / boulders and
	// the Poly Haven scanned cliffs.  Desert dressing is now ONLY the terrain-hugging scatter inside low-lying hollows
	// (AFuelSinaiMap::BuildDesertScatter, called from BuildDecor).
	static constexpr bool bSinaiTrackPropsEnabled = false;
	if (!bSinaiTrackPropsEnabled)
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-PROPS] BuildProps retired by P14 (no above-ground objects along the stages)"));
		return;
	}
	using namespace FuelSinaiLocal;
	auto Path = [](const TCHAR* Name) { return FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name); };
	FFuelSinaiRouteSampler RS;
	RS.Init(0);
	auto YawOf = [](const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); };
	const FLinearColor GateSteel(0.30f, 0.29f, 0.28f, 1.f);
	const FLinearColor StandRock(0.42f, 0.39f, 0.35f, 1.f);
	const FLinearColor RedRockS(0.42f, 0.15f, 0.07f, 1.f);
	const FLinearColor WadiRock(0.32f, 0.27f, 0.21f, 1.f);
	const FLinearColor CityRock(0.62f, 0.55f, 0.44f, 1.f);
	const FLinearColor PalmRock(0.30f, 0.24f, 0.17f, 1.f);

	auto AddProp = [&](const TCHAR* MeshName, const FVector& P, float YawDeg, float Scale, const FLinearColor& Rock, int32 Variant) -> UStaticMeshComponent*
	{
		return Host->SpawnPropAt(Path(MeshName), P, FRotator(0.f, YawDeg, 0.f), Scale, Rock, OrangeNeon, false, Variant);
	};
	auto Xf = [](const FVector& P, float YawDeg, float Scale) { return FTransform(FRotator(0.f, YawDeg, 0.f), P, FVector(Scale)); };
	// Route-clearance guard: a point must keep ExtraM metres beyond the half-width of EVERY stage's road corridor
	// (not just the leg it was laid out from). Switchbacks / hairpins put another leg of the same stage right next to
	// a point that looks 15 m "off-road" in local coordinates, which is how boulders used to end up on the raceline.
	auto RouteClear = [](const FVector& Q, float ExtraM)
	{
		int32 Sg; float Dcm; FFuelTerrain::SinaiNearest(Q.X, Q.Y, Sg, Dcm);
		const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
		return Dcm > Hw + ExtraM * 100.f;
	};

	// ---------------------------------------------------------------- Gates (1 start gantry + 9 stage gates + finish arch)
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0);
		if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P0.X, P0.Y, FFuelTerrain::SinaiMeshHeightCm(P0.X, P0.Y) - 12.f), YawOf(D0), 1.0f, GateSteel, 0))
			Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		for (int32 B = 1; B <= 9; ++B)
		{
			const int32 Ctrl = FFuelTracks::GateControl(0, B - 1);
			const FVector P = FFuelTracks::ControlPosCm(0, Ctrl);
			const FVector D = FFuelTracks::ControlDir(0, Ctrl);
			const float Sc = (B == 9) ? 1.34f : 1.0f; // SS10 boulevard is 17 m wide: wider gate frame
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), Sc, GateSteel, B))
				Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
		}
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, 9));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, 9));
			if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_FinishGate"), FVector(P.X, P.Y, FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y) - 12.f), YawOf(D), 1.0f, GateSteel, 9))
				Host->RegisterGantryLegs(G, 11.0f, 1.32f, 1.45f, 4.6f);
		}
	}

	// Road boards are roadside furniture with light bracing: a car hit knocks them flying.
	auto AddBoard = [&](const FVector& P, float YawDeg, float Scale, int32 Variant)
	{
		if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_RoadBoard"), P, YawDeg, Scale, GateSteel, Variant))
			Host->RegisterPropKnockable(C, 85.f);
	};

	// ---------------------------------------------------------------- Stage road boards (SS2..SS9) + sponsor hoardings
	{
		for (int32 Stage = 1; Stage <= 8; ++Stage)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			FVector D1, D2;
			const FVector P1 = RS.PosAt(Stage, FMath::Min(14.f, Len * 0.2f), &D1, HW + 4.6f);
			const FVector P2 = RS.PosAt(Stage, FMath::Min(Len * 0.5f, Len - 25.f), &D2, -(HW + 4.6f));
			AddBoard(FVector(P1.X, P1.Y, P1.Z - 6.f), YawOf(D1), 1.0f, Stage);
			AddBoard(FVector(P2.X, P2.Y, P2.Z - 6.f), YawOf(D2), 1.0f, Stage);
		}
		// Sponsor hoarding rows: SS9 gravel attack, salt flat straight, dune highway.
		auto SponsorRow = [&](int32 Stage, float StartM, float StepM, int32 Count, int32 Seed)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			for (int32 I = 0; I < Count; ++I)
			{
				const float At = StartM + I * StepM;
				if (At > Len - 6.f) break;
				const float Side = ((I + Seed) & 1) ? 1.f : -1.f;
				FVector D;
				const FVector P = RS.PosAt(Stage, At, &D, Side * (HW + 4.4f));
				AddBoard(FVector(P.X, P.Y, P.Z - 6.f), YawOf(D), 1.05f, 100 + ((I + Seed) % 6));
			}
		};
		SponsorRow(8, 10.f, 34.f, 16, 0);     // SS9 gravel attack: dense hoarding line
		SponsorRow(1, 120.f, 150.f, 6, 2);    // SS2 dune highway
		SponsorRow(5, 60.f, 80.f, 5, 1);      // SS6 salt flat
		SponsorRow(3, 380.f, 110.f, 8, 3);    // SS4 coastal road
	}

	// ---------------------------------------------------------------- Grandstands
	{
		auto AddStand = [&](int32 Stage, float AtM, float LateralM, float Scale)
		{
			FVector D;
			const FVector P = RS.PosAt(Stage, AtM, &D, LateralM);
			if (!RouteClear(P, 6.f)) return;
			const float Yaw = YawOf(D) + (LateralM > 0.f ? -90.f : 90.f);
			// Concrete grandstand block: solid oriented box collider.
			if (UStaticMeshComponent* C = AddProp(TEXT("SM_Sinai_Grandstand"), FVector(P.X, P.Y, P.Z - 16.f), Yaw, Scale, StandRock, -1))
				Host->RegisterPropCollider(C);
		};
		// SS1 start arena
		AddStand(0, 16.f, 21.f, 1.0f);
		AddStand(0, 46.f, 21.f, 1.0f);
		AddStand(0, 30.f, -21.f, 1.0f);
		// One stand beside every stage gate SS2..SS9 (alternating sides)
		for (int32 Stage = 1; Stage <= 8; ++Stage)
		{
			const float Side = (Stage & 1) ? 1.f : -1.f;
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage - 1) * 0.01f;
			AddStand(Stage, 20.f, Side * (HW + 9.2f), 1.0f);
		}
		// SS10 finish boulevard arena
		{
			const float Len = RS.StageLen(9);
			AddStand(9, Len - 112.f, 15.4f, 1.0f);
			AddStand(9, Len - 76.f, 15.4f, 1.0f);
			AddStand(9, Len - 40.f, 15.4f, 1.0f);
			AddStand(9, Len - 94.f, -15.4f, 1.0f);
			AddStand(9, Len - 58.f, -15.4f, 1.0f);
			AddStand(9, Len - 24.f, -15.4f, 1.0f);
		}
	}

	// ---------------------------------------------------------------- Instanced batches
	TArray<FTransform> XBarrier, XFlag, XMarker, XTent, XTire, XPalm; // P11: XLamp (street lamps) removed — out of place in the desert
	TArray<FTransform> XRock1, XRock2, XRock3, XRock4, XRock5, XScrub;
	TArray<FTransform> XCliffA, XCliffB, XMesa, XSpire;
	TArray<FTransform> XBldA, XBldB, XBldC, XBldD, XMosque;
	FRandomStream Rng(20261220);

	// Flag poles flanking every gate.
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0);
		for (int32 Sd = -1; Sd <= 1; Sd += 2)
		{
			XFlag.Add(Xf(P0 + FVector(-D0.Y, D0.X, 0.f) * (Sd * 1040.f), YawOf(D0) - 90.f, 1.0f));
		}
		for (int32 B = 0; B <= 9; ++B)
		{
			const FVector P = FFuelTracks::ControlPosCm(0, FFuelTracks::GateControl(0, B));
			const FVector D = FFuelTracks::ControlDir(0, FFuelTracks::GateControl(0, B));
			const FVector R(-D.Y, D.X, 0.f);
			const float Span = (B == 8) ? 1500.f : (B == 9 ? 1450.f : 1040.f);
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				const FVector Q = P + R * (Sd * Span);
				XFlag.Add(Xf(FVector(Q.X, Q.Y, FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y)), YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Flag rows along SS1 start straight and the SS10 finish boulevard.
	{
		for (float At = 2.f; At <= 200.f; At += 24.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				const FVector P = RS.PosAt(0, At, &D, Sd * 9.4f);
				XFlag.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
			}
		}
		const float Len = RS.StageLen(9);
		for (float At = 8.f; At <= Len - 4.f; At += 32.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				const FVector P = RS.PosAt(9, At, &D, Sd * 12.4f);
				XFlag.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Dune markers on SS2 (alternating) and SS8 maze (both sides).
	{
		const float L2 = RS.StageLen(1);
		int32 N = 0;
		for (float At = 26.f; At <= L2 - 14.f; At += 31.f, ++N)
		{
			FVector D;
			const float Side = (N & 1) ? 1.f : -1.f;
			XMarker.Add(Xf(RS.PosAt(1, At, &D, Side * 6.7f), YawOf(D) - 90.f, 1.0f));
		}
		const float L8 = RS.StageLen(7);
		for (float At = 14.f; At <= L8 - 10.f; At += 27.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector D;
				XMarker.Add(Xf(RS.PosAt(7, At, &D, Sd * 6.6f), YawOf(D) - 90.f, 1.0f));
			}
		}
	}
	// Water barriers: SS1 start straight, SS4 coast road, SS10 finish boulevard.
	{
		auto BarrierLine = [&](int32 Stage, float A0, float A1, float Step, int32 SideFilter, int32 GapEvery = 0)
		{
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			int32 N = 0;
			for (float At = A0; At <= A1; At += Step, ++N)
			{
				// Optional breathable gaps (every Nth unit missing) so long straights don't read as an endless red-white tunnel.
				if (GapEvery > 0 && (N % GapEvery) == (GapEvery - 1)) continue;
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					if (SideFilter != 0 && Sd != SideFilter) continue;
					FVector D;
					const FVector P = RS.PosAt(Stage, At, &D, Sd * (HW + 1.05f));
					XBarrier.Add(Xf(P, YawOf(D) - 90.f, 1.0f));
				}
			}
		};
		BarrierLine(0, 2.f, 164.f, 3.15f, 0);
		// SS4 coastal gravel: two shorter barrier runs with regular gaps instead of a wall-to-wall tunnel.
		{
			const float L4 = RS.StageLen(3);
			BarrierLine(3, 30.f, 104.f, 3.3f, 0, 6);
			BarrierLine(3, L4 - 100.f, L4 - 26.f, 3.3f, 0, 6);
		}
		{
			const float L10 = RS.StageLen(9);
			BarrierLine(9, 0.f, L10 - 2.f, 3.3f, 0);
		}
	}
	// P11: street lamps on SS1 / SS10 removed (user: `移除赛道旁的路灯和摆件（违和）`) — no XF_LampPost row.
	// Tents, tire stacks, palms.
	{
		FVector D;
		FVector // P0: paddock tents moved in from ~30-36 m to sit just behind the grandstand / barrier line (~22-28 m).
		P = RS.PosAt(0, 34.f, &D, 26.5f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		P = RS.PosAt(0, 58.f, &D, 27.8f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) - 90.f, 1.0f));
		const float L10 = RS.StageLen(9);
		P = RS.PosAt(9, L10 - 62.f, &D, -23.5f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(9, L10 - 98.f, &D, -24.8f); XTent.Add(Xf(FVector(P.X, P.Y, P.Z - 8.f), YawOf(D) + 90.f, 1.0f));
		P = RS.PosAt(0, 24.f, &D, 29.f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(0, 68.f, &D, 29.5f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(9, L10 - 3.f, &D, 13.6f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(9, L10 - 3.f, &D, -13.6f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(2, 40.f, &D, 8.2f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		P = RS.PosAt(2, 46.f, &D, -8.2f); XTire.Add(Xf(P, YawOf(D), 1.0f));
		// Palms: finish boulevard rows + start beach side + city plaza accents.
		for (float At = 30.f; At <= L10 - 24.f; At += 21.f)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2)
			{
				FVector Dd;
				const FVector Q = RS.PosAt(9, At, &Dd, Sd * 11.2f);
				XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
			}
		}
		for (float At = 8.f; At <= 168.f; At += 23.f)
		{
			FVector Dd;
			const FVector Q = RS.PosAt(0, At, &Dd, -10.2f);
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.8f, 1.1f)));
		}
		// SS4 Red Sea coast: palm clusters on both verges (scattered gaps) turn the coast road into an oasis strip.
		{
			const float L4 = RS.StageLen(3);
			const float HW4 = FFuelTerrain::SinaiRoadHalfWidthCm(3) * 0.01f;
			for (float At = 40.f; At <= L4 - 36.f; At += 17.f)
			{
				for (int32 Sd = -1; Sd <= 1; Sd += 2)
				{
					if (Rng.FRand() < 0.30f) continue; // natural gaps, not a hedge
					FVector Dd4;
					const float Lat = Sd * (HW4 + Rng.FRandRange(8.0f, 12.5f));
					const FVector Q4 = RS.PosAt(3, At + Rng.FRandRange(-4.f, 4.f), &Dd4, Lat);
					int32 Sg4; float Dcm4; FFuelTerrain::SinaiNearest(Q4.X, Q4.Y, Sg4, Dcm4);
					if (Dcm4 < (HW4 + 6.0f) * 100.f) continue; // skip palms that land near another road segment on a switchback
					XPalm.Add(Xf(FVector(Q4.X, Q4.Y, Q4.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.8f, 1.25f)));
				}
			}
		}
		// Mid-stage service camps SS2..SS9: two rally service halts per stage (tent pair + tyre stack + flag pairs + container)
		// so the long desert stages no longer read as empty sand between gates.
		{
			// Guard: keep camp furniture clear of EVERY route segment (switchbacks/hairpins put another leg of the stage nearby).
			auto CampOk = [](const FVector& Q, float MinM)
			{
				int32 Sg; float Dcm; FFuelTerrain::SinaiNearest(Q.X, Q.Y, Sg, Dcm);
				return Dcm > MinM * 100.f;
			};
			for (int32 Stage = 1; Stage <= 8; ++Stage)
			{
				if (Stage == 2) continue; // SS3 canyon slot: rock walls already at 22 m, no room for service camps
				const float CLen = RS.StageLen(Stage);
				const float CHW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
				for (int32 Camp = 0; Camp < 2; ++Camp)
				{
					// Only plant the camp on a straight-ish stretch (cars running wide out of a bend at 150+ km/h must not be
					// speared by solid tents / container). Search +-100 m around the nominal spot, skip the camp if none.
					float At = CLen * (Camp == 0 ? 0.30f : 0.68f) + Rng.FRandRange(-12.f, 12.f);
					bool bCampStraight = false;
					const float CampShifts[13] = { 0.f, 24.f, -24.f, 48.f, -48.f, 72.f, -72.f, 96.f, -96.f, 120.f, -120.f, 144.f, -144.f };
					for (int32 CTry = 0; CTry < 13 && !bCampStraight; ++CTry)
					{
						const float Cand = FMath::Clamp(At + CampShifts[CTry], 75.f, CLen - 75.f);
						FVector Dca, Dcb;
						const FVector Pa = RS.PosAt(Stage, Cand - 55.f, &Dca, 0.f);
						const FVector Pb = RS.PosAt(Stage, Cand + 55.f, &Dcb, 0.f);
						if (FVector::DotProduct(Dca.GetSafeNormal2D(), Dcb.GetSafeNormal2D()) < 0.985f) continue;
						// the whole 110 m window must hug its chord within 1.3 m, i.e. the camp sits mid-leg, >55 m from any
						// control point, so cars that run wide out of a bend rejoin long before reaching the solid props.
						const FVector Chord = (Pb - Pa).GetSafeNormal2D();
						bool bCampFlat = true;
						for (int32 CK = 1; CK <= 4 && bCampFlat; ++CK)
						{
							FVector Dcm;
							const FVector Pm = RS.PosAt(Stage, Cand - 55.f + CK * 22.f, &Dcm, 0.f);
							const FVector Rel = Pm - Pa;
							const float Along = FVector::DotProduct(Rel.GetSafeNormal2D(), Chord) * Rel.Size2D();
							const float Dev = FMath::Sqrt(FMath::Max(0.f, Rel.SizeSquared2D() - Along * Along));
							if (Dev > 130.f) bCampFlat = false;
						}
						if (bCampFlat) { At = Cand; bCampStraight = true; }
					}
					if (!bCampStraight) continue;
					const float Side = ((Stage + Camp) & 1) ? 1.f : -1.f;
					FVector DCamp;
					{
						// Dev QA: record where each camp landed (cell id + real distance to the nearest racing line).
						FVector DC0;
						const FVector C0 = RS.PosAt(Stage, At, &DC0, Side * (CHW + 26.0f));
						int32 SgC = 0; float DcmC = 0.f;
						FFuelTerrain::SinaiNearest(C0.X, C0.Y, SgC, DcmC);
						UE_LOG(LogTemp, Display, TEXT("[FuelRace] Camp SS%d#%d At=%.0f side=%.0f cell=%s tentOffRoute=%.1fm (road %.1fm) nearestStage=%d"),
							Stage + 1, Camp, At, Side, *FFuelTerrain::SinaiGridNameCm(C0.X, C0.Y), DcmC * 0.01f, CHW, SgC + 1);
					}
					// two tents, slightly staggered along the road, set well back from the run-off zone
					for (int32 T = 0; T < 2; ++T)
					{
						const FVector PT = RS.PosAt(Stage, At + T * 9.f, &DCamp, Side * (CHW + 15.5f + T * 3.2f));
						if (!CampOk(PT, CHW + 11.5f)) continue;
						XTent.Add(Xf(FVector(PT.X, PT.Y, PT.Z - 8.f), YawOf(DCamp) + (Side > 0 ? -90.f : 90.f), Rng.FRandRange(0.95f, 1.1f)));
					}
					// tyre stack + a pair of flag poles framing the camp entrance
					{
						FVector Dt;
						const FVector PTire = RS.PosAt(Stage, At - 6.f, &Dt, Side * (CHW + 10.4f));
						if (CampOk(PTire, CHW + 6.8f)) XTire.Add(Xf(FVector(PTire.X, PTire.Y, PTire.Z), YawOf(Dt), 1.0f));
					}
					for (int32 F = 0; F < 2; ++F)
					{
						FVector Df;
						const float A2 = At + (F == 0 ? -14.f : 26.f);
						const FVector PFlag = RS.PosAt(Stage, A2, &Df, Side * (CHW + 11.0f));
						if (CampOk(PFlag, CHW + 8.0f)) XFlag.Add(Xf(PFlag, YawOf(Df) - 90.f, 1.0f));
					}
					// sea container shelter (solid oriented-box collider), furthest out of all camp furniture
					{
						FVector Dc;
						const FVector PCont = RS.PosAt(Stage, At + 20.f, &Dc, Side * (CHW + 21.5f));
						if (CampOk(PCont, CHW + 15.5f))
						{
							if (UStaticMeshComponent* C = AddProp(TEXT("SM_Container"), FVector(PCont.X, PCont.Y, PCont.Z - 10.f),
								YawOf(Dc) + (Side > 0 ? -90.f : 90.f) + Rng.FRandRange(-14.f, 14.f), 1.0f, GateSteel, 0))
							{
								Host->RegisterPropCollider(C);
							}
						}
					}
					// a single palm to finish the vignette
					{
						FVector Dp;
						const FVector PPalm = RS.PosAt(Stage, At + 4.f, &Dp, Side * (CHW + 12.5f));
						if (CampOk(PPalm, CHW + 9.0f)) XPalm.Add(Xf(FVector(PPalm.X, PPalm.Y, PPalm.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.85f, 1.15f)));
					}
				}
			}
		}
		// SS10 palm promenade: palm crowns line the outer edge of the sidewalk (16.4-17.4 m) between the kerb
		// (sidewalk ends at 15.3 m) and the 21.5 m building line; skip the six grandstand bays (13.6-18.6 m).
		for (int32 I = 0; I < 68; ++I)
		{
			const float DistB = 12.f + I * 6.6f;
			if (DistB > L10 - 10.f) break;
			const float Side = (I & 1) ? 1.f : -1.f;
			const float StandB[3] = { Side > 0.f ? 40.f : 24.f, Side > 0.f ? 76.f : 58.f, Side > 0.f ? 112.f : 94.f };
			bool bClash = false;
			for (int32 S = 0; S < 3; ++S) if (FMath::Abs(DistB - StandB[S]) < 9.5f) bClash = true;
			if (bClash) continue;
			FVector Dd;
			const FVector Q = RS.PosAt(9, L10 - DistB, &Dd, Side * Rng.FRandRange(16.4f, 17.4f));
			XPalm.Add(Xf(FVector(Q.X, Q.Y, Q.Z - 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.9f, 1.2f)));
		}
	}
	// Sharm El-Sheikh city blocks along the final boulevard (both sides), mosque landmark.
	// Street section (SS10 road half width 8.5 m): road 8.5 | verge 2.6 | sidewalk 4.2 (11.1..15.3) | palm promenade
	// 16.4..17.4 | building line 21.5 m. Front-row facades sit on that line, second row is staggered behind at 48.5 m.
	// Frontages are the rebuilt mesh sizes (A 24.7, B 16.9, C 24.6, D 15.7, Mosque 20.5 m) spaced with 3.5-5 m gaps.
	{
		const float L10 = RS.StageLen(9);
		const float FrontLine = 21.5f, BackLine = 48.5f;
		auto AddBld = [&](TArray<FTransform>& Arr, float BackM, float Side, float FaceExtM, float YawOff, float Scale, float LineM)
		{
			FVector D;
			const float Lat = Side * (LineM + FaceExtM * Scale);
			const float AtM = FMath::Clamp(L10 - BackM, 8.f, L10 - 8.f);
			const FVector P = RS.PosAt(9, AtM, &D, Lat);
			const float Yaw = YawOf(D) + (Side > 0.f ? -90.f : 90.f) + YawOff;
			Arr.Add(Xf(FVector(P.X, P.Y, P.Z - 20.f), Yaw, Scale));
		};
		// Mesh front extent measured from the pivot towards the road: A balconies, B awning, C colonnade, D canopy, Mosque steps.
		const float ExtA = 9.4f, ExtB = 10.2f, ExtC = 8.3f, ExtD = 10.4f, ExtM = 12.6f;
		struct FBldSlot { TCHAR Type; float BackM; };
		// Right side (inland): C A B D repeating, 17 blocks from 18 m before the finish line to ~430 m.
		static const FBldSlot RSeq[] = {
			{ 'C', 30.3f }, { 'A', 59.0f }, { 'B', 83.3f }, { 'D', 103.0f }, { 'A', 127.2f }, { 'C', 155.8f }, { 'B', 180.0f },
			{ 'D', 199.8f }, { 'A', 224.0f }, { 'C', 252.6f }, { 'B', 276.8f }, { 'D', 296.6f }, { 'A', 320.8f }, { 'C', 349.4f },
			{ 'B', 373.6f }, { 'D', 393.4f }, { 'A', 417.6f },
		};
		// Left side (seaward): B A C [Mosque @112 m] D A C B D A C B D A C B, 16 blocks.
		static const FBldSlot LSeq[] = {
			{ 'B', 30.4f }, { 'A', 55.2f }, { 'C', 83.8f }, { 'M', 112.4f }, { 'D', 135.5f }, { 'A', 159.7f }, { 'C', 188.3f },
			{ 'B', 212.5f }, { 'D', 232.3f }, { 'A', 256.5f }, { 'C', 285.1f }, { 'B', 309.3f }, { 'D', 329.1f }, { 'A', 353.3f },
			{ 'C', 381.9f }, { 'B', 406.1f },
		};
		auto Place = [&](TCHAR Type, float BackM, float Side, float YawOff, float Scale, float LineM)
		{
			switch (Type)
			{
			case 'A': AddBld(XBldA, BackM, Side, ExtA, YawOff, Scale, LineM); break;
			case 'B': AddBld(XBldB, BackM, Side, ExtB, YawOff, Scale, LineM); break;
			case 'C': AddBld(XBldC, BackM, Side, ExtC, YawOff, Scale, LineM); break;
			case 'D': AddBld(XBldD, BackM, Side, ExtD, YawOff, Scale, LineM); break;
			default: AddBld(XMosque, BackM, Side, ExtM, YawOff, Scale, LineM); break;
			}
		};
		for (const FBldSlot& S : RSeq) Place(S.Type, S.BackM, 1.f, 0.f, 1.0f, FrontLine);
		for (const FBldSlot& S : LSeq) Place(S.Type, S.BackM, -1.f, 0.f, 1.0f, FrontLine);
		// Second-row skyline (16 blocks): 48.5 m facade line, yaw nudged +-6..11 deg and 1.00-1.04 scale for depth.
		static const FBldSlot R2[] = {
			{ 'D', 52.0f }, { 'A', 98.0f }, { 'B', 144.0f }, { 'D', 188.0f }, { 'C', 234.0f }, { 'A', 290.0f }, { 'D', 344.0f }, { 'B', 398.0f },
		};
		static const FBldSlot L2[] = {
			{ 'A', 50.0f }, { 'D', 94.0f }, { 'B', 138.0f }, { 'C', 182.0f }, { 'A', 236.0f }, { 'D', 292.0f }, { 'B', 348.0f }, { 'C', 402.0f },
		};
		static const float R2Yaw[8] = { 8.f, -10.f, 6.f, -8.f, 10.f, -6.f, 9.f, -7.f };
		static const float R2Scale[8] = { 1.04f, 1.02f, 1.00f, 1.03f, 1.04f, 1.00f, 1.02f, 1.00f };
		static const float L2Yaw[8] = { -9.f, 7.f, -11.f, 8.f, -6.f, 10.f, -8.f, 7.f };
		static const float L2Scale[8] = { 1.02f, 1.04f, 1.00f, 1.02f, 1.00f, 1.03f, 1.00f, 1.04f };
		for (int32 I = 0; I < 8; ++I)
		{
			Place(R2[I].Type, R2[I].BackM, 1.f, R2Yaw[I], R2Scale[I], BackLine);
			Place(L2[I].Type, L2[I].BackM, -1.f, L2Yaw[I], L2Scale[I], BackLine);
		}
	}
	// Boulders & crags: SS3 canyon walls, SS7 mountain, SS5 wadi, SS9 gravel shelf, SS4 coast.
	{
		auto Rocks = [&](int32 Stage, int32 Count, float LatMin, float LatMax, int32 SideMode, float SMin, float SMax, float StartM, float EndM)
		{
			const float Len = RS.StageLen(Stage);
			const float A0 = FMath::Clamp(StartM, 6.f, Len - 6.f), A1 = FMath::Clamp(EndM, A0 + 1.f, Len - 6.f);
			for (int32 I = 0; I < Count; ++I)
			{
				// Pick a candidate, reject it if it lands on ANY road leg, retry a few times with fresh samples.
				for (int32 Try = 0; Try < 6; ++Try)
				{
					const float At = FMath::Lerp(A0, A1, (I + Rng.FRand()) / Count);
					const float Side = SideMode == 0 ? ((I & 1) ? 1.f : -1.f) : SideMode;
					const float Lat = Side * Rng.FRandRange(LatMin, LatMax);
					FVector Dr;
					const FVector Pr = RS.PosAt(Stage, At, &Dr, Lat);
					const float Sc = Rng.FRandRange(SMin, SMax);
					const float Yaw = Rng.FRandRange(0.f, 360.f);
					if (!RouteClear(Pr, 5.0f + 1.6f * Sc)) continue;
					const FTransform Tr = Xf(FVector(Pr.X, Pr.Y, Pr.Z - 25.f * Sc), Yaw, Sc);
					// 西奈巨石改用高精度砂岩 Boulder_A/B (8k tris, box-UV, T_Sinai_Cliff PBR)；旧 PR SM_Rock_01..05 不再散布。
					const int32 Pick = Rng.RandRange(0, 1);
					(Pick == 0 ? XRock1 : XRock2).Add(Tr);
					break;
				}
			}
		};
		Rocks(2, 16, 11.f, 26.f, 0, 1.1f, 2.6f, 20.f, 980.f);
		Rocks(6, 14, 11.f, 24.f, 0, 1.2f, 3.2f, 20.f, 920.f);
		Rocks(4, 18, 9.f, 28.f, 0, 0.6f, 1.5f, 15.f, 800.f);
		Rocks(8, 16, 8.f, 22.f, 0, 0.7f, 1.7f, 12.f, 630.f);
		Rocks(3, 12, 8.f, 20.f, -1, 0.9f, 2.2f, 120.f, 1600.f);
		// The last few entries in XRock1..3 that are larger than 3 m are moved to the giant rock meshes.
		auto UpgradeGiants = [&](TArray<FTransform>& Src, TArray<FTransform>& Dst, int32 Want)
		{
			for (int32 I = Src.Num() - 1; I >= 0 && Want > 0; --I)
			{
				if (Src[I].GetScale3D().X >= 3.0f) { Dst.Add(Src[I]); Src.RemoveAtSwap(I); --Want; }
			}
		};
		// (SM_Rock_04/05 旧的平滑巨型团块在西奈不再使用：远景岩体改由高精度砂岩 mesa / cliff / spire 承担。)
		(void)UpgradeGiants;
	}
	// High-precision layered sandstone cliffs, mesas and spires (icosphere subdiv 5-6, box-projected UVs), textured
	// with the tiled PBR rock T_Sinai_Cliff / T_Sinai_Cliff_N through SpawnTexturedISM.
	{
		// SS3 red-rock canyon: interlocking cliff modules line both rims of the slot. Each module is seated ~40% of
		// its height into the carved sandstone shelf, so fluted strata faces rise out of the canyon flank to 42-56 m
		// above the road and read as continuous towering slot walls.
		const float Len3 = RS.StageLen(2);
		for (int32 SideI = 0; SideI < 2; ++SideI)
		{
			const float Side = SideI == 0 ? 1.f : -1.f;
			int32 K = 0;
			for (float At = 16.f; At < Len3 - 14.f; At += 21.f, ++K)
			{
				FVector D;
				const bool bMesa = (K % 4) == 3;
				// mesas are ~50 m wide, so they sit further out; cliff slabs hug the slot rim closer in.
				const float Lat = Side * (bMesa ? 46.f + Rng.FRandRange(-3.0f, 4.0f) : 33.f + Rng.FRandRange(-3.0f, 4.0f));
				const FVector P = RS.PosAt(2, At, &D, Lat);
				const float Sc = bMesa ? Rng.FRandRange(0.85f, 1.05f) : Rng.FRandRange(0.95f, 1.28f);
				const float Yaw = YawOf(D) + 90.f + Rng.FRandRange(-16.f, 16.f);
				const FVector Q(P.X, P.Y, P.Z - (bMesa ? 1450.f : 1320.f) * Sc);
				if (!RouteClear(P, bMesa ? 16.f : 11.f)) continue; // never let a rim block land on a neighbouring leg
				if (bMesa) XMesa.Add(Xf(Q, Yaw + 180.f, Sc)); // wider flat-topped block breaks the rhythm
				else ((K & 1) == 0 ? XCliffA : XCliffB).Add(Xf(Q, Yaw, Sc));
			}
		}
		// SS7 mountain climb: sandstone crags, spires and buttes stud the shoulders below the ridge (>= 30 m off the road).
		{
			const float Len7 = RS.StageLen(6);
			for (int32 I = 0; I < 12; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(30.f, Len7 - 30.f, (I + Rng.FRand()) / 12.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(30.f, 62.f));
				const float Sc = Rng.FRandRange(0.62f, 1.05f);
				if (!RouteClear(P, 8.f + 5.f * Sc)) continue;
				XSpire.Add(Xf(FVector(P.X, P.Y, P.Z - 380.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
			for (int32 I = 0; I < 5; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(40.f, Len7 - 40.f, (I + Rng.FRand()) / 5.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(34.f, 58.f));
				const float Sc = Rng.FRandRange(0.55f, 0.9f);
				if (!RouteClear(P, 8.f + 6.f * Sc)) continue;
				XCliffB.Add(Xf(FVector(P.X, P.Y, P.Z - 850.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
			for (int32 I = 0; I < 4; ++I)
			{
				FVector D;
				const float Side = (I & 1) ? 1.f : -1.f;
				const float At = FMath::Lerp(60.f, Len7 - 60.f, (I + Rng.FRand()) / 4.f);
				const FVector P = RS.PosAt(6, At, &D, Side * Rng.FRandRange(90.f, 150.f));
				const float Sc = Rng.FRandRange(0.8f, 1.3f);
				if (!RouteClear(P, 14.f + 12.f * Sc)) continue;
				XMesa.Add(Xf(FVector(P.X, P.Y, P.Z - 700.f * Sc), Rng.FRandRange(0.f, 360.f), Sc));
			}
		}
		// Distant buttes and spires framing the SS5 wadi, SS9 gravel shelf and SS2 dune highway horizons.
		{
			auto Backdrop = [&](int32 Stage, int32 Mesas, int32 Spires, float LatMin, float LatMax)
			{
				const float Len = RS.StageLen(Stage);
				const int32 Count = Mesas + Spires;
				for (int32 I = 0; I < Count; ++I)
				{
					FVector D;
					const float At = FMath::Lerp(40.f, Len - 40.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					const FVector P = RS.PosAt(Stage, At, &D, Side * Rng.FRandRange(LatMin, LatMax));
					const float Yaw = Rng.FRandRange(0.f, 360.f);
					if (I < Mesas)
					{
						const float Sc = Rng.FRandRange(1.0f, 1.7f);
						XMesa.Add(Xf(FVector(P.X, P.Y, P.Z - 800.f * Sc), Yaw, Sc));
					}
					else
					{
						const float Sc = Rng.FRandRange(0.9f, 1.5f);
						XSpire.Add(Xf(FVector(P.X, P.Y, P.Z - 350.f * Sc), Yaw, Sc));
					}
				}
			};
			Backdrop(4, 3, 5, 120.f, 220.f);   // SS5 dry riverbed
			Backdrop(8, 4, 6, 110.f, 210.f);   // SS9 gravel attack
			Backdrop(1, 2, 2, 230.f, 330.f);   // SS2 dune highway far horizon, clear of the crests
		}
	}
	// ---------------------------------------------------------------- P0: stage landmarks (one signature structure per stage)
	{
		auto AddLandmark = [&](const TCHAR* Mesh, int32 Stage, float Frac, float Side, float RadiusM, float Scale, float YawOff, int32 Var)
		{
			const float Len = RS.StageLen(Stage);
			const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
			FVector D;
			const FVector P = RS.PosAt(Stage, Len * Frac, &D, Side * (HW + RadiusM * 0.55f + 6.f));
			if (!RouteClear(P, RadiusM * 0.55f + 5.f)) return;
			const float Yaw = YawOf(D) + (Side > 0 ? -90.f : 90.f) + YawOff;
			if (UStaticMeshComponent* C = AddProp(Mesh, FVector(P.X, P.Y, P.Z - 14.f), Yaw, Scale, CityRock, Var))
				Host->RegisterPropCollider(C);
		};
		AddLandmark(TEXT("SM_Arch_01"), 2, 0.52f, 1.f, 9.f, 1.15f, 0.f, 0);         // SS3 canyon gate arch
		AddLandmark(TEXT("SM_Observatory"), 3, 0.74f, -1.f, 12.f, 1.0f, 0.f, 0);    // SS4 Red Sea observatory on the seaward shelf
		AddLandmark(TEXT("SM_WindTurbine"), 5, 0.58f, 1.f, 8.f, 1.05f, 0.f, 0);     // SS6 salt-flat turbine
		AddLandmark(TEXT("SM_WindTurbine"), 5, 0.74f, -1.f, 8.f, 1.05f, 0.f, 0);
		AddLandmark(TEXT("SM_RadioTower"), 6, 0.50f, 1.f, 10.f, 1.0f, 0.f, 0);      // SS7 summit relay mast
		AddLandmark(TEXT("SM_Container"), 7, 0.42f, 1.f, 6.f, 1.0f, 12.f, 0);      // SS8 dune-maze service container
		AddLandmark(TEXT("SM_Container"), 7, 0.44f, -1.f, 6.f, 1.0f, -15.f, 0);
		AddLandmark(TEXT("SM_Refuel"), 8, 0.30f, 1.f, 10.f, 1.0f, 0.f, 0);         // SS9 gravel service point
		AddLandmark(TEXT("SM_Observatory"), 3, 0.80f, 1.f, 12.f, 0.9f, 25.f, 0);   // SS4 inland hill outpost
	}
	// ---------------------------------------------------------------- Poly Haven CC0 scanned cliffs & boulders
	// Photogrammetry meshes from polyhaven.com (namaqualand collection): real 2K PBR albedo/normal, 60k-194k tris,
	// built with Nanite. They replace hand-made shapes wherever the route passes close to rock.
	TArray<FTransform> XPHCliff01, XPHCliff02, XPHB1, XPHB2, XPHB3, XPHB4, XPHB5;
	{
		// PH cliffs: long axis on local X (Cliff01 8.3x4.4x5.0 m, Cliff02 20.2x6.6x7.2 m), origin at the base.
		auto PHCliff = [&](int32 Stage, int32 Count, float LatMin, float LatMax, float ScMin, float ScMax, float SinkM, bool bAlongRoad, int32 MeshPick)
		{
			const float Len = RS.StageLen(Stage);
			for (int32 I = 0; I < Count; ++I)
			{
				for (int32 Try = 0; Try < 6; ++Try)
				{
					const float At = FMath::Lerp(30.f, Len - 30.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					FVector Dc;
					const FVector Pc = RS.PosAt(Stage, At, &Dc, Side * Rng.FRandRange(LatMin, LatMax));
					const float Sc = Rng.FRandRange(ScMin, ScMax);
					const float Yaw = bAlongRoad ? (YawOf(Dc) + Rng.FRandRange(-12.f, 12.f) + ((I & 1) ? 180.f : 0.f)) : Rng.FRandRange(0.f, 360.f);
					const int32 Pick = MeshPick >= 0 ? MeshPick : Rng.RandRange(0, 1);
					// Long scanned cliffs (~8-20 m half length at scale 1): keep them well clear of every road leg.
					if (!RouteClear(Pc, 8.0f + (Pick == 1 ? 6.0f : 3.0f) * Sc)) continue;
					(Pick == 0 ? XPHCliff01 : XPHCliff02).Add(Xf(FVector(Pc.X, Pc.Y, Pc.Z - SinkM * Sc), Yaw, Sc));
					break;
				}
			}
		};
		// SS3 canyon: tall Cliff02 walls flanking both rims along the slot + Cliff01 outcrops at the slot foot.
		PHCliff(2, 14, 34.f, 46.f, 2.2f, 3.1f, 280.f, true, 1);
		PHCliff(2, 10, 22.f, 32.f, 1.5f, 2.3f, 180.f, true, 0);
		// SS3 slot foot: a dense, staggered row of Cliff02 standing on the flat canyon bed (lat ~22 m, 18-23 m tall, 52-65 m
		// long) so the scanned red rock walls rise straight out of the gravel floor on both sides of the road.
		{
			const float Len3 = RS.StageLen(2);
			int32 K = 0;
			for (float At = 22.f; At < Len3 - 18.f; At += 46.f, ++K)
			{
				for (int32 SideI = 0; SideI < 2; ++SideI)
				{
					const float Side = SideI == 0 ? 1.f : -1.f;
					FVector D;
					const float Lat = Side * (22.f + Rng.FRandRange(-1.5f, 1.5f));
					const FVector P = RS.PosAt(2, At + (SideI == 0 ? 0.f : 23.f) + Rng.FRandRange(-4.f, 4.f), &D, Lat);
					const float Sc = Rng.FRandRange(2.6f, 3.2f);
					const float Yaw = YawOf(D) + (((K + SideI) & 1) ? 180.f : 0.f) + Rng.FRandRange(-7.f, 7.f);
					if (!RouteClear(P, 10.f)) continue;
					XPHCliff02.Add(Xf(FVector(P.X, P.Y, P.Z - 150.f * Sc), Yaw, Sc));
				}
			}
		}
		// SS5 wadi banks, SS4 coast inland, SS2 dune horizon, SS9 gravel shelf.
		PHCliff(4, 8, 22.f, 38.f, 1.2f, 1.9f, 280.f, false, 0);
		PHCliff(3, 5, 55.f, 95.f, 1.4f, 2.2f, 300.f, false, -1);
		PHCliff(1, 5, 140.f, 240.f, 2.2f, 3.4f, 520.f, false, -1);
		PHCliff(8, 4, 75.f, 125.f, 1.4f, 2.2f, 300.f, false, 0);

		// PH boulders (2.5 m scan rocks): B1 2.5x1.2x0.9, B2 2.4x3.1x1.5, B3 2.5x2.5x1.9, B4 1.4x0.8x0.5, B5 0.7x1.2x0.7 m.
		auto PHBoulders = [&](int32 Stage, int32 Count, float LatMin, float LatMax, float ScMin, float ScMax, float SinkM)
		{
			const float Len = RS.StageLen(Stage);
			for (int32 I = 0; I < Count; ++I)
			{
				for (int32 Try = 0; Try < 6; ++Try)
				{
					FVector Db;
					const float At = FMath::Lerp(8.f, Len - 8.f, (I + Rng.FRand()) / Count);
					const float Side = (I & 1) ? 1.f : -1.f;
					const FVector Pb = RS.PosAt(Stage, At, &Db, Side * Rng.FRandRange(LatMin, LatMax));
					const float Sc = Rng.FRandRange(ScMin, ScMax);
					// Scanned boulders reach ~2.5 m half width at scale 1: keep them + 4.5 m clear of every road leg.
					if (!RouteClear(Pb, 4.5f + 1.1f * Sc)) continue;
					const FTransform Tb = Xf(FVector(Pb.X, Pb.Y, Pb.Z - SinkM * Sc), Rng.FRandRange(0.f, 360.f), Sc);
					switch (Rng.RandRange(0, 4))
					{
					case 0: XPHB1.Add(Tb); break;
					case 1: XPHB2.Add(Tb); break;
					case 2: XPHB3.Add(Tb); break;
					case 3: XPHB4.Add(Tb); break;
					default: XPHB5.Add(Tb); break;
					}
					break;
				}
			}
		};
		PHBoulders(2, 10, 14.5f, 26.f, 1.0f, 2.2f, 18.f);   // SS3 canyon floor (kept off the racing-line shoulders)
		PHBoulders(6, 10, 10.f, 28.f, 0.9f, 2.2f, 18.f);   // SS7 mountain
		PHBoulders(4, 14, 8.f, 30.f, 1.0f, 2.4f, 18.f);    // SS5 wadi
		PHBoulders(3, 10, 7.5f, 30.f, 0.7f, 1.8f, 12.f);   // SS4 coast
		PHBoulders(1, 8, 8.f, 42.f, 0.7f, 1.7f, 14.f);     // SS2 dunes
		PHBoulders(7, 8, 7.5f, 36.f, 0.7f, 1.8f, 14.f);    // SS8 maze
		PHBoulders(8, 14, 7.f, 26.f, 0.8f, 2.2f, 14.f);    // SS9 gravel
		PHBoulders(5, 5, 55.f, 105.f, 0.8f, 1.6f, 14.f);   // SS6 salt pan rim
		// (西奈不再散布 PR 的低模 SM_Scrub 灌木：轮廓与高精度道具不协调。)
		// ---- Scene collision: every instanced prop type gets colliders (solid statics vs knockable small props) --------
		// Knockable small props (launched flying on impact): water barriers, flag poles, dune markers, tire stacks.
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Barrier"), XBarrier, GateSteel)) Host->RegisterISMKnockables(M, XBarrier, 55.f);
		BuildClothFlags(XFlag);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_FlagPole"), XFlag, GateSteel)) Host->RegisterISMKnockables(M, XFlag, 38.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_DuneMarker"), XMarker, GateSteel)) Host->RegisterISMKnockables(M, XMarker, 10.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_TireStack"), XTire, GateSteel)) Host->RegisterISMKnockables(M, XTire, 70.f);
		// Solid statics: thin round colliders for posts / trunks, oriented boxes for buildings, tents and rocks.
		// P11: SM_Sinai_LampPost spawn removed along with the street-lamp rows above.
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Tent"), XTent, CityRock)) Host->RegisterISMColliders(M, XTent, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Palm"), XPalm, PalmRock)) Host->RegisterISMColliders(M, XPalm, true, 52.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_A"), XBldA, CityRock)) Host->RegisterISMColliders(M, XBldA, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_B"), XBldB, CityRock)) Host->RegisterISMColliders(M, XBldB, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_C"), XBldC, CityRock)) Host->RegisterISMColliders(M, XBldC, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Building_D"), XBldD, CityRock)) Host->RegisterISMColliders(M, XBldD, false, 0.f, 1.f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Mosque"), XMosque, CityRock)) Host->RegisterISMColliders(M, XMosque, false, 0.f, 1.f);
		// UVScale converts the box UV baked into each mesh (Cliff 13 m / Mesa 18 m / Spire 12 m / Boulder 3 m) to the
		// world tile of T_Sinai_Cliff. The CLIFF_SIDE source photo covers only 1.83 m per repeat, so the old 4.5x on the
		// cliffs (2.9 m/tile) and 4.0x on the spires (3.0 m/tile) printed ~20 strata repeats down every 36 m wall and
		// read as dense noise. v8 (2026-12-22): 1.25x cliffs (10.4 m/tile), 1.2x mesa (15 m/tile), 1.2x spire (10 m/tile),
		// 0.9x boulders (3.3 m/tile) - strata now read as massive sandstone bands.
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Boulder_A"), XRock1, TEXT("T_Sinai_Cliff"), 0.9f)) Host->RegisterISMColliders(M, XRock1, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Boulder_B"), XRock2, TEXT("T_Sinai_Cliff"), 0.9f)) Host->RegisterISMColliders(M, XRock2, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Rock_04"), XRock4, RedRockS)) Host->RegisterISMColliders(M, XRock4, true, 0.f, 0.76f);
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Rock_05"), XRock5, RedRockS)) Host->RegisterISMColliders(M, XRock5, true, 0.f, 0.76f);
		// Slot-wall slabs must never cut across a hairpin apex: nudge any slab whose (terrain-clipped, car-height) footprint
		// comes within 8.8 m of the racing line straight outwards, so the road corridor stays drivable with a bit of run-off.
		Host->NudgeRocksClearOfRoute(XCliffA, TEXT("SM_Sinai_Cliff_A"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XCliffB, TEXT("SM_Sinai_Cliff_B"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XMesa, TEXT("SM_Sinai_Mesa"), 6, 880.f);
		Host->NudgeRocksClearOfRoute(XSpire, TEXT("SM_Sinai_Spire"), 3, 880.f);
		Host->NudgeRocksClearOfRoute(XPHCliff01, TEXT("SM_PH_Cliff01"), 4, 880.f);
		Host->NudgeRocksClearOfRoute(XPHCliff02, TEXT("SM_PH_Cliff02"), 4, 880.f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Cliff_A"), XCliffA, TEXT("T_Sinai_Cliff"), 1.25f)) Host->RegisterRockISM(M, XCliffA, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Cliff_B"), XCliffB, TEXT("T_Sinai_Cliff"), 1.25f)) Host->RegisterRockISM(M, XCliffB, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Mesa"), XMesa, TEXT("T_Sinai_Cliff"), 1.2f)) Host->RegisterRockISM(M, XMesa, 6);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_Sinai_Spire"), XSpire, TEXT("T_Sinai_Cliff"), 1.2f)) Host->RegisterRockISM(M, XSpire, 3);
		// Poly Haven scanned models (own UVs + 2K photo textures, UVScale 1).
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Cliff01"), XPHCliff01, TEXT("T_PH_Cliff01_diff"))) Host->RegisterRockISM(M, XPHCliff01, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Cliff02"), XPHCliff02, TEXT("T_PH_Cliff02_diff"))) Host->RegisterRockISM(M, XPHCliff02, 4);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder1"), XPHB1, TEXT("T_PH_Boulder1_diff"))) Host->RegisterISMColliders(M, XPHB1, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder2"), XPHB2, TEXT("T_PH_Boulder2_diff"))) Host->RegisterISMColliders(M, XPHB2, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder3"), XPHB3, TEXT("T_PH_Boulder3_diff"))) Host->RegisterISMColliders(M, XPHB3, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder4"), XPHB4, TEXT("T_PH_Boulder4_diff"))) Host->RegisterISMColliders(M, XPHB4, true, 0.f, 0.72f);
		if (UInstancedStaticMeshComponent* M = SpawnTexturedISM(TEXT("SM_PH_Boulder5"), XPHB5, TEXT("T_PH_Boulder5_diff"))) Host->RegisterISMColliders(M, XPHB5, true, 0.f, 0.72f);

		// ---- Multi-event start / finish dressing: Endurance (3), Sprint Cup (4), Khamsin Rush (5) --------------------
		// Event 0's full 10-stage dressing above is unchanged; the other three Sinai events get their own start
		// gantry, finish arch and flag chute at the first / last control of their independent routes.
		{
			static const int32 ExtraEvents[3] = { 3, 4, 5 };
			TArray<FTransform> XEvFlag;
			for (int32 Ei = 0; Ei < 3; ++Ei)
			{
				const int32 Ev = ExtraEvents[Ei];
				const int32 LastCtrl = FFuelEvents::Get(Ev).ControlMeters.Num() - 1;
				const FVector PS = FFuelTracks::ControlPosCm(Ev, 0);
				const FVector DS = FFuelTracks::ControlDir(Ev, 0);
				const FVector PSg(PS.X, PS.Y, FFuelTerrain::SinaiMeshHeightCm(PS.X, PS.Y) - 12.f);
				if (UStaticMeshComponent* G = AddProp(TEXT("SM_Sinai_Gantry"), PSg, YawOf(DS), 1.0f, GateSteel, 0))
					Host->RegisterGantryLegs(G, 8.5f, 0.98f, 1.35f, 4.2f);
				const FVector PF = FFuelTracks::ControlPosCm(Ev, LastCtrl);
				const FVector DF = FFuelTracks::ControlDir(Ev, LastCtrl);
				const FVector PFg(PF.X, PF.Y, FFuelTerrain::SinaiMeshHeightCm(PF.X, PF.Y) - 12.f);
				AddProp(TEXT("SM_Sinai_FinishGate"), PFg, YawOf(DF), 1.0f, GateSteel, 0);
				for (int32 Fi = 0; Fi < 10; ++Fi)
				{
					const float AtM = 12.f + Fi * 14.f;
					const FVector R(-DS.Y, DS.X, 0.f);
					for (int32 Side = -1; Side <= 1; Side += 2)
					{
						const FVector Q = PS + DS * (AtM * 100.f) + R * (Side * 950.f);
						const float Z = FFuelTerrain::SinaiMeshHeightCm(Q.X, Q.Y);
						XEvFlag.Add(FTransform(FRotator(0.f, YawOf(DS), 0.f), FVector(Q.X, Q.Y, Z), FVector(1.f)));
					}
				}
			}
			if (XEvFlag.Num() > 0)
			{
				if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_FlagPole"), XEvFlag, GateSteel))
					Host->RegisterISMKnockables(M, XEvFlag, 38.f);
			}
		}
	}
}


// =================================================================================================
// Sculta ground props (SM_Prop_*): high-detail rally paddock / trackside clutter modelled in Sculta
// (ArtSource/Sculta/props/*.sculta) with dedicated PBR instances MI_Prop_* (Tools/import_sculta_props.py).
// Kept out of ApplyPalette so their authored albedo / normal / roughness textures survive intact.
// =================================================================================================
UInstancedStaticMeshComponent* AFuelSinaiMap::SpawnPropISM(const TCHAR* MeshName, const TArray<FTransform>& Xf)
{
	if (Xf.Num() == 0 || !Host) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-SCULTA] Missing Sculta prop mesh: %s"), MeshName);
		return nullptr;
	}
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(ISM);
	ISM->SetupAttachment(SceneRoot);
	ISM->RegisterComponent();
	ISM->SetStaticMesh(SM);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCastShadow(true);
	ISM->SetCullDistances(0, 42000);
	ISM->AddInstances(Xf, false, true, false);
	SinaiISMs.Add(ISM);
	return ISM;
}
