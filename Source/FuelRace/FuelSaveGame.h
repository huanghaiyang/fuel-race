#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FuelSaveGame.generated.h"

UCLASS()
class FUELRACE_API UFuelSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 SelectedVehicle = 0;
	UPROPERTY() int32 SelectedColor = 0;
	UPROPERTY() int32 Credits = 0;
	UPROPERTY() TArray<float> BestTimes;
	UPROPERTY() TArray<int32> Medals;
	UPROPERTY() int32 CollectedMask = 0;
	UPROPERTY() float FreeRideDistance = 0.f;

	// ----- Graphics / display options (see FuelGraphics.h) -----
	// QualityPreset: 0 LOW, 1 MEDIUM, 2 HIGH, 3 ULTRA, 4 CUSTOM
	UPROPERTY() int32 QualityPreset = 2;
	// Baseline level used for the engine groups that are not exposed as individual rows (GI, reflections, AA, textures, foliage, shading).
	UPROPERTY() int32 BaseQuality = 2;
	UPROPERTY() int32 ShadowQuality = 2;
	UPROPERTY() int32 ViewDistanceQuality = 2;
	UPROPERTY() int32 EffectsQuality = 2;
	UPROPERTY() int32 PostProcessQuality = 2;
	UPROPERTY() int32 ResolutionScale = 100;      // r.ScreenPercentage, 50..100
	UPROPERTY() int32 MotionBlur = 1;             // 0 off, 1 on
	UPROPERTY() int32 ResolutionIndex = 3;        // index into FFuelGraphics::Resolutions()
	UPROPERTY() int32 WindowMode = 1;             // 0 FULLSCREEN, 1 BORDERLESS, 2 WINDOWED
	UPROPERTY() int32 VSync = 1;
	UPROPERTY() int32 FrameRateLimit = 0;         // 0 = unlimited
	UPROPERTY() int32 GraphicsVersion = 0;        // < 2 means the profile predates the language row
	// UI language (see FuelLoc.h): -1 = follow the system locale, 0 = English, 1 = Simplified Chinese
	UPROPERTY() int32 Language = -1;
};