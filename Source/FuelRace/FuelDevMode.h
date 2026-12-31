// ============================================================================
// 文件：FuelDevMode.h
// 所属模块：开发者模式（自由视角漫游 / 问题标记 / 数据落盘）数据结构与分类工具
// 文件职责：
//   - FFuelDevMarker：一条问题标记（编号、分类、备注、网格单元、世界坐标、海拔、是否命中地面、离赛道距离、
//     保存的相机机位与时间戳），用于世界内定位、HUD 展示与 JSON 持久化。
//   - FuelDevCategory*：标记分类表（视觉 / 地形 / 车辆 / 物理 / UI / 其他）的名称、下标互查与数量。
// 说明：本文件为普通 C++ 结构（非 USTRUCT），供 FuelDevMode.cpp（逻辑与落盘）、FuelHudDev.cpp（HUD 叠加层）
//   与 FuelAutoDemoDev.cpp（自动化 QA）共享；不参与反射与序列化。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

/** One developer issue marker placed while free-roaming in dev mode. */
// ── 结构体 FFuelDevMarker：开发者模式中的一条问题标记 ──
struct FFuelDevMarker
{
	int32 Id = 0;
	FString Category;       // localized category name (see FuelDevCategoryName)
	FString Note = FString();
	FString Cell = FString(); // QA grid cell, e.g. AJ23
	int32 StageIdx = -1;     // 0-based nearest stage index (-1 = unknown)
	float OffRouteM = -1.f;  // distance to nearest route sample (metres, -1 = unknown)
	FString CreatedAt = FString();
	FString Shot = FString(); // auto screenshot path captured when the marker was placed (empty if unavailable)
	FVector Pos = FVector::ZeroVector; // world cm (ground hit, or look point if grounded == false)
	float AltM = 0.f;        // Pos.Z in metres
	bool bGrounded = false;  // true when Pos is a terrain ray hit
	FVector CamPos = FVector::ZeroVector; // camera pose when the marker was placed
	float CamYaw = 0.f;
	float CamPitch = 0.f;
};

// ── 开发者模式问题分类表（视觉 / 地形 / 车辆 / 物理 / UI / 其他）──
inline const TCHAR* FuelDevCategoryName(int32 Index)
{
	static const TCHAR* Names[] = {
		TEXT("视觉"), TEXT("地形"), TEXT("车辆"), TEXT("物理"), TEXT("UI"), TEXT("其他")
	};
	const int32 N = UE_ARRAY_COUNT(Names);
	return Names[((Index % N) + N) % N];
}

inline int32 FuelDevCategoryCount()
{
	return 6;
}

inline int32 FuelDevCategoryIndex(const FString& Name)
{
	for (int32 I = 0; I < FuelDevCategoryCount(); ++I)
	{
		if (Name == FuelDevCategoryName(I)) return I;
	}
	return FuelDevCategoryCount() - 1;
}
