// ============================================================================
// 文件：FuelTypesTuning.cpp
// 所属模块：基础类型 / P16 车库调校、模块化零件、赛前环境辅助函数
// 文件职责：
//   - FuelTune：8 个调校滑块（0..1 归一化，0.5 = 原厂）到物理值的换算、格式化、
//     3 套预设（均衡 / 沙丘冲刺 / 岩石突袭）、解码成 FVehicleTuning、存档数组修正；
//   - FuelParts：模块化零件槽位（6 个）的文案/选项/升级轨道，以及每车 8 个分件网格槽位名；
//   - FuelEnv：环境设置 UI 辅助（龙卷风档位名、时刻格式化、时段名、P28 时间流速档位）。
// 说明：
//   - 所有面向玩家的文本都经 FFuelLoc::T 本地化；
//   - 滑块换算为“非线性对称”：SpringRate / AntiRoll 向上与向下的幅度不同（调硬幅度大于调软）。
// ============================================================================

#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"


// ============================================================================================
// P16: Vehicle tuning / part slots / pre-event environment helpers
// ============================================================================================
namespace FuelTune
{
	// ----------------------------------------------------------------------------
	// 函数：FuelTune::ValueFromNorm
	// 作用：归一化滑块值 Norm（0..1）-> 物理值；先映射为 T∈[-1,+1] 再按滑块类型换算：
	//   Power/TopSpeed/Grip/Steering/Boost 为倍率（1 + k·T），RideHeight 为厘米偏移（3·T），
	//   SpringRate、AntiRoll 为非对称倍率（正向幅度大于负向，例如弹簧 +30% / -20%）。
	// ----------------------------------------------------------------------------
	float ValueFromNorm(int32 Idx, float Norm)
	{
		const float T = (FMath::Clamp(Norm, 0.f, 1.f) - 0.5f) * 2.f;   // -1 .. +1
		switch (Idx)
		{
		case Power:      return 1.f + 0.15f * T;
		case TopSpeed:   return 1.f + 0.08f * T;
		case Grip:       return 1.f + 0.15f * T;
		case Steering:   return 1.f + 0.15f * T;
		case RideHeight: return 3.0f * T;
		// ── SpringRate：调硬最多 +30%，调软最多 -20%（AntiRoll 同理 +40% / -30%）──
		case SpringRate: return 1.f + (T >= 0.f ? 0.30f * T : 0.20f * T);
		case AntiRoll:   return 1.f + (T >= 0.f ? 0.40f * T : 0.30f * T);
		case Boost:      return 1.f + 0.15f * T;
		default:         return 1.f;
		}
	}

	// 归一化滑块值 -> 相对原厂的带符号偏差（-1..+1），用于 UI 条形的左右偏移显示
	float DeltaFromNorm(int32 Idx, float Norm)
	{
		return (FMath::Clamp(Norm, 0.f, 1.f) - 0.5f) * 2.f;
	}

	// 生成 UI 显示文本：RideHeight 输出 "+1.5 cm" / "0.0 cm"，其余输出百分比（如 "107%"）
	FString FormatNorm(int32 Idx, float Norm)
	{
		const float N = FMath::Clamp(Norm, 0.f, 1.f);
		if (Idx == RideHeight)
		{
			const float Cm = ValueFromNorm(Idx, N);
			if (FMath::Abs(Cm) < 0.05f) return TEXT("0.0 cm");
			return FString::Printf(TEXT("%+.1f cm"), Cm);
		}
		return FString::Printf(TEXT("%.0f%%"), ValueFromNorm(Idx, N) * 100.f);
	}

