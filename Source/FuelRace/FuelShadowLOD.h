// ============================================================================
// 文件：FuelShadowLOD.h
// 所属模块：阴影优化（P81-1 阴影 LOD）
// 文件职责：
//   定义 3A 阴影 LOD 的档位参数与运行时控制接口：
//   1) ApplyFromSettings：FFuelGraphics::Apply 调用，按阴影画质档（0 LOW..3 ULTRA）与 VSM 开关计算基础 LOD 参数并下发
//      虚拟阴影贴图（VSM）clipmap First/LastLevel、粗页层级、方向光/局部光分辨率 LOD 偏置；CSM 回退路径的级联数/距离
//      由 AFuelWorld::UpdateShadowLOD 写入 SunLight/MoonLight；
//   2) ApplyRuntimeLOD：运行时按相机高度（航拍）与车速向基础档位叠加 FirstLevel / ResolutionLodBiasDirectional 偏移，
//      带迟滞与冷却（见 AFuelWorld::UpdateShadowLOD），避免 VSM 缓存频繁失效；
//   3) GetBaseSettings / GetRuntimeSettings / GetGeneration：供世界 Tick 读取当前档位并把方向光级联参数同步到光源组件。
//   HIGH 档（默认）VSM 参数与引擎默认完全一致（FirstLevel=6 / LastLevel=22 / Coarse=15..18 / bias=0），不降低观感。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class UFuelSaveGame;

namespace FFuelShadowLOD
{
	// ── 一档阴影 LOD 参数：VSM clipmap 层级/偏置 + CSM 回退路径的级联数与动态阴影距离 ──
	struct FSettings
	{
		int32 FirstLevel = 6;          // VSM clipmap 首个层级：越低近景阴影分辨率越高、页数越多
		int32 LastLevel = 22;          // VSM clipmap 最后一层：每多一级覆盖半径翻倍（22≈84km，21≈42km，20≈21km）
		int32 FirstCoarseLevel = 15;   // 粗页起始层级
		int32 LastCoarseLevel = 18;    // 粗页结束层级
		float DirBias = 0.f;           // r.Shadow.Virtual.ResolutionLodBiasDirectional（+1 = 分辨率减半）
		float LocalBias = 0.0f;        // r.Shadow.Virtual.ResolutionLodBiasLocal（局部光 VSM 分辨率）
		int32 CSMCascades = 4;         // CSM 回退：方向光动态阴影级联数
		float CSMDistanceCm = 32000.f; // CSM 回退：方向光动态阴影距离（cm）
		bool bVSM = true;              // 当前是否走虚拟阴影贴图
	};

	// 按存档阴影画质档 + VSM 开关计算基础 LOD、下发 VSM 控制台变量并递增 generation（设置变化标记）
	void ApplyFromSettings(UFuelSaveGame* S);
	// 运行时在基础档位上叠加相机高度/车速 LOD 偏移（FirstLevel + AltitudeLevelOffset，DirBias + SpeedBias）
	void ApplyRuntimeLOD(int32 AltitudeLevelOffset, float SpeedBias);
	// 读取当前基础档位 / 生效运行时档位 / 设置变化代次
	const FSettings& GetBaseSettings();
	const FSettings& GetRuntimeSettings();
	uint32 GetGeneration();
}