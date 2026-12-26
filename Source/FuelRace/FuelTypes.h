#pragma once

#include "CoreMinimal.h"
#include "FuelTypes.generated.h"

UENUM(BlueprintType)
enum class EFuelWeather : uint8
{
	Clear,
	Sandstorm,
	Thunder,
	Blizzard
};

UENUM(BlueprintType)
enum class EFuelFlow : uint8
{
	Menu,
	Countdown,
	Racing,
	Paused,
	Results,
	FreeRide,
	/** P5: resource loading / world build pipeline (loading screen). Only entered when the player commits to play. */
	Loading
};

UENUM(BlueprintType)
enum class EFuelBiome : uint8
{
	Hub,
	Dunes,
	Canyon,
	Basalt,
	Alpine,
	// Sinai desert rally raid zones (SS1 .. SS10)
	SinaiStart,
	SinaiDunes,
	SinaiCanyon,
	SinaiCoast,
	SinaiWadi,
	SinaiSalt,
	SinaiMountain,
	SinaiMaze,
	SinaiGravel,
	SinaiCity
};

USTRUCT(BlueprintType)
struct FVehicleSpec
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() FString ClassLabel;
	UPROPERTY() FString Tagline;
	UPROPERTY() FString BodyAsset;
	UPROPERTY() FString WheelAsset;
	UPROPERTY() float Mass = 1400.f;
	UPROPERTY() float EngineAccel = 11.f;
	UPROPERTY() float BoostAccel = 7.f;
	UPROPERTY() float TopSpeed = 56.f;
	UPROPERTY() float Handling = 1.f;
	UPROPERTY() float Grip = 1.f;
	UPROPERTY() float SpringK = 46000.f;
	UPROPERTY() float SpringC = 4800.f;
	UPROPERTY() float RestLength = 0.42f;
	UPROPERTY() float WheelRadius = 0.46f;
	UPROPERTY() float FrontAxle = 1.55f;
	UPROPERTY() float RearAxle = -1.50f;
	UPROPERTY() float TrackHalf = 0.92f;
	UPROPERTY() float BoostCapacity = 100.f;
	UPROPERTY() float RollInertia = 1800.f;
	UPROPERTY() float PitchInertia = 3000.f;
	UPROPERTY() float YawInertia = 2300.f;
	UPROPERTY() FString StatAccel;
	UPROPERTY() FString StatSpeed;
	UPROPERTY() FString StatGrip;
	UPROPERTY() FString StatHandling;
	UPROPERTY() TArray<FLinearColor> Colors;
	UPROPERTY() TArray<FString> ColorNames;
};

USTRUCT(BlueprintType)
struct FFuelEventDef
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() FString Subtitle;
	UPROPERTY() FString Description;
	UPROPERTY() EFuelWeather Weather = EFuelWeather::Clear;
	UPROPERTY() int32 Laps = 1;
	UPROPERTY() float ParGold = 120.f;
	UPROPERTY() float ParSilver = 140.f;
	UPROPERTY() float ParBronze = 165.f;
	UPROPERTY() float RewardGold = 3000.f;
	UPROPERTY() FLinearColor Accent = FLinearColor(1.f, 0.35f, 0.05f);
	UPROPERTY() FString WeatherName;
	// Closed Catmull-Rom control loop in metres (X east, Y north).
	// Open events (bOpen) use a plain Catmull-Rom chain: control 0 is the start, the last control is the finish.
	TArray<FVector2D> ControlMeters;
	// Open point-to-point rally event: no lap wrap, progress runs from the start grid to the finish line.
	bool bOpen = false;
	float GateRadiusCm = 3600.f;
	// Control indices carrying a gate, in driving order. The final entry is the finish line.
	TArray<int32> GateControls;
	// Stage display names ("SS1 · ...") for open events.
	TArray<FString> StageNames;
};

