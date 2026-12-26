#pragma once

#include "CoreMinimal.h"

class UFuelSaveGame;

/**
 * Graphics / display options for FUEL: AFTERBURN.
 *
 * Settings live in UFuelSaveGame so they persist with the profile. Apply() pushes them into
 * UGameUserSettings / Scalability (real engine scalability groups: Lumen GI + reflections, virtual
 * shadow maps, TSR history quality, view distance, effects, post processing, texture streaming),
 * the resolution scale (r.ScreenPercentage), vsync, frame-rate cap, motion blur, the render
 * resolution and the window mode - everything takes effect immediately at runtime.
 */
namespace FFuelGraphics
{
	enum ERow
	{
		RowPreset = 0,
		RowResolutionScale,
		RowShadows,
		RowViewDistance,
		RowEffects,
		RowPostProcess,
		RowTextureClarity,
		// P27: vehicle-only quality tier, adjusted independently of the world preset (see AFuelVehicle::ApplyVehicleQuality)
		RowVehicleQuality,
		RowMotionBlur,
		RowResolution,
		RowWindowMode,
		RowVSync,
		RowFrameRateLimit,
		RowLanguage,
		// Advanced rendering rows: every one of these can be adjusted on its own and switched fully OFF.
		RowGI,
		RowReflections,
		RowVirtualShadows,
		RowAntiAliasing,
		// P1 driving / gameplay rows (stored in the same profile, applied live while driving).
		RowFOV,
		RowSteerSens,
		RowDeadzone,
		RowRumble,
		RowAssist,
		RowShowFPS,
		RowDifficulty,
		RowReset,
		RowCount
	};

	/** Rows of the options list visible at once; the list scrolls when the selection leaves the window. */
	const int32 VisibleRows = 12;

	/** Selectable render resolutions (16:9 + ultrawide). */
	const TArray<FIntPoint>& Resolutions();

	/** Reset every graphics field to the shipped defaults (HIGH preset, 4K texture clarity, native borderless, 100% scale, vsync on, full GI + reflections + VSM + TSR). */
	void ResetDefaults(UFuelSaveGame* S);

	/** Clamp values, upgrade legacy profiles (GraphicsVersion < 4: adds the advanced rendering defaults). Returns true if the profile was upgraded. */
	bool EnsureValid(UFuelSaveGame* S);

	/** Push the stored settings to the engine. bApplyDisplay also applies render resolution / window mode. */
	void Apply(UFuelSaveGame* S, bool bApplyDisplay);

	/** Step the quality preset by Dir (-1 / +1). PRESET and individual rows (incl. GI / reflections / VSM / AA) are kept in sync. */
	void CyclePreset(UFuelSaveGame* S, int32 Dir);

	/**
	 * Apply a left/right adjustment to one option row. Returns true when the stored value changed
	 * (RowReset is an action row handled by the caller and always returns false).
	 */
	bool AdjustRow(UFuelSaveGame* S, int32 Row, int32 DX);

	/** True when confirming the row performs an action (reset) or a toggle. */
	bool RowConfirmable(int32 Row);
	/** True when confirming the row toggles its value rather than running an action. */
	bool RowConfirmToggles(int32 Row);

	/** Row description text. */
	FString RowLabel(int32 Row);
	FString RowHint(int32 Row);
	/** Current value rendered in the options list. */
	FString RowValue(const UFuelSaveGame* S, int32 Row);
	/** 0..1 fill used to draw the segmented meter behind a row (negative when the row has no meter). */
	float RowMeter(const UFuelSaveGame* S, int32 Row);
	/** Short hint printed under the meter: what the row maps to in the renderer. */
	FString RowCvar(const UFuelSaveGame* S, int32 Row);

	/** P27: live vehicle-quality tier (0 LOW .. 3 ULTRA) pushed by Apply(); 1.0 multiplier for wheel FX at HIGH. */
	int32 GetVehicleQuality();
	float GetVehicleFxScale();

	FString PresetName(int32 P);        // LOW / MEDIUM / HIGH / ULTRA / CUSTOM
	FString PresetDesc(int32 P);
	FString QualityName(int32 Q);       // LOW / MEDIUM / HIGH / EPIC
	FString OnOffName(int32 B);
	FString WindowModeName(int32 W);
	FString FrameLimitName(int32 F);
	FString ResolutionName(int32 Index);
	FString ResolutionScaleName(int32 Pct);
}