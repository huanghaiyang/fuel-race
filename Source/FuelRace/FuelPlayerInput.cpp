// ============================================================================
// 文件：FuelPlayerInput.cpp
// 所属模块：输入 / HUD 绘制入口（玩家控制器：开发控制台命令、每帧输入处理、手柄震动反馈）
// 文件职责：
//   - FuelCell（仅非 Shipping）：开发用传送命令 `FuelCell <单元> [朝向角]`：用 FFuelTerrain::SinaiGridCenterCm 解析 100m QA 网格单元中心
//     （A1..S20，未知单元打警告返回），按朝向（默认 +X）把玩家车 PlaceOnGround 贴地放置并清零翻转/卡住计时，按最近赛段设置 RaceSeq，
//     记录“单元→坐标/赛段/偏离路线距离”日志。
//   - FuelGrid（仅非 Shipping）：`FuelGrid 0/1` 显示或隐藏开发 QA 网格。
//   - PlayerTick：输入总处理：
//     * 加载中或倒计时预热中（P5/P7）：只轮询手柄并清零手柄输入/视角，锁定一切操作直到资源就绪与起跑网格渲染稳定；
//     * 平滑帧耗时/帧率（指数平滑 0.07）；-AutoMode=ui 巡游期间使用合成手柄输入（Pad.ProcessRaw(AutoPadRaw)），其他自动模式直接返回不响应输入；
//     * 每帧实时应用存档中的驾驶选项（手柄死区；非菜单/结算时把 FOV/转向灵敏度/驾驶辅助推给玩家车）；
//     * 键盘边沿检测：W/S/A/D 与方向键→DX/DY，Enter/Space 确认，Esc/退格 返回；扫描 TrackedKeys 判断是否键盘活跃从而切换
//       bUsingGamepad（驱动 HUD 提示键鼠/手柄）；F2 随时循环画质预设；
//     * 菜单/暂停/结算流程：合并手柄导航与确认/返回（Start 在暂停页或来自暂停的选项页当返回，其余当确认），清零车辆手柄输入并停止震动；
//       车库页 Q/E（LB/RB）切升级槽、U（X）购买升级；菜单页 T/Y=Tune/EventEnv、P=Parts、Tab=预设/选项、R=重置；最后统一调用 MenuInput；
//     * 驾驶上下文（Racing/FreeRide/Countdown）：把手柄油门/刹车/转向/漂移/氮气推给车辆；P23 右摇杆水平轴透传给车辆用于环视（非倒计时）；
//     * 比赛流程：Esc/P/Start 切换暂停；C/Y/LB 切视角；R/B 复位到赛道；自由驾驶：Esc/Start 回主菜单、C/Y/LB 切视角、R/B 复位、V/Back/RB 切天气、
//       T/X 启动 90 秒冲刺；倒计时中允许 C/Y/LB 切视角；
//     * 最后调用 UpdatePadFeedback 更新震动。
//   - UpdatePadFeedback：手柄震动合成：行驶中高频/低频马达基础强度（硬地轻震、离赛道或打滑加强、氮气时高频强震）；滞空超过 0.22s 后落地给
//     低频脉冲；单帧前进速度骤降（碰撞）给低频冲击脉冲并按幅度加车身损伤；检查点闪光跳变给高频确认脉冲；脉冲随时间衰减并与目标强度取最大、
//     以 14/s 平滑逼近，最后乘存档震动强度写入手柄。
// ============================================================================

#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "Engine/Engine.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"
#include "FuelHudInternal.h"

