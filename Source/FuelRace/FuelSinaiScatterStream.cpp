// =================================================================================================
// P24 — runtime streamed desert scatter for the Sinai map (user: "物体改为动态生成！密集一些！！").
//
// P23 baked 107,618 static scatter instances over the whole 40 km x 40 km map at load.  The player only ever
// sees a ~1 km bubble around the camera, so that budget was spread over 1,600 km^2 and every single spot felt
// sparse.  This file replaces the bake with a deterministic, cell-based streaming generator:
//
//   * NEAR layer — 50 m cells, loaded within 180 m (released beyond 230 m).  Cells closest to the camera
//     (nearest point <= 75 m, downgraded beyond 110 m) are generated at FULL density ("L0"): dense road-shoulder
//     dressing + hollow-floor biomes (plants / gravel / succulents following the concave ground) + sparse dune
//     grass.  The ring 45-180 m ("L1") is generated as an exact 13 % SUBSET of the same candidate stream
//     (per-candidate RNG: accept draw r1, kind draw r2, placement draws) so a cell that upgrades L1 -> L0 keeps
//     its existing items and simply fills in the rest — no reshuffle pop.
//   * FAR layer — 300 m cells, loaded within 700 m: sparse scanned rocks / desert plants / boulders for the mid
//     and far silhouettes + valley-floor tree groves (the only place the big Poly Haven trees are planted).
//   * Every generated cell registers its solid colliders (boulders, tree trunks) into AFuelWorld's pooled
//     dynamic collider slots and its crushable batches into the hashed 12 m crush grid; releasing a cell hands
//     both back cleanly (FuelWorldCollision.cpp).
//   * Generation runs on a per-frame time budget (-ScatterBudgetMs=, default 3 ms) with a synchronous re-sync
//     ring after a teleport; density can be scaled with -ScatterDensity=<mul> (default 1.0); -ScatterOff kills it.
//
// Candidate rules follow the P22/P23 placement (no floating: lowest of 9 footprint samples; random yaw + bounded
// tilt; nothing within 2.8 m of the pavement edge of ANY of the four Sinai events; sea < 30 cm rejected).
// =================================================================================================
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelSinaiScatterDefs.h"
#include "FuelTypesInternal.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	// ---- streaming grid / radii (cm) --------------------------------------------------------------------------
	// P28 (user: "沙漠地图物件数量减半，渲染距离增加一倍"): every radius below is 2x the P24/P26 table while the base
	// density is halved (DensityMul = 0.5), so the same instance budget now reaches twice as far.  To keep the
	// number of HISM components (and therefore draw calls) flat, the near grid cell grew from 50 m to 100 m with
	// 4x the candidate count (same candidates per m^2).
	constexpr float GCellNear = 10000.f;       // 100 m fine cells around the camera (dense near field)
	constexpr float GCellFar = 30000.f;        // 300 m coarse cells (mid / far silhouette layer)
	constexpr float GNearL0 = 15000.f;         // cell nearest distance: fully dense core (was 75 m)
	constexpr float GNearL0Keep = 22000.f;     // hysteresis: unused (L0 cells are no longer downgraded, see pop-in)
	constexpr float GNearLoad = 36000.f;       // near layer load radius (outer edge of L1, was 180 m)
	constexpr float GNearKeep = 46000.f;       // near layer unload radius (hysteresis, was 230 m)
	constexpr float GFarLoad = 140000.f;       // far layer load radius (was 700 m)
	constexpr float GFarKeep = 154000.f;       // far layer unload radius (was 770 m)
	constexpr float GTeleportCm = 14000.f;     // per-frame focus jump treated as a teleport -> flush + re-sync
	// P28 (user: "修复渲染物件突然出现的问题，优化渲染功能"): an HISM component's MaxDrawDistance used to be the old
	// per-def value (CullCm*2 = 32..184 m) while cells stream out to 360 m (near) / 1400 m (far).  Every instance
	// therefore popped into existence ~100 m ahead of the camera.  Slots are now pooled per (def, tier) and the
	// draw distance always covers the streaming radius of its tier + a safety margin.
	constexpr float GDrawMarginCm = 8000.f;
	constexpr float GSyncRadiusCm = 15000.f;   // teleport: near cells this close are generated in the same frame
	constexpr float GTierScaleL1 = 0.27f;      // L1 keeps exactly this fraction of the L0 candidate stream
	constexpr int32 GNearCandidates = 8000;    // per 100 m near cell (same candidates / m^2 as 2000 per 50 m)
	constexpr float GDefaultDensity = 0.5f;    // P28: halved base density

	constexpr float GRoadBucketCm = 50000.f;   // road segment hash buckets (500 m)
	constexpr float GRoadMarginM = 48.f;       // gather road segments up to this clearance around a cell

	enum EScatterKind : uint8 { KindRock = 0, KindPlant = 1, KindClutter = 2, KindGrass = 3, KindTree = 4 };
	enum EScatterTier : uint8 { TierNearL0 = 0, TierNearL1 = 1, TierFar = 2 };

	// P28: draw distance of an instance slot = its tier's streaming radius + margin (near ~440 m, far ~1480 m)
	inline float TierDrawCm(uint8 Tier, float DefCullCm)
	{
		return FMath::Max(DefCullCm * 2.f, (Tier == TierFar ? GFarLoad : GNearLoad) + GDrawMarginCm);
	}

	// P29 (user: "把所有fbx物件的体积最大调大5倍" -> corrected: "是尺寸，宽高都调整为5倍"): the linear size (W/H/D)
	// of an instance may be at most 5x the FBX's authored size -> max uniform scale = 5.0 (volume x125).  Every def
	// rolls [ScMin, ScMax] with ScMax = GMaxLinearScale; ScMin keeps the def's own authored MinSc/MaxSc spread
	// (clamped to 45..100 % of the max) so small / big specimens still vary naturally inside the cap.
	constexpr float GMaxLinearScale = 5.0f; // linear W/H/D x5 vs the authored FBX (P29 correction)
	inline void FHScaleRange(const FFHScatterDef& Df, float& OutMin, float& OutMax)
	{
		OutMax = GMaxLinearScale;
		const float Ratio = (Df.MaxSc > 1e-3f) ? Df.MinSc / Df.MaxSc : 1.f;
		OutMin = OutMax * FMath::Clamp(Ratio, 0.45f, 1.f);
	}

	// =================================================================================================
	// P31 (user: "支持每个外部fbx单独调整尺寸、密度、放置方式（垂直放置还是翻倒水平放置）"):
	// per-FBX tuning file "ScatterPerAsset.ini" — one [SM_FH_<Name>] section per external FBX:
	//   ScaleMin / ScaleMax : linear size of the instance relative to the authored FBX (1 = authored size)
	//   Density             : spawn-probability multiplier for this FBX (0 = never placed, 1 = default)
	//   Place               : upright (default) | toppled (lying horizontally on its side) | mixed
	//   ToppleChance        : 0..1, only used with Place=mixed — fraction of the instances that lie toppled
	// The file is looked up in <ProjectDir>/ScatterPerAsset.ini first, then <ProjectSavedDir>/ScatterPerAsset.ini
	// (Shipping: Build\Windows\FuelRace\ScatterPerAsset.ini).  When missing, a commented template listing every
	// FBX with its current defaults is written; edits are picked up live (timestamp polled every 0.5 s) and the
	// streamed cells around the camera are rebuilt with the new values.
	// =================================================================================================
	struct FFHAssetTune
	{
		bool bHasScaleMin = false, bHasScaleMax = false;
		float ScaleMin = 0.f, ScaleMax = 0.f;
		float Density = 1.f;
		uint8 Place = 0;          // 0 upright, 1 toppled, 2 mixed
		bool bHasToppleChance = false;
		float ToppleChance = 0.5f;
	};

	inline FString NormalizeMeshKey(const FString& In)
	{
		FString K = In.TrimStartAndEnd().ToUpper();
		if (K.StartsWith(TEXT("SM_FH_"))) K.RightChopInline(6);
		return K;
	}

	inline void StripIniComment(FString& Line)
	{
		int32 C = INDEX_NONE;
		if (Line.FindChar(TEXT(';'), C)) Line = Line.Left(C);
		if (Line.FindChar(TEXT('#'), C)) Line = Line.Left(C);
	}

	bool LoadAssetTunes(const FString& File, TMap<FString, FFHAssetTune>& Out)
	{
		Out.Reset();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *File)) return false;
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		FString Cur;
		for (FString Line : Lines)
		{
			StripIniComment(Line);
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty()) continue;
			if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")) && Line.Len() > 2)
			{
				Cur = NormalizeMeshKey(Line.Mid(1, Line.Len() - 2));
				continue;
			}
			int32 Eq = INDEX_NONE;
			if (Cur.IsEmpty() || !Line.FindChar(TEXT('='), Eq) || Eq <= 0) continue;
			const FString Key = Line.Left(Eq).TrimStartAndEnd().ToLower();
			const FString Val = Line.Mid(Eq + 1).TrimStartAndEnd();
			if (Val.IsEmpty()) continue;
			FFHAssetTune& T = Out.FindOrAdd(Cur);
			const float F = FCString::Atof(*Val);
			if (Key == TEXT("scalemin") || Key == TEXT("sizemin") || Key == TEXT("minscale"))
			{
				T.bHasScaleMin = true; T.ScaleMin = FMath::Clamp(F, 0.05f, 20.f);
			}
			else if (Key == TEXT("scalemax") || Key == TEXT("sizemax") || Key == TEXT("maxscale"))
			{
				T.bHasScaleMax = true; T.ScaleMax = FMath::Clamp(F, 0.05f, 20.f);
			}
			else if (Key == TEXT("density") || Key == TEXT("countmul") || Key == TEXT("weight"))
			{
				T.Density = FMath::Clamp(F, 0.f, 20.f);
			}
			else if (Key == TEXT("place") || Key == TEXT("placement") || Key == TEXT("lie") || Key == TEXT("mode"))
			{
				const FString L = Val.ToLower();
				if (L.Contains(TEXT("topp")) || L.Contains(TEXT("fall")) || L.Contains(TEXT("flip")) || L.Contains(TEXT("flat")) || L.Contains(TEXT("horiz")) || L.Contains(TEXT("lie")) || L.Contains(TEXT("倒")))
					T.Place = 1;
				else if (L.Contains(TEXT("mix")) || L.Contains(TEXT("both")) || L.Contains(TEXT("random")) || L.Contains(TEXT("mix")) || L.Contains(TEXT("混")))
					T.Place = 2;
				else
					T.Place = 0; // upright / vertical / stand ...
			}
			else if (Key == TEXT("topplechance") || Key == TEXT("liechance") || Key == TEXT("topple"))
			{
				T.bHasToppleChance = true; T.ToppleChance = FMath::Clamp(F, 0.f, 1.f);
			}
		}
		return true;
	}

	// P31: lowest Z (relative to the bottom-centre pivot) and vertical extent of the mesh bbox (cm, scale 1)
	// after applying Rot — lets a rolled-over ("翻倒水平放置") instance rest on the terrain instead of being
	// buried half-way in the sand by the upright pivot rule.
	inline void RotatedBoundsZCm(const FFHScatterDef& Df, const FQuat& Q, float& OutMinZ, float& OutExtZ)
	{
		const float Hx = Df.W * 50.f, Hy = Df.D * 50.f, Hz = Df.H * 100.f;
		float MinZ = 1e9f, MaxZ = -1e9f;
		for (int32 I = 0; I < 8; ++I)
		{
			const FVector P((I & 1) ? Hx : -Hx, (I & 2) ? Hy : -Hy, (I & 4) ? Hz : 0.f);
			const float Z = Q.RotateVector(P).Z;
			MinZ = FMath::Min(MinZ, Z);
			MaxZ = FMath::Max(MaxZ, Z);
		}
		OutMinZ = MinZ;
		OutExtZ = FMath::Max(MaxZ - MinZ, 1.f);
	}

	const float GMinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 3000.f;
	const float GMaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 3000.f;
	const float GMinY = -FuelConst::SinaiPlayHalfCm + 3000.f;
	const float GMaxY = FuelConst::SinaiPlayHalfCm - 3000.f;

	inline float SinaiH(float X, float Y) { return FFuelTerrain::SinaiMeshHeightCm(X, Y); }

	inline uint32 HashCellSeed(int32 CX, int32 CY, uint32 Salt)
	{
		uint32 H = (uint32)(CX + 100000) * 374761393u + (uint32)(CY + 100000) * 668265263u + Salt * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	inline int64 RoadBucketKey(int32 BX, int32 BY)
	{
		return ((int64)(BX + 100000) << 32) | (uint32)(BY + 100000);
	}

	inline float DistToCellBox(float FX, float FY, int32 CX, int32 CY, float CellCm)
	{
		const float X0 = (float)CX * CellCm, X1 = X0 + CellCm, Y0 = (float)CY * CellCm, Y1 = Y0 + CellCm;
		const float DX = FX < X0 ? X0 - FX : (FX > X1 ? FX - X1 : 0.f);
		const float DY = FY < Y0 ? Y0 - FY : (FY > Y1 ? FY - Y1 : 0.f);
		return FMath::Sqrt(DX * DX + DY * DY);
	}

	// lowest / highest terrain sample under the footprint (+-R, 8 rim directions + centre): the lowest sample
	// anchors the instance (no corner or centre ever hovers on a slope).
	void SampleGround(float X, float Y, float R, float& OutMin, float& OutMax)
	{
		float Lo = SinaiH(X, Y), Hi = Lo;
		auto S = [&](float PX, float PY)
		{
			const float Z = SinaiH(PX, PY);
			Lo = FMath::Min(Lo, Z); Hi = FMath::Max(Hi, Z);
		};
		S(X + R, Y); S(X - R, Y); S(X, Y + R); S(X, Y - R);
		const float D = R * 0.7071f;
		S(X + D, Y + D); S(X - D, Y - D); S(X + D, Y - D); S(X - D, Y + D);
		OutMin = Lo; OutMax = Hi;
	}

	// P22 hollow detector: D = 0.55 * (28 m ring mean - h) + 0.45 * (72 m ring mean - h); only concave ground
	// (swales at the foot of dunes, wadi beds, closed basins) is positive.  Sea / beach (h < 60 cm) excluded.
	float HollowDepthCm(float X, float Y)
	{
		const float H = SinaiH(X, Y);
		if (H < 60.f) return 0.f;
		float S1 = 0.f, S2 = 0.f;
		for (int32 K = 0; K < 8; ++K)
		{
			const float A = K * 0.7853982f;
			const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
			S1 += SinaiH(X + Ca * 2800.f, Y + Sa * 2800.f);
			S2 += SinaiH(X + Ca * 7200.f, Y + Sa * 7200.f);
		}
		const float D = 0.55f * (S1 * 0.125f - H) + 0.45f * (S2 * 0.125f - H);
		return D > 0.f ? D : 0.f;
	}

	// regional valley depth: height of the point below the mean of a 450 m ring (keeps tree groves on valley floors).
	float ValleyDepthCm(float X, float Y)
	{
		const float H = SinaiH(X, Y);
		float S = 0.f;
		for (int32 K = 0; K < 8; ++K)
		{
			const float A = K * 0.7853982f;
			S += SinaiH(X + FMath::Cos(A) * 45000.f, Y + FMath::Sin(A) * 45000.f);
		}
		return S * 0.125f - H;
	}
}

