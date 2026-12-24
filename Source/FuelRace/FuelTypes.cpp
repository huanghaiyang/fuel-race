#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"

float FFuelTerrain::SinaiMeshHeightCm(float X, float Y)
{
	return SinaiCoarseGridCmImpl(X, Y);
}

float FFuelTerrain::RawHeightCm(float X, float Y)
{
	if (IsSinaiX(X)) return SinaiRawHeightCm(X, Y);
	const float U = X * 0.01f;
	const float V = Y * 0.01f;

	float H = 7.0f + 4.2f * Fbm(U * 0.0016f + 3.1f, V * 0.0016f - 1.7f, 4, 11);
	H += 5.5f * (0.5f + 0.5f * Fbm(U * 0.0031f + 9.2f, V * 0.0031f + 2.4f, 3, 23));

	// Southern dune sea
	const float WDune = 1.f - SS(-340.f, 20.f, V);
	const float Ridge = Ridged(U * 0.0042f + 1.2f, V * 0.0042f + 4.1f, 3, 31);
	const float Waves = 1.8f * FMath::Sin(U * 0.020f + V * 0.011f) + 1.1f * FMath::Sin(V * 0.034f - U * 0.007f);
	H += WDune * (6.f + 10.f * Ridge + Waves + 2.5f * Fbm(U * 0.009f, V * 0.009f, 2, 41));

	// Western red canyon terraces
	const float WWest = (1.f - SS(-480.f, -240.f, U)) * SS(-460.f, -320.f, V) * (1.f - SS(460.f, 600.f, V));
	const float CN = 0.5f + 0.5f * Fbm(U * 0.0034f + 5.5f, V * 0.0034f + 8.2f, 4, 53);
	const float Strata = 4.f * FMath::Sin(CN * 9.f + H * 0.06f);
	H += WWest * (16.f + 20.f * CN + 3.f * Strata + 8.f * Ridged(U * 0.006f, V * 0.006f, 2, 59));

	// Eastern volcanic basin and cinder cone
	const float WEast = SS(240.f, 400.f, U) * SS(-180.f, -60.f, V) * (1.f - SS(620.f, 820.f, V));
	const float ConeD = FVector2D((U - 520.f) / 190.f, (V - 360.f) / 190.f).Size();
	const float Cone = FMath::Exp(-ConeD * ConeD * 2.2f) * 42.f;
	H += WEast * (8.f + 8.f * (0.5f + 0.5f * Fbm(U * 0.0045f + 2.2f, V * 0.0045f + 7.7f, 3, 61)) + Cone);

	// Northern alpine massif
	const float WNorth = SS(230.f, 560.f, V);
	const float RN = Ridged(U * 0.0023f + 4.f, V * 0.0023f + 8.f, 4, 71);
	const float NBase = 24.f + 32.f * (0.5f + 0.5f * Fbm(U * 0.0021f + 7.3f, V * 0.0021f + 2.1f, 4, 73)) + 42.f * RN * RN;
	H += WNorth * NBase;

	// Surrounding mountain wall (Chebyshev boundary) keeps the 2.6 km basin enclosed.
	const float Edge = FMath::Max(FMath::Abs(U), FMath::Abs(V));
	const float BW = SS(1030.f, 1300.f, Edge);
	const float BRidge = Ridged(U * 0.0024f + 10.f, V * 0.0024f + 3.f, 3, 83);
	H += BW * (125.f + 55.f * (0.5f + 0.5f * Fbm(U * 0.002f, V * 0.002f, 3, 89)) + 30.f * BRidge);

	return FMath::Max(H * 100.f, 250.f);
}

