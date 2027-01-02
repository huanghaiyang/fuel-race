// ============================================================================
// 文件：FuelGraphicsText.cpp
// 所属模块：图形/显示设置（选项界面文本与数值展示）
// 文件职责：
//   负责图形选项界面所需的全部本地化文本与数值读数，由 FuelGraphics.h 声明的 FFuelGraphics 接口在此实现：
//   - 名称函数：PresetName/PresetDesc（LOW..ULTRA/CUSTOM 预设名与说明）、QualityName（LOW..EPIC）、OnOffName（ON/OFF）、
//     WindowModeName（FULLSCREEN/BORDERLESS/WINDOWED）、FrameLimitName（N FPS 或 UNLIMITED）、ResolutionName（宽 x 高）、
//     ResolutionScaleName（百分比）；全部经 FFuelLoc::T / Tf 取当前语言文本（默认简体中文）。
//   - RowLabel/RowHint：每个选项行的标题与一行说明提示。
//   - RowValue：按存档当前值返回该行的显示值（画质名、百分比、度数、倍率、EASY/NORMAL/HARD 等）。
//   - RowMeter：返回该行背后分段能量条的 0..1 填充（无能量条的返回 -1），把档位映射为 (档位+1)/档数之类的比例。
//   - RowCvar：能量条下方打印该行对应的渲染器映射（如 r.ScreenPercentage / sg.ShadowQuality / r.MipMapLODBias /
//     r.Shadow.Virtual.Enable 等），便于玩家与排查者确认设置最终落到哪个引擎变量；行值经 FuelGraphicsInternal.h 的辅助函数换算。
// ============================================================================

#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "FuelSaveGame.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformMisc.h"
#include "FuelGraphicsInternal.h"

// 函数：PresetName / PresetDesc —— 世界画质预设 0..3（LOW/MEDIUM/HIGH/ULTRA）与 4（CUSTOM）的本地化名称与一行风格化说明 ──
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
	default: return FFuelLoc::T(TEXT("CUSTOM  //  PER-GROUP OVERRIDES  //  EVERY RENDER FEATURE TUNED INDIVIDUALLY"));
	}
}

// 函数：QualityName / OnOffName —— 单项画质级别（夹到 0..3 → LOW/MEDIUM/HIGH/EPIC）与开/关的本地化名称 ──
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

// 函数：WindowModeName / FrameLimitName / ResolutionName / ResolutionScaleName —— 窗口模式（0 独占全屏 / 1 无边框 / 2 窗口化）、
//   帧率上限（>0 显示 "N FPS"，0 显示 UNLIMITED）、分辨率（越界返回 "--"，否则 "宽 x 高"）、缩放百分比（"N%"）──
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