// =================================================================================================
// FFuelScatterStream — all runtime state of the streamer (opaque to the header)
// =================================================================================================
struct AFuelSinaiMap::FFuelScatterStream
{
	struct FDefInfo
	{
		const FFHScatterDef* D = nullptr;
		uint8 Kind = 0;              // EScatterKind
		float CrushRadiusFactor = 0.f; // > 0 -> crushable batch with this XY radius factor
		float CrushFlatten = 0.12f;
		bool bSolidRock = false;     // rock tall enough for a round solid collider (0.58 x half footprint)
		bool bCastShadow = true;
		bool bSlabRock = false;      // P28: flat rock slab (SM_FH_SandRocksSmall01): never crushed / flung, jolts suspension
		// P31: resolved per-FBX tuning (ScatterPerAsset.ini) — defaults come from the P29 rule
		float ScaleMin = 1.f, ScaleMax = 1.f; // linear scale bounds relative to the authored FBX (uniform XYZ)
		float Density = 1.f;                  // spawn-probability multiplier (0 = never placed)
		uint8 PlaceMode = 0;                  // 0 upright, 1 toppled (lying horizontally), 2 mixed
		float ToppleChance = 0.5f;            // fraction toppled when PlaceMode == 2
	};

	struct FRoadSeg { float Ax, Ay, Bx, By, Hw; }; // local metres (world cm = OriginX + x*100, y*100), Hw = half width m

	struct FCellKey
	{
		int32 CX = 0, CY = 0;
		bool operator==(const FCellKey& O) const { return CX == O.CX && CY == O.CY; }
		friend uint32 GetTypeHash(const FCellKey& K)
		{
			return ((uint32)K.CX * 73856093u) ^ ((uint32)K.CY * 19349663u);
		}
	};

	struct FCell
	{
		uint8 Tier = 0;
		TArray<int32> SlotIdx;        // pooled HISM slots owned by this cell
		TArray<int32> CrushBatchIds;  // crush batches registered in AFuelWorld
		TArray<int32> ColliderSlots;  // pooled solid collider slots owned by this cell
		int32 Instances = 0;
	};

	struct FSlot
	{
		UHierarchicalInstancedStaticMeshComponent* HISM = nullptr;
		int32 DefId = -1;
		float CullCm = 0.f;   // P28: draw distance this pooled component was created with
		int64 PoolKey = 0;    // (DefId << 32) | rounded draw distance
		bool bInUse = false;
	};

	struct FProbeGrid
	{
		float X0 = 0.f, Y0 = 0.f, Step = 0.f;
		int32 N = 5;
		float D[36];      // hollow depth (cm)
		float Slope[36];  // |grad h| (rise / run)
		float Z[36];
		float Salt[36];   // P28: sabkha / salt-crust weight 0..1 (FFuelTerrain::SinaiSaltWeight)

		inline void Sample(float Fx, float Fy, float& OutD, float& OutSlope) const
		{
			const float U = FMath::Clamp(Fx, 0.f, 0.9999f) * (float)(N - 1);
			const float V = FMath::Clamp(Fy, 0.f, 0.9999f) * (float)(N - 1);
			const int32 I = (int32)U, J = (int32)V;
			const int32 I1 = FMath::Min(I + 1, N - 1), J1 = FMath::Min(J + 1, N - 1);
			const float AU = U - I, AV = V - J;
			const int32 A = J * N + I, B = J * N + I1, C = J1 * N + I, Dd = J1 * N + I1;
			OutD = (D[A] * (1 - AU) + D[B] * AU) * (1 - AV) + (D[C] * (1 - AU) + D[Dd] * AU) * AV;
			OutSlope = (Slope[A] * (1 - AU) + Slope[B] * AU) * (1 - AV) + (Slope[C] * (1 - AU) + Slope[Dd] * AU) * AV;
		}

		inline float SampleSalt(float Fx, float Fy) const
		{
			const float U = FMath::Clamp(Fx, 0.f, 0.9999f) * (float)(N - 1);
			const float V = FMath::Clamp(Fy, 0.f, 0.9999f) * (float)(N - 1);
			const int32 I = (int32)U, J = (int32)V;
			const int32 I1 = FMath::Min(I + 1, N - 1), J1 = FMath::Min(J + 1, N - 1);
			const float AU = U - I, AV = V - J;
			const int32 A = J * N + I, B = J * N + I1, C = J1 * N + I, Dd = J1 * N + I1;
			return (Salt[A] * (1 - AU) + Salt[B] * AU) * (1 - AV) + (Salt[C] * (1 - AU) + Salt[Dd] * AU) * AV;
		}
	};

	// ---- catalogue --------------------------------------------------------------------------------------------
	TArray<FDefInfo> Defs;
	TArray<int32> IdsGrass, IdsPlant, IdsClut, IdsRockSmall, IdsRockAll, IdsTree;
	int32 IdGiantRock01 = -1, IdGiantRock02 = -1; // P28: huge single-mesh boulders placed as landmarks on the far layer

	// ---- road segments of all four Sinai events, bucketed on a 500 m hash -------------------------------------
	TArray<FRoadSeg> RoadSegs;
	TMap<int64, TArray<int32>> RoadBucket;

	// ---- live cells + pooled HISM components -------------------------------------------------------------------
	TMap<FCellKey, FCell> NearCells;
	TMap<FCellKey, FCell> FarCells;
	TArray<FSlot> Slots;
	TMap<int64, TArray<int32>> FreeSlots; // P28: keyed by pool key (DefId + draw distance)

	// ---- tunables ----------------------------------------------------------------------------------------------
	float BudgetMs = 4.0f;
	float DensityMul = GDefaultDensity;
	bool bEnabled = true;

	// ---- P31: per-FBX tuning (ScatterPerAsset.ini) ---------------------------------------------------------------
	TMap<FString, FFHAssetTune> Tunes;
	FString TuneFile;
	FDateTime TuneStamp = FDateTime::MinValue();
	double LastTunePoll = -1e9;
	int32 NumTuneMatched = 0;

	// ---- focus / sync state -------------------------------------------------------------------------------------
	FVector LastFocus = FVector(-1e12f, -1e12f, 0.f);
	bool bEverUpdated = false;
	bool bForceSync = false;
	// ---- P26 speed-aware streaming: effective radii grow with the camera speed, far layer looks ahead -------------
	FVector FocusVel = FVector::ZeroVector;   // smoothed focus velocity cm/s
	float EffNearL0 = GNearL0, EffNearL0Keep = GNearL0Keep, EffNearLoad = GNearLoad, EffNearKeep = GNearKeep;
	float EffFarLoad = GFarLoad, EffFarKeep = GFarKeep;
	FVector FarFocus = FVector::ZeroVector;

