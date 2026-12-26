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

// P27: live vehicle-only quality tier (set by Apply, read by the vehicle + wheel-FX systems every tick).
static int32 GVehicleQuality = 2;

int32 FFuelGraphics::GetVehicleQuality()
{
	return FMath::Clamp(GVehicleQuality, 0, 3);
}

float FFuelGraphics::GetVehicleFxScale()
{
	// LOW 0.5 / MEDIUM 0.8 / HIGH 1.0 / ULTRA 1.25 wheel dust + gravel + grain emission budget
	switch (GetVehicleQuality())
	{
	case 0: return 0.5f;
	case 1: return 0.8f;
	case 2: return 1.0f;
	default: return 1.25f;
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
	S->TextureClarity = 2; // 4K textures
	S->VehicleQuality = 2;  // P27: vehicle-only quality HIGH (independent of the world preset)
	S->GIQuality = 2;
	S->ReflectionQuality = 2;
	S->VirtualShadows = 1;
	S->AntiAliasingQuality = 2;
	S->ResolutionScale = 100;
	// P1 clarity: motion blur defaults OFF (it smeared the 4K ground detail while driving); can be re-enabled in Options.
	S->MotionBlur = 0;
	S->WindowMode = 1; // borderless at desktop resolution
	S->VSync = 1;
	S->FrameRateLimit = 0;
	PickDesktopDefaults(S);
	// Language and P1 driving options are preferences, not graphics: a defaults reset leaves them untouched.
	S->GraphicsVersion = 6;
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
		// Profiles written before the language row existed start on the game's default language (Simplified Chinese, P17).
		if (S->Language < 0) S->Language = FFuelLoc::DefaultLanguage();
		S->GraphicsVersion = 2;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 3)
	{
		// Profiles written before the texture clarity row existed default to the full 4K texture set.
		S->TextureClarity = 2;
		S->GraphicsVersion = 3;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 4)
	{
		// Profiles written before the advanced rendering rows existed inherit the preset's GI / reflection / AA
		// levels and keep virtual shadow maps on (cascaded shadows for the LOW preset).
		const int32 L = FMath::Clamp(S->BaseQuality, 0, 3);
		S->GIQuality = L;
		S->ReflectionQuality = L;
		S->AntiAliasingQuality = L;
		S->VirtualShadows = L >= 1 ? 1 : 0;
		S->GraphicsVersion = 4;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 5)
	{
		// P1: driving options / progression arrays introduced with profile version 5.
		S->FOV = 82.f;
		S->SteerSensitivity = 1.0f;
		S->GamepadDeadzone = 0.16f;
		S->RumbleIntensity = 1.0f;
		S->DriveAssist = 1;
		S->ShowFPS = 1;
		S->Difficulty = 1;
		S->GraphicsVersion = 5;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 6)
	{
		// P1 clarity pass: profiles written with motion blur on inherit the new OFF default (re-enable in Options).
		S->MotionBlur = 0;
		S->GraphicsVersion = 6;
		bUpgraded = true;
	}
	S->FOV = FMath::Clamp(S->FOV, 70.f, 100.f);
	S->SteerSensitivity = FMath::Clamp(S->SteerSensitivity, 0.6f, 1.4f);
	S->GamepadDeadzone = FMath::Clamp(S->GamepadDeadzone, 0.08f, 0.28f);
	S->RumbleIntensity = FMath::Clamp(S->RumbleIntensity, 0.f, 1.f);
	S->DriveAssist = S->DriveAssist ? 1 : 0;
	S->ShowFPS = S->ShowFPS ? 1 : 0;
	S->Difficulty = FMath::Clamp(S->Difficulty, 0, 2);
	S->MusicVolume = FMath::Clamp(S->MusicVolume, 0.f, 1.f);
	if (S->StageBests.Num() != 10)
	{
		const int32 OldN = S->StageBests.Num();
		S->StageBests.SetNum(10);
		for (int32 I = OldN; I < 10; ++I) S->StageBests[I] = -1.f;
	}
	if (S->Upgrades.Num() != 9)
	{
		S->Upgrades.SetNumZeroed(9);
	}
	for (int32& U : S->Upgrades) U = FMath::Clamp(U, 0, 3);
	if (S->TopTimes.Num() > 5) S->TopTimes.SetNum(5);
	S->FreeRideSprintBest = FMath::Max(0, S->FreeRideSprintBest);
	S->TextureClarity = FMath::Clamp(S->TextureClarity, 0, 2);
	S->VehicleQuality = FMath::Clamp(S->VehicleQuality, 0, 3); // P27: vehicle-only tier (never touched by the preset rows)
	S->GIQuality = ClampLevel(S->GIQuality);
	S->ReflectionQuality = ClampLevel(S->ReflectionQuality);
	S->AntiAliasingQuality = ClampLevel(S->AntiAliasingQuality);
	S->VirtualShadows = S->VirtualShadows ? 1 : 0;
	if (S->Language < 0) S->Language = FFuelLoc::DefaultLanguage();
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

	GVehicleQuality = FMath::Clamp(S->VehicleQuality, 0, 3); // P27: publish the vehicle-only tier to the vehicle / wheel-FX systems

	const int32 Base = (S->QualityPreset <= 3) ? S->QualityPreset : S->BaseQuality;
	const int32 Shadow = ClampLevel(S->ShadowQuality);
	const int32 ViewDist = ClampLevel(S->ViewDistanceQuality);
	const int32 Effects = ClampLevel(S->EffectsQuality);
	const int32 PostProc = ClampLevel(S->PostProcessQuality);
	const int32 GI = ClampLevel(S->GIQuality);
	const int32 Refl = ClampLevel(S->ReflectionQuality);
	const int32 AA = ClampLevel(S->AntiAliasingQuality);
	const int32 VSM = S->VirtualShadows ? 1 : 0;

	GUS->SetViewDistanceQuality(ViewDist);
	GUS->SetShadowQuality(Shadow);
	GUS->SetGlobalIlluminationQuality(GI);
	GUS->SetReflectionQuality(Refl);
	GUS->SetAntiAliasingQuality(AA);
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
	// ---- Advanced rendering overrides (live, each one independently switchable OFF) --------------------------
	// Lumen GI: the scalability group already turns r.Lumen.DiffuseIndirect.Allow off at level 0; the explicit
	// override keeps the state deterministic after a preset change or a console tweak.
	if (IConsoleVariable* GIAllow = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.DiffuseIndirect.Allow")))
	{
		GIAllow->Set(GI > 0 ? 1 : 0, ECVF_SetByGameSetting);
	}
	// Lumen reflections (level 1 = screen-space reflections only, level 0 = no reflections at all).
	if (IConsoleVariable* ReflAllow = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.Reflections.Allow")))
	{
		ReflAllow->Set(Refl >= 2 ? 1 : 0, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* SSRAmt = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SSR.Quality")))
	{
		SSRAmt->Set(Refl == 0 ? 0 : (Refl >= 3 ? 3 : 2), ECVF_SetByGameSetting);
	}
	// Virtual shadow maps toggle (OFF falls back to cascaded shadow maps).
	if (IConsoleVariable* VSMVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable")))
	{
		VSMVar->Set(VSM, ECVF_SetByGameSetting);
	}
	// Anti-aliasing: OFF selects no AA at all (method 0); LOW / HIGH / EPIC use TSR with increasing quality.
	if (IConsoleVariable* AAMethod = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod")))
	{
		AAMethod->Set(AA > 0 ? 4 : 0, ECVF_SetByGameSetting);
	}
	// UE 5.9 dropped the legacy r.PostProcessAAQuality cvar; the TSR quality ladder is driven by the
	// r.TSR.History.UpdateQuality / r.TSR.RejectionAntiAliasingQuality pair (0 = off ... 3 = max).
	// P1 clarity: the engine default for UpdateQuality is 3; the old ladder mapped HIGH (AA=2) to 2, i.e. below the
	// default, which visibly softened the 4K ground / gravel through TSR. HIGH and EPIC now run the top permutation.
	if (IConsoleVariable* TSRQ = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.History.UpdateQuality")))
	{
		TSRQ->Set(AA == 0 ? 0 : (AA == 1 ? 2 : 3), ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* TSRRej = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.RejectionAntiAliasingQuality")))
	{
		TSRRej->Set(AA == 0 ? 0 : (AA == 1 ? 1 : 2), ECVF_SetByGameSetting);
	}
	// Sharpness guard against TSR temporal softening: clamp velocity weight so fast strafing / camera whip leaves a
	// crisper current-frame contribution instead of smearing history (engine default weight clamp count is 4).
	if (IConsoleVariable* TSRClamp = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.Velocity.WeightClampingSampleCount")))
	{
		TSRClamp->Set(AA >= 2 ? 2.0f : 4.0f, ECVF_SetByGameSetting);
	}
	// v6 sharpness pass (4K textures): full anisotropic filtering on the ground / road / rock photo textures (the
	// road ribbon and desert floor are viewed at very grazing angles, where trilinear filtering smeared them), and a
	// higher TSR history resolution at HIGH/ULTRA so the temporal upscaler never softens the 4K detail.
	if (IConsoleVariable* AF = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MaxAnisotropy")))
	{
		AF->Set(Base >= 2 ? 16 : (Base == 1 ? 8 : 4), ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* TSR = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.History.ScreenPercentage")))
	{
		TSR->Set(TSRHistoryPercent(AA), ECVF_SetByGameSetting);
	}
	// 4K texture clarity control (1K / 2K / 4K): all world, road, scanned-rock and vehicle sets ship at 4096 px. The tier
	// drives the engine's global material mip bias r.MipMapLODBias (0 = full 4K, 1 = 2K mips, 2 = 1K mips). It is fed into
	// View.MaterialTextureMipBias every frame, so it takes effect instantly in editor -game and Shipping builds alike, keeps
	// anisotropic filtering intact on the shared world sampler, and also covers never_stream textures (shader-side bias).
	// r.Streaming.MipBias stays at 0 (it is ignored in editor builds and would double-blur cooked builds); the streamer pool
	// budget is sized per tier so 1K / 2K also free VRAM instead of keeping every 4K mip resident.
	const int32 Clarity = FMath::Clamp(S->TextureClarity, 0, 2);
	const float MipBias = ClarityMipBias(Clarity);
	const int32 PoolMB = ClarityPoolMB(Base, Clarity);
	if (IConsoleVariable* GlobalBias = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MipMapLODBias")))
	{
		GlobalBias->Set(MipBias, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* Pool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.PoolSize")))
	{
		Pool->Set(PoolMB, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* Bias = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.MipBias")))
	{
		Bias->Set(0, ECVF_SetByGameSetting);
	}

	// ---- P3 3A cinematic quality pass (quality-gated, live, ECVF_SetByGameSetting) -------------------------------
	// P10 perf rebalance: same feature set, no visible downgrade, but the most wasteful permutations are gone -
	//  * r.SkyAtmosphere.FastSkyLUT=1 at every tier: the full-res sky LUT was evaluated per sky pixel (and the engine's own
	//    "Fast Aerial Perspective ... will look wrong" on-screen warning fires when FastApplyOnOpaque runs without it).
	//  * Lumen gather / radiance cache / tracing octahedron at the engine default resolutions (the ULTRA-only bumps cost
	//    4-8x gather time for sub-pixel differences under TSR).
	//  * Lumen reflections stay half-res (DownsampleFactor 2), roughness trace kept at the HIGH tier value.
	//  * VSM SMRT directional shadows: 4 rays x 2 samples at every tier (8x4 at ULTRA measured 2-3x the VSM cost for a
	//    penumbra difference the desert sun angle makes invisible), shadow page LOD bias back to 0.
	//  * Volumetric fog froxel grid 12 px / 96 slices at HIGH+ (8 px / 128 = 4.1 M froxels was the single biggest
	//    full-screen cost; the fog volume is a 120 m dust shell, the coarser grid is visually indistinguishable).
	struct FQCVar { const TCHAR* Name; float Lo; float Hi; };
	static const FQCVar QCVars[] = {
		{ TEXT("r.Lumen.ScreenProbeGather.ScreenTraces"), 1.f, 1.f },
		{ TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), 16.f, 16.f },
		{ TEXT("r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution"), 16.f, 16.f },
		{ TEXT("r.Lumen.ScreenProbeGather.TracingOctahedronResolution"), 8.f, 8.f },
		{ TEXT("r.Lumen.Reflections.ScreenTraces"), 1.f, 1.f },
		{ TEXT("r.Lumen.Reflections.MaxRoughnessToTrace"), 0.4f, 0.5f },
		{ TEXT("r.Lumen.Reflections.DownsampleFactor"), 2.f, 2.f },
		{ TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional"), 4.f, 4.f },
		{ TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional"), 2.f, 2.f },
		{ TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), 0.f, 0.f },
		{ TEXT("r.VolumetricFog.GridPixelSize"), 16.f, 12.f },
		{ TEXT("r.VolumetricFog.GridSizeZ"), 64.f, 96.f },
		{ TEXT("r.SkyAtmosphere.FastSkyLUT"), 1.f, 1.f },
		{ TEXT("r.SkyAtmosphere.FastSkyLUT.Width"), 128.f, 256.f },
		{ TEXT("r.Tonemapper.Quality"), 3.f, 5.f },
		{ TEXT("r.BloomQuality"), 3.f, 5.f },
		{ TEXT("r.SceneColorFringeQuality"), 0.f, 1.f },
		{ TEXT("r.ContactShadows"), 0.f, 1.f },
		{ TEXT("r.DepthOfFieldQuality"), 1.f, 2.f },
	};
	const bool bHi3A = Base >= 2;
	for (const FQCVar& Q : QCVars)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Q.Name))
		{
			V->Set(bHi3A ? Q.Hi : Q.Lo, ECVF_SetByGameSetting);
		}
	}

	const TArray<FIntPoint>& R = Resolutions();
	const FIntPoint Res = R.IsValidIndex(S->ResolutionIndex) ? R[S->ResolutionIndex] : FIntPoint(1920, 1080);

	// P10 QA-only probe hook (never set in normal play): FR_PROBE_CVARS="name=value;name=value" forces console variables
	// AFTER the preset / scalability pass, so perf QA runs can A/B individual GPU cost buckets (clouds, Lumen, VSM, fog...).
	if (const FString Probe = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PROBE_CVARS")); !Probe.IsEmpty())
	{
		TArray<FString> Items;
		Probe.ParseIntoArray(Items, TEXT(";"), true);
		for (const FString& It : Items)
		{
			FString N, V;
			if (It.Split(TEXT("="), &N, &V))
			{
				if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(*N.TrimStartAndEnd()))
				{
					CV->Set(*V.TrimStartAndEnd(), ECVF_SetByGameSetting);
					UE_LOG(LogTemp, Display, TEXT("[FuelRace] PROBE cvar %s=%s"), *N.TrimStartAndEnd(), *V.TrimStartAndEnd());
				}
			}
		}
	}
	if (bApplyDisplay)
	{
		EWindowMode::Type Mode = EWindowMode::WindowedFullscreen;
		if (S->WindowMode == 0) Mode = EWindowMode::Fullscreen;
		else if (S->WindowMode == 2) Mode = EWindowMode::Windowed;
		GUS->SetScreenResolution(Res);
		GUS->SetFullscreenMode(Mode);
		GUS->ApplyResolutionSettings(false);
	}

	auto CVal = [](const TCHAR* Name) -> int32
	{
		const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name);
		return V ? V->GetInt() : -1;
	};
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Graphics applied: preset=%s base=%d shadow=%d view=%d fx=%d post=%d gi=%d refl=%d vsm=%d aa=%d clarity=%s mipBias=%.2f pool=%d scale=%d%% mb=%d fullscreenmode=%d res=%dx%d vsync=%d cap=%d displayApplied=%d tsrHist=%d | live: ssgi=%d sslr=%d ssr=%d vsm=%d aam=%d tsrq=%d tsrpct=%d aniso=%d poolMB=%d mb=%d"),
		*PresetName(S->QualityPreset), Base, Shadow, ViewDist, Effects, PostProc, GI, Refl, VSM, AA, ClarityName(Clarity), MipBias, PoolMB, S->ResolutionScale, S->MotionBlur,
		(int32)S->WindowMode, Res.X, Res.Y, S->VSync, S->FrameRateLimit, bApplyDisplay ? 1 : 0,
		TSRHistoryPercent(AA),
		CVal(TEXT("r.Lumen.DiffuseIndirect.Allow")), CVal(TEXT("r.Lumen.Reflections.Allow")), CVal(TEXT("r.SSR.Quality")),
		CVal(TEXT("r.Shadow.Virtual.Enable")), CVal(TEXT("r.AntiAliasingMethod")), CVal(TEXT("r.TSR.History.UpdateQuality")),
		CVal(TEXT("r.TSR.History.ScreenPercentage")), CVal(TEXT("r.MaxAnisotropy")), CVal(TEXT("r.Streaming.PoolSize")),
		CVal(TEXT("r.MotionBlurQuality")));
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] 3A pass (%s): lumenProbeRes=%d lumenDownsample=%d smrtRays=%d fogGrid=%d fogZ=%d fastSkyLUT=%d tonemapQ=%d bloomQ=%d"), bHi3A ? TEXT("HIGH") : TEXT("LOW"),
		CVal(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution")), CVal(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor")),
		CVal(TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional")), CVal(TEXT("r.VolumetricFog.GridPixelSize")), CVal(TEXT("r.VolumetricFog.GridSizeZ")),
		CVal(TEXT("r.SkyAtmosphere.FastSkyLUT")), CVal(TEXT("r.Tonemapper.Quality")), CVal(TEXT("r.BloomQuality")));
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
	S->GIQuality = P;
	S->ReflectionQuality = P;
	S->AntiAliasingQuality = P;
	S->VirtualShadows = P >= 1 ? 1 : 0;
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
	case RowTextureClarity:
	{
		// 3-state cycle: 1K -> 2K -> 4K -> 1K (confirm cycles forward as well).
		const int32 Old = FMath::Clamp(S->TextureClarity, 0, 2);
		S->TextureClarity = (Old + (DX > 0 ? 1 : 2)) % 3;
		return S->TextureClarity != Old;
	}
	case RowMotionBlur:
		S->MotionBlur = S->MotionBlur ? 0 : 1;
		return true;
	case RowVehicleQuality:
	{
		// P27: independent 4-step vehicle-only tier (LOW / MEDIUM / HIGH / ULTRA); does not touch the preset or any
		// world row, so a player can keep the world at LOW while the car keeps full shadow + dust detail (or vice versa).
		const int32 Old = FMath::Clamp(S->VehicleQuality, 0, 3);
		S->VehicleQuality = (Old + (DX > 0 ? 1 : 3)) % 4;
		GVehicleQuality = S->VehicleQuality;
		return S->VehicleQuality != Old;
	}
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
		S->bLangChosen = true; // P17: an explicit choice is the only thing that overrides the Simplified Chinese default
		FFuelLoc::SetLanguage(S->Language);
		return true;
	}
	case RowGI:
	{
		// 4-state advanced row: OFF -> LOW -> HIGH -> EPIC
		const int32 Old = ClampLevel(S->GIQuality);
		S->GIQuality = ClampLevel(Old + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->GIQuality != Old;
	}
	case RowReflections:
	{
		const int32 Old = ClampLevel(S->ReflectionQuality);
		S->ReflectionQuality = ClampLevel(Old + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->ReflectionQuality != Old;
	}
	case RowVirtualShadows:
		S->VirtualShadows = S->VirtualShadows ? 0 : 1;
		SyncPresetFromRows(S);
		return true;
	case RowAntiAliasing:
	{
		const int32 Old = ClampLevel(S->AntiAliasingQuality);
		S->AntiAliasingQuality = ClampLevel(Old + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->AntiAliasingQuality != Old;
	}
	case RowFOV:
	{
		const float Old = S->FOV;
		S->FOV = FMath::Clamp(S->FOV + (DX > 0 ? 2.f : -2.f), 70.f, 100.f);
		return !FMath::IsNearlyEqual(S->FOV, Old);
	}
	case RowSteerSens:
	{
		const float Old = S->SteerSensitivity;
		S->SteerSensitivity = FMath::Clamp(FMath::RoundToFloat((S->SteerSensitivity + (DX > 0 ? 0.05f : -0.05f)) * 20.f) / 20.f, 0.6f, 1.4f);
		return !FMath::IsNearlyEqual(S->SteerSensitivity, Old);
	}
	case RowDeadzone:
	{
		static const float Dz[] = { 0.08f, 0.12f, 0.16f, 0.20f, 0.24f, 0.28f };
		int32 Best = 0, BestD = MAX_int32;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Dz); ++I) { const int32 D = FMath::Abs(FMath::RoundToInt(Dz[I] * 100.f) - FMath::RoundToInt(S->GamepadDeadzone * 100.f)); if (D < BestD) { BestD = D; Best = I; } }
		const int32 Next = FMath::Clamp(Best + (DX > 0 ? 1 : -1), 0, (int32)UE_ARRAY_COUNT(Dz) - 1);
		const float Old = S->GamepadDeadzone;
		S->GamepadDeadzone = Dz[Next];
		return !FMath::IsNearlyEqual(S->GamepadDeadzone, Old);
	}
	case RowRumble:
	{
		static const float Rm[] = { 0.f, 0.35f, 0.7f, 1.f };
		int32 Best = 0, BestD = MAX_int32;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Rm); ++I) { const int32 D = FMath::Abs(FMath::RoundToInt(Rm[I] * 100.f) - FMath::RoundToInt(S->RumbleIntensity * 100.f)); if (D < BestD) { BestD = D; Best = I; } }
		const int32 Next = FMath::Clamp(Best + (DX > 0 ? 1 : -1), 0, (int32)UE_ARRAY_COUNT(Rm) - 1);
		const float Old = S->RumbleIntensity;
		S->RumbleIntensity = Rm[Next];
		return !FMath::IsNearlyEqual(S->RumbleIntensity, Old);
	}
	case RowAssist:
		S->DriveAssist = S->DriveAssist ? 0 : 1;
		return true;
	case RowShowFPS:
		S->ShowFPS = S->ShowFPS ? 0 : 1;
		return true;
	case RowDifficulty:
	{
		const int32 Old = S->Difficulty;
		S->Difficulty = ((S->Difficulty + (DX > 0 ? 1 : -1)) % 3 + 3) % 3;
		return S->Difficulty != Old;
	}
	default:
		return false;
	}
}

bool FFuelGraphics::RowConfirmable(int32 Row)
{
	return Row == RowPreset || Row == RowTextureClarity || Row == RowMotionBlur || Row == RowVSync || Row == RowLanguage
		|| Row == RowGI || Row == RowReflections || Row == RowVirtualShadows || Row == RowAntiAliasing
		|| Row == RowAssist || Row == RowShowFPS || Row == RowReset;
}

bool FFuelGraphics::RowConfirmToggles(int32 Row)
{
	return Row == RowTextureClarity || Row == RowMotionBlur || Row == RowVSync || Row == RowLanguage
		|| Row == RowGI || Row == RowReflections || Row == RowVirtualShadows || Row == RowAntiAliasing
		|| Row == RowAssist || Row == RowShowFPS;
}