// 函数：RowLabel —— 每个选项行的本地化标题（QUALITY PRESET、RESOLUTION SCALE、…、VEHICLE QUALITY、LUMEN GLOBAL ILLUMINATION、
//   CAMERA FIELD OF VIEW、AI DIFFICULTY、RESET TO DEFAULTS 等），未知行返回空串 ──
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
	case RowTextureClarity: return FFuelLoc::T(TEXT("TEXTURE CLARITY"));
	case RowVehicleQuality: return FFuelLoc::T(TEXT("VEHICLE QUALITY"));
	case RowMotionBlur: return FFuelLoc::T(TEXT("MOTION BLUR"));
	case RowResolution: return FFuelLoc::T(TEXT("RENDER RESOLUTION"));
	case RowWindowMode: return FFuelLoc::T(TEXT("DISPLAY MODE"));
	case RowVSync: return FFuelLoc::T(TEXT("VERTICAL SYNC"));
	case RowFrameRateLimit: return FFuelLoc::T(TEXT("FRAME RATE LIMIT"));
	case RowLanguage: return FFuelLoc::T(TEXT("LANGUAGE"));
	case RowGI: return FFuelLoc::T(TEXT("LUMEN GLOBAL ILLUMINATION"));
	case RowReflections: return FFuelLoc::T(TEXT("LUMEN REFLECTIONS"));
	case RowVirtualShadows: return FFuelLoc::T(TEXT("SHADOW TECHNIQUE"));
	case RowShadowDistance: return FFuelLoc::T(TEXT("SHADOW DISTANCE"));
	case RowShadowSoftness: return FFuelLoc::T(TEXT("SHADOW SOFTNESS"));
	case RowAntiAliasing: return FFuelLoc::T(TEXT("ANTI-ALIASING METHOD"));
	case RowAAQuality: return FFuelLoc::T(TEXT("ANTI-ALIASING QUALITY"));
	case RowFOV: return FFuelLoc::T(TEXT("CAMERA FIELD OF VIEW"));
	case RowSteerSens: return FFuelLoc::T(TEXT("STEERING SENSITIVITY"));
	case RowDeadzone: return FFuelLoc::T(TEXT("GAMEPAD DEADZONE"));
	case RowRumble: return FFuelLoc::T(TEXT("GAMEPAD VIBRATION"));
	case RowAssist: return FFuelLoc::T(TEXT("DRIVE ASSIST"));
	case RowShowFPS: return FFuelLoc::T(TEXT("SHOW FPS COUNTER"));
	case RowDifficulty: return FFuelLoc::T(TEXT("AI DIFFICULTY"));
	case RowMasterVolume: return FFuelLoc::T(TEXT("MASTER VOLUME"));
	case RowSfxVolume: return FFuelLoc::T(TEXT("SFX VOLUME"));
	case RowReflex: return FFuelLoc::T(TEXT("NVIDIA REFLEX"));
	case RowNoiseGrain: return FFuelLoc::T(TEXT("SCREEN NOISE GRAIN"));
	case RowRacingLine: return FFuelLoc::T(TEXT("RACING LINE GUIDE"));
	case RowReset: return FFuelLoc::T(TEXT("RESET TO DEFAULTS"));
	default: return FFuelLoc::T(TEXT(""));
	}
}