	// ---- stats --------------------------------------------------------------------------------------------------
	int32 LiveInstances = 0;
	int32 CellsGen = 0;
	double AccumGenSec = 0.0;
	double AccumSlotSec = 0.0; // time spent creating new HISM slots (Nanite component init)
	double AccumAddSec = 0.0;  // time spent in HISM AddInstances
	int32 NumNewSlots = 0;
	double LastLogTime = -1e9;

	void BuildDefs();
	void BuildRoadSegs();
	void GatherSegs(float X0, float Y0, float X1, float Y1, float MarginCm, TArray<int32>& OutIdx) const;
	void BuildProbe(float X0, float Y0, float CellCm, FProbeGrid& G) const;
	int32 PickFrom(const TArray<int32>& Sel, FRandomStream& Rng) const;
	bool Place(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, float MinClearM, float ExtraSlopeTolCm, float SlopeCap,
		const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng) const;
	int32 AcquireSlot(AFuelSinaiMap* Map, int32 DefId, float CullCm);
	/** P28: bAppend = a streamed L1 cell is being upgraded in place (append the L0-only candidates to the existing
	 *  HISM slots instead of clearing + rebuilding -> no instance ever disappears / pops). */
	void CommitCell(AFuelSinaiMap* Map, FCell& Cell, TArray<TArray<FTransform>>& Out, bool bAppend);
	void GenerateCell(AFuelSinaiMap* Map, FCell& Cell, int32 CX, int32 CY, bool bNear, uint8 Tier, bool bAppend);
	void ReleaseCell(AFuelSinaiMap* Map, FCell& Cell);
	void ReleaseAll(AFuelSinaiMap* Map);
	// P31: per-FBX tuning (ScatterPerAsset.ini)
	void InitTunes();
	void RefreshTunesIfChanged(bool bForceReload);
	bool WriteTuneTemplate(const FString& Path) const;
};

// =================================================================================================
// catalogue + road index
// =================================================================================================
void AFuelSinaiMap::FFuelScatterStream::BuildDefs()
{
	using namespace FuelScatterDefs;
	Defs.Reset();
	IdsGrass.Reset(); IdsPlant.Reset(); IdsClut.Reset(); IdsRockSmall.Reset(); IdsRockAll.Reset(); IdsTree.Reset();
	IdGiantRock01 = IdGiantRock02 = -1; // P31: let a tune file change rock sizes -> re-resolve the giant-rock ids
	NumTuneMatched = 0;
	auto Add = [this](const FFHScatterDef& Df, uint8 Kind, float CrushF, float Flatten, bool bSolidRock, bool bCastShadow, bool bSlabRock = false) -> int32
	{
		FDefInfo I;
		I.D = &Df; I.Kind = Kind; I.CrushRadiusFactor = CrushF; I.CrushFlatten = Flatten; I.bSolidRock = bSolidRock; I.bCastShadow = bCastShadow; I.bSlabRock = bSlabRock;
		// P31: defaults from the P29 rule (5x linear cap, per-def spread) ...
		FHScaleRange(Df, I.ScaleMin, I.ScaleMax);
		// ... then the per-FBX overrides from ScatterPerAsset.ini, when a matching [SM_FH_<Name>] section exists.
		if (const FFHAssetTune* T = Tunes.Find(NormalizeMeshKey(Df.Mesh)))
		{
			++NumTuneMatched;
			if (T->bHasScaleMin) I.ScaleMin = T->ScaleMin;
			if (T->bHasScaleMax) I.ScaleMax = T->ScaleMax;
			if (I.ScaleMin > I.ScaleMax) { const float Tmp = I.ScaleMin; I.ScaleMin = I.ScaleMax; I.ScaleMax = Tmp; }
			I.ScaleMin = FMath::Clamp(I.ScaleMin, 0.05f, 20.f);
			I.ScaleMax = FMath::Clamp(I.ScaleMax, 0.05f, 20.f);
			I.Density = T->Density;
			I.PlaceMode = T->Place;
			if (T->bHasToppleChance) I.ToppleChance = T->ToppleChance;
		}
		return Defs.Add(I);
	};
	// rocks: tall boulders (scaled height >= 0.85 m) are SOLID (round 0.58 x half footprint collider); the rest crush
	for (int32 I = 0; I < NumRocks; ++I)
	{
		const FFHScatterDef& Df = GFH_Rocks[I];
		// P25: wide flat pebble patches (SandRocksSmall01: 4.6 m wide, 0.53 m tall = a scatter of SMALL rocks the
		// truck is meant to flatten) must stay crushable.  The P25 scale-up had flipped it solid (H*MaxSc 1.11 m)
		// and its fat ~2 m-radius collider then walled off the run-off beside the SS1 line; only compact / tall
		// meshes (plan footprint <= 2.6 x scaled height) are solid.
		// P29/P31: judge "solid vs crushable" by this FBX's resolved scale cap (tune file override or GMaxLinearScale).
		float DefScMax = GMaxLinearScale;
		if (const FFHAssetTune* T = Tunes.Find(NormalizeMeshKey(Df.Mesh))) { if (T->bHasScaleMax) DefScMax = T->ScaleMax; }
		const float ScaledH = Df.H * DefScMax;
		const bool bSolid = ScaledH >= 0.85f && FMath::Max(Df.W, Df.D) <= 2.6f * ScaledH;
		// P28 (user): "片状岩石禁止撞飞，但能影响车辆减震" — the wide flat slab mesh is never flung or flattened: it
		// stays on the ground and the suspension takes the hit (crush batch flagged bAffectsSuspension).
		const bool bSlab = FCString::Stricmp(Df.Mesh, TEXT("SM_FH_SandRocksSmall01")) == 0;
		const int32 DefId = Add(Df, KindRock, bSolid ? 0.f : 0.55f, 0.28f, bSolid, true, bSlab);
		if (FCString::Stricmp(Df.Mesh, TEXT("SM_FH_RockFace01")) == 0) IdGiantRock01 = DefId;
		else if (FCString::Stricmp(Df.Mesh, TEXT("SM_FH_RockFace02")) == 0) IdGiantRock02 = DefId;
		// small-rock / boulder pools mirror the P22/P23 tables: {0,3,4,8,9} carpet the ground, {0..5,8,9} line hollow rims
		if (I == 0 || I == 3 || I == 4 || I == 8 || I == 9) IdsRockSmall.Add(DefId);
		if (I <= 5 || I == 8 || I == 9) IdsRockAll.Add(DefId);
	}
	for (int32 I = 0; I < NumPlants; ++I) IdsPlant.Add(Add(GFH_Plants[I], KindPlant, 0.55f, 0.20f, false, true));
	for (int32 I = 0; I < NumClutter; ++I) IdsClut.Add(Add(GFH_Clutter[I], KindClutter, 0.60f, 0.14f, false, false));
	for (int32 I = 0; I < NumGrass; ++I) IdsGrass.Add(Add(GFH_Grass[I], KindGrass, 0.45f, 0.10f, false, false));
	for (int32 I = 0; I < NumTrees; ++I) IdsTree.Add(Add(GFH_Trees[I], KindTree, 0.f, 0.03f, false, true));
}

// =================================================================================================
// P31: per-FBX tuning file (ScatterPerAsset.ini) — template writer, loader, live reload
// =================================================================================================
bool AFuelSinaiMap::FFuelScatterStream::WriteTuneTemplate(const FString& Path) const
{
	FString T;
	T += TEXT("; =============================================================================================\r\n");
	T += TEXT("; FUEL: AFTERBURN — 外部 FBX 散布物件逐项调参表 / per-FBX scatter tuning\r\n");
	T += TEXT("; 每个 [SM_FH_<模型名>] 段对应一个外部 FBX（岩石 / 植物 / 草 / 杂物 / 棕榈树），段名前缀 SM_FH_ 可省略。\r\n");
	T += TEXT("; 去掉行首的 ';' 即生效；保存后游戏运行中约 0.5 秒内自动重载并重建镜头周围的散布（无需重启游戏）。\r\n");
	T += TEXT(";\r\n");
	T += TEXT(";   ScaleMin / ScaleMax : 线性尺寸倍率（1 = FBX 原始尺寸），均匀作用于宽/高/深；默认值写在每段下方\r\n");
	T += TEXT(";   Density             : 该 FBX 的出现概率倍率（0 = 完全不放置，1 = 默认，2 = 加倍）\r\n");
	T += TEXT(";   Place               : upright = 垂直直立（默认） | toppled = 翻倒水平放置 | mixed = 随机混合\r\n");
	T += TEXT(";   ToppleChance        : 仅 Place=mixed 时生效，0..1，翻倒的比例（默认 0.5）\r\n");
	T += TEXT("; =============================================================================================\r\n\r\n");
	static const TCHAR* KindName[5] = { TEXT("ROCKS"), TEXT("PLANTS"), TEXT("CLUTTER"), TEXT("GRASS"), TEXT("TREES") };
	int32 LastKind = -1;
	for (const FDefInfo& I : Defs)
	{
		if (I.Kind != LastKind)
		{
			LastKind = I.Kind;
			T += FString::Printf(TEXT("; ---------------------------------------------------------------------------------------------\r\n; %s\r\n; ---------------------------------------------------------------------------------------------\r\n"), KindName[FMath::Clamp((int32)I.Kind, 0, 4)]);
		}
		T += FString::Printf(TEXT("[%s]\r\n"), I.D->Mesh);
		T += FString::Printf(TEXT(";ScaleMin=%.2f\r\n;ScaleMax=%.2f\r\n;Density=%.2f\r\n;Place=%s\r\n;ToppleChance=%.2f\r\n\r\n"),
			I.ScaleMin, I.ScaleMax, I.Density, I.PlaceMode == 1 ? TEXT("toppled") : (I.PlaceMode == 2 ? TEXT("mixed") : TEXT("upright")), I.ToppleChance);
	}
	return FFileHelper::SaveStringToFile(T, *Path, FFileHelper::EEncodingOptions::ForceUTF8);
}

void AFuelSinaiMap::FFuelScatterStream::InitTunes()
{
	// P31: look for the tuning file in <ProjectDir> first (dev: D:\sgames\fuel-race\ScatterPerAsset.ini; Shipping:
	// Build\Windows\FuelRace\ScatterPerAsset.ini), then <ProjectSavedDir>.  Missing -> write the commented template.
	const FString Proj = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("ScatterPerAsset.ini"));
	const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ScatterPerAsset.ini"));
	if (IFileManager::Get().FileExists(*Proj)) TuneFile = Proj;
	else if (IFileManager::Get().FileExists(*Saved)) TuneFile = Saved;
	else
	{
		TuneFile = Proj;
		if (!WriteTuneTemplate(Proj)) { TuneFile = Saved; WriteTuneTemplate(Saved); }
	}
	LastTunePoll = -1e9;
	TuneStamp = FDateTime::MinValue();
	RefreshTunesIfChanged(true);
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P31 per-FBX tuning file: %s (sections matched %d/%d defs)"), *TuneFile, NumTuneMatched, Defs.Num());
}

