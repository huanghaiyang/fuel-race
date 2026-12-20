#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "FuelSaveGame.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const int32 GResolutionScaleSteps[] = { 50, 60, 70, 80, 90, 100 };
	const int32 GFrameLimitValues[] = { 0, 30, 60, 120, 144, 240 };
	const int32 GNumFrameLimits = UE_ARRAY_COUNT(GFrameLimitValues);
	const int32 GNumScaleSteps = UE_ARRAY_COUNT(GResolutionScaleSteps);

	int32 ClampPreset(int32 P) { return FMath::Clamp(P, 0, 4); }
	int32 ClampLevel(int32 Q) { return FMath::Clamp(Q, 0, 3); }

	void PickDesktopDefaults(UFuelSaveGame* S)
	{
		int32 DeskX = 2560, DeskY = 1440;
		if (GEngine)
		{
			if (UGameUserSettings* GUS = GEngine->GetGameUserSettings())
			{
				const FIntPoint D = GUS->GetDesktopResolution();
				if (D.X >= 640 && D.Y >= 360) { DeskX = D.X; DeskY = D.Y; }
			}
		}
		const TArray<FIntPoint>& R = FFuelGraphics::Resolutions();
		int32 Best = 0;
		for (int32 i = 0; i < R.Num(); ++i)
		{
			if (R[i].X <= DeskX && R[i].Y <= DeskY) Best = i;
		}
		S->ResolutionIndex = Best;
	}

	/** Keep the coarse preset in sync with the four individual quality rows. */
	void SyncPresetFromRows(UFuelSaveGame* S)
	{
		const int32 Q = ClampLevel(S->ShadowQuality);
		if (ClampLevel(S->ViewDistanceQuality) == Q && ClampLevel(S->EffectsQuality) == Q && ClampLevel(S->PostProcessQuality) == Q)
		{
			S->QualityPreset = Q;
			S->BaseQuality = Q;
		}
		else
		{
			S->QualityPreset = 4;
		}
	}

	int32 IndexOfScale(int32 Pct)
	{
		int32 Best = GNumScaleSteps - 1, BestD = MAX_int32;
		for (int32 i = 0; i < GNumScaleSteps; ++i)
		{
			const int32 D = FMath::Abs(GResolutionScaleSteps[i] - Pct);
			if (D < BestD) { BestD = D; Best = i; }
		}
		return Best;
	}

	int32 IndexOfFrameLimit(int32 F)
	{
		int32 Best = 0, BestD = MAX_int32;
		for (int32 i = 0; i < GNumFrameLimits; ++i)
		{
			const int32 D = FMath::Abs(GFrameLimitValues[i] - F);
			if (D < BestD) { BestD = D; Best = i; }
		}
		return Best;
	}
}

const TArray<FIntPoint>& FFuelGraphics::Resolutions()
{
	static const TArray<FIntPoint> List = {
		FIntPoint(1280, 720),
		FIntPoint(1600, 900),
		FIntPoint(1920, 1080),
		FIntPoint(2560, 1440),
		FIntPoint(3440, 1440),
		FIntPoint(3840, 2160)
	};
	return List;
}

void FFuelGraphics::ResetDefaults(UFuelSaveGame* S)
{
	if (!S) return;
	S->QualityPreset = 2;
	S->BaseQuality = 2;
	S->ShadowQuality = 2;
	S->ViewDistanceQuality = 2;
	S->EffectsQuality = 2;
	S->PostProcessQuality = 2;
	S->ResolutionScale = 100;
	S->MotionBlur = 1;
	S->WindowMode = 1; // borderless at desktop resolution
	S->VSync = 1;
	S->FrameRateLimit = 0;
	PickDesktopDefaults(S);
	// Language is a preference, not a graphics setting: a defaults reset leaves it untouched.
	S->GraphicsVersion = 2;
}