float FFuelTerrain::HeightCm(float X, float Y)
{
	FFuelTracks::EnsureInit();
	FTrackStore& S = Store();
	// The Sinai rally map lives far east of Prime Ridge. Its drivable corridor is already graded into the
	// baked Gaea height field (Tools/gaea/compose_sinai_height.py), so HeightCm == SinaiMeshHeightCm here:
	// physics, road ribbon, props and the rendered terrain triangles all sample the same surface (the
	// 2049-vertex coarse triangle mesh that BuildTerrain actually draws, not the finer bilinear field).
	if (IsSinaiX(X))
	{
		return SinaiCoarseGridCmImpl(X, Y);
	}
	float H = RawHeightCm(X, Y);
	float BestD2 = TrackShoulder * TrackShoulder;
	float BestZ = H;
	bool bFound = false;
	for (int32 TI = 1; TI < S.Tracks.Num(); ++TI)
	{
		for (const FVector& P : S.Tracks[TI].Samples)
		{
			const float DX = P.X - X;
			const float DY = P.Y - Y;
			const float D2 = DX * DX + DY * DY;
			if (D2 < BestD2)
			{
				BestD2 = D2;
				BestZ = P.Z;
				bFound = true;
			}
		}
	}
	if (bFound)
	{
		const float W = 1.f - SS(TrackHalfWidth, TrackShoulder, FMath::Sqrt(BestD2));
		H = FMath::Lerp(H, BestZ, W * 0.95f);
	}
	return H;
}

FVector FFuelTerrain::NormalAt(float X, float Y)
{
	const float D = 140.f;
	const float HL = HeightCm(X - D, Y);
	const float HR = HeightCm(X + D, Y);
	const float HD = HeightCm(X, Y - D);
	const float HU = HeightCm(X, Y + D);
	return FVector(-(HR - HL) / (2.f * D), -(HU - HD) / (2.f * D), 1.f).GetSafeNormal();
}

float FFuelTerrain::TrackMaskAt(float X, float Y)
{
	FFuelTracks::EnsureInit();
	FTrackStore& S = Store();
	if (IsSinaiX(X))
	{
		float BestD2 = TrackShoulder * TrackShoulder;
		for (const FVector& P : S.Tracks[0].Samples)
		{
			const float DX = P.X - X;
			const float DY = P.Y - Y;
			BestD2 = FMath::Min(BestD2, DX * DX + DY * DY);
		}
		return 1.f - SS(TrackHalfWidth, TrackShoulder, FMath::Sqrt(BestD2));
	}
	float BestD2 = TrackShoulder * TrackShoulder;
	for (int32 TI = 1; TI < S.Tracks.Num(); ++TI)
	{
		for (const FVector& P : S.Tracks[TI].Samples)
		{
			const float DX = P.X - X;
			const float DY = P.Y - Y;
			BestD2 = FMath::Min(BestD2, DX * DX + DY * DY);
		}
	}
	return 1.f - SS(TrackHalfWidth, TrackShoulder, FMath::Sqrt(BestD2));
}

float FFuelTerrain::SnowAmountAt(float X, float Y)
{
	if (IsSinaiX(X)) return 0.f;
	FFuelTracks::EnsureInit();
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	const float Raw = HeightCm(X, Y) * 0.01f;
	float Snow = SS(470.f, 660.f, V) * SS(1100.f, 3800.f, Raw);
	Snow += SS(6000.f, 9000.f, Raw) * 0.9f;
	Snow += SS(1030.f, 1220.f, FMath::Max(FMath::Abs(U), FMath::Abs(V))) * SS(7500.f, 11000.f, Raw) * 0.8f;
	const float N = 0.5f + 0.5f * Fbm(U * 0.008f + 2.f, V * 0.008f + 8.f, 2, 97);
	Snow *= 0.65f + 0.35f * N;
	return FMath::Clamp(Snow, 0.f, 1.f);
}

EFuelBiome FFuelTerrain::BiomeAt(float X, float Y)
{
	if (IsSinaiX(X))
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		int32 BestK = 0;
		SinaiNearestStageM(G, LX, LY, BestK, D);
		return static_cast<EFuelBiome>(static_cast<uint8>(EFuelBiome::SinaiStart) + FMath::Clamp(BestK, 0, FuelConst::SinaiStageCount - 1));
	}
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	const float HubD = FVector2D(U, V + 20.f).Size();
	const float WWest = (1.f - SS(-480.f, -240.f, U)) * SS(-460.f, -320.f, V) * (1.f - SS(460.f, 600.f, V));
	const float WEast = SS(240.f, 400.f, U) * SS(-180.f, -60.f, V) * (1.f - SS(620.f, 820.f, V));
	if (V > 420.f) return EFuelBiome::Alpine;
	if (WWest > 0.52f) return EFuelBiome::Canyon;
	if (WEast > 0.48f) return EFuelBiome::Basalt;
	if (HubD < 190.f) return EFuelBiome::Hub;
	return EFuelBiome::Dunes;
}

