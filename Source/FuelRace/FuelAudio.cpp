// ============================================================================
// 文件：FuelAudio.cpp
// 所属模块：音频（P62 全局音频工具实现；P65 增强：强引用缓存 + 循环登记/自愈看门狗）
// 文件职责：
//   实现 FuelAudio 命名空间：音效懒加载与常驻缓存、全局音量混音、2D/3D 一次性播放、循环组件驱动 DriveLoop、
//   音频自愈看门狗 TickHealth。
// P65 修复说明（用户反馈“偶现进入游戏没有声音”）：
//   1) 旧实现给每帧请求的循环组件没有“抗裁剪”保护：引擎 FAudioDevice 的声道预算只有 32（日志 AudioDevice MaxSources: 32），
//      超出时按 GetVolumeWeightedPriority() 排序把最弱的声音 StopWithoutNotification 掉；引擎怠速层/风沙环境层音量小（~0.1），
//      重踩油门/碾压/碰撞一次性音效密集时最先被挤掉，循环层断掉后整局听感“没声音”。
//      → 现在 DriveLoop 给循环组件置 bAlwaysPlay=true（引擎内部 Priority=MAX 且忽略音量加权，永不被声道上限裁剪）。
//   2) 旧缓存放 TWeakObjectPtr：每轮 GC 后弱引用失效，下一次切换/触发一次性音效要在游戏线程同步 LoadObject 重新读盘，
//      期间若加载未就绪则静默失败。→ 现在强引用常驻（AddToRoot），加载一次永久可用。
//   3) Play() 在音频设备缺失/混音器未就绪时会静默失败（不置 ActiveCount）。→ TickHealth / DriveLoop 持续失败 0.3s 即硬复位重试，
//      设备指针变化（丢失→恢复/重建）时批量复位全部循环组件重新起播，并打印 [FuelAudio] 诊断日志。
// ============================================================================

#include "FuelAudio.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	// 全局音量（0..1），默认 0.85 与 UFuelSaveGame 一致；由 FFuelGraphics::Apply / 选项界面通过 SetMix 写入
	float GMasterVolume = 0.85f;
	float GSfxVolume = 0.85f;

	// P65 强引用缓存：名称 → 音效（已 AddToRoot，常驻内存，GC 不会回收；项目音频共 40 余个，体积极小）
	TMap<FString, TObjectPtr<USoundBase>> GSoundCache;

	// ------------------------------------------------------------------------
	// P65 循环登记表：DriveLoop 用到的每个 UAudioComponent 一条记录（弱引用组件，不延长其生命周期）
	// ------------------------------------------------------------------------
	struct FLoopTrack
	{
		TWeakObjectPtr<UAudioComponent> Comp; // 被驱动的循环组件
		FString Name;                         // 当前请求的音效名（便于日志）
		float WantVol = 0.f;                  // 最近一次 DriveLoop 请求的原始音量（未乘增益；0 = 当前不该发声）
		double FailSince = 0.0;               // 进入“该发声但未在播放”状态的时间（0 = 当前正常）
		double LastKickTime = 0.0;            // 上次硬复位时间（防止每帧复位）
		int32 Kicks = 0;                      // 连续硬复位次数
		bool bAudibleLast = false;            // 上一帧是否在响（用于状态切换日志）
	};

	TArray<FLoopTrack> GLoops;
	void* GLastAudioDevice = nullptr; // 上一帧主音频设备指针（用于检测丢失 / 重建）
	bool bGFirstAudibleLogged = false;
	double GLastHealthLogTime = 0.0;
	int32 GHealthLogs = 0;

	// 取（或新建）循环组件对应的登记记录
	FLoopTrack& FindOrAddLoop(UAudioComponent* Comp)
	{
		for (FLoopTrack& T : GLoops)
		{
			if (T.Comp.Get() == Comp)
			{
				return T;
			}
		}
		FLoopTrack& T = GLoops.AddDefaulted_GetRef();
		T.Comp = Comp;
		return T;
	}

	// 循环组件硬复位：Stop 清掉 ActiveSound，清 Sound 迫使下一帧 DriveLoop 重新 SetSound + Play
	void HardResetLoop(FLoopTrack& T, double Now, const TCHAR* Why)
	{
		T.LastKickTime = Now;
		++T.Kicks;
		if (UAudioComponent* C = T.Comp.Get())
		{
			C->Stop();
			C->SetSound(nullptr);
			C->SetVolumeMultiplier(0.f);
			// 保持抗裁剪标记（SetSound/Stop 不会清 bAlwaysPlay，这里再兜底一次）
			C->bAlwaysPlay = true;
		}
		UE_LOG(LogTemp, Warning, TEXT("[FuelAudio] loop '%s' wanted vol %.3f but not playing for %.2fs (%s) - hard reset #%d"),
			*T.Name, T.WantVol, Now - T.FailSince, Why, T.Kicks);
	}
}

