// ============================================================================
// 文件：FuelAudio.h
// 所属模块：音频（P62 全局音频工具命名空间 FuelAudio 声明）
// 文件职责：
//   为全项目提供统一的音效加载/播放/混音入口（实现见 FuelAudio.cpp）：
//   - 资产加载缓存：Get(Name) 按名称从 /Game/FuelRace/Audio/<Name> 懒加载并缓存弱引用；
//   - 全局音量：SetMix(Master, Sfx) 由存档音量选项驱动，SfxGain() = Master × Sfx 自动乘到所有音效上；
//   - 2D 一次性音效：Play2D(World, Name, Vol, Pitch, PitchJitter)（UI / 赛事提示 / 车辆瞬态音）；
//   - 3D 定位一次性音效：PlayAt(World, Name, LocCm, Vol, Pitch, RadiusCm, PitchJitter)（带线性衰减）；
//   - 循环音频组件驱动：DriveLoop(Comp, Name, Vol, Pitch, Gain) 按名称切换循环 Sound、按需 Play/静音，
//     统一把全局 SfxGain 乘进音量（车辆引擎/轮胎/风/氮气与环境天气循环共用）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class USoundBase;
class UAudioComponent;
class UWorld;

// ── 命名空间 FuelAudio：全局音频工具（加载缓存 / 全局混音 / 2D 与 3D 播放 / 循环组件驱动）──
namespace FuelAudio
{
	/** P62 全局混音：Master / Sfx 均为 0..1，由 UFuelSaveGame::MasterVolume / SfxVolume 通过 SetMix 写入。 */
	void SetMix(float InMaster, float InSfx);
	float GetMasterVolume();
	float GetSfxVolume();
	/** 最终音效增益 = Master × Sfx（循环组件与一次性音效都会乘上它）。 */
	float SfxGain();

	/** 按名称取 /Game/FuelRace/Audio/<Name>.<Name> 音效（弱引用缓存，资产被卸载后自动重载）。找不到返回 nullptr。 */
	USoundBase* Get(const TCHAR* Name);

	/** 2D 一次性播放（音量自动乘 SfxGain）。PitchJitter > 0 时在 [Pitch-Jitter, Pitch+Jitter] 内随机变调。 */
	void Play2D(UWorld* World, const TCHAR* Name, float Volume = 1.f, float Pitch = 1.f, float PitchJitter = 0.f);

	/** 3D 定位一次性播放（线性衰减，RadiusCm 外静音；音量自动乘 SfxGain）。 */
	void PlayAt(UWorld* World, const TCHAR* Name, const FVector& LocationCm, float Volume = 1.f, float Pitch = 1.f, float RadiusCm = 7000.f, float PitchJitter = 0.f);

	/**
	 * 驱动一个循环 UAudioComponent：
	 *   - 按 Name 切换 Sound（不同才 SetSound，避免每帧重启）；
	 *   - Volume > 0.003 时未播放则 Play，并把 Volume × Gain（Gain<0 用 SfxGain）× 写到 VolumeMultiplier；
	 *   - Volume <= 0.003 时仅把音量置 0（不 Stop，保留循环相位，下一次淡入无缝）。
	 */
	void DriveLoop(UAudioComponent* Comp, const TCHAR* Name, float Volume, float Pitch, float Gain = -1.f);
}