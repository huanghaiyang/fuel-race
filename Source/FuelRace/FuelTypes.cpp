#include "FuelTypes.h"

namespace
{
	float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	uint32 HashInt(uint32 X, uint32 Y, uint32 Seed)
	{
		uint32 H = X * 374761393u + Y * 668265263u + Seed * 2147483647u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	float Hash01(int32 X, int32 Y, int32 Seed)
	{
		const uint32 H = HashInt(static_cast<uint32>(X + 32768), static_cast<uint32>(Y + 32768), static_cast<uint32>(Seed + 4096));
		return static_cast<float>(H & 0xFFFFFFu) / 16777215.f;
	}

	float ValueNoise(float X, float Y, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = X - IX;
		const float FY = Y - IY;
		const float UX = FX * FX * (3.f - 2.f * FX);
		const float UY = FY * FY * (3.f - 2.f * FY);
		const float A = Hash01(IX, IY, Seed);
		const float B = Hash01(IX + 1, IY, Seed);
		const float C = Hash01(IX, IY + 1, Seed);
		const float D = Hash01(IX + 1, IY + 1, Seed);
		return FMath::Lerp(FMath::Lerp(A, B, UX), FMath::Lerp(C, D, UX), UY);
	}

	// Returns [-1, 1]
	float Fbm(float X, float Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Amp = 0.5f;
		float Norm = 0.f;
		float Freq = 1.f;
		for (int32 I = 0; I < Octaves; ++I)
		{
			Sum += Amp * (ValueNoise(X * Freq, Y * Freq, Seed + I * 37) * 2.f - 1.f);
			Norm += Amp;
			Amp *= 0.5f;
			Freq *= 2.03f;
		}
		return Norm > 0.f ? Sum / Norm : 0.f;
	}

	// Returns [0, 1], sharp ridges near 1
	float Ridged(float X, float Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Amp = 0.5f;
		float Norm = 0.f;
		float Freq = 1.f;
		for (int32 I = 0; I < Octaves; ++I)
		{
			const float N = 1.f - FMath::Abs(ValueNoise(X * Freq, Y * Freq, Seed + I * 53) * 2.f - 1.f);
			Sum += Amp * N * N;
			Norm += Amp;
			Amp *= 0.5f;
			Freq *= 2.07f;
		}
		return Norm > 0.f ? Sum / Norm : 0.f;
	}

	FVector2D CatmullRom(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2, const FVector2D& P3, float T)
	{
		const float T2 = T * T;
		const float T3 = T2 * T;
		return 0.5f * ((2.f * P1) + (-P0 + P2) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T2 + (-P0 + 3.f * P1 - 3.f * P2 + P3) * T3);
	}

	constexpr float TrackHalfWidth = 900.f;
	constexpr float TrackShoulder = 1950.f;

	struct FTrackStore
	{
		bool bReady = false;
		TArray<FTrackData> Tracks;
	};

	FTrackStore& Store()
	{
		static FTrackStore S;
		return S;
	}

	TArray<FFuelEventDef> BuildEvents()
	{
		TArray<FFuelEventDef> E;

		FFuelEventDef Canyon;
		Canyon.Name = TEXT("CANYON RUSH");
		Canyon.Subtitle = TEXT("SOUTHERN DUNES  //  RED MESA");
		Canyon.Description = TEXT("A high-speed blast through sun-baked dunes and terraced sandstone. Keep your momentum through the canyon switchbacks.");
		Canyon.Weather = EFuelWeather::Clear;
		Canyon.WeatherName = TEXT("GOLDEN HOUR");
		Canyon.Laps = 1;
		Canyon.ParGold = 104.f;
		Canyon.ParSilver = 120.f;
		Canyon.ParBronze = 140.f;
		Canyon.RewardGold = 3000.f;
		Canyon.Accent = FLinearColor(1.f, 0.32f, 0.04f);
		Canyon.ControlMeters = {
			{0, -20}, {140, -130}, {350, -250}, {330, -470}, {110, -560},
			{-170, -510}, {-430, -330}, {-560, -90}, {-440, 130}, {-180, 120}, {-60, 30}
		};
		E.Add(Canyon);

		FFuelEventDef Storm;
		Storm.Name = TEXT("STORM CHASE");
		Storm.Subtitle = TEXT("BLACK BASIN  //  2 LAP CIRCUIT");
		Storm.Description = TEXT("Thunderheads swallow the volcanic basin. Two laps of wet, fast, punishing switchbacks lit by lightning.");
		Storm.Weather = EFuelWeather::Thunder;
		Storm.WeatherName = TEXT("SUPERCELL");
		Storm.Laps = 2;
		Storm.ParGold = 128.f;
		Storm.ParSilver = 148.f;
		Storm.ParBronze = 174.f;
		Storm.RewardGold = 4200.f;
		Storm.Accent = FLinearColor(0.12f, 0.55f, 1.f);
		Storm.ControlMeters = {
			{0, -20}, {150, 60}, {310, 120}, {500, 230}, {560, 430},
			{350, 560}, {90, 520}, {-100, 380}, {-180, 200}, {-100, 70}
		};
		E.Add(Storm);

		FFuelEventDef Whiteout;
		Whiteout.Name = TEXT("WHITEOUT");
		Whiteout.Subtitle = TEXT("ALPINE PASS  //  BLIZZARD");
		Whiteout.Description = TEXT("Climb into the frozen Crown Range. Zero visibility, ice-cold grip and a long ridge road above the clouds.");
		Whiteout.Weather = EFuelWeather::Blizzard;
		Whiteout.WeatherName = TEXT("WHITEOUT");
		Whiteout.Laps = 1;
		Whiteout.ParGold = 152.f;
		Whiteout.ParSilver = 176.f;
		Whiteout.ParBronze = 205.f;
		Whiteout.RewardGold = 5600.f;
		Whiteout.Accent = FLinearColor(0.55f, 0.82f, 1.f);
		Whiteout.ControlMeters = {
			{0, -20}, {-70, 130}, {-230, 260}, {-280, 470}, {-90, 590},
			{160, 640}, {280, 820}, {60, 950}, {-190, 900}, {-380, 700},
			{-400, 500}, {-260, 350}, {-110, 190}
		};
		E.Add(Whiteout);

		return E;
	}

	TArray<FVehicleSpec> BuildVehicles()
	{
		TArray<FVehicleSpec> V;

		FVehicleSpec Dune;
		Dune.Name = TEXT("DUNE REAPER");
		Dune.ClassLabel = TEXT("BAJA TROPHY TRUCK");
		Dune.Tagline = TEXT("Long-travel suspension. V8 muscle. Born for the dunes.");
		Dune.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_DuneReaper.SM_DuneReaper");
		Dune.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Dune.SM_Wheel_Dune");
		Dune.Mass = 1450.f; Dune.EngineAccel = 11.3f; Dune.BoostAccel = 7.4f; Dune.TopSpeed = 57.f;
		Dune.Handling = 1.0f; Dune.Grip = 1.04f; Dune.SpringK = 47000.f; Dune.SpringC = 5000.f;
		Dune.RestLength = 0.43f; Dune.WheelRadius = 0.46f; Dune.FrontAxle = 1.55f; Dune.RearAxle = -1.50f; Dune.TrackHalf = 0.92f;
		Dune.BoostCapacity = 100.f; Dune.RollInertia = 1900.f; Dune.PitchInertia = 3200.f; Dune.YawInertia = 2400.f;
		Dune.StatAccel = TEXT("8.8"); Dune.StatSpeed = TEXT("205"); Dune.StatGrip = TEXT("8.6"); Dune.StatHandling = TEXT("8.4");
		Dune.Colors = { FLinearColor(1.0f, 0.19f, 0.018f), FLinearColor(0.015f, 0.48f, 0.72f), FLinearColor(0.42f, 0.86f, 0.045f), FLinearColor(0.76f, 0.79f, 0.84f) };
		Dune.ColorNames = { TEXT("SOLAR ORANGE"), TEXT("ION CYAN"), TEXT("ACID LIME"), TEXT("GHOST WHITE") };
		V.Add(Dune);

		FVehicleSpec Ridge;
		Ridge.Name = TEXT("RIDGE BREAKER");
		Ridge.ClassLabel = TEXT("RALLY RAID 4X4");
		Ridge.Tagline = TEXT("Twin-turbo power, iron-clad stability, unstoppable pace.");
		Ridge.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_RidgeBreaker.SM_RidgeBreaker");
		Ridge.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Ridge.SM_Wheel_Ridge");
		Ridge.Mass = 1750.f; Ridge.EngineAccel = 10.2f; Ridge.BoostAccel = 6.8f; Ridge.TopSpeed = 59.5f;
		Ridge.Handling = 0.88f; Ridge.Grip = 1.12f; Ridge.SpringK = 56000.f; Ridge.SpringC = 5800.f;
		Ridge.RestLength = 0.47f; Ridge.WheelRadius = 0.50f; Ridge.FrontAxle = 1.62f; Ridge.RearAxle = -1.58f; Ridge.TrackHalf = 0.98f;
		Ridge.BoostCapacity = 110.f; Ridge.RollInertia = 2500.f; Ridge.PitchInertia = 3900.f; Ridge.YawInertia = 2900.f;
		Ridge.StatAccel = TEXT("7.9"); Ridge.StatSpeed = TEXT("214"); Ridge.StatGrip = TEXT("9.3"); Ridge.StatHandling = TEXT("7.7");
		Ridge.Colors = { FLinearColor(0.55f, 0.025f, 0.018f), FLinearColor(0.02f, 0.13f, 0.62f), FLinearColor(0.045f, 0.05f, 0.06f), FLinearColor(0.62f, 0.37f, 0.14f) };
		Ridge.ColorNames = { TEXT("HEMATITE RED"), TEXT("COBALT STRIKE"), TEXT("OBSIDIAN"), TEXT("SANDSTORM") };
		V.Add(Ridge);

		FVehicleSpec Viper;
		Viper.Name = TEXT("SAND VIPER");
		Viper.ClassLabel = TEXT("MID-ENGINE DUNE BUGGY");
		Viper.Tagline = TEXT("Featherweight frame, razor turn-in, brutal boost surge.");
		Viper.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_SandViper.SM_SandViper");
		Viper.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Viper.SM_Wheel_Viper");
		Viper.Mass = 1050.f; Viper.EngineAccel = 12.8f; Viper.BoostAccel = 8.5f; Viper.TopSpeed = 55.f;
		Viper.Handling = 1.14f; Viper.Grip = 0.98f; Viper.SpringK = 37000.f; Viper.SpringC = 4000.f;
		Viper.RestLength = 0.40f; Viper.WheelRadius = 0.44f; Viper.FrontAxle = 1.35f; Viper.RearAxle = -1.30f; Viper.TrackHalf = 0.86f;
		Viper.BoostCapacity = 88.f; Viper.RollInertia = 1300.f; Viper.PitchInertia = 2100.f; Viper.YawInertia = 1600.f;
		Viper.StatAccel = TEXT("9.6"); Viper.StatSpeed = TEXT("198"); Viper.StatGrip = TEXT("8.2"); Viper.StatHandling = TEXT("9.5");
		Viper.Colors = { FLinearColor(0.95f, 0.62f, 0.015f), FLinearColor(0.66f, 0.035f, 0.36f), FLinearColor(0.025f, 0.46f, 0.34f), FLinearColor(0.72f, 0.75f, 0.80f) };
		Viper.ColorNames = { TEXT("SIGNAL YELLOW"), TEXT("PLASMA MAGENTA"), TEXT("TOXIC TEAL"), TEXT("WHITEOUT") };
		V.Add(Viper);

		return V;
	}
}

float FFuelTerrain::RawHeightCm(float X, float Y)
{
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
	float H = RawHeightCm(X, Y);
	FTrackStore& S = Store();
	float BestD2 = TrackShoulder * TrackShoulder;
	float BestZ = H;
	bool bFound = false;
	for (const FTrackData& T : S.Tracks)
	{
		for (const FVector& P : T.Samples)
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
	float BestD2 = TrackShoulder * TrackShoulder;
	for (const FTrackData& T : S.Tracks)
	{
		for (const FVector& P : T.Samples)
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
	switch (Biome)
	{
	case EFuelBiome::Hub: return TEXT("BASE CAMP");
	case EFuelBiome::Dunes: return TEXT("EMBER DUNES");
	case EFuelBiome::Canyon: return TEXT("RED MESA");
	case EFuelBiome::Basalt: return TEXT("BLACK BASIN");
	case EFuelBiome::Alpine: return TEXT("CROWN RANGE");
	default: return TEXT("WASTELAND");
	}
}

FLinearColor FFuelTerrain::ColorAt(float X, float Y)
{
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

namespace FFuelTracks
{
	void EnsureInit()
	{
		FTrackStore& S = Store();
		if (S.bReady) return;

		const TArray<FFuelEventDef>& Events = FFuelEvents::All();
		S.Tracks.SetNum(Events.Num());

		for (int32 EIdx = 0; EIdx < Events.Num(); ++EIdx)
		{
			const TArray<FVector2D>& C = Events[EIdx].ControlMeters;
			const int32 N = C.Num();
			const int32 Steps = 16;
			FTrackData& T = S.Tracks[EIdx];
			T.ControlToSample.SetNum(N);
			const int32 Total = N * Steps;
			TArray<FVector2D> Pts;
			Pts.Reserve(Total);
			TArray<float> RawZ;
			RawZ.Reserve(Total);

			for (int32 I = 0; I < N; ++I)
			{
				T.ControlToSample[I] = I * Steps;
				const FVector2D& P0 = C[(I - 1 + N) % N];
				const FVector2D& P1 = C[I];
				const FVector2D& P2 = C[(I + 1) % N];
				const FVector2D& P3 = C[(I + 2) % N];
				for (int32 K = 0; K < Steps; ++K)
				{
					const float Tt = static_cast<float>(K) / static_cast<float>(Steps);
					const FVector2D P = CatmullRom(P0, P1, P2, P3, Tt) * 100.f;
					Pts.Add(P);
					RawZ.Add(FFuelTerrain::RawHeightCm(P.X, P.Y));
				}
			}

			// Double moving-average smoothing gives each route a constant, drivable grade.
			TArray<float> Z = RawZ;
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				TArray<float> Next = Z;
				const int32 Win = 5;
				for (int32 I = 0; I < Total; ++I)
				{
					float Sum = 0.f;
					for (int32 J = -Win; J <= Win; ++J)
					{
						Sum += Z[(I + J + Total) % Total];
					}
					Next[I] = Sum / static_cast<float>(Win * 2 + 1);
				}
				Z = Next;
			}

			T.Samples.Reserve(Total);
			float DistM = 0.f;
			T.SampleDistances.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				T.Samples.Add(FVector(Pts[I].X, Pts[I].Y, Z[I]));
				T.SampleDistances.Add(DistM);
				const int32 Next = (I + 1) % Total;
				DistM += FVector2D::Distance(Pts[I], Pts[Next]) * 0.01f;
			}
			T.LengthMeters = DistM;
			T.SampleDirs.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				const FVector& A = T.Samples[(I - 1 + Total) % Total];
				const FVector& B = T.Samples[(I + 1) % Total];
				T.SampleDirs.Add(FVector(B.X - A.X, B.Y - A.Y, 0.f).GetSafeNormal());
			}
		}

		S.bReady = true;
	}

	const FTrackData& Get(int32 EventIdx)
	{
		EnsureInit();
		return Store().Tracks[FMath::Clamp(EventIdx, 0, Store().Tracks.Num() - 1)];
	}

	int32 NearestSampleIndex(int32 EventIdx, const FVector& Pos)
	{
		const FTrackData& T = Get(EventIdx);
		// Coarse-to-fine scan around the start hub: a linear scan over ~200 samples is still trivial.
		float Best = TNumericLimits<float>::Max();
		int32 BestIdx = 0;
		for (int32 I = 0; I < T.Samples.Num(); ++I)
		{
			const float DX = T.Samples[I].X - Pos.X;
			const float DY = T.Samples[I].Y - Pos.Y;
			const float D2 = DX * DX + DY * DY;
			if (D2 < Best)
			{
				Best = D2;
				BestIdx = I;
			}
		}
		return BestIdx;
	}

	FVector ControlPosCm(int32 EventIdx, int32 ControlIdx)
	{
		EnsureInit();
		const TArray<FVector2D>& C = FFuelEvents::Get(EventIdx).ControlMeters;
		const int32 N = C.Num();
		const int32 I = ((ControlIdx % N) + N) % N;
		const FVector2D P = C[I] * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}

	FVector ControlDir(int32 EventIdx, int32 ControlIdx)
	{
		const FVector P = ControlPosCm(EventIdx, ControlIdx);
		const FVector Q = RoutePointCm(EventIdx, ControlIdx, 0.08f);
		FVector D(Q.X - P.X, Q.Y - P.Y, 0.f);
		if (!D.Normalize()) return FVector::ForwardVector;
		return D;
	}

	FVector RoutePointCm(int32 EventIdx, int32 ControlIdx, float Fraction)
	{
		const TArray<FVector2D>& C = FFuelEvents::Get(EventIdx).ControlMeters;
		const int32 N = C.Num();
		const int32 I = ((ControlIdx % N) + N) % N;
		const FVector2D P0 = C[(I - 1 + N) % N];
		const FVector2D P1 = C[I];
		const FVector2D P2 = C[(I + 1) % N];
		const FVector2D P3 = C[(I + 2) % N];
		const FVector2D P = CatmullRom(P0, P1, P2, P3, FMath::Clamp(Fraction, 0.f, 1.f)) * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}
}

namespace FFuelEvents
{
	const TArray<FFuelEventDef>& All()
	{
		static const TArray<FFuelEventDef> E = BuildEvents();
		return E;
	}

