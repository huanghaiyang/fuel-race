// ============================================================================
// 文件：FuelGamepad.cpp
// 所属模块：输入 / 自包含 XInput 手柄层（实现）
// 文件职责：
//   - 构造：空实现（真正的 DLL 加载延迟到首次 Poll）。
//   - EnsureLoaded：只尝试一次，按顺序动态加载 xinput1_4.dll → xinput1_3.dll → xinput9_1_0.dll，查找 XInputGetState/XInputSetState 导出；
//     两个导出都找到则保留句柄与函数指针，否则释放并换下一个；最后记录 XInput 是否可用日志。
//   - SetVirtual：切换虚拟手柄模式（用于 QA 合成输入）：状态变化时清空上帧按键、当前帧、四个导航连发状态与摇杆活性标记。
//   - Poll：虚拟模式直接返回；否则 EnsureLoaded 后按 XInput 原始布局（FXInputGamepad/FXInputState）调用 XInputGetState(0) 读取 0 号手柄，
//     成功则填充 FFuelPadRaw（连接、按键、扳机、四轴摇杆），失败为未连接；最后 ProcessRaw 处理。
//   - ProcessRaw：把原始状态转为本帧 FFuelPadFrame：
//     * 未连接：清零上帧按键/连发/活性后返回；
//     * 边沿检测：New = B & ~PrevButtons 得到 A/B/X/Y/LB/RB/Start/Back/LS/RS 的一次性按下，再更新 PrevButtons；
//     * 摇杆死区（DeadZone lambda：死区内归零、死区外重映射到 0..1 并保留符号）：左摇杆 X 用 AxisDead02-0.02、Y 用 AxisDead02、
//       右摇杆至少 0.18；转向 Steer 对 LX 施加 1.35 次幂响应曲线（中心附近细腻、边缘满舵）；右摇杆直接给 RightX/RightY；
//     * 扳机：>40 才生效，线性映射 (V-40)/215 得 0..1 的 Throttle(右)/Brake(左)（当前实际使用固定 40 阈值，T0 仅保留）；
//     * 按住通道：A=漂移（bDriftHeld）、X 或 RB=氮气（bBoostHeld）；
//     * 导航：方向键四向或左摇杆超过 ±0.55 触发，四向各自维护“按下立刻触发一次 + 按住 0.36s 后每 0.10s 连发一次”；写回 bNavUp/Down/Left/Right；
//     * bDirtyThisFrame：本帧有任意按键边沿，或任意按住/显著摇杆活动首次出现（bAxisWasActive 由 false 变 true）时为 true，用于 HUD 切换提示。
//   - SetRumble：震动输出：夹到 0..1；变化小于 0.015 时不重复设置；记录缓存；虚拟模式或未加载 DLL 时跳过；否则按 FXInputVibration
//     （左/右马达 0..65535）调用 XInputSetState(0)。
// ============================================================================

#include "FuelGamepad.h"
#include "HAL/PlatformProcess.h"

// 函数：FFuelGamepad 构造 —— 空实现；XInput DLL 延迟到首次 Poll 时加载 ──
FFuelGamepad::FFuelGamepad()
{
}

// ----------------------------------------------------------------------------
// 函数：EnsureLoaded —— 只尝试一次动态加载 XInput：按 xinput1_4 → xinput1_3 → xinput9_1_0 顺序 GetDllHandle 并查找 XInputGetState /
//   XInputSetState 导出，两者齐全则记住句柄与函数指针，否则释放该 DLL 尝试下一个；最后日志输出 XInput 是否可用。
// ----------------------------------------------------------------------------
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

// 函数：SetVirtual —— 切换虚拟手柄模式（QA 合成输入用）：状态改变时清空上帧按键、当前帧、四向连发状态与摇杆活性 ──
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