	// 8 个滑块行的本地化名称（引擎动力/极速/轮胎抓地/转向锁角/离地高度/弹簧刚度/防倾杆/氮气增压）
	FString SliderName(int32 Idx)
	{
		switch (Idx)
		{
		case Power:      return FFuelLoc::T(TEXT("ENGINE POWER"));
		case TopSpeed:   return FFuelLoc::T(TEXT("TOP SPEED"));
		case Grip:       return FFuelLoc::T(TEXT("TYRE GRIP"));
		case Steering:   return FFuelLoc::T(TEXT("STEERING LOCK"));
		case RideHeight: return FFuelLoc::T(TEXT("RIDE HEIGHT"));
		case SpringRate: return FFuelLoc::T(TEXT("SPRING RATE"));
		case AntiRoll:   return FFuelLoc::T(TEXT("ANTI-ROLL BAR"));
		case Boost:      return FFuelLoc::T(TEXT("NITRO BOOST"));
		default:         return TEXT("");
		}
	}

	// PWR, TOP, GRIP, STEER, RIDE, SPRING, ARB, BOOST   (0.5 = stock)
	// 3 套调校预设（顺序：动力、极速、抓地、转向、离地、弹簧、防倾杆、氮气）：
	//   0 均衡 BALANCED（全部 0.5 原厂）；1 沙丘冲刺 DUNE SPRINT（高动力高氮气、低软悬挂）；
	//   2 岩石突袭 ROCK RAID（高离地软悬挂、大转向锁角、弱动力）
	static const float GPresets[3][NumSliders] = {
		{ 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f },  // BALANCED
		{ 0.85f, 0.85f, 0.35f, 0.62f, 0.28f, 0.72f, 0.55f, 0.90f },  // DUNE SPRINT: power + boost, low & soft
		{ 0.30f, 0.15f, 0.82f, 0.85f, 0.92f, 0.45f, 0.35f, 0.25f },  // ROCK RAID: tall & soft, steering lock
	};

	// 预设数量 / 预设名（本地化）/ 读取某预设的 8 个归一化值
	int32 PresetCount() { return 3; }

	FString PresetName(int32 PresetIdx)
	{
		switch (PresetIdx)
		{
		case 0: return FFuelLoc::T(TEXT("BALANCED"));
		case 1: return FFuelLoc::T(TEXT("DUNE SPRINT"));
		case 2: return FFuelLoc::T(TEXT("ROCK RAID"));
		default: return TEXT("");
		}
	}

	void PresetValues(int32 PresetIdx, float Out[NumSliders])
	{
		const int32 K = FMath::Clamp(PresetIdx, 0, 2);
		for (int32 i = 0; i < NumSliders; ++i) Out[i] = GPresets[K][i];
	}

