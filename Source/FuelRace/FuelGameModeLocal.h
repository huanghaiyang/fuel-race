#pragma once

#include "CoreMinimal.h"

namespace
{
	inline int32 CountSetBits(int32 Value)
	{
		int32 C = 0;
		for (int32 i = 0; i < 16; ++i) { if (Value & (1 << i)) ++C; }
		return C;
	}

	const TCHAR* const GDriverNames[3] = { TEXT("K. VOLKOV"), TEXT("S. ROURKE"), TEXT("M. ADEYEMI") };
	const int32 GDriverVehicles[3] = { 0, 2, 1 };
	const float GDriverSkill[3] = { 0.915f, 0.975f, 1.025f };
}
