#pragma once

#include "CoreMinimal.h"
#include "FuelGamepad.h"

// P17: scripted virtual XInput pad used by `-AutoDemo -AutoMode=ui` (AutoMode 5). Single inline definition in a
// named namespace so unity builds (which merge the FuelAutoDemo*.cpp translation units) do not see duplicates.
namespace FuelAutoPad
{
	struct FAutoPadPress { float T0; float Dur; uint32 Bits; };
	struct FAutoPadHold { float T0; float T1; int16 LX; int16 LY; uint8 LT; uint8 RT; };

	// Scripted virtual XInput pad for `-AutoDemo -AutoMode=ui`: navigates the whole options flow with the
	// gamepad, changes quality presets / resolution / window mode, then starts Free Ride and drives with
	// the right trigger + left stick. Everything goes through the real FFuelGamepad edge detection.
	inline FFuelPadRaw BuildAutoUiPad(float T)
	{
		static const FAutoPadPress Presses[] =
		{
			// Root: walk down to OPTIONS (index 3)
			{ 1.95f, 0.12f, 0x0002u }, { 2.40f, 0.12f, 0x0002u }, { 2.85f, 0.12f, 0x0002u },
			// A: open options
			{ 4.00f, 0.12f, 0x1000u },
			// Down 6 rows to row 6 TEXTURE CLARITY (rows: 0 preset, 1 scale, 2 shadows, 3 view, 4 fx, 5 post, 6 clarity, 7 mb, 8 resolution, 9 display, 10 vsync, 11 fps, 12 language, 13 GI, 14 reflections, 15 virtual shadows, 16 anti-aliasing, 17 reset)
			{ 4.60f, 0.12f, 0x0002u }, { 4.90f, 0.12f, 0x0002u }, { 5.20f, 0.12f, 0x0002u }, { 5.50f, 0.12f, 0x0002u }, { 5.80f, 0.12f, 0x0002u }, { 6.10f, 0.12f, 0x0002u },
			// Texture clarity 4K -> 2K -> 1K (UI03 shows the 1K tier on HIGH), then 1K -> 2K -> 4K
			{ 6.50f, 0.12f, 0x0004u }, { 6.90f, 0.12f, 0x0004u },
			{ 7.70f, 0.12f, 0x0008u }, { 8.10f, 0.12f, 0x0008u },
			// Back up to row 0 QUALITY PRESET
			{ 8.50f, 0.12f, 0x0001u }, { 8.80f, 0.12f, 0x0001u }, { 9.10f, 0.12f, 0x0001u }, { 9.40f, 0.12f, 0x0001u }, { 9.70f, 0.12f, 0x0001u }, { 10.00f, 0.12f, 0x0001u },
			// PRESET HIGH -> MEDIUM -> LOW
			{ 10.50f, 0.12f, 0x0004u }, { 10.90f, 0.12f, 0x0004u },
			// LOW -> MEDIUM -> HIGH -> ULTRA
			{ 12.70f, 0.12f, 0x0008u }, { 13.10f, 0.12f, 0x0008u }, { 13.50f, 0.12f, 0x0008u },
			// Row 1 RESOLUTION SCALE: 100 -> 90 -> 100
			{ 15.20f, 0.12f, 0x0002u }, { 15.60f, 0.12f, 0x0004u }, { 16.00f, 0.12f, 0x0008u },
			// Down 7 rows to row 8 RENDER RESOLUTION
			{ 16.40f, 0.12f, 0x0002u }, { 16.70f, 0.12f, 0x0002u }, { 17.00f, 0.12f, 0x0002u }, { 17.30f, 0.12f, 0x0002u }, { 17.60f, 0.12f, 0x0002u }, { 17.90f, 0.12f, 0x0002u }, { 18.20f, 0.12f, 0x0002u },
			// Resolution 2560x1440 -> 1920x1080
			{ 18.60f, 0.12f, 0x0004u },
			// Down to row 9 DISPLAY MODE: BORDERLESS -> WINDOWED
			{ 19.00f, 0.12f, 0x0002u }, { 19.40f, 0.12f, 0x0008u },
			// ... -> BORDERLESS
			{ 21.20f, 0.12f, 0x0004u },
			// ---- Advanced rendering rows (13..16) + reset (17): walk down 7 rows so rows 5..16 are in the scroll window (UI12)
			{ 22.20f, 0.12f, 0x0002u }, { 22.55f, 0.12f, 0x0002u }, { 22.90f, 0.12f, 0x0002u }, { 23.25f, 0.12f, 0x0002u },
			{ 23.60f, 0.12f, 0x0002u }, { 23.95f, 0.12f, 0x0002u }, { 24.30f, 0.12f, 0x0002u },
			// Down to row 17 RESET, then back up to row 16 ANTI-ALIASING: HIGH -> LOW -> OFF (0x0004)
			{ 25.10f, 0.12f, 0x0002u }, { 25.50f, 0.12f, 0x0001u }, { 26.00f, 0.12f, 0x0004u }, { 26.40f, 0.12f, 0x0004u },
			// Row 15 VIRTUAL SHADOW MAPS: A toggles OFF
			{ 26.80f, 0.12f, 0x0001u }, { 27.30f, 0.12f, 0x1000u },
			// Row 14 LUMEN REFLECTIONS: HIGH -> LOW -> OFF
			{ 27.70f, 0.12f, 0x0001u }, { 28.10f, 0.12f, 0x0004u }, { 28.50f, 0.12f, 0x0004u },
			// Row 13 LUMEN GI: HIGH -> LOW -> OFF  (UI13 shows all four advanced features OFF, preset -> CUSTOM)
			{ 28.90f, 0.12f, 0x0001u }, { 29.30f, 0.12f, 0x0004u }, { 29.70f, 0.12f, 0x0004u },
			// Down 4 rows to 17 RESET, A restores every default (HIGH preset, full GI / reflections / VSM / TSR)
			{ 31.40f, 0.12f, 0x0002u }, { 31.75f, 0.12f, 0x0002u }, { 32.10f, 0.12f, 0x0002u }, { 32.45f, 0.12f, 0x0002u },
			{ 32.90f, 0.12f, 0x1000u },
			// B: back to root
			{ 34.10f, 0.12f, 0x2000u },
			// Up to FREE RIDE (index 1)
			{ 34.70f, 0.12f, 0x0001u }, { 35.05f, 0.12f, 0x0001u },
			// A: start free ride
			{ 36.20f, 0.12f, 0x1000u },
			// Drive: X nitro, A handbrake, Y camera, START pause/menu
			{ 38.10f, 0.70f, 0x4000u },
			{ 40.10f, 0.35f, 0x1000u },
			{ 41.70f, 0.12f, 0x8000u },
			{ 42.30f, 0.12f, 0x0010u },
			// Back at root (FREE RIDE selected): up to EVENTS, open, start Sinai Event 0
			{ 44.20f, 0.12f, 0x0001u },
			{ 44.65f, 0.12f, 0x1000u },
			{ 45.80f, 0.12f, 0x1000u },
			// START pauses the race; D-pad down to GRAPHICS & DISPLAY; A opens options over the paused race
			{ 51.50f, 0.12f, 0x0010u },
			{ 53.50f, 0.12f, 0x0002u },
			{ 53.95f, 0.12f, 0x0002u },
			{ 54.50f, 0.12f, 0x1000u },
			{ 56.30f, 0.12f, 0x2000u },
			// START resumes the race
			{ 57.20f, 0.12f, 0x0010u },
		};
		static const FAutoPadHold Holds[] =
		{
			{ 36.90f, 41.30f, 0, 0, 0, 255 },
			{ 37.90f, 38.50f, 14000, 0, 0, 255 },
			{ 39.30f, 39.80f, -9000, 0, 0, 255 },
			{ 39.90f, 40.40f, 6000, 0, 0, 255 },
		};
		FFuelPadRaw R;
		R.bConnected = true;
		for (const FAutoPadPress& P : Presses)
		{
			if (T >= P.T0 && T < P.T0 + P.Dur) R.Buttons |= P.Bits;
		}
		for (const FAutoPadHold& H : Holds)
		{
			if (T >= H.T0 && T < H.T1)
			{
				R.ThumbLX = H.LX;
				R.ThumbLY = H.LY;
				R.LeftTrigger = FMath::Max(R.LeftTrigger, H.LT);
				R.RightTrigger = FMath::Max(R.RightTrigger, H.RT);
			}
		}
		return R;
	}
}
