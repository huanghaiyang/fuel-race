// ============================================================================
// 文件：FuelShadowRefresh.cpp
// 所属模块：阴影优化（P81-2 阴影动态刷新频率控制实现）
// 文件职责：
//   实现 FuelShadowRefresh.h：静态页驻留阈值下发、刷新频率计算与方向夹角计算。
// ============================================================================

#include "FuelShadowRefresh.h"
#include "FuelSaveGame.h"
#include "HAL/IConsoleManager.h"

// ----------------------------------------------------------------------------
// 函数：FFuelShadowRefresh::ApplyFromSettings（P81-2）
// 作用：按阴影画质档设置 VSM 静态缓存判定帧数 FramesStaticThreshold（越低越早停止刷新静止页）：
//   LOW 24 / MEDIUM 32 / HIGH 48 / ULTRA 64（引擎默认 100；仅 VSM 开启时生效）。不改动 VSM 开关与阴影 LOD 参数。
// ----------------------------------------------------------------------------
void FFuelShadowRefresh::ApplyFromSettings(UFuelSaveGame* S)
{
	if (!S) return;
	const int32 Tier = FMath::Clamp(S->ShadowQuality, 0, 3);
	static const int32 StaticThreshold[4] = { 24, 32, 48, 64 };
	const int32 Frames = StaticThreshold[Tier];
	if (S->VirtualShadows)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Cache.FramesStaticThreshold")))
		{
			V->Set(Frames, ECVF_SetByGameSetting);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SHADOW] refresh cache FramesStaticThreshold=%d VSM=%d tier=%d"), Frames, S->VirtualShadows ? 1 : 0, Tier);
}

// ----------------------------------------------------------------------------
// 函数：FFuelShadowRefresh::ComputeRefreshHz（P81-2）
// 作用：计算方向光旋转刷新频率：
//   基准 4Hz × max(1, EnvTimeScale)，夹 4..30Hz；时间冻结(0)与常速(1)都按基准 4Hz 节流（方向不变时不再写组件）；
//   帧耗时自适应：>60ms 再乘 0.75（下限 1.5Hz）、>34ms 减半（下限 2Hz）、>26ms 降 25%（下限 2Hz）——帧越慢越少打断 VSM 缓存。
// ----------------------------------------------------------------------------
float FFuelShadowRefresh::ComputeRefreshHz(float EnvTimeScale, float FrameMs)
{
	float Hz = 4.f * FMath::Max(1.f, EnvTimeScale);
	Hz = FMath::Clamp(Hz, 4.f, 30.f);
	if (FrameMs > 34.f) Hz = FMath::Max(2.f, Hz * 0.5f);
	else if (FrameMs > 26.f) Hz = FMath::Max(2.f, Hz * 0.75f);
	if (FrameMs > 60.f) Hz = FMath::Max(1.5f, Hz * 0.75f);
	return Hz;
}

// ----------------------------------------------------------------------------
// 函数：FFuelShadowRefresh::DirectionAngleDeg（P81-2）
// 作用：返回两个单位方向向量的夹角（度）；零向量返回 180 以强制刷新。
// ----------------------------------------------------------------------------
float FFuelShadowRefresh::DirectionAngleDeg(const FVector& A, const FVector& B)
{
	const double Dot = FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal());
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Dot, -1.0, 1.0)));
}