#include "FuelGamepad.h"
#include "HAL/PlatformProcess.h"

FFuelGamepad::FFuelGamepad()
{
}

void FFuelGamepad::EnsureLoaded()
{
	if (bLoadAttempted) return;
	bLoadAttempted = true;
#if PLATFORM_WINDOWS
	static const TCHAR* DllNames[] = { TEXT("xinput1_4.dll"), TEXT("xinput1_3.dll"), TEXT("xinput9_1_0.dll") };
	for (const TCHAR* Dll : DllNames)
	{
		void* H = FPlatformProcess::GetDllHandle(Dll);
		if (!H) continue;
		void* GS = FPlatformProcess::GetDllExport(H, TEXT("XInputGetState"));
		void* SS = FPlatformProcess::GetDllExport(H, TEXT("XInputSetState"));
		if (GS && SS)
		{
			DllHandle = H;
			GetStateFn = (FGetStateFn)GS;
			SetStateFn = (FSetStateFn)SS;
			break;
		}
		FPlatformProcess::FreeDllHandle(H);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] XInput interface: %s"), GetStateFn ? TEXT("ready") : TEXT("unavailable"));
#endif
}

void FFuelGamepad::SetVirtual(bool bIn)
{
	if (bVirtual == bIn) return;
	bVirtual = bIn;
	PrevButtons = 0;
	Frame = FFuelPadFrame();
	for (int32 i = 0; i < 4; ++i)
	{
		bRepeatHeld[i] = false;
		RepeatTimer[i] = 0.f;
	}
	bAxisWasActive = false;
}

void FFuelGamepad::Poll(float Dt)
{
	if (bVirtual) return;
	EnsureLoaded();
	FFuelPadRaw Raw;
#if PLATFORM_WINDOWS
	if (GetStateFn)
	{
		struct FXInputGamepad
		{
			uint16 wButtons;
			uint8 bLeftTrigger;
			uint8 bRightTrigger;
			int16 sThumbLX;
			int16 sThumbLY;
			int16 sThumbRX;
			int16 sThumbRY;
		};
		struct FXInputState
		{
			uint32 dwPacketNumber;
			FXInputGamepad Gamepad;
		};
		FXInputState XS;
		FMemory::Memzero(XS);
		if (GetStateFn(0, &XS) == 0)
		{
			Raw.bConnected = true;
			Raw.Buttons = XS.Gamepad.wButtons;
			Raw.LeftTrigger = XS.Gamepad.bLeftTrigger;
			Raw.RightTrigger = XS.Gamepad.bRightTrigger;
			Raw.ThumbLX = XS.Gamepad.sThumbLX;
			Raw.ThumbLY = XS.Gamepad.sThumbLY;
			Raw.ThumbRX = XS.Gamepad.sThumbRX;
			Raw.ThumbRY = XS.Gamepad.sThumbRY;
		}
	}
#endif
	ProcessRaw(Raw, Dt);
}

