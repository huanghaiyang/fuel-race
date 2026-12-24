#pragma once

namespace VehicleLocal
{
	const FVector2D AxleSigns[4] = { FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, -1), FVector2D(-1, 1) };

	// Rough-road pitch guard: (1) an active pitch damper while >= 2 wheels are planted (damps the suspension's
	// fore/aft rocking mode, the lateral twin of the anti-roll bar, without adding spring stiffness) and (2) an
	// airborne auto-level that gently aligns the chassis with the slope it is about to land on, so dune launches
	// and ridge jumps land flat instead of tail-first / nose-first. The QA pitch test can pass -NoPitchFix to
	// measure the unguarded behaviour as an A/B reference; normal play always keeps it enabled. Every gain can be
	// overridden from the command line so a tuning sweep does not need a rebuild:
	// -PitchK= -PitchC= -PitchDead= -PitchAirK= -PitchAirC= -PitchLoadG= -PitchCap= -PitchFilter=1
	struct FPitchFixParams
	{
		bool bEnabled = true;
		float GainK = 0.f;       // grounded attitude stiffness (rad/s^2 per unit excess sin(pitch)); 0 = pure damper
		float GainC = 10.f;      // grounded pitch-rate damping (1/s), halved on 2-wheel contact
		float DeadSin = 0.045f;  // attitude dead-zone in sin(pitch): ~2.6 degrees of free chassis pitch (GainK / AirK only)
		float MaxLoadG = 3.2f;   // per-wheel suspension bump-stop ceiling in g (3.2 = stock value)
		float RateCap = 0.f;     // hard cap on grounded pitch rate (rad/s); 0 disables
		float AirK = 16.f;       // airborne auto-level stiffness toward the landing slope (0 = leave the car free)
		float AirC = 4.f;        // airborne pitch-rate damping (1/s)
		bool bFilter = false;    // optional zero-phase terrain pre-filter (off: it unloaded wheels in dune dips)
	};
inline 	const FPitchFixParams& PitchFix()
	{
		static FPitchFixParams P = []()
		{
			FPitchFixParams Q;
			const TCHAR* Cmd = FCommandLine::Get();
			Q.bEnabled = !FParse::Param(Cmd, TEXT("NoPitchFix"));
			FParse::Value(Cmd, TEXT("PitchK="), Q.GainK);
			FParse::Value(Cmd, TEXT("PitchC="), Q.GainC);
			FParse::Value(Cmd, TEXT("PitchDead="), Q.DeadSin);
			FParse::Value(Cmd, TEXT("PitchLoadG="), Q.MaxLoadG);
			FParse::Value(Cmd, TEXT("PitchCap="), Q.RateCap);
			FParse::Value(Cmd, TEXT("PitchAirK="), Q.AirK);
			FParse::Value(Cmd, TEXT("PitchAirC="), Q.AirC);
			int32 F = 0; FParse::Value(Cmd, TEXT("PitchFilter="), F); Q.bFilter = F != 0;
			return Q;
		}();
		return P;
	}
inline 	bool bPitchFilterOn()
	{
		const FPitchFixParams& P = PitchFix();
		return P.bEnabled && P.bFilter;
	}

inline 	FString SlotKey(FName Slot)
	{
		FString S = Slot.ToString().ToLower();
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT("-"), TEXT(""));
		return S;
	}
}
