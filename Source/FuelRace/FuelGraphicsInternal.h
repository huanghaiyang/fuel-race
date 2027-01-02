// ============================================================================
// 文件：FuelGraphicsInternal.h
// 所属模块：图形设置内部辅助（仅被 FuelGraphics.cpp 包含的匿名命名空间工具，不应在其他文件包含）
// 文件职责：
//   提供图形设置实现用到的常量表与无名工具函数：
//   - 分辨率缩放档 {50,60,70,80,90,100}（%）与帧率上限档 {0(不限),30,60,120,144,240} 及其数量；
//   - ClampPreset（0..4 预设）、ClampLevel（0..3 画质级别）；
//   - 贴图清晰度三级（0=1K、1=2K、2=4K）：所有地面/赛道/车辆贴图均为 4K，用 mip 偏移 (2-tier) 恰好采到 1024/2048/4096px，
//     无需另存资产且切换即时生效；ClarityMipBias：4K=0 偏置（负偏置曾试过，在 6GB 显卡上会把流送池顶爆导致贴图反而掉到模糊低 mip，已回退）；
//     ClarityPoolMB：按清晰度档与平台（Base≥2 为高配）给流送池预算（1K 800/1200MB、2K 1400/2200MB、4K 1800/3200MB）；
//   - PickDesktopDefaults：读取桌面分辨率，从可选分辨率中挑不超过桌面的最大一项；
//   - SyncPresetFromRows：各单项画质行一致时反推预设档（全 0..3 同级且 VSM 与其匹配），否则标为 CUSTOM(4)；
//   - TSRHistoryPercent：抗锯齿档对应 TSR 历史分辨率百分比（OFF/LOW 100%、HIGH 150%、EPIC 200%）；
//   - AdvLevelName：高级渲染档本地化名称（OFF/LOW/HIGH/EPIC）；
//   - IndexOfScale/IndexOfFrameLimit：把任意百分数/帧限值映射到最接近的档位索引。
// ============================================================================

#pragma once

namespace
{
	// ── 常量表：分辨率缩放可选档位（%）与帧率上限档位（0 表示不限）；后两行为各自元素个数 ──
	const int32 GResolutionScaleSteps[] = { 50, 60, 70, 80, 90, 100 };
	const int32 GFrameLimitValues[] = { 0, 30, 60, 120, 144, 240 };
	const int32 GNumFrameLimits = UE_ARRAY_COUNT(GFrameLimitValues);
	const int32 GNumScaleSteps = UE_ARRAY_COUNT(GResolutionScaleSteps);

	// 函数：ClampPreset / ClampLevel —— 预设档夹 0..4（0..3 为 LOW..ULTRA，4 为 CUSTOM）、画质级别夹 0..3 ──
	int32 ClampPreset(int32 P) { return FMath::Clamp(P, 0, 4); }
	int32 ClampLevel(int32 Q) { return FMath::Clamp(Q, 0, 3); }

	/** Texture clarity tiers (0 = 1K, 1 = 2K, 2 = 4K). Every shipped ground / road / vehicle texture is 4K, so a mip bias
	 *  of (2 - tier) samples the set at exactly 1024 / 2048 / 4096 px: no separate asset copies are needed and the switch is instant. */
// ----------------------------------------------------------------------------
// 函数：ClarityName —— 贴图清晰度档（0..2）→ 显示名 "1K" / "2K" / "4K"
// ----------------------------------------------------------------------------
inline 	const TCHAR* ClarityName(int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return TEXT("1K");
		case 1: return TEXT("2K");
		default: return TEXT("4K");
		}
	}
	/** P63 clarity: 4K tier keeps bias 0 (full 4096 px set); 2K / 1K tiers use half-step biases 0.5 / 1.5 (about 2.8K / 1.4K
	 *  effective texels) instead of whole mip drops, which looked mushy on a 4K display. A negative bias was tried and
	 *  reverted: on the 6 GB card it pushed the streaming pool over budget and textures fell back to blurry low mips. */
