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
		case SpringRate: return 1.f + (T >= 0.f ? 0.30f * T : 0.20f * T);
		case AntiRoll:   return 1.f + (T >= 0.f ? 0.40f * T : 0.30f * T);
		case Boost:      return 1.f + 0.15f * T;
		default:         return 1.f;
		}
	}

	float DeltaFromNorm(int32 Idx, float Norm)
	{
		return (FMath::Clamp(Norm, 0.f, 1.f) - 0.5f) * 2.f;
	}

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
	static const float GPresets[3][NumSliders] = {
		{ 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f },  // BALANCED
		{ 0.85f, 0.85f, 0.35f, 0.62f, 0.28f, 0.72f, 0.55f, 0.90f },  // DUNE SPRINT: power + boost, low & soft
		{ 0.30f, 0.15f, 0.82f, 0.85f, 0.92f, 0.45f, 0.35f, 0.25f },  // ROCK RAID: tall & soft, steering lock
	};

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
		Out.SpringCDamp = FMath::Sqrt(Out.SpringRate);
		// Lightweight aero pack strips the roof kit / wing: ~1.8 % less mass (~18-32 kg depending on the car).
		Out.MassScale = (AeroOption == 1) ? 0.982f : 1.f;
		return Out;
	}

	void NormalizeTuningArrays(TArray<float>& VehicleTune, TArray<int32>& VehicleParts, int32 VehicleCount)
	{
		const int32 VCount = FMath::Max(1, VehicleCount);
		const int32 WantTune = VCount * NumSliders;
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
	static const TCHAR* const GMeshSlots[8] = {
		TEXT("Chassis"), TEXT("Suspension"), TEXT("Body"), TEXT("FrontEnd"), TEXT("Cabin"), TEXT("Deck"), TEXT("RearEnd"), TEXT("Accessory")
	};

	int32 MeshSlotCount() { return GNumMeshSlots; }
	const TCHAR* MeshSlotName(int32 MeshSlotIndex) { return (MeshSlotIndex >= 0 && MeshSlotIndex < GNumMeshSlots) ? GMeshSlots[MeshSlotIndex] : TEXT(""); }
	int32 AccessoryMeshSlot() { return 7; }

	int32 OptionCount(int32 Slot)
	{
		return Slot == AeroKit ? 2 : 1;
	}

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

	FString FormatHour(float Hour)
	{
		float H = FMath::Fmod(Hour, 24.f);
		if (H < 0.f) H += 24.f;
		const int32 TotalMin = FMath::RoundToInt(H * 60.f) % (24 * 60);
		return FString::Printf(TEXT("%02d:%02d"), TotalMin / 60, TotalMin % 60);
	}

	// P28: Event Setup "TIME SPEED" row — day-cycle multipliers cycled with left / right.
	int32 TimeScaleStepCount() { return 7; }

	float TimeScaleStep(int32 Index)
	{
		static const float Steps[7] = { 0.f, 1.f, 2.f, 4.f, 8.f, 16.f, 32.f };
		return Steps[((Index % 7) + 7) % 7];
	}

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

	FString TimeScaleName(float Scale)
	{
		if (Scale <= 0.01f) return FFuelLoc::T(TEXT("PAUSED"));
		return FString::Printf(TEXT("%dx"), FMath::RoundToInt(Scale));
	}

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
