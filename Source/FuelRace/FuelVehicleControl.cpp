// ============================================================================
// 文件：FuelVehicleControl.cpp
// 所属模块：载具控制（外部推挤/接触分离、状态复位、车辆落位与回赛道、控制开关/冻结/展厅模式、镜头/氮气/脚本输入开关、
//           QA 统计清零、方向向量辅助、玩家输入采集 ReadPlayerInput、AI/自动驾驶输入 UpdateAIInput）
// 文件职责：
//   - ApplyExternalPush(DirXY, SpeedMps, YawKick)：给车体外加一次水平推挤（沙暴/龙卷风/爆炸等），叠加水平速度与 8% 的上抛
//     速度、叠加偏航角速度，并按推挤强度（0.15..0.35s）设置镜头抖动。
//   - ApplyContactSeparate(OffsetM)：车辆间接触分离，只平移水平位置。
//   - ResetVehicleState()：清空全部动力学/输入/换挡/视角/计时/腾空/落地/仪表/QA 状态，bHasCamState 置 false 让镜头瞬切；
//     氮气按规格容量×(1+0.12×氮气升级) 回满；四轮悬挂回到规格自由长、接地/载荷/滤波复位。
//   - PlaceOnGround(Xcm, Ycm, ForwardXY, bSnapCamNow)：按航向重建姿态，把车放到地形高度 + 有效自由长 + 轮半径 + 4cm 处，
//     清零速度/计时与四轮悬挂，ResetQaStats，强制 Teleport 同步 Actor 与车轮外观；bSnapCamNow 时镜头不做插值。
//   - PlaceAtWorld(GroundPosCm, ForwardXY, bSnapCamNow)：PlaceOnGround 的厘米向量封装。
//   - RecoverToTrack(bBehind)：在最近赛道采样点基础上后退 3 个点（bBehind）或前进 2 个点重新落位；开放拉力路线用夹紧（不
//     绕回发车区），闭环路线取模；清空滞空时间并让镜头瞬切。
//   - SetControlsEnabled：禁用时清空输入并置手刹/取消氮气（例如过场/未发车）。
//   - SetAIControlled / SetFrozen / SetShowroomMode / CycleCamera / SetTargetControl / OnBoostPickup / SetScriptedInput /
//     SetPadLook / SetPadInput：简单状态设置（详见各函数注释）。
//   - ResetQaStats()：清零俯仰峰值/均值/时间/角速度、滞空峰值、静态碰撞/撞飞/碾压计数、最大撞击速度、最高速度、最大穿地量。
//   - GetForward2D/GetRight2D：取当前姿态的水平前向/右向单位向量（退化时回退世界轴）。
//   - GetWheelContactWorld/GetWheelWorldLocation：返回某轮接地点/车轮组件世界位置（越界回退车身位置）。
//   - ReadPlayerInput(Dt)：取玩家控制器；控制禁用或冻结时清输入并拉手刹；脚本化驱动（QA AutoMode）直接用脚本油门/刹车/转向/
//     手刹/氮气；否则读键盘 W/↑ 油门、S/↓ 刹车、D/→ 与 A/← 转向、空格手刹、左/右 Shift 氮气，并与手柄模拟量取“更大者”
//     （油门/刹车取 Max，转向在手柄有值时用手柄值）；手刹/氮气键盘与手柄为或关系。
//   - UpdateAIInput(Dt)：AI 与 QA 自动驾驶共用的循迹驾驶：
//     * 禁用/冻结/已完赛则全零输入；
//     * 最近采样点 + 前视步数（4..8 步，随速度增加）；QA 演示车手（bAutoPilot 且非 AI）对开放路线改用“距离瞄准”
//       1.2 秒行程、40..75m、至少 2 个采样（P25 修复切内弯撞岩石）；
//     * 朝向瞄准点求航向误差 Delta → 转向 = Delta/0.55 夹 ±1；
//     * P23 弯道限速：由前视弦估计曲率 κ≈2|Δ|/距离，横向预算 6.8 m/s²（演示车手 5.2），VCorner=√(预算/κ) 夹 10..92 m/s，
//       再按约 8m/s² 允许在半个前视距离内减速得到 VAllowed；
//     * P25b 演示车手开放路线：额外扫描前方 450m 采样线逐点曲率算最快弯速，v=√(v弯²+2×6.5×距离) 收紧 VAllowed（真正
//       的刹车点，300→120km/h 需约 300m）；
//     * 油门 = (VAllowed-速度)/6+0.55 夹 0..1，演示车手入弯提前收油（×0.72）但低速(<11m/s)保底 0.95 防熄火；按技能
//       ×(0.90..1.0)；速度超 VAllowed+1 时按超出量给 0.25..1 刹车；AI 不用手刹；氮气条件：航向误差<0.12rad、速度 14..85%
//       VAllowed、氮气量>16，且按时间+UniqueID 错相的 0.55 占空比脉冲（避免所有 AI 同时喷氮气）。
// ============================================================================

#include "FuelVehicle.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelLoc.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Logging/LogMacros.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "FuelVehicleInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ApplyExternalPush
// 作用：对车辆施加一次性外部水平推挤（碰撞冲击/风阵等）：方向归一化后水平速度 += Dir×SpeedMps，偏航角速度 += YawKick，
//   并按 |SpeedMps|/9（夹 0.15..0.35s）设镜头抖动。P80：移除旧版 |SpeedMps|×8% 的垂直上抛——碰撞不应让车弹起，
//   水平推力物理上也不应有固定比例的 Z 分量（腾空完全交给地形与悬挂决定）。
// ----------------------------------------------------------------------------
void AFuelVehicle::ApplyExternalPush(const FVector& DirXY, float SpeedMps, float YawKick)
{
	FVector D(DirXY.X, DirXY.Y, 0.f);
	if (!D.Normalize()) return;
	VelM += D * SpeedMps;
	OmegaW.Z += YawKick;
	CameraShakeTime = FMath::Max(CameraShakeTime, FMath::Clamp(FMath::Abs(SpeedMps) / 9.f, 0.15f, 0.35f));
}