	// 判断给定 8 个归一化值是否与某个预设一致（容差 0.004）：返回预设下标，否则 -1（表示自定义）
	int32 MatchPreset(const float* Norms)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			bool bSame = true;
			for (int32 i = 0; i < NumSliders; ++i)
			{
				if (FMath::Abs(Norms[i] - GPresets[k][i]) > 0.004f) { bSame = false; break; }
			}
			if (bSame) return k;
		}
		return -1;
	}

	// ----------------------------------------------------------------------------
	// 函数：FuelTune::DecodeTuning
	// 作用：把 8 个归一化滑块值（+ 空气套件选项 AeroOption）解码为物理修正 FVehicleTuning。
	// 说明：Norms 为空返回默认值；所有输入先夹到 0..1；
	//   派生量：阻尼倍率 SpringCDamp = sqrt(SpringRate)（保持阻尼比不变）；
	//           MassScale：轻量化空气套件（Option=1）质量 ×0.982（约减重 1.8%，18~32 kg）。
	// ----------------------------------------------------------------------------
	FVehicleTuning DecodeTuning(const float* Norms, int32 AeroOption)
	{
		FVehicleTuning Out;
		if (!Norms) return Out;
		auto N = [Norms](int32 i) { return FMath::Clamp(Norms[i], 0.f, 1.f); };
		Out.Power = ValueFromNorm(Power, N(Power));
		Out.TopSpeed = ValueFromNorm(TopSpeed, N(TopSpeed));
		Out.Grip = ValueFromNorm(Grip, N(Grip));
		Out.Steering = ValueFromNorm(Steering, N(Steering));
		Out.RideHeightCm = ValueFromNorm(RideHeight, N(RideHeight));
		Out.SpringRate = ValueFromNorm(SpringRate, N(SpringRate));
		Out.AntiRoll = ValueFromNorm(AntiRoll, N(AntiRoll));
		Out.Boost = ValueFromNorm(Boost, N(Boost));
		// Derived: damping tracks sqrt(spring rate) so the damping ratio stays constant.
		// ── 派生量：阻尼随 sqrt(弹簧刚度) 缩放，保持阻尼比恒定，避免调硬后弹跳 ──
		Out.SpringCDamp = FMath::Sqrt(Out.SpringRate);
		// Lightweight aero pack strips the roof kit / wing: ~1.8 % less mass (~18-32 kg depending on the car).
		// ── 轻量化空气套件（拆掉车顶架/尾翼）：整车质量 98.2% ──
		Out.MassScale = (AeroOption == 1) ? 0.982f : 1.f;
		return Out;
	}

	// ----------------------------------------------------------------------------
	// 函数：FuelTune::NormalizeTuningArrays
	// 作用：修正 / 校验存档中的调校与零件数组：
	//   1. VehicleTune 长度必须为 VehicleCount×8：不等则新建并填入默认 0.5，再尽量拷贝旧值；所有值夹到 0..1；
	//   2. VehicleParts 长度必须为 VehicleCount×6：不等则新建填 0（原厂）；每个槽位的值夹到 [0, OptionCount-1]。
	// ----------------------------------------------------------------------------
	void NormalizeTuningArrays(TArray<float>& VehicleTune, TArray<int32>& VehicleParts, int32 VehicleCount)
	{
		const int32 VCount = FMath::Max(1, VehicleCount);
		const int32 WantTune = VCount * NumSliders;
		// ── 调校数组长度不符（旧存档/新增车辆）：重建为默认值并拷贝已有部分 ──
		if (VehicleTune.Num() != WantTune)
		{
			TArray<float> Fresh;
			Fresh.Init(DefaultNorm, WantTune);
			const int32 Copy = FMath::Min(VehicleTune.Num(), WantTune);
			for (int32 i = 0; i < Copy; ++i) Fresh[i] = VehicleTune[i];
			VehicleTune = MoveTemp(Fresh);
		}
		for (float& V : VehicleTune) V = FMath::Clamp(V, 0.f, 1.f);
		const int32 WantParts = VCount * FuelParts::Count;
		if (VehicleParts.Num() != WantParts)
		{
			TArray<int32> FreshParts;
			FreshParts.Init(0, WantParts);
			const int32 Copy = FMath::Min(VehicleParts.Num(), WantParts);
			for (int32 i = 0; i < Copy; ++i) FreshParts[i] = VehicleParts[i];
			VehicleParts = MoveTemp(FreshParts);
		}
		for (int32 S = 0; S < FuelParts::Count; ++S)
		{
			// ── 零件选项下标夹到该槽位合法范围（0..可选项数-1）──
			const int32 MaxOpt = FMath::Max(0, FuelParts::OptionCount(S) - 1);
			for (int32 V = 0; V < VCount; ++V)
			{
				const int32 Idx = V * FuelParts::Count + S;
				if (VehicleParts.IsValidIndex(Idx)) VehicleParts[Idx] = FMath::Clamp(VehicleParts[Idx], 0, MaxOpt);
			}
		}
	}
}