// 函数：RowHint —— 每个选项行的一行说明提示（如贴图清晰度对应 r.MipMapLODBias 的 1K/2K/4K、车辆画质独立于世界预设、
//   虚拟阴影关闭时回退级联阴影贴图、语言即时生效并写入存档、难度影响 AI 配速与追赶系数等）──
FString FFuelGraphics::RowHint(int32 Row)
{
	switch (Row)
	{
	case RowPreset: return FFuelLoc::T(TEXT("ONE CLICK PROFILE FOR EVERY RENDER GROUP  //  LOW · MEDIUM · HIGH · ULTRA"));
	case RowResolutionScale: return FFuelLoc::T(TEXT("INTERNAL RENDER PERCENTAGE UPSCALED BY TSR  //  r.ScreenPercentage"));
	case RowShadows: return FFuelLoc::T(TEXT("SHADOW MAPS, CASCADES, VOLUMETRIC FOG + PCSS QUALITY"));
	case RowViewDistance: return FFuelLoc::T(TEXT("r.ViewDistanceScale FOR FOLIAGE, PROPS AND DISTANT GEOMETRY"));
	case RowEffects: return FFuelLoc::T(TEXT("PARTICLES, WHEEL DUST, WEATHER FX AND TRANSLUCENCY"));
	case RowPostProcess: return FFuelLoc::T(TEXT("BLOOM, AMBIENT OCCLUSION, DEPTH OF FIELD, TONEMAPPER"));
	case RowTextureClarity: return FFuelLoc::T(TEXT("MAX TEXTURE RESOLUTION SAMPLED  //  r.MipMapLODBias  //  1K · 2K · 4K"));
	case RowVehicleQuality: return FFuelLoc::T(TEXT("VEHICLE-ONLY QUALITY TIER  //  CAR SHADOWS · HEADLIGHT SHADOWS · WHEEL DUST FX  //  INDEPENDENT OF THE WORLD PRESET"));
	case RowMotionBlur: return FFuelLoc::T(TEXT("CAMERA MOTION BLUR  //  r.MotionBlurQuality"));
	case RowResolution: return FFuelLoc::T(TEXT("RENDER RESOLUTION  //  APPLIES IMMEDIATELY"));
	case RowWindowMode: return FFuelLoc::T(TEXT("FULLSCREEN EXCLUSIVE · BORDERLESS DESKTOP · WINDOWED"));
	case RowVSync: return FFuelLoc::T(TEXT("SYNCHRONISES PRESENTATION WITH THE DISPLAY REFRESH"));
	case RowFrameRateLimit: return FFuelLoc::T(TEXT("CAP THE FRAME RATE INDEPENDENTLY OF VSYNC"));
	case RowLanguage: return FFuelLoc::T(TEXT("LANGUAGE  //  APPLIES INSTANTLY AND SAVES TO THE PROFILE"));
	case RowGI: return FFuelLoc::T(TEXT("LUMEN DIFFUSE GI  //  sg.GlobalIlluminationQuality  //  OFF = NO LUMEN GI"));
	case RowReflections: return FFuelLoc::T(TEXT("LUMEN + SCREEN-SPACE REFLECTIONS  //  OFF = NO REFLECTIONS"));
	case RowVirtualShadows: return FFuelLoc::T(TEXT("VIRTUAL SHADOW MAPS (VSM)  ·  CASCADED SHADOW MAPS (CSM)  ·  CSM + PCSS SOFT SHADOWS"));
	case RowShadowDistance: return FFuelLoc::T(TEXT("SHADOW DRAW DISTANCE  //  NEAR · MEDIUM · FAR · ULTRA"));
	case RowShadowSoftness: return FFuelLoc::T(TEXT("SHADOW FILTER SOFTNESS  //  SHARP · STANDARD · SOFT"));
	case RowAntiAliasing: return FFuelLoc::T(TEXT("OFF · FXAA · TAA · TSR (TEMPORAL SUPER-RESOLUTION)"));
	case RowAAQuality: return FFuelLoc::T(TEXT("ANTI-ALIASING QUALITY FOR TAA / TSR  //  LOW · MEDIUM · HIGH · EPIC"));
	case RowFOV: return FFuelLoc::T(TEXT("CHASE / HOOD CAMERA FIELD OF VIEW  //  70 - 100 DEGREES  //  APPLIES LIVE"));
	case RowSteerSens: return FFuelLoc::T(TEXT("STEERING RESPONSE MULTIPLIER FOR PAD AND KEYBOARD  //  0.60 - 1.40"));
	case RowDeadzone: return FFuelLoc::T(TEXT("LEFT STICK DEAD-ZONE  //  RAISE IF THE CAR CREEPS ON ITS OWN"));
	case RowRumble: return FFuelLoc::T(TEXT("CONTROLLER VIBRATION STRENGTH  //  OFF · LOW · MEDIUM · FULL"));
	case RowAssist: return FFuelLoc::T(TEXT("SPEED-SENSITIVE STEERING STABILISER + EXTRA GRIP TUCK  //  OFF = RAW"));
	case RowShowFPS: return FFuelLoc::T(TEXT("DRAW A LIVE FRAME-RATE COUNTER IN THE HUD"));
	case RowDifficulty: return FFuelLoc::T(TEXT("AI OPPONENT PACE AND RUBBER-BAND FACTOR  //  EASY · NORMAL · HARD"));
	case RowMasterVolume: return FFuelLoc::T(TEXT("OVERALL LOUDNESS OF EVERY ENGINE, TYRE, WEATHER AND UI SOUND  //  0 - 100%"));
	case RowSfxVolume: return FFuelLoc::T(TEXT("GAMEPLAY + UI SOUND EFFECTS LEVEL  //  APPLIES INSTANTLY WHILE YOU DRIVE"));
	case RowReflex: return FFuelLoc::T(TEXT("NVIDIA REFLEX LOW-LATENCY MODE  //  OFF · ON · ON + BOOST (MAX CLOCK BOOST WHILE QUEUE IS SHORT)"));
	case RowNoiseGrain: return FFuelLoc::T(TEXT("TONEMAPPER DITHER GRAIN OVER THE WHOLE FRAME  //  r.Tonemapper.GrainQuantization  //  OFF BY DEFAULT FOR A CLEAN IMAGE"));
	case RowRacingLine: return FFuelLoc::T(TEXT("GROUND RIBBON ALONG THE ROUTE  //  YELLOW GENTLE BENDS · RED SHARP BENDS  //  HUGS THE TERRAIN"));
	default: return FFuelLoc::T(TEXT("RESTORE HIGH PRESET, 4K TEXTURE CLARITY, 100% SCALE, NATIVE BORDERLESS, VSYNC ON, FULL GI + REFLECTIONS + VSM + TSR"));
	}
}

