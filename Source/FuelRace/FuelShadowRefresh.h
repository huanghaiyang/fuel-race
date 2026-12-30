// ============================================================================
// 文件：FuelShadowRefresh.h
// 所属模块：阴影优化（P81-2 阴影动态刷新频率控制）
// 文件职责：
//   1) ApplyFromSettings：FFuelGraphics::Apply 调用，按阴影画质档下发 VSM 静态页驻留阈值
//      r.Shadow.Virtual.Cache.FramesStaticThreshold（LOW 24 / MEDIUM 32 / HIGH 48 / ULTRA 64，引擎默认 100）：
//      一个投影体连续 24..64 帧不再失效即转入静态缓存，之后只有移动物体/光照变化才刷新对应页，降低静止页重绘频率；
//   2) ComputeRefreshHz：根据昼夜时间流速 EnvTimeScale（0..32）与平滑帧耗时，计算方向光（太阳/月亮）世界旋转的刷新频率：
//      基准 4Hz（默认 24 分钟一天 ≈ 0.25°/s，每步仅 0.0625°，远小于 0.53° 的太阳盘角，阴影缓存可在多帧间复用）；
//      时间加速时按 EnvTimeScale 线性升频（上限 30Hz）；帧耗时 >26ms 降 25%、>34ms 减半、>60ms 再降 25%（下限 1.5Hz）；
//   3) DirectionAngleDeg：两个单位方向向量夹角（度），用于判断是否值得写 SetWorldRotation 以及 0.45° 最大滞后保护。
//   与 AFuelWorld::UpdateWeatherVisuals 中的实现配合：光照方向未变化（时间冻结）时不写旋转；
//   Dt=0 的即时切换（SetTimeOfDayHours / SetEnvOverride / SetWeather(bInstant)）立即刷新，不等节流窗口。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class UFuelSaveGame;

namespace FFuelShadowRefresh
{
	// 阴影画质档 + VSM 开关 -> 下发 r.Shadow.Virtual.Cache.FramesStaticThreshold
	void ApplyFromSettings(UFuelSaveGame* S);

	// 由时间流速（倍率）与平滑帧耗时（ms）计算方向光旋转刷新频率（Hz）
	float ComputeRefreshHz(float EnvTimeScale, float FrameMs);

	// 两个单位方向向量的夹角（度，0..180）
	float DirectionAngleDeg(const FVector& A, const FVector& B);

	// 方向光允许的最大滞后角（度）：超过立即刷新，保证阴影不会明显落后于太阳/月亮
	constexpr float MaxHoldAngleDeg = 0.45f;
}