void AFuelSinaiMap::FFuelScatterStream::RefreshTunesIfChanged(bool bForceReload)
{
	const double Now = FPlatformTime::Seconds();
	if (!bForceReload && Now - LastTunePoll < 0.5) return;
	LastTunePoll = Now;
	if (TuneFile.IsEmpty()) return;
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*TuneFile);
	if (Stamp == FDateTime::MinValue()) return; // file missing / unreadable -> keep the current tuning
	if (!bForceReload && Stamp == TuneStamp) return;
	TuneStamp = Stamp;
	TMap<FString, FFHAssetTune> NewTunes;
	if (!LoadAssetTunes(TuneFile, NewTunes))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FR-SCATTER] P31 could not read %s"), *TuneFile);
		return;
	}
	Tunes = MoveTemp(NewTunes);
	const bool bHadDefs = Defs.Num() > 0;
	BuildDefs(); // re-resolve ScaleMin/ScaleMax/Density/PlaceMode for every FBX
	TSet<FString> DefKeys;
	FString Summary;
	int32 Shown = 0, Unknown = 0;
	for (const FDefInfo& I : Defs)
	{
		const FString Key = NormalizeMeshKey(I.D->Mesh);
		DefKeys.Add(Key);
		if (!Tunes.Contains(Key)) continue;
		if (Shown < 24)
		{
			Summary += FString::Printf(TEXT(" %s[%.2f..%.2f d=%.2f %s]"), I.D->Mesh, I.ScaleMin, I.ScaleMax, I.Density,
				I.PlaceMode == 1 ? TEXT("toppled") : (I.PlaceMode == 2 ? TEXT("mixed") : TEXT("upright")));
			++Shown;
		}
	}
	for (const auto& KV : Tunes) if (!DefKeys.Contains(KV.Key)) ++Unknown;
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P31 per-FBX tune loaded (%s): %d/%d sections matched, %d unknown%s%s"),
		*TuneFile, NumTuneMatched, Defs.Num(), Unknown, Shown > 0 ? TEXT(" |") : TEXT(""), *Summary);
	if (bHadDefs)
	{
		// live cells were generated with the previous catalogue -> rebuild everything around the camera
		bForceSync = true;
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P31 tuning reload: live scatter cells will rebuild"));
	}
}

void AFuelSinaiMap::FFuelScatterStream::BuildRoadSegs()
{
	RoadSegs.Reset();
	RoadBucket.Reset();
	static const int32 Events[4] = { 0, 3, 4, 5 };
	for (int32 Ei = 0; Ei < 4; ++Ei)
	{
		const int32 E = Events[Ei];
		FFuelSinaiRouteSampler RS;
		RS.Init(E);
		const FTrackData& T = FFuelTracks::Get(E);
		const FSinaiGeom& G = SinaiGeomFor(E);
		for (int32 K = 0; K < RS.NumStages; ++K)
		{
			const float HwM = G.Stages[FMath::Clamp(K, 0, FuelConst::SinaiStageCount - 1)].HalfWidthCm * 0.01f;
			const int32 S0 = FMath::Clamp(RS.GateSample[K], 0, T.Samples.Num() - 1);
			const int32 S1 = FMath::Clamp(RS.GateSample[K + 1], 0, T.Samples.Num() - 1);
			for (int32 S = S0; S < S1; ++S)
			{
				const FVector& A = T.Samples[S];
				const FVector& B = T.Samples[S + 1];
				FRoadSeg Seg;
				Seg.Ax = (A.X - FuelConst::SinaiOriginXCm) * 0.01f; Seg.Ay = A.Y * 0.01f;
				Seg.Bx = (B.X - FuelConst::SinaiOriginXCm) * 0.01f; Seg.By = B.Y * 0.01f;
				Seg.Hw = HwM;
				const int32 Idx = RoadSegs.Add(Seg);
				const int32 BX = FMath::FloorToInt(((A.X + B.X) * 0.5f) / GRoadBucketCm);
				const int32 BY = FMath::FloorToInt(((A.Y + B.Y) * 0.5f) / GRoadBucketCm);
				RoadBucket.FindOrAdd(RoadBucketKey(BX, BY)).Add(Idx);
			}
		}
	}
}

void AFuelSinaiMap::FFuelScatterStream::GatherSegs(float X0, float Y0, float X1, float Y1, float MarginCm, TArray<int32>& OutIdx) const
{
	OutIdx.Reset();
	if (RoadBucket.Num() == 0) return;
	const float Mx = MarginCm + 1600.f; // + headroom for the half length of a ~22 m segment
	const int32 BX0 = FMath::FloorToInt((X0 - Mx) / GRoadBucketCm), BX1 = FMath::FloorToInt((X1 + Mx) / GRoadBucketCm);
	const int32 BY0 = FMath::FloorToInt((Y0 - Mx) / GRoadBucketCm), BY1 = FMath::FloorToInt((Y1 + Mx) / GRoadBucketCm);
	const float Cxm = (X0 + X1) * 0.5f, Cym = (Y0 + Y1) * 0.5f;
	const float HalfDiagM = 0.5f * FMath::Sqrt((X1 - X0) * (X1 - X0) + (Y1 - Y0) * (Y1 - Y0)) * 0.01f;
	const float LimM = HalfDiagM + (Mx * 0.01f) + 12.f;
	const float Lcx = (Cxm - FuelConst::SinaiOriginXCm) * 0.01f, Lcy = Cym * 0.01f;
	for (int32 BY = BY0; BY <= BY1; ++BY)
	{
		for (int32 BX = BX0; BX <= BX1; ++BX)
		{
			const TArray<int32>* Bucket = RoadBucket.Find(RoadBucketKey(BX, BY));
			if (!Bucket) continue;
			for (const int32 Idx : *Bucket)
			{
				const FRoadSeg& Sg = RoadSegs[Idx];
				const float dx = (Sg.Ax + Sg.Bx) * 0.5f - Lcx, dy = (Sg.Ay + Sg.By) * 0.5f - Lcy;
				if (dx * dx + dy * dy <= LimM * LimM) OutIdx.Add(Idx);
			}
		}
	}
}

void AFuelSinaiMap::FFuelScatterStream::BuildProbe(float X0, float Y0, float CellCm, FProbeGrid& G) const
{
	G.X0 = X0; G.Y0 = Y0; G.N = 5; G.Step = CellCm / (float)(G.N - 1);
	for (int32 J = 0; J < G.N; ++J)
	{
		for (int32 I = 0; I < G.N; ++I)
		{
			const float X = X0 + I * G.Step, Y = Y0 + J * G.Step;
			const int32 Idx = J * G.N + I;
			G.Z[Idx] = SinaiH(X, Y);
			G.D[Idx] = HollowDepthCm(X, Y);
			G.Salt[Idx] = FFuelTerrain::SinaiSaltWeight(X, Y); // P28: salt pan gets no plants + sparse rocks
		}
	}
	for (int32 J = 0; J < G.N; ++J)
	{
		for (int32 I = 0; I < G.N; ++I)
		{
			const int32 I0 = FMath::Max(I - 1, 0), I1 = FMath::Min(I + 1, G.N - 1);
			const int32 J0 = FMath::Max(J - 1, 0), J1 = FMath::Min(J + 1, G.N - 1);
			const float GX = (G.Z[J * G.N + I1] - G.Z[J * G.N + I0]) / ((I1 - I0) * G.Step);
			const float GY = (G.Z[J1 * G.N + I] - G.Z[J0 * G.N + I]) / ((J1 - J0) * G.Step);
			G.Slope[J * G.N + I] = FMath::Sqrt(GX * GX + GY * GY);
		}
	}
}

int32 AFuelSinaiMap::FFuelScatterStream::PickFrom(const TArray<int32>& Sel, FRandomStream& Rng) const
{
	// P31: per-FBX Density multiplies the selection weight (0 = this FBX is never placed).
	float S = 0.f;
	for (const int32 Id : Sel) S += Defs[Id].D->Weight * Defs[Id].Density;
	if (S <= 0.f) return -1;
	float V = Rng.FRand() * S;
	for (const int32 Id : Sel)
	{
		V -= Defs[Id].D->Weight * Defs[Id].Density;
		if (V <= 0.f && Defs[Id].Density > 0.f) return Id;
	}
	for (int32 I = Sel.Num() - 1; I >= 0; --I) if (Defs[Sel[I]].Density > 0.f) return Sel[I];
	return -1;
}