// ----------------------------------------------------------------------------
// 函数：Poll —— 轮询真实 XInput 0 号手柄：虚拟模式直接返回；EnsureLoaded 后按 XInput 原始结构（wButtons/扳机/四轴）调用 XInputGetState(0)，
//   返回 0 表示连接并填充 FFuelPadRaw，否则为未连接状态；随后交给 ProcessRaw 做边沿/死区处理。
// ----------------------------------------------------------------------------
void FFuelGamepad::Poll(float Dt)
{
	if (bVirtual) return;
	EnsureLoaded();
	FFuelPadRaw Raw;
#if PLATFORM_WINDOWS
	if (GetStateFn)
	{
		// ── 按 XInput.h 布局本地声明的原始结构（XINPUT_GAMEPAD + XINPUT_STATE），避免引入 XInput 头文件──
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

// ----------------------------------------------------------------------------
// 函数：ProcessRaw —— 把手柄原始快照加工为本帧 FFuelPadFrame（详见文件头）：未连接时清零；按键边沿检测；摇杆死区与转向响应曲线；
//   扳机映射；按住通道（漂移 A、氮气 X/RB）；四向导航（方向键或左摇杆）按下立刻触发 + 按住连发；最后计算 bDirtyThisFrame。
// ----------------------------------------------------------------------------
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
	// ── 按键边沿：本帧新按下（B & ~PrevButtons）的位掩码映射为 A(0x1000)/B(0x2000)/X(0x4000)/Y(0x8000)/LB(0x0100)/RB(0x0200)/Start(0x0010)/Back(0x0020)/LS(0x0040)/RS(0x0080) ──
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

	// 函数（lambda）：DeadZone —— 径向死区：绝对值≤Dz 归零，否则按 (A-Dz)/(1-Dz) 重映射到 0..1 并保留符号 ──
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
	// ── P64：转向响应曲线 1.35 → 1.15 次幂 —— 旧曲线把半行程压到 0.31（转向只剩三成），高速小舵角被压得更钝；
	//    1.15 仍保留中心附近的一点细腻度，半行程 ≈0.45，满行程不变。右摇杆原样给 RightX/RightY 用于环视 ──
	Frame.Steer = FMath::Sign(LX) * FMath::Pow(FMath::Abs(LX), 1.15f);
	Frame.RightX = RX;
	Frame.RightY = RY;

	// ── 扳机：>40 才生效，线性映射 (V-40)/215 到 0..1（右扳机=油门、左扳机=刹车）──
	const float T0 = FMath::Clamp(TrigDead02, 0.f, 0.38f);
	auto Trig = [T0](uint8 V) -> float { return V > 40 ? FMath::Clamp((V - 40) / 215.f, 0.f, 1.f) : 0.f; };
	Frame.Throttle = Trig(Raw.RightTrigger);
	Frame.Brake = Trig(Raw.LeftTrigger);
	(void)T0;
	// ── 按住通道：A(0x1000)=手刹漂移；X(0x4000) 或 RB(0x0200)=氮气加速 ──
	Frame.bDriftHeld = (B & 0x1000u) != 0;                          // A
	Frame.bBoostHeld = (B & 0x4000u) != 0 || (B & 0x0200u) != 0;    // X or RB

	// Navigation: D-pad + left stick, hold-repeat for both.
	// ── 导航激活判定：上/下/左/右 = 方向键对应位 或 左摇杆 Y/LY>0.55(上)、LY<-0.55(下)、LX<-0.55(左)、LX>0.55(右) ──
	const bool Active[4] = {
		(B & 0x0001u) != 0 || LY > 0.55f,   // up
		(B & 0x0002u) != 0 || LY < -0.55f,  // down
		(B & 0x0004u) != 0 || LX < -0.55f,  // left
		(B & 0x0008u) != 0 || LX > 0.55f    // right
	};
	// ── P92-2：十字键“上”首次按下边沿（只看 XInput 0x0001 位且尚未处于按住态，不连发）──
	Frame.bDpadUp = ((B & 0x0001u) != 0) && !bRepeatHeld[0];
	bool Edge[4] = { false, false, false, false };
	for (int32 i = 0; i < 4; ++i)
	{
		if (Active[i])
		{
			// ── 连发计时：首次按下立刻产生边沿并设 0.36s 延迟；持续按住时每 0.10s 再产生一次边沿；松开清零 ──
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

	// ── bDirtyThisFrame：任一按键边沿，或首次出现按住/摇杆超过 9000 的显著活动（bAxisWasActive 由 false 变 true）即视为“本帧有手柄活动”，用于切 HUD 提示 ──
	const bool bEdge = Frame.bA || Frame.bB || Frame.bX || Frame.bY || Frame.bLB || Frame.bRB || Frame.bStart || Frame.bBack || Frame.bLS || Frame.bRS
		|| Frame.bNavUp || Frame.bNavDown || Frame.bNavLeft || Frame.bNavRight;
	const bool bAnyHeld = B != 0 || Frame.Throttle > 0.02f || Frame.Brake > 0.02f
		|| FMath::Abs((int32)Raw.ThumbLX) > 9000 || FMath::Abs((int32)Raw.ThumbLY) > 9000
		|| FMath::Abs((int32)Raw.ThumbRX) > 9000 || FMath::Abs((int32)Raw.ThumbRY) > 9000;
	Frame.bDirtyThisFrame = bEdge || (bAnyHeld && !bAxisWasActive);
	bAxisWasActive = bAnyHeld;
}

// ----------------------------------------------------------------------------
// 函数：SetRumble —— 振动输出：强度夹到 0..1；与上次缓存差不足 0.015 则跳过；虚拟模式或 DLL 未加载时只更新缓存不调用；
//   否则转为 FXInputVibration（左右马达 0..65535）调用 XInputSetState(0)。
// ----------------------------------------------------------------------------
void FFuelGamepad::SetRumble(float Low, float High)
{
	Low = FMath::Clamp(Low, 0.f, 1.f);
	High = FMath::Clamp(High, 0.f, 1.f);
	// ── 死区式节流：变化小于 0.015 不重复下发给驱动 ──
	if (FMath::Abs(Low - LastRumbleLow) < 0.015f && FMath::Abs(High - LastRumbleHigh) < 0.015f) return;
	LastRumbleLow = Low;
	LastRumbleHigh = High;
#if PLATFORM_WINDOWS
	if (bVirtual || !SetStateFn) return;
	// ── 本地声明的 XINPUT_VIBRATION 结构：左（低频/重）与右（高频/轻）马达速度 0..65535 ──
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