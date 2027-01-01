// ============================================================================
// 文件：FuelVoice.cpp
// 所属模块：语音播报（P68-2 实现；P94 重写为“组播”队列）
// 文件职责：
//   实现 FuelVoice 命名空间：单通道语音队列（单句 / 多段连播）+ 冷却 + 高优先级打断 + 日志。
//   播放走 FuelAudio::Play2D（2D、不变调、组件级 bAlwaysPlay 防裁剪；全部 VO_* 为领航员干声 44.1kHz WAV）。
//
// P94 队列模型：
//   - GActiveLines：当前正在播的一组语音（单句 = 1 条；路书连播 = N 条短词），GActiveIdx 为当前段；
//     每段播完后间隔 GSegmentGapSec 再播下一段，最后一段结束后间隔 GSeqTailSec 清空；
//   - GPendingLines：待播组（同一时间最多一组；Prio >= 待播优先级才覆盖，保证更新的路书/更高优先级赛事播报能顶替）；
//   - 打断：当前在播的是低优先级（路书 PrioLow）连播/单句，而新来的请求 >= PrioNormal 时，立即 Stop 当前段并抢播，
//     不再等路书整句念完（逆行/天气/过点/倒计时等赛事播报不被路书拖慢）；
//   - 冷却：仅对单句 Announce 生效（同句 时长 + 1.5s）；连播组由调用方（路书状态机）节流。
// ============================================================================

#include "FuelVoice.h"
#include "FuelAudio.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Sound/SoundBase.h"

namespace
{
	const double GSegmentGapSec = 0.06; // 连播段间气口（秒）
	const double GSeqTailSec = 0.12;    // 最后一段结束后的收尾（秒）

	TArray<FString> GActiveLines;       // 当前正在播的一组语音
	int32 GActiveIdx = 0;               // 当前播报段下标
	float GActiveVol = 0.92f;           // 当前组音量
	int32 GActivePrio = 0;              // 当前组优先级
	double GLineEnd = 0.0;              // 当前段预计结束时刻（FPlatformTime::Seconds 基准）
	TWeakObjectPtr<UAudioComponent> GActiveComp; // 当前段实际播放组件（用于高优先级打断时 Stop）

	TArray<FString> GPendingLines;      // 待播组
	float GPendingVol = 0.92f;
	int32 GPendingPrio = -1;

	int32 GTotalPlays = 0;              // 本次会话累计播报段数（QA 日志）
	TMap<FName, double> GLineCooldown;  // 单句冷却截止时刻

	// 是否忙碌：当前段还没到收尾，或本组后面还有待播段（段间隙也算忙，避免新语音插进连播中间）
	bool IsBusy(double Now)
	{
		if (GActiveLines.Num() == 0 || !GActiveLines.IsValidIndex(GActiveIdx))
		{
			return false;
		}
		return (GActiveIdx + 1 < GActiveLines.Num()) || Now < GLineEnd - 0.12;
	}