struct FTrackData
{
	TArray<FVector> Samples;       // cm, world XYZ including carved height
	TArray<FVector> SampleDirs;    // unit XY tangent
	TArray<float> SampleDistances; // cumulative metres
	TArray<int32> ControlToSample;
	float LengthMeters = 0.f;
};

namespace FuelConst
{
	constexpr float WorldHalfCm = 130000.f;
	constexpr float PlayHalfCm = 111000.f;
	constexpr int32 TerrainCells = 300;
	constexpr int32 VistaCount = 12;
	constexpr float HubGroundOffsetCm = 860.f;

	// Sinai desert rally map (Event 0). Local metres (lx, ly) -> world cm (SinaiOriginXCm + lx*100, ly*100).
	// 40 km x 40 km open desert: the origin sits far enough east that the whole square (including the
	// south-west Red Sea shelf) stays clear of Prime Ridge and satisfies IsSinaiX().
	constexpr float SinaiOriginXCm = 2200000.f;   // 22 km east of world origin
	constexpr float SinaiHalfCm = 2000000.f;      // 40 km x 40 km terrain (local lx, ly in [-20000, 20000] m)
	constexpr float SinaiPlayHalfCm = 1990000.f;  // drivable half extent (rim wall sits inside this)
	constexpr int32 SinaiTerrainCells = 2048;     // 2049^2 verts (~19.5 m cells == Content/Data/SinaiHeight.bin nodes)
	constexpr float SinaiThresholdXCm = 160000.f; // world X above this belongs to the Sinai map
	constexpr int32 SinaiStageCount = 10;
	// Dev QA matrix on the 40 km Sinai map: 1 km cells, columns A..AN (local lx -20000..20000 m),
	// rows 1..40 (row 1 = north, ly 19000..20000 m down to row 40 = ly -20000..-19000 m).
	constexpr int32 SinaiGridCols = 40;
	constexpr int32 SinaiGridRows = 40;
	constexpr float SinaiGridCellCm = 100000.f;
	constexpr float SinaiGridMinLxM = -20000.f;
	constexpr float SinaiGridMaxLyM = 20000.f;
}

namespace FFuelTerrain
{
	float RawHeightCm(float X, float Y);
	float HeightCm(float X, float Y);
	FVector NormalAt(float X, float Y);
	FLinearColor ColorAt(float X, float Y);
	float TrackMaskAt(float X, float Y);
	float GripAt(float X, float Y);
	float SnowAmountAt(float X, float Y);
	EFuelBiome BiomeAt(float X, float Y);
	FString BiomeName(EFuelBiome Biome);
	float WaterLevelCm();

	// ---- Sinai rally map helpers (all coordinates are world cm unless prefixed Local, which use local metres) ----
	bool IsSinaiX(float X);
	float SinaiRawHeightCm(float X, float Y);
	// Height of the rendered Sinai terrain mesh (piecewise-linear 451x451 grid) at world cm (X, Y). Ribbons,
	// ground overlays and props use this so they sit flush on the visible triangles instead of the analytic surface.
	float SinaiMeshHeightCm(float X, float Y);
	FLinearColor SinaiColorAt(float X, float Y);
	// Seven surface blend weights packed for M_SinaiTerrain: Dune, Coast, Canyon, Wadi, Salt, Gravel, Rubble.
	void SinaiLayerWeightsAt(float X, float Y, float OutW[7]);
	/** P28: sabkha / salt-crust weight (0..1) used by the scatter streamer: the salt pan around the SS6 stage line
	 *  (same 125..195 m falloff as layer 4 of SinaiWeightsCore) carries no plants and only sparse rocks / giant rocks;
	 *  the edge fades out smoothly over that 70 m band. */
	float SinaiSaltWeight(float X, float Y);
	// P8: fused per-vertex sample for terrain baking — layer weights + colour from a single 10-stage distance pass.
	// Thread-safe once the game thread has called SinaiLayerWeightsAt/SinaiColorAt once (lazy geometry warm-up).
	void SinaiVertexAt(float X, float Y, float OutW[7], FLinearColor& OutColor);
	float SinaiGripAt(float X, float Y);
	float SinaiTrackMaskAt(float X, float Y);
	FString SinaiSurfaceName(float X, float Y);
	float SinaiRoadHalfWidthCm(int32 StageIdx);
	void SinaiNearest(float X, float Y, int32& OutStage, float& OutDistCm);
	FVector SinaiLocalToWorldCm(float LX, float LY, float ZCm = 0.f);
	FVector2D SinaiWorldToLocalM(const FVector& WorldCm);
	// Dev QA matrix helpers: cell id ("Q10") of a world point, and the centre (world cm) of a cell id.
	FString SinaiGridNameCm(float X, float Y);
	bool SinaiGridCenterCm(const FString& CellName, float& OutX, float& OutY);
}