namespace FuelAudio
{
	void SetMix(float InMaster, float InSfx)
	{
		GMasterVolume = FMath::Clamp(InMaster, 0.f, 1.f);
		GSfxVolume = FMath::Clamp(InSfx, 0.f, 1.f);
	}

	float GetMasterVolume() { return GMasterVolume; }
	float GetSfxVolume() { return GSfxVolume; }

	float SfxGain()
	{
		const float G = GMasterVolume * GSfxVolume;
		return FMath::IsFinite(G) ? FMath::Clamp(G, 0.f, 1.f) : 0.85f * 0.85f;
	}

	// ------------------------------------------------------------------------
	// Get：按名称取音效。P65：强引用缓存 + AddToRoot，加载一次永久持有（全项目音频合计 < 10MB）。
	// ------------------------------------------------------------------------
	USoundBase* Get(const TCHAR* Name)
	{
		if (!Name || !*Name)
		{
			return nullptr;
		}
		const FString Key(Name);
		if (TObjectPtr<USoundBase>* Found = GSoundCache.Find(Key))
		{
			return Found->Get();
		}
		const FString Path = FString::Printf(TEXT("/Game/FuelRace/Audio/%s.%s"), *Key, *Key);
		USoundBase* Loaded = LoadObject<USoundBase>(nullptr, *Path);
		if (Loaded)
		{
			// 只在游戏线程调用（Play2D / DriveLoop / SetupAudio 均是游戏线程）
			if (!Loaded->IsRooted())
			{
				Loaded->AddToRoot();
			}
			GSoundCache.Add(Key, Loaded);
			return Loaded;
		}
		// 加载失败不写缓存（下次重试，允许资产稍后才可用）
		return nullptr;
	}

	// ------------------------------------------------------------------------
	// Play2D：2D 一次性（UI / 赛事提示 / 车辆瞬态音 / 语音）。音量自动乘 SfxGain，可选随机变调。
	// P94：不再用 fire-and-forget 的 PlaySound2D，而是 CreateSound2D + 组件级 bAlwaysPlay + 手动 Play 并返回组件：
	//   - bAlwaysPlay 让 WaveInstance->Priority 直接取 MAX（引擎 32 声道预算裁剪时永不淘汰语音/提示）；
	//   - 返回组件给 FuelVoice 在“高优先级赛事播报打断路书连播”时 Stop 正在播出的那一段。
	// ------------------------------------------------------------------------
	UAudioComponent* Play2D(UWorld* World, const TCHAR* Name, float Volume, float Pitch, float PitchJitter)
	{
		if (!World || !World->GetAudioDeviceRaw())
		{
			return nullptr;
		}
		USoundBase* S = Get(Name);
		if (!S)
		{
			return nullptr;
		}
		float P = Pitch;
		if (PitchJitter > 0.f)
		{
			P += FMath::FRandRange(-PitchJitter, PitchJitter);
		}
		UAudioComponent* AC = UGameplayStatics::CreateSound2D(World, S, Volume * SfxGain(), P, 0.f, nullptr, false, true);
		if (!AC)
		{
			return nullptr;
		}
		AC->bAlwaysPlay = true;
		AC->Play(0.f);
		return AC;
	}

