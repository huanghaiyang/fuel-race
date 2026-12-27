// ============================================================================
// 文件：FuelAutoDemoTornado.cpp
// 所属模块：GameMode / 自动巡游实现 —— P52 龙卷风近距 QA 巡游（AutoMode 30 tornado）
// 文件职责：
//   - AutoDemoTornado（AutoMode=30）：在晴天沙盒（AFuelSandboxActor::InitSandbox，不叠加沙暴雾）里近距离观察龙卷风：
//     Phase0 开赛并传送到 SS2 22% 平地停车冻结、强制晴天（与 sandbox QA 同机位）；
//     Phase1 等 0.6s 相机稳定后取玩家相机位置/前向生成沙盒演员并 InitSandbox（支持环境变量 FR_QA_TW_DIST=<米> / FR_QA_TW_AZ=<度> /
//       FR_QA_TW_BIRTH=<秒> 把漏斗放到固定距离/偏角并改成形时长），随后用专用机位相机 SprayCam 接管视角并隐藏 HUD；
//     Phase2 宽景：相机固定在成形点后方 1.2×全高（≥120m）、右偏 26%、抬高 0.26×全高，注视 0.40×全高（整根漏斗入画、机位全程不动，
//       便于看清“由小变大”），按出生进度截 Tornado_01..08（0.8s / 22% / 42% / 60% / 78% / 92% / 刚长成+1s / +3.5s），
//       每次截图输出 [FR-SANDBOX] 诊断（grow/R0/H/windK/debris）与 TornadoQA 行；
//     Phase3 近景：相机贴近漏斗基部外侧的 3 个机位（右前 3/4、左侧稍远、右后低机位掠地），各停约 1.8s 截 Tornado_09..11
//       （看基部碎屑裙、草/石子绕漏斗旋转、壳体/尘绳随地面环境的颜色）；机位以龙卷风“当前”位置实时跟随；
//     Phase4 收尾：停 1.0s 输出最终诊断与帧统计后退出。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/HUD.h"