	const FFuelEventDef& Get(int32 Index)
	{
		return All()[FMath::Clamp(Index, 0, All().Num() - 1)];
	}

	int32 Count()
	{
		return All().Num();
	}
}

namespace FFuelVehicles
{
	const TArray<FVehicleSpec>& All()
	{
		static const TArray<FVehicleSpec> V = BuildVehicles();
		return V;
	}

	const FVehicleSpec& Get(int32 Index)
	{
		return All()[FMath::Clamp(Index, 0, All().Num() - 1)];
	}

	int32 Count()
	{
		return All().Num();
	}
}

namespace FFuelText
{
	FString WeatherName(EFuelWeather Weather)
	{
		switch (Weather)
		{
		case EFuelWeather::Clear: return TEXT("CLEAR SKIES");
		case EFuelWeather::Sandstorm: return TEXT("SANDSTORM");
		case EFuelWeather::Thunder: return TEXT("THUNDERSTORM");
		case EFuelWeather::Blizzard: return TEXT("BLIZZARD");
		default: return TEXT("UNKNOWN");
		}
	}

	FString FormatTime(float Seconds)
	{
		if (Seconds < 0.f || Seconds > 5999.f) return TEXT("--:--.---");
		const int32 Mins = FMath::FloorToInt(Seconds / 60.f);
		const float Rem = Seconds - Mins * 60.f;
		const int32 Secs = FMath::FloorToInt(Rem);
		const int32 Millis = FMath::FloorToInt((Rem - Secs) * 1000.f);
		return FString::Printf(TEXT("%02d:%02d.%03d"), Mins, Secs, Millis);
	}
}