FString FFuelTerrain::BiomeName(EFuelBiome Biome)
{
	// Localised at the source: the HUD stores the returned name in CurrentZone / SurfaceName every tick.
	switch (Biome)
	{
	case EFuelBiome::Hub: return FFuelLoc::T(TEXT("BASE CAMP"));
	case EFuelBiome::Dunes: return FFuelLoc::T(TEXT("EMBER DUNES"));
	case EFuelBiome::Canyon: return FFuelLoc::T(TEXT("RED MESA"));
	case EFuelBiome::Basalt: return FFuelLoc::T(TEXT("BLACK BASIN"));
	case EFuelBiome::Alpine: return FFuelLoc::T(TEXT("CROWN RANGE"));
	case EFuelBiome::SinaiStart: return FFuelLoc::T(TEXT("GULF OF SUEZ HIGHWAY"));
	case EFuelBiome::SinaiDunes: return FFuelLoc::T(TEXT("HIGH DUNES"));
	case EFuelBiome::SinaiCanyon: return FFuelLoc::T(TEXT("ROCK CANYON"));
	case EFuelBiome::SinaiCoast: return FFuelLoc::T(TEXT("RED SEA COAST"));
	case EFuelBiome::SinaiWadi: return FFuelLoc::T(TEXT("DRY RIVERBED"));
	case EFuelBiome::SinaiSalt: return FFuelLoc::T(TEXT("SALT FLAT"));
	case EFuelBiome::SinaiMountain: return FFuelLoc::T(TEXT("MOUNTAIN CLIMB"));
	case EFuelBiome::SinaiMaze: return FFuelLoc::T(TEXT("DUNE MAZE"));
	case EFuelBiome::SinaiGravel: return FFuelLoc::T(TEXT("GRAVEL ATTACK"));
	case EFuelBiome::SinaiCity: return FFuelLoc::T(TEXT("SHARM EL-SHEIKH"));
	default: return FFuelLoc::T(TEXT("WASTELAND"));
	}
}

FLinearColor FFuelTerrain::ColorAt(float X, float Y)
{
	if (IsSinaiX(X))
	{
		const float LX = (X - FuelConst::SinaiOriginXCm) * 0.01f;
		const float LY = Y * 0.01f;
		return SinaiColorM(LX, LY, HeightCm(X, Y) * 0.01f);
	}
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	const float H = HeightCm(X, Y) * 0.01f;
	const float N1 = 0.5f + 0.5f * Fbm(U * 0.007f + 1.3f, V * 0.007f + 4.7f, 3, 101);
	const float N2 = 0.5f + 0.5f * Fbm(U * 0.018f + 6.1f, V * 0.018f + 2.9f, 2, 107);

	const float Edge = FMath::Max(FMath::Abs(U), FMath::Abs(V));
	const float BW = SS(1080.f, 1300.f, Edge);
	const float WWest = (1.f - SS(-480.f, -240.f, U)) * SS(-460.f, -320.f, V) * (1.f - SS(460.f, 600.f, V));
	const float WEast = SS(240.f, 400.f, U) * SS(-180.f, -60.f, V) * (1.f - SS(620.f, 820.f, V));
	const float WNorth = SS(240.f, 560.f, V);
	const float HubD = FVector2D(U, V + 20.f).Size();
	const float WHub = (1.f - SS(140.f, 300.f, HubD)) * (1.f - WWest) * (1.f - WEast) * (1.f - WNorth);

	// Saturated linear-space palette; vertex color feeds the terrain material directly.
	FLinearColor Col(0.50f + 0.12f * N1, 0.235f + 0.065f * N1, 0.085f + 0.025f * N2, 1.f);

	const FLinearColor Scrub(0.17f + 0.07f * N2, 0.16f + 0.05f * N1, 0.075f + 0.03f * N2, 1.f);
	Col = FMath::Lerp(Col, Scrub, WHub * 0.88f);

	// Red mesa: horizontal strata caught in the vertex colors.
	const float Band = 0.80f + 0.20f * FMath::Sin(H * 0.21f + N1 * 5.f);
	const FLinearColor Mesa((0.44f + 0.10f * N1) * Band, (0.115f + 0.035f * N2) * Band, (0.04f + 0.015f * N1) * Band, 1.f);
	Col = FMath::Lerp(Col, Mesa, FMath::Clamp(WWest * 0.96f, 0.f, 1.f));

	// Black basin: basalt with rusty ash veins.
	const float Vein = FMath::Pow(FMath::Abs(FMath::Sin(U * 0.027f + V * 0.019f + N1 * 4.5f)), 6.f);
	const FLinearColor Basalt(0.045f + 0.05f * N2 + 0.20f * Vein, 0.05f + 0.05f * N1 + 0.035f * Vein, 0.062f + 0.06f * N1, 1.f);
	Col = FMath::Lerp(Col, Basalt, FMath::Clamp(WEast * 0.95f, 0.f, 1.f));

	// Alpine rock
	const FLinearColor AlpineRock(0.075f + 0.055f * N1, 0.085f + 0.06f * N1, 0.105f + 0.075f * N2, 1.f);
	Col = FMath::Lerp(Col, AlpineRock, FMath::Clamp(WNorth * 0.94f, 0.f, 1.f));

	// Snow cap
	const float Snow = SnowAmountAt(X, Y);
	const FLinearColor SnowCol(0.78f + 0.10f * N2, 0.84f + 0.09f * N2, 0.94f + 0.04f * N1, 1.f);
	Col = FMath::Lerp(Col, SnowCol, Snow);

	// Outer mountain wall
	const FLinearColor BorderCol(0.055f + 0.035f * N1, 0.06f + 0.035f * N1, 0.075f + 0.045f * N1, 1.f);
	Col = FMath::Lerp(Col, BorderCol, BW * 0.86f);

	// Packed dirt shoulder surrounding the carved racing line.
	const float TM = TrackMaskAt(X, Y);
	Col = FMath::Lerp(Col, FLinearColor(0.235f, 0.175f, 0.105f, 1.f), TM * 0.55f);

	return FLinearColor(FMath::Clamp(Col.R, 0.f, 1.f), FMath::Clamp(Col.G, 0.f, 1.f), FMath::Clamp(Col.B, 0.f, 1.f), 1.f);
}