bool AFuelSinaiMap::FFuelScatterStream::Place(const FDefInfo& DI, int32 DefId, float Xw, float Yw, float Clr, float MinClearM, float ExtraSlopeTolCm, float SlopeCap,
	const FProbeGrid& PG, float CellX0, float CellY0, float CellCm, TArray<TArray<FTransform>>& Out, FRandomStream& Rng) const
{
	const FFHScatterDef& Df = *DI.D;
	if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) return false;
	const float FootprintM = FMath::Max(Df.W, Df.D);
	// P25: roll the FULL [MinSc, MaxSc] range for every asset, including the wide multi-object sets and big
	// shrubs that P22 pinned to <= 1.0 - the user still saw those as too small ("其他物体也一样").  A mild
	// pow(rand, 0.75) skew lets the typical instance sit a little above the midpoint so a random crowd reads
	// as "grown", while the low tail keeps the natural size variety.
	// P29 (user: "宽高都调整为5倍"): every FBX scatter asset may be rolled up to 5 x its authored linear size
	// (uniform scale <= GMaxLinearScale = 5.0); FHScaleRange() derives the per-def [ScMin, ScMax] from the def's
	// own authored MinSc/MaxSc spread so specimens still vary in size.
	// P31: [ScaleMin, ScaleMax] now come pre-resolved in FDefInfo (ScatterPerAsset.ini can override them per FBX).
	const float Sc = FMath::Lerp(DI.ScaleMin, DI.ScaleMax, FMath::Pow(Rng.FRand(), 0.75f));
	// P31: placement mode — "翻倒水平放置" (toppled): roll the instance 90° onto its side (long axis horizontal);
	// PlaceMode 2 (mixed) topples each instance with probability ToppleChance.
	const bool bToppled = DI.PlaceMode == 1 || (DI.PlaceMode == 2 && Rng.FRand() < DI.ToppleChance);
	// P29: with instances up to 5x the authored size, EVERY asset (not only solid boulders) keeps its own scaled
	// footprint radius (0.58 x half footprint) off the pavement, so a 5x slab / shrub / boulder can never lie on the
	// drivable ribbon.  Solid boulders additionally keep the P25 +10.5 m run-off buffer: a car that cuts a bend needs
	// a strip of drivable ground between the ribbon edge and the first solid rock (race QA: the QA pilot and AI grid
	// cut the inside of the SS1 bends by 8-14 m at 200+ km/h; a Boulder06 9.8 m and a Boulder02 12 m off the edge
	// were both hit).  Only crushable scenery (grass, scrub, pebble patches, small rocks) lines the ribbon edge.
	float Clear = MinClearM + 0.58f * 0.5f * FootprintM * Sc;
	if (DI.bSolidRock) Clear += 10.5f;
	if (bToppled) Clear += FMath::Max(FootprintM, Df.H) * Sc; // P31: a fallen trunk lies across up to H*Sc — keep it off the ribbon
	if (Clr < Clear) return false;
	if (SlopeCap > 0.f)
	{
		float Dp, Sp;
		PG.Sample((Xw - CellX0) / CellCm, (Yw - CellY0) / CellCm, Dp, Sp);
		if (Sp > SlopeCap) return false;
	}
	// P31: a lying instance spans its long (H) axis horizontally -> sample the ground over that longer footprint.
	const float Risk = bToppled ? FMath::Max(FootprintM, Df.H) : FootprintM;
	const float Rad = 0.40f * Risk * Sc * 100.f;
	float ZLo, ZHi;
	SampleGround(Xw, Yw, Rad, ZLo, ZHi);
	if (ZLo < 30.f) return false; // sea / shoreline
	if (ZHi - ZLo > FMath::Max(38.f, 0.30f * Df.H * Sc * 100.f) + ExtraSlopeTolCm) return false; // too steep for this asset
	FRotator Rot;
	Rot.Yaw = Rng.FRandRange(0.f, 360.f);
	float Z;
	if (bToppled)
	{
		// P31: rolled onto its side (roll ~ ±90°, small jitter) and grounded by the ROTATED bbox: lowest corner at
		// ZLo - Sink x vertical extent of the lying bbox (works for wide trunks and thin poles alike).
		const float Sign = Rng.FRand() < 0.5f ? 1.f : -1.f;
		Rot.Pitch = Rng.FRandRange(-5.f, 5.f);
		Rot.Roll = Sign * 90.f + Rng.FRandRange(-5.f, 5.f);
		float MinZCm, ExtZCm;
		RotatedBoundsZCm(Df, Rot.Quaternion(), MinZCm, ExtZCm);
		Z = ZLo - Df.Sink * ExtZCm * Sc - MinZCm * Sc;
	}
	else
	{
		const float Tilt = (Df.Sink >= 0.10f) ? 11.f : 4.f;
		Rot.Pitch = Rng.FRandRange(-Tilt, Tilt);
		Rot.Roll = Rng.FRandRange(-Tilt, Tilt);
		Z = ZLo - Df.Sink * Df.H * Sc * 100.f;
	}
	Out[DefId].Add(FTransform(Rot, FVector(Xw, Yw, Z), FVector(Sc)));
	return true;
}

// =================================================================================================
// cell generation
// =================================================================================================
void AFuelSinaiMap::FFuelScatterStream::GenerateCell(AFuelSinaiMap* Map, FCell& Cell, int32 CX, int32 CY, bool bNear, uint8 Tier, bool bAppend)
{
	using namespace FuelTypesLocal;
	const double T0 = FPlatformTime::Seconds();
	const float CellCm = bNear ? GCellNear : GCellFar;
	const float X0 = (float)CX * CellCm, Y0 = (float)CY * CellCm, X1 = X0 + CellCm, Y1 = Y0 + CellCm;
	Cell.Tier = Tier;
	if (!bAppend)
	{
		Cell.Instances = 0;
		Cell.SlotIdx.Reset();
		Cell.CrushBatchIds.Reset();
		Cell.ColliderSlots.Reset();
	}
	if (X1 < GMinX || X0 > GMaxX || Y1 < GMinY || Y0 > GMaxY) return; // outside the drivable box: empty cell

	TArray<TArray<FTransform>> Out;
	Out.SetNum(Defs.Num());

	// ---- road segments near this cell (all four events) ---------------------------------------------------------
	TArray<int32> SegIdx;
	GatherSegs(X0, Y0, X1, Y1, GRoadMarginM * 100.f, SegIdx);
	TArray<FRoadSeg> Segs;
	Segs.Reserve(SegIdx.Num());
	for (const int32 Idx : SegIdx) Segs.Add(RoadSegs[Idx]);
	const float OrgXM = FuelConst::SinaiOriginXCm * 0.01f;
	auto ClearanceM = [&Segs, OrgXM](float Xw, float Yw) -> float
	{
		if (Segs.Num() == 0) return 1000.f;
		const float LX = Xw * 0.01f - OrgXM, LY = Yw * 0.01f;
		float BestD2 = 1.e12f, BestHw = 0.f;
		for (const FRoadSeg& S : Segs)
		{
			const float dx = S.Bx - S.Ax, dy = S.By - S.Ay;
			const float L2 = dx * dx + dy * dy;
			float T = L2 > 1.e-6f ? ((LX - S.Ax) * dx + (LY - S.Ay) * dy) / L2 : 0.f;
			T = FMath::Clamp(T, 0.f, 1.f);
			const float ex = S.Ax + dx * T - LX, ey = S.Ay + dy * T - LY;
			const float D2 = ex * ex + ey * ey;
			if (D2 < BestD2) { BestD2 = D2; BestHw = S.Hw; }
		}
		return FMath::Sqrt(BestD2) - BestHw;
	};

	// ---- terrain probe grid (hollow depth / slope / height on 5 x 5 nodes) --------------------------------------
	FProbeGrid PG;
	BuildProbe(X0, Y0, CellCm, PG);

	// ---- per-cell def subset (same for L0 and L1 so the L1 items stay a strict subset of the L0 stream) --------
	FRandomStream SubRng((int32)(HashCellSeed(CX, CY, 0x9E37u) & 0x7fffffffu));
	auto MakeSubset = [this, &SubRng](const TArray<int32>& Src, TArray<int32>& Dst, int32 K)
	{
		TArray<int32> Pool = Src;
		Dst.Reset();
		for (int32 N = 0; N < K && Pool.Num() > 0; ++N)
		{
			float S = 0.f;
			for (const int32 Id : Pool) S += Defs[Id].D->Weight;
			float R = SubRng.FRand() * S;
			int32 Pick = Pool.Num() - 1;
			for (int32 I = 0; I < Pool.Num(); ++I)
			{
				R -= Defs[Pool[I]].D->Weight;
				if (R <= 0.f) { Pick = I; break; }
			}
			Dst.Add(Pool[Pick]);
			Pool.RemoveAtSwap(Pick);
		}
	};
	TArray<int32> SelGrass, SelPlant, SelClut, SelRock, SelBould, SelTree;
	if (bNear)
	{
		MakeSubset(IdsGrass, SelGrass, 2);
		MakeSubset(IdsPlant, SelPlant, 2);
		MakeSubset(IdsClut, SelClut, 3);
		MakeSubset(IdsRockSmall, SelRock, 2);
		MakeSubset(IdsRockAll, SelBould, 1);
	}
	else
	{
		MakeSubset(IdsPlant, SelPlant, 2);
		MakeSubset(IdsRockSmall, SelRock, 2);
		MakeSubset(IdsRockAll, SelBould, 2);
		MakeSubset(IdsTree, SelTree, 2);
	}

	// =================================================================================================
	// NEAR layer: dense scenery around the camera ("L0" full density, "L1" = 27 % subset of the same stream)
	// =================================================================================================
	if (bNear)
	{
		const float TierScale = (Tier == TierNearL0) ? 1.f : GTierScaleL1;
		const int32 NCand = GNearCandidates;
		// P28 append mode (L1 -> L0 upgrade in place): the L1 stream accepted R1 < PBase * GTierScaleL1, so only the
		// complement band [PBase*GTierScaleL1, PBase) is generated and appended - existing instances are untouched.
		const float R1Lo = bAppend ? GTierScaleL1 : 0.f;
		for (int32 C = 0; C < NCand; ++C)
		{
			FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x1000u + (uint32)C) & 0x7fffffffu));
			const float Xw = X0 + CR.FRand() * CellCm, Yw = Y0 + CR.FRand() * CellCm;
			const float R1 = CR.FRand(); // acceptance draw (identical for L0 / L1 -> nested sets)
			const float R2 = CR.FRand(); // kind draw
			if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
			const float Clr = ClearanceM(Xw, Yw);
			if (Clr < 2.8f) continue; // run-off strip beside the ribbon stays clear
			float D, S;
			PG.Sample((Xw - X0) / CellCm, (Yw - Y0) / CellCm, D, S);
			const float SaltW = PG.SampleSalt((Xw - X0) / CellCm, (Yw - Y0) / CellCm); // P28: sabkha weight 0..1

			// natural clumping: 220 m patches + 55 m detail (same seeds as the P22 shoulder dressing)
			const float Patch = ValueNoise(Xw / 22000.f, Yw / 22000.f, 7101) * 0.65f + ValueNoise(Xw / 5500.f, Yw / 5500.f, 7102) * 0.35f;
			const float Gate = FMath::Clamp((Patch - 0.30f) / 0.70f, 0.f, 1.f);
			const float PatchS = ValueNoise(Xw / 15000.f, Yw / 15000.f, 7201) * 0.6f + ValueNoise(Xw / 4000.f, Yw / 4000.f, 7202) * 0.4f;

			// hollow intensity 0..1.15 (P22 hollow depth; the carved road corridor itself also reads as a shallow swale)
			const float Hf = FMath::Clamp((D - 200.f) / 380.f, 0.f, 1.15f);

			// biome weights per candidate: Grass, Plant, Rock, Clutter, Boulder (+ density modifier)
			// P24 density push ("密集一些"): the streamed cells now carry ~2x the P23 instance budget per corridor cell
			// and ~4x on the open plain / slope grass, while the deep-hollow biome keeps its full concavity gain.
			float Wg = 0.f, Wp = 0.f, Wr = 0.f, Wc = 0.f, Wb = 0.f, Mod = 0.f, KindScale = 1.f;
			if (Clr < 45.f)
			{
				// road shoulder band: grass tufts + pebbles + low cover, shifting towards the hollow-floor mix
				// (plants + gravel) wherever the ground dips into a swale / wadi
				const float Blend = FMath::Clamp(Hf, 0.f, 1.f);
				Wg = FMath::Lerp(0.42f, 0.26f, Blend); Wp = FMath::Lerp(0.045f, 0.17f, Blend); Wr = FMath::Lerp(0.065f, 0.100f, Blend);
				Wc = FMath::Lerp(0.29f, 0.12f, Blend); Wb = FMath::Lerp(0.0020f, 0.0030f, Blend);
				Mod = (1.f - 0.55f * SS(5.f, 45.f, Clr)) * (0.48f + 0.92f * Gate) * (1.f + 1.10f * Hf);
			}
			else if (D >= 200.f)
			{
				// hollow-floor biome away from the ribbon: dense plants + gravel following the concave ground shape
				Wg = 0.30f; Wp = 0.20f; Wr = 0.115f; Wc = 0.14f; Wb = 0.0035f;
				Mod = Hf * (0.45f + 0.80f * Gate);
			}
			else if (S >= 0.035f && S <= 0.40f && PatchS >= 0.42f)
			{
				// P26: sand slopes carry far fewer objects (only sparse grass tufts + a few pebbles; dunes stay open sand)
				KindScale = 1.0f;
				Wg = 0.24f; Wp = 0.012f; Wr = 0.045f;
				Mod = FMath::Clamp((PatchS - 0.42f) / 0.58f, 0.f, 1.f) * 0.085f;
			}
			else
			{
				// open desert plain: scattered small rocks / dry scrub / gravel, still far sparser than the corridor
				Wg = 0.10f; Wp = 0.035f; Wr = 0.09f; Wc = 0.06f; Wb = 0.002f; Mod = 0.22f;
			}
			// P28 (user: "盐碱地带禁止出现植物，物件稀疏摆放，盐碱地带边缘逐渐过渡"): inside the sabkha crust grass / plants
