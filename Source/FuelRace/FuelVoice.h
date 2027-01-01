// ============================================================================
// 文件：FuelVoice.h
// 所属模块：语音播报（P68-2 赛车领航员 / 导航语音；P94 增加多段连播 + 优先打断 + 抗声道裁剪）
// 文件职责：
//   为赛事流程与路书提供 2D 人声播报入口（音色：专业导航/领航员干声，无背景音乐，资产 /Game/FuelRace/Audio/VO_*）：
//   - Announce：播报单条语音（倒计时/检查点/完赛/天气/逆行等）；同一时间只播一条（或一组连播），
//     正在播报时低优先级进待播位、高优先级可覆盖待播项；同句自带冷却（时长 + 1.5s），避免同一句连续重复；
//   - AnnounceSequence（P94）：把多条短语音按顺序无缝连播成一句话（段间隙 60ms），用于路书语音
//     （FuelPaceVoice 拼出「右三 / 长弯 / 三百米」这类组合播报）；组级不设逐句冷却（由路书状态机节流）；
//   - Tick：每帧由 AFuelGameMode::Tick 调用，推进连播段 / 当前语音结束后接播待播项；
//   - Reset：开赛 / 切图时清空冷却、连播与待播队列（下一次倒计时语音能立即播报）；
//   - IsSpeaking：当前是否有语音正在播报（供 QA 日志 / 节流判断）。
// P94 修复「语音不出声 / 路书无语音」相关点：
//   1) 路书（弯道/直道）此前只有 HUD 文字、从未接入任何语音 —— 现由 FuelPaceVoice 驱动；
//   2) 语音播放改走 FuelAudio::Play2D 的组件级 bAlwaysPlay（优先级 MAX），不会被 32 声道预算裁剪；
//   3) 低优先级路书连播正在播报时，Normal/High 级赛事播报到达会立即打断当前段并抢播。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace FuelVoice
{
	// 播报优先级：Low（检查点/收集提示/路书，忙时进待播位或被覆盖）< Normal（赛程提示）< High（倒计时/出发/完赛/逆行/天气警报）
	enum : int32 { PrioLow = 0, PrioNormal = 1, PrioHigh = 2 };

	/** 申请播报一条语音（LineName 不含路径，如 TEXT("VO_Checkpoint")；缺失资产时静默忽略并打警告日志）。 */
	void Announce(UWorld* World, const TCHAR* LineName, float Volume = 0.92f, int32 Priority = PrioNormal);

	/**
	 * P94：按顺序连播一组语音段（每段一个 VO_ 资产名，如 {"VO_P_R3","VO_P_LONG","VO_P_D300"}）。
	 * 段之间留 60ms 气口；整组播完前保持忙碌；不逐句冷却。缺资产的段自动跳过并告警。
	 */
	void AnnounceSequence(UWorld* World, const TArray<FString>& Lines, float Volume = 0.90f, int32 Priority = PrioLow);

	/** 每帧推进：连播下一段 / 当前播报结束后接播待播项（由 AFuelGameMode::Tick 调用）。 */
	void Tick(UWorld* World);

	/** 清空队列 / 忙碌计时 / 冷却（开赛或重开时调用）。 */
	void Reset();

	/** 当前是否有语音正在播报（含连播段间，供 QA 日志 / 节流判断）。 */
	bool IsSpeaking();
}