// ----------------------------------------------------------------------------
// 函数：AutoDemoTornado（AutoMode=30 tornado）—— P52 龙卷风近距 QA 巡游（流程详见文件头）。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoTornado(float Dt)
{
	// ── 静态状态：帧时间采样 + QA 相机取景参数（跨帧保留）──
	static TArray<double> TwFrameMs;
	static FVector2D TwAnchor = FVector2D::ZeroVector;
	static float TwBaseZ = 0.f, TwFullH = 48000.f, TwWideDist = 57600.f, TwWideElev = 12480.f, TwWideLookZ = 19200.f, TwBirthDur = 18.f;
	static FVector TwFwd = FVector::ForwardVector, TwRight = FVector::RightVector;
	static int32 TwCloseIdx = 0;

	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		TwFrameMs.Reset(); TwCloseIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;

	if (AutoPhase == 0)
	{
		// ── 传送到 SS2 22% 处平地停车（与 sandbox QA 相同取景地），强制晴天 ──
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.22f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->ClearScriptedInput();
		Player->SetFrozen(true);
		Player->SetAutoPilot(false);
		Player->SetControlsEnabled(false);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		World->SetCheckpointMarker(SelectedEvent, FFuelTracks::GateControl(0, 1), true);
		World->SetWeather(EFuelWeather::Clear, true);
		AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] TornadoQA start pos=(%.0f,%.0f,%.0f)"), P.X, P.Y, P.Z);
		return;
	}
	AutoStageTime += Dt;

	if (AutoPhase == 1 && AutoStageTime >= 0.6f)
	{
		// ── 相机已停在车后：取玩家相机位置/朝向，生成沙盒演员并 InitSandbox（内部读取 FR_QA_TW_* 环境变量）──
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.22f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		FVector CamLoc = P, CamFwd = Dir;
		if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			CamLoc = PCM->GetCameraLocation();
			CamFwd = PCM->GetCameraRotation().Vector();
		}
		FVector F(CamFwd.X, CamFwd.Y, 0.f);
		if (!F.Normalize()) F = Dir;
		TwFwd = F;
		TwRight = FVector::CrossProduct(FVector::UpVector, F).GetSafeNormal();
		FActorSpawnParameters Sp2;
		Sp2.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SandboxActor = GetWorld()->SpawnActor<AFuelSandboxActor>(AFuelSandboxActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp2);
		if (SandboxActor) SandboxActor->InitSandbox(CamLoc, CamFwd);
		// ── 专用机位相机接管视角并隐藏 HUD（复用 SprayCam 成员，与 AutoMode 21 不同时运行）──
		APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
		if (!SprayCam)
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SprayCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), CamLoc, FRotator::ZeroRotator, SP);
		}
		if (SprayCam && PC)
		{
			PC->SetViewTarget(SprayCam);
			if (AHUD* H = PC->GetHUD()) H->bShowHUD = false;
		}
		TwAnchor = SandboxActor ? SandboxActor->GetTornadoXY() : FVector2D(CamLoc.X, CamLoc.Y);
		TwBaseZ = SandboxActor ? SandboxActor->GetTornadoBaseZ() : P.Z;
		TwFullH = SandboxActor ? SandboxActor->GetTornadoFullHeightCm() : 48000.f;
		TwBirthDur = SandboxActor ? SandboxActor->GetTornadoBirthDur() : 18.f;
		// 宽景取景：机位在成形点后方 1.2×全高（≥120m）、右偏 26%、抬高 0.26×全高，注视 0.40×全高
		TwWideDist = FMath::Max(12000.f, TwFullH * 1.20f);
		TwWideElev = TwFullH * 0.26f;
		TwWideLookZ = TwFullH * 0.40f;
		TwCloseIdx = 0;
		AutoPhase = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] TornadoQA initialized anchor=(%.0f,%.0f) baseZ=%.0f fullH=%.0f wideDist=%.0f birth=%.1fs debris=%d"),
			TwAnchor.X, TwAnchor.Y, TwBaseZ, TwFullH, TwWideDist, TwBirthDur, SandboxActor ? SandboxActor->GetTornadoDebrisCount() : 0);
		return;
	}
	if (AutoPhase < 2 || !SandboxActor || !SprayCam) return;
	if (AutoStageTime > 1.0f) TwFrameMs.Add((double)Dt * 1000.0);

	// ── Phase 2 宽景：固定机位，按出生进度截 Tornado_01..08（覆盖“由小变大”全过程）──
	if (AutoPhase == 2)
	{
		const FVector Anchor(TwAnchor.X, TwAnchor.Y, TwBaseZ);
		const FVector CamPos = Anchor - TwFwd * TwWideDist + TwRight * (TwWideDist * 0.26f) + FVector(0.f, 0.f, TwWideElev);
		const FVector LookAt = Anchor + FVector(0.f, 0.f, TwWideLookZ);
		SprayCam->SetActorLocationAndRotation(CamPos, (LookAt - CamPos).Rotation());
		const float D = TwBirthDur;
		const float ShotT[8] = { 0.8f, D * 0.22f, D * 0.42f, D * 0.60f, D * 0.78f, D * 0.92f, D + 1.0f, D + 3.5f };
		if (AutoShotIdx < 8 && AutoStageTime >= ShotT[AutoShotIdx])
		{
			SandboxActor->LogDiag(*FString::Printf(TEXT("tornado wide t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] TornadoQA shot=%d t=%.1f grow=%.3f R0=%.0f H=%.0f windK=%.2f"),
				AutoShotIdx + 1, AutoStageTime, SandboxActor->GetTornadoGrow(), SandboxActor->GetTornadoR0Cm(), SandboxActor->GetTornadoHeightCm(), SandboxActor->GetTornadoWindK());
			TakeShot(FString::Printf(TEXT("Tornado_%02d"), AutoShotIdx + 1));
			++AutoShotIdx;
			if (AutoShotIdx == 8)
			{
				AutoPhase = 3; AutoStageTime = 0.f; TwCloseIdx = 0;
			}
		}
		return;
	}

	// ── Phase 3 近景：基部外侧 3 个实时跟随机位（右前 3/4 / 左侧稍远 / 右后掠地低机位），各停约 1.8s 截 Tornado_09..11 ──
	if (AutoPhase == 3)
	{
		// 机位表：距离（×全尺寸 R0）、方位角（相对视线方向，右转为正，度）、抬高（×全高）、注视高度（×全高）
		static const float DistK[3] = { 1.70f, 2.60f, 1.35f };
		static const float AzDeg[3] = { 26.f, -32.f, 64.f };
		static const float ElevK[3] = { 0.055f, 0.085f, 0.040f };
		static const float LookK[3] = { 0.075f, 0.150f, 0.048f };
		const int32 CI = FMath::Clamp(TwCloseIdx, 0, 2);
		// 机位以龙卷风“当前”位置实时跟随（成形后它已开始漫游）
		const FVector2D Txy = SandboxActor->GetTornadoXY();
		const float Bz = SandboxActor->GetTornadoBaseZ();
		const float R0Full = TwFullH * 5500.f / 48000.f; // 全尺寸特征半径（55m × 强模式倍率）
		const float Az = FMath::DegreesToRadians(AzDeg[CI]);
		const float Ca = FMath::Cos(Az), Sa = FMath::Sin(Az);
		const FVector2D DirXY(TwFwd.X * Ca + TwRight.X * Sa, TwFwd.Y * Ca + TwRight.Y * Sa);
		const float Dist = FMath::Max(6000.f, DistK[CI] * R0Full);
		const FVector CamPos(Txy.X + DirXY.X * Dist, Txy.Y + DirXY.Y * Dist, Bz + ElevK[CI] * TwFullH);
		const FVector LookAt(Txy.X, Txy.Y, Bz + LookK[CI] * TwFullH);
		SprayCam->SetActorLocationAndRotation(CamPos, (LookAt - CamPos).Rotation());
		const float ShotT[3] = { 0.5f, 2.3f, 4.1f };
		if (TwCloseIdx < 3 && AutoStageTime >= ShotT[TwCloseIdx])
		{
			SandboxActor->LogDiag(*FString::Printf(TEXT("tornado close t=%.1f shot=%d"), AutoStageTime, 9 + TwCloseIdx));
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] TornadoQA shot=%d (close %d) t=%.1f camDist=%.0f grow=%.3f R0=%.0f H=%.0f"),
				9 + TwCloseIdx, TwCloseIdx + 1, AutoStageTime, Dist, SandboxActor->GetTornadoGrow(), SandboxActor->GetTornadoR0Cm(), SandboxActor->GetTornadoHeightCm());
			TakeShot(FString::Printf(TEXT("Tornado_%02d"), 9 + TwCloseIdx));
			++TwCloseIdx;
			if (TwCloseIdx == 3)
			{
				AutoPhase = 4; AutoStageTime = 0.f;
			}
		}
		return;
	}

	// ── Phase 4 收尾：停 1.0s 输出最终诊断与帧统计并退出 ──
	if (AutoPhase == 4 && AutoStageTime >= 1.0f)
	{
		SandboxActor->LogDiag(TEXT("tornado final"));
		if (TwFrameMs.Num() > 1)
		{
			double Sum = 0.0, Peak = 0.0;
			for (double V : TwFrameMs) { Sum += V; Peak = FMath::Max(Peak, V); }
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] TornadoQA frames=%d avgFrameMs=%.2f avgFps=%.1f worstFrameMs=%.2f"),
				TwFrameMs.Num(), Sum / TwFrameMs.Num(), 1000.0 / FMath::Max(0.01, Sum / TwFrameMs.Num()), Peak);
		}
		ExitAutoDemo();
	}
}