// ----------------------------------------------------------------------------
// 函数：ClarityMipBias —— 贴图清晰度档 → mip 偏置：1K=2.0、2K=1.0、4K=0.0
//   P87 修复：P63 曾把 2K/1K 改成半档 0.5/1.5（有效约 2.8K/1.4K），2K 与 4K 肉眼几乎无差别，
//   用户反馈“切到 4K 游玩后再切回 2K 失效，贴图还是 4K 的”。这里恢复 **整档 mip**：0=4096、+1=2048、+2=1024，
//   2K/1K 与 4K 有明确可辨的清晰度差，同时配合更小的流送池让高 mip 被流送器释放。
// ----------------------------------------------------------------------------
inline 	float ClarityMipBias(int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return 2.0f;
		case 1: return 1.0f;
		default: return 0.0f;   // 4K: full mip chain
		}
	}

	/** Streamer pool budget for the chosen texture clarity; 4K needs headroom, 1K stays light on 6 GB cards. */
// ----------------------------------------------------------------------------
// 函数：ClarityPoolMB —— 按平台（Base≥2 视为高配）与清晰度档（0=1K / 1=2K / 2=4K）返回纹理流送池预算（MB）：
//   低配 800/1400/1800，高配 1200/2200/3200；4K 需要更大余量，1K 在 6GB 显卡上保持轻量。
// ----------------------------------------------------------------------------
inline 	int32 ClarityPoolMB(int32 Base, int32 C)
	{
		switch (FMath::Clamp(C, 0, 2))
		{
		case 0: return Base >= 2 ? 1500 : 1200;
// P66-7（用户："充分利用内存及gpu"）：低配 1200/2000/2800、高配 1500/2800/4000（原低配 800/1400/1800、高配 1200/2200/3200），
// 配合 r.Streaming.LimitPoolSizeToVRAM=1 由引擎按实际 VRAM 封顶，把可用显存留给 4K mip 而不是空转
		case 1: return Base >= 2 ? 2800 : 2000;
		default: return Base >= 2 ? 4000 : 2800;
		}
	}

// ----------------------------------------------------------------------------
// 函数：PickDesktopDefaults —— 读取桌面分辨率（无效回退 2560×1440），遍历 FFuelGraphics::Resolutions() 选出不超过桌面的最大
//   分辨率索引写入 S->ResolutionIndex（作为默认全屏/无边框分辨率）。
// ----------------------------------------------------------------------------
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
// ----------------------------------------------------------------------------
// 函数：SyncPresetFromRows —— 让粗粒度预设档与每个单项画质行保持一致：若阴影/视距/特效/后处理/GI/反射/AA 全部同级 Q 且 VSM 与
//   Q≥1 匹配，则预设=Q、BaseQuality=Q；否则预设=CUSTOM(4)。
// ----------------------------------------------------------------------------
inline 	void SyncPresetFromRows(UFuelSaveGame* S)
	{
		const int32 Q = ClampLevel(S->ShadowQuality);
		if (ClampLevel(S->ViewDistanceQuality) == Q && ClampLevel(S->EffectsQuality) == Q && ClampLevel(S->PostProcessQuality) == Q
			&& ClampLevel(S->GIQuality) == Q && ClampLevel(S->ReflectionQuality) == Q && ClampLevel(S->AntiAliasingQuality) == Q
			&& S->AAMethod == 3 && S->ShadowTech == (Q >= 1 ? 0 : 1) && S->ShadowDistance == 1 && S->ShadowSoftness == 1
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
// ----------------------------------------------------------------------------
// 函数：TSRHistoryPercent —— 抗锯齿档 → TSR 历史分辨率百分比：OFF/LOW 100%、HIGH 150%、EPIC 200%（越高越清晰越吃显存/性能）。
// ----------------------------------------------------------------------------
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

// 函数：AdvLevelName —— 高级渲染档 0..3 → 本地化名称 OFF / LOW / HIGH / EPIC（经 FFuelLoc::T 取当前语言文本）──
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

// 函数：IndexOfScale —— 把任意缩放百分比映射到 GResolutionScaleSteps 中最接近的档位索引（用于旧存档/外部值归一化）──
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

// 函数：IndexOfFrameLimit —— 把任意帧率上限值映射到 GFrameLimitValues 中最接近的档位索引 ──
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
