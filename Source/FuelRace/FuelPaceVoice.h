// ============================================================================
// 文件：FuelPaceVoice.h
// 所属模块：路书语音播报（P94 领航员念路书）
// 文件职责：
//   把 P44/P45/P93 路书系统（FFuelCopilot::Query）的当前目标实时转成领航员人声播报：
//   - 弯道：进入 400m 预告圈（或紧跟上一弯的连弯）时首播「方向+强度 + 短弯/长弯 + 收紧/放开 + 主要地形特征 + 距离」；
//     首次预告 ≥200m 的弯在 100m 再提醒一次「方向+强度 一百米」（首次在 100~200m 的在 50m 提醒），入弯播「方向+强度 进弯」；
//   - 直道：下一弯在 400m 外时播「直道 + 到下一弯的距离 + 下一弯方向强度」（后面无弯播「直道 全油门」），
//     长直道剩余里程每降一档（约 400m）补报一次「直道 + 距离」；
//   - 资产：RawAssets/Audio/VO_P_*.wav（44 条短词，用 P68 领航员原声 VO_Halfway 作参考音色生成、统一裁剪与响度）；
//     播放走 FuelVoice::AnnounceSequence（低优先级连播）：赛程/倒计时/逆行/天气/过点等赛事播报到达会立即打断路书，
//     路书不会拖慢或盖住赛事播报；
//   - 本模块自己维护 FFuelCopilotState 与节流状态（不依赖 HUD 是否绘制）；重开 / 传送 / 圈道回绕自动复位；
//   - 日志前缀 [FR-PACEVOICE]（每次播报的词组序列），QA 用；
//   - 未接入单句/无路线赛事（GetRoute 为空）自动静默。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace FuelPaceVoice
{
	/**
	 * 每帧驱动（AFuelGameMode::Tick 在 Racing / FreeRide 流程、玩家存在时调用；Countdown / 菜单 / 加载不调用）。
	 * @param World      当前世界
	 * @param EventIdx   当前赛事索引（对应 FFuelCopilot::GetRoute 的缓存键）
	 * @param PlayerPosCm 玩家位置（厘米，世界坐标）
	 */
	void Tick(UWorld* World, int32 EventIdx, const FVector& PlayerPosCm);

	/** 清空播报节流状态（开赛 / 重开 / 切图时调用，与 FuelVoice::Reset 配套）。 */
	void Reset();
}
