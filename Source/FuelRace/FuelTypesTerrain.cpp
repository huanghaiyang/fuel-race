#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"


// P8: layer-weight core sharing the caller's stage distances (identical maths to the old inline version).
	void SinaiWeightsCore(const FSinaiGeom& G, float LX, float LY, float H, const float D[FuelConst::SinaiStageCount], float OutW[7])
	{
		for (int32 I = 0; I < 7; ++I) OutW[I] = 0.f;
		float DRoute = D[0];
	for (int32 K = 1; K < FuelConst::SinaiStageCount; ++K) DRoute = FMath::Min(DRoute, D[K]);
		const float CoastD = (LX + LY) * 0.70710678f;
		const float N1 = 0.5f + 0.5f * Fbm(LX * 0.0014f + 1.3f, LY * 0.0014f + 4.7f, 3, 401);
	const float N2 = 0.5f + 0.5f * Fbm(LX * 0.0038f + 6.1f, LY * 0.0038f + 2.9f, 2, 409);
	const float Land = SS(-20.f, 120.f, CoastD);
	const float FarMask = SS(550.f, 1700.f, DRoute) * Land * (1.f - SS(100.f, 215.f, D[9]));

	// 0 Dune: SS2 high dunes + SS8 maze + far erg seas.
	float WDune = FMath::Max(1.f - SS(150.f, 440.f, D[1]), 1.f - SS(70.f, 205.f, D[7]));
	WDune = FMath::Max(WDune, SS(0.54f, 0.70f, N1) * FarMask * 0.88f);
	OutW[0] = WDune;

	// 1 Coast: pale beach + SS4 coral shelf.
	float WCoast = SS(-60.f, 20.f, CoastD) * (1.f - SS(35.f, 145.f, CoastD)) * 0.95f;
	WCoast = FMath::Max(WCoast, (1.f - SS(80.f, 230.f, D[3])) * 0.85f);
	OutW[1] = WCoast;

	// 2 Canyon red floor, 3 wadi mud, 4 salt crust, 5 gravel shelf.
	OutW[2] = (1.f - SS(80.f, 158.f, D[2])) * 0.95f;
	OutW[3] = (1.f - SS(45.f, 125.f, D[4])) * 0.95f;
	OutW[4] = (1.f - SS(125.f, 195.f, D[5])) * 0.97f;
	float WGravel = (1.f - SS(70.f, 185.f, D[8])) * 0.92f;
	WGravel = FMath::Max(WGravel, SS(0.46f, 0.30f, N1) * FarMask * 0.62f);
	OutW[5] = WGravel;

	// 6 Rubble / reg talus: near-route rocky aprons and far mountain skirts.
	const float NearRubble = SS(15.f, 38.f, H) * SS(60.f, 165.f, DRoute) * (1.f - SS(125.f, 195.f, D[5])) * (1.f - SS(100.f, 215.f, D[9])) * 0.72f;
	const float FarRubble = SS(58.f, 130.f, H) * FarMask * 0.80f;
	OutW[6] = FMath::Max(NearRubble, FarRubble);

	// Keep the layer stack additive-safe; base grain takes whatever budget is left.
	float Sum = 0.f;
	for (int32 I = 0; I < 7; ++I) Sum += OutW[I];
	if (Sum > 0.97f)
	{
		const float Sc = 0.97f / Sum;
		for (int32 I = 0; I < 7; ++I) OutW[I] *= Sc;
	}
}


	// P8: public wrappers. SinaiLayerWeightsAt keeps its old behaviour; SinaiVertexAt computes layer weights + colour
	// from ONE 10-stage distance pass (used by AFuelSinaiMap::BuildTerrain on worker threads; caller pre-heats
	// SinaiGeom() on the game thread first). Same maths as SinaiLayerWeightsAt + SinaiColorAt, so the terrain looks
	// identical, just with half the DistToStageM calls.
	void FFuelTerrain::SinaiLayerWeightsAt(float X, float Y, float OutW[7])
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		SinaiWeightsCore(G, LX, LY, SinaiGridCmImpl(X, Y) * 0.01f, D, OutW);
	}

	float FFuelTerrain::SinaiSaltWeight(float X, float Y)
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		// mirrors layer 4 (Salt) of SinaiWeightsCore: full crust within 125 m of the stage-5 (salt pan) line,
		// fading to zero at 195 m -> the scatter rules fade with it, so the salt flat edge transitions gradually.
		const float D5 = DistToStageM(G, 5, LX, LY);
		return FMath::Clamp(1.f - SS(125.f, 195.f, D5), 0.f, 1.f);
	}

	void FFuelTerrain::SinaiVertexAt(float X, float Y, float OutW[7], FLinearColor& OutColor)
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		SinaiWeightsCore(G, LX, LY, SinaiGridCmImpl(X, Y) * 0.01f, D, OutW);
		OutColor = SinaiColorCore(G, LX, LY, SinaiCoarseGridCmImpl(X, Y) * 0.01f, D);
	}