namespace FFuelTracks
{
	void EnsureInit();
	const FTrackData& Get(int32 EventIdx);
	// Event whose Sinai geometry drives stage samplers / terrain layer lookups (set by AFuelGameMode::StartEvent).
	void SetActiveEvent(int32 EventIdx);
	int32 GetActiveEvent();
	bool IsSinaiEvent(int32 EventIdx);
	int32 NearestSampleIndex(int32 EventIdx, const FVector& Pos);
	FVector ControlPosCm(int32 EventIdx, int32 ControlIdx);
	FVector ControlDir(int32 EventIdx, int32 ControlIdx);
	FVector RoutePointCm(int32 EventIdx, int32 ControlIdx, float Fraction);
	bool IsOpen(int32 EventIdx);
	int32 GateCount(int32 EventIdx);
	int32 GateControl(int32 EventIdx, int32 GateIdx);
}

namespace FFuelEvents
{
	const TArray<FFuelEventDef>& All();
	const FFuelEventDef& Get(int32 Index);
	int32 Count();
}

namespace FFuelVehicles
{
	const TArray<FVehicleSpec>& All();
	const FVehicleSpec& Get(int32 Index);
	int32 Count();
}

namespace FFuelText
{
	FString WeatherName(EFuelWeather Weather);
	FString FormatTime(float Seconds);
	// "SS3 · ROCK CANYON" style stage label for the Sinai event (clamped 0..9).
	FString StageName(int32 StageIdx);
}

// ============================================================================================
// P16: Vehicle tuning (garage setup), modular part slots, and pre-event environment setup
// ============================================================================================
struct FVehicleTuning;
namespace FuelTune
{
	constexpr int32 NumSliders = 8;
	constexpr float DefaultNorm = 0.5f;

	enum ESlider
	{
		Power = 0,     // EngineAccel multiplier            0.85 .. 1.15
		TopSpeed,      // TopSpeed multiplier (final drive) 0.92 .. 1.08
		Grip,          // tyre grip multiplier              0.85 .. 1.15
		Steering,      // steering lock / handling          0.85 .. 1.15
		RideHeight,    // rest length offset                -3.0 .. +3.0 cm
		SpringRate,    // spring rate multiplier            0.80 .. 1.30
		AntiRoll,      // anti-roll bar multiplier          0.70 .. 1.40
		Boost,         // nitro boost multiplier            0.85 .. 1.15
		Count
	};

	/** Normalised slider value (0..1, 0.5 = stock) -> physical value: a multiplier, or cm for RideHeight. */
	float ValueFromNorm(int32 Idx, float Norm);
	/** Normalised slider value (0..1) -> signed display ratio (-1..+1) around the stock centre. */
	float DeltaFromNorm(int32 Idx, float Norm);
	/** Normalised slider value -> percentage shown in the UI (e.g. 1.07 -> "107%", RideHeight -> "+1.5 cm"). */
	FString FormatNorm(int32 Idx, float Norm);
	/** Localised slider row name. */
	FString SliderName(int32 Idx);