// 函数：FuelCell（开发控制台命令，非 Shipping）—— 把玩家车传送到 QA 网格单元中心（贴地、可选朝向、清零翻转/卡住计时、按最近赛段设 RaceSeq）并打日志 ──
void AFuelPlayerController::FuelCell(const FString& CellName, float YawDeg)
{
#if !UE_BUILD_SHIPPING
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !GM->Player || !GM->World) return;
	float CX = 0.f, CY = 0.f;
	// ── 解析网格单元名：未知单元打警告并返回 ──
	if (!FFuelTerrain::SinaiGridCenterCm(CellName, CX, CY))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] FuelCell: unknown cell '%s' (expected A1..S20)"), *CellName);
		return;
	}
	FVector Dir = YawDeg != 0.f ? FRotator(0.f, YawDeg, 0.f).RotateVector(FVector(1.f, 0.f, 0.f)) : FVector(1.f, 0.f, 0.f);
	GM->Player->PlaceOnGround(CX, CY, Dir, true);
	GM->Player->FlipTimer = 0.f;
	GM->Player->StuckTimer = 0.f;
	int32 NearStage = 0; float NearDist = 0.f;
	FFuelTerrain::SinaiNearest(CX, CY, NearStage, NearDist);
	GM->Player->RaceSeq = NearStage;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] FuelCell %s -> pos=(%.0f,%.0f) stage=%d offRoute=%.1fm"), *CellName, CX, CY, NearStage + 1, NearDist * 0.01f);
#endif
}

// 函数：FuelGrid（开发控制台命令，非 Shipping）—— 切换世界内开发 QA 网格与标签的可见性 ──
void AFuelPlayerController::FuelGrid(int32 Show)
{
#if !UE_BUILD_SHIPPING
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (GM && GM->World) GM->World->SetDevGridVisible(Show != 0);
#endif
}

