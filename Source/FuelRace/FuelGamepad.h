// ============================================================================
// 文件：FuelGamepad.h
// 所属模块：输入 / 自包含 XInput 手柄层（声明）
// 文件职责：
//   - FFuelPadRaw：XInput 原始快照（连接状态、16 位按键位掩码（与 XINPUT_GAMEPAD_* 常量一致）、左右扳机 0..255、左右摇杆 int16），
//     供 Poll 使用，也供 QA 巡游注入合成输入而不触碰真实 XInput。
//   - FFuelPadFrame：经边沿检测与死区处理后的每帧手柄快照，供控制器/车辆/HUD 消费：连接状态、bDirtyThisFrame（本帧是否有活动，用于切换 HUD
//     按键提示）、一次性按下边沿（A/B/X/Y/LB/RB/Start/Back/LS/RS）、导航边沿（方向键 + 左摇杆带按住连发：bNavUp/Down/Left/Right）、
//     模拟通道（Steer -1..+1 带死区与响应曲线、Throttle 右扳机、Brake 左扳机、bDriftHeld(A)、bBoostHeld(X/RB)、RightX/RightY 右摇杆）。
//   - FFuelGamepad：自包含 XInput（Xbox 360/One/Series）手柄层：动态加载 xinput1_4.dll / xinput1_3.dll / xinput9_1_0.dll（无需导入库，
//     无手柄机器也能启动）。接口：Poll 轮询真实 0 号手柄并更新边沿/连发计时；ProcessRaw 处理原始状态（供 Poll 与合成 QA 输入共用）；
//     Get 取帧数据；SetRumble/StopRumble 振动（低频左马达重震、高频右马达轻震）；IsXInputLoaded；SetVirtual/IsVirtual 虚拟手柄模式；
//     SetDeadzones/GetAxisDeadzone（P1 玩家可调摇杆/扳机死区 0..0.4，默认 0.16）。私有：DLL 句柄与函数指针、加载尝试标记、上帧按键、
//     四个导航方向按住/连发计时、摇杆活性、当前帧、虚拟标志、上次震动值缓存、死区参数。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

/**
 * Raw XInput pad snapshot. Button bits match the XINPUT_GAMEPAD_* constants so the QA tour can
 * feed synthetic input without touching XInput itself.
 */
// ── 结构体 FFuelPadRaw：XInput 原始快照（按键位掩码与 XINPUT_GAMEPAD_* 一致，扳机 0..255，摇杆 int16；QA 巡游可注入合成输入）──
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
// ── 结构体 FFuelPadFrame：边沿检测 + 死区处理后的手柄帧（被控制器、车辆、HUD 消费）──
struct FFuelPadFrame
{
	bool bConnected = false;
	/** Any button / stick / trigger activity this frame (used to switch HUD prompts to gamepad glyphs). */
	// ── 本帧是否有任何手柄活动（用于把 HUD 按键提示切换为手柄符号）──
	bool bDirtyThisFrame = false;

	// One-shot press edges (Xbox layout)
	bool bA = false, bB = false, bX = false, bY = false;
	bool bLB = false, bRB = false;
	bool bStart = false, bBack = false;
	bool bLS = false, bRS = false;

	// Navigation edges: D-pad plus left stick, with hold-repeat for the stick
	bool bNavUp = false, bNavDown = false, bNavLeft = false, bNavRight = false;
	// P92-2: D-pad Up initial press edge (no hold-repeat, ignores left stick) — used for headlight toggle while driving
	// ── 手柄十字键“上”的首次按下边沿（不连发、不含左摇杆）——驾驶中切换车灯用，避免推住左摇杆/按住方向键连发把车灯反复开关 ──
	bool bDpadUp = false;

	// Analog driving channels
	// ── 模拟驾驶通道：Steer 转向（-1 左..+1 右，已死区与响应曲线）、Throttle 右扳机 0..1、Brake 左扳机 0..1、A 键漂移、X/RB 氮气；右摇杆 RightX/RightY 用于环视 ──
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
// ── 类 FFuelGamepad：自包含 XInput 手柄层（动态加载 xinput DLL，无导入库依赖，无手柄也能启动）──
class FFuelGamepad
{
public:
	FFuelGamepad();

	/** Poll the real XInput device 0 and update edges / repeat timers. */
	// 函数：Poll —— 轮询真实 XInput 0 号手柄，读取原始状态后交给 ProcessRaw 更新边沿/连发 ──
	void Poll(float Dt);

	/** Feed a raw state (used by Poll and by the scripted QA tour). */
	// 函数：ProcessRaw —— 把原始状态加工为本帧 FFuelPadFrame（按键边沿、导航连发、摇杆死区与曲线）；同时用于真实轮询与合成 QA 输入 ──
	void ProcessRaw(const FFuelPadRaw& Raw, float Dt);

	const FFuelPadFrame& Get() const { return Frame; }

	/** Vibration: Low = heavy/left motor (0..1), High = high-frequency/right motor (0..1). */
	// 函数：SetRumble / StopRumble —— 设置手柄振动：Low 低频（重/左马达，硬地/撞击/落地）、High 高频（轻/右马达，氮气/检查点）；StopRumble 立即停止 ──
	void SetRumble(float Low, float High);
	void StopRumble() { SetRumble(0.f, 0.f); }

	bool IsXInputLoaded() const { return GetStateFn != nullptr; }
	bool IsVirtual() const { return bVirtual; }
	void SetVirtual(bool bIn);
	/** P1: player-tunable stick / trigger dead-zones (0..0.4). */
	// 函数：SetDeadzones / GetAxisDeadzone —— P1 玩家可调摇杆与扳机死区（各夹到 0..0.4），默认 0.16；另有 IsXInputLoaded 与 SetVirtual/IsVirtual（合成输入模式）──
	void SetDeadzones(float InAxis02, float InTrig02) { AxisDead02 = FMath::Clamp(InAxis02, 0.f, 0.4f); TrigDead02 = FMath::Clamp(InTrig02, 0.f, 0.4f); }
	float GetAxisDeadzone() const { return AxisDead02; }

private:
	// ── 私有实现：动态加载的 XInput DLL 句柄与 XInputGetState/XInputSetState 函数指针（类型签名取自 XInput API）──
	using FGetStateFn = uint32 (*)(uint32, void*);
	using FSetStateFn = uint32 (*)(uint32, const void*);
	void EnsureLoaded();

	void* DllHandle = nullptr;
	FGetStateFn GetStateFn = nullptr;
	FSetStateFn SetStateFn = nullptr;
	bool bLoadAttempted = false;

	uint32 PrevButtons = 0;
	// ── 导航连发状态：四个方向（上/下/左/右）是否按住及连发计时；bAxisWasActive 为上一帧是否检测到摇杆活动 ──
	bool bRepeatHeld[4] = { false, false, false, false };
	float RepeatTimer[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bAxisWasActive = false;

	// ── 当前帧快照；bVirtual 虚拟手柄标志（不从真实 DLL 读取）；上次震动缓存避免重复设置；AxisDead02/TrigDead02 为摇杆/扳机死区 ──
	FFuelPadFrame Frame;
	bool bVirtual = false;
	float LastRumbleLow = -1.f;
	float LastRumbleHigh = -1.f;
	float AxisDead02 = 0.16f;
	float TrigDead02 = 0.16f;
};