// ----------------------------------------------------------------------------
// 函数：RowValue —— 根据存档中该行当前值返回界面显示的数值文本：预设名、缩放百分比、各级画质名、贴图 1K/2K/4K、车辆画质、
//   开关 ON/OFF、分辨率、窗口模式、帧限、语言名、高级渲染档 OFF..EPIC、FOV 度数("%.0f DEG")、转向灵敏度("%.2fx")、
//   手柄死区("%.2f")、震动百分比、难度 EASY/NORMAL/HARD，重置行提示 PRESS CONFIRM；S 为空或未知行返回空串。
// ----------------------------------------------------------------------------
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
	case RowTextureClarity: return FString(ClarityName(S->TextureClarity));
	case RowVehicleQuality: return QualityName(S->VehicleQuality);
	case RowMotionBlur: return OnOffName(S->MotionBlur);
	case RowResolution: return ResolutionName(S->ResolutionIndex);
	case RowWindowMode: return WindowModeName(S->WindowMode);
	case RowVSync: return OnOffName(S->VSync);
	case RowFrameRateLimit: return FrameLimitName(S->FrameRateLimit);
	case RowLanguage: return FFuelLoc::LanguageName(S->Language < 0 ? FFuelLoc::GetLanguage() : S->Language);
	case RowGI: return AdvLevelName(S->GIQuality);
	case RowReflections: return AdvLevelName(S->ReflectionQuality);
	case RowVirtualShadows:
	{
		switch (FMath::Clamp(S->ShadowTech, 0, 2))
		{
		case 0: return FFuelLoc::T(TEXT("VSM"));
		case 1: return FFuelLoc::T(TEXT("CSM"));
		default: return FFuelLoc::T(TEXT("CSM + PCSS"));
		}
	}
	case RowShadowDistance:
	{
		switch (FMath::Clamp(S->ShadowDistance, 0, 3))
		{
		case 0: return FFuelLoc::T(TEXT("NEAR"));
		case 1: return FFuelLoc::T(TEXT("MEDIUM"));
		case 2: return FFuelLoc::T(TEXT("FAR"));
		default: return FFuelLoc::T(TEXT("ULTRA"));
		}
	}
	case RowShadowSoftness:
	{
		switch (FMath::Clamp(S->ShadowSoftness, 0, 2))
		{
		case 0: return FFuelLoc::T(TEXT("SHARP"));
		case 1: return FFuelLoc::T(TEXT("STANDARD"));
		default: return FFuelLoc::T(TEXT("SOFT"));
		}
	}
	case RowAntiAliasing:
	{
		switch (FMath::Clamp(S->AAMethod, 0, 3))
		{
		case 0: return FFuelLoc::T(TEXT("OFF"));
		case 1: return TEXT("FXAA");
		case 2: return TEXT("TAA");
		default: return TEXT("TSR");
		}
	}
	case RowAAQuality: return AdvLevelName(S->AntiAliasingQuality);
	case RowFOV: return FString::Printf(TEXT("%.0f DEG"), S->FOV);
	case RowSteerSens: return FString::Printf(TEXT("%.2fx"), S->SteerSensitivity);
	case RowDeadzone: return FString::Printf(TEXT("%.2f"), S->GamepadDeadzone);
	case RowRumble: return FString::Printf(TEXT("%.0f%%"), S->RumbleIntensity * 100.f);
	case RowAssist: return OnOffName(S->DriveAssist);
	case RowShowFPS: return OnOffName(S->ShowFPS);
	case RowDifficulty:
	{
		switch (S->Difficulty)
		{
		case 0: return FFuelLoc::T(TEXT("EASY"));
		case 1: return FFuelLoc::T(TEXT("NORMAL"));
		default: return FFuelLoc::T(TEXT("HARD"));
		}
	}
	case RowMasterVolume: return FString::Printf(TEXT("%.0f%%"), S->MasterVolume * 100.f);
	case RowSfxVolume: return FString::Printf(TEXT("%.0f%%"), S->SfxVolume * 100.f);
	case RowReflex:
	{
		// P65：Reflex 三态文本；本机不支持（非 NVIDIA / 驱动过旧 / 非 D3D12）时直接显示 UNAVAILABLE
		if (!S->bReflexAvailable) return FFuelLoc::T(TEXT("UNAVAILABLE"));
		switch (FMath::Clamp(S->ReflexMode, 0, 2))
		{
		case 0: return FFuelLoc::T(TEXT("OFF"));
		case 1: return FFuelLoc::T(TEXT("ON"));
		default: return FFuelLoc::T(TEXT("ON + BOOST"));
		}
	}
	case RowNoiseGrain: return OnOffName(S->NoiseGrain ? 1 : 0);
	case RowRacingLine: return OnOffName(S->RacingLine ? 1 : 0);
	case RowReset: return FFuelLoc::T(TEXT("PRESS CONFIRM"));
	default: return TEXT("");
	}
}

