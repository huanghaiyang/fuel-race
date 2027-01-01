// ============================================================================
// 文件：FuelAudio.h
// 所属模块：音频（P62 全局音频工具命名空间 FuelAudio 声明；P65 增强：强引用缓存 + 循环自愈看门狗）
// 文件职责：
//   为全项目提供统一的音效加载/播放/混音入口（实现见 FuelAudio.cpp）：
//   - 资产加载缓存：Get(Name) 按名称从 /Game/FuelRace/Audio/<Name> 懒加载并缓存强引用（常驻内存，不受 GC 影响）；
//   - 全局音量：SetMix(Master, Sfx) 由存档音量选项驱动，SfxGain() = Master × Sfx 自动乘到所有音效上；
//   - 2D 一次性音效：Play2D(World, Name, Vol, Pitch, PitchJitter)（UI / 赛事提示 / 车辆瞬态音）；
//   - 3D 定位一次性音效：PlayAt(World, Name, LocCm, Vol, Pitch, RadiusCm, PitchJitter)（带线性衰减）；
//   - 循环音频组件驱动：DriveLoop(Comp, Name, Vol, Pitch, Gain) 按名称切换循环 Sound、按需 Play/静音，
//     统一把全局 SfxGain 乘进音量（车辆引擎/轮胎/风/氮气与环境天气循环共用）；
//   - 自愈看门狗：TickHealth(World) 每帧由 GameMode 调用，监测音频设备丢失/重建与循环组件“该响却没在播”，
//     自动硬复位并重播循环组件（修复 P65 用户反馈“偶现进入游戏没有声音”）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class USoundBase;
class UAudioComponent;
class UWorld;

// ── 命名空间 FuelAudio：全局音频工具（加载缓存 / 全局混音 / 2D 与 3D 播放 / 循环组件驱动 / 自愈看门狗）──
namespace FuelAudio
{
	/** P62 全局混音：Master / Sfx 均为 0..1，由 UFuelSaveGame::MasterVolume / SfxVolume 通过 SetMix 写入。 */
	void SetMix(float InMaster, float InSfx);
	float GetMasterVolume();
	float GetSfxVolume();
	/** 最终音效增益 = Master × Sfx（循环组件与一次性音效都会乘上它）。 */
	float SfxGain();

	/** 按名称取 /Game/FuelRace/Audio/<Name>.<Name> 音效（P65：强引用常驻缓存，首次 LoadObject 后 AddToRoot，不再随 GC 失效）。找不到返回 nullptr。 */
	USoundBase* Get(const TCHAR* Name);

	/**
	 * 2D 一次性播放（音量自动乘 SfxGain）。PitchJitter > 0 时在 [Pitch-Jitter, Pitch+Jitter] 内随机变调。
	 * P94：改为 CreateSound2D + 组件级 bAlwaysPlay（优先级 MAX）+ 手动 Play，返回组件指针（调用方可用于打断/停止）；
	 * 音频设备未就绪或资产缺失时返回 nullptr。这样语音/UI 提示不会被 32 声道预算裁剪掉。
	 */
	UAudioComponent* Play2D(UWorld* World, const TCHAR* Name, float Volume = 1.f, float Pitch = 1.f, float PitchJitter = 0.f);

	/** 3D 定位一次性播放（线性衰减，RadiusCm 外静音；音量自动乘 SfxGain）。 */
	void PlayAt(UWorld* World, const TCHAR* Name, const FVector& LocationCm, float Volume = 1.f, float Pitch = 1.f, float RadiusCm = 7000.f, float PitchJitter = 0.f);

	/**
	 * 驱动一个循环 UAudioComponent（P65 增强）：
	 *   - 首次调用即把组件登记进循环登记表，并置 bAlwaysPlay=true（引擎按 32 声道上限裁剪最弱声音时，循环铺底永不被挤掉）；
	 *   - 按 Name 切换 Sound（不同才 SetSound，避免每帧重启）；
	 *   - Volume > 0.003 时未播放则 Play，并把 Volume × Gain（Gain<0 用 SfxGain）× 写到 VolumeMultiplier；
	 *   - Play 未生效（音频设备缺失 / 混音器未就绪 / 起步失败）时记入失败计时，持续失败则由 TickHealth / 本函数做硬复位重试；
	 *   - Volume <= 0.003 时仅把音量置 0（不 Stop，保留循环相位，下一次淡入无缝）。
	 */
	void DriveLoop(UAudioComponent* Comp, const TCHAR* Name, float Volume, float Pitch, float Gain = -1.f);

	/**
	 * P65 音频自愈看门狗：每帧由 AFuelGameMode::Tick 调用（内部自带节流，开销可忽略）。
	 *   - 检测主音频设备指针变化（丢失 → 恢复 / 被重建）：把所有已登记循环组件 Stop 复位，下一帧 DriveLoop 自动重新 Play；
	 *   - 监测“需要发声但组件处于未播放”的循环：超过 0.3s 自动硬复位（Stop → 清 Sound → 下一帧重挂重播）；
	 *   - 状态变化 / 异常时打印 [FuelAudio] 日志（设备可用性、增益、循环数量），便于下次复现时定位。
	 */
	void TickHealth(UWorld* World);

	/** P65：当前已登记的循环组件数 / 正在播放数（仅供日志与 QA 诊断）。 */
	void GetLoopStats(int32& OutRegistered, int32& OutPlaying, int32& OutFailing);
}