namespace FuelParts
{
	static const int32 GNumMeshSlots = 8;
	// 每台车的 8 个分件网格槽名（网格资产命名规则 SM_<车型>_<槽名>，须与 Blender 分件一致）：
	// Chassis 底盘 / Suspension 悬挂 / Body 车身 / FrontEnd 车头 / Cabin 驾驶舱 / Deck 车顶平台 / RearEnd 车尾 / Accessory 可拆附件（车顶套件/尾翼）
	static const TCHAR* const GMeshSlots[8] = {
		TEXT("Chassis"), TEXT("Suspension"), TEXT("Body"), TEXT("FrontEnd"), TEXT("Cabin"), TEXT("Deck"), TEXT("RearEnd"), TEXT("Accessory")
	};

	int32 MeshSlotCount() { return GNumMeshSlots; }
	const TCHAR* MeshSlotName(int32 MeshSlotIndex) { return (MeshSlotIndex >= 0 && MeshSlotIndex < GNumMeshSlots) ? GMeshSlots[MeshSlotIndex] : TEXT(""); }
	int32 AccessoryMeshSlot() { return 7; }

	// 某槽位可选项数量：AeroKit 有 2 项（原厂/轻量化），其余槽位当前 1 项（原厂，预留扩展）
	int32 OptionCount(int32 Slot)
	{
		return Slot == AeroKit ? 2 : 1;
	}

	// 零件槽位的本地化名称（引擎/轮胎/氮气/悬挂/空气套件/车身套件）
	FString SlotName(int32 Slot)
	{
		switch (Slot)
		{
		case Engine:     return FFuelLoc::T(TEXT("ENGINE"));
		case Tires:      return FFuelLoc::T(TEXT("TYRES"));
		case Nitro:      return FFuelLoc::T(TEXT("NITROUS"));
		case Suspension: return FFuelLoc::T(TEXT("SUSPENSION"));
		case AeroKit:    return FFuelLoc::T(TEXT("AERO PACK"));
		case BodyKit:    return FFuelLoc::T(TEXT("BODY KIT"));
		default:         return TEXT("");
		}
	}

	// 某槽位某选项的本地化名称（如 AeroKit 的 STOCK RALLY PACK / LIGHTWEIGHT PACK）
	FString OptionName(int32 Slot, int32 Option)
	{
		switch (Slot)
		{
		case Engine:     return Option <= 0 ? FFuelLoc::T(TEXT("STOCK V8")) : TEXT("");
		case Tires:      return Option <= 0 ? FFuelLoc::T(TEXT("STOCK ALL-TERRAIN")) : TEXT("");
		case Nitro:      return Option <= 0 ? FFuelLoc::T(TEXT("STOCK NITROUS")) : TEXT("");
		case Suspension: return Option <= 0 ? FFuelLoc::T(TEXT("STOCK LONG-TRAVEL")) : TEXT("");
		case AeroKit:    return Option <= 0 ? FFuelLoc::T(TEXT("STOCK RALLY PACK")) : FFuelLoc::T(TEXT("LIGHTWEIGHT PACK"));
		case BodyKit:    return Option <= 0 ? FFuelLoc::T(TEXT("STOCK BODYWORK")) : TEXT("");
		default:         return TEXT("");
		}
	}

	// 某槽位某选项的本地化说明（描述用途与如何改装）
	FString OptionDesc(int32 Slot, int32 Option)
	{
		switch (Slot)
		{
		case Engine:     return FFuelLoc::T(TEXT("Factory powerplant. Level up in the garage."));
		case Tires:      return FFuelLoc::T(TEXT("Factory desert tyres. Level up in the garage."));
		case Nitro:      return FFuelLoc::T(TEXT("Factory nitrous bottle. Level up in the garage."));
		case Suspension: return FFuelLoc::T(TEXT("Long-travel coilovers. Fine-tune in the tuning workshop."));
		case AeroKit:
			return Option <= 0
				? FFuelLoc::T(TEXT("Roof light bar / rack / rear wing fitted. Swap for the lightweight pack to shed 18 kg."))
				: FFuelLoc::T(TEXT("Strips the roof kit for lower weight and a cleaner silhouette. -18 kg."));
		case BodyKit:    return FFuelLoc::T(TEXT("Factory bodywork. Alternative body kits coming in a future update."));
		default:         return TEXT("");
		}
	}