bool FFuelGraphics::EnsureValid(UFuelSaveGame* S)
{
	if (!S) return false;
	bool bUpgraded = false;
	if (S->GraphicsVersion < 1)
	{
		ResetDefaults(S);
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 2)
	{
		// Profiles written before the language row existed follow the system locale from now on.
		if (S->Language < 0) S->Language = FFuelLoc::DetectSystemLanguage();
		S->GraphicsVersion = 2;
		bUpgraded = true;
	}
	if (S->Language < 0) S->Language = FFuelLoc::DetectSystemLanguage();
	S->Language = FMath::Clamp(S->Language, 0, FFuelLoc::NumLanguages - 1);
	S->QualityPreset = ClampPreset(S->QualityPreset);
	S->BaseQuality = ClampLevel(S->BaseQuality);
	S->ShadowQuality = ClampLevel(S->ShadowQuality);
	S->ViewDistanceQuality = ClampLevel(S->ViewDistanceQuality);
	S->EffectsQuality = ClampLevel(S->EffectsQuality);
	S->PostProcessQuality = ClampLevel(S->PostProcessQuality);
	if (S->QualityPreset <= 3) S->BaseQuality = S->QualityPreset;
	S->ResolutionScale = GResolutionScaleSteps[IndexOfScale(S->ResolutionScale)];
	S->MotionBlur = S->MotionBlur ? 1 : 0;
	S->VSync = S->VSync ? 1 : 0;
	S->WindowMode = FMath::Clamp(S->WindowMode, 0, 2);
	S->ResolutionIndex = FMath::Clamp(S->ResolutionIndex, 0, Resolutions().Num() - 1);
	S->FrameRateLimit = GFrameLimitValues[IndexOfFrameLimit(S->FrameRateLimit)];
	return bUpgraded;
}

void FFuelGraphics::Apply(UFuelSaveGame* S, bool bApplyDisplay)
{
	if (!S || !GEngine) return;
	UGameUserSettings* GUS = GEngine->GetGameUserSettings();
	if (!GUS) return;
	EnsureValid(S);

	const int32 Base = (S->QualityPreset <= 3) ? S->QualityPreset : S->BaseQuality;
	const int32 Shadow = ClampLevel(S->ShadowQuality);
	const int32 ViewDist = ClampLevel(S->ViewDistanceQuality);
	const int32 Effects = ClampLevel(S->EffectsQuality);
	const int32 PostProc = ClampLevel(S->PostProcessQuality);

	GUS->SetViewDistanceQuality(ViewDist);
	GUS->SetShadowQuality(Shadow);
	GUS->SetGlobalIlluminationQuality(Base);
	GUS->SetReflectionQuality(Base);
	GUS->SetAntiAliasingQuality(Base);
	GUS->SetTextureQuality(FMath::Clamp(Base, 1, 3));
	GUS->SetVisualEffectQuality(Effects);
	GUS->SetPostProcessingQuality(PostProc);
	GUS->SetFoliageQuality(Base);
	GUS->SetShadingQuality(Base);
	GUS->SetLandscapeQuality(Base);
	GUS->SetResolutionScaleValueEx((float)FMath::Clamp(S->ResolutionScale, 50, 100));
	GUS->SetVSyncEnabled(S->VSync != 0);
	GUS->SetFrameRateLimit(S->FrameRateLimit > 0 ? (float)S->FrameRateLimit : 0.f);
	GUS->ApplyNonResolutionSettings();

	// Motion blur is a dedicated toggle: override whatever the post-process scalability level picked.
	// ECVF_SetByGameSetting survives later scalability passes until Apply() runs again.
	if (IConsoleVariable* MB = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality")))
	{
		MB->Set(S->MotionBlur ? 3 : 0, ECVF_SetByGameSetting);
	}

	const TArray<FIntPoint>& R = Resolutions();
	const FIntPoint Res = R.IsValidIndex(S->ResolutionIndex) ? R[S->ResolutionIndex] : FIntPoint(1920, 1080);
	if (bApplyDisplay)
	{
		EWindowMode::Type Mode = EWindowMode::WindowedFullscreen;
		if (S->WindowMode == 0) Mode = EWindowMode::Fullscreen;
		else if (S->WindowMode == 2) Mode = EWindowMode::Windowed;
		GUS->SetScreenResolution(Res);
		GUS->SetFullscreenMode(Mode);
		GUS->ApplyResolutionSettings(false);
	}

	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Graphics applied: preset=%s base=%d shadow=%d view=%d fx=%d post=%d scale=%d%% mb=%d fullscreenmode=%d res=%dx%d vsync=%d cap=%d displayApplied=%d"),
		*PresetName(S->QualityPreset), Base, Shadow, ViewDist, Effects, PostProc, S->ResolutionScale, S->MotionBlur,
		(int32)S->WindowMode, Res.X, Res.Y, S->VSync, S->FrameRateLimit, bApplyDisplay ? 1 : 0);
}

