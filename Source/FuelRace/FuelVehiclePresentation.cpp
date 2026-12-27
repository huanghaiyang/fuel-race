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
void AFuelVehicle::UpdateVisuals(float Dt)
{
	if (bFrozen && !bShowroom) { SteerAngleRad = 0.f; }
	const FVehicleSpec& Spec = GetSpec();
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

	// ── P49：推进两片后轮软体挡泥板（气动/惯性/约束/碰撞 → 写回网格）──
	UpdateMudflaps(Dt);
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateCamera
// 作用：每帧更新车辆自带相机（详见文件头三类镜头说明）：展厅环绕 / 引擎盖 / P23 刚性追尾（无前后晃动、地形避障抬升、
//   右摇杆偏航、速度/氮气/落地/撞击抖动且 P28 总量减半）；最终写 CameraComp 世界位置旋转与 FOV，清 bSnapCamera。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateCamera(float Dt)
{
	if (!CameraComp) return;
	const FVector CarPosCm = PosM * 100.f;
	float FOV = 74.f;
	FVector CamPos, CamTarget;
	const float GZCar = FFuelTerrain::HeightCm(CarPosCm.X, CarPosCm.Y);

	// ── 展厅/车库镜头：环绕车体（车库 UI 中为小幅摆动 0.62±0.32rad，普通展示匀速转动），半径 760/890cm、高 150/225cm，FOV 52，始终高于地形+120cm ──
	if (bShowroom)
	{
		const float Ang = bGarageOrbit ? (0.62f + 0.32f * FMath::Sin(ShowroomTime * 0.38f)) : (0.72f + ShowroomTime * 0.055f);
		const float Radius = bGarageOrbit ? 760.f : 890.f;
		const float Height = bGarageOrbit ? 150.f : 225.f;
		const float CarGround = GZCar;
		const FVector Pivot(CarPosCm.X, CarPosCm.Y, CarGround + 72.f);
		CamPos = Pivot + FVector(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius, Height);
		CamPos.Z = FMath::Max(CamPos.Z, FFuelTerrain::HeightCm(CamPos.X, CamPos.Y) + 120.f);
		CamTarget = Pivot + FVector(0.f, 0.f, 8.f);
		FOV = 52.f;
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
		// ---- P23 chase camera: RIGIDLY attached to the car so accelerating / braking can never pump the view
		// fore and aft.  (The old world-space VInterpTo lagged behind the accelerating car, the car slid forward in
		// frame, then the lagged camera overshot when the car braked -> the "camera rocks back and forth" bug.)
		// Only the orbit yaw (swinging in behind the car), the vertical body height and the terrain clearance are
		// smoothed; XY follows the chassis with zero lag.
		// ── P23 追尾相机（刚性挂车）：XY 零滞后跟随底盘，只平滑环绕偏航、垂直锚点高度与地形避障；距离/高度/前视点随镜头模式（远/近）与速度占比 0..1.15 变化；FOV=TunedFOV-6/-15+速度×6+氮气9（P1 可调 FOV，默认 82 与原 76/67 一致）──
		const float TopMs = FMath::Max(GetSpec().TopSpeed * Tuning.TopSpeed, 1.f);
		const float Speed = VelM.Size();
		const float SpeedFrac = FMath::Clamp(Speed / TopMs, 0.f, 1.15f);
		const float Dist = (CameraMode == 0 ? 830.f : 1250.f) + SpeedFrac * 120.f;
		const float Height = CameraMode == 0 ? 305.f : 480.f;
		const float Ahead = CameraMode == 0 ? 440.f : 220.f;
		// P1: player-tunable FOV (default 82 reproduces the original 76 / 67 chase framing exactly).
		FOV = (CameraMode == 0 ? TunedFOV - 6.f : TunedFOV - 15.f) + SpeedFrac * 6.f + (bBoosting ? 9.f : 0.f);

		FVector Heading = GetForward2D();
		// ── 高速前进时航向混合 22% 实际速度方向（漂移时镜头略微跟随滑行方向）──
		if (Speed > 5.f && ForwardSpeed > 0.f)
		{
			Heading = (Heading * 0.78f + VelM.GetSafeNormal2D() * 0.22f).GetSafeNormal();
		}
		// ── 目标偏航 = 航向偏航 + 右摇杆视角偏航；首次/瞬切（bSnap）直接对齐，否则偏航 4.6/s、高度锚点 12/s 指数平滑 ──
		const float TargetYaw = FMath::Atan2(Heading.Y, Heading.X) + FMath::DegreesToRadians(CamLookYawDeg);
		const bool bSnap = !bHasCamState || bSnapCamera;
		if (bSnap)
		{
			CamYawSmoothed = TargetYaw;
			CamAnchorZ = CarPosCm.Z;
			CamLiftCm = 0.f;
		}
		else
		{
			const float DeltaYaw = FMath::FindDeltaAngleRadians(CamYawSmoothed, TargetYaw);
			CamYawSmoothed += DeltaYaw * (1.f - FMath::Exp(-4.6f * Dt));
			CamAnchorZ = FMath::Lerp(CamAnchorZ, CarPosCm.Z, 1.f - FMath::Exp(-12.f * Dt));
		}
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
// 作用：按帧刷新车辆三个 2D 音频组件（仅玩家车出声，AI 车静音）：引擎音量/音高随油门平滑与 EngineRPM；风噪随速度平方；
//   氮气仅在激活时 0.48 音量；音量低于阈值时停止发声（只把音量设 0），首次需要时再 Play。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateAudio(float Dt)
{
	if (!bAudioReady) return;
	const bool bPlayer = !bAIControlled;
	const float SpeedFrac = FMath::Clamp(SpeedKmh / FMath::Max(GetSpec().TopSpeed * 3.6f, 1.f), 0.f, 1.2f);
	// ── 引擎音量：玩家车展厅 0.10、行驶 0.30+0.20×油门平滑；AI 车 0 ──
	const float EngVol = bPlayer ? (bShowroom ? 0.10f : 0.30f + ThrottleSmoothed * 0.20f) : 0.f;
	if (EngineAudio && EngineAudio->Sound)
	{
		if (EngVol > 0.005f)
		{
			if (!EngineAudio->IsPlaying()) EngineAudio->Play();
			EngineAudio->SetVolumeMultiplier(EngVol);
			// P23: pitch follows the gearbox rpm (saw-tooth across each up-shift) plus a touch of road speed.
			// ── P23 引擎音高：跟随档位转速（每次升档锯齿回落的换挡感）+ 路速占比 + 氮气微升，夹 0.45..1.85 ──
			const float Pitch = 0.50f + EngineRPM * 0.52f + SpeedFrac * 0.22f + (bBoosting ? 0.09f : 0.f);
			EngineAudio->SetPitchMultiplier(FMath::Clamp(Pitch, 0.45f, 1.85f));
		}
		else if (EngineAudio->IsPlaying())
		{
			EngineAudio->SetVolumeMultiplier(0.f);
		}
	}

	// ── 风噪：速度占比平方×0.42 + 腾空>0.1s 加 0.10（上限 0.55），音高 0.8+0.4×速度占比 ──
	const float WindVol = (bPlayer && !bShowroom) ? FMath::Clamp(SpeedFrac * SpeedFrac * 0.42f + (AirTime > 0.1f ? 0.10f : 0.f), 0.f, 0.55f) : 0.f;
	if (WindAudio && WindAudio->Sound)
	{
		if (WindVol > 0.01f)
		{
			if (!WindAudio->IsPlaying()) WindAudio->Play();
			WindAudio->SetVolumeMultiplier(WindVol);
			WindAudio->SetPitchMultiplier(0.8f + SpeedFrac * 0.4f);
		}
		else if (WindAudio->IsPlaying()) WindAudio->SetVolumeMultiplier(0.f);
	}

	// ── 氮气音效：仅玩家车氮气激活且非展厅时 0.48，音高 0.95+0.25×速度占比 ──
	const float BoostVol = (bPlayer && bBoosting && !bShowroom) ? 0.48f : 0.f;
	if (BoostAudio && BoostAudio->Sound)
	{
		if (BoostVol > 0.01f)
		{
			if (!BoostAudio->IsPlaying()) BoostAudio->Play();
			BoostAudio->SetVolumeMultiplier(BoostVol);
			BoostAudio->SetPitchMultiplier(0.95f + SpeedFrac * 0.25f);
		}
		else if (BoostAudio->IsPlaying()) BoostAudio->SetVolumeMultiplier(0.f);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::UpdateHeadlights
// 作用：按 AFuelGameMode::GetHeadlightFactor（0=白天无需开灯，1=夜晚/沙暴最暗，需最强灯光）设置左右大灯强度：
//   35000 + 160000×Factor（最亮 195000），使夜间/沙暴车灯明显可见、白天不过曝。
// ----------------------------------------------------------------------------
void AFuelVehicle::UpdateHeadlights()
{
	float Factor = 0.f;
	if (AFuelGameMode* GM = GetWorld()->GetAuthGameMode<AFuelGameMode>())
	{
		Factor = GM->GetHeadlightFactor();
	}
	// ── 大灯强度随环境黑暗因子线性插值 ──
	const float Intensity = 35000.f + Factor * 160000.f;
	if (HeadlightL) HeadlightL->SetIntensity(Intensity);
	if (HeadlightR) HeadlightR->SetIntensity(Intensity);
}
