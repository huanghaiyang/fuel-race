#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "FuelPlayerController.generated.h"

class AFuelGameMode;
class UCanvas;
struct FFuelHudPainter;

UCLASS()
class FUELRACE_API AFuelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AFuelPlayerController();

	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;
	void DrawFuelHUD(UCanvas* InCanvas);

private:
	void DrawMenuBackdrop(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawRoot(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawEvents(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawRaceHud(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawFreeRideHud(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawPause(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawResults(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawMinimap(FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float Size, bool bFreeRide);
	void DrawSpeedo(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawCountdown(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawBanner(FFuelHudPainter& P, AFuelGameMode* GM);
};

UCLASS()
class FUELRACE_API AFuelHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};