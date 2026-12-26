#pragma once

// P17: terrain engine tables + samplers shared by FuelTypes*.cpp. Named namespace (NOT anonymous) on purpose:
// the inline functions own process-wide singletons (height field, Sinai geometry cache, track store) that must be
// shared by every translation unit.
namespace FuelTypesLocal
{
inline 	float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

inline 	uint32 HashInt(uint32 X, uint32 Y, uint32 Seed)
	{
		uint32 H = X * 374761393u + Y * 668265263u + Seed * 2147483647u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

inline 	float Hash01(int32 X, int32 Y, int32 Seed)
	{
		const uint32 H = HashInt(static_cast<uint32>(X + 32768), static_cast<uint32>(Y + 32768), static_cast<uint32>(Seed + 4096));
		return static_cast<float>(H & 0xFFFFFFu) / 16777215.f;
	}

inline 	float ValueNoise(float X, float Y, int32 Seed)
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
inline 	float Fbm(float X, float Y, int32 Octaves, int32 Seed)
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
inline 	float Ridged(float X, float Y, int32 Octaves, int32 Seed)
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

inline 	FVector2D CatmullRom(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2, const FVector2D& P3, float T)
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

inline 	FTrackStore& Store()
	{
		static FTrackStore S;
		return S;
	}

inline 	TArray<FFuelEventDef> BuildEvents()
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
			{OX + -1484.f, 16959.f}, {OX + -1512.f, 16468.f}, {OX + -1540.f, 15977.f}, {OX + -1918.f, 15594.f},
			{OX + -2296.f, 15212.f}, {OX + -2674.f, 14830.f}, {OX + -3052.f, 14448.f}, {OX + -2598.f, 14438.f},
			{OX + -2144.f, 14427.f}, {OX + -1690.f, 14417.f}, {OX + -1235.f, 14407.f}, {OX + -781.f, 14397.f},
			{OX + -430.f, 14064.f}, {OX + -78.f, 13730.f}, {OX + 273.f, 13397.f}, {OX + 625.f, 13064.f},
			{OX + 1120.f, 12991.f}, {OX + 1615.f, 12919.f}, {OX + 2109.f, 12846.f}, {OX + 2398.f, 12573.f},
			{OX + 2686.f, 12299.f}, {OX + 2974.f, 12026.f}, {OX + 2804.f, 11735.f}, {OX + 2634.f, 11445.f},
			{OX + 2419.f, 11211.f}, {OX + 2204.f, 10977.f}, {OX + 2160.f, 10664.f}, {OX + 2115.f, 10352.f},
			{OX + 1875.f, 10059.f}, {OX + 1635.f, 9766.f}, {OX + 1596.f, 9453.f}, {OX + 1557.f, 9141.f},
			{OX + 1500.f, 8711.f}, {OX + 1233.f, 8281.f}, {OX + 1224.f, 7904.f}, {OX + 1215.f, 7526.f},
			{OX + 1350.f, 7245.f}, {OX + 952.f, 6963.f}, {OX + 792.f, 6758.f}, {OX + 709.f, 6562.f},
			{OX + 765.f, 6016.f}, {OX + 820.f, 5469.f}, {OX + 829.f, 4944.f}, {OX + 838.f, 4418.f},
			{OX + 846.f, 3893.f}, {OX + 855.f, 3368.f}, {OX + 864.f, 2843.f}, {OX + 872.f, 2318.f},
			{OX + 881.f, 1793.f}, {OX + 890.f, 1267.f}, {OX + 898.f, 742.f}, {OX + 982.f, 541.f},
			{OX + 1445.f, 340.f}, {OX + 1836.f, -43.f}, {OX + 2227.f, -427.f}, {OX + 2617.f, -811.f},
			{OX + 3008.f, -1194.f}, {OX + 3477.f, -1356.f}, {OX + 3945.f, -1518.f}, {OX + 4258.f, -1738.f},
			{OX + 4570.f, -1959.f}, {OX + 4967.f, -1992.f}, {OX + 4807.f, -2227.f}, {OX + 4648.f, -2461.f},
			{OX + 4609.f, -2910.f}, {OX + 4570.f, -3359.f}, {OX + 4732.f, -3789.f}, {OX + 4894.f, -4219.f},
			{OX + 5056.f, -4648.f}, {OX + 5144.f, -5029.f}, {OX + 5134.f, -5508.f}, {OX + 5363.f, -5820.f},
			{OX + 5234.f, -6289.f}, {OX + 5279.f, -6680.f}, {OX + 5525.f, -7182.f}, {OX + 5907.f, -7575.f},
			{OX + 6289.f, -7969.f}, {OX + 6713.f, -8248.f}, {OX + 7067.f, -8568.f}, {OX + 7421.f, -8888.f},
			{OX + 7775.f, -9209.f}, {OX + 8128.f, -9529.f}, {OX + 8482.f, -9849.f}, {OX + 8650.f, -10352.f},
			{OX + 9090.f, -10670.f}, {OX + 9219.f, -10940.f}, {OX + 9347.f, -11211.f}, {OX + 9630.f, -11497.f},
			{OX + 9913.f, -11784.f}, {OX + 10195.f, -12070.f}, {OX + 10547.f, -12257.f}, {OX + 10898.f, -12444.f},
			{OX + 11272.f, -12177.f}, {OX + 11523.f, -12500.f}, {OX + 11869.f, -12556.f}, {OX + 12202.f, -12750.f},
			{OX + 12344.f, -12417.f}, {OX + 12816.f, -12756.f}, {OX + 13134.f, -12852.f}, {OX + 13235.f, -13062.f},
			{OX + 13568.f, -13053.f}, {OX + 13554.f, -12859.f}, {OX + 13711.f, -12818.f}, {OX + 13984.f, -12812.f},
			{OX + 14297.f, -12885.f}, {OX + 14436.f, -13008.f}, {OX + 14448.f, -13379.f}, {OX + 14459.f, -13750.f},
			{OX + 14727.f, -14160.f}, {OX + 14994.f, -14570.f}, {OX + 15011.f, -14925.f}, {OX + 15028.f, -15279.f},
			{OX + 15279.f, -15664.f}, {OX + 15346.f, -16016.f}, {OX + 15564.f, -16390.f}, {OX + 15977.f, -16412.f},
			{OX + 16367.f, -16641.f}, {OX + 16868.f, -16710.f}, {OX + 17422.f, -16908.f}, {OX + 17891.f, -16931.f},
			{OX + 18198.f, -16642.f}, {OX + 18331.f, -16819.f},
		};
		Sinai.GateControls = { 6, 21, 37, 51, 61, 82, 92, 101, 111, 121 };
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
			{OX + 17584.f, -18220.f}, {OX + 17344.f, -18158.f}, {OX + 16992.f, -17734.f}, {OX + 17143.f, -17441.f},
			{OX + 17294.f, -17148.f}, {OX + 17249.f, -16853.f}, {OX + 16808.f, -16738.f}, {OX + 16367.f, -16624.f},
			{OX + 16016.f, -16417.f}, {OX + 15541.f, -16373.f}, {OX + 15449.f, -16057.f}, {OX + 15357.f, -15742.f},
			{OX + 15033.f, -15312.f}, {OX + 14974.f, -14980.f}, {OX + 14978.f, -14621.f}, {OX + 14745.f, -14504.f},
			{OX + 14414.f, -14241.f}, {OX + 14131.f, -14067.f}, {OX + 14018.f, -13927.f}, {OX + 13663.f, -13913.f},
			{OX + 13516.f, -14085.f}, {OX + 13203.f, -14124.f}, {OX + 12793.f, -14090.f}, {OX + 12383.f, -14057.f},
			{OX + 12109.f, -13814.f}, {OX + 11836.f, -13571.f}, {OX + 11406.f, -13393.f}, {OX + 11064.f, -13062.f},
			{OX + 10723.f, -12732.f}, {OX + 10381.f, -12401.f}, {OX + 10039.f, -12070.f}, {OX + 9852.f, -11836.f},
			{OX + 9665.f, -11602.f}, {OX + 9512.f, -11172.f}, {OX + 9358.f, -10742.f}, {OX + 9347.f, -10371.f},
			{OX + 9336.f, -10000.f}, {OX + 9414.f, -9688.f}, {OX + 9492.f, -9375.f}, {OX + 9492.f, -8823.f},
			{OX + 9492.f, -8493.f}, {OX + 9492.f, -8164.f}, {OX + 9308.f, -7656.f}, {OX + 9283.f, -7324.f},
			{OX + 9258.f, -6992.f}, {OX + 9375.f, -6680.f}, {OX + 9492.f, -6367.f}, {OX + 9434.f, -6055.f},
			{OX + 9375.f, -5742.f}, {OX + 9461.f, -5332.f}, {OX + 9508.f, -5019.f}, {OX + 9465.f, -4473.f},
			{OX + 9122.f, -4374.f}, {OX + 8828.f, -4498.f}, {OX + 8532.f, -4771.f}, {OX + 8610.f, -4495.f},
			{OX + 8689.f, -4219.f}, {OX + 8934.f, -3906.f}, {OX + 9180.f, -3594.f}, {OX + 9425.f, -3281.f},
			{OX + 9517.f, -2891.f}, {OX + 9609.f, -2500.f}, {OX + 9587.f, -1992.f}, {OX + 9693.f, -1699.f},
			{OX + 9799.f, -1406.f}, {OX + 9849.f, -859.f}, {OX + 9992.f, -531.f}, {OX + 10134.f, -273.f},
			{OX + 10033.f, -33.f}, {OX + 10162.f, 469.f}, {OX + 10519.f, 898.f}, {OX + 10764.f, 1466.f},
			{OX + 10982.f, 1540.f}, {OX + 11283.f, 1992.f}, {OX + 11110.f, 2324.f}, {OX + 10938.f, 2656.f},
			{OX + 10932.f, 3125.f}, {OX + 11247.f, 3474.f}, {OX + 11562.f, 3823.f}, {OX + 11959.f, 3956.f},
			{OX + 12034.f, 4244.f}, {OX + 12109.f, 4531.f}, {OX + 12059.f, 4805.f}, {OX + 11769.f, 5091.f},
			{OX + 11479.f, 5378.f}, {OX + 11189.f, 5664.f}, {OX + 10971.f, 6172.f}, {OX + 10753.f, 6680.f},
			{OX + 10865.f, 7179.f}, {OX + 10977.f, 7679.f}, {OX + 11250.f, 7690.f}, {OX + 11602.f, 7885.f},
			{OX + 11934.f, 7819.f}, {OX + 12072.f, 7934.f}, {OX + 12076.f, 8125.f}, {OX + 12148.f, 8594.f},
			{OX + 12335.f, 8848.f}, {OX + 12522.f, 9102.f}, {OX + 12511.f, 9531.f}, {OX + 12634.f, 9766.f},
			{OX + 12928.f, 10048.f}, {OX + 13222.f, 10331.f}, {OX + 13516.f, 10614.f}, {OX + 13781.f, 10795.f},
			{OX + 14078.f, 10964.f}, {OX + 14234.f, 11302.f}, {OX + 14462.f, 11531.f}, {OX + 14609.f, 11953.f},
			{OX + 14766.f, 12054.f}, {OX + 14967.f, 12009.f}, {OX + 14609.f, 12305.f}, {OX + 14408.f, 12656.f},
			{OX + 14030.f, 12995.f}, {OX + 13890.f, 13538.f}, {OX + 13527.f, 13800.f}, {OX + 13164.f, 14062.f},
			{OX + 12878.f, 14347.f}, {OX + 12591.f, 14632.f}, {OX + 12305.f, 14916.f}, {OX + 12026.f, 15000.f},
			{OX + 11680.f, 15156.f}, {OX + 11237.f, 15192.f}, {OX + 10794.f, 15227.f}, {OX + 10352.f, 15262.f},
			{OX + 10020.f, 15248.f}, {OX + 9688.f, 15234.f}, {OX + 9180.f, 15463.f}, {OX + 8633.f, 15474.f},
			{OX + 8337.f, 15728.f}, {OX + 8041.f, 15982.f}, {OX + 7595.f, 15600.f}, {OX + 7266.f, 15240.f},
			{OX + 7070.f, 15156.f}, {OX + 6523.f, 15156.f}, {OX + 5977.f, 15156.f}, {OX + 5430.f, 15156.f},
			{OX + 4883.f, 15156.f}, {OX + 4453.f, 15254.f}, {OX + 4023.f, 15352.f}, {OX + 3630.f, 15371.f},
			{OX + 3237.f, 15391.f},
		};
		Endurance.GateControls = { 18, 39, 54, 68, 79, 93, 109, 119, 129, 140 };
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
			{OX + 17467.f, 15982.f}, {OX + 17340.f, 15791.f}, {OX + 16895.f, 15823.f}, {OX + 16474.f, 15830.f},
			{OX + 16270.f, 15603.f}, {OX + 16016.f, 15424.f}, {OX + 15664.f, 15340.f}, {OX + 15430.f, 15184.f},
			{OX + 15195.f, 15028.f}, {OX + 14785.f, 14989.f}, {OX + 14375.f, 14950.f}, {OX + 14062.f, 14665.f},
			{OX + 13750.f, 14381.f}, {OX + 13438.f, 14096.f}, {OX + 13125.f, 13811.f}, {OX + 12829.f, 13675.f},
			{OX + 12533.f, 13538.f}, {OX + 12148.f, 13337.f}, {OX + 11667.f, 13190.f}, {OX + 11185.f, 13043.f},
			{OX + 10703.f, 12896.f}, {OX + 10234.f, 12835.f}, {OX + 9828.f, 12450.f}, {OX + 9422.f, 12065.f},
			{OX + 9016.f, 11680.f}, {OX + 8609.f, 11295.f}, {OX + 8203.f, 10910.f}, {OX + 7868.f, 10717.f},
			{OX + 7533.f, 10525.f}, {OX + 7165.f, 10324.f}, {OX + 6797.f, 10123.f}, {OX + 6270.f, 10092.f},
			{OX + 5742.f, 10061.f}, {OX + 5352.f, 9674.f}, {OX + 4961.f, 9287.f}, {OX + 4570.f, 8900.f},
			{OX + 4180.f, 8512.f}, {OX + 3789.f, 8125.f}, {OX + 3549.f, 8008.f}, {OX + 3530.f, 7715.f},
			{OX + 3510.f, 7422.f}, {OX + 3404.f, 7109.f}, {OX + 3108.f, 6719.f}, {OX + 2812.f, 6328.f},
			{OX + 2440.f, 5951.f}, {OX + 2068.f, 5573.f}, {OX + 1696.f, 5195.f}, {OX + 1624.f, 4648.f},
			{OX + 1323.f, 4258.f}, {OX + 1222.f, 3789.f}, {OX + 1049.f, 3549.f},
		};
		Sprint.GateControls = { 16, 28, 38, 50 };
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
			{OX + -1959.f, 16797.f}, {OX + -1411.f, 16797.f}, {OX + -864.f, 16797.f}, {OX + -316.f, 16797.f},
			{OX + 232.f, 16797.f}, {OX + 779.f, 16797.f}, {OX + 1327.f, 16797.f}, {OX + 1874.f, 16797.f},
			{OX + 2422.f, 16797.f}, {OX + 2773.f, 16903.f}, {OX + 3086.f, 17185.f}, {OX + 3398.f, 17467.f},
			{OX + 3951.f, 17500.f}, {OX + 4249.f, 17241.f}, {OX + 4546.f, 16983.f}, {OX + 4844.f, 16724.f},
			{OX + 5176.f, 16540.f}, {OX + 5508.f, 16356.f}, {OX + 5898.f, 16342.f}, {OX + 6289.f, 16328.f},
			{OX + 6709.f, 16260.f}, {OX + 7129.f, 16191.f}, {OX + 7549.f, 16123.f}, {OX + 7969.f, 16055.f},
			{OX + 8460.f, 16044.f}, {OX + 8951.f, 16032.f}, {OX + 9417.f, 16024.f}, {OX + 9883.f, 16016.f},
			{OX + 10195.f, 15935.f}, {OX + 10508.f, 15854.f}, {OX + 10938.f, 15636.f}, {OX + 11367.f, 15419.f},
			{OX + 11797.f, 15201.f}, {OX + 12227.f, 14983.f}, {OX + 12658.f, 14985.f}, {OX + 13089.f, 14986.f},
			{OX + 13520.f, 14987.f}, {OX + 13951.f, 14989.f}, {OX + 14319.f, 15053.f}, {OX + 14688.f, 15117.f},
			{OX + 15220.f, 14953.f}, {OX + 15753.f, 14788.f}, {OX + 15829.f, 14484.f}, {OX + 15904.f, 14180.f},
			{OX + 16130.f, 13906.f}, {OX + 16356.f, 13633.f}, {OX + 16429.f, 13242.f}, {OX + 16775.f, 12891.f},
			{OX + 16775.f, 12383.f}, {OX + 16957.f, 12058.f}, {OX + 16892.f, 11716.f}, {OX + 16814.f, 11406.f},
			{OX + 16934.f, 10938.f}, {OX + 17054.f, 10469.f}, {OX + 16875.f, 10195.f}, {OX + 16696.f, 9922.f},
			{OX + 16557.f, 9453.f}, {OX + 16466.f, 8935.f}, {OX + 16278.f, 8516.f}, {OX + 16051.f, 8216.f},
			{OX + 15824.f, 7917.f}, {OX + 15597.f, 7617.f}, {OX + 15507.f, 7297.f}, {OX + 15223.f, 6827.f},
			{OX + 15667.f, 6604.f}, {OX + 16110.f, 6311.f}, {OX + 16535.f, 6638.f}, {OX + 16959.f, 6964.f},
			{OX + 17070.f, 6504.f}, {OX + 17076.f, 6172.f}, {OX + 17227.f, 5765.f}, {OX + 17426.f, 5406.f},
			{OX + 17188.f, 5117.f}, {OX + 17143.f, 4805.f}, {OX + 17098.f, 4492.f}, {OX + 16936.f, 4062.f},
			{OX + 16607.f, 3713.f}, {OX + 16251.f, 3428.f}, {OX + 15909.f, 2916.f}, {OX + 15781.f, 2946.f},
			{OX + 15346.f, 3088.f}, {OX + 14974.f, 3203.f}, {OX + 14570.f, 3331.f}, {OX + 14237.f, 3544.f},
			{OX + 14019.f, 3951.f}, {OX + 13996.f, 3555.f}, {OX + 13962.f, 3086.f}, {OX + 13761.f, 2879.f},
			{OX + 13560.f, 2673.f}, {OX + 13425.f, 2439.f}, {OX + 13125.f, 2338.f}, {OX + 13100.f, 1950.f},
			{OX + 13075.f, 1562.f}, {OX + 12952.f, 1250.f}, {OX + 12676.f, 879.f}, {OX + 12400.f, 508.f},
			{OX + 12408.f, 176.f}, {OX + 12416.f, -156.f}, {OX + 12605.f, -459.f}, {OX + 12377.f, -742.f},
			{OX + 12199.f, -977.f}, {OX + 12338.f, -1484.f}, {OX + 12321.f, -1692.f}, {OX + 12141.f, -2015.f},
			{OX + 12015.f, -2020.f}, {OX + 11881.f, -2188.f}, {OX + 11881.f, -2500.f}, {OX + 11881.f, -2812.f},
			{OX + 12115.f, -3164.f}, {OX + 12235.f, -3516.f}, {OX + 12355.f, -3867.f}, {OX + 12338.f, -4414.f},
			{OX + 12321.f, -4961.f}, {OX + 12305.f, -5508.f}, {OX + 12288.f, -6055.f}, {OX + 12218.f, -6367.f},
			{OX + 12148.f, -6680.f}, {OX + 12210.f, -7109.f}, {OX + 12009.f, -7467.f},
		};
		Khamsin.GateControls = { 12, 25, 37, 49, 67, 84, 104, 118 };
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