float FFuelTerrain::GripAt(float X, float Y)
{
	if (IsSinaiX(X)) return SinaiGripM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f);
	const float U = X * 0.01f;
	const float V = Y * 0.01f;
	float G = 1.0f;
	const float TM = TrackMaskAt(X, Y);
	G += TM * 0.08f;
	const float Raw = HeightCm(X, Y) * 0.01f;
	const float Snow = SnowAmountAt(X, Y);
	G = FMath::Lerp(G, 0.78f, Snow * 0.9f);
	if (Raw < 2200.f && V < -160.f)
	{
		// Loose dune sand bleeds a little grip.
		const float Dune = 1.f - SS(-340.f, -180.f, V);
		G = FMath::Lerp(G, 0.93f, Dune * 0.55f * (1.f - TM));
	}
	return G;
}

float FFuelTerrain::WaterLevelCm()
{
	return -2000.f;
}

bool FFuelTerrain::IsSinaiX(float X) { return X > FuelConst::SinaiThresholdXCm; }

FVector FFuelTerrain::SinaiLocalToWorldCm(float LX, float LY, float ZCm)
{
	return FVector(FuelConst::SinaiOriginXCm + LX * 100.f, LY * 100.f, ZCm);
}

FVector2D FFuelTerrain::SinaiWorldToLocalM(const FVector& WorldCm)
{
	return FVector2D((WorldCm.X - FuelConst::SinaiOriginXCm) * 0.01f, WorldCm.Y * 0.01f);
}

float FFuelTerrain::SinaiRawHeightCm(float X, float Y)
{
	return SinaiGridCmImpl(X, Y);
}

FLinearColor FFuelTerrain::SinaiColorAt(float X, float Y)
{
	return SinaiColorM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f, HeightCm(X, Y) * 0.01f);
}

float FFuelTerrain::SinaiGripAt(float X, float Y)
{
	return SinaiGripM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f);
}

float FFuelTerrain::SinaiTrackMaskAt(float X, float Y)
{
	return SinaiMaskM((X - FuelConst::SinaiOriginXCm) * 0.01f, Y * 0.01f);
}
