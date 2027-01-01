// ============================================================================
// 文件：FuelVehiclePresentation.cpp
// 所属模块：载具表现（不含物理）：车轮外观摆放、车轮转动/氮气火焰、镜头（展厅/引擎盖/追尾三模式）、音效音量与音高、车灯强度
// 文件职责：
//   - UpdateWheelVisual(Index)：根据悬挂压缩 WheelSusp（米，负值向下）、轴位（前轴/后轴 ±轮距）设置车轮相对 RootScene 的
//     位置（车身在 RootScene 上方，车轮下沉由 -WheelSusp 体现）；旋转 = 前轮转向角（绕 Z）× 滚动角（绕 Y）四元数相乘。
//   - UpdateVisuals(Dt)：冻结且非展厅时转向角归零；四轮：接地或展厅时按 ForwardSpeed/轮半径算滚动角速度，低速（<75km/h）
//     大油门（>0.4）再叠加空转打滑量（随速度衰减）；累积 WheelSpin 取模 2π 并更新外观；氮气火焰：仅 bBoosting 且非展厅时显示，
//     缩放按 47Hz 正弦脉冲 + 随机抖动（横向越收越大、纵向拉长）。
//   - UpdateCamera(Dt)：三类镜头：
//     * 展厅（bShowroom）：绕车慢速环绕（车库 UI 内小幅摆动/普通展示匀速转动），半径 760/890cm、高度 150/225cm，FOV 52，
//       相机不低于地形+120cm，镜头目标为车顶上方一点；
//     * 引擎盖（CameraMode==2）：位于车头上方，FOV=TunedFOV+4（氮气再 +6），水平视角应用右摇杆偏航 CamLookYawDeg；
//     * 追尾（CameraMode 0/1，P23 重写）：相机 XY 严格刚性跟随底盘（消除旧版世界空间 VInterpTo 滞后导致的“加速车在画面前滑、
//       刹车相机过冲”前后晃动 bug），只对环绕偏航、车身高度锚点、地形抬升做平滑；距离 830/1250cm + 速度占比×120，高度
//       305/480cm，前视点 440/220cm，FOV=TunedFOV-6/-15 + 速度×6 + 氮气 9；高速时航向混合 22% 实际速度方向产生轻微摆动；
//       目标偏航叠加 CamLookYawDeg（右摇杆看视野）；地形避障抬升上升 14/s、回落 3.2/s；镜头抖动 = 氮气 3.2 + 极高速
//       + 落地 + 撞击 CameraShakeTime，总计 P28 减半（×0.5）。
//   - SpecFrontSafe()：引擎盖相机前置距离（前轴×80cm）。
//   - UpdateAudio(Dt)：仅玩家车出声；引擎音量（展厅 0.10、行驶 0.30+0.20×油门平滑）、音高随 EngineRPM 锯齿+路速（0.45..1.85）；
//     风噪音量随速度平方（上限 0.55，腾空>0.1s 再加 0.10）、音高 0.8+0.4×速度占比；氮气音量 0.48、音高随速度；音量低于阈值
//     时暂停播放，避免无声占用。
//   - UpdateHeadlights()：按 GameMode 的 GetHeadlightFactor（夜晚/沙暴越暗越大 0..1）把大灯强度设为 35000 + 160000×Factor。
// ============================================================================