	// 槽位对应的旧版升级轨道：Engine->0、Tires->1、Nitro->2；其余槽位返回 -1（不可在车库升级等级）
	int32 UpgradeTrackForSlot(int32 Slot)
	{
		if (Slot == Engine) return 0;
		if (Slot == Tires) return 1;
		if (Slot == Nitro) return 2;
		return -1;
	}
}

namespace FuelEnv
{
	// 龙卷风档位：0 关闭 / 1 标准 / 2 强（共 3 档），TornadoModeName 返回本地化名称
	int32 TornadoModeCount() { return 3; }

	FString TornadoModeName(int32 Mode)
	{
		switch (Mode)
		{
		case 0: return FFuelLoc::T(TEXT("OFF"));
		case 1: return FFuelLoc::T(TEXT("STANDARD"));
		case 2: return FFuelLoc::T(TEXT("STRONG"));
		default: return TEXT("");
		}
	}

	// 把 0..24 的小时数格式化为 "HH:MM"（先对 24 取模保证负数/超界也合法，四舍五入到分钟）
	FString FormatHour(float Hour)
	{
		float H = FMath::Fmod(Hour, 24.f);
		if (H < 0.f) H += 24.f;
		const int32 TotalMin = FMath::RoundToInt(H * 60.f) % (24 * 60);
		return FString::Printf(TEXT("%02d:%02d"), TotalMin / 60, TotalMin % 60);
	}

	// P28: Event Setup "TIME SPEED" row — day-cycle multipliers cycled with left / right.
	// P28 时间流速档位共 7 档：0x（暂停）、1x、2x、4x、8x、16x、32x；TimeScaleStep 取档位值（下标自动取模）
	int32 TimeScaleStepCount() { return 7; }

	float TimeScaleStep(int32 Index)
	{
		static const float Steps[7] = { 0.f, 1.f, 2.f, 4.f, 8.f, 16.f, 32.f };
		return Steps[((Index % 7) + 7) % 7];
	}

	// 给定流速值，返回最接近的档位下标（用于 UI 显示/左右切换）；全天候查找，初值 1（1x）
	int32 TimeScaleStepIndex(float Scale)
	{
		int32 Best = 1;
		float BestD = 1.e9f;
		for (int32 I = 0; I < TimeScaleStepCount(); ++I)
		{
			const float D = FMath::Abs(TimeScaleStep(I) - Scale);
			if (D < BestD) { BestD = D; Best = I; }
		}
		return Best;
	}

	// 时间流速显示名：≈0 显示 "PAUSED"，否则 "Nx"（四舍五入到整数）
	FString TimeScaleName(float Scale)
	{
		if (Scale <= 0.01f) return FFuelLoc::T(TEXT("PAUSED"));
		return FString::Printf(TEXT("%dx"), FMath::RoundToInt(Scale));
	}

	// 根据小时数返回本地化时段名：<5 夜 / 5..7 黎明 / 7..11 上午 / 11..14 正午 / 14..17.5 下午 / 17.5..19.5 黄昏 / 其余夜晚
	FString PhaseName(float Hour)
	{
		float H = FMath::Fmod(Hour, 24.f);
		if (H < 0.f) H += 24.f;
		if (H < 5.f) return FFuelLoc::T(TEXT("NIGHT"));
		if (H < 7.f) return FFuelLoc::T(TEXT("DAWN"));
		if (H < 11.f) return FFuelLoc::T(TEXT("MORNING"));
		if (H < 14.f) return FFuelLoc::T(TEXT("MIDDAY"));
		if (H < 17.5f) return FFuelLoc::T(TEXT("AFTERNOON"));
		if (H < 19.5f) return FFuelLoc::T(TEXT("DUSK"));
		return FFuelLoc::T(TEXT("NIGHT"));
	}
}
