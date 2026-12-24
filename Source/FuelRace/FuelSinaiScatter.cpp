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

void AFuelSinaiMap::BuildScultaProps()
{
	if (!Host) return;
	using namespace FuelSinaiLocal;
	auto YawOf = [](const FVector& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); };
	auto RightOf = [](const FVector& D) { return FVector(-D.Y, D.X, 0.f); };
	TMap<FString, TArray<FTransform>> X;
	auto GroundZ = [](const FVector& P) { return FFuelTerrain::SinaiMeshHeightCm(P.X, P.Y); };
	// Put: world position (XY cm, Z evaluated on the terrain mesh), yaw, uniform scale, optional sink in cm.
	auto Put = [&X, &GroundZ](const TCHAR* Mesh, const FVector2D& XY, float YawDeg, float Scale, float SinkCm = 2.f, float Pitch = 0.f, float Roll = 0.f)
	{
		const float Z = GroundZ(FVector(XY.X, XY.Y, 0.f));
		if (Z < 30.f) return; // sea / below water line
		X.FindOrAdd(FString(Mesh)).Add(FTransform(FRotator(Pitch, YawDeg, Roll), FVector(XY.X, XY.Y, Z - SinkCm), FVector(Scale)));
	};
	FFuelSinaiRouteSampler RS; RS.Init(0);
	FRandomStream Rng(90211);

	// ------------------------------------------------------------ paddock / service park at the start line
	{
		const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
		const FVector D0 = FFuelTracks::ControlDir(0, 0).GetSafeNormal2D();
		const FVector R0 = RightOf(D0);
		const float Yaw0 = YawOf(D0);
		const FVector2D S(P0.X - D0.X * 1150.f + R0.X * 1500.f, P0.Y - D0.Y * 1150.f + R0.Y * 1500.f);
		auto Park = [&](const TCHAR* Mesh, float FwdM, float RightM, float YawOff, float Scale = 1.f, float Sink = 1.f)
		{
			const FVector2D XY(S.X + D0.X * FwdM * 100.f + R0.X * RightM * 100.f, S.Y + D0.Y * FwdM * 100.f + R0.Y * RightM * 100.f);
			Put(Mesh, XY, Yaw0 + YawOff, Scale, Sink);
		};
		// fuel & fluid corner
		Park(TEXT("SM_Prop_OilDrumSilver"), 0.00f, 0.00f, 12.f);
		Park(TEXT("SM_Prop_OilDrumSilver"), 0.72f, 0.04f, 47.f);
		Park(TEXT("SM_Prop_OilDrumSilver"), 1.44f, -0.03f, 88.f);
		Park(TEXT("SM_Prop_YellowDrum"), 0.36f, 0.86f, 25.f);
		Park(TEXT("SM_Prop_YellowDrum"), 1.12f, 0.90f, -18.f);
		Park(TEXT("SM_Prop_JerryCan"), 1.86f, -0.34f, 20.f);
		Park(TEXT("SM_Prop_JerryCan"), 1.84f, -0.78f, -35.f);
		Park(TEXT("SM_Prop_JerryCan"), 2.42f, -0.62f, 68.f);
		// tool bench
		Park(TEXT("SM_Prop_Toolbox"), 2.20f, 0.28f, 14.f);
		Park(TEXT("SM_Prop_Toolbox"), 2.24f, 0.94f, -9.f, 0.92f);
		Park(TEXT("SM_Prop_PartsTray"), 2.78f, 0.20f, 6.f);
		Park(TEXT("SM_Prop_PartsTray"), 2.78f, 0.78f, -12.f);
		Park(TEXT("SM_Prop_WorkGloves"), 3.26f, 0.42f, 24.f);
		Park(TEXT("SM_Prop_TireGauge"), 3.24f, 0.92f, 40.f);
		Park(TEXT("SM_Prop_TapeRollYellow"), 3.10f, -0.16f, 0.f);
		Park(TEXT("SM_Prop_WebbingRoll"), 3.44f, -0.28f, 18.f);
		Park(TEXT("SM_Prop_Crowbar"), 3.52f, 0.58f, 72.f);
		Park(TEXT("SM_Prop_FireExtinguisher"), 0.18f, 1.52f, 0.f);
		Park(TEXT("SM_Prop_FireExtinguisher"), 2.10f, 1.62f, 35.f);
		Park(TEXT("SM_Prop_DuffelBag"), 0.86f, 1.34f, 8.f);
		Park(TEXT("SM_Prop_DuffelBag"), 2.72f, 1.86f, -22.f);
		Park(TEXT("SM_Prop_WheelChock"), 3.70f, 1.02f, 90.f);
		Park(TEXT("SM_Prop_WheelChock"), 3.98f, 0.76f, 82.f);
		Park(TEXT("SM_Prop_BeaconLight"), 0.06f, 2.26f, 0.f);
		Park(TEXT("SM_Prop_BeaconLight"), 3.44f, 2.24f, 0.f);
		Park(TEXT("SM_Prop_TireStack"), -0.92f, 0.62f, 15.f);
		Park(TEXT("SM_Prop_OldTire"), -0.92f, 1.62f, 0.f);
		Park(TEXT("SM_Prop_OldTire"), -0.34f, 2.28f, 0.f);
		Park(TEXT("SM_Prop_RustWheel"), -0.42f, -0.02f, 90.f);
		Park(TEXT("SM_Prop_RustWheel"), -0.46f, -0.70f, 78.f);
		Park(TEXT("SM_Prop_RecoveryBoard"), 1.24f, 2.92f, 4.f);
		Park(TEXT("SM_Prop_TractionMat"), 2.10f, 3.02f, 8.f);
		Park(TEXT("SM_Prop_SpeedBump"), 4.10f, 3.86f, 0.f);
		Park(TEXT("SM_Prop_CheckSign"), 2.94f, -1.62f, 180.f);
		Park(TEXT("SM_Prop_TriWarn"), 4.36f, -1.84f, 25.f);
		Park(TEXT("SM_Prop_ReflectorSign"), 4.96f, -2.56f, 10.f);
		Park(TEXT("SM_Prop_ConcreteBlock"), 5.30f, 2.04f, 14.f);
		Park(TEXT("SM_Prop_ConcreteBlock"), 4.72f, 2.36f, -8.f);
		Park(TEXT("SM_Prop_ConcreteJerseyLow"), 5.02f, -1.16f, 0.f);
		Park(TEXT("SM_Prop_ConcreteJerseyLow"), 5.02f, 0.28f, 0.f);
		Park(TEXT("SM_Prop_WaterBarrier"), 6.24f, -2.36f, 0.f);
		Park(TEXT("SM_Prop_WaterBarrier"), 6.24f, -0.92f, 0.f);
		Park(TEXT("SM_Prop_AFrameBarrierRed"), 6.56f, 1.42f, 4.f);
		Park(TEXT("SM_Prop_BarricadeBoard"), 4.24f, 3.26f, 10.f);
		Park(TEXT("SM_Prop_BarricadeBoard"), 5.84f, 3.22f, -8.f);
		Park(TEXT("SM_Prop_Sandbag"), 5.62f, 2.66f, 10.f);
		Park(TEXT("SM_Prop_Sandbag"), 5.66f, 2.94f, -4.f);
		Park(TEXT("SM_Prop_Sandbag"), 5.90f, 2.80f, 22.f);
	}
	// ------------------------------------------------------------ stage-side dressing
	for (int32 Stage = 0; Stage < FuelConst::SinaiStageCount; ++Stage)
	{
		const float Len = RS.StageLen(Stage);
		if (Len < 40.f) continue;
		const float HWm = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		// (1) cone taper at the stage start, both shoulders
		for (float At = 5.f; At < 30.f; At += 3.2f)
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				FVector P = RS.PosAt(Stage, At + (Side > 0 ? 0.9f : 0.f), nullptr, Side * (HWm + 0.86f));
				Put(TEXT("SM_Prop_TrafficCone"), FVector2D(P.X, P.Y), Rng.FRandRange(0.f, 360.f), 1.f);
			}
		}
		// (2) W-beam guardrail runs along the outside of tighter bends
		for (float At = 30.f; At < Len - 26.f; At += 9.f)
		{
			FVector D1, D2;
			RS.PosAt(Stage, At, &D1, 0.f);
			RS.PosAt(Stage, At + 10.f, &D2, 0.f);
			const float Cross = FVector::CrossProduct(D1, D2).Z;
			if (FMath::Abs(Cross) < 0.17f) continue;
			const int32 Side = (Cross > 0.f) ? 1 : -1; // outside of the bend
			const float Yaw = YawOf(D1) + 90.f;
			for (int32 K = 0; K < 4; ++K)
			{
				FVector P = RS.PosAt(Stage, At + K * 1.96f, &D1, 0.f);
				const FVector R = RightOf(D1);
				const FVector2D XY(P.X + R.X * Side * (HWm + 1.55f) * 100.f, P.Y + R.Y * Side * (HWm + 1.55f) * 100.f);
				Put(TEXT("SM_Prop_WBeamGuardrail"), XY, Yaw + (Side < 0 ? 180.f : 0.f), 1.f, 3.f);
			}
			At += 4.f;
		}
		// (3) reflector posts + instruction boards
		int32 SignIdx = 0;
		for (float At = 22.f; At < Len - 12.f; At += 58.f, ++SignIdx)
		{
			const int32 Side = (SignIdx % 2 == 0) ? 1 : -1;
			FVector D;
			FVector P = RS.PosAt(Stage, At, &D, Side * (HWm + 1.55f));
			Put(TEXT("SM_Prop_ReflectorSign"), FVector2D(P.X, P.Y), YawOf(D) + (Side > 0 ? 180.f : 0.f) + 12.f, 1.f, 3.f);
			if (SignIdx % 2 == 1)
			{
				FVector P2 = RS.PosAt(Stage, At + 14.f, &D, -Side * (HWm + 1.95f));
				Put(TEXT("SM_Prop_CheckSign"), FVector2D(P2.X, P2.Y), YawOf(D) + 168.f, 1.f, 2.f);
			}
		}
		// (4) roadside scatter: tyres, concrete, drums, barriers, warning signage
		static const TCHAR* Scatter[] = {
			TEXT("SM_Prop_GreenCone"), TEXT("SM_Prop_ConcreteBlock"), TEXT("SM_Prop_ConcreteBollard"), TEXT("SM_Prop_ConcreteJerseyLow"),
			TEXT("SM_Prop_OldTire"), TEXT("SM_Prop_TireStack"), TEXT("SM_Prop_RustWheel"), TEXT("SM_Prop_Sandbag"),
			TEXT("SM_Prop_BarricadeBoard"), TEXT("SM_Prop_AFrameBarrierRed"), TEXT("SM_Prop_WaterBarrier"), TEXT("SM_Prop_RecoveryBoard"),
			TEXT("SM_Prop_TractionMat"), TEXT("SM_Prop_TriWarn"), TEXT("SM_Prop_TrafficCone"), TEXT("SM_Prop_ConcreteBollard") };
		const int32 NumScatter = UE_ARRAY_COUNT(Scatter);
		for (float At = 18.f + Rng.FRandRange(0.f, 8.f); At < Len - 14.f; At += Rng.FRandRange(8.5f, 15.f))
		{
			const int32 Side = Rng.FRand() < 0.5f ? -1 : 1;
			FVector D;
			const float Off = Side * (HWm + Rng.FRandRange(1.9f, 4.4f));
			FVector P = RS.PosAt(Stage, At, &D, Off);
			const TCHAR* Mesh = Scatter[Rng.RandRange(0, NumScatter - 1)];
			// heavy snow-cap objects: skip cluster spam by nudging duplicates apart
			Put(Mesh, FVector2D(P.X, P.Y), YawOf(D) + Rng.FRandRange(-25.f, 25.f) + (Rng.FRand() < 0.5f ? 0.f : 180.f), Rng.FRandRange(0.94f, 1.08f), 2.f);
			if (Rng.FRand() < 0.35f)
			{
				FVector P2 = RS.PosAt(Stage, At + Rng.FRandRange(0.8f, 1.6f), &D, Off + Side * Rng.FRandRange(0.7f, 1.2f));
				Put(Scatter[Rng.RandRange(0, NumScatter - 1)], FVector2D(P2.X, P2.Y), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(0.92f, 1.06f), 2.f);
			}
		}
		}
	// stage gates share the single Sinai route (index 0) -> dress both sides of every gate once
	for (int32 B = 1; B <= 9; ++B)
	{
		const int32 Ctrl = FFuelTracks::GateControl(0, B - 1);
		const FVector P = FFuelTracks::ControlPosCm(0, Ctrl);
		const FVector D = FFuelTracks::ControlDir(0, Ctrl);
		const FVector R = RightOf(D);
		const float Yaw = YawOf(D);
		auto Side2 = [&](float LatM, float AlongM) { return FVector2D(P.X + R.X * LatM * 100.f + D.X * AlongM * 100.f, P.Y + R.Y * LatM * 100.f + D.Y * AlongM * 100.f); };
		for (int32 S = -1; S <= 1; S += 2)
		{
			Put(TEXT("SM_Prop_Sandbag"), Side2(S * 11.2f, -2.6f), Yaw + 16.f * S, 1.f, 2.f);
			Put(TEXT("SM_Prop_Sandbag"), Side2(S * 11.5f, -1.8f), Yaw - 10.f * S, 0.96f, 2.f);
			Put(TEXT("SM_Prop_Sandbag"), Side2(S * 11.1f, -1.1f), Yaw + 24.f * S, 1.02f, 2.f);
			Put(TEXT("SM_Prop_TriWarn"), Side2(S * 11.9f, 3.6f), Yaw + (S > 0 ? 180.f : 0.f) - 14.f * S, 1.f, 2.f);
			Put(TEXT("SM_Prop_AFrameBarrierRed"), Side2(S * 12.2f, 8.4f), Yaw + 90.f, 1.f, 2.f);
			Put(TEXT("SM_Prop_WaterBarrier"), Side2(S * 12.4f, 12.2f), Yaw + 90.f, 1.f, 2.f);
			Put(TEXT("SM_Prop_BeaconLight"), Side2(S * 10.9f, 2.4f), Yaw, 1.f, 2.f);
		}
	}
	// ------------------------------------------------------------ push buckets into ISMs
	int32 Total = 0, Meshes = 0;
	for (auto& KV : X)
	{
		if (SpawnPropISM(*KV.Key, KV.Value)) { ++Meshes; Total += KV.Value.Num(); }
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SCULTA] prop ISMs=%d instances=%d"), Meshes, Total);
}