// 函数：ApplyContactSeparate —— 车与车/障碍接触后的位置分离：只把水平偏移加到 PosM（不改速度）──
void AFuelVehicle::ApplyContactSeparate(const FVector& OffsetM)
{
	PosM.X += OffsetM.X;
	PosM.Y += OffsetM.Y;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ResetVehicleState
// 作用：复位整车动力学与逻辑状态：清零速度/角速度/全部输入与平滑量、手刹/氮气、换挡状态（1 档、无冷却）、视角偏航与右摇杆、
//   翻车/卡死/逆行/腾空/原地计时、滞空与落地、接地数、仪表速度/转速/侧滑、镜头状态标记；氮气回满；四轮悬挂回到规格自由长
//   并清空旋转/接地/载荷/地形滤波状态。
// ----------------------------------------------------------------------------
void AFuelVehicle::ResetVehicleState()
{
	VelM = FVector::ZeroVector;
	OmegaW = FVector::ZeroVector;
	InThrottle = InBrake = InSteer = 0.f;
	SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
	bInHandbrake = false;
	bInBoost = false;
	bBoosting = false;
	Gear = 1; GearRatio = 0.f; GearShiftT = 0.f; GearShiftDir = 0.f;
	CamLookYawDeg = 0.f; PadLookX = 0.f;
	FlipTimer = StuckTimer = WrongWayTimer = AirborneTimer = IdleTime = 0.f;
	AIObsScanT = 0.f; AIObsTargetOffM = AIObsOffsetM = AIObsBrake = 0.f; AIObsMinClearM = 99.f; AIObsNearestM = 1e9f;
	AIObsSteerSide = 0.f; AIObsLogT = 0.f; AIReverseT = AIReverseCooldown = AIReverseSteer = 0.f;
	AirTime = 0.f;
	LastLanding = 0.f;
	LandingTractionT = 0.f;
	LandingStrength = 1.f;
	AirImpactSpeedMps = 0.f;
	AirHoldThrottle = AirHoldBrake = AirHoldSteer = 0.f;
	NumGrounded = 0;
	SpeedKmh = ForwardSpeed = EngineRPM = 0.f;
	SlipAmount = 0.f;
	bHasCamState = false;
	const FVehicleSpec& Spec = GetSpec();
	MaxBoost = Spec.BoostCapacity * (1.f + 0.12f * UpgNitro);
	BoostMeter = MaxBoost;
	bBoostLockedEmpty = false;
	// ── 四轮状态复位：悬挂=自由长、车轮转角=0、未接地、载荷=0、地面滤波失效、P50 轮胎柔性滤波与轮滑清零 ──
	for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = Spec.RestLength; WheelSpin[I] = 0.f; bWheelContact[I] = false; WheelLoad[I] = 0.f; bWheelGroundValid[I] = false; WheelGroundFiltered[I] = 0.f; bWheelTireValid[I] = false; WheelTireZ[I] = 0.f; WheelTireV[I] = 0.f; WheelSlip[I] = 0.f; }
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::PlaceOnGround
// 作用：把车辆按给定水平朝向摆放到地形上：由 ForwardXY 求偏航角重建四元数；质心高度 = 地形高度 + 有效自由长 + 轮半径
//   + 4cm 余量（落地时正好轻微离地，避免初始穿地）；清零速度/角速度/翻车/卡死/逆行/腾空计时与四轮悬挂；清零 QA 统计；
//   强制 Teleport 同步 Actor 位置与四轮外观；bSnapCamNow 时置 bHasCamState=false 让镜头下一帧瞬切。
// ----------------------------------------------------------------------------
void AFuelVehicle::PlaceOnGround(float Xcm, float Ycm, const FVector& ForwardXY, bool bSnapCamNow)
{
	const FVehicleSpec& Spec = GetSpec();
	FVector F2D(ForwardXY.X, ForwardXY.Y, 0.f);
	if (!F2D.Normalize()) F2D = FVector::ForwardVector;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(F2D.Y, F2D.X));
	// ── P98c 坡面落位：按四轮触地点地面高度拟合坡面法线并让车身贴合坡面（不再是竖直摆在中心高度）──
	//   旧版只取中心点 HeightCm、车身保持水平：冻结状态（QA 网格跳转/AutoDemoCell/展厅以外停机展示）在斜坡上
	//   车尾或车头会被坡面直接切掉（QA_p98cell2 Cell_AJ23 即此情况）；正常行驶虽会由 P95 物理收敛，但瞬态仍先穿地。
	//   这里用前/后轴 × 左右轮距 4 点高度求坡面法线，旋转整车并沿法线抬高 (EffRestLength + WheelRadius)。
	FQuat NewRot = FRotator(0.f, Yaw, 0.f).Quaternion();
	float GZ = 0.f;
	float Nz = 1.f;
	float GroundMargin = 0.04f;
	if (bShowroomGroundOverride)
	{
		GZ = ShowroomGroundZCm * 0.01f;
	}
	else
	{
		const FVector R2D(-F2D.Y, F2D.X, 0.f);
		const float Fx = Spec.FrontAxle;
		const float Rx = Spec.RearAxle;
		const float Th = Spec.TrackHalf;
		auto HAt = [&](float AlongF, float AlongR) -> float
		{
			const float WX = Xcm + (F2D.X * AlongF + R2D.X * AlongR) * 100.f;
			const float WY = Ycm + (F2D.Y * AlongF + R2D.Y * AlongR) * 100.f;
			return FFuelTerrain::HeightCm(WX, WY) * 0.01f;
		};
		const float HFL = HAt(Fx, -Th);
		const float HFR = HAt(Fx, Th);
		const float HRL = HAt(Rx, -Th);
		const float HRR = HAt(Rx, Th);
		GZ = (HFL + HFR + HRL + HRR) * 0.25f;
		const float Wb = FMath::Max(Fx - Rx, 0.5f);
		const float Tr = FMath::Max(2.f * Th, 0.5f);
		float dF = ((HFL + HFR) - (HRL + HRR)) / (2.f * Wb);
		float dR = ((HFR + HRR) - (HFL + HRL)) / (2.f * Tr);
		const float MaxGrad = 0.85f; // ≈40°：超过则只按 40° 倾斜，避免崖壁/坏点把车掀翻
		const float GradLen = FMath::Sqrt(dF * dF + dR * dR);
		if (GradLen > MaxGrad) { const float S = MaxGrad / GradLen; dF *= S; dR *= S; }
		const FVector Grad = F2D * dF + R2D * dR;
		FVector Nrm(-Grad.X, -Grad.Y, 1.f);
		Nrm.Normalize();
		FVector FOnPlane = F2D - Nrm * FVector::DotProduct(F2D, Nrm);
		if (FOnPlane.Normalize()) NewRot = FRotationMatrix::MakeFromXZ(FOnPlane, Nrm).ToQuat();
		Nz = FMath::Clamp(Nrm.Z, 0.55f, 1.f);
		GroundMargin = 0.03f;
	}
	RotQ = NewRot;
	// ── 质心落点：坡面平均地面高度 + 沿车身 up 的自由长（竖直分量 ×Nz）+ 轮半径坡面校正 R/Nz + 余量（输入 cm，内部米）──
	PosM = FVector(Xcm * 0.01f, Ycm * 0.01f, GZ + EffRestLength() * Nz + Spec.WheelRadius / Nz + GroundMargin);
	VelM = FVector::ZeroVector;
	OmegaW = FVector::ZeroVector;
	FlipTimer = 0.f;
	StuckTimer = 0.f;
	AIObsScanT = 0.f; AIObsTargetOffM = AIObsOffsetM = AIObsBrake = 0.f; AIObsMinClearM = 99.f; AIObsNearestM = 1e9f;
	AIObsSteerSide = 0.f; AIObsLogT = 0.f; AIReverseT = AIReverseCooldown = AIReverseSteer = 0.f;
	WrongWayTimer = 0.f;
	AirborneTimer = 0.f;
	AirHoldThrottle = AirHoldBrake = AirHoldSteer = 0.f;
	for (int32 I = 0; I < 4; ++I) { WheelSusp[I] = EffRestLength(); bWheelContact[I] = false; bWheelGroundValid[I] = false; WheelGroundFiltered[I] = 0.f; bWheelTireValid[I] = false; WheelTireZ[I] = 0.f; WheelTireV[I] = 0.f; WheelSlip[I] = 0.f; }
	ResetQaStats();
	SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
	if (bSnapCamNow) bHasCamState = false;
}

