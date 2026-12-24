#pragma once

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
inline 	const TCHAR* ClarityName(int32 C)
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
inline 	float ClarityMipBias(int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return 2.0f;
		case 1: return 1.0f;
		default: return 0.0f;   // 4K: full mip chain (a negative bias over-commits the 6 GB VRAM budget and the streamer drops mips instead)
		}
	}

	/** Streamer pool budget for the chosen texture clarity; 4K needs headroom, 1K stays light on 6 GB cards. */
inline 	int32 ClarityPoolMB(int32 Base, int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return Base >= 2 ? 1200 : 800;
		case 1: return Base >= 2 ? 2200 : 1400;
		default: return Base >= 2 ? 3200 : 1800;
		}
	}

inline 	void PickDesktopDefaults(UFuelSaveGame* S)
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
inline 	void SyncPresetFromRows(UFuelSaveGame* S)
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
inline 	int32 TSRHistoryPercent(int32 AAQ)
	{
		switch (ClampLevel(AAQ))
		{
		case 0:
		case 1: return 100;
		case 2: return 150;
		default: return 200;
		}
	}

inline 	FString AdvLevelName(int32 Q)
	{
		switch (ClampLevel(Q))
		{
		case 0: return FFuelLoc::T(TEXT("OFF"));
		case 1: return FFuelLoc::T(TEXT("LOW"));
		case 2: return FFuelLoc::T(TEXT("HIGH"));
		default: return FFuelLoc::T(TEXT("EPIC"));
		}
	}

inline 	int32 IndexOfScale(int32 Pct)
	{
		int32 Best = GNumScaleSteps - 1, BestD = MAX_int32;
		for (int32 i = 0; i < GNumScaleSteps; ++i)
		{
			const int32 D = FMath::Abs(GResolutionScaleSteps[i] - Pct);
			if (D < BestD) { BestD = D; Best = i; }
		}
		return Best;
	}

inline 	int32 IndexOfFrameLimit(int32 F)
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