// ----------------------------------------------------------------------------
// 函数：RowMeter —— 返回选项行背后分段能量条的 0..1 填充比例（无能量条的行如开关/语言返回 -1）：
//   预设/阴影/视距/特效/后处理/车辆画质/GI/反射/AA 为 (档位+1)/4，贴图清晰度 (档+1)/3，分辨率缩放 (值-40)/60，
//   虚拟阴影开=1 关=0.25，分辨率/帧限为 (索引+1)/总数，FOV (值-66)/38，转向灵敏度 (值-0.5)/1.0，死区 (值-0.04)/0.28，
//   震动 值*0.75+0.25，驾驶辅助/显示 FPS 开关，难度 (值+1)/3。
// ----------------------------------------------------------------------------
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
	case RowTextureClarity: return (FMath::Clamp(S->TextureClarity, 0, 2) + 1) / 3.f;
	case RowVehicleQuality: return (FMath::Clamp(S->VehicleQuality, 0, 3) + 1) / 4.f;
	case RowGI: return (ClampLevel(S->GIQuality) + 1) / 4.f;
	case RowReflections: return (ClampLevel(S->ReflectionQuality) + 1) / 4.f;
	case RowVirtualShadows: return (FMath::Clamp(S->ShadowTech, 0, 2) + 1) / 3.f;
	case RowShadowDistance: return (FMath::Clamp(S->ShadowDistance, 0, 3) + 1) / 4.f;
	case RowShadowSoftness: return (FMath::Clamp(S->ShadowSoftness, 0, 2) + 1) / 3.f;
	case RowAntiAliasing: return (FMath::Clamp(S->AAMethod, 0, 3) + 1) / 4.f;
	case RowAAQuality: return (ClampLevel(S->AntiAliasingQuality) + 1) / 4.f;
	case RowResolution: return (S->ResolutionIndex + 1.f) / (float)Resolutions().Num();
	case RowFrameRateLimit: return (IndexOfFrameLimit(S->FrameRateLimit) + 1.f) / (float)GNumFrameLimits;
	case RowFOV: return FMath::Clamp((S->FOV - 66.f) / 38.f, 0.f, 1.f);
	case RowSteerSens: return FMath::Clamp((S->SteerSensitivity - 0.5f) / 1.0f, 0.f, 1.f);
	case RowDeadzone: return FMath::Clamp((S->GamepadDeadzone - 0.04f) / 0.28f, 0.f, 1.f);
	case RowRumble: return FMath::Clamp(S->RumbleIntensity * 0.75f + 0.25f, 0.25f, 1.f);
	case RowAssist: return S->DriveAssist ? 1.f : 0.25f;
	case RowShowFPS: return S->ShowFPS ? 1.f : 0.25f;
	case RowDifficulty: return (FMath::Clamp(S->Difficulty, 0, 2) + 1) / 3.f;
	case RowMasterVolume: return FMath::Clamp(S->MasterVolume * 0.875f + 0.125f, 0.125f, 1.f);
	case RowSfxVolume: return FMath::Clamp(S->SfxVolume * 0.875f + 0.125f, 0.125f, 1.f);
	case RowReflex: return (FMath::Clamp(S->ReflexMode, 0, 2) + 1) / 3.f;
	case RowNoiseGrain: return S->NoiseGrain ? 1.f : 0.25f;
	case RowRacingLine: return S->RacingLine ? 1.f : 0.25f;
	default: return -1.f;
	}
}

