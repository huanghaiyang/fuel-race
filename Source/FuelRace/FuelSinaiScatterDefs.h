#pragma once

#include "CoreMinimal.h"

// =================================================================================================
// P11 / P22 / P23 / P24 / P25 — PolyForge (Poly Haven, CC0) desert scatter catalogue for the Sinai map.
// Extracted from FuelSinaiScatter.cpp so both the map builder (component factory) and the P24 runtime
// streamer (FuelSinaiScatterStream.cpp) share one table.
//
//   * SM_FH_* meshes are converted bottom-centre pivots (ArtSource/Blender/ph_forge_gltf2fbx.py), so every
//     instance is planted at the lowest terrain sample under its footprint minus a sink fraction -> never floats.
//   * W/H/D = mesh bbox in metres at scale 1; Sink = fraction of the scaled height buried under the terrain.
//   * CullCm = HISM max draw distance (cm).  P24 trimmed the tiny stuff (grass / clutter / small rocks) from
//     100-250 m down to 45-90 m and shrubs/rocks/faces to 140-420 m: a 16k-triangle tuft is invisible detail
//     beyond a few dozen metres, and the frame budget is better spent on the dense NEAR field the streamer
//     generates around the camera.  Trees keep 700-900 m silhouettes.
//   * P25 (user: "树木太小，应该随机放大，还有其他物体也一样"): MinSc / MaxSc widened and raised for every
//     table.  Trees now grow to 9-24 m (was 6-12 m); boulders / shrubs / grass / clutter roll the same wide
//     range, and the P22 "wide set <= 1.0" clamp in Place() is gone (it pinned the big shrubs, rock faces and
//     grass rows to scale <= 1 - those were the objects that still read as small in the field).
// =================================================================================================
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

