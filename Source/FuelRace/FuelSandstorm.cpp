// ============================================================================
// 文件：FuelSandstorm.cpp
// 所属模块：沙暴天气集成（UFuelSandstormComponent 实现）
// 文件职责：
//   - 构造：关闭组件 Tick。
//   - Build：记录 OwnerWorld、置 bBuilt 并输出“沙暴引擎就绪”日志（幂等）。
//   - GetActiveTornadoCount：引擎 Actor 存在且处于正式模式则返回 1，否则 0。
//   - UpdateEngine：dt 夹 0..0.05s、记录相机；每秒一次确定密度系数 DensityScale：命令行 -StormFx=<0.1..1> 优先，否则按引擎
//     Scalability Effects 画质档 0..4 映射 {0.45, 0.60, 0.80, 1.0, 1.0}；StormAlpha 以 FInterpTo 向目标（激活 1 / 关闭 0）渐进：
//     P28 进入速率 0.75（约 4s 渐入）、退出速率 0.55（约 6s 渐出），几乎归零且目标为 0 时吸附到 0；Fade = StormAlpha×
//     clamp(DensityScale+0.15, 0..1)。沙暴激活：若尚无引擎 Actor 且有世界 → SpawnActor 生成 AFuelSandboxActor → InitProduction
//     (相机, 前向, 风) → SetTornadoMode → UpdateProduction(Fade)，置 bStormLatched；之后每帧 UpdateProduction 刷新相机/风/淡入。
//     沙暴关闭：清锁存；若有引擎 Actor 继续 UpdateProduction 让其渐隐，StormAlpha≤0.01 时 Destroy 并置空。
//   - SetTornadoMode：夹 0..2 记录并转发给现存引擎 Actor。
//   - GetVehicleWindAccelM：仅当引擎存在且为正式模式时返回 GetWindAccelAt(PosCm)，否则 0。
//   - GetMetricsLine：有引擎返回其指标行，否则返回 alpha / tornados=0 / fx / engine=idle；LogMetrics：输出 [FuelRace] Sandstorm
//     日志（指标行 + 上次相机位置）。
// ============================================================================

#include "FuelSandstorm.h"
#include "FuelSandbox.h"
#include "FuelWorld.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Scalability.h"

// 函数：UFuelSandstormComponent 构造 —— 关闭自动 Tick（由 AFuelWorld 每帧调用 UpdateEngine 驱动，保证与天气/相机同相位）──
UFuelSandstormComponent::UFuelSandstormComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

// 函数：UFuelSandstormComponent::Build —— 记录宿主 World 并置 bBuilt（幂等）；输出引擎就绪日志 ──
void UFuelSandstormComponent::Build(AFuelWorld* InOwnerActor)
{
	if (bBuilt) return;
	OwnerWorld = InOwnerActor;
	bBuilt = true;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm engine ready (hybrid layered: wind+sand bed / 3D fluid volume / rotating funnel / streaks+stones)"));
}

// 函数：UFuelSandstormComponent::Teardown（P71-2）—— 退出赛事销毁场景时强制销毁懒生成的沙暴引擎 Actor：
//   不等淡出、不等 StormAlpha 归零，直接 Destroy() 并置空引用；清掉宿主世界引用与锁存状态。组件本身随宿主世界销毁。
void UFuelSandstormComponent::Teardown()
{
	if (EngineActor)
	{
		EngineActor->Destroy();
		EngineActor = nullptr;
	}
	OwnerWorld = nullptr;
	bBuilt = false;
	bStormLatched = false;
	StormAlpha = 0.f;
}

// 函数：UFuelSandstormComponent::GetActiveTornadoCount —— 引擎存在且为正式模式（IsProduction）时返回 1，否则 0 ──
int32 UFuelSandstormComponent::GetActiveTornadoCount() const
{
	return (EngineActor && EngineActor->IsProduction()) ? 1 : 0;
}

