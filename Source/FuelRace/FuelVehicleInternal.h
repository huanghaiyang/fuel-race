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
		float MaxLoadG = 2.6f;   // per-wheel suspension bump-stop ceiling in g (P26: 3.2 -> 2.6, less launch over crests)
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

// P23: automatic 6-speed gearbox ("分档位加速"). Each gear covers a slice of the car's top speed up to its redline;
// the drive envelope falls off inside the gear and jumps back up on the up-shift, so every gear pulls hard at low
// rpm and fades toward redline before the next gear kicks in.  Top gear reaches the full 300 km/h top speed.
namespace FuelGear
{
	constexpr int32 NumGears = 6;
	// Speed at redline in each gear as a fraction of the car's top speed (TopFrac[5] > 1 so the aero drag + envelope
	// converge exactly at TopSpeed instead of below it).
	constexpr float TopFrac[NumGears] = { 0.150f, 0.270f, 0.400f, 0.560f, 0.750f, 1.040f };
	// Torque multiplication per gear: short low gears multiply torque, top gear is the long-legged cruiser.
	constexpr float Mul[NumGears] = { 1.34f, 1.20f, 1.08f, 1.00f, 0.95f, 0.90f };
	constexpr float UpShiftR = 0.82f;     // in-gear rpm fraction that triggers an up-shift
	constexpr float DownShiftR = 0.42f;   // in-gear rpm fraction that triggers a down-shift (hysteresis below every post-shift rpm)
	constexpr float ShiftCutS = 0.16f;    // torque cut duration of one shift (s)
	constexpr float ShiftCutTorque = 0.35f; // torque fraction left while the box is mid-shift
	constexpr float DragFactor = 0.06f;   // aero drag scale calibrated so top gear converges at TopSpeed (was 0.82)
}