void AFuelSinaiMap::BuildDecor()
{
	if (!Host) return;
	// P14 (user): "去掉赛道上的所有地面以上物体，按照以下规则重新布置":
	//   1. plants + gravel are placed ONLY inside terrain depressions (low-lying swales / basins), densely and
	//      following the shape of the hollow itself; the deepest closed basins additionally carry groves of palms;
	//   2. the scanned thin-shell cliffs (SM_FH_NamaqualandCliff01/02) are no longer placed anywhere.
	// The old roadside cactus rows, the shoulder pebble ISM and the PolyForge corridor scatter are gone, so nothing
	// hovers over the stages any more.  BuildScultaProps() stays retired (P11).
	BuildDesertScatter();
}


// =================================================================================================
// P11: PolyForge / Poly Haven CC0 desert scatter — scanned rocks, desert plants and rally-outpost items
//   * SM_FH_* meshes are converted bottom-centre pivots (ArtSource/Blender/ph_forge_gltf2fbx.py), so every
//     instance is planted at the lowest terrain sample under its footprint minus a sink fraction -> never floats
//   * uniform random yaw + bounded pitch/roll -> no two instances face the same way
//   * UHierarchicalInstancedStaticMeshComponent batches with SetCullDistances -> cluster (view-frustum) culling
//     plus per-component max draw distance for far-away instances.
// =================================================================================================
namespace
{
	struct FFHScatterDef
	{
		const TCHAR* Mesh;
		float W, H, D;   // mesh bbox in metres (Tools/ph_forge_models.json)
		float Weight;
		float MinSc, MaxSc;
		float Sink;      // fraction of the scaled height buried under the terrain surface
		float CullCm;    // end cull distance (cm)
		int32 TexCount;  // material slots / diffuse textures (1 = T_FH_<Name>_diff, extra _diff1..)
		bool bFoliage;   // masked foliage master (has T_FH_<Name>_diff_alpha)
	};