// ----------------------------------------------------------------------------
// 函数：UFuelSandstormComponent::UpdateEngine
// 作用：沙暴引擎每帧驱动（详见文件头）：dt 夹取 → 每秒评估密度系数 → StormAlpha 渐进淡入/淡出 → 计算 Fade → 激活时懒生成
//   引擎 Actor 并初始化/应用龙卷风模式/更新，关闭时继续渐隐并在 alpha≤0.01 时销毁。
// ----------------------------------------------------------------------------
void UFuelSandstormComponent::UpdateEngine(float Dt, const FVector& CamPosCm, const FVector& CamFwdW, const FVector& WindCmS, bool bStormActive)
{
	if (!bBuilt) return;
	Dt = FMath::Clamp(Dt, 0.f, 0.05f);
	LastCamPos = CamPosCm;

	// Storm density follows the engine's Effects quality tier (0..4); -StormFx= overrides.
	QualityCheckAccum -= Dt;
	if (QualityCheckAccum <= 0.f)
	{
		// ── 每 1 秒检查一次画质：-StormFx=<0.1..1> 命令行覆盖优先，否则按 Scalability::EffectsQuality(0..4) 映射密度 0.45/0.60/0.80/1.0/1.0 ──
		QualityCheckAccum = 1.f;
		float CmdFx = -1.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("StormFx="), CmdFx))
		{
			DensityScale = FMath::Clamp(CmdFx, 0.1f, 1.f);
		}
		else
		{
			const int32 Q = FMath::Clamp(Scalability::GetQualityLevels().EffectsQuality, 0, 4);
			// ── Effects 画质档 → 风暴密度系数映射表（低画质减尘量保帧率，高档满密度）──
			static const float Map[5] = { 0.45f, 0.60f, 0.80f, 1.0f, 1.0f };
			DensityScale = Map[Q];
		}
	}

	const float Target = bStormActive ? 1.f : 0.f;
	// P28: slower ramp (~4 s in, ~6 s out) so the dust storm builds / clears gradually
	// ── P28：天气与沙尘渐进过渡——StormAlpha 向目标（1/0）指数逼近：进入 0.75（约 4 秒渐起）、退出 0.55（约 6 秒渐散）；目标 0 且已 <0.002 时吸附到 0 ──
	StormAlpha = FMath::FInterpTo(StormAlpha, Target, Dt, bStormActive ? 0.75f : 0.55f);
	if (StormAlpha < 0.002f && Target <= 0.f) StormAlpha = 0.f;
	// ── 最终传给引擎的全局淡入 Fade = StormAlpha × clamp(密度系数+0.15, 0..1)（低画质时进一步收一点）──
	const float Fade = StormAlpha * FMath::Clamp(DensityScale + 0.15f, 0.f, 1.f);

	if (bStormActive)
	{
		// ── 懒生成：首次需要沙暴且尚无引擎时 SpawnActor<AFuelSandboxActor>（AlwaysSpawn、原点）→ InitProduction(相机,前向,风) → SetTornadoMode → UpdateProduction(Fade)；置 bStormLatched ──
		if (!EngineActor && OwnerWorld && OwnerWorld->GetWorld())
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			EngineActor = OwnerWorld->GetWorld()->SpawnActor<AFuelSandboxActor>(AFuelSandboxActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SP);
			if (EngineActor)
			{
				// ── 初始化正式引擎并把 P16 龙卷风模式应用到新引擎上 ──
				EngineActor->InitProduction(CamPosCm, CamFwdW, WindCmS);
				EngineActor->SetTornadoMode(TornadoMode);
				EngineActor->UpdateProduction(CamPosCm, CamFwdW, WindCmS, Fade);
			}
			bStormLatched = true;
		}
		if (EngineActor)
		{
			EngineActor->UpdateProduction(CamPosCm, CamFwdW, WindCmS, Fade);
		}
	}
	else
	{
		bStormLatched = false;
		if (EngineActor)
		{
			EngineActor->UpdateProduction(CamPosCm, CamFwdW, WindCmS, Fade);
			// ── 沙暴彻底淡出（alpha≤0.01）后销毁引擎 Actor 并置空，释放粒子/网格资源 ──
			if (StormAlpha <= 0.01f)
			{
				EngineActor->Destroy();
				EngineActor = nullptr;
			}
		}
	}
}

// 函数：UFuelSandstormComponent::SetTornadoMode —— 夹 0..2 记录并立即转发给现存引擎 Actor（实时更新漏斗）──
void UFuelSandstormComponent::SetTornadoMode(int32 Mode)
{
	TornadoMode = FMath::Clamp(Mode, 0, 2);
	if (EngineActor) EngineActor->SetTornadoMode(TornadoMode);
}

// 函数：UFuelSandstormComponent::GetVehicleWindAccelM —— 引擎存在且为正式模式时返回 GetWindAccelAt(PosCm)（风推 + 龙卷风），否则返回零向量 ──
FVector UFuelSandstormComponent::GetVehicleWindAccelM(const FVector& PosCm) const
{
	if (EngineActor && EngineActor->IsProduction()) return EngineActor->GetWindAccelAt(PosCm);
	return FVector::ZeroVector;
}

// 函数：UFuelSandstormComponent::GetMetricsLine —— 有引擎返回引擎指标行，否则返回 alpha/龙卷风数 0/fx/engine=idle ──
FString UFuelSandstormComponent::GetMetricsLine() const
{
	if (EngineActor) return EngineActor->GetMetricsLine();
	return FString::Printf(TEXT("alpha=%.2f tornados=0 fx=%.2f engine=idle"), StormAlpha, DensityScale);
}

// 函数：UFuelSandstormComponent::LogMetrics —— 输出 [FuelRace] Sandstorm <Tag>: 指标行 + 上次相机位置 ──
void UFuelSandstormComponent::LogMetrics(const TCHAR* Tag) const
{
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] Sandstorm %s: %s cam=(%.0f,%.0f,%.0f)"), Tag, *GetMetricsLine(), LastCamPos.X, LastCamPos.Y, LastCamPos.Z);
}