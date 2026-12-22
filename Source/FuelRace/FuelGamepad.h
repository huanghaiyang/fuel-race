#pragma once

#include "CoreMinimal.h"

/**
 * Raw XInput pad snapshot. Button bits match the XINPUT_GAMEPAD_* constants so the QA tour can
 * feed synthetic input without touching XInput itself.
 */
struct FFuelPadRaw
{
	bool bConnected = false;
	uint32 Buttons = 0;
	uint8 LeftTrigger = 0;
	uint8 RightTrigger = 0;
	int16 ThumbLX = 0;
	int16 ThumbLY = 0;
	int16 ThumbRX = 0;
	int16 ThumbRY = 0;
};

/** Edge-detected, dead-zoned snapshot consumed by the controller, the vehicle and the HUD. */
struct FFuelPadFrame
{
	bool bConnected = false;
	/** Any button / stick / trigger activity this frame (used to switch HUD prompts to gamepad glyphs). */
	bool bDirtyThisFrame = false;

	// One-shot press edges (Xbox layout)
	bool bA = false, bB = false, bX = false, bY = false;
	bool bLB = false, bRB = false;
	bool bStart = false, bBack = false;
	bool bLS = false, bRS = false;

	// Navigation edges: D-pad plus left stick, with hold-repeat for the stick
	bool bNavUp = false, bNavDown = false, bNavLeft = false, bNavRight = false;

	// Analog driving channels
	float Steer = 0.f;        // -1 (left) .. +1 (right), dead-zoned + response curve
	float Throttle = 0.f;     // 0..1  right trigger
	float Brake = 0.f;        // 0..1  left trigger
	bool bDriftHeld = false;  // A
	bool bBoostHeld = false;  // X or RB
	float RightX = 0.f, RightY = 0.f;
};

/**
 * Self-contained XInput (Xbox 360 / Xbox One / Series) gamepad layer.
 * Loads xinput1_4.dll / xinput1_3.dll / xinput9_1_0.dll dynamically so no import library is
 * required at build time and the game still boots on machines without a controller.
 */
class FFuelGamepad
{
public:
	FFuelGamepad();

	/** Poll the real XInput device 0 and update edges / repeat timers. */
	void Poll(float Dt);

	/** Feed a raw state (used by Poll and by the scripted QA tour). */
	void ProcessRaw(const FFuelPadRaw& Raw, float Dt);

	const FFuelPadFrame& Get() const { return Frame; }

	/** Vibration: Low = heavy/left motor (0..1), High = high-frequency/right motor (0..1). */
	void SetRumble(float Low, float High);
	void StopRumble() { SetRumble(0.f, 0.f); }

	bool IsXInputLoaded() const { return GetStateFn != nullptr; }
	bool IsVirtual() const { return bVirtual; }
	void SetVirtual(bool bIn);
	/** P1: player-tunable stick / trigger dead-zones (0..0.4). */
	void SetDeadzones(float InAxis02, float InTrig02) { AxisDead02 = FMath::Clamp(InAxis02, 0.f, 0.4f); TrigDead02 = FMath::Clamp(InTrig02, 0.f, 0.4f); }
	float GetAxisDeadzone() const { return AxisDead02; }

private:
	using FGetStateFn = uint32 (*)(uint32, void*);
	using FSetStateFn = uint32 (*)(uint32, const void*);
	void EnsureLoaded();

	void* DllHandle = nullptr;
	FGetStateFn GetStateFn = nullptr;
	FSetStateFn SetStateFn = nullptr;
	bool bLoadAttempted = false;

	uint32 PrevButtons = 0;
	bool bRepeatHeld[4] = { false, false, false, false };
	float RepeatTimer[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bAxisWasActive = false;

	FFuelPadFrame Frame;
	bool bVirtual = false;
	float LastRumbleLow = -1.f;
	float LastRumbleHigh = -1.f;
	float AxisDead02 = 0.16f;
	float TrigDead02 = 0.16f;
};