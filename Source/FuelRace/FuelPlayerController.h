#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "FuelGamepad.h"
#include "FuelPlayerController.generated.h"

class AFuelGameMode;
class UCanvas;
struct FFuelHudPainter;

/** One entry of a bottom-of-screen control legend (keycap / Xbox glyph + action label). */
struct FLegendEntry
{
	FString Cap;
	FString Label;
};

UCLASS()
class FUELRACE_API AFuelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AFuelPlayerController();

	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;
	void DrawFuelHUD(UCanvas* InCanvas);

	// ---- Dev console helpers (non-shipping QA; the grid matrix is laid out as 100 m cells A1..S20) ----
	/** Teleport the player car onto a QA-grid cell, e.g. `FuelCell Q10` or `FuelCell Q10 90` (heading override, degrees). */
	UFUNCTION(Exec)
	void FuelCell(const FString& CellName, float YawDeg = 0.f);
	/** Show / hide the dev QA grid matrix and its cell labels: `FuelGrid 0` / `FuelGrid 1`. */
	UFUNCTION(Exec)
	void FuelGrid(int32 Show = 1);

	/** True while the XInput gamepad was the last device used (HUD switches its button prompts accordingly). */
	bool bUsingGamepad = false;
	/** Smoothed frame-rate / frame-time readout shown on the options page. */
	float SmoothedFPS = 60.f;
	float SmoothedFrameMs = 16.6f;
	const FFuelGamepad& GetGamepad() const { return Pad; }

private:
	FFuelGamepad Pad;
	void UpdatePadFeedback(float Dt);
	void DrawLegend(const FFuelHudPainter& P, float X, float Y, const TArray<FLegendEntry>& Items, bool bLastPrimary = false) const;

	// P5: procedural, asset-free title backdrop drawn while GM->World is still nullptr (the title menu no
	// longer builds the 3D world), plus the resource loading screen (EFuelFlow::Loading).
	void DrawTitleBackdrop(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawLoading(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawMenuBackdrop(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawRoot(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawEvents(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawLocations(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawCelestial(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM);
	// P16: garage tuning workshop / parts bin / pre-event environment setup screens
	void DrawTune(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawParts(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawEventEnv(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawOptions(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawRaceHud(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawFreeRideHud(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawPause(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawResults(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawMinimap(FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float Size, bool bFreeRide);
	void DrawSpeedo(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawCountdown(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawBanner(FFuelHudPainter& P, AFuelGameMode* GM);

	// Rumble bookkeeping
	float RumbleLow = 0.f;
	float RumbleHigh = 0.f;
	float RumbleImpulseLow = 0.f;
	float RumbleImpulseHigh = 0.f;
	float PrevAirTime = 0.f;
	float PrevFwdSpeed = 0.f;
	float LastCheckpointFlash = 0.f;
};

UCLASS()
class FUELRACE_API AFuelHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};