// ============================================================================
// 文件：FuelGameModeLocal.h
// 所属模块：GameMode（本地匿名命名空间工具）
// 文件职责：
//   仅被 Gamemode 相关 .cpp 包含的“内部”头文件，放置 AI 对手（本地拉力赛）的静态数据：
//   车手姓名、对应车辆索引、技术水平系数，以及位计数小工具。
// 说明：
//   - 使用匿名命名空间 -> 每个包含它的编译单元各有一份副本（internal linkage），
//     因此这里只放 const 常量和 inline 小函数，避免链接期重复定义问题；
//   - 车手技术水平 GDriverSkill 作为 AI 车速/走线误差的乘数：>1 稍快，<1 稍慢。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

namespace
{
	// 统计 16 位位掩码中 1 的个数（用于统计已收集物 / 已解锁赛事数量）
	inline int32 CountSetBits(int32 Value)
	{
		int32 C = 0;
		for (int32 i = 0; i < 16; ++i) { if (Value & (1 << i)) ++C; }
		return C;
	}

	// 三名 AI 对手的显示名（本地拉力赛结算榜使用）
	const TCHAR* const GDriverNames[3] = { TEXT("K. VOLKOV"), TEXT("S. ROURKE"), TEXT("M. ADEYEMI") };
	// 每名 AI 对手驾驶的车辆索引（对应 FUEL 车辆定义表：0 橙色、1 紫色、2 青色等）
	const int32 GDriverVehicles[3] = { 0, 2, 1 };
	// 每名 AI 对手的技术系数（乘在目标配速上）：越小越慢、越大越快（1.025 为最强）
	const float GDriverSkill[3] = { 0.915f, 0.975f, 1.025f };
}