void FFuelGamepad::ProcessRaw(const FFuelPadRaw& Raw, float Dt)
{
	Frame = FFuelPadFrame();
	Frame.bConnected = Raw.bConnected;
	if (!Raw.bConnected)
	{
		PrevButtons = 0;
		for (int32 i = 0; i < 4; ++i)
		{
			bRepeatHeld[i] = false;
			RepeatTimer[i] = 0.f;
		}
		bAxisWasActive = false;
		return;
	}

	const uint32 B = Raw.Buttons;
	const uint32 New = B & ~PrevButtons;
	Frame.bA = (New & 0x1000u) != 0;
	Frame.bB = (New & 0x2000u) != 0;
	Frame.bX = (New & 0x4000u) != 0;
	Frame.bY = (New & 0x8000u) != 0;
	Frame.bLB = (New & 0x0100u) != 0;
	Frame.bRB = (New & 0x0200u) != 0;
	Frame.bStart = (New & 0x0010u) != 0;
	Frame.bBack = (New & 0x0020u) != 0;
	Frame.bLS = (New & 0x0040u) != 0;
	Frame.bRS = (New & 0x0080u) != 0;
	PrevButtons = B;

	auto DeadZone = [](float V, float Dz) -> float
	{
		const float A = FMath::Abs(V);
		if (A <= Dz) return 0.f;
		return FMath::Sign(V) * (A - Dz) / (1.f - Dz);
	};
	// P1: dead-zones come from the saved profile (stick: AxisDead02, triggers: TrigDead02); defaults match the old fixed values.
	const float LX = DeadZone(Raw.ThumbLX / 32767.f, FMath::Clamp(AxisDead02 - 0.02f, 0.f, 0.38f));
	const float LY = DeadZone(Raw.ThumbLY / 32767.f, AxisDead02);
	const float RX = DeadZone(Raw.ThumbRX / 32767.f, FMath::Max(0.18f, AxisDead02));
	const float RY = DeadZone(Raw.ThumbRY / 32767.f, FMath::Max(0.18f, AxisDead02));

	// Fine control near the centre, full lock at the rim.
	Frame.Steer = FMath::Sign(LX) * FMath::Pow(FMath::Abs(LX), 1.35f);
	Frame.RightX = RX;
	Frame.RightY = RY;

	const float T0 = FMath::Clamp(TrigDead02, 0.f, 0.38f);
	auto Trig = [T0](uint8 V) -> float { return V > 40 ? FMath::Clamp((V - 40) / 215.f, 0.f, 1.f) : 0.f; };
	Frame.Throttle = Trig(Raw.RightTrigger);
	Frame.Brake = Trig(Raw.LeftTrigger);
	(void)T0;
	Frame.bDriftHeld = (B & 0x1000u) != 0;                          // A
	Frame.bBoostHeld = (B & 0x4000u) != 0 || (B & 0x0200u) != 0;    // X or RB

	// Navigation: D-pad + left stick, hold-repeat for both.
	const bool Active[4] = {
		(B & 0x0001u) != 0 || LY > 0.55f,   // up
		(B & 0x0002u) != 0 || LY < -0.55f,  // down
		(B & 0x0004u) != 0 || LX < -0.55f,  // left
		(B & 0x0008u) != 0 || LX > 0.55f    // right
	};
	bool Edge[4] = { false, false, false, false };
	for (int32 i = 0; i < 4; ++i)
	{
		if (Active[i])
		{
			if (!bRepeatHeld[i])
			{
				Edge[i] = true;
				bRepeatHeld[i] = true;
				RepeatTimer[i] = 0.36f;
			}
			else
			{
				RepeatTimer[i] -= Dt;
				if (RepeatTimer[i] <= 0.f)
				{
					Edge[i] = true;
					RepeatTimer[i] = 0.10f;
				}
			}
		}
		else
		{
			bRepeatHeld[i] = false;
			RepeatTimer[i] = 0.f;
		}
	}
	Frame.bNavUp = Edge[0];
	Frame.bNavDown = Edge[1];
	Frame.bNavLeft = Edge[2];
	Frame.bNavRight = Edge[3];

	const bool bEdge = Frame.bA || Frame.bB || Frame.bX || Frame.bY || Frame.bLB || Frame.bRB || Frame.bStart || Frame.bBack || Frame.bLS || Frame.bRS
		|| Frame.bNavUp || Frame.bNavDown || Frame.bNavLeft || Frame.bNavRight;
	const bool bAnyHeld = B != 0 || Frame.Throttle > 0.02f || Frame.Brake > 0.02f
		|| FMath::Abs((int32)Raw.ThumbLX) > 9000 || FMath::Abs((int32)Raw.ThumbLY) > 9000
		|| FMath::Abs((int32)Raw.ThumbRX) > 9000 || FMath::Abs((int32)Raw.ThumbRY) > 9000;
	Frame.bDirtyThisFrame = bEdge || (bAnyHeld && !bAxisWasActive);
	bAxisWasActive = bAnyHeld;
}

void FFuelGamepad::SetRumble(float Low, float High)
{
	Low = FMath::Clamp(Low, 0.f, 1.f);
	High = FMath::Clamp(High, 0.f, 1.f);
	if (FMath::Abs(Low - LastRumbleLow) < 0.015f && FMath::Abs(High - LastRumbleHigh) < 0.015f) return;
	LastRumbleLow = Low;
	LastRumbleHigh = High;
#if PLATFORM_WINDOWS
	if (bVirtual || !SetStateFn) return;
	struct FXInputVibration
	{
		uint16 wLeftMotorSpeed;
		uint16 wRightMotorSpeed;
	};
	FXInputVibration V;
	V.wLeftMotorSpeed = (uint16)FMath::RoundToInt(Low * 65535.f);
	V.wRightMotorSpeed = (uint16)FMath::RoundToInt(High * 65535.f);
	SetStateFn(0, &V);
#endif
}