// ============================================================================
// 文件：FuelShadowLOD.cpp
// 所属模块：阴影优化（P81-1 阴影 LOD 实现）
// 文件职责：
//   实现 FuelShadowLOD.h 的档位表与 VSM 控制台变量下发。四档对应阴影画质 LOW / MEDIUM / HIGH / ULTRA：
//     LOW    : First=8, Last=20, Coarse=15..17, LocalBias=1.0, CSM 2 级/150m —— 近景仍在 4mm 级精度，远端 21km 覆盖；
//     MEDIUM : First=7, Last=21, Coarse=15..18, LocalBias=0.5, CSM 3 级/220m —— 远端 42km 覆盖；
//     HIGH   : First=6, Last=22, Coarse=15..18, Dir/LocalBias=0, CSM 4 级/320m —— 与 UE 5.9 默认值完全一致（默认档不降观感）；
//     ULTRA  : First=5, Last=22, Coarse=15..18, Dir/LocalBias=0, CSM 6 级/400m —— 近景 VSM 再细一倍、CSM 更远更细。
//   运行时 ApplyRuntimeLOD 只改 FirstLevel 与 Directional Bias，不重复写 LastLevel/Coarse/Local，减少无效 CVar 写入。
// ============================================================================

#include "FuelShadowLOD.h"
#include "FuelSaveGame.h"
#include "HAL/IConsoleManager.h"

namespace
{
	// ── 四档基础 LOD 表（顺序 LOW / MEDIUM / HIGH / ULTRA；均按 VSM 默认开启计算，VSM 关闭时仅 CSM 字段生效）──
	const FFuelShadowLOD::FSettings GShadowTierTable[4] =
	{
		// FirstLevel LastLevel FirstCoarse LastCoarse DirBias LocalBias CSMCascades CSMDist(cm) bVSM
		{ 8, 20, 15, 17, 0.0f, 1.0f, 2, 15000.f, true }, // LOW
		{ 7, 21, 15, 18, 0.0f, 0.5f, 3, 22000.f, true }, // MEDIUM
		{ 6, 22, 15, 18, 0.0f, 0.0f, 4, 32000.f, true }, // HIGH（= 引擎默认，默认档不改观感）
		{ 5, 22, 15, 18, 0.0f, 0.0f, 6, 40000.f, true }, // ULTRA
	};

	FFuelShadowLOD::FSettings GBaseSettings = GShadowTierTable[2];
	FFuelShadowLOD::FSettings GRuntimeSettings = GShadowTierTable[2];
	uint32 GShadowLODGeneration = 0;

	// ── 工具：设置整型/浮点 CVar（ECVF_SetByGameSetting 优先级，与 FFuelGraphics 其余覆盖一致；变量不存在时静默跳过）──
	void SetCVarInt(const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(Value, ECVF_SetByGameSetting);
		}
	}

	void SetCVarFloat(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(Value, ECVF_SetByGameSetting);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelShadowLOD::ApplyFromSettings（P81-1）
// 作用：FFuelGraphics::Apply 末尾调用：按存档 ShadowQuality（夹 0..3）与 VirtualShadows 生成基础档位，下发 VSM clipmap 层级、
//   粗页层级、方向光/局部光分辨率 LOD 偏置，并递增 generation 通知世界 Tick 把 CSM 级联数/距离写入 SunLight/MoonLight。
// ----------------------------------------------------------------------------
void FFuelShadowLOD::ApplyFromSettings(UFuelSaveGame* S)
{
	if (!S) return;
	const int32 Tier = FMath::Clamp(S->ShadowQuality, 0, 3);
	FSettings Base = GShadowTierTable[Tier];
	Base.bVSM = (S->VirtualShadows != 0);
	GBaseSettings = Base;
	GRuntimeSettings = Base;
	++GShadowLODGeneration;

	if (Base.bVSM)
	{
		// ── VSM 路径：直接控制虚拟阴影贴图 clipmap 的层级范围与分辨率偏置 ──
		SetCVarInt(TEXT("r.Shadow.Virtual.Clipmap.FirstLevel"), Base.FirstLevel);
		SetCVarInt(TEXT("r.Shadow.Virtual.Clipmap.LastLevel"), Base.LastLevel);
		SetCVarInt(TEXT("r.Shadow.Virtual.Clipmap.FirstCoarseLevel"), Base.FirstCoarseLevel);
		SetCVarInt(TEXT("r.Shadow.Virtual.Clipmap.LastCoarseLevel"), Base.LastCoarseLevel);
		SetCVarFloat(TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), Base.DirBias);
		SetCVarFloat(TEXT("r.Shadow.Virtual.ResolutionLodBiasLocal"), Base.LocalBias);
	}

	UE_LOG(LogTemp, Display,
		TEXT("[FR-SHADOW] LOD base tier=%d VSM=%d FirstLevel=%d LastLevel=%d Coarse=%d..%d DirBias=%.2f LocalBias=%.2f CSMCascades=%d CSMDist=%.0fm gen=%u"),
		Tier, Base.bVSM ? 1 : 0, Base.FirstLevel, Base.LastLevel, Base.FirstCoarseLevel, Base.LastCoarseLevel,
		Base.DirBias, Base.LocalBias, Base.CSMCascades, Base.CSMDistanceCm * 0.01f, GShadowLODGeneration);
}

// ----------------------------------------------------------------------------
// 函数：FFuelShadowLOD::ApplyRuntimeLOD（P81-1）
// 作用：在基础档位上叠加运行时相机 LOD：AltitudeLevelOffset（航拍 +1 层，近景降一档分辨率）与 SpeedBias（高速 +0.25 偏置）。
//   仅当 VSM 生效时写 r.Shadow.Virtual.Clipmap.FirstLevel / r.Shadow.Virtual.ResolutionLodBiasDirectional。
// ----------------------------------------------------------------------------
void FFuelShadowLOD::ApplyRuntimeLOD(int32 AltitudeLevelOffset, float SpeedBias)
{
	GRuntimeSettings = GBaseSettings;
	GRuntimeSettings.FirstLevel = GBaseSettings.FirstLevel + AltitudeLevelOffset;
	GRuntimeSettings.DirBias = GBaseSettings.DirBias + SpeedBias;
	if (GBaseSettings.bVSM)
	{
		SetCVarInt(TEXT("r.Shadow.Virtual.Clipmap.FirstLevel"), GRuntimeSettings.FirstLevel);
		SetCVarFloat(TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), GRuntimeSettings.DirBias);
	}
}

const FFuelShadowLOD::FSettings& FFuelShadowLOD::GetBaseSettings()
{
	return GBaseSettings;
}

const FFuelShadowLOD::FSettings& FFuelShadowLOD::GetRuntimeSettings()
{
	return GRuntimeSettings;
}

uint32 FFuelShadowLOD::GetGeneration()
{
	return GShadowLODGeneration;
}