// ----------------------------------------------------------------------------
// 函数：RowCvar —— 返回能量条下方的渲染器映射说明（把当前行值换算为实际生效的引擎控制台变量/接口，如
//   sg.ShadowQuality、r.ScreenPercentage、r.MipMapLODBias 与 r.Streaming.PoolSize、r.MotionBlurQuality、车辆画质对应的阴影与
//   车轮特效倍率、r.VSync、t.MaxFPS、r.Lumen.DiffuseIndirect.Allow、r.Lumen.Reflections.Allow、r.Shadow.Virtual.Enable、
//   r.AntiAliasingMethod、CameraComponent::SetFieldOfView、XInput 死区/震动、HUD FPS、AI 速度系数 0.94/1.0/1.045 等）。
// ----------------------------------------------------------------------------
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
	case RowTextureClarity:
	{
		const int32 Base = (S->QualityPreset <= 3) ? S->QualityPreset : ClampLevel(S->BaseQuality);
		const int32 C = FMath::Clamp(S->TextureClarity, 0, 2);
		return FString::Printf(TEXT("r.MipMapLODBias %.2f   r.Streaming.PoolSize %d"), ClarityMipBias(C), ClarityPoolMB(Base, C));
	}
	case RowMotionBlur: return FString::Printf(TEXT("r.MotionBlurQuality %d"), S->MotionBlur ? 3 : 0);
	case RowVehicleQuality:
	{
		const int32 VQ = FMath::Clamp(S->VehicleQuality, 0, 3);
		return FString::Printf(TEXT("vehicle shadows %d   headlight shadows %d   wheelFX %.2fx"),
			VQ >= 1 ? 1 : 0, VQ >= 3 ? 1 : 0, VQ == 0 ? 0.5f : (VQ == 1 ? 0.8f : (VQ == 2 ? 1.0f : 1.25f)));
	}
	case RowResolution: return TEXT("UGameUserSettings::SetScreenResolution");
	case RowWindowMode: return TEXT("UGameUserSettings::SetFullscreenMode");
	case RowVSync: return FString::Printf(TEXT("r.VSync %d"), S->VSync);
	case RowFrameRateLimit: return FString::Printf(TEXT("t.MaxFPS %d"), S->FrameRateLimit);
	case RowGI: return FString::Printf(TEXT("sg.GlobalIlluminationQuality %d   r.Lumen.DiffuseIndirect.Allow %d"), S->GIQuality, S->GIQuality > 0 ? 1 : 0);
	case RowReflections: return FString::Printf(TEXT("sg.ReflectionQuality %d   r.Lumen.Reflections.Allow %d"), S->ReflectionQuality, S->ReflectionQuality >= 2 ? 1 : 0);
	case RowVirtualShadows: return FString::Printf(TEXT("ShadowTech %d   r.Shadow.Virtual.Enable %d"), S->ShadowTech, S->ShadowTech == 0 ? 1 : 0);
	case RowShadowDistance: return FString::Printf(TEXT("r.Shadow.DistanceScale %.2f   r.Shadow.CSM.MaxCascades %d"), S->ShadowDistance <= 0 ? 0.65f : (S->ShadowDistance == 1 ? 1.0f : (S->ShadowDistance == 2 ? 1.45f : 2.0f)), S->ShadowDistance <= 0 ? 2 : (S->ShadowDistance == 1 ? 3 : 4));
	case RowShadowSoftness: return FString::Printf(TEXT("r.Shadow.MaxSoftKernelSize %d"), S->ShadowSoftness <= 0 ? 4 : (S->ShadowSoftness == 1 ? 8 : 16));
	case RowAntiAliasing: return FString::Printf(TEXT("r.AntiAliasingMethod %d"), S->AAMethod == 0 ? 0 : (S->AAMethod == 1 ? 1 : (S->AAMethod == 2 ? 2 : 4)));
	case RowAAQuality: return FString::Printf(TEXT("sg.AntiAliasingQuality %d"), S->AntiAliasingQuality);
	case RowFOV: return FString::Printf(TEXT("CameraComponent::SetFieldOfView %.0f"), S->FOV);
	case RowSteerSens: return FString::Printf(TEXT("steer * %.2f"), S->SteerSensitivity);
	case RowDeadzone: return FString::Printf(TEXT("XInput deadzone %.2f"), S->GamepadDeadzone);
	case RowRumble: return FString::Printf(TEXT("XInputSetState %.0f%%"), S->RumbleIntensity * 100.f);
	case RowAssist: return S->DriveAssist ? TEXT("assist ON") : TEXT("assist OFF");
	case RowShowFPS: return S->ShowFPS ? TEXT("HUD FPS ON") : TEXT("HUD FPS OFF");
	case RowDifficulty: return FString::Printf(TEXT("AI speed x%.2f"), S->Difficulty == 0 ? 0.94f : (S->Difficulty == 1 ? 1.0f : 1.045f));
	case RowMasterVolume: return FString::Printf(TEXT("FuelAudio::Master x%.2f"), S->MasterVolume);
	case RowSfxVolume: return FString::Printf(TEXT("FuelAudio::Sfx x%.2f"), S->SfxVolume);
	case RowReflex:
	{
		if (!S->bReflexAvailable) return TEXT("UReflexBlueprintLibrary::GetReflexAvailable() = false");
		return FString::Printf(TEXT("UReflexBlueprintLibrary::SetReflexMode(%s)"), S->ReflexMode == 0 ? TEXT("Disabled") : (S->ReflexMode == 1 ? TEXT("Enabled") : TEXT("EnabledPlusBoost")));
	}
	case RowNoiseGrain: return FString::Printf(TEXT("r.Tonemapper.GrainQuantization %d   r.FilmGrain %d"), S->NoiseGrain ? 1 : 0, S->NoiseGrain ? 1 : 0);
	case RowRacingLine: return S->RacingLine ? TEXT("racing line ON") : TEXT("racing line OFF");
	default: return TEXT("");
	}
}
