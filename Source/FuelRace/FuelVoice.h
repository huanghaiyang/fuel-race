// ============================================================================
// 文件：FuelVoice.h
// 所属模块：语音播报（P68-2 赛车领航员 / 导航语音）
// 文件职责：
//   为赛事流程提供 2D 人声播报入口（音色：专业导航/领航员干声，无背景音乐，资产 /Game/FuelRace/Audio/VO_*）：
//   - Announce：按优先级播报一条语音；同一时间只播一条（正在播报时低优先级丢弃、高优先级替换待播项）；
//     每条语音自带冷却（时长 + 1.5s），避免同一句连续重复；音量走 FuelAudio 全局混音（主音量 × 音效音量）；
//   - Tick：每帧由 AFuelGameMode::Tick 调用，当前语音结束后接播待播项；
//   - Reset：开赛 / 切图时清空冷却与队列（下一次倒计时语音能立即播报）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace FuelVoice
{
	// 播报优先级：Low（检查点/收集提示，忙时直接丢弃）< Normal（赛程提示）< High（倒计时/出发/完赛/逆行/天气警报）
	enum : int32 { PrioLow = 0, PrioNormal = 1, PrioHigh = 2 };

	/** 申请播报一条语音（LineName 不含路径，如 TEXT("VO_Checkpoint")；缺失资产时静默忽略并打警告日志）。 */
	void Announce(UWorld* World, const TCHAR* LineName, float Volume = 0.92f, int32 Priority = PrioNormal);

	/** 每帧推进：当前播报结束后接播待播项（由 AFuelGameMode::Tick 调用）。 */
	void Tick(UWorld* World);

	/** 清空队列 / 忙碌计时 / 冷却（开赛或重开时调用）。 */
	void Reset();

	/** 当前是否有语音正在播报（供 QA 日志 / 节流判断）。 */
	bool IsSpeaking();
}