#include "FuelVehicle.h"
#include "FuelAudio.h"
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
// 函数：AFuelVehicle::UpdateWheelVisual
// 作用：摆放单个车轮网格：相对位置 = (轴 X, ±轮距半宽, -悬挂长度)（cm）；旋转 = 前轮转向（绕 Z 轴 SteerAngleRad，后轮 0）
//   × 滚动（绕 Y 轴 WheelSpin）。车轮挂在 RootScene 下，因此车身升降不影响车轮贴地。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateWheelVisual(int32 Index)
{
	if (!WheelMeshes.IsValidIndex(Index) || !WheelMeshes[Index]) return;
	const FVehicleSpec& Spec = GetSpec();
	const bool bFront = Index < 2;
	const float SideSign = VehicleLocal::AxleSigns[Index].Y;
	const float AxleX = bFront ? Spec.FrontAxle : Spec.RearAxle;
	const FVector RelLoc(AxleX * 100.f, SideSign * Spec.TrackHalf * 100.f, -WheelSusp[Index] * 100.f);
	// ── 转向四元数（仅前轮）× 滚动四元数（绕车轴 Y）──
	const FQuat SteerQ(FVector(0.f, 0.f, 1.f), bFront ? SteerAngleRad : 0.f);
	const FQuat SpinQ(FVector(0.f, 1.f, 0.f), WheelSpin[Index]);
	WheelMeshes[Index]->SetRelativeLocationAndRotation(RelLoc, SteerQ * SpinQ);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateVisuals
// 作用：每帧表现更新：冻结时转向角归零；四轮滚动角积分（含低速起步空转打滑）；氮气火焰显隐与脉冲缩放（详见文件头）。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateVisuals(float Dt, bool bUpdateMudflaps)
{
	if (bFrozen && !bShowroom) { SteerAngleRad = 0.f; }
	const FVehicleSpec& Spec = GetSpec();
	// ── P85：每帧同步车身视觉高度（静态压缩补偿 + 轮拱防穿抬升），轮胎相对轮拱视觉行程 ≤5cm ──
	if (BodyRoot)
	{
		const float TargetBodyZ = ComputeBodyRootZCm();
		if (!FMath::IsNearlyEqual(BodyRoot->GetRelativeLocation().Z, TargetBodyZ, 0.01f))
		{
			BodyRoot->SetRelativeLocation(FVector(0.f, 0.f, TargetBodyZ));
		}
	}
	for (int32 I = 0; I < 4; ++I)
	{
		float SpinRate = 0.f;
		// ── 车轮滚动角速度 = 前向速度/轮半径（接地或展厅才滚）──
		if (bWheelContact[I] || bShowroom)
		{
			SpinRate = ForwardSpeed / FMath::Max(Spec.WheelRadius, 0.1f);
			if (!bShowroom)
			{
				// P50：轮滑由物理 WheelSlip 驱动——驱动空转（>0）加速旋转，制动抱死（<0）减速停转（取代旧版“大油门+低速”假空转）
				const float Slip = FMath::Clamp(WheelSlip[I], -1.f, 1.f);
				if (Slip > 0.f) SpinRate += Slip * 18.f;
				else if (Slip < 0.f) SpinRate *= (1.f + Slip);
			}
		}
		WheelSpin[I] = FMath::Fmod(WheelSpin[I] + SpinRate * Dt, PI * 2.f);
		UpdateWheelVisual(I);
	}

	for (int32 I = 0; I < FlameMeshes.Num(); ++I)
	{
		if (!FlameMeshes[I]) continue;
		// ── 氮气火焰：仅氮气激活且非展厅时显示；每团按 47Hz 错相正弦脉冲 + 随机抖动做缩放，纵向更长、横向鼓起 ──
		const bool bShow = bBoosting && !bShowroom;
		FlameMeshes[I]->SetVisibility(bShow);
		if (bShow)
		{
			const float Pulse = 0.9f + 0.35f * FMath::Sin(GetWorld()->GetTimeSeconds() * 47.f + I * 2.1f) + FMath::FRandRange(-0.1f, 0.15f);
			FlameMeshes[I]->SetRelativeScale3D(FVector(0.62f * Pulse, 0.15f * (0.9f + 0.2f * Pulse), 0.15f));
		}
	}

	// ── P49：推进两片后轮软体挡泥板（气动/惯性/约束/碰撞 → 写回网格）；P76-4 远景 AI 车跳过（bUpdateMudflaps=false）──
	if (bUpdateMudflaps) UpdateMudflaps(Dt);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateCamera
// 作用：每帧更新车辆自带相机（详见文件头三类镜头说明）：展厅环绕 / 引擎盖 / P23 刚性追尾（无前后晃动、地形避障抬升、
//   右摇杆偏航、速度/氮气/落地/撞击抖动且 P28 总量减半）；最终写 CameraComp 世界位置旋转与 FOV，清 bSnapCamera。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateCamera(float Dt)
{
	if (!CameraComp) return;
	// P76-4：AI 车镜头从不作为视口 ViewTarget，跳过整套追尾相机计算/组件写回
	if (bAIControlled && !bShowroom) return;
	const FVector CarPosCm = PosM * 100.f;
	float FOV = 74.f;
	FVector CamPos, CamTarget;
	const float GZCar = bShowroomGroundOverride ? ShowroomGroundZCm : FFuelTerrain::HeightCm(CarPosCm.X, CarPosCm.Y);

	// ── P95 QA：固定机位覆盖（车体陷入地面专项巡检用低机位侧拍），不参与任何正常游玩路径 ──
	if (bQaCamOverride)
	{
		CameraComp->SetWorldLocationAndRotation(QaCamPos, (QaCamTarget - QaCamPos).Rotation());
		CameraComp->SetFieldOfView(QaCamFOV);
		SmoothedCamPos = QaCamPos; SmoothedCamTarget = QaCamTarget;
		bHasCamState = false; bSnapCamera = false;
		return;
	}

	// ── 展厅/车库镜头：环绕车体（车库 UI 中为小幅摆动 0.62±0.32rad，普通展示匀速转动），半径 760/890cm、高 150/225cm，FOV 52，始终高于地形+120cm ──
	if (bShowroom)
	{
		// ── P84-12：车库环绕镜头收窄（半径 690cm、角度 0.52±0.24rad、高 160cm），保证镜头不穿出室内车房墙体且整台车完整入画；
		//    室内地面覆盖生效时不再用地图地形抬升相机 ──
		const float Ang = bGarageOrbit ? (0.40f + 0.16f * FMath::Sin(ShowroomTime * 0.38f)) : (0.72f + ShowroomTime * 0.055f);
		const float Radius = bGarageOrbit ? 705.f : 890.f;
		const float Height = bGarageOrbit ? 185.f : 225.f;
		const float CarGround = GZCar;
		const FVector Pivot(CarPosCm.X, CarPosCm.Y, CarGround + 72.f);
		CamPos = Pivot + FVector(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius, Height);
		if (!bShowroomGroundOverride) CamPos.Z = FMath::Max(CamPos.Z, FFuelTerrain::HeightCm(CamPos.X, CamPos.Y) + 120.f);
		CamTarget = Pivot + FVector(0.f, 0.f, 8.f);
		FOV = bGarageOrbit ? 58.f : 52.f;
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;
	}
	// ── 引擎盖视角（CameraMode==2）：相机在车头上方，前向 1200cm、略向下看；FOV=TunedFOV+4（氮气+6）──
	else if (CameraMode == 2)
	{
		const FVector Fwd = RotQ.GetForwardVector();
		const FVector Up = RotQ.GetUpVector();
		CamPos = CarPosCm + Fwd * (SpecFrontSafe() + 10.f) + Up * 55.f;
		// P23: right stick horizontal turns the hood camera view left / right.
		// ── P23：右摇杆水平轴（CamLookYawDeg）绕 Z 旋转视线方向，实现引擎盖视角左右张望 ──
		const FVector LookDir = FRotator(0.f, CamLookYawDeg, 0.f).RotateVector(Fwd);
		CamTarget = CamPos + LookDir * 1200.f - Up * 35.f;
		FOV = (TunedFOV + 4.f) + (bBoosting ? 6.f : 0.f);
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;
	}
	else
	{
		// ---- P91 chase camera: rigid XY follow + non-linear critically damped transitions for accel/decel ----
		// The camera never lags the chassis in XY (no fore/aft pumping bug), but the speed framing (distance / height /
		// FOV), longitudinal acceleration kick and yaw swing are driven through critically damped springs and a
		// smoothstep/pow shaped response instead of linear Lerp. Accelerating eases the camera out and widens FOV,
		// braking eases it gently back in with zero overshoot; small yaw corrections stay calm while a sharp heading
		// change swings in fast and settles softly.
		const float TopMs = FMath::Max(GetSpec().TopSpeed * Tuning.TopSpeed, 1.f);
		const float Speed = VelM.Size();
		const float SpeedFrac = FMath::Clamp(Speed / TopMs, 0.f, 1.15f);

		// Exact critically damped spring: x'' = -2ω x' - ω² x, no overshoot, smooth S-curve start/stop.
		auto CritDamp = [](float Cur, float Target, float& Vel, float Omega, float Step) -> float
		{
			const float X0 = Cur - Target;
			const float E = FMath::Exp(-Omega * Step);
			const float NewX = (X0 + (Vel + Omega * X0) * Step) * E;
			Vel = (Vel - Omega * (Vel + Omega * X0) * Step) * E;
			return Target + NewX;
		};

		// Longitudinal acceleration (m/s²) from chassis forward speed, low-pass filtered so bumps / shifts do not kick.
		const float RawAccel = bHasCamSpeedPrev ? (ForwardSpeed - CamPrevForwardSpeed) / FMath::Max(Dt, 1e-3f) : 0.f;
		CamPrevForwardSpeed = ForwardSpeed;
		bHasCamSpeedPrev = true;
		// Signed non-linear accel shape: small inputs barely move the camera, hard throttle/brake gets faster response.
		const float AccelShaped = FMath::Sign(RawAccel) * FMath::Pow(FMath::Clamp(FMath::Abs(RawAccel) / 14.f, 0.f, 1.4f), 0.72f);

		const float BaseDist = CameraMode == 0 ? 830.f : 1250.f;
		const float BaseHeight = CameraMode == 0 ? 305.f : 480.f;
		const float BaseFov = CameraMode == 0 ? TunedFOV - 6.f : TunedFOV - 15.f;

		FVector Heading = GetForward2D();
		// ── 高速前进时航向混合 22% 实际速度方向（漂移时镜头略微跟随滑行方向）──
		if (Speed > 5.f && ForwardSpeed > 0.f)
		{
			Heading = (Heading * 0.78f + VelM.GetSafeNormal2D() * 0.22f).GetSafeNormal();
		}
		// ── 目标偏航 = 航向偏航 + 右摇杆视角偏航；首次/瞬切（bSnap）直接对齐 ──
		const float TargetYaw = FMath::Atan2(Heading.Y, Heading.X) + FMath::DegreesToRadians(CamLookYawDeg);
		const bool bSnap = !bHasCamState || bSnapCamera;
		if (bSnap)
		{
			CamYawSmoothed = TargetYaw;
			CamAnchorZ = CarPosCm.Z;
			CamLiftCm = 0.f;
			CamSpeedEase = FMath::Pow(FMath::Clamp(SpeedFrac, 0.f, 1.f), 0.85f);
			CamSpeedEaseVel = 0.f;
			CamAccelSmoothed = 0.f;
			CamDistEase = BaseDist;
			CamDistEaseVel = 0.f;
			CamFovEase = BaseFov;
			CamFovEaseVel = 0.f;
		}
		else
		{
			// ── 非线性偏航过渡：小误差慢速收敛更稳，大误差快速甩入后柔和收尾（近似欧拉缓出）──
			const float DeltaYaw = FMath::FindDeltaAngleRadians(CamYawSmoothed, TargetYaw);
			const float AbsYawErr = FMath::Abs(DeltaYaw);
			const float YawRate = 2.4f + 7.8f * FMath::Pow(FMath::Clamp(AbsYawErr / 0.9f, 0.f, 1.f), 1.35f);
			CamYawSmoothed += DeltaYaw * (1.f - FMath::Exp(-YawRate * Dt));

			// ── 速度缓动：加速用更硬的 ω（0.20s 级），减速/刹车更软（0.34s 级），S 曲线缓入缓出 ──
			const float TargetSpeedEase = FMath::Pow(FMath::Clamp(SpeedFrac, 0.f, 1.15f), 0.82f);
			const float SpeedOmega = (TargetSpeedEase >= CamSpeedEase ? 10.5f : 6.4f);
			CamSpeedEase = CritDamp(CamSpeedEase, TargetSpeedEase, CamSpeedEaseVel, SpeedOmega, Dt);

			// ── 纵向加速度：先低通，再非线性整形；加速轻拉远/扩 FOV，刹车（负值）带回一点 ──
			CamAccelSmoothed = FMath::Lerp(CamAccelSmoothed, AccelShaped, 1.f - FMath::Exp(-7.5f * Dt));
		}
		// Vertical anchor: critically damped, response stiffens with speed (less lag at speed, soft at rest).
		// Recompute cleanly outside the bSnap branch because CritDamp mutates a velocity state not tracked for Z; use
		// an exact exponential with speed-dependent rate (non-linear settling curve, no overshoot).
		if (!bSnap)
		{
			const float ZRate = 8.f + 8.f * FMath::Clamp(CamSpeedEase, 0.f, 1.f);
			CamAnchorZ += (CarPosCm.Z - CamAnchorZ) * (1.f - FMath::Exp(-ZRate * Dt));
		}

		// Framing targets combine the eased speed curve with the shaped acceleration kick:
		const float DistTarget = BaseDist + CamSpeedEase * 150.f + CamAccelSmoothed * 34.f;
		const float HeightTarget = BaseHeight + CamSpeedEase * 26.f + FMath::Max(0.f, CamAccelSmoothed) * 10.f;
		const float FovTarget = BaseFov + CamSpeedEase * 7.5f + CamAccelSmoothed * 2.6f + (bBoosting ? 9.f : 0.f);
		if (bSnap)
		{
			CamDistEase = DistTarget;
			CamFovEase = FovTarget;
		}
		else
		{
			const float FrameOmega = (DistTarget >= CamDistEase ? 7.6f : 5.2f);
			CamDistEase = CritDamp(CamDistEase, DistTarget, CamDistEaseVel, FrameOmega, Dt);
			const float FovOmega = (FovTarget >= CamFovEase ? 8.5f : 6.0f);
			CamFovEase = CritDamp(CamFovEase, FovTarget, CamFovEaseVel, FovOmega, Dt);
		}
		const float Dist = CamDistEase;
		const float Height = FMath::Max(HeightTarget, BaseHeight);
		const float Ahead = CameraMode == 0 ? 440.f : 220.f;
		FOV = CamFovEase;

		const FVector CamDir(FMath::Cos(CamYawSmoothed), FMath::Sin(CamYawSmoothed), 0.f);
		const FVector Anchor(CarPosCm.X, CarPosCm.Y, CamAnchorZ);
		FVector DesiredPos = Anchor - CamDir * Dist + FVector(0.f, 0.f, Height);
		const float TerrainAtCam = FFuelTerrain::HeightCm(DesiredPos.X, DesiredPos.Y);
		const float NeedLift = FMath::Max(0.f, TerrainAtCam + 135.f - DesiredPos.Z);
		if (bSnap) CamLiftCm = NeedLift;
		else
		{
			// ── 地形避障：期望机位低于地形+135cm 时抬升（上升快 14/s 防穿地，回落慢 3.2/s 更平稳），抬升量 CamLiftCm 叠加到期望 Z ──
			const float LiftRate = NeedLift > CamLiftCm ? 14.f : 3.2f; // rise fast (never clip), settle gently
			CamLiftCm = FMath::Lerp(CamLiftCm, NeedLift, 1.f - FMath::Exp(-LiftRate * Dt));
		}
		DesiredPos.Z += CamLiftCm;
		CamPos = DesiredPos;
		CamTarget = Anchor + CamDir * Ahead + FVector(0.f, 0.f, 105.f);
		SmoothedCamPos = CamPos;
		SmoothedCamTarget = CamTarget;

		// Speed / boost / landing shake
		const float T = GetWorld()->GetTimeSeconds();
		// ── 镜头抖动合成：氮气 3.2 + 速度>80% 的部分×14 + 刚落地（<0.6s）10 + 撞击 CameraShakeTime 最多 13；用三轴不同频率正弦扰动相机位置与目标点 ──
		float ShakeAmp = (bBoosting ? 3.2f : 0.f) + (SpeedFrac > 0.8f ? (SpeedFrac - 0.8f) * 14.f : 0.f);
		if (LastLanding > 0.f && LastLanding < 0.6f) { ShakeAmp += 10.f * (1.f - LastLanding / 0.6f); }
		if (CameraShakeTime > 0.f) { ShakeAmp += 13.f * FMath::Clamp(CameraShakeTime / 0.35f, 0.f, 1.f); }
		// P28 (user: "屏幕抖动效果减半"): the whole speed / boost / landing / impact shake is scaled to 50 %.
		// ── P28（用户：“屏幕抖动效果减半”）：速度/氮气/落地/撞击抖动整体 ×0.5 ──
		ShakeAmp *= 0.5f;
		if (ShakeAmp > 0.01f)
		{
			CamPos += FVector(FMath::Sin(T * 43.f), FMath::Sin(T * 37.f + 1.3f), FMath::Sin(T * 51.f + 2.1f)) * ShakeAmp;
			CamTarget += FVector(FMath::Sin(T * 61.f + 0.4f), FMath::Sin(T * 47.f + 2.2f), FMath::Sin(T * 53.f)) * (ShakeAmp * 1.5f);
		}
		LastLanding = 0.f;
	}

	CameraComp->SetWorldLocationAndRotation(CamPos, (CamTarget - CamPos).Rotation());
	CameraComp->SetFieldOfView(FOV);
	bHasCamState = true;
	bSnapCamera = false;
}

// 函数：SpecFrontSafe —— 引擎盖相机相对前轴的前伸距离（前轴的 80%），用于确定机位在车头上方 ──
float AFuelVehicle::SpecFrontSafe() const
{
	return GetSpec().FrontAxle * 80.f;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateAudio
// 作用：P62 重做的车辆音频（仅玩家车出声，AI 车静音）：全部循环组件由 FuelAudio::DriveLoop 驱动（自动乘全局 SfxGain）：
//   - 引擎：4 层转速循环（Idle/Low/Mid/High，按 EngineRPM 在锚点 0.16/0.40/0.64/0.90 间线性交叉淡化，各层按转速偏离锚点小幅变调）
//     + 真实录音燃烧颗粒层 Grit（低转更重、随油门变化）+ 换挡扭矩切断时的瞬时压音；
//   - 瞬态音（2D 随机变调）：升/降挡齿轮声、升挡/松油排气回火、氮气启动声、轮胎飞溅（沙/砾石/碎石面按油门与打滑随机触发）；
//   - 轮胎：按赛道路面/地表类型（沙/砾石/柏油盐壳/岩石）0.22s 采样并平滑混合权重驱动单循环组件，切换面时做 0.16s 音量凹口防爆音；
//   - 侧滑：横向打滑 + 四轮纵向轮滑 × 硬质路面权重驱动侧滑循环；
//   - 风噪随速度平方 + 腾空加量；氮气循环在激活时发声。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateAudio(float Dt)
{
	if (!bAudioReady) return;
	// P76-4：AI 车全部音量目标恒为 0（引擎/风噪/轮胎/侧滑/氮气仅玩家车发声），直接跳过每帧 10+ 次 DriveLoop 调用
	if (bAIControlled && !bShowroom) return;
	const bool bPlayer = !bAIControlled;
	const float Gain = FuelAudio::SfxGain();
	const float SpeedFrac = FMath::Clamp(SpeedKmh / FMath::Max(GetSpec().TopSpeed * 3.6f, 1.f), 0.f, 1.2f);
	const bool bDrive = bPlayer && !bShowroom;
	UWorld* W = GetWorld();

	// ── 冷却计时 ──
	ExhaustPopCooldown = FMath::Max(0.f, ExhaustPopCooldown - Dt);
	TireSprayCooldown = FMath::Max(0.f, TireSprayCooldown - Dt);
	CollisionSfxCooldown = FMath::Max(0.f, CollisionSfxCooldown - Dt);
	PropSfxCooldown = FMath::Max(0.f, PropSfxCooldown - Dt);
	CrushSfxCooldown = FMath::Max(0.f, CrushSfxCooldown - Dt);
	SlabSfxCooldown = FMath::Max(0.f, SlabSfxCooldown - Dt);
	TireSwitchDip = FMath::Min(1.f, TireSwitchDip + Dt / 0.16f);

	// ── 换挡 / 排气回火 / 氮气启动（上升沿检测）──
	const bool bShiftNow = GearShiftT > 0.02f && PrevGearShiftT <= 0.02f;
	if (bPlayer && bShiftNow)
	{
		FuelAudio::Play2D(W, TEXT("SFX_GearShift"), 0.62f, 1.0f, 0.07f);
		if (GearShiftDir > 0.f && ExhaustPopCooldown <= 0.f && FMath::FRand() < 0.5f)
		{
			ExhaustPopCooldown = 0.35f;
			FuelAudio::Play2D(W, TEXT("SFX_Exhaust_Pop"), 0.52f, 1.0f, 0.12f);
		}
	}
	if (bDrive && ExhaustPopCooldown <= 0.f && PrevThrottleForAudio > 0.55f && ThrottleSmoothed < 0.12f && EngineRPM > 0.45f && FMath::FRand() < 0.55f)
	{
		ExhaustPopCooldown = 0.7f;
		const float PopVol = 0.40f + 0.25f * FMath::Clamp((EngineRPM - 0.45f) / 0.5f, 0.f, 1.f);
		FuelAudio::Play2D(W, TEXT("SFX_Exhaust_Pop"), PopVol, 1.0f, 0.10f);
	}
	if (bDrive && bBoosting && !bPrevBoostingForAudio)
	{
		FuelAudio::Play2D(W, TEXT("SFX_BoostStart"), 0.8f, 1.0f, 0.04f);
	}
	PrevGearShiftT = GearShiftT;
	PrevGearShiftDir = GearShiftDir;
	PrevThrottleForAudio = ThrottleSmoothed;
	bPrevBoostingForAudio = bBoosting;

	// ── 引擎：换挡期间扭矩切断的压音包络 ──
	const float CutTarget = (GearShiftT > 0.02f) ? 0.55f : 1.f;
	AudioEngineCut = FMath::FInterpTo(AudioEngineCut, CutTarget, Dt, 18.f);
	const float Rpm = bShowroom ? 0.16f : FMath::Clamp(EngineRPM, 0.12f, 1.08f);
	static const float Anchor[4] = { 0.16f, 0.40f, 0.64f, 0.90f };
	float LW[4] = { 0.f, 0.f, 0.f, 0.f };
	if (Rpm <= Anchor[0]) LW[0] = 1.f;
	else if (Rpm >= Anchor[3]) LW[3] = 1.f;
	else
	{
		for (int32 K = 0; K < 3; ++K)
		{
			if (Rpm <= Anchor[K + 1])
			{
				const float T = (Rpm - Anchor[K]) / (Anchor[K + 1] - Anchor[K]);
				LW[K] = 1.f - T;
				LW[K + 1] = T;
				break;
			}
		}
	}
	const float ThrottleDrive = bShowroom ? 0.10f : FMath::Clamp(ThrottleSmoothed, 0.f, 1.f);
	const float EngBase = bShowroom ? 0.34f : (0.46f + 0.27f * ThrottleDrive + (bBoosting ? 0.07f : 0.f)) * AudioEngineCut;
	const bool bEngOn = bPlayer && Gain > 0.0005f;
	UAudioComponent* EngComps[4] = { EngineAudio, EngineLowAudio, EngineMidAudio, EngineHighAudio };
	static const TCHAR* LayerName[4] = { TEXT("SFX_Engine_Idle"), TEXT("SFX_Engine_Low"), TEXT("SFX_Engine_Mid"), TEXT("SFX_Engine_High") };
	for (int32 I = 0; I < 4; ++I)
	{
		const float Pitch = FMath::Clamp(1.0f + 0.26f * (Rpm - Anchor[I]) + SpeedFrac * 0.05f + (bBoosting ? 0.03f : 0.f), 0.72f, 1.42f);
		FuelAudio::DriveLoop(EngComps[I], LayerName[I], bEngOn ? LW[I] * EngBase : 0.f, Pitch);
	}
	// 真实录音燃烧颗粒层（OpenGameArt CC0）：低转更厚，油门越大越明显
	{
		const float RpmN = FMath::Clamp((Rpm - 0.16f) / 0.78f, 0.f, 1.f);
		const float GritVol = bEngOn ? EngBase * (0.36f + 0.22f * (1.f - RpmN)) * (0.55f + 0.45f * ThrottleDrive) * 0.60f : 0.f;
		FuelAudio::DriveLoop(EngineGritAudio, TEXT("SFX_Engine_Grit"), GritVol, FMath::Clamp(0.72f + 0.62f * RpmN + SpeedFrac * 0.06f, 0.60f, 1.60f));
	}

	// ── 风噪：速度平方 + 腾空加量（上限 0.60），音高随速度/氮气微升 ──
	const float WindVol = bDrive ? FMath::Clamp(SpeedFrac * SpeedFrac * 0.46f + (AirTime > 0.1f ? 0.10f : 0.f), 0.f, 0.60f) : 0.f;
	FuelAudio::DriveLoop(WindAudio, TEXT("SFX_Wind"), WindVol, 0.80f + SpeedFrac * 0.42f + (bBoosting ? 0.05f : 0.f));

	// ── 氮气循环：激活时 0.52，音高随速度微升 ──
	const float BoostVol = (bPlayer && bBoosting && !bShowroom) ? 0.52f : 0.f;
	FuelAudio::DriveLoop(BoostAudio, TEXT("SFX_Boost"), BoostVol, 0.95f + SpeedFrac * 0.25f);

	// ── 轮胎：路面检测（0.22s 采样）+ 混合权重平滑 + 单循环组件按主路面切换 ──
	static const TCHAR* TireNames[4] = { TEXT("SFX_Tire_Sand"), TEXT("SFX_Tire_Gravel"), TEXT("SFX_Tire_Road"), TEXT("SFX_Tire_Rock") };
	if (bDrive)
	{
		TireSampleTimer -= Dt;
		if (TireSampleTimer <= 0.f)
		{
			TireSampleTimer = 0.22f;
			// 0 沙 / 1 砾石 / 2 柏油·盐壳 / 3 岩石：西奈赛事与领航系统同口径（SinaiNearest + 路面半宽），主世界按雪/赛道/岩石/沙
			const float PX = PosM.X * 100.f, PY = PosM.Y * 100.f;
			int32 Surf = 0;
			if (FFuelTracks::IsSinaiEvent(EventIdx))
			{
				int32 K = 0;
				float Dist = 0.f;
				FFuelTerrain::SinaiNearest(PX, PY, K, Dist);
				const bool bOn = Dist < FFuelTerrain::SinaiRoadHalfWidthCm(K);
				switch (K)
				{
				case 0: Surf = bOn ? 2 : 0; break;
				case 1: Surf = 0; break;
				case 2: Surf = bOn ? 1 : 3; break;
				case 3: Surf = 1; break;
				case 4: Surf = 0; break;
				case 5: Surf = 2; break;
				case 6: Surf = bOn ? 1 : 3; break;
				case 7: Surf = 0; break;
				case 8: Surf = 1; break;
				default: Surf = 2; break;
				}
			}
			else
			{
				const float Snow = FFuelTerrain::SnowAmountAt(PX, PY);
				const EFuelBiome Biome = FFuelTerrain::BiomeAt(PX, PY);
				if (Snow > 0.35f) Surf = 1;
				else if (FFuelTerrain::TrackMaskAt(PX, PY) > 0.55f) Surf = 2;
				else if (Biome == EFuelBiome::Canyon || Biome == EFuelBiome::Basalt) Surf = 3;
				else Surf = 0;
			}
			if (Surf != TireSurfCurrent)
			{
				TireSurfCurrent = Surf;
				TireSwitchDip = 0.f; // 切换路面类型时短暂压低音量，避免循环跳变爆音
			}
			for (int32 I = 0; I < 4; ++I) TireMixTarget[I] = (I == Surf) ? 1.f : 0.f;
		}
	}
	else
	{
		for (int32 I = 0; I < 4; ++I) TireMixTarget[I] = 0.f;
	}
	const float TireK = 1.f - FMath::Exp(-Dt * 5.f);
	for (int32 I = 0; I < 4; ++I) TireMix[I] += (TireMixTarget[I] - TireMix[I]) * TireK;
	float TireVol = 0.f;
	float TirePitch = 1.f;
	if (bDrive && NumGrounded > 0 && Gain > 0.0005f)
	{
		const float SlipBoost = 1.f + FMath::Clamp(FMath::Abs(SlipAmount) * 0.08f + GetWheelSlipMax() * 0.35f, 0.f, 0.55f);
		const float LooseK = 0.74f + 0.26f * FMath::Clamp(SpeedKmh / 25.f, 0.f, 1.f);
		TireVol = (0.17f + 0.42f * FMath::Clamp(SpeedFrac, 0.f, 1.f)) * LooseK * SlipBoost * TireSwitchDip * TireMix[TireSurfCurrent];
		TirePitch = 0.78f + SpeedFrac * 0.52f + TireMix[1] * 0.04f + TireMix[3] * 0.02f;
	}
	FuelAudio::DriveLoop(TireAudio, TireNames[TireSurfCurrent], TireVol, TirePitch);

	// ── 侧滑循环：横向打滑 + 纵向轮滑（驱动空转/抱死）× 硬质路面权重，平滑防抖 ──
	float SkidTarget = 0.f;
	if (bDrive && NumGrounded > 0 && SpeedKmh > 8.f)
	{
		const float Hard = TireMix[2] + 0.6f * TireMix[3] + 0.35f * TireMix[1] + 0.18f * TireMix[0];
		const float LatSlip = FMath::Clamp((FMath::Abs(SlipAmount) - 2.2f) / 6.5f, 0.f, 1.f);
		const float WheelSlipN = FMath::Clamp((GetWheelSlipMax() - 0.25f) / 0.6f, 0.f, 1.f);
		SkidTarget = FMath::Clamp(FMath::Max(LatSlip * 0.95f, WheelSlipN * 0.85f) * Hard, 0.f, 1.f);
	}
	SkidGainSmoothed = FMath::FInterpTo(SkidGainSmoothed, SkidTarget, Dt, 8.f);
	FuelAudio::DriveLoop(SkidAudio, TEXT("SFX_Skid"), SkidGainSmoothed * 0.46f, 0.88f + SpeedFrac * 0.28f);

	// ── 轮胎飞溅一次性音（沙/砾石/碎石面高油门/打滑时随机触发，冷却 0.16..0.42s）──
	if (bDrive && NumGrounded > 0 && SpeedKmh > 14.f && TireSprayCooldown <= 0.f)
	{
		const float Loose = TireMix[0] * 1.0f + TireMix[1] * 0.85f + TireMix[3] * 0.35f;
		const float Demand = FMath::Clamp(ThrottleSmoothed * 0.65f + FMath::Abs(SlipAmount) * 0.07f + GetWheelSlipMax() * 0.55f, 0.f, 1.2f);
		if (Loose * Demand > 0.38f && FMath::FRand() < FMath::Clamp(Loose * Demand * 1.6f, 0.f, 0.9f))
		{
			TireSprayCooldown = FMath::FRandRange(0.16f, 0.42f);
			FuelAudio::Play2D(W, TEXT("SFX_Gravel_Spray"), FMath::Clamp(0.26f + 0.42f * Loose * Demand, 0.20f, 0.72f), 1.0f, 0.12f);
		}
	}

	// ── P80 风沙/雨滴击打车身循环（仅玩家车）：读取世界天气，按沙暴扬沙强度/降雨量 × 车速调制音量与音高 ──
	float SandI = 0.f, RainI = 0.f;
	if (W)
	{
		if (AFuelGameMode* WGM = W->GetAuthGameMode<AFuelGameMode>())
		{
			if (WGM->World)
			{
				SandI = WGM->World->GetSandstormIntensity();
				RainI = WGM->World->GetRainAmount();
			}
		}
	}
	const float SandBodyVol = bDrive ? FMath::Clamp(SandI * (0.22f + 0.58f * FMath::Clamp(SpeedFrac, 0.f, 1.f)), 0.f, 0.78f) : 0.f;
	const float RainBodyVol = bDrive ? FMath::Clamp(RainI * (0.34f + 0.32f * FMath::Clamp(SpeedFrac, 0.f, 1.f)), 0.f, 0.68f) : 0.f;
	FuelAudio::DriveLoop(SandBodyAudio, TEXT("SFX_BodySand"), SandBodyVol, FMath::Clamp(0.84f + 0.34f * SpeedFrac, 0.78f, 1.24f));
	FuelAudio::DriveLoop(RainBodyAudio, TEXT("SFX_BodyRain"), RainBodyVol, FMath::Clamp(0.90f + 0.24f * SpeedFrac, 0.84f, 1.20f));
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateDirt
// 作用：P80 车辆污渍系统（10Hz 更新，蒙尘/泥渍/水渍 0..1）：
//   - 蒙尘 DirtDust：沙暴扬沙 + 干燥路面（路外/沙地）车速与打滑累积；落地滞空后补一撮扬尘；下雨/湿润地面冲洗衰减；
//   - 泥渍 DirtMud：下雨或地面湿润时路外行驶/打滑/落地飞溅泥水累积；干地缓慢风干，雨天略被冲掉；
//   - 水渍 WaterStain：下雨时快速覆盖（雨量+全局湿润度），雨停后水膜/水痕缓慢蒸发（约 40s）；
//   - 仅变化 >0.004 才写 MID 参数，避免每帧 SET 开销；远景 AI 跳过写入（回到近景自动追上）。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateDirt(float Dt, bool bSkipApply)
{
	if (bShowroom)
	{
		// 展厅/车库展示车保持洁净，快速淡出污渍
		if (DirtDust > 0.f || DirtMud > 0.f || WaterStain > 0.f)
		{
			const float K = FMath::Clamp(Dt * 2.0f, 0.f, 1.f);
			DirtDust = FMath::Max(0.f, DirtDust - K);
			DirtMud = FMath::Max(0.f, DirtMud - K);
			WaterStain = FMath::Max(0.f, WaterStain - K);
			if (!bSkipApply) ApplyDirtToMIDs();
		}
		return;
	}
	DirtAccum += Dt;
	if (DirtAccum < 0.10f) return;
	const float StepDt = DirtAccum;
	DirtAccum = 0.f;

	float Rain = 0.f, Wet = 0.f, Sand = 0.f;
	if (UWorld* W = GetWorld())
	{
		if (AFuelGameMode* GM = W->GetAuthGameMode<AFuelGameMode>())
		{
			if (GM->World)
			{
				Rain = GM->World->GetRainAmount();
				Wet = GM->World->GetWetness();
				Sand = GM->World->GetSandstormIntensity();
			}
		}
	}
	const float PX = PosM.X * 100.f, PY = PosM.Y * 100.f;
	const bool bOffroad = FFuelTerrain::TrackMaskAt(PX, PY) < 0.55f;
	const float SpdN = FMath::Clamp(SpeedKmh / 160.f, 0.f, 1.5f);
	const float SlipN = FMath::Clamp((FMath::Abs(SlipAmount) + GetWheelSlipMax() * 3.f) / 8.f, 0.f, 1.f);
	const bool bWetGround = Rain > 0.04f || Wet > 0.15f;

	// 落地检测（10Hz 采样）：滞空 >0.15s 后接地 → 扬尘/泥水飞溅
	if (PrevDirtAirTime > 0.15f && AirTime < 0.01f && NumGrounded > 0)
	{
		const float ImpactK = FMath::Clamp(PrevDirtAirTime / 0.9f, 0.25f, 1.f);
		DirtDust = FMath::Min(1.f, DirtDust + 0.10f * ImpactK);
		if (bWetGround) DirtMud = FMath::Min(1.f, DirtMud + 0.14f * ImpactK);
		WaterStain = FMath::Min(1.f, WaterStain + 0.04f * ImpactK);
	}
	PrevDirtAirTime = AirTime;

	// 蒙尘：沙暴吹打 + 干燥路面行驶/打滑；雨天冲刷
	float DustGain = Sand * 0.030f;
	if (bOffroad) DustGain += 0.014f * SpdN + 0.028f * SlipN * SpdN;
	else DustGain += 0.004f * SpdN + 0.008f * SlipN * SpdN;
	DustGain -= Rain * 0.045f + Wet * 0.012f;
	DirtDust = FMath::Clamp(DirtDust + DustGain * StepDt, 0.f, 1.f);

	// 泥渍：湿地/雨天路外飞溅，干地缓慢风干
	float MudGain = 0.f;
	if (bWetGround)
	{
		const float WetK = FMath::Clamp(Rain + Wet * 0.7f, 0.f, 1.f);
		if (bOffroad) MudGain += (0.025f + 0.040f * SlipN + 0.018f * SpdN) * WetK;
		else MudGain += (0.006f + 0.012f * SlipN) * WetK * FMath::Clamp(SpdN, 0.f, 1.f);
		MudGain -= 0.006f * WetK; // 大雨把泥冲淡
	}
	else
	{
		MudGain -= 0.020f; // 干地风干
	}
	DirtMud = FMath::Clamp(DirtMud + MudGain * StepDt, 0.f, 1.f);

	// 水渍：下雨时快速覆盖，雨停后缓慢蒸发
	const float WaterTarget = FMath::Clamp(Rain * 1.15f + Wet * 0.30f, 0.f, 1.f);
	if (WaterTarget > WaterStain) WaterStain = FMath::FInterpTo(WaterStain, WaterTarget, StepDt, 3.5f);
	else WaterStain = FMath::Max(WaterTarget, WaterStain - StepDt * 0.025f);

	if (!bSkipApply) ApplyDirtToMIDs();
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::ApplyDirtToMIDs
// 作用：把蒙尘/泥渍/水渍写入车漆与车轮 MID（M_FuelVehiclePBR 专属参数），仅在变化超过阈值时 SET；
//   蒙尘颜色取当前地表色（偏暖）以贴合周围沙土，泥渍用深褐（材质默认 MudColor）。
// ----------------------------------------------------------------------------
void AFuelVehicle::ApplyDirtToMIDs()
{
	if (FMath::Abs(DirtDust - AppliedDirtDust) < 0.004f && FMath::Abs(DirtMud - AppliedDirtMud) < 0.004f && FMath::Abs(WaterStain - AppliedWaterStain) < 0.004f) return;
	AppliedDirtDust = DirtDust;
	AppliedDirtMud = DirtMud;
	AppliedWaterStain = WaterStain;
	// 蒙尘色：取当前位置地表色并收敛到暖中性（B≤G≤R），亮度略提，避免在盐碱/沥青上偏冷发灰
	const FLinearColor Gc = FFuelTerrain::ColorAt(PosM.X * 100.f, PosM.Y * 100.f);
	const float DR = FMath::Clamp(Gc.R * 1.35f, 0.30f, 0.70f);
	const float DG = FMath::Clamp(FMath::Min(Gc.G * 1.30f, DR * 1.02f), 0.24f, 0.58f);
	const float DB = FMath::Clamp(FMath::Min(Gc.B * 1.20f, DG * 0.92f), 0.16f, 0.42f);
	const FLinearColor DustCol(DR, DG, DB, 1.f);
	for (UMaterialInstanceDynamic* M : PaintMIDs)
	{
		if (!M) continue;
		M->SetScalarParameterValue(TEXT("DirtDust"), DirtDust);
		M->SetScalarParameterValue(TEXT("DirtMud"), DirtMud);
		M->SetScalarParameterValue(TEXT("WaterStain"), WaterStain);
		M->SetVectorParameterValue(TEXT("DustColor"), DustCol);
	}
	for (UMaterialInstanceDynamic* M : WheelMIDs)
	{
		if (!M) continue;
		M->SetScalarParameterValue(TEXT("DirtDust"), DirtDust);
		M->SetScalarParameterValue(TEXT("DirtMud"), FMath::Min(1.f, DirtMud * 1.20f));
		M->SetScalarParameterValue(TEXT("WaterStain"), WaterStain);
		M->SetVectorParameterValue(TEXT("DustColor"), DustCol);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateHeadlights
// 作用：按 AFuelGameMode::GetHeadlightFactor（0=白天无需开灯，1=夜晚/沙暴最暗，需最强灯光）设置左右大灯强度：
//   35000 + 160000×Factor（最亮 195000），使夜间/沙暴车灯明显可见、白天不过曝。
// ----------------------------------------------------------------------------
void AFuelVehicle::ToggleHeadlights()
{
	bHeadlightsOn = !bHeadlightsOn;
	// P92-2：强制失效缓存必须用远小于 0 的哨兵 —— 旧代码写 -1.f，而关灯目标强度正好是 0，IsNearlyEqual(0, -1, 1) 判为“相等”
	//   直接 return，SetIntensity(0) 从未执行，这就是“关不彻底/开关异常”的根因。
	LastHeadlightIntensity = -1.e9f;
	LastHeadlightEmissiveState = -1;
	UpdateHeadlights();
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Headlights %s"), bHeadlightsOn ? TEXT("ON") : TEXT("OFF"));
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateHeadlights
// 作用：按 AFuelGameMode::GetHeadlightFactor（0=白天无需开灯，1=夜晚/沙暴最暗，需最强灯光）设置左右大灯强度：
//   35000 + 160000×Factor（最亮 195000），使夜间/沙暴车灯明显可见、白天不过曝；P84 手动关闭时归零。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateHeadlights()
{
	float Factor = 0.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		Factor = GM->GetHeadlightFactor();
	}
	// ── 大灯强度随环境黑暗因子线性插值；P76-4：强度未变时跳过 SetIntensity（原每帧每车 2 次组件写回）──
	// ── P84：手动关闭时强度为 0，重新打开后按当前环境自动恢复 ──
	const float Intensity = bHeadlightsOn ? (35000.f + Factor * 160000.f) : 0.f;
	if (!FMath::IsNearlyEqual(Intensity, LastHeadlightIntensity, 1.f))
	{
		LastHeadlightIntensity = Intensity;
		// P92-2：关灯既要强度归零，也要隐藏灯光组件——UE 的 SetIntensity(0) 仍保留一盏零强度灯参与光源列表/局部阴影槽位，
		//   改 SetVisibility(false) 才真正从渲染端摘除；重新开灯时恢复可见并按当前环境黑暗度给强度。
		if (HeadlightL) { HeadlightL->SetIntensity(Intensity); HeadlightL->SetVisibility(bHeadlightsOn); }
		if (HeadlightR) { HeadlightR->SetIntensity(Intensity); HeadlightR->SetVisibility(bHeadlightsOn); }
	}
	// P92-2：灯罩自发光一并随开关切换 —— 之前只关聚光灯，车头灯罩/内建 PBR 自发光图集仍然亮着，所以看起来“关不彻底”
	const int8 EmState = bHeadlightsOn ? 1 : 0;
	if (EmState != LastHeadlightEmissiveState)
	{
		LastHeadlightEmissiveState = EmState;
		for (UMaterialInstanceDynamic* M : HeadlightLampMIDs)
		{
			if (M) M->SetScalarParameterValue(TEXT("EmissiveStrength"), bHeadlightsOn ? 9.f : 0.f);
		}
		if (BodyEmissiveMID) BodyEmissiveMID->SetScalarParameterValue(TEXT("EmissiveStrength"), bHeadlightsOn ? 6.f : 0.f);
	}
}
