#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "Engine/Engine.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"
#include "FuelHudInternal.h"


// Bottom-of-screen control legend. Caps are keycaps for keyboard/mouse or Xbox glyph labels (A / B / RT / LS ...).
void AFuelPlayerController::DrawLegend(const FFuelHudPainter& P, float X, float Y, const TArray<FLegendEntry>& Items, bool bLastPrimary) const
{
	// P15: one glass pill holding rounded keycaps + labels.
	const float Total = LegendWidth(P, Items);
	P.SoftShadow(X - 20.f, Y - 10.f, Total + 40.f, 46.f, 23.f, 12.f, 0.40f);
	P.RoundFill(X - 20.f, Y - 10.f, Total + 40.f, 46.f, 23.f, FLinearColor(0.075f, 0.09f, 0.125f, 0.62f), FLinearColor(0.015f, 0.02f, 0.032f, 0.76f), true);
	P.RoundStroke(X - 20.f, Y - 10.f, Total + 40.f, 46.f, 23.f, 1.2f, WithA(HC::Paper, 0.24f), WithA(HC::Paper, 0.06f));
	float CX = X;
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		CX = KeyCap(P, CX, Y, Items[i].Cap);
		const FString Label = FFuelLoc::T(Items[i].Label);
		const FLinearColor Col = (bLastPrimary && i == Items.Num() - 1) ? HC::Paper : WithA(HC::Paper, 0.70f);
		P.Text(Label, CX + 4.f, Y + 6.f, 12.f, Col, 6, 0, 1.f, 0.5f);
		CX += P.TextW(Label, 12, 6) + 26.f;
	}
}

AFuelPlayerController::AFuelPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShowMouseCursor = false;
}

void AFuelPlayerController::BeginPlay()
{
	Super::BeginPlay();
	bShowMouseCursor = false;
	FInputModeGameOnly Mode;
	SetInputMode(Mode);
}

void AFuelHUD::DrawHUD()
{
	Super::DrawHUD();
	AFuelPlayerController* PC = Cast<AFuelPlayerController>(PlayerOwner);
	if (PC && Canvas) PC->DrawFuelHUD(Canvas);
}

void AFuelPlayerController::DrawFuelHUD(UCanvas* InCanvas)
{
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !InCanvas) return;
	FFuelHudPainter P;
	P.Init(InCanvas);
	// P2: sun / moon discs projected from the world lighting state (follows the 24h clock + weather)
	// P27: sun / moon are now rendered by the M_FuelCelestial post-process blendable (limb-darkened sun, phased moon,
	// terrain-occluded via depth mask) — the old flat 2D HUD discs read as fake and are no longer drawn.
	// if (GM->Flow != EFuelFlow::Results) DrawCelestial(P, GM);

	switch (GM->Flow)
	{
	case EFuelFlow::Menu:
		// P5: no world has been built yet on the interactive title screens -> pure canvas desert-dusk backdrop.
		if (!GM->World) DrawTitleBackdrop(P, GM);
		DrawMenuBackdrop(P, GM);
		if (GM->Page == EFuelPage::Events) DrawEvents(P, GM);
		else if (GM->Page == EFuelPage::Locations) DrawLocations(P, GM);
		else if (GM->Page == EFuelPage::Garage) DrawGarage(P, GM);
		else if (GM->Page == EFuelPage::Tune) DrawTune(P, GM);
		else if (GM->Page == EFuelPage::Parts) DrawParts(P, GM);
		else if (GM->Page == EFuelPage::EventEnv) DrawEventEnv(P, GM);
		else if (GM->Page == EFuelPage::Options) DrawOptions(P, GM);
		else DrawRoot(P, GM);
		break;
	case EFuelFlow::Loading:
		DrawLoading(P, GM);
		break;
	case EFuelFlow::Countdown:
		// P7: while the entry gate is still draining the start-grid view, the loading screen stays on top and the
		// 3-2-1 countdown is NOT shown (it only begins once bCountdownArmed == true).
		if (GM->IsCountdownWarmup()) DrawLoading(P, GM);
		else { DrawRaceHud(P, GM); DrawCountdown(P, GM); }
		break;
	case EFuelFlow::Racing:
		DrawRaceHud(P, GM);
		DrawBanner(P, GM);
		break;
	case EFuelFlow::Paused:
		DrawRaceHud(P, GM);
		if (GM->Page == EFuelPage::Options) DrawOptions(P, GM);
		else DrawPause(P, GM);
		break;
	case EFuelFlow::Results:
		DrawResults(P, GM);
		break;
	case EFuelFlow::FreeRide:
		DrawFreeRideHud(P, GM);
		DrawBanner(P, GM);
		break;
	}
#if !UE_BUILD_SHIPPING
	// Dev QA grid readout: the id (A1..S20) of the 100 m cell the car is in, drawn small under the stage header so
	// every screenshot self-identifies without any world-space text blocking the view.
	if (GM->World && GM->World->IsDevGridVisible() && GM->World->IsWorldBuilt() && GM->Player && (GM->Flow == EFuelFlow::Racing || (GM->Flow == EFuelFlow::Countdown && GM->IsCountdownArmed()) || GM->Flow == EFuelFlow::FreeRide))
	{
		const FVector CarCm = GM->Player->GetActorLocation();
		const FString Info = FString::Printf(TEXT("[DEV GRID] CELL %s   X=%.0f m  Y=%.0f m   (FuelGrid 0 hides)"),
			*FFuelTerrain::SinaiGridNameCm(CarCm.X, CarCm.Y), CarCm.X * 0.01f, CarCm.Y * 0.01f);
		P.Text(Info, 24.f, 252.f, 14.f, FLinearColor(0.25f, 0.95f, 1.f), 3, 0, 1.5f, 0.8f);
	}
#endif
}