// / plant clutter are banned (faded out over the first 10-45 % of the salt weight = the 125..195 m edge band of the
// terrain layer) and everything left thins out toward the pan centre while the salt weight ramps up.
			if (SaltW > 0.f)
			{
				const float VegK = 1.f - SS(0.10f, 0.45f, SaltW);
				Wg *= VegK; Wp *= VegK; Wc *= VegK;
				Mod *= (1.f - 0.80f * SaltW);
			}
			const float WSum = Wg + Wp + Wr + Wc + Wb;
			const float PBase = FMath::Min(0.94f, WSum * Mod * KindScale * DensityMul);
			if (bAppend) { if (R1 < PBase * R1Lo || R1 >= PBase) continue; }
			else if (R1 >= PBase * TierScale) continue;

			const float K = R2 * WSum;
			int32 DefId = -1;
			float MinClr = 3.0f, ExtraSlope = 0.f, SlopeCap = 0.66f;
			if (K < Wg)
			{
				if (SelGrass.Num() == 0) continue;
				if (CR.FRand() >= 0.5f) continue; // P26: grass density halved (identical stream for L0 / L1 -> still nested)
				DefId = PickFrom(SelGrass, CR); MinClr = 3.0f; ExtraSlope = 46.f; SlopeCap = 0.62f;
			}
			else if (K < Wg + Wp)
			{
				if (SelPlant.Num() == 0) continue;
				DefId = PickFrom(SelPlant, CR); MinClr = 3.6f; ExtraSlope = 0.f; SlopeCap = 0.55f;
			}
			else if (K < Wg + Wp + Wr)
			{
				if (SelRock.Num() == 0) continue;
				DefId = PickFrom(SelRock, CR); MinClr = 3.0f; ExtraSlope = 0.f; SlopeCap = 0.66f;
			}
			else if (K < Wg + Wp + Wr + Wc)
			{
				if (SelClut.Num() == 0) continue;
				DefId = PickFrom(SelClut, CR); MinClr = 2.8f; ExtraSlope = 0.f; SlopeCap = 0.70f;
			}
			else
			{
				if (SelBould.Num() == 0) continue;
				DefId = PickFrom(SelBould, CR); MinClr = 3.8f; ExtraSlope = 0.f; SlopeCap = 0.50f;
			}
			if (DefId < 0) continue; // P31: every FBX of this kind has Density = 0 in ScatterPerAsset.ini
			Place(Defs[DefId], DefId, Xw, Yw, Clr, MinClr, ExtraSlope, SlopeCap, PG, X0, Y0, CellCm, Out, CR);
		}
	}
	// =================================================================================================
	// FAR layer: sparse scanned rocks / plants / boulders for the mid + far silhouettes, valley tree groves
	// =================================================================================================
	else
	{
		const int32 NCand = 2600;
		const float BaseP = 0.045f; // 0.025 rock + 0.012 plant + 0.008 boulder (P24 density push)
		for (int32 C = 0; C < NCand; ++C)
		{
			FRandomStream CR((int32)(HashCellSeed(CX, CY, 0x2000u + (uint32)C) & 0x7fffffffu));
			const float Xw = X0 + CR.FRand() * CellCm, Yw = Y0 + CR.FRand() * CellCm;
			const float R1 = CR.FRand();
			const float R2 = CR.FRand();
			if (Xw < GMinX || Xw > GMaxX || Yw < GMinY || Yw > GMaxY) continue;
			const float Clr = ClearanceM(Xw, Yw);
			if (Clr < 3.0f) continue;
			float D, S;
			PG.Sample((Xw - X0) / CellCm, (Yw - Y0) / CellCm, D, S);
			const float SaltW = PG.SampleSalt((Xw - X0) / CellCm, (Yw - Y0) / CellCm);
			float Boost = 1.f;
			if (Clr < 42.f) Boost = 1.45f; // road corridor
			if (D >= 200.f) Boost = FMath::Max(Boost, 0.70f + 0.90f * FMath::Clamp((D - 200.f) / 380.f, 0.f, 1.1f)); // hollows / wadis
			if (D < 200.f && S > 0.035f) Boost *= 0.10f; // P26: sand slopes stay open — only a few far silhouettes
			Boost *= (1.f - 0.80f * SaltW); // P28: sabkha rocks only, sparse
			const float P = FMath::Min(0.90f, BaseP * Boost * DensityMul);
			if (R1 >= P) continue;
			const float K = R2;
			int32 DefId = -1;
			float MinClr = 3.2f, SlopeCap = 0.60f;
			if (K < 0.55f)
			{
				if (SelRock.Num() == 0) continue;
				DefId = PickFrom(SelRock, CR); MinClr = 3.2f; SlopeCap = 0.60f;
			}
			else if (K < 0.82f)
			{
				if (SelPlant.Num() == 0 || SaltW > 0.30f) continue; // P28: no plants on the salt pan (fades in over the edge)
				DefId = PickFrom(SelPlant, CR); MinClr = 3.6f; SlopeCap = 0.55f;
			}
			else
			{
				if (SelBould.Num() == 0) continue;
				DefId = PickFrom(SelBould, CR); MinClr = 3.8f; SlopeCap = 0.50f;
			}
			if (DefId < 0) continue; // P31: every FBX of this kind has Density = 0 in ScatterPerAsset.ini
			Place(Defs[DefId], DefId, Xw, Yw, Clr, MinClr, 0.f, SlopeCap, PG, X0, Y0, CellCm, Out, CR);
		}

		// ---- valley tree grove: the deepest valley-floor probe node of this far cell carries one grove -------
		if (SelTree.Num() > 0)
		{
			int32 BestI = -1;
			float BestScore = -1.f;
			for (int32 J = 0; J < PG.N; ++J)
			{
				for (int32 I = 0; I < PG.N; ++I)
				{
					const int32 Idx = J * PG.N + I;
					if (PG.D[Idx] < 420.f) continue;
					if (PG.Salt[Idx] > 0.05f) continue; // P28: never a grove on / at the edge of the sabkha pan
					const float NX = X0 + I * PG.Step, NY = Y0 + J * PG.Step;
					const float Vd = ValleyDepthCm(NX, NY);
					if (Vd < 75.f) continue; // valley / basin floor only (not a hillside gully or dune slope)
					const float Score = PG.D[Idx] + Vd * 0.5f;
					if (Score > BestScore) { BestScore = Score; BestI = Idx; }
				}
			}
			if (BestI >= 0)
			{
				FRandomStream GR((int32)(HashCellSeed(CX, CY, 0x77A1u) & 0x7fffffffu));
				const int32 GI = BestI % PG.N, GJ = BestI / PG.N;
				const float PX = X0 + GI * PG.Step + GR.FRandRange(-PG.Step * 0.4f, PG.Step * 0.4f);
				const float PY = Y0 + GJ * PG.Step + GR.FRandRange(-PG.Step * 0.4f, PG.Step * 0.4f);
				const float PF = FMath::Clamp((PG.D[BestI] - 420.f) / 420.f, 0.f, 1.f);
				// P26: tree count halved (was 4-6 + 2); height doubled below (dunes' tall fan palms / acacias: 18-48 m)
				const int32 Num = GR.RandRange(2, 3) + (GR.FRand() < PF ? 1 : 0);
				const float GroveR = GR.FRandRange(900.f, 1900.f); // P25: wider grove footprint for 15-24 m canopies
				for (int32 K = 0; K < Num; ++K)
				{
					// P30 (user: "棕榈树和枯树、树墩的数量都减半"): drop every other slot -> palm grove tree count is
					// halved (deterministic draw from GR keeps the grove reproducible for the same cell).
					if (GR.FRand() < 0.5f) continue;
					const float Ang = GR.FRandRange(0.f, 6.2832f);
					const float Rd = FMath::Sqrt(GR.FRand()) * GroveR;
					const float X = PX + FMath::Cos(Ang) * Rd, Y = PY + FMath::Sin(Ang) * Rd;
					if (X < GMinX || X > GMaxX || Y < GMinY || Y > GMaxY) continue;
					const int32 DefId = PickFrom(SelTree, GR);
					if (DefId < 0) continue; // P31: every palm FBX has Density = 0 in ScatterPerAsset.ini
					const FDefInfo& DI = Defs[DefId];
					const FFHScatterDef& Df = *DI.D;
					// P29/P31: resolved per-FBX scale bounds (default: linear W/H/D <= 5x authored; ScatterPerAsset.ini
					// can override ScaleMin/ScaleMax for this palm).  Uniform XYZ, no Z stretch.
					const float Sc = FMath::Lerp(DI.ScaleMin, DI.ScaleMax, FMath::Pow(GR.FRand(), 0.75f));
					// P31: per-FBX placement mode also applies to palms (Place=toppled -> fallen trunk lying on its side).
					const bool bToppled = DI.PlaceMode == 1 || (DI.PlaceMode == 2 && GR.FRand() < DI.ToppleChance);
					// P25 run-off: 15-24 m canopies carry a 0.9-1.7 m trunk collider; keep them >= 13.5 m + trunk radius
					// outside the ribbon edge (was 7 m) so a car that cuts a bend has room before the first trunk.
					// P31: a toppled palm reaches H*Sc towards the road -> add its full lying length to the clearance.
					if (ClearanceM(X, Y) < 13.5f + 0.30f * Sc + (bToppled ? Df.H * Sc : 0.f)) continue;
					const float Z = SinaiH(X, Y);
					if (Z < 60.f) continue;
					const float Zx = SinaiH(X + 320.f, Y), Zy = SinaiH(X, Y + 320.f);
					if (FMath::Abs(Zx - Z) > 75.f || FMath::Abs(Zy - Z) > 75.f) continue; // valley floor only
					const float Zxn = SinaiH(X - 320.f, Y), Zyn = SinaiH(X, Y - 320.f);
					const float ZLo = FMath::Min(FMath::Min(Z, FMath::Min(Zx, Zxn)), FMath::Min(Zy, Zyn));
					if (bToppled)
					{
						const float Sign = GR.FRand() < 0.5f ? 1.f : -1.f;
						const FRotator Rot(GR.FRandRange(-3.f, 3.f), GR.FRandRange(0.f, 360.f), Sign * 90.f + GR.FRandRange(-4.f, 4.f));
						float MinZCm, ExtZCm;
						RotatedBoundsZCm(Df, Rot.Quaternion(), MinZCm, ExtZCm);
						Out[DefId].Add(FTransform(Rot, FVector(X, Y, ZLo - Df.Sink * ExtZCm * Sc - MinZCm * Sc), FVector(Sc)));
					}
					else
					{
						Out[DefId].Add(FTransform(FRotator(GR.FRandRange(-2.f, 2.f), GR.FRandRange(0.f, 360.f), GR.FRandRange(-2.f, 2.f)),
							FVector(X, Y, ZLo - Df.Sink * Df.H * Sc * 100.f), FVector(Sc, Sc, Sc))); // P28: uniform, authored height
					}
				}
			}
		}

		// ---- P28 landmark boulders: the two big authored rock faces (RockFace01/02, ~5 m tall at FBX scale 1.0) are
		// scattered SPARSELY on the far layer as giant landmarks; never on the salt pan, steep slopes or near roads.
		if (IdGiantRock01 >= 0 || IdGiantRock02 >= 0)
		{
			FRandomStream RR((int32)(HashCellSeed(CX, CY, 0x9E37u) & 0x7fffffffu));
			const float R1 = RR.FRand(), R2 = RR.FRand(), R3 = RR.FRand(), R4 = RR.FRand();
			if (R1 < 0.55f)
			{
				const int32 DefId = (IdGiantRock02 >= 0 && (IdGiantRock01 < 0 || R2 < 0.50f)) ? IdGiantRock02 : IdGiantRock01;
				// P31: per-FBX Density gates the landmark probability (0 = no giant rocks, 0.5 = half as many, ...).
				if (DefId >= 0 && R1 < 0.55f * FMath::Clamp(Defs[DefId].Density, 0.f, 1.f))
				{
					const int32 NI = FMath::Clamp((int32)(R3 * PG.N), 0, PG.N - 1);
					const int32 NJ = FMath::Clamp((int32)(R4 * PG.N), 0, PG.N - 1);
					const int32 Idx = NJ * PG.N + NI;
					if (PG.Salt[Idx] < 0.30f && PG.Slope[Idx] < 0.26f)
					{
						const float Xw = X0 + (NI + 0.5f) * PG.Step, Yw = Y0 + (NJ + 0.5f) * PG.Step;
						Place(Defs[DefId], DefId, Xw, Yw, ClearanceM(Xw, Yw), 55.f, 0.f, 0.26f, PG, X0, Y0, CellCm, Out, RR);
					}
				}
			}
		}
	}

	// ---- commit to pooled HISM slots + collision registries -----------------------------------------------------
	CommitCell(Map, Cell, Out, bAppend);
	AccumGenSec += FPlatformTime::Seconds() - T0;
	++CellsGen;
}