FString FFuelTerrain::SinaiGridNameCm(float X, float Y)
{
	const float LXM = (X - FuelConst::SinaiOriginXCm) * 0.01f;
	const float LYM = Y * 0.01f;
	const float CellM = FuelConst::SinaiGridCellCm * 0.01f;
	const int32 Col = FMath::FloorToInt((LXM - FuelConst::SinaiGridMinLxM) / CellM);
	const int32 Row = FMath::FloorToInt((FuelConst::SinaiGridMaxLyM - LYM) / CellM);
	if (Col < 0 || Col >= FuelConst::SinaiGridCols || Row < 0 || Row >= FuelConst::SinaiGridRows) return TEXT("--");
	FString ColName;
	if (Col < 26) ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + Col));
	else { ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (Col / 26) - 1)); ColName.AppendChar(static_cast<TCHAR>(TEXT('A') + (Col % 26))); }
	return FString::Printf(TEXT("%s%d"), *ColName, Row + 1);
}

bool FFuelTerrain::SinaiGridCenterCm(const FString& CellName, float& OutX, float& OutY)
{
	const FString Trim = CellName.TrimStartAndEnd().ToUpper();
	int32 Split = 0;
	while (Split < Trim.Len() && Trim[Split] >= TEXT('A') && Trim[Split] <= TEXT('Z')) ++Split;
	if (Split <= 0 || Split >= Trim.Len()) return false;
	int32 Col = 0;
	for (int32 I = 0; I < Split; ++I) Col = Col * 26 + static_cast<int32>(Trim[I] - TEXT('A') + 1);
	Col -= 1;
	const int32 RowIdx = FCString::Atoi(*Trim.Mid(Split)) - 1;
	if (Col < 0 || Col >= FuelConst::SinaiGridCols || RowIdx < 0 || RowIdx >= FuelConst::SinaiGridRows) return false;
	const float CellM = FuelConst::SinaiGridCellCm * 0.01f;
	const float LXM = FuelConst::SinaiGridMinLxM + (Col + 0.5f) * CellM;
	const float LYM = FuelConst::SinaiGridMaxLyM - (RowIdx + 0.5f) * CellM;
	OutX = FuelConst::SinaiOriginXCm + LXM * 100.f;
	OutY = LYM * 100.f;
	return true;
}

float FFuelTerrain::SinaiRoadHalfWidthCm(int32 StageIdx)
{
	const FSinaiGeom& G = SinaiGeom();
	return G.Stages[FMath::Clamp(StageIdx, 0, FuelConst::SinaiStageCount - 1)].HalfWidthCm;
}

void FFuelTerrain::SinaiNearest(float X, float Y, int32& OutStage, float& OutDistCm)
{
	const FSinaiGeom& G = SinaiGeom();
	const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f, LY = Y * 0.01f;
	float D[FuelConst::SinaiStageCount];
	for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
	int32 BestK = 0;
	const float BestM = SinaiNearestStageM(G, LX, LY, BestK, D);
	OutStage = BestK;
	OutDistCm = BestM * 100.f;
}

FString FFuelTerrain::SinaiSurfaceName(float X, float Y)
{
	int32 K = 0;
	float Dist = 0.f;
	SinaiNearest(X, Y, K, Dist);
	const bool bOn = Dist < SinaiRoadHalfWidthCm(K);
	switch (K)
	{
	case 0: return FFuelLoc::T(bOn ? TEXT("ASPHALT HIGHWAY") : TEXT("COASTAL SAND"));
	case 1: return FFuelLoc::T(bOn ? TEXT("DUNE SAND TRACK") : TEXT("LOOSE DUNE SAND"));
	case 2: return FFuelLoc::T(bOn ? TEXT("CANYON GRAVEL") : TEXT("RED SANDSTONE"));
	case 3: return FFuelLoc::T(bOn ? TEXT("COASTAL GRAVEL") : TEXT("CORAL GRAVEL"));
	case 4: return FFuelLoc::T(bOn ? TEXT("CRACKED MUD") : TEXT("WADI SILT"));
	case 5: return FFuelLoc::T(bOn ? TEXT("SALT PAN") : TEXT("SABKHA CRUST"));
	case 6: return FFuelLoc::T(bOn ? TEXT("MOUNTAIN GRAVEL") : TEXT("ROCKY SLOPE"));
	case 7: return FFuelLoc::T(bOn ? TEXT("MAZE SAND TRACK") : TEXT("DUNE SAND"));
	case 8: return FFuelLoc::T(bOn ? TEXT("CRUSHED GRAVEL") : TEXT("GRAVEL FIELD"));
	default: return FFuelLoc::T(bOn ? TEXT("CITY ASPHALT") : TEXT("PAVED PLAZA"));
	}
}
