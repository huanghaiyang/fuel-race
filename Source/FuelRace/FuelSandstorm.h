// ============================================================================
// 文件：FuelSandstorm.h
// 所属模块：沙暴天气集成（UFuelSandstormComponent 声明）
// 文件职责：
//   UFuelSandstormComponent 是面向 AFuelWorld 的薄封装组件，内部包裹混合分层沙暴引擎 AFuelSandboxActor：
//   - 2D Bagnold/Werner 沙床（含龙卷风冲刷 + 沉积环，随玩家滚动）
//   - 局部 3D 欧拉尘气解算，经切片图集光线步进体积渲染
//   - 双壳旋转尘漏斗 + 细丝粒子 + 地面碎屑裙
//   - 环境吹沙条带 + 翻滚飞石（弹道/阻力/涡旋）
//   - 对每辆车施加气动推力 + 龙卷风卷吸/旋转/上升
//   接口：Build（AFuelWorld 建好世界后调用一次）、UpdateEngine（每帧推进：按 Effects 画质档或 -StormFx= 定密度、P28 渐进淡入淡出、
//   沙暴激活时懒生成引擎 Actor 并初始化/更新、淡出结束销毁）、GetVehicleWindAccelM（车辆风加速度）、GetStormAlpha、
//   GetActiveTornadoCount、GetMetricsLine、LogMetrics、SetTornadoMode/GetTornadoMode（P16 赛前龙卷风选项 0 关/1 标准/2 强）；
//   成员：OwnerWorld、EngineActor、bBuilt、bStormLatched、TornadoMode、StormAlpha、DensityScale、QualityCheckAccum、LastCamPos。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FuelSandstorm.generated.h"

class AFuelWorld;
class AFuelSandboxActor;

/**
 * Production sandstorm engine for FUEL: AFTERBURN.
 *
 * Thin world-facing wrapper around AFuelSandboxActor (the hybrid layered engine):
 *   - 2D Bagnold/Werner sand bed with tornado scour + deposition ring (rolls along with the player)
 *   - local 3D Eulerian dust solver rendered through a slice-atlas raymarch volume
 *   - two-shell rotating dust funnel + filament shell particles + ground debris skirt
 *   - ambient blowing sand streaks + tumbling flying stones (ballistic/drag/vortex)
 *   - aerodynamic push + tornado suction/swirl/lift applied to every vehicle
 *
 * The component keeps the weather integration API used by AFuelWorld (Build / UpdateEngine /
 * GetVehicleWindAccelM / GetMetricsLine / LogMetrics) and spawns the engine actor only while a
 * sandstorm is active.
 */
UCLASS()
// ----------------------------------------------------------------------------
// 类：UFuelSandstormComponent
// 作用：沙暴天气与沙暴引擎 Actor 之间的世界级封装组件（详见文件头）。
// ----------------------------------------------------------------------------
class FUELRACE_API UFuelSandstormComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// 构造函数：组件 Tick 关闭（由 AFuelWorld 每帧显式调用 UpdateEngine 驱动）──
	UFuelSandstormComponent();

	/** Called once by AFuelWorld after the world is built. */
	// 由 AFuelWorld 在建造完世界后调用一次：记录宿主世界并置 bBuilt（幂等，重复调用直接返回）──
	void Build(AFuelWorld* InOwnerActor);

	/** Advance the engine. All positions are world-space cm; WindCmS is the weather's base wind (cm/s). */
	// 每帧推进沙暴引擎：位置均为世界空间 cm；WindCmS 为天气系统基础风（cm/s）；bStormActive 表示当前是否处于沙暴天气 ──
	void UpdateEngine(float Dt, const FVector& CamPosCm, const FVector& CamFwdW, const FVector& WindCmS, bool bStormActive);

	/** Aerodynamic force (m/s^2) applied by the storm + tornado vortex to a vehicle at a world-cm position. */
	// 返回风暴 + 龙卷风作用在世界位置 PosCm（cm）处车辆上的气动加速度（m/s²）；引擎未以正式模式运行时返回 0 ──
	FVector GetVehicleWindAccelM(const FVector& PosCm) const;

	// 查询接口：当前风暴淡入 alpha（0..1）、活动中龙卷风数量、单行指标与日志、P16 龙卷风模式读写 ──
	float GetStormAlpha() const { return StormAlpha; }
	/** P62: underlying sandstorm engine actor (nullptr when no storm is active); used by AFuelWorld ambient audio to locate the tornado. */
	// P62：底层沙暴引擎 Actor（仅沙暴激活期间非空）；供 AFuelWorld 环境音频读取龙卷风位置/生长系数
	AFuelSandboxActor* GetEngineActor() const { return EngineActor; }
	int32 GetActiveTornadoCount() const;
	FString GetMetricsLine() const;
	void LogMetrics(const TCHAR* Tag) const;
	/** P16: pre-event tornado option — 0 OFF, 1 STANDARD, 2 STRONG. Applies to the live funnel and future storms. */
	// P16 赛前龙卷风选项：0 OFF / 1 STANDARD / 2 STRONG；立即作用于正在显示的漏斗并影响之后生成的风暴 ──
	void SetTornadoMode(int32 Mode);
	int32 GetTornadoMode() const { return TornadoMode; }

	// P71-2: 退出赛事销毁场景时强制销毁懒生成的沙暴引擎 Actor（不等淡出），并清掉宿主/状态引用；组件本身随宿主世界销毁 ──
	void Teardown();

private:
	// ── 宿主世界与懒生成的沙暴引擎 Actor（仅沙暴激活期间存在）──
	UPROPERTY() TObjectPtr<AFuelWorld> OwnerWorld;
	UPROPERTY() TObjectPtr<AFuelSandboxActor> EngineActor;

	// ── 状态标志：已构建 / 风暴当前锁定激活（防抖）/ 龙卷风模式 / 风暴淡入 alpha / 画质密度系数 / 画质检查倒计时 / 上帧相机位置 ──
	bool bBuilt = false;
	bool bStormLatched = false;
	int32 TornadoMode = 1;
	// ── 沙暴强度淡入淡出值（目标是 1 或 0，P28 起渐进过渡）──
	float StormAlpha = 0.f;
	float DensityScale = 1.f;
	float QualityCheckAccum = 0.f;
	FVector LastCamPos = FVector::ZeroVector;
};