	// ------------------------------------------------------------------------
	// PlayAt：3D 定位一次性（带线性衰减半径），音量自动乘 SfxGain。
	// ------------------------------------------------------------------------
	void PlayAt(UWorld* World, const TCHAR* Name, const FVector& LocationCm, float Volume, float Pitch, float RadiusCm, float PitchJitter)
	{
		if (!World || !World->GetAudioDeviceRaw())
		{
			return;
		}
		USoundBase* S = Get(Name);
		if (!S)
		{
			return;
		}
		float P = Pitch;
		if (PitchJitter > 0.f)
		{
			P += FMath::FRandRange(-PitchJitter, PitchJitter);
		}
		USoundAttenuation* Atten = NewObject<USoundAttenuation>(World);
		Atten->Attenuation.bAttenuate = true;
		Atten->Attenuation.bSpatialize = true;
		Atten->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
		Atten->Attenuation.AttenuationShapeExtents = FVector(RadiusCm * 0.25f);
		Atten->Attenuation.FalloffDistance = RadiusCm;
		UGameplayStatics::PlaySoundAtLocation(World, S, LocationCm, Volume * SfxGain(), P, 0.f, Atten);
	}

	// ------------------------------------------------------------------------
	// DriveLoop：循环组件驱动（P65 增强：抗声道裁剪 + 自愈登记）
	// ------------------------------------------------------------------------
	void DriveLoop(UAudioComponent* Comp, const TCHAR* Name, float Volume, float Pitch, float Gain)
	{
		if (!Comp)
		{
			return;
		}
		UWorld* World = Comp->GetWorld();
		if (!World || !World->GetAudioDeviceRaw())
		{
			return;
		}
		USoundBase* S = Get(Name);
		const double Now = FPlatformTime::Seconds();
		const FString Key(Name ? Name : TEXT(""));
		FLoopTrack& T = FindOrAddLoop(Comp);
		if (T.Name != Key)
		{
			T.Name = Key;
			T.FailSince = 0.0;
			T.Kicks = 0;
		}

		if (!S)
		{
			// 资产缺失：记为失败，由 TickHealth 周期打印告警便于定位
			T.WantVol = Volume;
			if (T.FailSince <= 0.0)
			{
				T.FailSince = Now;
				UE_LOG(LogTemp, Warning, TEXT("[FuelAudio] missing sound asset '%s' for loop"), *Key);
			}
			return;
		}

		// P65 关键修复：循环铺底永远高于一次性音效的优先级，不会被 32 声道上限裁掉
		if (!Comp->bAlwaysPlay)
		{
			Comp->bAlwaysPlay = true;
		}
		// 若被外部复位过（TickHealth / 设备重建），重新挂 Sound
		if (Comp->Sound != S)
		{
			Comp->SetSound(S);
		}

		const float G = (Gain >= 0.f) ? Gain : SfxGain();
		const bool bWants = (Volume > 0.003f) && (G > 0.0005f);
		if (bWants)
		{
			T.WantVol = Volume;
			if (!Comp->IsPlaying())
			{
				Comp->Play();
			}
			if (!Comp->IsPlaying())
			{
				// Play() 没生效：音频设备/混音器还没就绪或起步失败——进入失败计时，持续失败则硬复位重试
				if (T.FailSince <= 0.0)
				{
					T.FailSince = Now;
				}
				if (Now - T.FailSince > 0.3 && Now - T.LastKickTime > 0.3)
				{
					HardResetLoop(T, Now, TEXT("Play() did not start"));
				}
				T.bAudibleLast = false;
				return;
			}
			// 成功起播：清失败计时
			T.FailSince = 0.0;
			T.Kicks = 0;
			Comp->SetVolumeMultiplier(FMath::Clamp(Volume * G, 0.f, 1.f));
			Comp->SetPitchMultiplier(FMath::Clamp(Pitch, 0.25f, 4.f));
			if (!T.bAudibleLast)
			{
				T.bAudibleLast = true;
				UE_LOG(LogTemp, Verbose, TEXT("[FuelAudio] loop '%s' started (vol %.3f gain %.3f pitch %.2f)"), *Key, Volume, G, Pitch);
			}
		}
		else
		{
			T.WantVol = 0.f;
			T.FailSince = 0.0;
			T.Kicks = 0;
			if (Comp->IsPlaying())
			{
				Comp->SetVolumeMultiplier(0.f);
			}
			T.bAudibleLast = false;
		}
	}

