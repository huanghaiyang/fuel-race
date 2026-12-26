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
	// Streamed texture clarity (max texture resolution actually sampled): 0 = 1K, 1 = 2K, 2 = 4K (default)
	UPROPERTY() int32 TextureClarity = 2;
	// P27 vehicle-only quality tier (independent of the world preset): 0 LOW, 1 MEDIUM, 2 HIGH (default), 3 ULTRA
	// -> vehicle mesh shadow casting, headlight shadow casting, wheel dust / gravel / grain emission budget
	UPROPERTY() int32 VehicleQuality = 2;
	UPROPERTY() int32 ResolutionScale = 100;      // r.ScreenPercentage, 50..100
	UPROPERTY() int32 MotionBlur = 1;             // 0 off, 1 on
	// Advanced rendering rows (each independently adjustable, level 0 = OFF):
	// 0 OFF, 1 LOW, 2 HIGH, 3 EPIC  -> sg.GlobalIlluminationQuality / r.Lumen.DiffuseIndirect.Allow
	UPROPERTY() int32 GIQuality = 2;
	// 0 OFF, 1 LOW (SSR only), 2 HIGH, 3 EPIC -> sg.ReflectionQuality / r.Lumen.Reflections.Allow
	UPROPERTY() int32 ReflectionQuality = 2;
	// 0 OFF (cascaded shadow maps), 1 ON (virtual shadow maps) -> r.Shadow.Virtual.Enable
	UPROPERTY() int32 VirtualShadows = 1;
	// 0 OFF (no AA), 1 LOW, 2 HIGH, 3 EPIC (TSR) -> sg.AntiAliasingQuality + r.AntiAliasingMethod
	UPROPERTY() int32 AntiAliasingQuality = 2;
	UPROPERTY() int32 ResolutionIndex = 3;        // index into FFuelGraphics::Resolutions()
	UPROPERTY() int32 WindowMode = 1;             // 0 FULLSCREEN, 1 BORDERLESS, 2 WINDOWED
	UPROPERTY() int32 VSync = 1;
	UPROPERTY() int32 FrameRateLimit = 0;         // 0 = unlimited
	UPROPERTY() int32 GraphicsVersion = 0;        // < 4 means the profile predates the advanced rendering rows (GI / reflections / VSM / AA)
	// UI language (see FuelLoc.h): 0 = English, 1 = Simplified Chinese (default). P17: the game defaults to
	// Simplified Chinese; the saved value is only honoured once the player has explicitly picked a language
	// in Options (bLangChosen), so legacy profiles that never made that choice (or were stamped by QA tours) stay ZH.
	UPROPERTY() int32 Language = 1;
	UPROPERTY() bool bLangChosen = false;

	// ----- P1: driving / gameplay options (also edited from the Options screen) -----
	UPROPERTY() float FOV = 82.f;              // camera field of view, 70..100
	UPROPERTY() float SteerSensitivity = 1.0f; // 0.6..1.4
	UPROPERTY() float GamepadDeadzone = 0.16f; // stick dead-zone 0.08..0.28
	UPROPERTY() float RumbleIntensity = 1.0f;  // 0..1
	UPROPERTY() int32 DriveAssist = 1;         // 0 OFF, 1 ON
	UPROPERTY() int32 ShowFPS = 1;             // 0 OFF, 1 ON
	UPROPERTY() int32 Difficulty = 1;          // 0 EASY, 1 NORMAL, 2 HARD
	// ----- P1/P2: progression, splits & local leaderboards -----
	UPROPERTY() TArray<float> StageBests;      // best split (s) for each Sinai stage SS1..SS10, -1 = unset
	UPROPERTY() TArray<float> TopTimes;        // local top-5 finish times on the Sinai rally, ascending
	UPROPERTY() TArray<int32> Upgrades;        // 3 vehicles x 3 parts (engine / tyres / nitro), level 0..3
	UPROPERTY() int32 FreeRideSprintBest = 0;  // most caches secured in a single 90 s free-ride sprint
	UPROPERTY() float MusicVolume = 0.8f;

	// ----- P16: garage tuning, modular part packs and pre-event environment setup -----
	// Normalised tuning sliders: 3 vehicles x FuelTune::NumSliders entries, 0.5 = stock centre.
	UPROPERTY() TArray<float> VehicleTune;
	// Equipped part option index per FuelParts slot: 3 vehicles x FuelParts::Count entries (0 = stock).
	UPROPERTY() TArray<int32> VehicleParts;
	// Pre-event environment override edited on the Event Setup screen (follows the event signature when bEnvCustom = false).
	UPROPERTY() bool bEnvCustom = false;
	UPROPERTY() float EnvHour = 8.4f;
	UPROPERTY() int32 EnvWeather = 0;
	UPROPERTY() float EnvCloudBias = 0.f;
	UPROPERTY() float EnvWindScale = 1.f;
	UPROPERTY() int32 EnvTornado = 1;
	UPROPERTY() float EnvTimeScale = 1.f;   // P28: day-cycle speed multiplier set on the Event Setup screen
};