int32 AFuelSinaiMap::FFuelScatterStream::AcquireSlot(AFuelSinaiMap* Map, int32 DefId, float CullCm)
{
	const int32 RoughCm = FMath::RoundToInt(CullCm);
	const int64 PoolKey = ((int64)DefId << 32) | (int64)(uint32)RoughCm; // P28: pool per (def, draw distance)
	if (TArray<int32>* Free = FreeSlots.Find(PoolKey))
	{
		if (Free->Num() > 0)
		{
			const int32 Idx = Free->Pop(EAllowShrinking::No);
			Slots[Idx].bInUse = true;
			return Idx;
		}
	}
	const FDefInfo& DI = Defs[DefId];
	const double TSlot0 = FPlatformTime::Seconds();
	// P28: the draw distance is the tier's streaming radius + margin (no instance ever pops in inside the loaded area)
	UHierarchicalInstancedStaticMeshComponent* H = Map->CreateFHScatterComponent(DI.D->Mesh, DI.D->TexCount, DI.D->bFoliage, CullCm, DI.bCastShadow, DI.D->TexBase);
	AccumSlotSec += FPlatformTime::Seconds() - TSlot0;
	++NumNewSlots;
	if (!H) return -1;
	FSlot Sl;
	Sl.HISM = H; Sl.DefId = DefId; Sl.CullCm = CullCm; Sl.PoolKey = PoolKey; Sl.bInUse = true;
	return Slots.Add(Sl);
}

void AFuelSinaiMap::FFuelScatterStream::CommitCell(AFuelSinaiMap* Map, FCell& Cell, TArray<TArray<FTransform>>& Out, bool bAppend)
{
	AFuelWorld* W = Map ? Map->Host : nullptr;
	int32 AddedTotal = 0;
	for (int32 DefId = 0; DefId < Out.Num(); ++DefId)
	{
		const TArray<FTransform>& Xf = Out[DefId];
		if (Xf.Num() == 0) continue;
		int32 SlotIdx = -1;
		if (bAppend)
		{
			// P28: append to the slot this cell already owns for the same def (L1 -> L0 upgrade, no rebuild pop)
			for (const int32 Idx : Cell.SlotIdx)
			{
				if (Slots.IsValidIndex(Idx) && Slots[Idx].DefId == DefId) { SlotIdx = Idx; break; }
			}
		}
		const bool bNewSlot = SlotIdx < 0;
		// P28: draw distance = tier streaming radius + margin (near 44 m..; far 148 m.. — see TierDrawCm)
		if (bNewSlot) SlotIdx = AcquireSlot(Map, DefId, TierDrawCm(Cell.Tier, Defs[DefId].D->CullCm));
		if (SlotIdx < 0) continue;
		UHierarchicalInstancedStaticMeshComponent* H = Slots[SlotIdx].HISM;
		const int32 InstanceBase = bNewSlot ? 0 : H->GetInstanceCount();
		const double TAdd0 = FPlatformTime::Seconds();
		H->AddInstances(Xf, false, true, false);
		AccumAddSec += FPlatformTime::Seconds() - TAdd0;
		if (bNewSlot) Cell.SlotIdx.Add(SlotIdx);
		Cell.Instances += Xf.Num();
		AddedTotal += Xf.Num();
		if (!W) continue;
		const FDefInfo& DI = Defs[DefId];
		if (DI.Kind == KindTree || DI.bSolidRock)
		{
			UStaticMesh* SM = H->GetStaticMesh();
			if (!SM) continue;
			const FBoxSphereBounds LB = SM->GetBounds();
			for (int32 XI = 0; XI < Xf.Num(); ++XI)
			{
				const FTransform& T = Xf[XI];
				const FVector S = T.GetScale3D().GetAbs();
				const FVector C = T.TransformPosition(LB.Origin);
				// trees: thin trunk collider (30 cm x instance scale); boulders: 0.58 x half footprint (P23 factors)
				const float R = DI.Kind == KindTree ? 30.f * FMath::Max(S.X, S.Y) : 0.58f * FMath::Max(LB.BoxExtent.X * S.X, LB.BoxExtent.Y * S.Y);
				// P26: trees get an uproot record so a hard hit knocks the instance over (falls + tumbles) instead of walling the car.
				const int32 TreeIdx = DI.Kind == KindTree ? W->RegisterScatterTree(H, InstanceBase + XI, T, LB.BoxExtent.Z * S.Z) : -1;
				Cell.ColliderSlots.Add(W->AcquireDynamicRoundCollider(C, R, LB.BoxExtent.Z * S.Z, TreeIdx));
			}
		}
		else
		{
			// small rocks + ground clutter (pebbles / gravel) get flicked sideways when the car is cornering over them.
			// P28: slab rocks are never flung — they stay put and jolt the suspension (bAffectsSuspension).
			const bool bFlingable = !DI.bSlabRock && ((DI.Kind == KindRock && !DI.bSolidRock) || (DI.Kind == KindClutter));
			const int32 BatchId = W->RegisterISMCrushableBatch(H, Xf, DI.CrushRadiusFactor, DI.CrushFlatten, bFlingable, InstanceBase, DI.bSlabRock);
			if (BatchId) Cell.CrushBatchIds.Add(BatchId);
		}
	}
	LiveInstances += AddedTotal;
}

void AFuelSinaiMap::FFuelScatterStream::ReleaseCell(AFuelSinaiMap* Map, FCell& Cell)
{
	for (const int32 Idx : Cell.SlotIdx)
	{
		if (!Slots.IsValidIndex(Idx)) continue;
		FSlot& Sl = Slots[Idx];
		if (Sl.HISM) Sl.HISM->ClearInstances();
		Sl.bInUse = false;
		FreeSlots.FindOrAdd(Sl.PoolKey).Add(Idx);
	}
	if (Map && Map->Host)
	{
		for (const int32 BatchId : Cell.CrushBatchIds) Map->Host->UnregisterCrushableBatch(BatchId);
		if (Cell.ColliderSlots.Num() > 0) Map->Host->ReleaseDynamicColliders(Cell.ColliderSlots);
	}
	LiveInstances -= Cell.Instances;
	Cell.Instances = 0;
	Cell.SlotIdx.Reset();
	Cell.CrushBatchIds.Reset();
	Cell.ColliderSlots.Reset();
}

void AFuelSinaiMap::FFuelScatterStream::ReleaseAll(AFuelSinaiMap* Map)
{
	for (auto& KV : NearCells) ReleaseCell(Map, KV.Value);
	NearCells.Reset();
	for (auto& KV : FarCells) ReleaseCell(Map, KV.Value);
	FarCells.Reset();
}

// =================================================================================================
// AFuelSinaiMap: streamer start-up + per-frame update
// =================================================================================================
AFuelSinaiMap::~AFuelSinaiMap()
{
	delete ScatterStream;
	ScatterStream = nullptr;
}

void AFuelSinaiMap::InitScatterStream()
{
	if (!Host || ScatterStream) return;
	ScatterStream = new FFuelScatterStream();
	FFuelScatterStream& S = *ScatterStream;
	FParse::Value(FCommandLine::Get(), TEXT("ScatterBudgetMs="), S.BudgetMs);
	FParse::Value(FCommandLine::Get(), TEXT("ScatterDensity="), S.DensityMul);
	S.BudgetMs = FMath::Clamp(S.BudgetMs, 0.25f, 30.f);
	S.DensityMul = FMath::Clamp(S.DensityMul, 0.1f, 3.f);
	if (FParse::Param(FCommandLine::Get(), TEXT("ScatterOff"))) S.bEnabled = false;
	S.BuildDefs();
	S.InitTunes(); // P31: load ScatterPerAsset.ini (writes the commented template on first run) + re-resolve defs
	S.BuildRoadSegs();
	UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P24 stream init: defs=%d roadSegs=%d roadBuckets=%d nearCell=%.0fm (L0<=%.0fm, load<=%.0fm, keep<=%.0fm) farCell=%.0fm (load<=%.0fm) budget=%.1fms density=%.2f enabled=%d"),
		S.Defs.Num(), S.RoadSegs.Num(), S.RoadBucket.Num(), GCellNear * 0.01f, GNearL0 * 0.01f, GNearLoad * 0.01f, GNearKeep * 0.01f, GCellFar * 0.01f, GFarLoad * 0.01f, S.BudgetMs, S.DensityMul, S.bEnabled ? 1 : 0);
}