	// ------------------------------------------------------------------------
	// TickHealth：音频自愈看门狗（每帧调用；只做 O(循环数) 的轻量检查）
	// ------------------------------------------------------------------------
	void TickHealth(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		const double Now = FPlatformTime::Seconds();
		void* Dev = (void*)World->GetAudioDeviceRaw();
		const bool bDevValid = (Dev != nullptr);

		// ① 主音频设备指针变化：丢失 / 恢复 / 重建
		if (Dev != GLastAudioDevice)
		{
			if (bDevValid)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelAudio] audio device ready/changed, resetting %d loop components so they restart on the current device"), GLoops.Num());
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[FuelAudio] audio device LOST, resetting %d loop components so they restart when the device returns"), GLoops.Num());
			}
			GLastAudioDevice = Dev;
			// 设备变了（原 ActiveSound 都挂在旧设备上）：清掉所有循环组件的 ActiveSound，下一帧 DriveLoop 会在当前设备上重播
			for (FLoopTrack& T : GLoops)
			{
				if (UAudioComponent* C = T.Comp.Get())
				{
					C->Stop();
					C->SetVolumeMultiplier(0.f);
					C->bAlwaysPlay = true;
				}
				T.FailSince = 0.0;
				T.Kicks = 0;
				T.bAudibleLast = false;
			}
		}
		if (!bDevValid)
		{
			return; // 没有音频设备时 DriveLoop 也不会尝试起播，等设备回来由上一分支统一复位后重播
		}

		// ② 清理已销毁组件的登记 + 检查“想要发声却没在播放”的循环
		int32 NumRegistered = 0, NumPlaying = 0, NumFailing = 0;
		for (int32 i = GLoops.Num() - 1; i >= 0; --i)
		{
			FLoopTrack& T = GLoops[i];
			UAudioComponent* C = T.Comp.Get();
			if (!C)
			{
				GLoops.RemoveAtSwap(i);
				continue;
			}
			++NumRegistered;
			const bool bWants = T.WantVol > 0.003f && C->Sound != nullptr;
			if (bWants && !C->IsPlaying())
			{
				++NumFailing;
				if (T.FailSince <= 0.0)
				{
					T.FailSince = Now;
				}
				if (Now - T.FailSince > 0.3 && Now - T.LastKickTime > 0.3)
				{
					HardResetLoop(T, Now, TEXT("watchdog"));
				}
			}
			else
			{
				if (bWants)
				{
					T.FailSince = 0.0;
					T.Kicks = 0;
				}
				if (C->IsPlaying() && C->VolumeMultiplier > 0.001f)
				{
					++NumPlaying;
				}
			}
		}

		// ③ 状态日志（节流：每 20s 最多一条 Log 摘要，最多 40 条；异常时立刻打 Warning）
		const bool bPeriodic = (Now - GLastHealthLogTime) > 20.0 && GHealthLogs < 40;
		const bool bAnomaly = NumFailing > 0 && NumRegistered > 0 && (Now - GLastHealthLogTime) > 3.0;
		if (bPeriodic || bAnomaly)
		{
			GLastHealthLogTime = Now;
			++GHealthLogs;
			if (NumFailing > 0)
			{
				UE_LOG(LogTemp, Warning, TEXT("[FuelAudio] health: device=ok gain=%.3f loops registered=%d playing=%d failing=%d"),
					SfxGain(), NumRegistered, NumPlaying, NumFailing);
			}
			else if (bPeriodic)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelAudio] health: device=ok gain=%.3f loops registered=%d playing=%d failing=%d"),
					SfxGain(), NumRegistered, NumPlaying, NumFailing);
			}
		}
		if (!bGFirstAudibleLogged && NumPlaying > 0)
		{
			bGFirstAudibleLogged = true;
			UE_LOG(LogTemp, Log, TEXT("[FuelAudio] first loops audible: %d/%d playing, gain=%.3f"), NumPlaying, NumRegistered, SfxGain());
		}
	}

	void GetLoopStats(int32& OutRegistered, int32& OutPlaying, int32& OutFailing)
	{
		OutRegistered = 0;
		OutPlaying = 0;
		OutFailing = 0;
		for (const FLoopTrack& T : GLoops)
		{
			UAudioComponent* C = T.Comp.Get();
			if (!C)
			{
				continue;
			}
			++OutRegistered;
			const bool bWants = T.WantVol > 0.003f && C->Sound != nullptr;
			if (bWants && !C->IsPlaying())
			{
				++OutFailing;
			}
			else if (C->IsPlaying() && C->VolumeMultiplier > 0.001f)
			{
				++OutPlaying;
			}
		}
	}
}