// ----------------------------------------------------------------------------
// 函数：PlayerTick —— 每帧输入处理（详见文件头）：先处理加载/预热锁定，再轮询/合成手柄、应用驾驶选项、检测键鼠与设备切换、F2 画质循环，
//   然后按流程（菜单/暂停/结算 → MenuInput；驾驶 → 手柄模拟量与视角；比赛/自由驾驶/倒计时 → 动作按键）分发，最后更新震动反馈。
// ----------------------------------------------------------------------------
void AFuelPlayerController::PlayerTick(float DeltaTime)
{
	FFuelP96Scope P96ActScope(FP96A_PC);
	Super::PlayerTick(DeltaTime);
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM) return;

	// P5/P7: the loading screen owns the frame -- input is locked until the world/resources are ready
	// (the pending action starts automatically from AFuelGameMode::FinishLoading(); the start countdown is armed only
	// after the entry gate passed: resources compiled + streamed + grid view rendered).
	// ── P5/P7：加载界面或倒计时预热期间拥有整个画面——输入锁定（只轮询手柄并把玩家手柄输入/视角清零），待办动作由 FinishLoading 触发 ──
	if (GM->Flow == EFuelFlow::Loading || GM->IsCountdownWarmup())
	{
		Pad.Poll(FMath::Clamp(DeltaTime, 0.0005f, 0.1f));
		if (GM->Player) { GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false); GM->Player->SetPadLook(0.f); }
		return;
	}

	const float Dt = FMath::Clamp(DeltaTime, 0.0005f, 0.1f);
	// ── 平滑帧耗时与帧率读数（供选项页遥测显示）──
	SmoothedFrameMs = FMath::Lerp(SmoothedFrameMs, Dt * 1000.f, 0.07f);
	SmoothedFPS = 1000.f / FMath::Max(0.01f, SmoothedFrameMs);

	// ----- XInput gamepad poll (synthetic pad while the -AutoMode=ui QA tour runs) -----
	// ── 自动巡游：AutoMode 5（UI 巡游）使用合成手柄输入（Pad.SetVirtual + ProcessRaw(AutoPadRaw)）来驱动界面；其他自动模式仅轮询真实手柄后直接返回，不响应输入 ──
	if (GM->bAutoDemo)
	{
		if (GM->AutoMode == 5 && GM->bAutoPadActive)
		{
			Pad.SetVirtual(true);
			Pad.ProcessRaw(GM->AutoPadRaw, Dt);
		}
		else
		{
			if (Pad.IsVirtual()) Pad.SetVirtual(false);
			Pad.Poll(Dt);
			// P90：AutoMode=36（dev）等自动巡游在开发者模式下仍需驱动自由相机
			if (bDevMode) TickDevMode(Dt);
			return;
		}
	}
	else
	{
		Pad.Poll(Dt);
	}
	// P90：F9 切换开发者模式（仅交互游玩；自动巡游由 AutoMode=36 的脚本调 FuelDev 开启）；开启后自由相机接管输入并直接返回
	if (!GM->bAutoDemo && WasInputKeyJustPressed(EKeys::F9))
	{
		FuelDev(bDevMode ? 0 : 1);
	}
	if (bDevMode)
	{
		if (!GM->bAutoDemo) Pad.StopRumble();
		TickDevMode(Dt);
		return;
	}

	// P1: live-apply the saved driving options (deadzone, FOV, sensitivity, assist) every frame.
	// ── P1：每帧实时应用存档中的驾驶选项：手柄摇杆/扳机死区；非菜单/结算时把 FOV、转向灵敏度、驾驶辅助推给玩家车（调节即生效）──
	if (GM->Save)
	{
		Pad.SetDeadzones(GM->Save->GamepadDeadzone, GM->Save->GamepadDeadzone);
		if (GM->Player && GM->Flow != EFuelFlow::Menu && GM->Flow != EFuelFlow::Results)
		{
			GM->Player->SetPlayerTuning(GM->Save->FOV, GM->Save->SteerSensitivity, GM->Save->DriveAssist != 0);
		}
	}
	const FFuelPadFrame& F = Pad.Get();

	// ----- Keyboard edges (classic controls) -----
	int32 DX = 0, DY = 0;
	// ── 键盘边沿输入：W/↑、S/↓、A/←、D/→ 映射到 DX/DY；Enter/Space 确认；Esc/Backspace 返回 ──
	const bool bKbW = WasInputKeyJustPressed(EKeys::W) || WasInputKeyJustPressed(EKeys::Up);
	const bool bKbS = WasInputKeyJustPressed(EKeys::S) || WasInputKeyJustPressed(EKeys::Down);
	const bool bKbA = WasInputKeyJustPressed(EKeys::A) || WasInputKeyJustPressed(EKeys::Left);
	const bool bKbD = WasInputKeyJustPressed(EKeys::D) || WasInputKeyJustPressed(EKeys::Right);
	if (bKbW) DY -= 1;
	if (bKbS) DY += 1;
	if (bKbA) DX -= 1;
	if (bKbD) DX += 1;
	const bool bKbConfirm = WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar);
	const bool bKbBack = WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace);

	// ----- Active device detection (drives the HUD button prompts) -----
	// ── 活跃设备检测：任何被跟踪键按下则切到键鼠（bUsingGamepad=false），手柄本帧有活动则切到手柄（驱动 HUD 按键提示从键鼠切换为手柄符号）──
	static const FKey TrackedKeys[] = {
		EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right,
		EKeys::Enter, EKeys::SpaceBar, EKeys::Escape, EKeys::BackSpace, EKeys::LeftShift, EKeys::RightShift,
		EKeys::P, EKeys::C, EKeys::R, EKeys::V, EKeys::F2, EKeys::T, EKeys::U, EKeys::Q, EKeys::E, EKeys::L
	};
	bool bKeyDown = false;
	for (const FKey& K : TrackedKeys)
	{
		if (IsInputKeyDown(K)) { bKeyDown = true; break; }
	}
	if (bKeyDown && bUsingGamepad)
	{
		bUsingGamepad = false;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Active input device -> KEYBOARD"));
	}
	if (F.bDirtyThisFrame && !bUsingGamepad)
	{
		bUsingGamepad = true;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Active input device -> GAMEPAD (XINPUT)"));
	}

	// F2 cycles the quality preset from anywhere (also works mid-race; a banner confirms the level).
	// ── F2：任何界面（含比赛中）循环切换画质预设并弹横幅提示 ──
	if (WasInputKeyJustPressed(EKeys::F2)) GM->CycleQualityPreset(1);

	// ----- Menu / pause / results: keyboard + gamepad feed the same MenuInput -----
	// ----------------------------------------------------------------------------
	// 菜单/暂停/结算流程：键盘与手柄合并为同一套 MenuInput 输入（方向、确认、返回）；同时清零车辆手柄输入并停止震动；
	//   处理车库升级快捷键（Q/E 或 LB/RB 切槽、U 或 X 购买），P16 页面快捷键（T/Y 调校或环境、P 零件箱、Tab 预设/选项、R 重置），最后派发 MenuInput。
	// ----------------------------------------------------------------------------
	if (GM->Flow == EFuelFlow::Menu || GM->Flow == EFuelFlow::Paused || GM->Flow == EFuelFlow::Results)
	{
		if (F.bNavUp) DY -= 1;
		if (F.bNavDown) DY += 1;
		if (F.bNavLeft) DX -= 1;
		if (F.bNavRight) DX += 1;
		// ── 确认/返回合并（键盘 Enter/Space 或手柄 A 为确认；Esc/Backspace 或 B 为返回）；下一条：Start 键在暂停页或来自暂停的选项页上按返回处理，其余按确认 ──
		bool bConfirm = bKbConfirm || F.bA;
		bool bBack = bKbBack || F.bB;
		if (F.bStart)
		{
			if (GM->Page == EFuelPage::Pause || (GM->Page == EFuelPage::Options && GM->bOptionsFromPause)) bBack = true;
			else bConfirm = true;
		}
		if (GM->Player) { GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false); GM->Player->SetPadLook(0.f); }
		Pad.StopRumble();
		RumbleLow = RumbleHigh = RumbleImpulseLow = RumbleImpulseHigh = 0.f;
		// ── 车库升级快捷键：Q/LB、E/RB 切换升级槽；U/X 购买当前升级槽的下一级 ──
		if (GM->Page == EFuelPage::Garage && GM->Flow == EFuelFlow::Menu)
		{
			if (WasInputKeyJustPressed(EKeys::Q) || F.bLB) GM->CycleUpgradeSlot(-1);
			if (WasInputKeyJustPressed(EKeys::E) || F.bRB) GM->CycleUpgradeSlot(1);
			if (WasInputKeyJustPressed(EKeys::U) || F.bX) GM->TryBuyUpgrade(-1);
		}
		// P16 page shortcuts: T = tuning workshop (Garage) / event setup (Events), P = parts bin, Tab = preset / option, R = reset.
		// ── P16 页面辅助快捷键（仅主菜单流程）：T/Y→MenuAuxKey(0)、P→(1)、Tab→(2)、R→(3) ──
		if (GM->Flow == EFuelFlow::Menu)
		{
			if (WasInputKeyJustPressed(EKeys::T) || F.bY) GM->MenuAuxKey(0);
			if (WasInputKeyJustPressed(EKeys::P)) GM->MenuAuxKey(1);
			if (WasInputKeyJustPressed(EKeys::Tab)) GM->MenuAuxKey(2);
			if (WasInputKeyJustPressed(EKeys::R)) GM->MenuAuxKey(3);
		}
		// ── 有任意菜单输入时派发给 GameMode 菜单状态机 ──
		if (DX != 0 || DY != 0 || bConfirm || bBack) GM->MenuInput(DX, DY, bConfirm, bBack);
		return;
	}

	// ----- Driving: push analog channels to the vehicle, then dispatch action buttons -----
	if (GM->Player)
	{
		// ── 驾驶上下文（赛车/自由驾驶/倒计时）：把模拟量（油门/刹车/转向/漂移/氮气）推给车辆；其他流程全部清零 ──
		const bool bDriveCtx = (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide || GM->Flow == EFuelFlow::Countdown);
		if (bDriveCtx) GM->Player->SetPadInput(F.Throttle, F.Brake, F.Steer, F.bDriftHeld, F.bBoostHeld);
		else GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
		// P23: right stick X looks around the car (chase camera orbits, hood camera turns its head).
		// ── P23：右摇杆 X 轴用于环视车辆（追尾相机绕车旋转、引擎盖相机转头），倒计时期间禁用 ──
		GM->Player->SetPadLook(bDriveCtx && GM->Flow != EFuelFlow::Countdown ? F.RightX : 0.f);
		// ── P84：L 键 / 手柄十字键上 切换车灯（P92-2：驾驶中只用手柄十字键“上”的首次按下边沿，不再用带连发的 bNavUp ——
		//    以前按住十字键上会每 0.10s 触发一次、左摇杆推过 ±0.55 也会被判成“上”，导致车灯反复自动开关、关不彻底）──
		if (bDriveCtx && (WasInputKeyJustPressed(EKeys::L) || F.bDpadUp))
		{
			GM->Player->ToggleHeadlights();
		}
	}

	// ── 比赛动作键：Esc/P/Start 切换暂停；C/Y/LB 切换相机；R/B 复位到赛道 ──
	if (GM->Flow == EFuelFlow::Racing)
	{
		if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::P) || F.bStart)
		{
			GM->TogglePause();
			UpdatePadFeedback(Dt);
			return;
		}
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
		if (WasInputKeyJustPressed(EKeys::R) || F.bB) GM->ResetPlayerToTrack();
	}
	// ── 自由驾驶动作键：Esc/Start 返回主菜单；C/Y/LB 切相机；R/B 复位；V/Back/RB 切天气；T/X 启动 90 秒冲刺 ──
	else if (GM->Flow == EFuelFlow::FreeRide)
	{
		if (WasInputKeyJustPressed(EKeys::Escape) || F.bStart)
		{
			// P71-2：自由驾驶 ESC/Start 回主菜单——先销毁场景再回菜单 ──
			GM->ExitEventToMenu(EFuelPage::Root);
			UpdatePadFeedback(Dt);
			return;
		}
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
		if (WasInputKeyJustPressed(EKeys::R) || F.bB) GM->ResetPlayerToTrack();
		if (WasInputKeyJustPressed(EKeys::V) || F.bBack || F.bRB) GM->CycleFreeRideWeather();
		if (WasInputKeyJustPressed(EKeys::T) || F.bX) GM->StartFreeRideSprint();
	}
	// ── 倒计时期间仅允许切换相机 ──
	else if (GM->Flow == EFuelFlow::Countdown)
	{
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
	}

	UpdatePadFeedback(Dt);
}