	const FFHScatterDef GFH_Rocks[] = {
		{ TEXT("SM_FH_NamaqualandBoulder02"), 2.53f, 0.88f, 1.23f, 1.15f, 0.75f, 1.40f, 0.16f, 75000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder03"), 2.41f, 1.47f, 3.07f, 1.15f, 0.60f, 1.20f, 0.18f, 80000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder04"), 2.52f, 1.90f, 2.50f, 1.05f, 0.55f, 1.15f, 0.16f, 80000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder05"), 1.36f, 0.54f, 0.75f, 1.25f, 0.75f, 1.60f, 0.18f, 60000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder06"), 0.67f, 0.65f, 1.21f, 1.20f, 0.75f, 1.70f, 0.20f, 55000.f, 1, false },
		{ TEXT("SM_FH_Boulder01"),            1.27f, 1.00f, 1.83f, 1.05f, 0.70f, 1.40f, 0.16f, 70000.f, 1, false },
		{ TEXT("SM_FH_RockFace02"),           2.71f, 2.47f, 2.13f, 0.65f, 0.80f, 1.50f, 0.20f, 80000.f, 1, false },
		{ TEXT("SM_FH_RockFace01"),           4.95f, 3.56f, 3.83f, 0.35f, 0.80f, 1.55f, 0.20f, 90000.f, 1, false },
		{ TEXT("SM_FH_SandRocksSmall01"),     4.63f, 0.53f, 3.88f, 0.75f, 0.80f, 1.60f, 0.24f, 65000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulders01"), 1.06f, 0.25f, 0.59f, 0.95f, 0.85f, 1.80f, 0.22f, 35000.f, 1, false },
	};

	const FFHScatterDef GFH_Cliffs[] = {
		{ TEXT("SM_FH_NamaqualandCliff01"),   8.28f, 4.96f, 4.39f, 1.0f, 0.85f, 1.55f, 0.22f, 115000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandCliff02"),  20.23f, 7.18f, 6.59f, 1.0f, 0.80f, 1.30f, 0.24f, 140000.f, 1, false },
	};

	// medium / large desert plants (alpha-masked foliage where Poly Haven ships an opacity map)
	const FFHScatterDef GFH_Plants[] = {
		{ TEXT("SM_FH_Shrub02"),              6.05f, 1.70f, 2.29f, 1.10f, 0.60f, 1.25f, 0.05f, 42000.f, 1, true },
		{ TEXT("SM_FH_WildRooibosBush"),      2.28f, 0.54f, 0.84f, 1.35f, 0.75f, 1.50f, 0.05f, 32000.f, 1, true },
		{ TEXT("SM_FH_SearsiaLucida"),        4.78f, 2.34f, 2.84f, 0.95f, 0.60f, 1.25f, 0.05f, 48000.f, 1, true },
		{ TEXT("SM_FH_OthonnaCerarioides"),   3.97f, 1.97f, 1.80f, 0.95f, 0.65f, 1.30f, 0.05f, 48000.f, 1, true },
		{ TEXT("SM_FH_DideltaSpinosa"),       2.12f, 2.07f, 4.56f, 0.55f, 0.55f, 1.10f, 0.05f, 65000.f, 1, true },
		{ TEXT("SM_FH_SearsiaBurchellii"),    8.36f, 3.25f, 5.05f, 0.40f, 0.55f, 1.00f, 0.05f, 80000.f, 1, true },
		{ TEXT("SM_FH_LeipoldtiaSchultzei"),  2.31f, 0.32f, 0.81f, 0.65f, 0.65f, 1.20f, 0.05f, 52000.f, 1, true },
		{ TEXT("SM_FH_QuiverTree01"),         1.18f, 2.72f, 0.97f, 1.00f, 0.60f, 1.25f, 0.04f, 75000.f, 2, false },
		{ TEXT("SM_FH_QuiverTree02"),         0.87f, 1.47f, 0.88f, 0.90f, 0.70f, 1.40f, 0.04f, 55000.f, 1, true },
		{ TEXT("SM_FH_FlowerGazania"),        1.48f, 0.17f, 0.70f, 0.60f, 0.60f, 1.10f, 0.04f, 42000.f, 1, true },
		{ TEXT("SM_FH_DeadTreeTrunk02"),      4.05f, 1.06f, 1.06f, 0.40f, 0.60f, 1.10f, 0.08f, 52000.f, 1, false },
		{ TEXT("SM_FH_TreeStump01"),          1.43f, 0.57f, 1.59f, 0.50f, 0.60f, 1.10f, 0.08f, 38000.f, 1, false },
		{ TEXT("SM_FH_DeadTreeTrunk"),        3.05f, 0.29f, 0.28f, 0.55f, 0.70f, 1.20f, 0.08f, 38000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverTrunk"),      0.31f, 1.99f, 0.27f, 0.85f, 0.70f, 1.20f, 0.06f, 34000.f, 1, false },
		{ TEXT("SM_FH_DryBranchesMedium01"),  1.06f, 0.34f, 1.30f, 0.75f, 0.70f, 1.30f, 0.08f, 24000.f, 1, false },
	};

	// low ground cover: tiny stones / leaves / succulents / flowers (cheap, short cull distance, no shadow)
	const FFHScatterDef GFH_Clutter[] = {
		{ TEXT("SM_FH_NamaqualandRocks01"),   1.45f, 0.15f, 0.22f, 1.10f, 0.80f, 1.90f, 0.25f, 18000.f, 1, false },
		{ TEXT("SM_FH_Rock07"),               0.17f, 0.14f, 0.32f, 0.95f, 0.80f, 1.80f, 0.25f, 16000.f, 1, false },
		{ TEXT("SM_FH_Rock09"),               0.07f, 0.03f, 0.14f, 0.80f, 0.80f, 2.00f, 0.25f, 12000.f, 1, false },
		{ TEXT("SM_FH_Stone01"),              0.15f, 0.07f, 0.09f, 0.85f, 0.80f, 1.80f, 0.25f, 12000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandStones01"),  1.02f, 0.08f, 0.11f, 0.65f, 0.70f, 1.50f, 0.35f, 25000.f, 1, false },
		{ TEXT("SM_FH_BarkDebris01"),         1.21f, 0.11f, 0.67f, 0.55f, 0.80f, 1.40f, 0.15f, 20000.f, 1, false },
		{ TEXT("SM_FH_CheiridopsisSucculent"), 2.16f, 0.27f, 0.96f, 0.90f, 0.80f, 1.60f, 0.05f, 18000.f, 1, true },
		{ TEXT("SM_FH_CrystallineIceplant"),  1.69f, 0.08f, 0.74f, 0.80f, 0.80f, 1.80f, 0.06f, 13000.f, 1, true },
		{ TEXT("SM_FH_DryQuiverLeaf"),        0.40f, 0.42f, 0.19f, 0.60f, 0.80f, 1.50f, 0.08f, 12000.f, 1, false },
		{ TEXT("SM_FH_FlowerEmpodium"),       1.32f, 0.27f, 0.28f, 0.70f, 0.80f, 1.60f, 0.05f, 12000.f, 1, true },
		{ TEXT("SM_FH_FlowerHeliophila"),     2.75f, 0.40f, 1.42f, 0.45f, 0.80f, 1.40f, 0.07f, 16000.f, 1, true },
		{ TEXT("SM_FH_FlowerStinkkruid"),     1.71f, 0.18f, 0.30f, 0.70f, 0.80f, 1.60f, 0.06f, 12000.f, 1, true },
		{ TEXT("SM_FH_FlowerUrsinia"),        2.19f, 0.17f, 0.34f, 0.70f, 0.80f, 1.60f, 0.06f, 12000.f, 1, true },
		{ TEXT("SM_FH_Shrub03"),              1.37f, 0.40f, 0.15f, 0.55f, 0.70f, 1.40f, 0.08f, 14000.f, 1, true },
		{ TEXT("SM_FH_Shrub01"),              2.59f, 0.40f, 0.22f, 0.45f, 0.70f, 1.20f, 0.08f, 28000.f, 1, true },
		{ TEXT("SM_FH_DeadQuiverBranch01"),   0.25f, 0.44f, 0.23f, 0.65f, 0.70f, 1.30f, 0.08f, 18000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverBranch02"),   0.29f, 0.53f, 0.20f, 0.65f, 0.70f, 1.30f, 0.08f, 18000.f, 1, false },
	};

	// desert-rally outpost items (crates / barrels / pots), placed in small camps off the road
	const FFHScatterDef GFH_Items[] = {
		{ TEXT("SM_FH_WoodenCrate01"),        0.83f, 0.35f, 0.41f, 1.00f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenCrate02"),        0.53f, 0.46f, 1.17f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenBarrels01"),      4.44f, 0.96f, 3.34f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 3, false },
		{ TEXT("SM_FH_OldMilitaryCrate"),     1.82f, 0.30f, 0.98f, 0.65f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_Barrel03"),             0.63f, 0.93f, 0.64f, 0.70f, 0.80f, 1.20f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_CeramicPot"),           0.66f, 0.37f, 0.50f, 0.60f, 0.80f, 1.30f, 0.03f, 30000.f, 1, false },
		{ TEXT("SM_FH_BrassPot01"),           0.30f, 0.29f, 0.30f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
		{ TEXT("SM_FH_WoodenBucket01"),       0.37f, 0.55f, 0.34f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
	};
}

UHierarchicalInstancedStaticMeshComponent* AFuelSinaiMap::SpawnFHScatter(const TCHAR* MeshName, const TArray<FTransform>& Xf, int32 TexCount, bool bFoliage, float CullCm, bool bCastShadow)
{
	if (Xf.Num() == 0) return nullptr;
	UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, FuelSinaiLocal::MeshPath(MeshName));
	if (!SM)
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] Missing FH scatter mesh: %s"), MeshName);
		return nullptr;
	}
	if (!GroundMaster) GroundMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround"));
	UMaterialInterface* FoliageMaster = bFoliage ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiFoliage.M_SinaiFoliage"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (!FoliageMaster && !GroundMaster) return nullptr;

	UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None);
	AddInstanceComponent(HISM);
	HISM->SetupAttachment(SceneRoot);
	HISM->RegisterComponent();
	HISM->SetStaticMesh(SM);
	HISM->SetMobility(EComponentMobility::Movable);
	HISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HISM->SetGenerateOverlapEvents(false);
	HISM->SetCastShadow(bCastShadow);

	// one MID per material slot: slot i samples T_FH_<Name>_diff (+ suffix 1, 2, ... for multi-material models)
	const FString ShortName = FString(MeshName);
	const FString BaseTex = FString::Printf(TEXT("T_FH_%s_diff"), *ShortName.RightChop(6));
	const int32 NumSlots = FMath::Max(1, HISM->GetNumMaterials());
	for (int32 Slot = 0; Slot < NumSlots; ++Slot)
	{
		const int32 TI = FMath::Clamp(Slot, 0, FMath::Max(0, TexCount - 1));
		const FString TexName = TI == 0 ? BaseTex : FString::Printf(TEXT("%s%d"), *BaseTex, TI);
		UMaterialInstanceDynamic* MID = nullptr;
		if (FoliageMaster)
		{
			const FString Key = FString::Printf(TEXT("fhf|%s"), *TexName);
			if (TObjectPtr<UMaterialInstanceDynamic>* Found = MIDCache.Find(Key)) MID = Found->Get();
			if (!MID)
			{
				MID = UMaterialInstanceDynamic::Create(FoliageMaster, this);
				auto LoadTex = [](const FString& N) -> UTexture*
				{
					return LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Textures/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
				};
				if (UTexture* T = LoadTex(TexName)) MID->SetTextureParameterValue(TEXT("Tex"), T);
				if (UTexture* N = LoadTex(TexName + TEXT("_N"))) MID->SetTextureParameterValue(TEXT("NormalTex"), N);
				if (UTexture* A = LoadTex(TexName + TEXT("_alpha"))) MID->SetTextureParameterValue(TEXT("AlphaTex"), A);
				// P12: per-model ARM map (R=roughness, G=AO, B=metallic) instead of the flat 0.85 roughness
				if (UTexture* RT = LoadTex(TexName + TEXT("_arm"))) MID->SetTextureParameterValue(TEXT("RoughTex"), RT);
				MID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
				MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
				MIDCache.Add(Key, MID);
				MapMIDs.Add(MID);
			}
		}
		else
		{
			const FString Key = FString::Printf(TEXT("fh|%s"), *TexName);
			MID = MakeSurfaceMID(GroundMaster, *TexName, *Key, 1.0f);
		}
		if (MID) HISM->SetMaterial(Slot, MID);
	}

	HISM->AddInstances(Xf, false, true, false);
	HISM->SetCullDistances(0, FMath::RoundToInt(CullCm)); // view-frustum cluster culling + max draw distance
	SinaiISMs.Add(HISM);
	return HISM;
}