void AFuelSinaiMap::UpdateScatterStream(float Dt)
{
	if (!ScatterStream || !Host) return;
	FFuelScatterStream& S = *ScatterStream;
	if (!S.bEnabled) return;

	// P31: live reload of ScatterPerAsset.ini — when the file's timestamp changes, re-resolve every FBX's
	// size / density / placement mode and flag the live cells for a rebuild around the camera.
	S.RefreshTunesIfChanged(false);

	const FVector Focus = Host->LastCamPos;
	const float FX = Focus.X, FY = Focus.Y;
	// Only the Sinai square is streamed (the map also ticks while the player is on the Prime map).
	const bool bInSinai = FX > GMinX - 20000.f && FX < GMaxX + 20000.f && FY > GMinY - 20000.f && FY < GMaxY + 20000.f;
	if (!bInSinai)
	{
		if (S.NearCells.Num() > 0 || S.FarCells.Num() > 0) S.ReleaseAll(this);
		S.bEverUpdated = false;
		return;
	}

	if (!S.bEverUpdated) { S.bEverUpdated = true; S.bForceSync = true; S.LastFocus = Focus; S.FocusVel = FVector::ZeroVector; }
	const float JumpCm = FVector2D(FX - S.LastFocus.X, FY - S.LastFocus.Y).Size();
	const bool bTeleport = S.bForceSync || JumpCm > GTeleportCm;
	// P26: speed-aware preload — smoothed camera velocity drives every radius so the cells ahead of the car are
	// already built (the near layer reaches 18-27 m further and the far silhouettes 70-115 m further at top speed).
	if (Dt > 1e-4f)
	{
		if (bTeleport) S.FocusVel = FVector::ZeroVector;
		else
		{
			const FVector Inst((Focus.X - S.LastFocus.X) / Dt, (Focus.Y - S.LastFocus.Y) / Dt, 0.f);
			S.FocusVel = FMath::Lerp(S.FocusVel, Inst.GetClampedToMaxSize(9000.f), FMath::Clamp(Dt * 6.f, 0.f, 1.f));
		}
	}
	const float Spd = S.FocusVel.Size2D();
	S.EffNearL0 = GNearL0 + FMath::Clamp(Spd * 0.30f, 0.f, 9000.f);
	S.EffNearL0Keep = GNearL0Keep + FMath::Clamp(Spd * 0.30f, 0.f, 9000.f);
	S.EffNearLoad = GNearLoad + FMath::Clamp(Spd * 0.65f, 0.f, 18000.f);
	S.EffNearKeep = S.EffNearLoad + 10000.f;
	S.EffFarLoad = GFarLoad + FMath::Clamp(Spd * 5.0f, 0.f, 90000.f);
	S.EffFarKeep = S.EffFarLoad + 14000.f;
	S.FarFocus = Focus + S.FocusVel * 2.5f; // look-ahead point for the far layer (up to ~220 m ahead at 300 km/h)
	S.LastFocus = Focus;
	S.bForceSync = false;

	const double TFrame0 = FPlatformTime::Seconds();
	int32 Released = 0, Generated = 0;

	if (bTeleport)
	{
		Released = S.NearCells.Num() + S.FarCells.Num();
		S.ReleaseAll(this);
	}
	else
	{
		// ---- 1) unload stale near / far cells (hysteresis radius) --------------------------------------------
		for (auto It = S.NearCells.CreateIterator(); It; ++It)
		{
			if (DistToCellBox(FX, FY, It.Key().CX, It.Key().CY, GCellNear) > S.EffNearKeep)
			{
				S.ReleaseCell(this, It.Value());
				It.RemoveCurrent();
				++Released;
			}
		}
		for (auto It = S.FarCells.CreateIterator(); It; ++It)
		{
			if (DistToCellBox(S.FarFocus.X, S.FarFocus.Y, It.Key().CX, It.Key().CY, GCellFar) > S.EffFarKeep)
			{
				S.ReleaseCell(this, It.Value());
				It.RemoveCurrent();
				++Released;
			}
		}
	}

	// ---- 2) gather wanted cells (missing + needing a tier change), nearest first ------------------------------
	struct FNeed { float Dist; int32 CX, CY; uint8 Tier; bool bNear; };
	TArray<FNeed> Need;
	{
		const int32 CX0 = FMath::FloorToInt((FX - S.EffNearKeep) / GCellNear), CX1 = FMath::FloorToInt((FX + S.EffNearKeep) / GCellNear);
		const int32 CY0 = FMath::FloorToInt((FY - S.EffNearKeep) / GCellNear), CY1 = FMath::FloorToInt((FY + S.EffNearKeep) / GCellNear);
		for (int32 CY = CY0; CY <= CY1; ++CY)
		{
			for (int32 CX = CX0; CX <= CX1; ++CX)
			{
				const float D = DistToCellBox(FX, FY, CX, CY, GCellNear);
				if (D > S.EffNearKeep) continue;
				const FFuelScatterStream::FCellKey Key{ CX, CY };
				const FFuelScatterStream::FCell* Existing = S.NearCells.Find(Key);
				if (!Existing)
				{
					if (D <= S.EffNearLoad) Need.Add({ D, CX, CY, (uint8)(D <= S.EffNearL0 ? TierNearL0 : TierNearL1), true });
				}
				else
				{
					// P28 pop-in fix: an L1 cell upgrades to L0 IN PLACE (append-only, see GenOne) and L0 cells are never
					// downgraded again (they simply unload at EffNearKeep) — a cell is therefore never rebuilt in view.
					if (Existing->Tier == TierNearL1 && D <= S.EffNearL0) Need.Add({ D, CX, CY, (uint8)TierNearL0, true });
				}
			}
		}
		const float FFX = S.FarFocus.X, FFY = S.FarFocus.Y;
		const int32 FX0 = FMath::FloorToInt((FFX - S.EffFarKeep) / GCellFar), FX1 = FMath::FloorToInt((FFX + S.EffFarKeep) / GCellFar);
		const int32 FY0 = FMath::FloorToInt((FFY - S.EffFarKeep) / GCellFar), FY1 = FMath::FloorToInt((FFY + S.EffFarKeep) / GCellFar);
		for (int32 CY = FY0; CY <= FY1; ++CY)
		{
			for (int32 CX = FX0; CX <= FX1; ++CX)
			{
				const float D = DistToCellBox(FFX, FFY, CX, CY, GCellFar);
				if (D > S.EffFarLoad) continue;
				const FFuelScatterStream::FCellKey Key{ CX, CY };
				if (!S.FarCells.Contains(Key)) Need.Add({ D, CX, CY, (uint8)TierFar, false });
			}
		}
		Need.Sort([](const FNeed& A, const FNeed& B) { return A.Dist < B.Dist; });
	}

	// ---- 3) generate: after a teleport the near sync ring is generated immediately, the rest runs on budget ---
	auto GenOne = [&](const FNeed& N)
	{
		TMap<FFuelScatterStream::FCellKey, FFuelScatterStream::FCell>& MapRef = N.bNear ? S.NearCells : S.FarCells;
		const FFuelScatterStream::FCellKey Key{ N.CX, N.CY };
		if (FFuelScatterStream::FCell* Old = MapRef.Find(Key))
		{
			// P28: L1 -> L0 is an in-place APPEND of the missing candidates (the old rebuild cleared the slot first,
			// which is what made scenery pop in ahead of the car).  Anything else is a fresh build.
			if (N.bNear && Old->Tier == TierNearL1 && N.Tier == TierNearL0)
			{
				S.GenerateCell(this, *Old, N.CX, N.CY, true, TierNearL0, true);
			}
			else
			{
				S.ReleaseCell(this, *Old);
				S.GenerateCell(this, *Old, N.CX, N.CY, N.bNear, N.Tier, false);
			}
		}
		else
		{
			FFuelScatterStream::FCell& NewCell = MapRef.Add(Key);
			S.GenerateCell(this, NewCell, N.CX, N.CY, N.bNear, N.Tier, false);
		}
		++Generated;
	};
	// P26: view guarantee — every cell inside the guaranteed view radius (5.5 m + 0.5 x speed, up to 140 m; near
	// cells up to 120 m on a teleport) is generated in the same frame, so nothing pops in ahead of the camera.
	// The outer ring (preload) then runs on the per-frame budget.
	const float ForceR = bTeleport ? FMath::Max(GSyncRadiusCm, S.EffNearL0) : FMath::Clamp(5500.f + Spd * 0.50f, 5500.f, 14000.f);
	int32 FirstBudget = 0;
	int32 SyncGen = 0;
	for (; FirstBudget < Need.Num(); ++FirstBudget)
	{
		if (Need[FirstBudget].Dist > ForceR) break;
		if (SyncGen >= 3) break; // at most 3 synchronous cells per frame (hitch guard); the rest finishes on budget below
		GenOne(Need[FirstBudget]);
		++SyncGen;
	}
	const double BudgetSec = (double)S.BudgetMs * 0.001;
	for (int32 I = FirstBudget; I < Need.Num(); ++I)
	{
		if (FPlatformTime::Seconds() - TFrame0 >= BudgetSec) break;
		GenOne(Need[I]);
	}

	// ---- 4) stats: once per second (or on teleport / first sync) ------------------------------------------------
	const double Now = FPlatformTime::Seconds();
	const bool bLog = bTeleport || (Now - S.LastLogTime >= 2.0);
	if (bLog)
	{
		S.LastLogTime = Now;
		int32 NL0 = 0, NL1 = 0, NFar = 0;
		for (const auto& KV : S.NearCells) { if (KV.Value.Tier == TierNearL0) ++NL0; else ++NL1; }
		NFar = S.FarCells.Num();
		int32 SlotsUsed = 0;
		for (const FFuelScatterStream::FSlot& Sl : S.Slots) if (Sl.bInUse) ++SlotsUsed;
		const double AvgMs = S.CellsGen > 0 ? (S.AccumGenSec * 1000.0 / S.CellsGen) : 0.0;
		UE_LOG(LogTemp, Display, TEXT("[FR-SCATTER] P24 stream: near=%d (L0=%d L1=%d) far=%d liveInst=%d HISM=%d/%d crush=%d dynCol=%d gen=%d thisFrame=%d (incl. %d sync) released=%d avgCell=%.2fms | jump=%.0fm budget=%.1fms density=%.2f | slot=%.1fs/%d add=%.1fs"),
			NL0 + NL1, NL0, NL1, NFar, S.LiveInstances, SlotsUsed, S.Slots.Num(), Host->GetCrushableCount(), Host->GetColliderCount(), S.CellsGen, Generated, bTeleport ? Generated : 0, Released, AvgMs, JumpCm * 0.01f, S.BudgetMs, S.DensityMul,
			S.AccumSlotSec, S.NumNewSlots, S.AccumAddSec);
	}
}