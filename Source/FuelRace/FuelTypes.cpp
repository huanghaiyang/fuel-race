#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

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

		// Event 0: Sinai desert rally raid, 10 point-to-point stages from the Gulf of Suez to Sharm El-Sheikh.
		// Local layout metres (HALF=2000 around the origin) are offset onto the world X axis by 3800 m.
		FFuelEventDef Sinai;
		Sinai.Name = TEXT("SINAI RALLY RAID");
		Sinai.Subtitle = TEXT("GULF OF SUEZ  //  SHARM EL-SHEIKH  //  10 STAGES");
		Sinai.Description = TEXT("Point-to-point desert raid across the Sinai: Gulf of Suez highway start, high dunes, red rock canyon, Red Sea coast, dry riverbed, salt flats, mountain climb, dune maze, gravel attack and the Sharm El-Sheikh finish.");
		Sinai.Weather = EFuelWeather::Clear;
		Sinai.WeatherName = TEXT("GOLDEN HOUR");
		Sinai.Laps = 1;
		Sinai.bOpen = true;
		Sinai.GateRadiusCm = 3600.f;
		// 40 km x 40 km layout (local lx,ly in [-20000,20000] m) shared with Tools/sinai_events.py:
		// NW coast -> north erg -> east mountains -> salt basin -> south dune maze -> SE Sharm finish.
		Sinai.ParGold = 1500.f;
		Sinai.ParSilver = 1650.f;
		Sinai.ParBronze = 1820.f;
		Sinai.RewardGold = 5200.f;
		Sinai.Accent = FLinearColor(1.f, 0.42f, 0.07f);
		const float OX = FuelConst::SinaiOriginXCm * 0.01f; // 22000 m
		Sinai.ControlMeters = {
			// SS1  Gulf coast start (NW)
			{OX + -1500.f, 17000.f}, {OX + -500.f, 16500.f}, {OX + 500.f, 16200.f}, {OX + 1400.f, 15800.f},
			// SS2  Northern erg dunes
			{OX + 2300.f, 15300.f}, {OX + 3800.f, 14600.f}, {OX + 7000.f, 13700.f}, {OX + 8000.f, 12600.f},
			// SS3  Canyon gate
			{OX + 9200.f, 11500.f}, {OX + 10400.f, 10700.f}, {OX + 11600.f, 9900.f}, {OX + 12600.f, 8600.f}, {OX + 13400.f, 7500.f},
			// SS4  Eastern wadi
			{OX + 14200.f, 6600.f}, {OX + 15000.f, 5600.f}, {OX + 15800.f, 4600.f}, {OX + 16600.f, 3900.f}, {OX + 17200.f, 3000.f},
			// SS5  Plateau gravel
			{OX + 17000.f, 2300.f}, {OX + 16600.f, 1500.f}, {OX + 17100.f, 700.f}, {OX + 16400.f, 200.f},
			// SS6  Salt basin
			{OX + 16000.f, -700.f}, {OX + 15200.f, -1300.f}, {OX + 14400.f, -2400.f}, {OX + 13400.f, -3300.f},
			// SS7  Mountain pass
			{OX + 13000.f, -4100.f}, {OX + 13000.f, -5900.f}, {OX + 13500.f, -6800.f}, {OX + 12500.f, -7400.f},
			// SS8  South dune maze
			{OX + 12700.f, -8400.f}, {OX + 13400.f, -9200.f}, {OX + 15100.f, -11100.f}, {OX + 15900.f, -12000.f},
			// SS9  Gravel attack
			{OX + 17000.f, -13000.f}, {OX + 17900.f, -14600.f}, {OX + 18350.f, -16800.f}
		};
		Sinai.GateControls = { 3, 6, 9, 13, 17, 21, 25, 29, 33, 36 };
		Sinai.StageNames = {
			TEXT("SS1 · GULF COAST START"),
			TEXT("SS2 · NORTHERN ERG"),
			TEXT("SS3 · CANYON GATE"),
			TEXT("SS4 · EASTERN WADI"),
			TEXT("SS5 · PLATEAU GRAVEL"),
			TEXT("SS6 · SALT BASIN"),
			TEXT("SS7 · MOUNTAIN PASS"),
			TEXT("SS8 · SOUTH DUNE MAZE"),
			TEXT("SS9 · GRAVEL ATTACK"),
			TEXT("SS10 · SHARM EL-SHEIKH FINISH")
		};
		E.Add(Sinai);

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

		// ---------------------------------------------------------------------------------------------
		// Sinai multi-event family: same 40 km x 40 km map, independent point-to-point routes.
		// Coordinates mirror Tools/sinai_events.py (local metres + OX); each event has its own gates,
		// stage names, par times, start/finish and corridor grading baked into SinaiHeight.bin.
		// ---------------------------------------------------------------------------------------------
		FFuelEventDef Endurance;
		Endurance.Name = TEXT("SINAI ENDURANCE");
		Endurance.Subtitle = TEXT("SHARM EL-SHEIKH  //  GULF COAST  //  10 STAGES");
		Endurance.Description = TEXT("Reverse crossing of the Sinai: launch from Sharm in the south-east, climb the eastern mountain spine, cross the salt basin and northern erg, finish on the Gulf coast.");
		Endurance.Weather = EFuelWeather::Clear;
		Endurance.WeatherName = TEXT("DAWN CONVOY");
		Endurance.Laps = 1;
		Endurance.bOpen = true;
		Endurance.GateRadiusCm = 3600.f;
		Endurance.ParGold = 1360.f;
		Endurance.ParSilver = 1500.f;
		Endurance.ParBronze = 1660.f;
		Endurance.RewardGold = 4800.f;
		Endurance.Accent = FLinearColor(0.15f, 0.62f, 0.85f);
		Endurance.ControlMeters = {
			{OX + 17600.f, -18200.f}, {OX + 16800.f, -17000.f}, {OX + 17500.f, -15800.f}, {OX + 17000.f, -14400.f},
			{OX + 16600.f, -13200.f}, {OX + 15800.f, -12000.f}, {OX + 15100.f, -11200.f}, {OX + 14600.f, -10200.f},
			{OX + 14100.f, -9200.f}, {OX + 13400.f, -8300.f}, {OX + 13900.f, -7100.f}, {OX + 13200.f, -6100.f},
			{OX + 12800.f, -5300.f}, {OX + 12100.f, -4500.f}, {OX + 12600.f, -3300.f}, {OX + 13400.f, -2600.f},
			{OX + 14200.f, -1800.f}, {OX + 15000.f, -1000.f}, {OX + 15600.f, -100.f}, {OX + 16000.f, 800.f},
			{OX + 15800.f, 1600.f}, {OX + 15000.f, 2400.f}, {OX + 14200.f, 3000.f}, {OX + 13800.f, 4000.f},
			{OX + 14100.f, 5000.f}, {OX + 14700.f, 6000.f}, {OX + 14500.f, 7200.f}, {OX + 13800.f, 8000.f},
			{OX + 13200.f, 8800.f}, {OX + 12200.f, 9400.f}, {OX + 11600.f, 10400.f}, {OX + 10600.f, 10800.f},
			{OX + 9800.f, 11600.f}, {OX + 8800.f, 12200.f}, {OX + 8000.f, 13000.f}, {OX + 7000.f, 13600.f},
			{OX + 5600.f, 14200.f}, {OX + 3200.f, 15400.f}
		};
		Endurance.GateControls = { 3, 7, 11, 15, 19, 23, 27, 31, 35, 39 };
		Endurance.StageNames = {
			TEXT("SS1 · SHARM REVERSE LAUNCH"),
			TEXT("SS2 · COASTAL WADI"),
			TEXT("SS3 · DUNE CLIMB"),
			TEXT("SS4 · MOUNTAIN SPINE"),
			TEXT("SS5 · SALT CROSSING"),
			TEXT("SS6 · PLATEAU RUN"),
			TEXT("SS7 · CANYON DESCENT"),
			TEXT("SS8 · NORTHERN ERG"),
			TEXT("SS9 · COASTAL PLAIN"),
			TEXT("SS10 · GULF COAST FINISH")
		};
		E.Add(Endurance);

		FFuelEventDef Sprint;
		Sprint.Name = TEXT("SINAI SPRINT CUP");
		Sprint.Subtitle = TEXT("SHARM  //  SALT BASIN  //  4 STAGES");
		Sprint.Description = TEXT("Short, sharp desert sprint: four flat-out stages from the Sharm hinterland through the southern dunes and mountain cut to the salt flats.");
		Sprint.Weather = EFuelWeather::Clear;
		Sprint.WeatherName = TEXT("MIDDAY HEAT");
		Sprint.Laps = 1;
		Sprint.bOpen = true;
		Sprint.GateRadiusCm = 3600.f;
		Sprint.ParGold = 620.f;
		Sprint.ParSilver = 690.f;
		Sprint.ParBronze = 770.f;
		Sprint.RewardGold = 3200.f;
		Sprint.Accent = FLinearColor(0.95f, 0.78f, 0.12f);
		Sprint.ControlMeters = {
			{OX + 17600.f, -17600.f}, {OX + 17000.f, -16200.f}, {OX + 17600.f, -14800.f}, {OX + 17100.f, -13500.f},
			{OX + 16500.f, -12300.f}, {OX + 15800.f, -11300.f}, {OX + 15000.f, -10400.f}, {OX + 14400.f, -9200.f},
			{OX + 13600.f, -8000.f}, {OX + 14200.f, -6800.f}, {OX + 13400.f, -5600.f}, {OX + 12800.f, -4400.f},
			{OX + 13600.f, -3200.f}, {OX + 14600.f, -2200.f}, {OX + 15400.f, -1200.f}, {OX + 16200.f, -200.f}
		};
		Sprint.GateControls = { 3, 7, 11, 15 };
		Sprint.StageNames = {
			TEXT("SS1 · SHARM SPRINT"),
			TEXT("SS2 · DUNE SLALOM"),
			TEXT("SS3 · MOUNTAIN CUT"),
			TEXT("SS4 · SALT FLAT SPRINT")
		};
		E.Add(Sprint);

		FFuelEventDef Khamsin;
		Khamsin.Name = TEXT("KHAMSIN RUSH");
		Khamsin.Subtitle = TEXT("NORTH RIM  //  SOUTH DUNES  //  8 STAGES");
		Khamsin.Description = TEXT("Sandstorm raid along the northern rim and eastern mountains into the southern dune maze. Low visibility, drifting sand and a different route every stage.");
		Khamsin.Weather = EFuelWeather::Sandstorm;
		Khamsin.WeatherName = TEXT("KHAMSIN");
		Khamsin.Laps = 1;
		Khamsin.bOpen = true;
		Khamsin.GateRadiusCm = 3600.f;
		Khamsin.ParGold = 1180.f;
		Khamsin.ParSilver = 1300.f;
		Khamsin.ParBronze = 1450.f;
		Khamsin.RewardGold = 4500.f;
		Khamsin.Accent = FLinearColor(0.85f, 0.48f, 0.20f);
		Khamsin.ControlMeters = {
			{OX + -2000.f, 16800.f}, {OX + -800.f, 16000.f}, {OX + 600.f, 16200.f}, {OX + 1800.f, 15600.f},
			{OX + 2800.f, 14800.f}, {OX + 4000.f, 14200.f}, {OX + 5200.f, 14800.f}, {OX + 6400.f, 14000.f},
			{OX + 7200.f, 13000.f}, {OX + 7800.f, 11800.f}, {OX + 9000.f, 11400.f}, {OX + 9800.f, 10400.f},
			{OX + 10400.f, 9600.f}, {OX + 11400.f, 9200.f}, {OX + 12200.f, 8400.f}, {OX + 12600.f, 7400.f},
			{OX + 13000.f, 6600.f}, {OX + 14000.f, 6400.f}, {OX + 14400.f, 5400.f}, {OX + 15200.f, 4800.f},
			{OX + 15800.f, 4000.f}, {OX + 16800.f, 3400.f}, {OX + 17200.f, 2200.f}, {OX + 16600.f, 1200.f},
			{OX + 16800.f, 200.f}, {OX + 16200.f, -800.f}, {OX + 15200.f, -1400.f}, {OX + 14600.f, -2400.f},
			{OX + 13800.f, -3000.f}, {OX + 13200.f, -4000.f}, {OX + 13800.f, -5200.f}, {OX + 13000.f, -6200.f}, {OX + 12400.f, -7200.f}
		};
		Khamsin.GateControls = { 3, 7, 11, 15, 19, 23, 27, 32 };
		Khamsin.StageNames = {
			TEXT("SS1 · KHAMSIN COAST"),
			TEXT("SS2 · NORTH RIM"),
			TEXT("SS3 · CANYON GATE"),
			TEXT("SS4 · EASTERN WADI"),
			TEXT("SS5 · SALT RUN"),
			TEXT("SS6 · PASS CROSSING"),
			TEXT("SS7 · RED SLOPE"),
			TEXT("SS8 · DUNE MAZE FINISH")
		};
		E.Add(Khamsin);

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
		Ridge.ColorNames = { TEXT("HEMATITE RED"), TEXT("COBALT STRIKE"), TEXT("OBSIDIAN"), TEXT("SANDSTORM YELLOW") };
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
		Viper.ColorNames = { TEXT("SIGNAL YELLOW"), TEXT("PLASMA MAGENTA"), TEXT("TOXIC TEAL"), TEXT("WHITEOUT WHITE") };
		V.Add(Viper);

		return V;
	}

	// ============================================================================================
	// Sinai desert rally geometry helpers. Everything is expressed in local metres (lx, ly) where
	// world cm = (SinaiOriginXCm + lx*100, ly*100). The coastline is the line lx + ly = 0 with the
	// Red Sea to the south-west and land to the north-east.
	// ============================================================================================

	struct FSinaiStageGeom
	{
		int32 FirstSeg = 0;
		int32 EndSeg = 0;       // exclusive, indexes into the route segments
		float HalfWidthCm = 500.f;
	};

	struct FSinaiGeom
	{
		bool bReady = false;
		int32 EventIdx = 0;
		int32 NumStages = 0;
		TArray<FVector2D> Ctrl;   // local metres
		TArray<int32> Gates;      // control indices of the gates (last = finish)
		int32 NumSeg = 0;
		TArray<int32> SegStage;   // stage index per segment
		FSinaiStageGeom Stages[FuelConst::SinaiStageCount];
		// P8: upper bound of the Hausdorff gap between stage 2's Catmull-Rom racing curve and its control polyline.
		// The terrain colour mask only needs CurveDistToStageM where the canyon tint can be non-zero; with this gap a
		// point whose control-polyline distance D[2] >= 150 + gap is guaranteed to be >= 150 m from the curve too
		// (SS(95, 150, DC) == 1 -> weight 0), so the 16x-subdivided distance loop is skipped for those vertices.
		float Stage2CurveGapM = 0.f;
	};

	// Builds (once) the local-metre geometry of one Sinai event. Events 0/3/4/5 share the 40 km map:
	// 0 = Rally Raid (10 stages), 3 = Endurance (10), 4 = Sprint Cup (4), 5 = Khamsin Rush (8).
	const FSinaiGeom& SinaiGeomFor(int32 EventIdx)
	{
		static FSinaiGeom GCache[6];
		const int32 E = (EventIdx == 0 || EventIdx == 3 || EventIdx == 4 || EventIdx == 5) ? EventIdx : 0;
		FSinaiGeom& G = GCache[E];
		if (!G.bReady)
		{
			const FFuelEventDef& D = FFuelEvents::Get(E);
			const int32 N = D.ControlMeters.Num();
			const float OX = FuelConst::SinaiOriginXCm * 0.01f;
			G.EventIdx = E;
			G.Ctrl.Reset();
			G.Ctrl.Reserve(N);
			for (int32 I = 0; I < N; ++I) G.Ctrl.Add(FVector2D(D.ControlMeters[I].X - OX, D.ControlMeters[I].Y));
			G.Gates = D.GateControls;
			G.NumStages = FMath::Clamp(G.Gates.Num(), 1, FuelConst::SinaiStageCount);
			G.NumSeg = FMath::Max(0, N - 1);
			G.SegStage.SetNumZeroed(G.NumSeg);
			static const float HalfW[FuelConst::SinaiStageCount] = { 600.f, 500.f, 420.f, 450.f, 550.f, 500.f, 450.f, 500.f, 550.f, 850.f };
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) G.Stages[K].HalfWidthCm = HalfW[K];
			int32 Prev = 0;
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
			{
				if (K < G.NumStages)
				{
					const int32 End = G.Gates.IsValidIndex(K) ? FMath::Min(G.Gates[K], G.NumSeg) : G.NumSeg;
					G.Stages[K].FirstSeg = Prev;
					G.Stages[K].EndSeg = FMath::Max(Prev, End);
					for (int32 S = Prev; S < G.Stages[K].EndSeg; ++S) G.SegStage[S] = K;
					Prev = G.Stages[K].EndSeg;
				}
				else
				{
					G.Stages[K].FirstSeg = G.NumSeg;
					G.Stages[K].EndSeg = G.NumSeg;
				}
			}
			G.Stage2CurveGapM = 0.f;
			{
				const FSinaiStageGeom& St = G.Stages[2];
				float Gap = 0.f, MaxChord = 0.f;
				for (int32 S = St.FirstSeg; S < St.EndSeg; ++S)
				{
					const FVector2D P0 = G.Ctrl[FMath::Max(S - 1, 0)];
					const FVector2D P1 = G.Ctrl[S];
					const FVector2D P2 = G.Ctrl[S + 1];
					const FVector2D P3 = G.Ctrl[FMath::Min(S + 2, G.Ctrl.Num() - 1)];
					FVector2D PrevSample = P1;
					for (int32 J = 1; J <= 16; ++J)
					{
						const FVector2D Cur = CatmullRom(P0, P1, P2, P3, static_cast<float>(J) / 16.f);
						const float ABX = P2.X - P1.X, ABY = P2.Y - P1.Y;
						const float L2 = ABX * ABX + ABY * ABY;
						float T = L2 > 1e-6f ? ((Cur.X - P1.X) * ABX + (Cur.Y - P1.Y) * ABY) / L2 : 0.f;
						T = FMath::Clamp(T, 0.f, 1.f);
						const float DX = Cur.X - (P1.X + ABX * T), DY = Cur.Y - (P1.Y + ABY * T);
						Gap = FMath::Max(Gap, DX * DX + DY * DY);
						MaxChord = FMath::Max(MaxChord, static_cast<float>(FVector2D::Distance(PrevSample, Cur)));
						PrevSample = Cur;
					}
				}
				// Sampled gap + generous allowance for the curve bulging between the 16 samples + 1 m slack.
				G.Stage2CurveGapM = FMath::Sqrt(Gap) + MaxChord * 0.05f + 1.f;
			}
			G.bReady = true;
		}
		return G;
	}

	// Geometry of the event currently selected in gameplay (defaults to Event 0 / Rally Raid).
	const FSinaiGeom& SinaiGeom()
	{
		return SinaiGeomFor(FFuelTracks::GetActiveEvent());
	}

	// Closest point on the control polyline of stage K. Returns the distance in metres; OutT is the
	// normalised position along that stage (0 = stage start, 1 = stage end).
	float DistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY, float* OutT = nullptr)
	{
		const FSinaiStageGeom& St = G.Stages[K];
		if (St.EndSeg <= St.FirstSeg) { if (OutT) *OutT = 0.f; return 1e6f; }
		float BestD2 = TNumericLimits<float>::Max();
		float BestT = 0.f;
		const float Total = static_cast<float>(St.EndSeg - St.FirstSeg);
		for (int32 S = St.FirstSeg; S < St.EndSeg; ++S)
		{
			const FVector2D& A = G.Ctrl[S];
			const FVector2D& B = G.Ctrl[S + 1];
			const float ABX = B.X - A.X, ABY = B.Y - A.Y;
			const float L2 = ABX * ABX + ABY * ABY;
			float T = L2 > 1e-6f ? ((LX - A.X) * ABX + (LY - A.Y) * ABY) / L2 : 0.f;
			T = FMath::Clamp(T, 0.f, 1.f);
			const float DX = LX - (A.X + ABX * T), DY = LY - (A.Y + ABY * T);
			const float D2 = DX * DX + DY * DY;
			if (D2 < BestD2) { BestD2 = D2; BestT = (static_cast<float>(S - St.FirstSeg) + T) / Total; }
		}
		if (OutT) *OutT = BestT;
		return FMath::Sqrt(BestD2);
	}

	// Closest stage to a local point; returns the centreline distance in metres.
	float SinaiNearestStageM(const FSinaiGeom& G, float LX, float LY, int32& OutStage, const float* Dists, float* OutT = nullptr)
	{
		float Best = 1e9f;
		int32 BestK = 0;
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K)
		{
			if (Dists[K] < Best) { Best = Dists[K]; BestK = K; }
		}
		OutStage = BestK;
		if (OutT) *OutT = DistToStageM(G, BestK, LX, LY, OutT);
		return Best;
	}

	// Distance (m) to the actual Catmull-Rom racing curve of a stage (defined below; used by the SS3 canyon masks).
	float CurveDistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY);

	// (Legacy analytic Sinai relief removed: the desert now comes from the Gaea-eroded height field baked
	// into Content/Data/SinaiHeight.bin and read through SinaiGridCmImpl below.)

	// P8: colour core that takes the stage distances computed by the caller, so a terrain vertex samples the
	// 10-stage distance field once for both the layer weights and the colour (was 2x DistToStageM per vertex).
	FLinearColor SinaiColorCore(const FSinaiGeom& G, float LX, float LY, float H, const float DRaw[FuelConst::SinaiStageCount])
	{
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DRaw[K];
		const float CoastD = (LX + LY) * 0.70710678f;
		const float N1 = 0.5f + 0.5f * Fbm(LX * 0.006f + 1.3f, LY * 0.006f + 4.7f, 3, 301);
		const float N2 = 0.5f + 0.5f * Fbm(LX * 0.017f + 6.1f, LY * 0.017f + 2.9f, 2, 307);
		const float N3 = 0.5f + 0.5f * Fbm(LX * 0.045f + 3.7f, LY * 0.045f + 8.3f, 2, 311);
		// P0: organic stage-colour boundaries. A shared low-frequency jitter (+-20 m) breaks the perfect circles /
		// hard rings around the salt pan, wadi, gravel shelf and paving zones so vertex colours melt into each other.
		{
			const float J = 34.f * (N1 - 0.5f) + 15.f * (N2 - 0.5f) + 5.f * (N3 - 0.5f);
			for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = FMath::Max(0.f, D[K] + J);
		}

		// Warm Sinai desert sand base.
		FLinearColor Col(0.69f + 0.11f * N1, 0.46f + 0.08f * N1 + 0.015f * N3, 0.235f + 0.035f * N2, 1.f);
		// Underwater sea floor.
		Col = FMath::Lerp(Col, FLinearColor(0.03f + 0.02f * N1, 0.10f + 0.03f * N1, 0.11f + 0.03f * N2, 1.f), SS(10.f, -110.f, CoastD));
		// Pale beach sand strip.
		Col = FMath::Lerp(Col, FLinearColor(0.82f + 0.06f * N2, 0.70f + 0.05f * N2, 0.50f + 0.04f * N1, 1.f), SS(-70.f, 15.f, CoastD) * (1.f - SS(20.f, 95.f, CoastD)) * 0.9f);
		// SS2 dunes: deep orange.
		{
			const float W = 1.f - SS(170.f, 420.f, D[1]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.80f + 0.10f * N1, 0.52f + 0.07f * N1, 0.215f + 0.03f * N2, 1.f), W * 0.85f);
		}
		// SS3 canyon: red sandstone walls with strata bands, pale red gravel floor.
		{
			// P8: exact skip. If the control-polyline distance already exceeds 150 m + the curve/polyline gap bound,
			// the racing curve is >= 150 m away too -> SS(95, 150, DC) == 1 -> canyon weight 0 (same colour).
			const float DC = (DRaw[2] >= 150.f + G.Stage2CurveGapM) ? 1e6f : CurveDistToStageM(G, 2, LX, LY);
			const float W = 1.f - SS(95.f, 150.f, DC);
			if (W > 0.f)
			{
				const float Band = 0.78f + 0.22f * FMath::Sin(H * 0.40f + N1 * 4.f);
				const FLinearColor Wall((0.60f + 0.09f * N1) * Band, (0.235f + 0.05f * N2) * Band, (0.10f + 0.02f * N1) * Band, 1.f);
				const FLinearColor FloorCol(0.62f + 0.07f * N2, 0.35f + 0.05f * N2, 0.21f + 0.04f * N1, 1.f);
				Col = FMath::Lerp(Col, FMath::Lerp(Wall, FloorCol, 1.f - SS(24.f, 52.f, DC)), W);
			}
		}
		// SS4 coastal shelf: pale coral gravel.
		{
			const float W = 1.f - SS(70.f, 230.f, D[3]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.74f + 0.07f * N1, 0.63f + 0.06f * N1, 0.46f + 0.04f * N2, 1.f), W * 0.8f);
		}
		// SS5 wadi: cracked mud bed inside sandy banks.
		{
			const float W = 1.f - SS(45.f, 120.f, D[4]);
			if (W > 0.f)
			{
				const FLinearColor Bed(0.62f + 0.06f * N3, 0.50f + 0.05f * N3, 0.36f + 0.04f * N2, 1.f);
				const FLinearColor Bank(0.75f + 0.06f * N1, 0.62f + 0.05f * N1, 0.44f + 0.04f * N2, 1.f);
				Col = FMath::Lerp(Col, FMath::Lerp(Bank, Bed, 1.f - SS(15.f, 40.f, D[4])), W);
			}
		}
		// SS6 salt pan: near-white crust.
		{
			const float W = 1.f - SS(125.f, 195.f, D[5]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.87f + 0.07f * N1, 0.89f + 0.06f * N1, 0.90f + 0.05f * N2, 1.f), W);
		}
		// SS7 mountain: banded grey-brown rock above the sand apron.
		{
			const float W = (1.f - SS(130.f, 380.f, D[6])) * SS(12.f, 55.f, H);
			if (W > 0.f)
			{
				const float Band = 0.84f + 0.16f * FMath::Sin(H * 0.30f + N1 * 5.f);
				const FLinearColor Rock((0.44f + 0.09f * N1) * Band, (0.33f + 0.07f * N1) * Band, (0.24f + 0.05f * N2) * Band, 1.f);
				Col = FMath::Lerp(Col, Rock, W * 0.95f);
			}
		}
		// SS8 maze dunes: golden.
		{
			const float W = 1.f - SS(70.f, 190.f, D[7]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.82f + 0.08f * N1, 0.60f + 0.06f * N1, 0.28f + 0.03f * N2, 1.f), W * 0.85f);
		}
		// SS9 gravel shelf: grey crushed stone.
		{
			const float W = 1.f - SS(70.f, 180.f, D[8]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.42f + 0.08f * N3, 0.395f + 0.07f * N3, 0.36f + 0.06f * N3, 1.f), W * 0.9f);
		}
		// SS10 city shelf: packed pale paving base.
		{
			const float W = 1.f - SS(100.f, 215.f, D[9]);
			if (W > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.66f + 0.05f * N2, 0.56f + 0.04f * N2, 0.42f + 0.03f * N1, 1.f), W * 0.85f);
		}
		// Rim mountains: dark rock around the full 40 km map edge.
		{
			const float Edge = FMath::Max(FMath::Abs(LX), FMath::Abs(LY));
			const float BW = SS(17000.f, 19700.f, Edge) * SS(-280.f, 140.f, CoastD);
			if (BW > 0.f) Col = FMath::Lerp(Col, FLinearColor(0.31f + 0.07f * N1, 0.24f + 0.05f * N1, 0.185f + 0.04f * N2, 1.f), BW * 0.9f);
		}
		// Interior sandstone massifs & high crags anywhere (>= 80 m off every route, excluding salt pan / city):
		// layered ochre-red rock above ~24 m elevation. Far-field mountains (40 km map) darken above ~90 m.
		{
			float DRoute = D[0];
			for (int32 K = 1; K < FuelConst::SinaiStageCount; ++K) DRoute = FMath::Min(DRoute, D[K]);
			const float NearRouteW = 1.f - SS(2200.f, 4800.f, DRoute);
			const float NearRock = SS(16.f, 40.f, H) * (1.f - SS(125.f, 195.f, D[5])) * (1.f - SS(100.f, 215.f, D[9])) * SS(75.f, 170.f, DRoute) * NearRouteW;
			const float FarRock = SS(72.f, 145.f, H) * 0.95f;
			const float RW = FMath::Max(NearRock, FarRock);
			if (RW > 0.f)
			{
				const float Band = 0.80f + 0.20f * FMath::Sin(H * 0.34f + N1 * 5.f);
				const FLinearColor Rock((0.50f + 0.10f * N1) * Band, (0.31f + 0.06f * N1) * Band, (0.20f + 0.05f * N2) * Band, 1.f);
				Col = FMath::Lerp(Col, Rock, RW * 0.93f);
			}
		}
		// Dusty shoulder hugging the route.
		{
			float DAll = D[0];
			for (int32 K = 1; K < FuelConst::SinaiStageCount; ++K) DAll = FMath::Min(DAll, D[K]);
			const float TM = 1.f - SS(9.f, 30.f, DAll);
			Col = FMath::Lerp(Col, FLinearColor(0.68f + 0.06f * N2, 0.53f + 0.05f * N2, 0.35f + 0.04f * N1, 1.f), TM * 0.55f);
		}
		return FLinearColor(FMath::Clamp(Col.R, 0.f, 1.f), FMath::Clamp(Col.G, 0.f, 1.f), FMath::Clamp(Col.B, 0.f, 1.f), 1.f);
	}

	FLinearColor SinaiColorM(float LX, float LY, float H)
	{
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		return SinaiColorCore(G, LX, LY, H, D);
	}

	float SinaiGripM(float LX, float LY)
	{
		const FSinaiGeom& G = SinaiGeom();
		static const float StageGrip[FuelConst::SinaiStageCount] = { 1.08f, 0.90f, 0.95f, 0.96f, 0.92f, 1.03f, 0.94f, 0.91f, 0.94f, 1.08f };
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		int32 BestK = 0;
		const float Best = SinaiNearestStageM(G, LX, LY, BestK, D);
		const float HW = G.Stages[BestK].HalfWidthCm * 0.01f;
		float Grip = FMath::Lerp(StageGrip[BestK], 0.87f, SS(HW * 0.85f, HW + 5.f, Best));
		const float CoastD = (LX + LY) * 0.70710678f;
		if (CoastD < 5.f) Grip = FMath::Lerp(Grip, 0.80f, SS(5.f, -25.f, CoastD));
		return Grip;
	}

	float SinaiMaskM(float LX, float LY)
	{
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		int32 BestK = 0;
		const float Best = SinaiNearestStageM(G, LX, LY, BestK, D);
		const float HW = G.Stages[BestK].HalfWidthCm * 0.01f;
		return 1.f - SS(HW, HW + 6.f, Best);
	}

	// Distance (m) to the actual Catmull-Rom racing curve of stage K (16 sub-steps per control span, exactly the
	// samples FFuelTracks drives on). Used where a terrain feature must hug the racing line precisely (SS3 canyon).
	float CurveDistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY)
	{
		const FSinaiStageGeom& St = G.Stages[K];
		float BestD2 = 1e12f;
		for (int32 S = St.FirstSeg; S < St.EndSeg; ++S)
		{
			const FVector2D P0 = G.Ctrl[FMath::Max(S - 1, 0)];
			const FVector2D P1 = G.Ctrl[S];
			const FVector2D P2 = G.Ctrl[S + 1];
			const FVector2D P3 = G.Ctrl[FMath::Min(S + 2, G.Ctrl.Num() - 1)];
			FVector2D Prev = P1;
			for (int32 J = 1; J <= 16; ++J)
			{
				const FVector2D Cur = CatmullRom(P0, P1, P2, P3, static_cast<float>(J) / 16.f);
				const float ABX = Cur.X - Prev.X, ABY = Cur.Y - Prev.Y;
				const float L2 = ABX * ABX + ABY * ABY;
				float T = L2 > 1e-6f ? ((LX - Prev.X) * ABX + (LY - Prev.Y) * ABY) / L2 : 0.f;
				T = FMath::Clamp(T, 0.f, 1.f);
				const float DX = LX - (Prev.X + ABX * T), DY = LY - (Prev.Y + ABY * T);
				BestD2 = FMath::Min(BestD2, DX * DX + DY * DY);
				Prev = Cur;
			}
		}
		return FMath::Sqrt(BestD2);
	}

	// ------------------------------------------------------------------ baked Gaea height field (Content/Data/SinaiHeight.bin)
	// Binary layout v2 (2026-12-22): char[4]="FSHR", int32 version=2, int32 N (4097), float stepCm (976.5625),
	// int32 heights[N*N] in cm (real Copernicus DEM + Gaea tiles reach 1200 m, beyond int16 cm range).
	// Row 0 = south (ly = -20000 m), column 0 = west (lx = -20000 m).
	struct FSinaiHeightField
	{
		bool bTried = false;
		int32 Num = 0;
		float StepCm = 0.f;
		TArray<int32> H;

		void Ensure()
		{
			if (bTried) return;
			bTried = true;
			TArray<uint8> Raw;
			const FString Path = FPaths::ProjectContentDir() / TEXT("Data/SinaiHeight.bin");
			if (!FFileHelper::LoadFileToArray(Raw, *Path))
			{
				UE_LOG(LogTemp, Error, TEXT("[Fuel] SinaiHeight.bin missing: %s"), *Path);
				return;
			}
			if (Raw.Num() < 16 || Raw[0] != 'F' || Raw[1] != 'S' || Raw[2] != 'H' || Raw[3] != 'R')
			{
				UE_LOG(LogTemp, Error, TEXT("[Fuel] SinaiHeight.bin bad header (%d bytes)"), Raw.Num());
				return;
			}
			int32 Ver = 0;
			int32 GridN = 0;
			float InStep = 0.f;
			FMemory::Memcpy(&Ver, &Raw[4], 4);
			FMemory::Memcpy(&GridN, &Raw[8], 4);
			FMemory::Memcpy(&InStep, &Raw[12], 4);
			const int64 Need = 16 + static_cast<int64>(GridN) * GridN * (Ver == 2 ? 4 : 2);
			if ((Ver != 1 && Ver != 2) || GridN < 2 || static_cast<int64>(Raw.Num()) < Need)
			{
				UE_LOG(LogTemp, Error, TEXT("[Fuel] SinaiHeight.bin invalid payload (ver %d, N %d, %d bytes)"), Ver, GridN, Raw.Num());
				return;
			}
			Num = GridN;
			StepCm = InStep;
			H.SetNumUninitialized(GridN * GridN);
			if (Ver == 2)
			{
				FMemory::Memcpy(H.GetData(), &Raw[16], static_cast<SIZE_T>(GridN) * GridN * 4);
			}
			else
			{
				const int16* S16 = reinterpret_cast<const int16*>(&Raw[16]);
				for (int32 I = 0; I < GridN * GridN; ++I) H[I] = S16[I];
			}
			UE_LOG(LogTemp, Display, TEXT("[Fuel] Sinai height field loaded: %dx%d nodes, %.3f cm step, %d bytes (v%d)"), Num, Num, StepCm, Raw.Num(), Ver);
		}
	};

	FSinaiHeightField& SinaiField()
	{
		static FSinaiHeightField F;
		return F;
	}

	float SinaiGridCmImpl(float X, float Y)
	{
		FSinaiHeightField& F = SinaiField();
		F.Ensure();
		if (F.Num < 2) return 0.f;
		const int32 Cells = F.Num - 1;
		const float Half = FuelConst::SinaiHalfCm;
		const float Step = (Half * 2.f) / static_cast<float>(Cells);
		float FX = (X - (FuelConst::SinaiOriginXCm - Half)) / Step;
		float FY = (Y + Half) / Step;
		FX = FMath::Clamp(FX, 0.f, static_cast<float>(Cells) - 1e-3f);
		FY = FMath::Clamp(FY, 0.f, static_cast<float>(Cells) - 1e-3f);
		const int32 IX = FMath::FloorToInt(FX);
		const int32 IY = FMath::FloorToInt(FY);
		const float U = FX - IX;
		const float V = FY - IY;
		const int32* G = F.H.GetData();
		const float ZA = static_cast<float>(G[IY * F.Num + IX]);
		const float ZB = static_cast<float>(G[IY * F.Num + IX + 1]);
		const float ZC = static_cast<float>(G[(IY + 1) * F.Num + IX]);
		const float ZD = static_cast<float>(G[(IY + 1) * F.Num + IX + 1]);
		if (U + V <= 1.f) return ZA + U * (ZB - ZA) + V * (ZC - ZA);
		return ZD + (1.f - U) * (ZC - ZD) + (1.f - V) * (ZB - ZD);
	}

	// Height of the *rendered* Sinai terrain triangles (BuildTerrain rasterises a 2049^2 vertex grid = every 2nd node of
	// the 4097^2 height field, 19.5 m cells, diagonal B(IX+1,IY) -> C(IX,IY+1)). Every ground-hugging element — vehicle
	// physics, road ribbon, verge strips, aprons, sidewalks, props and particles — samples THIS so nothing sinks into
	// or floats above the visible triangles (the fine bilinear field differs from the triangles by up to +-45 cm / 1.5 m).
	float SinaiCoarseGridCmImpl(float X, float Y)
	{
		FSinaiHeightField& F = SinaiField();
		F.Ensure();
		if (F.Num < 4) return 0.f;
		const int32 FineCells = F.Num - 1;
		const int32 CoarseCells = FuelConst::SinaiTerrainCells;
		if (FineCells != CoarseCells * 2) return SinaiGridCmImpl(X, Y);
		const float Half = FuelConst::SinaiHalfCm;
		const float Step = (Half * 2.f) / static_cast<float>(CoarseCells);
		float FX = (X - (FuelConst::SinaiOriginXCm - Half)) / Step;
		float FY = (Y + Half) / Step;
		FX = FMath::Clamp(FX, 0.f, static_cast<float>(CoarseCells) - 1e-3f);
		FY = FMath::Clamp(FY, 0.f, static_cast<float>(CoarseCells) - 1e-3f);
		const int32 IX = FMath::FloorToInt(FX);
		const int32 IY = FMath::FloorToInt(FY);
		const float U = FX - IX;
		const float V = FY - IY;
		const int32* G = F.H.GetData();
		const int32 S = F.Num;
		const int32 X0 = IX * 2, Y0 = IY * 2;
		const float ZA = static_cast<float>(G[Y0 * S + X0]);
		const float ZB = static_cast<float>(G[Y0 * S + X0 + 2]);
		const float ZC = static_cast<float>(G[(Y0 + 2) * S + X0]);
		const float ZD = static_cast<float>(G[(Y0 + 2) * S + X0 + 2]);
		if (U + V <= 1.f) return ZA + U * (ZB - ZA) + V * (ZC - ZA);
		return ZD + (1.f - U) * (ZC - ZD) + (1.f - V) * (ZB - ZD);
	}
}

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
			const FFuelEventDef& Def = Events[EIdx];
			const TArray<FVector2D>& C = Def.ControlMeters;
			const int32 N = C.Num();
			const int32 Steps = 16;
			const bool bOpen = Def.bOpen && N >= 2;
			FTrackData& T = S.Tracks[EIdx];
			T.ControlToSample.SetNum(N);
			const int32 Total = bOpen ? ((N - 1) * Steps + 1) : (N * Steps);
			TArray<FVector2D> Pts;
			Pts.Reserve(Total);
			TArray<float> RawZ;
			RawZ.Reserve(Total);

			if (bOpen)
			{
				// Point-to-point route: plain Catmull-Rom chain from the start grid (control 0) to the finish line (last control).
				for (int32 I = 0; I < N - 1; ++I)
				{
					T.ControlToSample[I] = I * Steps;
					const FVector2D P0 = C[FMath::Max(I - 1, 0)];
					const FVector2D P1 = C[I];
					const FVector2D P2 = C[I + 1];
					const FVector2D P3 = C[FMath::Min(I + 2, N - 1)];
					for (int32 K = 0; K < Steps; ++K)
					{
						const float Tt = static_cast<float>(K) / static_cast<float>(Steps);
						const FVector2D P = CatmullRom(P0, P1, P2, P3, Tt) * 100.f;
						Pts.Add(P);
						RawZ.Add(FFuelTerrain::RawHeightCm(P.X, P.Y));
					}
				}
				T.ControlToSample[N - 1] = Total - 1;
				const FVector2D PE = C[N - 1] * 100.f;
				Pts.Add(PE);
				RawZ.Add(FFuelTerrain::RawHeightCm(PE.X, PE.Y));
			}
			else
			{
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
						const int32 JI = bOpen ? FMath::Clamp(I + J, 0, Total - 1) : (I + J + Total) % Total;
						Sum += Z[JI];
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
				const int32 Next = bOpen ? FMath::Min(I + 1, Total - 1) : (I + 1) % Total;
				DistM += FVector2D::Distance(Pts[I], Pts[Next]) * 0.01f;
			}
			T.LengthMeters = DistM;
			T.SampleDirs.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				const FVector& A = T.Samples[bOpen ? FMath::Max(I - 1, 0) : (I - 1 + Total) % Total];
				const FVector& B = T.Samples[bOpen ? FMath::Min(I + 1, Total - 1) : (I + 1) % Total];
				T.SampleDirs.Add(FVector(B.X - A.X, B.Y - A.Y, 0.f).GetSafeNormal());
			}
		}

		S.bReady = true;
	}

	static int32 GActiveSinaiEvent = 0;

	bool IsSinaiEvent(int32 EventIdx)
	{
		return EventIdx == 0 || EventIdx == 3 || EventIdx == 4 || EventIdx == 5;
	}

	void SetActiveEvent(int32 EventIdx)
	{
		GActiveSinaiEvent = IsSinaiEvent(EventIdx) ? EventIdx : 0;
	}

	int32 GetActiveEvent()
	{
		return GActiveSinaiEvent;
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
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const TArray<FVector2D>& C = Def.ControlMeters;
		const int32 N = C.Num();
		const int32 I = Def.bOpen ? FMath::Clamp(ControlIdx, 0, N - 1) : ((ControlIdx % N) + N) % N;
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
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const TArray<FVector2D>& C = Def.ControlMeters;
		const int32 N = C.Num();
		FVector2D P0, P1, P2, P3;
		if (Def.bOpen)
		{
			const int32 I = FMath::Clamp(ControlIdx, 0, N - 1);
			P0 = C[FMath::Max(I - 1, 0)];
			P1 = C[I];
			P2 = C[FMath::Min(I + 1, N - 1)];
			P3 = C[FMath::Min(I + 2, N - 1)];
		}
		else
		{
			const int32 I = ((ControlIdx % N) + N) % N;
			P0 = C[(I - 1 + N) % N];
			P1 = C[I];
			P2 = C[(I + 1) % N];
			P3 = C[(I + 2) % N];
		}
		const FVector2D P = CatmullRom(P0, P1, P2, P3, FMath::Clamp(Fraction, 0.f, 1.f)) * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}

	bool IsOpen(int32 EventIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		return Def.bOpen && Def.GateControls.Num() > 0;
	}

	int32 GateCount(int32 EventIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		if (Def.bOpen) return Def.GateControls.Num();
		return FMath::Max(0, Def.ControlMeters.Num() - 1);
	}

	// Control index that ends the segment with the given 0-based gate ordinal (last = finish line).
	int32 GateControl(int32 EventIdx, int32 GateIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		if (Def.bOpen) return Def.GateControls[FMath::Clamp(GateIdx, 0, Def.GateControls.Num() - 1)];
		const int32 N = FMath::Max(1, Def.ControlMeters.Num());
		return (GateIdx + 1) % N;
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
		case EFuelWeather::Clear: return FFuelLoc::T(TEXT("CLEAR SKIES"));
		case EFuelWeather::Sandstorm: return FFuelLoc::T(TEXT("SANDSTORM"));
		case EFuelWeather::Thunder: return FFuelLoc::T(TEXT("THUNDERSTORM"));
		case EFuelWeather::Blizzard: return FFuelLoc::T(TEXT("BLIZZARD"));
		default: return FFuelLoc::T(TEXT("UNKNOWN"));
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

	FString StageName(int32 StageIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(0);
		const int32 K = FMath::Clamp(StageIdx, 0, Def.StageNames.Num() - 1);
		if (Def.StageNames.IsValidIndex(K)) return FFuelLoc::T(Def.StageNames[K]);
		return FString::Printf(TEXT("SS%d"), K + 1);
	}
}