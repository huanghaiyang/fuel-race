// ============================================================================
// 文件：FuelVoice.cpp
// 所属模块：语音播报（P68-2 实现）
// 文件职责：
//   实现 FuelVoice 命名空间：单通道语音队列 + 冷却 + 日志。
//   播放走 FuelAudio::Play2D（2D、不变调；全部 VO_* 为专业导航/领航员干声、无背景音乐 44.1kHz WAV）。
// ============================================================================

#include "FuelVoice.h"
#include "FuelAudio.h"
#include "Engine/World.h"
#include "Sound/SoundBase.h"

namespace
{
	double GBusyUntil = 0.0;              // 当前语音预计播完的时刻（FPlatformTime::Seconds 基准）
	double GPendingEarliest = 0.0;        // 待播项最早可播时刻
	FString GPendingLine;                 // 待播语音名
	float GPendingVol = 0.92f;            // 待播音量
	int32 GPendingPrio = 0;               // 待播优先级
	int32 GTotalPlays = 0;                // 本次会话累计播报条数（QA 日志）
	TMap<FName, double> GLineCooldown;    // 每条语音的冷却截止时刻

	void PlayNow(UWorld* World, const FString& Line, float Vol)
	{
		USoundBase* S = FuelAudio::Get(*Line);
		if (!S)
		{
			UE_LOG(LogTemp, Warning, TEXT("[FR-VOICE] missing voice asset: %s"), *Line);
			return;
		}
		FuelAudio::Play2D(World, *Line, FMath::Clamp(Vol, 0.f, 1.5f), 1.0f, 0.f);
		const double Now = FPlatformTime::Seconds();
		const float Dur = FMath::Clamp(static_cast<float>(S->GetDuration()), 0.25f, 8.f);
		GBusyUntil = Now + Dur;
		GLineCooldown.Add(FName(*Line), Now + Dur + 1.5);
		++GTotalPlays;
		UE_LOG(LogTemp, Display, TEXT("[FR-VOICE] play=%s dur=%.2fs vol=%.2f total=%d"), *Line, Dur, Vol, GTotalPlays);
	}
}

namespace FuelVoice
{
	void Announce(UWorld* World, const TCHAR* LineName, float Volume, int32 Priority)
	{
		if (!World || !LineName || !*LineName) return;
		const double Now = FPlatformTime::Seconds();
		const FName Key(LineName);
		if (const double* Cool = GLineCooldown.Find(Key))
		{
			if (Now < *Cool) return; // 同一句还在冷却
		}
		if (Now < GBusyUntil - 0.12)
		{
			// 正在播报别的语音：只有不低于待播项优先级的才进入待播位（高优先级可顶掉低优先级待播项）
			if (GPendingLine.IsEmpty() || Priority >= GPendingPrio)
			{
				GPendingLine = LineName;
				GPendingVol = Volume;
				GPendingPrio = Priority;
				GPendingEarliest = GBusyUntil + 0.05;
			}
			return;
		}
		PlayNow(World, FString(LineName), Volume);
	}

	void Tick(UWorld* World)
	{
		if (!World || GPendingLine.IsEmpty()) return;
		const double Now = FPlatformTime::Seconds();
		if (Now < GPendingEarliest || Now < GBusyUntil - 0.05) return;
		const FString Line = GPendingLine;
		const float Vol = GPendingVol;
		GPendingLine.Reset();
		GPendingPrio = 0;
		if (const double* Cool = GLineCooldown.Find(FName(*Line)))
		{
			if (Now < *Cool) return;
		}
		PlayNow(World, Line, Vol);
	}

	void Reset()
	{
		GPendingLine.Reset();
		GPendingPrio = 0;
		GPendingVol = 0.92f;
		GBusyUntil = 0.0;
		GPendingEarliest = 0.0;
		GLineCooldown.Reset();
	}

	bool IsSpeaking()
	{
		return FPlatformTime::Seconds() < GBusyUntil - 0.05;
	}
}