// 函数：PlaceAtWorld —— 以厘米坐标向量调用 PlaceOnGround 的便捷重载 ──
void AFuelVehicle::PlaceAtWorld(const FVector& GroundPosCm, const FVector& ForwardXY, bool bSnapCamNow)
{
	PlaceOnGround(GroundPosCm.X, GroundPosCm.Y, ForwardXY, bSnapCamNow);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::QaLaunchAir
// 作用：P91 QA 专用——把已摆放在地面上的车垂直抬升 HeightM 并赋予初速度 InVelM（米/秒），清零角速度/腾空/落地窗口，
//   用于 vdyn 的空中姿态子测试（W 抬头 / D 右倾）；不改变任何正常驾驶逻辑。
// ----------------------------------------------------------------------------
void AFuelVehicle::QaLaunchAir(float HeightM, const FVector& InVelM)
{
	PosM.Z += HeightM;
	VelM = InVelM;
	OmegaW = FVector::ZeroVector;
	AirborneTimer = 0.f;
	AirTime = 0.f;
	AirImpactSpeedMps = 0.f;
	LandingTractionT = 0.f;
	for (int32 I = 0; I < 4; ++I)
	{
		WheelSusp[I] = EffRestLength();
		bWheelContact[I] = false;
		bWheelGroundValid[I] = false;
		bWheelTireValid[I] = false;
		WheelSlip[I] = 0.f;
	}
	SetActorLocationAndRotation(PosM * 100.f, RotQ, false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 I = 0; I < 4; ++I) UpdateWheelVisual(I);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::RecoverToTrack
// 作用：翻车/卡死/出界后自动归位：在最近赛道采样点基础上 bBehind 则后退 3 点、否则前进 2 点（避免回到原位立即再次翻），
//   取该点位置与切线方向调用 PlaceOnGround（瞬切镜头），并清空滞空时间。
// ----------------------------------------------------------------------------
void AFuelVehicle::RecoverToTrack(bool bBehind)
{
	const int32 Evt = FMath::Clamp(EventIdx, 0, FFuelEvents::Count() - 1);
	const FTrackData& T = FFuelTracks::Get(Evt);
	const int32 N = T.Samples.Num();
	if (N == 0) return;
	int32 Idx = FFuelTracks::NearestSampleIndex(Evt, FVector(PosM.X * 100.f, PosM.Y * 100.f, 0.f));
	// Open rally routes are a chain, not a loop: clamp instead of wrapping back to the start grid.
	// ── 开放拉力路线是链状不是环：夹紧到 [0,N-1]，不能绕回起点；闭环赛道取模 ──
	Idx = FFuelTracks::IsOpen(Evt) ? FMath::Clamp(Idx + (bBehind ? -3 : 2), 0, N - 1) : (Idx + (bBehind ? -3 : 2) + N) % N;
	const FVector& P = T.Samples[Idx];
	const FVector& Dir = T.SampleDirs[Idx];
	PlaceOnGround(P.X, P.Y, Dir, true);
	AirTime = 0.f;
	bHasCamState = false;
}

// 函数：SetControlsEnabled —— 开关玩家/脚本控制；禁用时清空油门/刹车/转向/氮气并拉手刹、取消氮气加速 ──
void AFuelVehicle::SetControlsEnabled(bool bEnabled)
{
	bControlsEnabled = bEnabled;
	if (!bEnabled)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = true;
		bBoosting = false;
	}
}

// 函数：SetAIControlled —— 设置是否由 AI 驾驶（影响 UpdateAIInput 选择与物理里的 AI 限速/动力修正）──
void AFuelVehicle::SetAIControlled(bool bAI)
{
	bAIControlled = bAI;
}

// ----------------------------------------------------------------------------
// 函数：SetFrozen（P23 修复“打开菜单车速归零”）
// 作用：冻结（暂停菜单/过场/静置截图）只停止模拟（Tick 跳过 SimulateStep）并清空输入与平滑量，默认保留动量；仅当调用方
//   显式传 bZeroVelocity=true 时才清空线速度/角速度。状态未变且未要求清速度时直接返回。
// ----------------------------------------------------------------------------
void AFuelVehicle::SetFrozen(bool bInFrozen, bool bZeroVelocity)
{
	if (bInFrozen == bFrozen && !bZeroVelocity) return;
	bFrozen = bInFrozen;
	if (bFrozen)
	{
		// P23: freezing (pause menu / cutscene / parked capture) only halts the simulation (Tick skips SimulateStep).
		// It must NOT wipe the momentum: the pause menu used to open through here and zero VelM, so every resume
		// restarted from a standstill.  Only callers that explicitly ask (bZeroVelocity) clear the velocity.
		InThrottle = InBrake = InSteer = 0.f;
		bInBoost = false;
		bInHandbrake = false;
		bBoosting = false;
		SteerSmoothed = ThrottleSmoothed = BrakeSmoothed = 0.f;
		// ── 只有显式要求清零速度时才清 VelM/OmegaW（暂停菜单走这里时不再经过）──
		if (bZeroVelocity)
		{
			VelM = FVector::ZeroVector;
			OmegaW = FVector::ZeroVector;
		}
	}
}

// 函数：SetShowroomGroundZ（P84-12）—— 设置室内车房地面高度覆盖（cm）；<= -1e8 关闭覆盖 ──
void AFuelVehicle::SetShowroomGroundZ(float InGroundZCm)
{
	bShowroomGroundOverride = InGroundZCm > -1e8f;
	ShowroomGroundZCm = bShowroomGroundOverride ? InGroundZCm : 0.f;
}

// ----------------------------------------------------------------------------
// 函数：SetPadLook —— 写入手柄右摇杆水平视角轴（-1..1），Tick 中平滑成 CamLookYawDeg ──
void AFuelVehicle::SetPadLook(float InPadLookX)
{
	PadLookX = FMath::Clamp(InPadLookX, -1.f, 1.f);
}

// ----------------------------------------------------------------------------
// 函数：SetShowroomMode
// 作用：切换展厅（车库）展示模式：记录 bShowroom/bGarageOrbit 并冻结车辆；进入展厅时重置展示计时、清零速度与角速度、
//   清输入、取消氮气、bHasCamState=false 让镜头立即对齐，四轮悬挂取有效自由长（静态车身姿态）。
// ----------------------------------------------------------------------------
void AFuelVehicle::SetShowroomMode(bool bInShowroom, bool bInGarageOrbit)
{
	bShowroom = bInShowroom;
	bGarageOrbit = bInGarageOrbit;
	bFrozen = bInShowroom;
	if (bInShowroom)
	{
		ShowroomTime = 0.f;
		VelM = FVector::ZeroVector;
		OmegaW = FVector::ZeroVector;
		bHasCamState = false;
		bBoosting = false;
		InThrottle = InBrake = InSteer = 0.f;
		const FVehicleSpec& Spec = GetSpec();
		for (int32 I = 0; I < 4; ++I) WheelSusp[I] = EffRestLength();
	}
	// P85：展厅/行驶切换后立刻按对应姿态刷新车身视觉高度（展厅回到建模原始轮拱对齐，行驶补偿静态压缩）
	UpdateBodyHeight();
}

// 函数：CycleCamera —— 在 3 种镜头模式间循环（0 追尾 / 1 引擎盖 / 2 远景），并置 bHasCamState=false 让镜头瞬切 ──
void AFuelVehicle::CycleCamera()
{
	const int32 PrevMode = CameraMode;
	CameraMode = (CameraMode + 1) % 3;
	// P91：仅从引擎盖(2)切回追尾或首次需要重置镜头状态；近/远追尾(0↔1)之间保留偏航/高度锚点，
	// 由距离/高度/FOV 的临界阻尼过渡平滑切换，不再瞬跳。
	if (CameraMode == 2 || PrevMode == 2)
	{
		bHasCamState = false;
		bSnapCamera = PrevMode == 2;
	}
	else
	{
		// 0↔1：保留缓动状态，由临界阻尼平滑过渡距离/高度/FOV
		bSnapCamera = false;
	}
}

// 函数：SetTargetControl —— 记录当前检查点目标的赛道控制点索引（HUD 导航与逆行检测使用）──
void AFuelVehicle::SetTargetControl(int32 InControlIdx)
{
	TargetControlIdx = InControlIdx;
}

// 函数：OnBoostPickup —— 拾取氮气补给：BoostMeter += Amount 并夹在 [0, MaxBoost] ──
void AFuelVehicle::OnBoostPickup(float Amount)
{
	BoostMeter = FMath::Clamp(BoostMeter + Amount, 0.f, MaxBoost);
	// 补给后若已达到解锁阈值（10% MaxBoost），立即解除用空锁定；物理 tick 也会兜底检查一次
	if (bBoostLockedEmpty && BoostMeter >= 0.10f * MaxBoost - 1e-3f) bBoostLockedEmpty = false;
}

// 函数：SetScriptedInput —— QA 脚本驾驶（AutoMode 6/7 等）：置 bScriptedDrive 并保存脚本油门/刹车/转向/手刹/氮气（各自夹紧）──
void AFuelVehicle::SetScriptedInput(float InTh, float InBr, float InSt, bool bInHb, bool bInBst)
{
	bScriptedDrive = true;
	ScriptTh = FMath::Clamp(InTh, 0.f, 1.f);
	ScriptBr = FMath::Clamp(InBr, 0.f, 1.f);
	ScriptSt = FMath::Clamp(InSt, -1.f, 1.f);
	bScriptHb = bInHb;
	bScriptBst = bInBst;
}

// 函数：ResetQaStats —— 清零所有 QA 遥测统计：俯仰峰值/累计/时长/角速度峰值、滞空峰值、静态碰撞/撞飞/碾压次数、最大撞击速度、最高速度、最大车体穿地量 ──
void AFuelVehicle::ResetQaStats()
{
	QaPitchPeakDeg = 0.f;
	QaPitchSumDeg = 0.f;
	QaPitchTime = 0.f;
	QaPitchRatePeak = 0.f;
	QaAirTimePeak = 0.f;
	QaStaticHits = 0;
	QaKnockHits = 0;
	QaCrushHits = 0;
	QaMaxImpactMps = 0.f;
	QaTopSpeedMps = 0.f;
	QaMaxBodyPenCm = 0.f;
	// ── P58 弹飞诊断遥测清零 ──
	QaMaxUpAccelG = 0.f;
	QaMaxVelZMps = 0.f;
	QaProbeMaxPenCm = 0.f;
	QaProbeMaxForceG = 0.f;
	QaProbeSteps = 0;
}

// 函数：GetForward2D —— 返回车身前向在水平面的投影单位向量（长度退化时回退世界 X 轴）──
FVector AFuelVehicle::GetForward2D() const
{
	FVector F = RotQ.GetForwardVector();
	F.Z = 0.f;
	return F.Normalize() ? F : FVector::ForwardVector;
}

// 函数：GetRight2D —— 返回车身右向在水平面的投影单位向量（长度退化时回退世界 Y 轴）──
FVector AFuelVehicle::GetRight2D() const
{
	FVector R = RotQ.GetRightVector();
	R.Z = 0.f;
	return R.Normalize() ? R : FVector::RightVector;
}

// 函数：GetWheelContactWorld —— 返回某车轮接地点世界坐标（cm）；索引越界返回车身质心位置 ──
FVector AFuelVehicle::GetWheelContactWorld(int32 Index) const
{
	return (Index >= 0 && Index < 4) ? WheelContactWorld[Index] : PosM * 100.f;
}

// 函数：GetWheelWorldLocation —— 返回某车轮网格组件当前世界位置（cm，已含悬挂压缩）；无效时回退质心位置 ──
FVector AFuelVehicle::GetWheelWorldLocation(int32 Index) const
{
	if (WheelMeshes.IsValidIndex(Index) && WheelMeshes[Index]) return WheelMeshes[Index]->GetComponentLocation();
	return PosM * 100.f;
}

// ----------------------------------------------------------------------------
// 函数：SetPadInput
// 作用：保存手柄模拟输入（由 PlayerController/Gamepad 每帧写入）：油门/刹车夹 0..1、转向夹 -1..1、手刹/氮气布尔。
// ----------------------------------------------------------------------------
void AFuelVehicle::SetPadInput(float InPadThrottle, float InPadBrake, float InPadSteer, bool bInPadHandbrake, bool bInPadBoost)
{
	PadThrottle = FMath::Clamp(InPadThrottle, 0.f, 1.f);
	PadBrake = FMath::Clamp(InPadBrake, 0.f, 1.f);
	PadSteer = FMath::Clamp(InPadSteer, -1.f, 1.f);
	bPadHandbrake = bInPadHandbrake;
	bPadBoost = bInPadBoost;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ReadPlayerInput
// 作用：采集玩家输入（详见文件头说明）：无控制器/控制禁用/冻结→清输入并拉手刹；脚本驱动→用 Script*；否则合并键盘
//   （W/↑油门、S/↓刹车、D/→-A/←转向、空格手刹、Shift 氮气）与手柄 SetPadInput 的模拟量。
// ----------------------------------------------------------------------------
void AFuelVehicle::ReadPlayerInput(float Dt)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !bControlsEnabled || bFrozen)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = true;
		return;
	}
	// ── QA 脚本驾驶（AutoMode 6/7）：忽略真实输入设备，使用确定性脚本输入，保证实拍可复现 ──
	if (bScriptedDrive)
	{
		// QA scripted drive (AutoMode 6 / 7): deterministic throttle / brake / steer regardless of input devices.
		InThrottle = ScriptTh; InBrake = ScriptBr; InSteer = ScriptSt; bInHandbrake = bScriptHb; bInBoost = bScriptBst;
		return;
	}
	auto Down = [PC](const FKey& Key) { return PC->IsInputKeyDown(Key); };
	// ── 键盘数字量输入（1 或 0）；下面与手柄模拟量取较大者：键盘负责油门/刹车/转向，手刹与氮气按或合并 ──
	const float KeyThrottle = (Down(EKeys::W) || Down(EKeys::Up)) ? 1.f : 0.f;
	const float KeyBrake = (Down(EKeys::S) || Down(EKeys::Down)) ? 1.f : 0.f;
	const float KeySteer = ((Down(EKeys::D) || Down(EKeys::Right)) ? 1.f : 0.f) - ((Down(EKeys::A) || Down(EKeys::Left)) ? 1.f : 0.f);
	// Keyboard is digital, the pad is analog: take whichever source is asking for more.
	InThrottle = FMath::Clamp(FMath::Max(KeyThrottle, PadThrottle), 0.f, 1.f);
	InBrake = FMath::Clamp(FMath::Max(KeyBrake, PadBrake), 0.f, 1.f);
	// ── 转向：手柄有值（绝对值>0.001）时用手柄模拟量，否则用键盘 -1/0/+1 ──
	InSteer = FMath::Abs(PadSteer) > 0.001f ? PadSteer : KeySteer;
	bInHandbrake = Down(EKeys::SpaceBar) || bPadHandbrake;
	bInBoost = Down(EKeys::LeftShift) || Down(EKeys::RightShift) || bPadBoost;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateAIInput
