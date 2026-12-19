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
	FreeRide
};

UENUM(BlueprintType)
enum class EFuelBiome : uint8
{
	Hub,
	Dunes,
	Canyon,
	Basalt,
	Alpine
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
	TArray<FVector2D> ControlMeters;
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
}

namespace FFuelTracks
{
	void EnsureInit();
	const FTrackData& Get(int32 EventIdx);
	int32 NearestSampleIndex(int32 EventIdx, const FVector& Pos);
	FVector ControlPosCm(int32 EventIdx, int32 ControlIdx);
	FVector ControlDir(int32 EventIdx, int32 ControlIdx);
	FVector RoutePointCm(int32 EventIdx, int32 ControlIdx, float Fraction);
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
}