void AFuelSinaiMap::BuildDesertScatter()
{
	if (!Host) return;
	using namespace FuelSinaiLocal;
	FFuelSinaiRouteSampler RS; RS.Init(0);
	const double T0 = FPlatformTime::Seconds();
	FRandomStream Rng(60417); // deterministic build

	auto MakeCumRange = [](const FFHScatterDef* Defs, int32 Num) -> TArray<float>
	{
		TArray<float> Cum; float S = 0.f;
		for (int32 I = 0; I < Num; ++I) { S += Defs[I].Weight; Cum.Add(S); }
		return Cum;
	};
	auto MakeCumList = [](const FFHScatterDef* Defs, const int32* Idx, int32 Num) -> TArray<float>
	{
		TArray<float> Cum; float S = 0.f;
		for (int32 K = 0; K < Num; ++K) { S += Defs[Idx[K]].Weight; Cum.Add(S); }
		return Cum;
	};
	const int32 NRock = UE_ARRAY_COUNT(GFH_Rocks), NPlant = UE_ARRAY_COUNT(GFH_Plants), NClut = UE_ARRAY_COUNT(GFH_Clutter);
	// gravel / boulders come from the Poly Haven rock set: the small ones carpet the hollow floor, the big ones line
	// its rim.  GFH_Cliffs (scanned thin-shell cliff shells) are deliberately NOT used any more (P14).
	static const int32 SmallRockIdx[] = { 0, 3, 4, 8, 9 };
	static const int32 AllRockIdx[] = { 0, 1, 2, 3, 4, 5, 8, 9 };
	const int32 NSmallRock = UE_ARRAY_COUNT(SmallRockIdx), NAllRock = UE_ARRAY_COUNT(AllRockIdx);
	const TArray<float> CumRock = MakeCumList(GFH_Rocks, SmallRockIdx, NSmallRock);
	const TArray<float> CumBoulder = MakeCumList(GFH_Rocks, AllRockIdx, NAllRock);
	const TArray<float> CumPlant = MakeCumRange(GFH_Plants, NPlant);
	const TArray<float> CumClut = MakeCumRange(GFH_Clutter, NClut);
	auto PickIdx = [&Rng](const TArray<float>& Cum, const int32* Idx) -> int32
	{
		const float R = Rng.FRand() * Cum.Last();
		for (int32 I = 0; I < Cum.Num(); ++I) if (R <= Cum[I]) return Idx ? Idx[I] : I;
		return Idx ? Idx[Cum.Num() - 1] : Cum.Num() - 1;
	};
	TArray<TArray<FTransform>> RockXf, PlantXf, ClutXf;
	RockXf.SetNum(NRock); PlantXf.SetNum(NPlant); ClutXf.SetNum(NClut);
	TArray<FTransform> PalmXf;
	const float MinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 3000.f, MaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 3000.f;
	const float MinY = -FuelConst::SinaiPlayHalfCm + 3000.f, MaxY = FuelConst::SinaiPlayHalfCm - 3000.f;

	// lowest / highest terrain sample under the footprint (+-R, 8 rim directions + centre): the lowest sample anchors
	// the instance (no corner or centre ever hovers on a slope) and the spread gate keeps wide multi-object sets off steep ground.
	auto SampleGround = [](float X, float Y, float R, float& OutMin, float& OutMax)
	{
		float Lo = FFuelTerrain::SinaiMeshHeightCm(X, Y), Hi = Lo;
		auto S = [&](float PX, float PY)
		{
			const float Z = FFuelTerrain::SinaiMeshHeightCm(PX, PY);
			Lo = FMath::Min(Lo, Z); Hi = FMath::Max(Hi, Z);
		};
		S(X + R, Y); S(X - R, Y); S(X, Y + R); S(X, Y - R);
		const float D = R * 0.7071f;
		S(X + D, Y + D); S(X - D, Y - D); S(X + D, Y - D); S(X - D, Y + D);
		OutMin = Lo; OutMax = Hi;
	};
	auto Place = [&](const FFHScatterDef& Df, TArray<FTransform>& Out, float X, float Y, float MinClearCm) -> bool
	{
		if (X < MinX || X > MaxX || Y < MinY || Y > MaxY) return false;
		int32 Sg; float Dcm;
		FFuelTerrain::SinaiNearest(X, Y, Sg, Dcm);
		const float Hw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
		if (Dcm < Hw + MinClearCm) return false;
		const float FootprintM = FMath::Max(Df.W, Df.D);
		const bool bWide = FootprintM > 3.0f; // Poly Haven multi-object set (row / grove / barrel pile)
		const float Sc = Rng.FRandRange(Df.MinSc, bWide ? FMath::Min(Df.MaxSc, 1.0f) : Df.MaxSc);
		const float Rad = 0.40f * FootprintM * Sc * 100.f;
		float ZLo, ZHi;
		SampleGround(X, Y, Rad, ZLo, ZHi);
		if (ZLo < 30.f) return false; // sea / shoreline
		if (ZHi - ZLo > FMath::Max(38.f, 0.30f * Df.H * Sc * 100.f)) return false; // too steep for this asset
		FRotator Rot;
		Rot.Yaw = Rng.FRandRange(0.f, 360.f);
		const float Tilt = (Df.Sink >= 0.10f) ? 11.f : 4.f;
		Rot.Pitch = Rng.FRandRange(-Tilt, Tilt);
		Rot.Roll = Rng.FRandRange(-Tilt, Tilt);
		Out.Add(FTransform(Rot, FVector(X, Y, ZLo - Df.Sink * Df.H * Sc * 100.f), FVector(Sc)));
		return true;
	};

	// ---- hollow detector ----------------------------------------------------------------------------------------
	// D = 0.55 * (mean terrain on a 28 m ring - h) + 0.45 * (mean terrain on a 72 m ring - h).
	// A point on a plain slope averages to ~0; only concave ground (swales at the foot of dunes, wadi beds, closed
	// basins) is positive.  h < 60 cm (sea / beach) is excluded.
	auto HollowDepthCm = [](float X, float Y) -> float
	{
		const float H = FFuelTerrain::SinaiMeshHeightCm(X, Y);
		if (H < 60.f) return 0.f;
		float S1 = 0.f, S2 = 0.f;
		for (int32 K = 0; K < 8; ++K)
		{
			const float A = K * 0.7853982f;
			const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
			S1 += FFuelTerrain::SinaiMeshHeightCm(X + Ca * 2800.f, Y + Sa * 2800.f);
			S2 += FFuelTerrain::SinaiMeshHeightCm(X + Ca * 7200.f, Y + Sa * 7200.f);
		}
		const float D1 = S1 * 0.125f - H, D2 = S2 * 0.125f - H;
		const float D = 0.55f * D1 + 0.45f * D2;
		return D > 0.f ? D : 0.f;
	};
	// cheap 4-sample pre-test so only real candidates pay for the full 16-sample ring
	auto RoughHollowCm = [](float X, float Y) -> float
	{
		const float H = FFuelTerrain::SinaiMeshHeightCm(X, Y);
		if (H < 60.f) return -1.e3f;
		float S = 0.f;
		for (int32 K = 0; K < 4; ++K)
		{
			const float A = K * 1.5707963f + 0.42f;
			S += FFuelTerrain::SinaiMeshHeightCm(X + FMath::Cos(A) * 3800.f, Y + FMath::Sin(A) * 3800.f);
		}
		return S * 0.25f - H;
	};

int32 NearPlants = 0, NearRocks = 0, Clutters = 0, Palms = 0, Groves = 0;
	const int32 CapPlants = 12000, CapRocks = 6000, CapClut = 11000, CapPalm = 1300;

	// ---- palm grove: only in the deepest hollows, planted as a cluster so it reads as a stand of palms ----------
	auto PlantPalmGrove = [&](float PX, float PY, float D)
	{
		if (Palms >= CapPalm) return;
		const float PF = FMath::Clamp((D - 520.f) / 420.f, 0.f, 1.f);
		++Groves;
		const int32 Num = Rng.RandRange(3, 5) + (Rng.FRand() < PF ? 2 : 0);
		const float GroveR = Rng.FRandRange(420.f, 860.f);
		for (int32 K = 0; K < Num && Palms < CapPalm; ++K)
		{
			const float Ang = Rng.FRandRange(0.f, 6.2832f);
			const float Rd = FMath::Sqrt(Rng.FRand()) * GroveR;
			const float X = PX + FMath::Cos(Ang) * Rd, Y = PY + FMath::Sin(Ang) * Rd;
			if (X < MinX || X > MaxX || Y < MinY || Y > MaxY) continue;
			int32 Sg; float Dcm;
			FFuelTerrain::SinaiNearest(X, Y, Sg, Dcm);
			const float RoadHw = FFuelTerrain::SinaiRoadHalfWidthCm(FMath::Clamp(Sg, 0, FuelConst::SinaiStageCount - 1));
			if (Dcm < RoadHw + 420.f) continue;
			const float Z = FFuelTerrain::SinaiMeshHeightCm(X, Y);
			if (Z < 60.f) continue;
			// reject steep spots for palms (their trunk footprint would hang off the slope)
			const float Zx = FFuelTerrain::SinaiMeshHeightCm(X + 90.f, Y), Zy = FFuelTerrain::SinaiMeshHeightCm(X, Y + 90.f);
			if (FMath::Abs(Zx - Z) > 110.f || FMath::Abs(Zy - Z) > 110.f) continue;
			const float Sc = Rng.FRandRange(0.82f, 1.28f);
			PalmXf.Add(FTransform(FRotator(Rng.FRandRange(-3.f, 3.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-3.f, 3.f)),
				FVector(X, Y, Z - 12.f), FVector(Sc)));
			++Palms;
		}
	};

	// ---- dense hollow-floor dressing: plants + gravel + tiny stones, 1-4 items per selected cell ----------------
	auto FillHollow = [&](float PX, float PY, float D)
	{
		const float Fill = FMath::Clamp((D - 240.f) / 420.f, 0.f, 1.f);
		int32 Count = 1;
		if (D > 420.f) ++Count;
		if (Rng.FRand() < Fill) ++Count;
		if (D > 640.f && Rng.FRand() < 0.55f) ++Count;
		for (int32 K = 0; K < Count; ++K)
		{
			const float Ang = Rng.FRandRange(0.f, 6.2832f);
			const float Rad = K == 0 ? Rng.FRandRange(0.f, 110.f) : Rng.FRandRange(80.f, 300.f);
			const float X = PX + FMath::Cos(Ang) * Rad, Y = PY + FMath::Sin(Ang) * Rad;
			const float Kind = Rng.FRand();
			if (Kind < 0.40f)
			{
				if (NearPlants >= CapPlants) continue;
				const int32 I = PickIdx(CumPlant, nullptr);
				if (Place(GFH_Plants[I], PlantXf[I], X, Y, 330.f)) ++NearPlants;
			}
			else if (Kind < 0.68f)
			{
				if (NearRocks >= CapRocks) continue;
				const int32 I = PickIdx(CumRock, SmallRockIdx);
				if (Place(GFH_Rocks[I], RockXf[I], X, Y, 300.f)) ++NearRocks;
			}
			else if (Kind < 0.86f)
			{
				if (Clutters >= CapClut) continue;
				const int32 I = PickIdx(CumClut, nullptr);
				if (Place(GFH_Clutter[I], ClutXf[I], X, Y, 280.f)) ++Clutters;
			}
			else
			{
				if (NearRocks >= CapRocks) continue;
				const int32 I = PickIdx(CumBoulder, AllRockIdx);
				if (Place(GFH_Rocks[I], RockXf[I], X, Y, 380.f)) ++NearRocks;
			}
		}
	};

	// ---- scan the corridor on both sides ---------------------------------------------------------------
	// Pass 1: coarse 8.4 m x 9.2 m probe (4 ring samples), then a jittered 2x2 fine pass at full resolution.
	// Every fine sample that is a hollow (D >= 240 cm) becomes a candidate with an exponential-race key
	//   score = ln(U) / w,  w = clamp((D - 240) / 420, 0.02, 1)
	// so that each stage's fixed budget is a weighted sample WITHOUT replacement over its whole length: density follows
	// depth (deep basins fill solid, shallow swales stay sparse) and the budget is spread evenly along the stage
	// instead of being eaten by the first few kilometres.
	struct FHollowCand { float X, Y, D, Score; };
	const int32 BudgetCells = 1150, BudgetGroves = 45;
	int32 Cands = 0, LowCells = 0, Taken = 0;
	for (int32 Stage = 0; Stage < FuelConst::SinaiStageCount; ++Stage)
	{
		const float Len = RS.StageLen(Stage);
		if (Len < 20.f) continue;
		const float Hwm = FFuelTerrain::SinaiRoadHalfWidthCm(Stage) * 0.01f;
		const float OffStart = Hwm + 5.5f, OffEnd = Hwm + 118.f;
		TArray<FHollowCand> Pool, DeepPool;
		for (float At = 0.f; At < Len; At += 8.4f)
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				for (float Off = OffStart; Off < OffEnd; Off += 9.2f)
				{
					++Cands;
					const FVector C = RS.PosAt(Stage, At, nullptr, Side * Off);
					if (C.X < MinX || C.X > MaxX || C.Y < MinY || C.Y > MaxY) continue;
					if (RoughHollowCm(C.X, C.Y) < 150.f) continue;
					for (int32 SY = 0; SY < 2; ++SY)
					{
						for (int32 SX = 0; SX < 2; ++SX)
						{
							const float FAt = At + (SX - 0.5f) * 4.2f + Rng.FRandRange(-1.1f, 1.1f);
							const float FOff = Off + (SY - 0.5f) * 4.6f + Rng.FRandRange(-1.1f, 1.1f);
							if (FAt < 2.f || FAt > Len - 2.f) continue;
							const FVector P = RS.PosAt(Stage, FAt, nullptr, Side * FOff);
							if (P.X < MinX || P.X > MaxX || P.Y < MinY || P.Y > MaxY) continue;
							const float D = HollowDepthCm(P.X, P.Y);
							if (D < 240.f) continue;
							++LowCells;
							const float W = FMath::Clamp((D - 240.f) / 420.f, 0.02f, 1.f);
							const float Score = FMath::Loge(FMath::Max(1.e-6f, Rng.FRand())) / W;
							Pool.Add({ static_cast<float>(P.X), static_cast<float>(P.Y), D, Score });
							if (D >= 520.f) DeepPool.Add({ static_cast<float>(P.X), static_cast<float>(P.Y), D, Score });
						}
					}
				}
			}
		}
		Pool.Sort([](const FHollowCand& A, const FHollowCand& B) { return A.Score > B.Score; });
		DeepPool.Sort([](const FHollowCand& A, const FHollowCand& B) { return A.Score > B.Score; });
		const int32 NTake = FMath::Min(Pool.Num(), BudgetCells);
		for (int32 I = 0; I < NTake; ++I) { FillHollow(Pool[I].X, Pool[I].Y, Pool[I].D); ++Taken; }
		const int32 NDeep = FMath::Min(DeepPool.Num(), BudgetGroves);
		for (int32 I = 0; I < NDeep && Palms < CapPalm; ++I) PlantPalmGrove(DeepPool[I].X, DeepPool[I].Y, DeepPool[I].D);
	}

	// ---- spawn HISM batches --------------------------------------------------------------------------------------
	int32 Comps = 0, Inst = 0, CompRocks = 0, CompPlants = 0, CompClut = 0;
	auto SpawnBucket = [&](const FFHScatterDef& Df, const TArray<FTransform>& Xf, bool bShadow)
	{
		if (Xf.Num() == 0) return;
		if (SpawnFHScatter(Df.Mesh, Xf, Df.TexCount, Df.bFoliage, Df.CullCm, bShadow)) { ++Comps; Inst += Xf.Num(); }
	};
	for (int32 I = 0; I < NRock; ++I) { CompRocks += RockXf[I].Num(); SpawnBucket(GFH_Rocks[I], RockXf[I], true); }
	for (int32 I = 0; I < NPlant; ++I) { CompPlants += PlantXf[I].Num(); SpawnBucket(GFH_Plants[I], PlantXf[I], true); }
	for (int32 I = 0; I < NClut; ++I) { CompClut += ClutXf[I].Num(); SpawnBucket(GFH_Clutter[I], ClutXf[I], false); }
	if (PalmXf.Num() > 0)
	{
		if (UInstancedStaticMeshComponent* M = SpawnISM(TEXT("SM_Sinai_Palm"), PalmXf, FLinearColor(0.30f, 0.24f, 0.17f)))
		{
			// palms are the only tall dressing left -> trunk collider so they can be hit when driving off-road
			Host->RegisterISMColliders(M, PalmXf, true, 52.f, 1.f);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-FHSCATTER] P14 hollow scatter: HISM comps=%d instances=%d (rocks=%d plants=%d clutter=%d palms=%d groves=%d) lowCells=%d taken=%d cands=%d time=%.2fs"),
		Comps, Inst, CompRocks, CompPlants, CompClut, Palms, Groves, LowCells, Taken, Cands, FPlatformTime::Seconds() - T0);
}
