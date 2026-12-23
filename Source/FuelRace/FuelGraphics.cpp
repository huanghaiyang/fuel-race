#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "FuelSaveGame.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformMisc.h"

namespace
{
	const int32 GResolutionScaleSteps[] = { 50, 60, 70, 80, 90, 100 };
	const int32 GFrameLimitValues[] = { 0, 30, 60, 120, 144, 240 };
	const int32 GNumFrameLimits = UE_ARRAY_COUNT(GFrameLimitValues);
	const int32 GNumScaleSteps = UE_ARRAY_COUNT(GResolutionScaleSteps);

	int32 ClampPreset(int32 P) { return FMath::Clamp(P, 0, 4); }
	int32 ClampLevel(int32 Q) { return FMath::Clamp(Q, 0, 3); }

	/** Texture clarity tiers (0 = 1K, 1 = 2K, 2 = 4K). Every shipped ground / road / vehicle texture is 4K, so a mip bias
	 *  of (2 - tier) samples the set at exactly 1024 / 2048 / 4096 px: no separate asset copies are needed and the switch is instant. */
	const TCHAR* ClarityName(int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return TEXT("1K");
		case 1: return TEXT("2K");
		default: return TEXT("4K");
		}
	}
	/** P1 clarity: 4K tier keeps bias 0 (full 4096 px set); 2K / 1K tiers drop 1 / 2 mip levels. A negative bias was tried
	 *  and reverted: on the 6 GB card it pushed the streaming pool over budget and textures fell back to blurry low mips. */
	float ClarityMipBias(int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return 2.0f;
		case 1: return 1.0f;
		default: return 0.0f;   // 4K: full mip chain (a negative bias over-commits the 6 GB VRAM budget and the streamer drops mips instead)
		}
	}

	/** Streamer pool budget for the chosen texture clarity; 4K needs headroom, 1K stays light on 6 GB cards. */
	int32 ClarityPoolMB(int32 Base, int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return Base >= 2 ? 1200 : 800;
		case 1: return Base >= 2 ? 2200 : 1400;
		default: return Base >= 2 ? 3200 : 1800;
		}
	}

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

	/** Keep the coarse preset in sync with every individual quality row. */
	void SyncPresetFromRows(UFuelSaveGame* S)
	{
		const int32 Q = ClampLevel(S->ShadowQuality);
		if (ClampLevel(S->ViewDistanceQuality) == Q && ClampLevel(S->EffectsQuality) == Q && ClampLevel(S->PostProcessQuality) == Q
			&& ClampLevel(S->GIQuality) == Q && ClampLevel(S->ReflectionQuality) == Q && ClampLevel(S->AntiAliasingQuality) == Q
			&& S->VirtualShadows == (Q >= 1 ? 1 : 0))
		{
			S->QualityPreset = Q;
			S->BaseQuality = Q;
		}
		else
		{
			S->QualityPreset = 4;
		}
	}

	/** TSR history resolution for the AA quality level (OFF / LOW 100%, HIGH 150%, EPIC 200%). */
	int32 TSRHistoryPercent(int32 AAQ)
	{
		switch (ClampLevel(AAQ))
		{
		case 0:
		case 1: return 100;
		case 2: return 150;
		default: return 200;
		}
	}

	FString AdvLevelName(int32 Q)
	{
		switch (ClampLevel(Q))
		{
		case 0: return FFuelLoc::T(TEXT("OFF"));
		case 1: return FFuelLoc::T(TEXT("LOW"));
		case 2: return FFuelLoc::T(TEXT("HIGH"));
		default: return FFuelLoc::T(TEXT("EPIC"));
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
	S->TextureClarity = 2; // 4K textures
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
		// Profiles written before the language row existed follow the system locale from now on.
		if (S->Language < 0) S->Language = FFuelLoc::DetectSystemLanguage();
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
	S->GIQuality = ClampLevel(S->GIQuality);
	S->ReflectionQuality = ClampLevel(S->ReflectionQuality);
	S->AntiAliasingQuality = ClampLevel(S->AntiAliasingQuality);
	S->VirtualShadows = S->VirtualShadows ? 1 : 0;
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
	case RowTextureClarity: return FFuelLoc::T(TEXT("TEXTURE CLARITY"));
	case RowMotionBlur: return FFuelLoc::T(TEXT("MOTION BLUR"));
	case RowResolution: return FFuelLoc::T(TEXT("RENDER RESOLUTION"));
	case RowWindowMode: return FFuelLoc::T(TEXT("DISPLAY MODE"));
	case RowVSync: return FFuelLoc::T(TEXT("VERTICAL SYNC"));
	case RowFrameRateLimit: return FFuelLoc::T(TEXT("FRAME RATE LIMIT"));
	case RowLanguage: return FFuelLoc::T(TEXT("LANGUAGE"));
	case RowGI: return FFuelLoc::T(TEXT("LUMEN GLOBAL ILLUMINATION"));
	case RowReflections: return FFuelLoc::T(TEXT("LUMEN REFLECTIONS"));
	case RowVirtualShadows: return FFuelLoc::T(TEXT("VIRTUAL SHADOW MAPS"));
	case RowAntiAliasing: return FFuelLoc::T(TEXT("ANTI-ALIASING (TSR)"));
	case RowFOV: return FFuelLoc::T(TEXT("CAMERA FIELD OF VIEW"));
	case RowSteerSens: return FFuelLoc::T(TEXT("STEERING SENSITIVITY"));
	case RowDeadzone: return FFuelLoc::T(TEXT("GAMEPAD DEADZONE"));
	case RowRumble: return FFuelLoc::T(TEXT("GAMEPAD VIBRATION"));
	case RowAssist: return FFuelLoc::T(TEXT("DRIVE ASSIST"));
	case RowShowFPS: return FFuelLoc::T(TEXT("SHOW FPS COUNTER"));
	case RowDifficulty: return FFuelLoc::T(TEXT("AI DIFFICULTY"));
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
	case RowShadows: return FFuelLoc::T(TEXT("SHADOW MAPS, CASCADES, VOLUMETRIC FOG + PCSS QUALITY"));
	case RowViewDistance: return FFuelLoc::T(TEXT("r.ViewDistanceScale FOR FOLIAGE, PROPS AND DISTANT GEOMETRY"));
	case RowEffects: return FFuelLoc::T(TEXT("PARTICLES, WHEEL DUST, WEATHER FX AND TRANSLUCENCY"));
	case RowPostProcess: return FFuelLoc::T(TEXT("BLOOM, AMBIENT OCCLUSION, DEPTH OF FIELD, TONEMAPPER"));
	case RowTextureClarity: return FFuelLoc::T(TEXT("MAX TEXTURE RESOLUTION SAMPLED  //  r.MipMapLODBias  //  1K · 2K · 4K"));
	case RowMotionBlur: return FFuelLoc::T(TEXT("CAMERA MOTION BLUR  //  r.MotionBlurQuality"));
	case RowResolution: return FFuelLoc::T(TEXT("RENDER RESOLUTION  //  APPLIES IMMEDIATELY"));
	case RowWindowMode: return FFuelLoc::T(TEXT("FULLSCREEN EXCLUSIVE · BORDERLESS DESKTOP · WINDOWED"));
	case RowVSync: return FFuelLoc::T(TEXT("SYNCHRONISES PRESENTATION WITH THE DISPLAY REFRESH"));
	case RowFrameRateLimit: return FFuelLoc::T(TEXT("CAP THE FRAME RATE INDEPENDENTLY OF VSYNC"));
	case RowLanguage: return FFuelLoc::T(TEXT("LANGUAGE  //  APPLIES INSTANTLY AND SAVES TO THE PROFILE"));
	case RowGI: return FFuelLoc::T(TEXT("LUMEN DIFFUSE GI  //  sg.GlobalIlluminationQuality  //  OFF = NO LUMEN GI"));
	case RowReflections: return FFuelLoc::T(TEXT("LUMEN + SCREEN-SPACE REFLECTIONS  //  OFF = NO REFLECTIONS"));
	case RowVirtualShadows: return FFuelLoc::T(TEXT("VIRTUAL SHADOW MAPS  //  OFF = CASCADED SHADOW MAPS"));
	case RowAntiAliasing: return FFuelLoc::T(TEXT("TEMPORAL SUPER-RESOLUTION (TSR)  //  OFF = NO ANTI-ALIASING"));
	case RowFOV: return FFuelLoc::T(TEXT("CHASE / HOOD CAMERA FIELD OF VIEW  //  70 - 100 DEGREES  //  APPLIES LIVE"));
	case RowSteerSens: return FFuelLoc::T(TEXT("STEERING RESPONSE MULTIPLIER FOR PAD AND KEYBOARD  //  0.60 - 1.40"));
	case RowDeadzone: return FFuelLoc::T(TEXT("LEFT STICK DEAD-ZONE  //  RAISE IF THE CAR CREEPS ON ITS OWN"));
	case RowRumble: return FFuelLoc::T(TEXT("CONTROLLER VIBRATION STRENGTH  //  OFF · LOW · MEDIUM · FULL"));
	case RowAssist: return FFuelLoc::T(TEXT("SPEED-SENSITIVE STEERING STABILISER + EXTRA GRIP TUCK  //  OFF = RAW"));
	case RowShowFPS: return FFuelLoc::T(TEXT("DRAW A LIVE FRAME-RATE COUNTER IN THE HUD"));
	case RowDifficulty: return FFuelLoc::T(TEXT("AI OPPONENT PACE AND RUBBER-BAND FACTOR  //  EASY · NORMAL · HARD"));
	default: return FFuelLoc::T(TEXT("RESTORE HIGH PRESET, 4K TEXTURE CLARITY, 100% SCALE, NATIVE BORDERLESS, VSYNC ON, FULL GI + REFLECTIONS + VSM + TSR"));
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
	case RowTextureClarity: return FString(ClarityName(S->TextureClarity));
	case RowMotionBlur: return OnOffName(S->MotionBlur);
	case RowResolution: return ResolutionName(S->ResolutionIndex);
	case RowWindowMode: return WindowModeName(S->WindowMode);
	case RowVSync: return OnOffName(S->VSync);
	case RowFrameRateLimit: return FrameLimitName(S->FrameRateLimit);
	case RowLanguage: return FFuelLoc::LanguageName(S->Language < 0 ? FFuelLoc::GetLanguage() : S->Language);
	case RowGI: return AdvLevelName(S->GIQuality);
	case RowReflections: return AdvLevelName(S->ReflectionQuality);
	case RowVirtualShadows: return OnOffName(S->VirtualShadows);
	case RowAntiAliasing: return AdvLevelName(S->AntiAliasingQuality);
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
	case RowTextureClarity: return (FMath::Clamp(S->TextureClarity, 0, 2) + 1) / 3.f;
	case RowGI: return (ClampLevel(S->GIQuality) + 1) / 4.f;
	case RowReflections: return (ClampLevel(S->ReflectionQuality) + 1) / 4.f;
	case RowVirtualShadows: return S->VirtualShadows ? 1.f : 0.25f;
	case RowAntiAliasing: return (ClampLevel(S->AntiAliasingQuality) + 1) / 4.f;
	case RowResolution: return (S->ResolutionIndex + 1.f) / (float)Resolutions().Num();
	case RowFrameRateLimit: return (IndexOfFrameLimit(S->FrameRateLimit) + 1.f) / (float)GNumFrameLimits;
	case RowFOV: return FMath::Clamp((S->FOV - 66.f) / 38.f, 0.f, 1.f);
	case RowSteerSens: return FMath::Clamp((S->SteerSensitivity - 0.5f) / 1.0f, 0.f, 1.f);
	case RowDeadzone: return FMath::Clamp((S->GamepadDeadzone - 0.04f) / 0.28f, 0.f, 1.f);
	case RowRumble: return FMath::Clamp(S->RumbleIntensity * 0.75f + 0.25f, 0.25f, 1.f);
	case RowAssist: return S->DriveAssist ? 1.f : 0.25f;
	case RowShowFPS: return S->ShowFPS ? 1.f : 0.25f;
	case RowDifficulty: return (FMath::Clamp(S->Difficulty, 0, 2) + 1) / 3.f;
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
	case RowTextureClarity:
	{
		const int32 Base = (S->QualityPreset <= 3) ? S->QualityPreset : ClampLevel(S->BaseQuality);
		const int32 C = FMath::Clamp(S->TextureClarity, 0, 2);
		return FString::Printf(TEXT("r.MipMapLODBias %.2f   r.Streaming.PoolSize %d"), ClarityMipBias(C), ClarityPoolMB(Base, C));
	}
	case RowMotionBlur: return FString::Printf(TEXT("r.MotionBlurQuality %d"), S->MotionBlur ? 3 : 0);
	case RowResolution: return TEXT("UGameUserSettings::SetScreenResolution");
	case RowWindowMode: return TEXT("UGameUserSettings::SetFullscreenMode");
	case RowVSync: return FString::Printf(TEXT("r.VSync %d"), S->VSync);
	case RowFrameRateLimit: return FString::Printf(TEXT("t.MaxFPS %d"), S->FrameRateLimit);
	case RowGI: return FString::Printf(TEXT("sg.GlobalIlluminationQuality %d   r.Lumen.DiffuseIndirect.Allow %d"), S->GIQuality, S->GIQuality > 0 ? 1 : 0);
	case RowReflections: return FString::Printf(TEXT("sg.ReflectionQuality %d   r.Lumen.Reflections.Allow %d"), S->ReflectionQuality, S->ReflectionQuality >= 2 ? 1 : 0);
	case RowVirtualShadows: return FString::Printf(TEXT("r.Shadow.Virtual.Enable %d"), S->VirtualShadows);
	case RowAntiAliasing: return FString::Printf(TEXT("sg.AntiAliasingQuality %d   r.AntiAliasingMethod %d"), S->AntiAliasingQuality, S->AntiAliasingQuality > 0 ? 4 : 0);
	case RowFOV: return FString::Printf(TEXT("CameraComponent::SetFieldOfView %.0f"), S->FOV);
	case RowSteerSens: return FString::Printf(TEXT("steer * %.2f"), S->SteerSensitivity);
	case RowDeadzone: return FString::Printf(TEXT("XInput deadzone %.2f"), S->GamepadDeadzone);
	case RowRumble: return FString::Printf(TEXT("XInputSetState %.0f%%"), S->RumbleIntensity * 100.f);
	case RowAssist: return S->DriveAssist ? TEXT("assist ON") : TEXT("assist OFF");
	case RowShowFPS: return S->ShowFPS ? TEXT("HUD FPS ON") : TEXT("HUD FPS OFF");
	case RowDifficulty: return FString::Printf(TEXT("AI speed x%.2f"), S->Difficulty == 0 ? 0.94f : (S->Difficulty == 1 ? 1.0f : 1.045f));
	default: return TEXT("");
	}
}