void FFuelGraphics::CyclePreset(UFuelSaveGame* S, int32 Dir)
{
	if (!S || Dir == 0) return;
	int32 P;
	if (S->QualityPreset == 4) P = ClampLevel(S->BaseQuality) + Dir;
	else P = S->QualityPreset + Dir;
	P = ((P % 4) + 4) % 4;
	S->QualityPreset = P;
	S->BaseQuality = P;
	S->ShadowQuality = P;
	S->ViewDistanceQuality = P;
	S->EffectsQuality = P;
	S->PostProcessQuality = P;
}

bool FFuelGraphics::AdjustRow(UFuelSaveGame* S, int32 Row, int32 DX)
{
	if (!S || DX == 0) return false;
	EnsureValid(S);
	switch (Row)
	{
	case RowPreset:
		CyclePreset(S, DX > 0 ? 1 : -1);
		return true;
	case RowResolutionScale:
	{
		const int32 Old = S->ResolutionScale;
		const int32 Idx = FMath::Clamp(IndexOfScale(S->ResolutionScale) + (DX > 0 ? 1 : -1), 0, GNumScaleSteps - 1);
		S->ResolutionScale = GResolutionScaleSteps[Idx];
		return S->ResolutionScale != Old;
	}
	case RowShadows:
	{
		const int32 Old = S->ShadowQuality;
		S->ShadowQuality = ClampLevel(S->ShadowQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->ShadowQuality != Old;
	}
	case RowViewDistance:
	{
		const int32 Old = S->ViewDistanceQuality;
		S->ViewDistanceQuality = ClampLevel(S->ViewDistanceQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->ViewDistanceQuality != Old;
	}
	case RowEffects:
	{
		const int32 Old = S->EffectsQuality;
		S->EffectsQuality = ClampLevel(S->EffectsQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->EffectsQuality != Old;
	}
	case RowPostProcess:
	{
		const int32 Old = S->PostProcessQuality;
		S->PostProcessQuality = ClampLevel(S->PostProcessQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->PostProcessQuality != Old;
	}
	case RowMotionBlur:
		S->MotionBlur = S->MotionBlur ? 0 : 1;
		return true;
	case RowResolution:
	{
		const int32 N = Resolutions().Num();
		const int32 Old = S->ResolutionIndex;
		S->ResolutionIndex = ((S->ResolutionIndex + (DX > 0 ? 1 : -1)) % N + N) % N;
		return S->ResolutionIndex != Old;
	}
	case RowWindowMode:
	{
		const int32 Old = S->WindowMode;
		S->WindowMode = ((S->WindowMode + (DX > 0 ? 1 : -1)) % 3 + 3) % 3;
		return S->WindowMode != Old;
	}
	case RowVSync:
		S->VSync = S->VSync ? 0 : 1;
		return true;
	case RowFrameRateLimit:
	{
		const int32 Old = S->FrameRateLimit;
		const int32 Idx = (IndexOfFrameLimit(S->FrameRateLimit) + (DX > 0 ? 1 : -1) + GNumFrameLimits) % GNumFrameLimits;
		S->FrameRateLimit = GFrameLimitValues[Idx];
		return S->FrameRateLimit != Old;
	}
	case RowLanguage:
	{
		// Two languages: left/right and confirm all flip to the other one and take effect immediately.
		const int32 Old = FMath::Clamp(S->Language < 0 ? FFuelLoc::GetLanguage() : S->Language, 0, FFuelLoc::NumLanguages - 1);
		S->Language = 1 - Old;
		FFuelLoc::SetLanguage(S->Language);
		return true;
	}
	default:
		return false;
	}
}

bool FFuelGraphics::RowConfirmable(int32 Row)
{
	return Row == RowPreset || Row == RowMotionBlur || Row == RowVSync || Row == RowLanguage || Row == RowReset;
}

bool FFuelGraphics::RowConfirmToggles(int32 Row)
{
	return Row == RowMotionBlur || Row == RowVSync || Row == RowLanguage;
}

FString FFuelGraphics::PresetName(int32 P)
{
	switch (P)
	{
	case 0: return FFuelLoc::T(TEXT("LOW"));
	case 1: return FFuelLoc::T(TEXT("MEDIUM"));
	case 2: return FFuelLoc::T(TEXT("HIGH"));
	case 3: return FFuelLoc::T(TEXT("ULTRA"));
	default: return FFuelLoc::T(TEXT("CUSTOM"));
	}
}

FString FFuelGraphics::PresetDesc(int32 P)
{
	switch (P)
	{
	case 0: return FFuelLoc::T(TEXT("PERFORMANCE  //  LUMEN GI + REFLECTIONS OFF  //  LOWEST SHADOW + VIEW DISTANCE"));
	case 1: return FFuelLoc::T(TEXT("BALANCED  //  IRRADIANCE-FIELD LUMEN GI  //  MEDIUM SHADOWS + VIEW DISTANCE"));
	case 2: return FFuelLoc::T(TEXT("RECOMMENDED  //  FULL LUMEN GI + REFLECTIONS  //  HIGH QUALITY VIRTUAL SHADOWS"));
	case 3: return FFuelLoc::T(TEXT("MAXIMUM  //  ULTRA SHADOWS + 200% TSR HISTORY  //  FULL VIEW DISTANCE"));
	default: return FFuelLoc::T(TEXT("CUSTOM  //  PER-GROUP OVERRIDES  //  GI / REFLECTIONS / AA FOLLOW THE BASE PRESET"));
	}
}

FString FFuelGraphics::QualityName(int32 Q)
{
	switch (ClampLevel(Q))
	{
	case 0: return FFuelLoc::T(TEXT("LOW"));
	case 1: return FFuelLoc::T(TEXT("MEDIUM"));
	case 2: return FFuelLoc::T(TEXT("HIGH"));
	default: return FFuelLoc::T(TEXT("EPIC"));
	}
}

FString FFuelGraphics::OnOffName(int32 B) { return FFuelLoc::T(B ? TEXT("ON") : TEXT("OFF")); }

FString FFuelGraphics::WindowModeName(int32 W)
{
	switch (W)
	{
	case 0: return FFuelLoc::T(TEXT("FULLSCREEN"));
	case 1: return FFuelLoc::T(TEXT("BORDERLESS"));
	default: return FFuelLoc::T(TEXT("WINDOWED"));
	}
}

FString FFuelGraphics::FrameLimitName(int32 F)
{
	return F > 0 ? FFuelLoc::Tf(TEXT("%d FPS"), F) : FFuelLoc::T(TEXT("UNLIMITED"));
}

FString FFuelGraphics::ResolutionName(int32 Index)
{
	const TArray<FIntPoint>& R = Resolutions();
	if (!R.IsValidIndex(Index)) return TEXT("--");
	return FString::Printf(TEXT("%d x %d"), R[Index].X, R[Index].Y);
}

FString FFuelGraphics::ResolutionScaleName(int32 Pct)
{
	return FString::Printf(TEXT("%d%%"), Pct);
}

FString FFuelGraphics::RowLabel(int32 Row)
{
	switch (Row)
	{
	case RowPreset: return FFuelLoc::T(TEXT("QUALITY PRESET"));
	case RowResolutionScale: return FFuelLoc::T(TEXT("RESOLUTION SCALE"));
	case RowShadows: return FFuelLoc::T(TEXT("SHADOWS"));
	case RowViewDistance: return FFuelLoc::T(TEXT("VIEW DISTANCE"));
	case RowEffects: return FFuelLoc::T(TEXT("EFFECTS"));
	case RowPostProcess: return FFuelLoc::T(TEXT("POST PROCESSING"));
	case RowMotionBlur: return FFuelLoc::T(TEXT("MOTION BLUR"));
	case RowResolution: return FFuelLoc::T(TEXT("RENDER RESOLUTION"));
	case RowWindowMode: return FFuelLoc::T(TEXT("DISPLAY MODE"));
	case RowVSync: return FFuelLoc::T(TEXT("VERTICAL SYNC"));
	case RowFrameRateLimit: return FFuelLoc::T(TEXT("FRAME RATE LIMIT"));
	case RowLanguage: return FFuelLoc::T(TEXT("LANGUAGE"));
	case RowReset: return FFuelLoc::T(TEXT("RESET TO DEFAULTS"));
	default: return FFuelLoc::T(TEXT(""));
	}
}

FString FFuelGraphics::RowHint(int32 Row)
{
	switch (Row)
	{
	case RowPreset: return FFuelLoc::T(TEXT("ONE CLICK PROFILE FOR EVERY RENDER GROUP  //  LOW · MEDIUM · HIGH · ULTRA"));
	case RowResolutionScale: return FFuelLoc::T(TEXT("INTERNAL RENDER PERCENTAGE UPSCALED BY TSR  //  r.ScreenPercentage"));
	case RowShadows: return FFuelLoc::T(TEXT("VIRTUAL SHADOW MAPS, CASCADES, VOLUMETRIC FOG + PCSS QUALITY"));
	case RowViewDistance: return FFuelLoc::T(TEXT("r.ViewDistanceScale FOR FOLIAGE, PROPS AND DISTANT GEOMETRY"));
	case RowEffects: return FFuelLoc::T(TEXT("PARTICLES, WHEEL DUST, WEATHER FX AND TRANSLUCENCY"));
	case RowPostProcess: return FFuelLoc::T(TEXT("BLOOM, AMBIENT OCCLUSION, DEPTH OF FIELD, TONEMAPPER"));
	case RowMotionBlur: return FFuelLoc::T(TEXT("CAMERA MOTION BLUR  //  r.MotionBlurQuality"));
	case RowResolution: return FFuelLoc::T(TEXT("RENDER RESOLUTION  //  APPLIES IMMEDIATELY"));
	case RowWindowMode: return FFuelLoc::T(TEXT("FULLSCREEN EXCLUSIVE · BORDERLESS DESKTOP · WINDOWED"));
	case RowVSync: return FFuelLoc::T(TEXT("SYNCHRONISES PRESENTATION WITH THE DISPLAY REFRESH"));
	case RowFrameRateLimit: return FFuelLoc::T(TEXT("CAP THE FRAME RATE INDEPENDENTLY OF VSYNC"));
	case RowLanguage: return FFuelLoc::T(TEXT("LANGUAGE  //  APPLIES INSTANTLY AND SAVES TO THE PROFILE"));
	default: return FFuelLoc::T(TEXT("RESTORE HIGH PRESET, 100% SCALE, NATIVE BORDERLESS, VSYNC ON"));
	}
}

FString FFuelGraphics::RowValue(const UFuelSaveGame* S, int32 Row)
{
	if (!S) return TEXT("");
	switch (Row)
	{
	case RowPreset: return PresetName(S->QualityPreset);
	case RowResolutionScale: return ResolutionScaleName(S->ResolutionScale);
	case RowShadows: return QualityName(S->ShadowQuality);
	case RowViewDistance: return QualityName(S->ViewDistanceQuality);
	case RowEffects: return QualityName(S->EffectsQuality);
	case RowPostProcess: return QualityName(S->PostProcessQuality);
	case RowMotionBlur: return OnOffName(S->MotionBlur);
	case RowResolution: return ResolutionName(S->ResolutionIndex);
	case RowWindowMode: return WindowModeName(S->WindowMode);
	case RowVSync: return OnOffName(S->VSync);
	case RowFrameRateLimit: return FrameLimitName(S->FrameRateLimit);
	case RowLanguage: return FFuelLoc::LanguageName(S->Language < 0 ? FFuelLoc::GetLanguage() : S->Language);
	case RowReset: return FFuelLoc::T(TEXT("PRESS CONFIRM"));
	default: return TEXT("");
	}
}

float FFuelGraphics::RowMeter(const UFuelSaveGame* S, int32 Row)
{
	if (!S) return -1.f;
	switch (Row)
	{
	case RowPreset:
	{
		const int32 P = (S->QualityPreset <= 3) ? S->QualityPreset : ClampLevel(S->BaseQuality);
		return (P + 1) / 4.f;
	}
	case RowResolutionScale: return FMath::Clamp((S->ResolutionScale - 40.f) / 60.f, 0.f, 1.f);
	case RowShadows: return (ClampLevel(S->ShadowQuality) + 1) / 4.f;
	case RowViewDistance: return (ClampLevel(S->ViewDistanceQuality) + 1) / 4.f;
	case RowEffects: return (ClampLevel(S->EffectsQuality) + 1) / 4.f;
	case RowPostProcess: return (ClampLevel(S->PostProcessQuality) + 1) / 4.f;
	case RowResolution: return (S->ResolutionIndex + 1.f) / (float)Resolutions().Num();
	case RowFrameRateLimit: return (IndexOfFrameLimit(S->FrameRateLimit) + 1.f) / (float)GNumFrameLimits;
	default: return -1.f;
	}
}

FString FFuelGraphics::RowCvar(const UFuelSaveGame* S, int32 Row)
{
	if (!S) return TEXT("");
	switch (Row)
	{
	case RowPreset: return FString::Printf(TEXT("sg.ShadowQuality %d   sg.GlobalIlluminationQuality %d   sg.ReflectionQuality %d   sg.AntiAliasingQuality %d"), S->ShadowQuality, (S->QualityPreset <= 3 ? S->QualityPreset : S->BaseQuality), (S->QualityPreset <= 3 ? S->QualityPreset : S->BaseQuality), (S->QualityPreset <= 3 ? S->QualityPreset : S->BaseQuality));
	case RowResolutionScale: return FString::Printf(TEXT("r.ScreenPercentage %d"), S->ResolutionScale);
	case RowShadows: return FString::Printf(TEXT("sg.ShadowQuality %d"), S->ShadowQuality);
	case RowViewDistance: return FString::Printf(TEXT("sg.ViewDistanceQuality %d"), S->ViewDistanceQuality);
	case RowEffects: return FString::Printf(TEXT("sg.EffectsQuality %d"), S->EffectsQuality);
	case RowPostProcess: return FString::Printf(TEXT("sg.PostProcessQuality %d"), S->PostProcessQuality);
	case RowMotionBlur: return FString::Printf(TEXT("r.MotionBlurQuality %d"), S->MotionBlur ? 3 : 0);
	case RowResolution: return TEXT("UGameUserSettings::SetScreenResolution");
	case RowWindowMode: return TEXT("UGameUserSettings::SetFullscreenMode");
	case RowVSync: return FString::Printf(TEXT("r.VSync %d"), S->VSync);
	case RowFrameRateLimit: return FString::Printf(TEXT("t.MaxFPS %d"), S->FrameRateLimit);
	default: return TEXT("");
	}
}