inline 	TArray<FVehicleSpec> BuildVehicles()
	{
		TArray<FVehicleSpec> V;

		FVehicleSpec Dune;
		Dune.Name = TEXT("DUNE REAPER");
		Dune.ClassLabel = TEXT("BAJA TROPHY TRUCK");
		Dune.Tagline = TEXT("Long-travel suspension. V8 muscle. Born for the dunes.");
		Dune.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_DuneReaper.SM_DuneReaper");
		Dune.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Dune.SM_Wheel_Dune");
		Dune.Mass = 1450.f; Dune.EngineAccel = 11.3f; Dune.BoostAccel = 7.4f; Dune.TopSpeed = 83.4f; // P23: 300 km/h
		Dune.Handling = 1.0f; Dune.Grip = 1.04f; Dune.SpringK = 47000.f; Dune.SpringC = 5000.f;
		Dune.RestLength = 0.43f; Dune.WheelRadius = 0.46f; Dune.FrontAxle = 1.55f; Dune.RearAxle = -1.50f; Dune.TrackHalf = 0.92f;
		Dune.BoostCapacity = 100.f; Dune.RollInertia = 1900.f; Dune.PitchInertia = 3200.f; Dune.YawInertia = 2400.f;
		Dune.StatAccel = TEXT("8.8"); Dune.StatSpeed = TEXT("300"); Dune.StatGrip = TEXT("8.6"); Dune.StatHandling = TEXT("8.4");
		Dune.Colors = { FLinearColor(1.0f, 0.19f, 0.018f), FLinearColor(0.015f, 0.48f, 0.72f), FLinearColor(0.42f, 0.86f, 0.045f), FLinearColor(0.76f, 0.79f, 0.84f) };
		Dune.ColorNames = { TEXT("SOLAR ORANGE"), TEXT("ION CYAN"), TEXT("ACID LIME"), TEXT("GHOST WHITE") };
		V.Add(Dune);

		FVehicleSpec Ridge;
		Ridge.Name = TEXT("RIDGE BREAKER");
		Ridge.ClassLabel = TEXT("RALLY RAID 4X4");
		Ridge.Tagline = TEXT("Twin-turbo power, iron-clad stability, unstoppable pace.");
		Ridge.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_RidgeBreaker.SM_RidgeBreaker");
		Ridge.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Ridge.SM_Wheel_Ridge");
		Ridge.Mass = 1750.f; Ridge.EngineAccel = 10.2f; Ridge.BoostAccel = 6.8f; Ridge.TopSpeed = 84.2f; // P23: 303 km/h
		Ridge.Handling = 0.88f; Ridge.Grip = 1.12f; Ridge.SpringK = 56000.f; Ridge.SpringC = 5800.f;
		Ridge.RestLength = 0.47f; Ridge.WheelRadius = 0.50f; Ridge.FrontAxle = 1.62f; Ridge.RearAxle = -1.58f; Ridge.TrackHalf = 0.98f;
		Ridge.BoostCapacity = 110.f; Ridge.RollInertia = 2500.f; Ridge.PitchInertia = 3900.f; Ridge.YawInertia = 2900.f;
		Ridge.StatAccel = TEXT("7.9"); Ridge.StatSpeed = TEXT("303"); Ridge.StatGrip = TEXT("9.3"); Ridge.StatHandling = TEXT("7.7");
		Ridge.Colors = { FLinearColor(0.55f, 0.025f, 0.018f), FLinearColor(0.02f, 0.13f, 0.62f), FLinearColor(0.045f, 0.05f, 0.06f), FLinearColor(0.62f, 0.37f, 0.14f) };
		Ridge.ColorNames = { TEXT("HEMATITE RED"), TEXT("COBALT STRIKE"), TEXT("OBSIDIAN"), TEXT("SANDSTORM YELLOW") };
		V.Add(Ridge);

		FVehicleSpec Viper;
		Viper.Name = TEXT("SAND VIPER");
		Viper.ClassLabel = TEXT("MID-ENGINE DUNE BUGGY");
		Viper.Tagline = TEXT("Featherweight frame, razor turn-in, brutal boost surge.");
		Viper.BodyAsset = TEXT("/Game/FuelRace/Meshes/SM_SandViper.SM_SandViper");
		Viper.WheelAsset = TEXT("/Game/FuelRace/Meshes/SM_Wheel_Viper.SM_Wheel_Viper");
		Viper.Mass = 1050.f; Viper.EngineAccel = 12.8f; Viper.BoostAccel = 8.5f; Viper.TopSpeed = 82.6f; // P23: 297 km/h
		Viper.Handling = 1.14f; Viper.Grip = 0.98f; Viper.SpringK = 37000.f; Viper.SpringC = 4000.f;
		Viper.RestLength = 0.40f; Viper.WheelRadius = 0.44f; Viper.FrontAxle = 1.35f; Viper.RearAxle = -1.30f; Viper.TrackHalf = 0.86f;
		Viper.BoostCapacity = 88.f; Viper.RollInertia = 1300.f; Viper.PitchInertia = 2100.f; Viper.YawInertia = 1600.f;
		Viper.StatAccel = TEXT("9.6"); Viper.StatSpeed = TEXT("297"); Viper.StatGrip = TEXT("8.2"); Viper.StatHandling = TEXT("9.5");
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
inline 	const FSinaiGeom& SinaiGeomFor(int32 EventIdx)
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
inline 	const FSinaiGeom& SinaiGeom()
	{
		return SinaiGeomFor(FFuelTracks::GetActiveEvent());
	}

	// Closest point on the control polyline of stage K. Returns the distance in metres; OutT is the
	// normalised position along that stage (0 = stage start, 1 = stage end).
inline 	float DistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY, float* OutT = nullptr)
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
inline 	float SinaiNearestStageM(const FSinaiGeom& G, float LX, float LY, int32& OutStage, const float* Dists, float* OutT = nullptr)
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
inline 	FLinearColor SinaiColorCore(const FSinaiGeom& G, float LX, float LY, float H, const float DRaw[FuelConst::SinaiStageCount])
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

inline 	FLinearColor SinaiColorM(float LX, float LY, float H)
	{
		const FSinaiGeom& G = SinaiGeom();
		float D[FuelConst::SinaiStageCount];
		for (int32 K = 0; K < FuelConst::SinaiStageCount; ++K) D[K] = DistToStageM(G, K, LX, LY);
		return SinaiColorCore(G, LX, LY, H, D);
	}

inline 	float SinaiGripM(float LX, float LY)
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

inline 	float SinaiMaskM(float LX, float LY)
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
inline 	float CurveDistToStageM(const FSinaiGeom& G, int32 K, float LX, float LY)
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

inline 	FSinaiHeightField& SinaiField()
	{
		static FSinaiHeightField F;
		return F;
	}

inline 	float SinaiGridCmImpl(float X, float Y)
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
inline 	float SinaiCoarseGridCmImpl(float X, float Y)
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

using namespace FuelTypesLocal;