// 作用：AI 对手与 QA 自动驾驶的循迹控制器（详见文件头“UpdateAIInput”要点）：计算前视瞄准点 → 航向误差 → 转向输入；
//   由曲率估算弯道极限速度并前瞻收紧 → 决定油门/刹车；演示车手提前收油；最终给出 bInBoost（带错相占空比）。
// 参数：Dt —— 帧时长（当前实现未直接使用，保留接口一致性）
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateAIInput(float Dt)
{
	// ── 控制禁用/冻结/已完赛：全部输入置零（不用手刹，防止已完赛车辆被锁死）──
	if (!bControlsEnabled || bFrozen || bRaceFinished)
	{
		InThrottle = 0.f; InBrake = 0.f; InSteer = 0.f; bInBoost = false; bInHandbrake = false;
		AIObsOffsetM = 0.f; AIObsTargetOffM = 0.f; AIObsBrake = 0.f; AIReverseT = 0.f;
		return;
	}
	const FTrackData& T = FFuelTracks::Get(EventIdx);
	const int32 N = T.Samples.Num();
	if (N == 0) return;
	const int32 Idx = FFuelTracks::NearestSampleIndex(EventIdx, FVector(PosM.X * 100.f, PosM.Y * 100.f, 0.f));
	const float Speed = VelM.Size();
	// ── 前视采样步数：基础 4 步，速度每增 16m/s 多 1 步（最多 8 步）；取最近采样点索引 ──
	int32 Look = 4 + FMath::Clamp(FMath::FloorToInt(Speed / 16.f), 0, 4);
	if (bAutoPilot && !bAIControlled && FFuelTracks::IsOpen(EventIdx))
	{
		// P25: the QA / demo pilot aims by DISTANCE (1.2 s of travel, 40-75 m, at least 2 samples) instead of a
		// fixed sample count.  On the SS1 sample spacing (17-31 m) a 4-8 sample step is 70-250 m of look-ahead:
		// the pilot cut the inside of the SS1 bends by 10-15 m past the ribbon edge and, once the P25 scale-up
		// made the boulders 2-3 m tall, slammed into solid rocks at 200+ km/h.  The AI grid keeps its P23
		// look-ahead untouched.  (0.8 s / 20 m was tried: Look = 1 sample at 30 km/h made the steering weave.)
		// ── P25 QA 演示车手：前视改为按距离——1.2 秒行程、夹在 40..75m、至少 2 个采样；避免在 SS1 稀疏采样上切内弯 10-15m 撞巨石（AI 对手保留 P23 步数前视）──
		const float LookM = FMath::Clamp(Speed * 1.20f, 40.f, 75.f);
		float Acc = 0.f;
		int32 S = 0;
		while (S < 8 && Idx + S + 1 < N)
		{
			Acc += T.SampleDistances[Idx + S + 1] - T.SampleDistances[Idx + S];
			++S;
			if (Acc >= LookM) break;
		}
		Look = FMath::Clamp(S, 2, 8);
	}
	// ── 瞄准点（开放路线夹紧、闭环取模）；领先车辆自动绕行时会在该点基础上叠加横向避让偏移 ──
	const FVector AimBase = FFuelTracks::IsOpen(EventIdx) ? T.Samples[FMath::Clamp(Idx + Look, 0, N - 1)] : T.Samples[(Idx + Look) % N];
	FVector Aim = AimBase;
	const FVector Fwd = GetForward2D();
	FVector To(Aim.X * 0.01f - PosM.X, Aim.Y * 0.01f - PosM.Y, 0.f);
	float Dist = To.Size();
	FVector ToN = Dist > 0.01f ? To / Dist : Fwd;

	// ================================================================================================
	// P97 自主避障（AI 对手 + QA/演示自动驾驶共用）：前方通道扫描 → 左右候选偏移选最安全车道 → 横向叠加到瞄准点；
	// 若找不到能完全让开的通道则按正前方障碍距离刹车减速；低速卡死时先倒车摆动脱困（不用手刹）。
	// ================================================================================================
	const bool bUseAvoid = bAIControlled || bAutoPilot;
	if (bUseAvoid)
	{
		AIReverseCooldown = FMath::Max(0.f, AIReverseCooldown - Dt);
		AIObsLogT = FMath::Max(0.f, AIObsLogT - Dt);
		// ── 卡死先倒车脱困：低速踩油门/刹车 ≥0.9s 且未到自动回赛道阈值 → 倒车 1.15s（方向盘反打摆车头），冷却 2.6s ──
		if (AIReverseT <= 0.f && bAIControlled && StuckTimer > 0.9f && StuckTimer < 2.9f && AIReverseCooldown <= 0.f)
		{
			AIReverseT = 1.15f;
			AIReverseCooldown = 2.6f;
			const float Side = FMath::Abs(AIObsSteerSide) > 0.1f ? AIObsSteerSide : ((GetUniqueID() & 1) ? 1.f : -1.f);
			AIReverseSteer = -Side * 0.85f;
			UE_LOG(LogTemp, Log, TEXT("[FR-AI] unstick-reverse %s pos=(%.0f,%.0f) stuck=%.2f side=%.0f"), *DriverName, PosM.X * 100.f, PosM.Y * 100.f, StuckTimer, Side);
		}
		if (AIReverseT > 0.f)
		{
			AIReverseT = FMath::Max(0.f, AIReverseT - Dt);
			InThrottle = 0.f; InBrake = 1.f; InSteer = AIReverseSteer; bInBoost = false; bInHandbrake = false;
			AIObsOffsetM = 0.f; AIObsTargetOffM = 0.f; AIObsBrake = 0.f;
			return;
		}

		AIObsScanT -= Dt;
		if (AIObsScanT <= 0.f)
		{
			AIObsScanT = 0.08f; // 12.5Hz 障碍重扫，足够 200km/h 下每 2m 更新一次
			TArray<AFuelWorld::FFuelObstacleInfo> Obs;
			Obs.Reserve(96);
			AFuelWorld* W = nullptr;
			if (AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr) W = GM->World;
			const float PosXCm = PosM.X * 100.f, PosYCm = PosM.Y * 100.f, PosZCm = PosM.Z * 100.f;
			if (W) W->GatherNearbyObstacles(FVector(PosXCm, PosYCm, PosZCm), 11500.f, PosZCm - 150.f, PosZCm + 180.f, Obs);
			// 其它车辆（玩家 + AI 对手）也视为动态障碍（半径 1.65m），避免 AI 互撞/追尾
			for (TActorIterator<AFuelVehicle> It(GetWorld()); It; ++It)
			{
				AFuelVehicle* O = *It;
				if (!O || O == this || !O->IsActorTickEnabled() || O->IsHidden()) continue;
				const FVector OP = O->GetChassisWorldPosM() * 100.f;
				if (FMath::Abs(OP.Z - PosZCm) > 300.f) continue;
				const float DDX = OP.X - PosXCm, DDY = OP.Y - PosYCm;
				if (DDX * DDX + DDY * DDY > 11500.f * 11500.f) continue;
				AFuelWorld::FFuelObstacleInfo OI;
				OI.Center = FVector2D(OP.X, OP.Y);
				OI.bRound = true;
				OI.HalfX = OI.HalfY = 165.f;
				Obs.Add(OI);
			}

			const FVector ToN0 = Dist > 0.01f ? (To / Dist) : Fwd;
			const FVector RightN0(-ToN0.Y, ToN0.X, 0.f);
			const float LookM = FMath::Clamp(Dist, 12.f, 100.f);
			const float CarHalfW = FMath::Max(0.85f, GetSpec().TrackHalf + 0.20f);
			// 把障碍投影到 (s=沿瞄准方向, l=横向右正) 路径坐标系并求包围盒投影尺寸
			struct FObsF { float S0, L0, HL, HW; };
			TArray<FObsF> OF;
			OF.Reserve(Obs.Num());
			for (const AFuelWorld::FFuelObstacleInfo& O : Obs)
			{
				const float RX = ((float)O.Center.X - PosXCm) * 0.01f;
				const float RY = ((float)O.Center.Y - PosYCm) * 0.01f;
				const float S = RX * ToN0.X + RY * ToN0.Y;
				const float L = RX * RightN0.X + RY * RightN0.Y;
				float HW, HL;
				if (O.bRound)
				{
					HW = HL = FMath::Max(0.05f, O.HalfX * 0.01f);
				}
				else
				{
					const float Ux = FMath::Cos(O.YawRad), Uy = FMath::Sin(O.YawRad);
					const float Vx = -Uy, Vy = Ux;
					const float Hx = O.HalfX * 0.01f, Hy = O.HalfY * 0.01f;
					HW = FMath::Abs(RightN0.X * Ux + RightN0.Y * Uy) * Hx + FMath::Abs(RightN0.X * Vx + RightN0.Y * Vy) * Hy;
					HL = FMath::Abs(ToN0.X * Ux + ToN0.Y * Uy) * Hx + FMath::Abs(ToN0.X * Vx + ToN0.Y * Vy) * Hy;
				}
				if (S + HL < 0.5f || S - HL > LookM + 8.f) continue; // 已在车后或超出前瞻
				if (FMath::Abs(L) > HW + 12.f) continue;             // 远在通道之外
				OF.Add({ S, L, HL, HW });
			}

			// 候选横向偏移（0 优先：无阻挡时不乱晃）；逐一计算最小横向净空
			static const float Offsets[] = { 0.f, -0.9f, 0.9f, -1.8f, 1.8f, -2.8f, 2.8f, -3.8f, 3.8f, -4.8f, 4.8f, -5.8f, 5.8f };
			const float PrevOff = AIObsTargetOffM;
			float BestScore = -1e9f, BestOff = 0.f, BestMinClear = 99.f;
			float ClearZero = 99.f;
			for (int32 CI = 0; CI < UE_ARRAY_COUNT(Offsets); ++CI)
			{
				const float O = Offsets[CI];
				float MinClear = 99.f;
				for (const FObsF& F : OF)
				{
					const float SA = FMath::Clamp(F.S0 - F.HL, 0.f, LookM);
					const float SB = FMath::Clamp(F.S0 + F.HL, 0.f, LookM);
					const float SC = FMath::Clamp(F.S0, 0.f, LookM);
					auto LatAt = [&](float S) { return O * FMath::Clamp(S / FMath::Max(LookM, 8.f), 0.f, 1.f); };
					const float GapA = FMath::Abs(F.L0 - LatAt(SA)) - F.HW - CarHalfW;
					const float GapB = FMath::Abs(F.L0 - LatAt(SB)) - F.HW - CarHalfW;
					const float GapC = FMath::Abs(F.L0 - LatAt(SC)) - F.HW - CarHalfW;
					MinClear = FMath::Min(MinClear, FMath::Min(GapA, FMath::Min(GapB, GapC)));
				}
				if (CI == 0) ClearZero = MinClear;
				// 能完全让开（净空 ≥0.55m）的候选里取 |偏移| 最小的；都不够时取净空最大的；带历史侧向偏好防左右抖
				const float FlipPen = (PrevOff * O < -0.01f && FMath::Abs(PrevOff) > 0.5f) ? 0.75f : 0.f;
				const float Cost = 0.55f * FMath::Abs(O) + 0.18f * FMath::Abs(O - PrevOff) + FlipPen;
				const float Score = (MinClear >= 0.55f) ? (10.f - Cost) : (MinClear * 4.f - 0.5f * Cost);
				if (Score > BestScore) { BestScore = Score; BestOff = O; BestMinClear = MinClear; }
			}
			AIObsTargetOffM = BestOff;
			AIObsMinClearM = BestMinClear;

			// 刹车判定：只对「选定车道内仍躲不开」且位于正前方的障碍刹车；纯侧旁障碍不打断加速
			float NearestFront = 1e9f;
			for (const FObsF& F : OF)
			{
				const float SA = FMath::Clamp(F.S0 - F.HL, 0.f, LookM);
				const float SB = FMath::Clamp(F.S0 + F.HL, 0.f, LookM);
				const float SC = FMath::Clamp(F.S0, 0.f, LookM);
				auto LatAt = [&](float S) { return BestOff * FMath::Clamp(S / FMath::Max(LookM, 8.f), 0.f, 1.f); };
				const float Gap = FMath::Min(FMath::Abs(F.L0 - LatAt(SA)) - F.HW - CarHalfW,
					FMath::Min(FMath::Abs(F.L0 - LatAt(SB)) - F.HW - CarHalfW, FMath::Abs(F.L0 - LatAt(SC)) - F.HW - CarHalfW));
				if (Gap > 0.22f) continue; // 选定车道能从该障碍旁通过
				const float Front = FMath::Max(0.f, F.S0 - F.HL);
				if (F.S0 + F.HL < 0.5f) continue;
				NearestFront = FMath::Min(NearestFront, Front);
			}
			const float StopDist = Speed * Speed / (2.f * 7.0f) + 5.f;
			AIObsNearestM = NearestFront;
			AIObsBrake = (NearestFront < 1e8f) ? FMath::Clamp((StopDist + 6.f - NearestFront) / 12.f, 0.f, 1.f) : 0.f;

			// 诊断日志：正在绕行或刹车时 1.2s 打一条（不刷屏）
			if (AIObsLogT <= 0.f && (FMath::Abs(BestOff) > 0.6f || AIObsBrake > 0.25f))
			{
				AIObsLogT = 1.2f;
				UE_LOG(LogTemp, Log, TEXT("[FR-AI] avoid %s off=%.1f clear=%.2f near=%.1f brake=%.2f obs=%d spd=%.1f"),
					*DriverName, BestOff, BestMinClear, NearestFront > 900.f ? -1.f : NearestFront, AIObsBrake, OF.Num(), Speed);
			}
		}

		// 平滑横向偏移并叠加到瞄准点（最大 ±5.8m）
		AIObsOffsetM = FMath::FInterpTo(AIObsOffsetM, AIObsTargetOffM, Dt, 4.5f);
		if (!FMath::IsNearlyZero(AIObsOffsetM, 0.01f))
		{
			const FVector RightBase(-ToN.Y, ToN.X, 0.f);
			Aim = AimBase + RightBase * (AIObsOffsetM * 100.f);
			To = FVector(Aim.X * 0.01f - PosM.X, Aim.Y * 0.01f - PosM.Y, 0.f);
			Dist = To.Size();
			ToN = Dist > 0.01f ? To / Dist : Fwd;
		}
	}
	const float Delta = FMath::Atan2(Fwd.X * ToN.Y - Fwd.Y * ToN.X, Fwd.X * ToN.X + Fwd.Y * ToN.Y);
	const float AbsA = FMath::Abs(Delta);
	// ── 转向输出：航向误差除以 0.55rad 后夹 ±1（误差约 31.5° 即满舵）──
	InSteer = FMath::Clamp(Delta / 0.55f, -1.f, 1.f);
	// P23: corner-speed limiter. With the 300 km/h top speed the bots (and the QA autopilot) need real braking
	// points: estimate the bend radius from the look-ahead chord (curvature ~ 2 * heading error / chord length) and
	// cap the speed so the car can still hold the bend (lateral budget ~ 6.8 m/s^2, lower for the demo pilot).
	const float AheadM = FMath::Max(Dist, 6.f);
	const float Kappa = 2.f * AbsA / AheadM;
	// ── P23 弯道限速：由前视弦估计曲率 κ≈2|Δ|/前视距离，横向加速度预算 AI 6.8、演示车手 5.2 m/s²；弯速 √(预算/κ) 夹 10..92m/s；按约 8m/s² 的减速能力允许在半个前视距离内减速 → VAllowed ──
	const float LatBudget = (bAutoPilot && !bAIControlled) ? 5.2f : 6.8f;
	const float VCorner = FMath::Clamp(FMath::Sqrt(LatBudget / FMath::Max(Kappa, 1e-4f)), 10.f, 92.f);
	// allow braking over roughly half the look-ahead distance at ~8 m/s^2
	float VAllowed = FMath::Min(FMath::Sqrt(VCorner * VCorner + 16.f * FMath::Max(0.f, AheadM * 0.55f)), 92.f);
	if (bAutoPilot && !bAIControlled && FFuelTracks::IsOpen(EventIdx))
	{
		// P25b (after the suspension sign fix restored the real 300 km/h pace): real braking points.  The 1.2 s
		// steering aim (<= 75 m) is far too late to shed speed for a fast bend - at 83 m/s that is 0.9 s away and a
		// 300 -> 120 km/h brake needs ~300 m.  Scan the next 450 m of the sampled line and cap the speed by the
		// fastest upcoming bend: v_here = sqrt(v_bend^2 + 2 a d).  Curvature per sample = heading change between
		// consecutive chords / mean chord length.  (AI rivals keep their P23 logic - they never reach 300 km/h.)
		// ── P25b 演示车手开放路线真实刹车点：扫描前方最多 450m 采样，逐点用相邻弦夹角/平均弦长算曲率→弯速 VK；v=√(VK²+2×6.5×剩余距离) 收紧 VAllowed。横向预算 5.2、规划减速度 6.5（制动实际可达约 13）──
		const float LatScan = 5.2f;   // same lateral budget as the demo pilot's VCorner
		const float BrakeA = 6.5f;    // planned deceleration (brakes deliver up to ~13 m/s^2)
		float VScan = 92.f;
		const int32 KMax = FMath::Min(N - 2, Idx + 40);
		FVector PPrev(T.Samples[Idx].X * 0.01f, T.Samples[Idx].Y * 0.01f, 0.f);
		FVector PCur(T.Samples[Idx + 1].X * 0.01f, T.Samples[Idx + 1].Y * 0.01f, 0.f);
		for (int32 K = Idx + 1; K <= KMax; ++K)
		{
			const float DK = T.SampleDistances[K] - T.SampleDistances[Idx];
			if (DK > 450.f) break;
			const FVector PNext(T.Samples[K + 1].X * 0.01f, T.Samples[K + 1].Y * 0.01f, 0.f);
			const FVector D1 = PCur - PPrev, D2 = PNext - PCur;
			const float L1 = D1.Size2D(), L2 = D2.Size2D();
			float KappaK = 0.f;
			if (L1 > 1.f && L2 > 1.f)
			{
				const float Ang = FMath::Acos(FMath::Clamp(FVector::DotProduct(D1, D2) / (L1 * L2), -1.f, 1.f));
				KappaK = Ang / (0.5f * (L1 + L2));
			}
			const float VK = FMath::Clamp(FMath::Sqrt(LatScan / FMath::Max(KappaK, 1e-4f)), 10.f, 92.f);
			VScan = FMath::Min(VScan, FMath::Sqrt(VK * VK + 2.f * BrakeA * FMath::Max(0.f, DK - 8.f)));
			PPrev = PCur; PCur = PNext;
		}
		VAllowed = FMath::Min(VAllowed, VScan);
	}
	// ── 油门输出：比允许速度低 3.3m/s 以上全油门，高出即逐步收油；速度超过 VAllowed+1 时按超出量给 0.25..1 的刹车（每多 5m/s 增满）──
	float Th = FMath::Clamp((VAllowed - Speed) / 6.f + 0.55f, 0.f, 1.f);
	if (bAutoPilot && !bAIControlled)
	{
		// Demo / QA driver: ease off a little earlier when entering fast corners so the capture car stays planted.
		// ── 演示/QA 车手：入快弯（|Δ|>0.16rad）提前收油最多到 0.72 倍，让实拍车更稳；速度<11m/s 时保底 0.95 油门防陡坡发卡弯熄火；最后按技能（0.85..1.0）缩放油门 ──
		const float CornerEase = FMath::Clamp((AbsA - 0.16f) / 0.40f, 0.f, 1.f);
		Th *= FMath::Lerp(1.f, 0.72f, CornerEase);
		// ...but never lift so far that the car stalls on the steep mountain switchbacks (SS7).
		if (Speed < 11.f) Th = FMath::Max(Th, 0.95f);
	}
	Th *= FMath::Lerp(0.90f, 1.0f, FMath::Clamp((Skill - 0.85f) / 0.15f, 0.f, 1.f));
	InThrottle = FMath::Clamp(Th, 0.f, 1.f);
	InBrake = (Speed > VAllowed + 1.f) ? FMath::Clamp((Speed - VAllowed) / 5.f, 0.25f, 1.f) : 0.f;
	// P97：选定车道仍躲不开的正前方障碍 → 提前收油/刹车（按秒速距障碍的停车余量），刹得重时不喷氮气
	if (bUseAvoid && AIObsBrake > 0.01f)
	{
		InThrottle *= (1.f - 0.90f * AIObsBrake);
		InBrake = FMath::Max(InBrake, AIObsBrake);
	}
	bInHandbrake = false;
	const float Phase = FMath::Fmod(FMath::Max(0.f, GetWorld()->GetTimeSeconds() * 0.16f + GetUniqueID() * 0.37f), 1.f);
	// ── AI 氮气条件：基本直道、速度 14m/s 以上且低于允许速度 85%、氮气量>16，并按 世界时间×0.16 + UniqueID×0.37 错相后占空比 55% 触发（各车不同步喷氮气）；AI 不用手刹 ──
	bInBoost = (AbsA < 0.12f && Speed > 14.f && Speed < VAllowed * 0.85f && InBrake < 0.15f && BoostMeter > 16.f && Phase < 0.55f);
}