// ----------------------------------------------------------------------------
// 函数：UpdatePadFeedback —— 手柄震动合成（详见文件头）：行驶基础震动（路面/打滑/氮气）、落地、撞击、检查点四类脉冲，衰减并以 14/s 平滑
//   过渡后乘存档 RumbleIntensity 输出到手柄低频/高频马达。
// ----------------------------------------------------------------------------
void AFuelPlayerController::UpdatePadFeedback(float Dt)
{
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	AFuelVehicle* Pl = GM ? GM->Player : nullptr;
	// ── 仅在赛车/自由驾驶中产生行驶反馈；其他时段清零历史状态（滞空、前进速度、检查点闪光）──
	const bool bDriving = Pl && (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide);

	float TargetLow = 0.f, TargetHigh = 0.f;
	if (bDriving)
	{
		const float Spd = FMath::Clamp(FMath::Abs(Pl->GetForwardSpeed()) / 45.f, 0.f, 1.f);
		// Surface vibration: light on hard-pack, heavy when off the racing line or sliding.
		// ── 路面基础低频震动：随速度平方增加；离开赛道再加；打滑程度>0.35 进一步加 ──
		TargetLow = 0.08f + 0.20f * Spd * Spd;
		if (!Pl->bOnTrack) TargetLow = FMath::Max(TargetLow, 0.16f + 0.42f * Spd);
		if (Pl->SlipAmount > 0.35f) TargetLow = FMath::Max(TargetLow, 0.24f + 0.26f * FMath::Min(1.f, Pl->SlipAmount));
		// Nitro buzz on the high-frequency motor, faint rumble at speed otherwise.
		// ── 高频马达：氮气加速时强震 0.58，否则随速度轻微震动 ──
		TargetHigh = Pl->IsBoostingNow() ? 0.58f : 0.07f * Spd;

		// Landing thump
		// ── 落地重击：上一帧滞空 >0.22s 且本帧刚落地，按滞空时长给低频脉冲（0.35..1）──
		if (PrevAirTime > 0.22f && Pl->AirTime < 0.02f)
		{
			RumbleImpulseLow = FMath::Max(RumbleImpulseLow, FMath::Clamp(PrevAirTime / 1.1f, 0.35f, 1.f));
		}
		// Impact: a hard hit scrubs forward speed within a single frame
		const float CurFwd = Pl->GetForwardSpeed();
		// ── 撞击：单帧前进速度下降 >4.5 m/s 判定为硬碰撞，按幅度给低频脉冲并按比例增加车身损伤 ──
		const float Drop = PrevFwdSpeed - CurFwd;
		if (Drop > 4.5f)
		{
			RumbleImpulseLow = FMath::Max(RumbleImpulseLow, FMath::Clamp(Drop / 13.f, 0.25f, 1.f));
			// P1: hard impacts add body damage (penalises engine output, drawn on the HUD).
			Pl->AddDamage(FMath::Clamp((Drop - 4.5f) / 34.f, 0.004f, 0.10f));
		}
		// Checkpoint confirmation
		// ── 检查点通过（闪光值跳升 >0.2）：高频确认脉冲 0.68 ──
		if (Pl->CheckpointFlash > LastCheckpointFlash + 0.2f)
		{
			RumbleImpulseHigh = FMath::Max(RumbleImpulseHigh, 0.68f);
		}
		PrevAirTime = Pl->AirTime;
		PrevFwdSpeed = CurFwd;
		LastCheckpointFlash = Pl->CheckpointFlash;
	}
	else
	{
		PrevAirTime = 0.f;
		PrevFwdSpeed = 0.f;
		LastCheckpointFlash = 0.f;
	}

	// ── 脉冲衰减（低频 3.4/s、高频 3.8/s），与基础目标取最大后用 14/s 速率平滑插值，乘存档震动强度后输出 ──
	RumbleImpulseLow = FMath::Max(0.f, RumbleImpulseLow - Dt * 3.4f);
	RumbleImpulseHigh = FMath::Max(0.f, RumbleImpulseHigh - Dt * 3.8f);
	const float L = FMath::Clamp(FMath::Max(TargetLow, RumbleImpulseLow), 0.f, 1.f);
	const float H = FMath::Clamp(FMath::Max(TargetHigh, RumbleImpulseHigh), 0.f, 1.f);
	const float A = FMath::Clamp(Dt * 14.f, 0.f, 1.f);
	RumbleLow = FMath::Lerp(RumbleLow, L, A);
	RumbleHigh = FMath::Lerp(RumbleHigh, H, A);
	const float RInt = (GM && GM->Save) ? FMath::Clamp(GM->Save->RumbleIntensity, 0.f, 1.f) : 1.f;
	// ── 把最终低频/高频强度写入手柄马达 ──
	Pad.SetRumble(RumbleLow * RInt, RumbleHigh * RInt);
}