namespace FuelScatterDefs
{
	// GFH_Cliffs (scanned thin-shell cliff shells, SM_FH_NamaqualandCliff01/02) are deliberately NOT placed
	// anywhere any more (P14: "s3赛道旁出现的薄壳未闭合岩石，需要去掉"); the uassets stay in the project.
	inline const FFHScatterDef GFH_Rocks[] = {
		{ TEXT("SM_FH_NamaqualandBoulder02"), 2.53f, 0.88f, 1.23f, 1.15f, 0.95f, 2.30f, 0.16f, 34000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder03"), 2.41f, 1.47f, 3.07f, 1.15f, 0.85f, 2.10f, 0.18f, 36000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder04"), 2.52f, 1.90f, 2.50f, 1.05f, 0.85f, 2.10f, 0.16f, 36000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder05"), 1.36f, 0.54f, 0.75f, 1.25f, 1.00f, 2.60f, 0.18f, 28000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulder06"), 0.67f, 0.65f, 1.21f, 1.20f, 1.00f, 2.80f, 0.20f, 22000.f, 1, false },
		{ TEXT("SM_FH_Boulder01"),            1.27f, 1.00f, 1.83f, 1.05f, 0.95f, 2.40f, 0.16f, 28000.f, 1, false },
		{ TEXT("SM_FH_RockFace02"),           2.71f, 2.47f, 2.13f, 0.65f, 1.00f, 2.10f, 0.20f, 44000.f, 1, false },
		{ TEXT("SM_FH_RockFace01"),           4.95f, 3.56f, 3.83f, 0.35f, 1.00f, 2.00f, 0.20f, 52000.f, 1, false },
		{ TEXT("SM_FH_SandRocksSmall01"),     4.63f, 0.53f, 3.88f, 0.75f, 1.00f, 2.10f, 0.24f, 30000.f, 1, false },
		{ TEXT("SM_FH_NamaqualandBoulders01"), 1.06f, 0.25f, 0.59f, 0.95f, 1.00f, 2.80f, 0.22f, 16000.f, 1, false },
	};

	// medium / large desert plants (alpha-masked foliage where Poly Haven ships an opacity map)
	inline const FFHScatterDef GFH_Plants[] = {
		{ TEXT("SM_FH_Shrub02"),              6.05f, 1.70f, 2.29f, 1.10f, 0.85f, 2.00f, 0.05f, 20000.f, 1, true },
		{ TEXT("SM_FH_WildRooibosBush"),      2.28f, 0.54f, 0.84f, 1.35f, 0.95f, 2.20f, 0.05f, 14000.f, 1, true },
		{ TEXT("SM_FH_SearsiaLucida"),        4.78f, 2.34f, 2.84f, 0.95f, 0.80f, 1.90f, 0.05f, 24000.f, 1, true },
		{ TEXT("SM_FH_OthonnaCerarioides"),   3.97f, 1.97f, 1.80f, 0.95f, 0.85f, 2.00f, 0.05f, 24000.f, 1, true },
		{ TEXT("SM_FH_DideltaSpinosa"),       2.12f, 2.07f, 4.56f, 0.55f, 0.80f, 1.80f, 0.05f, 28000.f, 1, true },
		{ TEXT("SM_FH_SearsiaBurchellii"),    8.36f, 3.25f, 5.05f, 0.40f, 0.75f, 1.60f, 0.05f, 38000.f, 1, true },
		{ TEXT("SM_FH_LeipoldtiaSchultzei"),  2.31f, 0.32f, 0.81f, 0.65f, 0.85f, 1.90f, 0.05f, 20000.f, 1, true },
		{ TEXT("SM_FH_QuiverTree01"),         1.18f, 2.72f, 0.97f, 1.00f, 1.20f, 2.80f, 0.04f, 34000.f, 2, false },
		{ TEXT("SM_FH_QuiverTree02"),         0.87f, 1.47f, 0.88f, 0.90f, 1.00f, 2.30f, 0.04f, 26000.f, 1, true },
		{ TEXT("SM_FH_FlowerGazania"),        1.48f, 0.17f, 0.70f, 0.60f, 0.80f, 1.80f, 0.04f, 14000.f, 1, true },
		{ TEXT("SM_FH_DeadTreeTrunk02"),      4.05f, 1.06f, 1.06f, 0.40f, 0.80f, 1.70f, 0.08f, 22000.f, 1, false },
		{ TEXT("SM_FH_TreeStump01"),          1.43f, 0.57f, 1.59f, 0.50f, 0.80f, 1.70f, 0.08f, 16000.f, 1, false },
		{ TEXT("SM_FH_DeadTreeTrunk"),        3.05f, 0.29f, 0.28f, 0.55f, 0.90f, 1.90f, 0.08f, 16000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverTrunk"),      0.31f, 1.99f, 0.27f, 0.85f, 0.90f, 2.00f, 0.06f, 14000.f, 1, false },
		{ TEXT("SM_FH_DryBranchesMedium01"),  1.06f, 0.34f, 1.30f, 0.75f, 0.90f, 2.00f, 0.08f, 10000.f, 1, false },
	};

	// P22/P23/P25: external Poly Haven trees replace the retired built-in SM_Sinai_Palm.  3 material slots per tree
	// (bark / leaves / branches), opaque leaves -> M_SinaiGround, TexCount = 3.  Planted only on the flat floor
	// of deep valleys ("不要在坡上放置，要放置到谷地") and grown to real wadi-tree stature (P25: 9 - 24 m tall).
	inline const FFHScatterDef GFH_Trees[] = {
		{ TEXT("SM_FH_IslandTree01"),   4.75f, 5.03f, 4.82f, 1.00f, 2.80f, 4.80f, 0.03f, 92000.f, 3, false }, // 14.1 - 24.1 m
		{ TEXT("SM_FH_IslandTree02"),   4.13f, 3.41f, 4.07f, 1.10f, 3.00f, 5.20f, 0.03f, 84000.f, 3, false }, // 10.2 - 17.7 m
		{ TEXT("SM_FH_IslandTree03"),   2.97f, 2.62f, 2.91f, 1.05f, 3.40f, 5.80f, 0.03f, 76000.f, 3, false }, // 8.9 - 15.2 m
		{ TEXT("SM_FH_TreeSmall02"),    2.92f, 4.56f, 4.30f, 0.90f, 3.00f, 5.00f, 0.03f, 84000.f, 3, false }, // 13.7 - 22.8 m
	};

	// grass tufts / weeds / low shrubs (alpha-masked M_SinaiFoliage; no shadow casting, short cull distance)
	inline const FFHScatterDef GFH_Grass[] = {
		{ TEXT("SM_FH_GrassMedium01"),   5.61f, 0.33f, 0.34f, 1.00f, 0.90f, 1.90f, 0.06f, 8000.f, 1, true },
		{ TEXT("SM_FH_GrassMedium02"),   1.31f, 0.43f, 0.41f, 1.10f, 0.95f, 2.00f, 0.06f, 6500.f, 1, true },
		{ TEXT("SM_FH_GrassBermuda01"),  1.69f, 0.14f, 0.16f, 1.00f, 1.00f, 2.20f, 0.06f, 5000.f, 1, false },
		{ TEXT("SM_FH_Dandelion01"),     4.21f, 0.17f, 0.26f, 0.60f, 0.95f, 1.90f, 0.06f, 5500.f, 1, true },
		{ TEXT("SM_FH_WeedPlant02"),     2.12f, 0.07f, 0.29f, 0.90f, 1.00f, 2.20f, 0.06f, 4500.f, 1, true },
		{ TEXT("SM_FH_Shrub04"),         0.58f, 0.22f, 0.15f, 0.95f, 0.95f, 2.00f, 0.06f, 6000.f, 1, true },
	};

	// low ground cover: tiny stones / leaves / succulents / flowers (cheap, short cull distance, no shadow)
	inline const FFHScatterDef GFH_Clutter[] = {
		{ TEXT("SM_FH_NamaqualandRocks01"),   1.45f, 0.15f, 0.22f, 1.10f, 1.00f, 2.60f, 0.25f, 8000.f, 1, false },
		{ TEXT("SM_FH_Rock07"),               0.17f, 0.14f, 0.32f, 0.95f, 1.00f, 2.60f, 0.25f, 7000.f, 1, false },
		{ TEXT("SM_FH_Rock09"),               0.07f, 0.03f, 0.14f, 0.80f, 1.00f, 2.90f, 0.25f, 5500.f, 1, false },
		{ TEXT("SM_FH_Stone01"),              0.15f, 0.07f, 0.09f, 0.85f, 1.00f, 2.60f, 0.25f, 5500.f, 1, false },
		{ TEXT("SM_FH_NamaqualandStones01"),  1.02f, 0.08f, 0.11f, 0.65f, 0.90f, 2.20f, 0.35f, 9000.f, 1, false },
		{ TEXT("SM_FH_BarkDebris01"),         1.21f, 0.11f, 0.67f, 0.55f, 0.90f, 2.00f, 0.15f, 7000.f, 1, false },
		{ TEXT("SM_FH_CheiridopsisSucculent"), 2.16f, 0.27f, 0.96f, 0.90f, 1.00f, 2.20f, 0.05f, 7000.f, 1, false },
		{ TEXT("SM_FH_CrystallineIceplant"),  1.69f, 0.08f, 0.74f, 0.80f, 1.00f, 2.40f, 0.06f, 5500.f, 1, true },
		{ TEXT("SM_FH_DryQuiverLeaf"),        0.40f, 0.42f, 0.19f, 0.60f, 1.00f, 2.20f, 0.08f, 5000.f, 1, false },
		{ TEXT("SM_FH_FlowerEmpodium"),       1.32f, 0.27f, 0.28f, 0.70f, 1.00f, 2.20f, 0.05f, 5000.f, 1, true },
		{ TEXT("SM_FH_FlowerHeliophila"),     2.75f, 0.40f, 1.42f, 0.45f, 1.00f, 2.20f, 0.07f, 7500.f, 1, true },
		{ TEXT("SM_FH_FlowerStinkkruid"),     1.71f, 0.18f, 0.30f, 0.70f, 1.00f, 2.20f, 0.06f, 5000.f, 1, true },
		{ TEXT("SM_FH_FlowerUrsinia"),        2.19f, 0.17f, 0.34f, 0.70f, 1.00f, 2.20f, 0.06f, 5000.f, 1, true },
		{ TEXT("SM_FH_Shrub03"),              1.37f, 0.40f, 0.15f, 0.55f, 0.90f, 2.00f, 0.08f, 6500.f, 1, true },
		{ TEXT("SM_FH_Shrub01"),              2.59f, 0.40f, 0.22f, 0.45f, 0.90f, 1.90f, 0.08f, 9000.f, 1, true },
		{ TEXT("SM_FH_DeadQuiverBranch01"),   0.25f, 0.44f, 0.23f, 0.65f, 0.90f, 2.00f, 0.08f, 7000.f, 1, false },
		{ TEXT("SM_FH_DeadQuiverBranch02"),   0.29f, 0.53f, 0.20f, 0.65f, 0.90f, 2.00f, 0.08f, 7000.f, 1, false },
	};

	// desert-rally outpost items (crates / barrels / pots) — kept for a future outpost pass, not streamed.
	inline const FFHScatterDef GFH_Items[] = {
		{ TEXT("SM_FH_WoodenCrate01"),        0.83f, 0.35f, 0.41f, 1.00f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenCrate02"),        0.53f, 0.46f, 1.17f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_WoodenBarrels01"),      4.44f, 0.96f, 3.34f, 0.85f, 0.75f, 1.15f, 0.03f, 35000.f, 3, false },
		{ TEXT("SM_FH_OldMilitaryCrate"),     1.82f, 0.30f, 0.98f, 0.65f, 0.75f, 1.15f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_Barrel03"),             0.63f, 0.93f, 0.64f, 0.70f, 0.80f, 1.20f, 0.03f, 35000.f, 1, false },
		{ TEXT("SM_FH_CeramicPot"),           0.66f, 0.37f, 0.50f, 0.60f, 0.80f, 1.30f, 0.03f, 30000.f, 1, false },
		{ TEXT("SM_FH_BrassPot01"),           0.30f, 0.29f, 0.30f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
		{ TEXT("SM_FH_WoodenBucket01"),       0.37f, 0.55f, 0.34f, 0.60f, 0.80f, 1.30f, 0.03f, 25000.f, 1, false },
	};

	inline constexpr int32 NumRocks = UE_ARRAY_COUNT(GFH_Rocks);
	inline constexpr int32 NumPlants = UE_ARRAY_COUNT(GFH_Plants);
	inline constexpr int32 NumTrees = UE_ARRAY_COUNT(GFH_Trees);
	inline constexpr int32 NumGrass = UE_ARRAY_COUNT(GFH_Grass);
	inline constexpr int32 NumClutter = UE_ARRAY_COUNT(GFH_Clutter);
	inline constexpr int32 NumItems = UE_ARRAY_COUNT(GFH_Items);
}