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

	void DrawMenuBackdrop(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawRoot(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawEvents(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM);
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