	// 播放组内第 Idx 段；记录该段结束时刻（缺资产则记当前时刻，由 Tick 立即跳过该段）
	void PlaySegment(UWorld* World, int32 Idx)
	{
		const FString& Line = GActiveLines[Idx];
		USoundBase* S = FuelAudio::Get(*Line);
		const double Now = FPlatformTime::Seconds();
		if (!S)
		{
			UE_LOG(LogTemp, Warning, TEXT("[FR-VOICE] missing voice asset: %s"), *Line);
			GLineEnd = Now;
			GActiveComp = nullptr;
			return;
		}
		UAudioComponent* AC = FuelAudio::Play2D(World, *Line, FMath::Clamp(GActiveVol, 0.f, 1.5f), 1.0f, 0.f);
		GActiveComp = AC;
		const float Dur = FMath::Clamp(static_cast<float>(S->GetDuration()), 0.15f, 8.f);
		GLineEnd = Now + Dur;
		++GTotalPlays;
		if (GActiveLines.Num() > 1)
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-VOICE] play=%s seg=%d/%d dur=%.2fs vol=%.2f total=%d"),
				*Line, Idx + 1, GActiveLines.Num(), Dur, GActiveVol, GTotalPlays);
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("[FR-VOICE] play=%s dur=%.2fs vol=%.2f total=%d"), *Line, Dur, GActiveVol, GTotalPlays);
			GLineCooldown.Add(FName(*Line), Now + Dur + 1.5);
		}
	}

	void StartNow(UWorld* World, const TArray<FString>& Lines, float Vol, int32 Prio)
	{
		GActiveLines = Lines;
		GActiveIdx = 0;
		GActiveVol = Vol;
		GActivePrio = Prio;
		PlaySegment(World, 0);
	}

	void Submit(UWorld* World, const TArray<FString>& Lines, float Vol, int32 Prio, bool bCheckCooldown)
	{
		if (!World || Lines.Num() == 0)
		{
			return;
		}
		const double Now = FPlatformTime::Seconds();
		if (bCheckCooldown)
		{
			if (const double* Cool = GLineCooldown.Find(FName(*Lines[0])))
			{
				if (Now < *Cool)
				{
					return; // 同一句还在冷却
				}
			}
		}
		if (IsBusy(Now))
		{
			// P94：Normal/High 级赛事播报到达时，若当前在播的是低优先级路书语音，立即打断并抢播（不把安全/赛程提示拖到路书念完）
			if (Prio >= FuelVoice::PrioNormal && GActivePrio < FuelVoice::PrioNormal)
			{
				if (UAudioComponent* AC = GActiveComp.Get())
				{
					AC->Stop();
				}
				GActiveComp = nullptr;
				UE_LOG(LogTemp, Display, TEXT("[FR-VOICE] preempt pace sequence at seg %d/%d by prio %d (%s)"),
					GActiveIdx + 1, GActiveLines.Num(), Prio, *Lines[0]);
				GActiveLines.Reset();
				GActiveIdx = 0;
				GLineEnd = 0.0;
			}
			else
			{
				// 正在播报别的语音：只有不低于待播项优先级的才进入待播位（同优先级后来者顶替，保持待播内容最新）
				if (GPendingLines.Num() == 0 || Prio >= GPendingPrio)
				{
					GPendingLines = Lines;
					GPendingVol = Vol;
					GPendingPrio = Prio;
				}
				return;
			}
		}
		// 不忙：清掉可能残留的空壳组后立即开播
		GActiveLines.Reset();
		GActiveIdx = 0;
		StartNow(World, Lines, Vol, Prio);
	}
}

namespace FuelVoice
{
	void Announce(UWorld* World, const TCHAR* LineName, float Volume, int32 Priority)
	{
		if (!World || !LineName || !*LineName)
		{
			return;
		}
		TArray<FString> Lines;
		Lines.Add(FString(LineName));
		Submit(World, Lines, Volume, Priority, true);
	}

	void AnnounceSequence(UWorld* World, const TArray<FString>& Lines, float Volume, int32 Priority)
	{
		if (!World || Lines.Num() == 0)
		{
			return;
		}
		Submit(World, Lines, Volume, Priority, false);
	}

	void Tick(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		const double Now = FPlatformTime::Seconds();
		if (GActiveLines.Num() > 0)
		{
			if (!GActiveLines.IsValidIndex(GActiveIdx))
			{
				GActiveLines.Reset();
				GActiveIdx = 0;
			}
			else if (GActiveIdx + 1 < GActiveLines.Num())
			{
				// 还有下一段：当前段播完 + 气口后推进
				if (Now >= GLineEnd + GSegmentGapSec)
				{
					++GActiveIdx;
					PlaySegment(World, GActiveIdx);
				}
				return; // 连播中，待播组等整组播完（高优先级已在 Submit 里打断）
			}
			else if (Now >= GLineEnd + GSeqTailSec)
			{
				// 最后一段播完：清空当前组，继续尝试接播待播组
				GActiveLines.Reset();
				GActiveIdx = 0;
				GActiveComp = nullptr;
			}
			else
			{
				return; // 最后一段还在播
			}
		}
		if (GPendingLines.Num() == 0)
		{
			return;
		}
		if (Now < GLineEnd + GSegmentGapSec)
		{
			return;
		}
		// 单句待播项沿用同句冷却（与旧行为一致）；连播组不加冷却
		if (GPendingLines.Num() == 1)
		{
			if (const double* Cool = GLineCooldown.Find(FName(*GPendingLines[0])))
			{
				if (Now < *Cool)
				{
					GPendingLines.Reset();
					GPendingPrio = -1;
					return;
				}
			}
		}
		TArray<FString> Lines = MoveTemp(GPendingLines);
		GPendingLines.Reset();
		const float Vol = GPendingVol;
		const int32 Prio = GPendingPrio;
		GPendingPrio = -1;
		StartNow(World, Lines, Vol, Prio);
	}

	void Reset()
	{
		GActiveLines.Reset();
		GActiveIdx = 0;
		GActiveVol = 0.92f;
		GActivePrio = 0;
		GLineEnd = 0.0;
		GActiveComp = nullptr;
		GPendingLines.Reset();
		GPendingVol = 0.92f;
		GPendingPrio = -1;
		GLineCooldown.Reset();
	}

	bool IsSpeaking()
	{
		return GActiveLines.Num() > 0;
	}
}