	int32 PresetCount();
	FString PresetName(int32 PresetIdx);
	/** Normalised values for one preset (8 entries). */
	void PresetValues(int32 PresetIdx, float Out[NumSliders]);
	/** True when the 8 normalised values equal a preset's values. */
	int32 MatchPreset(const float* Norms);

	/** Decodes the 8 normalised sliders + equipped aero pack option into physical modifiers. */
	FVehicleTuning DecodeTuning(const float* Norms, int32 AeroOption);
	/** Resizes / clamps the persisted tuning (3 x 8) and part option (3 x 6) arrays. */
	void NormalizeTuningArrays(TArray<float>& VehicleTune, TArray<int32>& VehicleParts, int32 VehicleCount);
}

/** Physical modifiers decoded from the garage tuning sliders (+ equipped part packs). */
struct FVehicleTuning
{
	float Power = 1.f;
	float TopSpeed = 1.f;
	float Grip = 1.f;
	float Steering = 1.f;
	float RideHeightCm = 0.f;
	float SpringRate = 1.f;
	float AntiRoll = 1.f;
	float Boost = 1.f;
	// derived
	float SpringCDamp = 1.f;
	float MassScale = 1.f;
};

namespace FuelParts
{
	enum ESlot
	{
		Engine = 0,     // stock engine (level = upgrade lv)
		Tires,          // stock tyres (level = upgrade lv)
		Nitro,          // stock nitrous (level = upgrade lv)
		Suspension,     // factory long-travel kit
		AeroKit,        // roof kit / wing: 0 = stock pack, 1 = lightweight (stripped, -18 kg)
		BodyKit,        // factory bodywork (reserved for future body kits)
		Count
	};

	int32 OptionCount(int32 Slot);
	FString SlotName(int32 Slot);
	FString OptionName(int32 Slot, int32 Option);
	FString OptionDesc(int32 Slot, int32 Option);
	/** True when the slot maps to an existing upgrade track (Engine/Tires/Nitro) and can be levelled in the garage. */
	int32 UpgradeTrackForSlot(int32 Slot);

	/** Modular part mesh slots loaded per vehicle (SM_<Car>_<Slot>). Must mirror the Blender PartProxy slots. */
	int32 MeshSlotCount();
	const TCHAR* MeshSlotName(int32 MeshSlotIndex);
	/** Index of the removable accessory slot inside MeshSlotCount() (hide it for the lightweight aero pack). */
	int32 AccessoryMeshSlot();
}

/** P16: pre-event environment override edited on the Event Setup screen (persisted in the save game). */
struct FFuelEventEnv
{
	bool bCustom = false;          // false: follow the event's signature hour & weather
	float Hour = 8.4f;             // 0..24
	EFuelWeather Weather = EFuelWeather::Clear;
	float CloudBias = 0.f;         // -0.4 .. +0.5 added to the weather's cloud coverage
	float WindScale = 1.f;         // 0.5 .. 1.5
	int32 Tornado = 1;             // 0 off, 1 standard, 2 strong
	float TimeScale = 1.f;         // P28: day-cycle speed multiplier (0 = frozen clock, 1 = normal 24 min day, up to 32x)
};

namespace FuelEnv
{
	int32 TornadoModeCount();
	FString TornadoModeName(int32 Mode);
	/** "08:24" style clock text for the Event Setup row. */
	FString FormatHour(float Hour);
	/** Localised day-phase label (DAWN / MORNING / MIDDAY / AFTERNOON / DUSK / NIGHT). */
	FString PhaseName(float Hour);
	/** P28: Event Setup "TIME SPEED" steps (0x paused, 1x … 32x) for the day-cycle multiplier. */
	int32 TimeScaleStepCount();
	float TimeScaleStep(int32 Index);
	int32 TimeScaleStepIndex(float Scale);
	FString TimeScaleName(float Scale);
}