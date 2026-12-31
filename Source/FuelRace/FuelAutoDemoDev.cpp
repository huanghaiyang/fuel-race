// ============================================================================
// 文件：FuelAutoDemoDev.cpp
// 所属模块：GameMode / 自动巡游实现（P90 开发者模式 QA：AutoMode=36 dev）
// 文件职责：
//   - AutoDemoDev（-AutoDemo -AutoMode=dev [-Cell=AJ23] [-DevDataFile=<json>] [-AutoShotDir=...]）：
//       Stage 0：StartEvent(0) 并冻结玩家车；
//       Stage 1：等 Flow==Racing 后把车贴地放到 -Cell 指定网格中心（默认 A1）→ FuelDev(1) 进入自由相机；
//       Stage 2：稳定 0.8s 截 Dev_01_FreeCam（验证开发者 HUD/准星/已有标记显示），记录起始相机位姿并注入合成输入
//                （前进 1 + 上升 0.35 + 偏航 18°/s）；
//       Stage 3：1.0s 后校验相机位移/转向，停止合成输入 → FuelDevMark("QA 自动标记：...") 添加标记并打印数量/数据文件；
//       Stage 4：稳定 0.7s → 校验标记自动截图文件已落盘 → 截 Dev_02_Marker（验证世界标记 + 选中详情卡）；
//       Stage 5：FuelDevGoto(刚添加的标记 id) 跳回保存机位并验证相机回到标记相机位附近；
//       Stage 6：FuelDev(0) 退出开发者模式并记录 active=0 / 标记数 / 数据文件存在；
//       Stage 7：稳定 0.7s 截 Dev_03_AfterExit（验证 ViewTarget 恢复为玩家车、常规 HUD 恢复）；
//       Stage 8：输出汇总日志后 ExitAutoDemo。
//   - 用独立 -DevDataFile= 跑两次：第二次启动日志应加载到第一次保存的标记，验证跨进程落盘。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelPlayerController.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"

// ----------------------------------------------------------------------------
// 函数：AutoDemoDev（P90，AutoMode=36 dev）—— 开发者模式自由相机漫游 / 问题标记 / JSON 落盘 / 退出恢复 QA（详见文件头）
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoDev(float Dt)
{
	static FVector QaStartLoc = FVector::ZeroVector;
	static FRotator QaStartRot = FRotator::ZeroRotator;
	static int32 QaNewMarkerId = 0;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (Player)
		{
			Player->SetAutoPilot(false);
			Player->SetControlsEnabled(false);
			Player->SetFrozen(true);
		}
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0;
		UE_LOG(LogTemp, Display, TEXT("[P90QA] AutoDemoDev start cell=%s"), *AutoCellName);
		return;
	}

	UWorld* W = GetWorld();
	AFuelPlayerController* PC = W ? Cast<AFuelPlayerController>(W->GetFirstPlayerController()) : nullptr;
	if (!PC)
	{
		UE_LOG(LogTemp, Error, TEXT("[P90QA] AutoDemoDev: no AFuelPlayerController"));
		ExitAutoDemo();
		return;
	}

	// Stage 1：等开赛完成 → 第 1 步把车放到指定 QA 网格中心；等 0.35s 让车辆相机/PlayerCameraManager 刷新后再进入开发者模式
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing || !Player) return;
		if (AutoShotIdx == 0)
		{
			float CX = 0.f, CY = 0.f;
			if (FFuelTerrain::SinaiGridCenterCm(AutoCellName, CX, CY))
			{
				FVector Dir(1.f, 0.f, 0.f);
				if (AutoCellYaw != 0.f) Dir = FRotator(0.f, AutoCellYaw, 0.f).RotateVector(Dir);
				int32 NearStage = 0;
				float NearDist = 0.f;
				FFuelTerrain::SinaiNearest(CX, CY, NearStage, NearDist);
				Player->PlaceOnGround(CX, CY, Dir, true);
				Player->RaceSeq = NearStage;
				Player->FlipTimer = 0.f;
				Player->StuckTimer = 0.f;
				UE_LOG(LogTemp, Display, TEXT("[P90QA] placed at cell=%s pos=(%.0f,%.0f,%.0f) stage=%d"),
					*AutoCellName, CX, CY, FFuelTerrain::HeightCm(CX, CY), NearStage + 1);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[P90QA] bad -Cell=%s, skip teleport"), *AutoCellName);
			}
			AutoShotIdx = 1;
			AutoStageTime = 0.f;
			return;
		}
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.35f)
		{
			PC->FuelDev(1);
			UE_LOG(LogTemp, Display, TEXT("[P90QA] dev enter active=%d markers=%d file=%s"),
				PC->IsDevModeActive() ? 1 : 0, PC->GetDevMarkerCount(), *PC->GetDevDataFile());
			AutoStage = 2;
			AutoStageTime = 0.f;
		}
		return;
	}

	AutoStageTime += Dt;

	// Stage 2：稳定 0.8s → 截 Dev_01_FreeCam → 记录起始位姿 → 注入移动/转向输入
	if (AutoStage == 2)
	{
		if (!PC->IsDevModeActive())
		{
			UE_LOG(LogTemp, Error, TEXT("[P90QA] dev mode failed to activate"));
			ExitAutoDemo();
			return;
		}
		if (AutoStageTime >= 0.8f)
		{
			QaStartLoc = PC->GetDevCamLoc();
			QaStartRot = PC->GetDevCamRot();
			TakeShot(TEXT("Dev_01_FreeCam"));
			UE_LOG(LogTemp, Display, TEXT("[P90QA] freecam start loc=(%.0f,%.0f,%.0f) yaw=%.1f pitch=%.1f"),
				QaStartLoc.X, QaStartLoc.Y, QaStartLoc.Z, QaStartRot.Yaw, QaStartRot.Pitch);
			PC->DevSetSyntheticInput(1.f, 0.f, 0.35f, 18.f, 0.f);
			AutoStage = 3;
			AutoStageTime = 0.f;
		}
		return;
	}

	// Stage 3：漫游 1.0s → 校验位移/偏航 → 停输入 → 添加问题标记
	if (AutoStage == 3)
	{
		if (AutoStageTime >= 1.0f)
		{
			PC->DevSetSyntheticInput(0.f, 0.f, 0.f, 0.f, 0.f);
			const FVector EndLoc = PC->GetDevCamLoc();
			const FRotator EndRot = PC->GetDevCamRot();
			const float MovedM = (float)FVector::Dist(QaStartLoc, EndLoc) * 0.01f;
			const float YawDelta = EndRot.Yaw - QaStartRot.Yaw;
			UE_LOG(LogTemp, Display, TEXT("[P90QA] freecam moved %.1f m yawDelta=%.1f deg end=(%.0f,%.0f,%.0f)"),
				MovedM, YawDelta, EndLoc.X, EndLoc.Y, EndLoc.Z);
			if (MovedM < 3.f || FMath::Abs(YawDelta) < 3.f)
			{
				UE_LOG(LogTemp, Error, TEXT("[P90QA] freecam did not respond to synthetic input (moved=%.2fm yawDelta=%.2f)"), MovedM, YawDelta);
			}
			const int32 Before = PC->GetDevMarkerCount();
			PC->FuelDevMark(FText::FromString(TEXT("QA 自动标记：检查此处贴图接缝与地形过渡")).ToString());
			const int32 After = PC->GetDevMarkerCount();
			QaNewMarkerId = After > 0 ? PC->GetDevMarkers().Last().Id : 0;
			UE_LOG(LogTemp, Display, TEXT("[P90QA] marker added before=%d after=%d newId=%d file=%s exists=%d"),
				Before, After, QaNewMarkerId, *PC->GetDevDataFile(), IFileManager::Get().FileExists(*PC->GetDevDataFile()) ? 1 : 0);
			if (After != Before + 1)
			{
				UE_LOG(LogTemp, Error, TEXT("[P90QA] marker add failed (before=%d after=%d)"), Before, After);
			}
			AutoStage = 4;
			AutoStageTime = 0.f;
		}
		return;
	}

	// Stage 4：稳定 0.7s → 校验标记自动截图已落盘 → 截 Dev_02_Marker（世界标记 + 选中详情卡）
	if (AutoStage == 4)
	{
		if (AutoStageTime >= 0.7f)
		{
			if (PC->GetDevMarkerCount() > 0)
			{
				const FFuelDevMarker& LastM = PC->GetDevMarkers().Last();
				const bool bShotExists = !LastM.Shot.IsEmpty() && IFileManager::Get().FileExists(*LastM.Shot);
				UE_LOG(LogTemp, Display, TEXT("[P90QA] marker #%d auto shot exists=%d path=%s"), LastM.Id, bShotExists ? 1 : 0, *LastM.Shot);
				if (!bShotExists)
				{
					UE_LOG(LogTemp, Error, TEXT("[P90QA] marker auto screenshot missing: %s"), *LastM.Shot);
				}
			}
			TakeShot(TEXT("Dev_02_Marker"));
			AutoStage = 5;
			AutoStageTime = 0.f;
		}
		return;
	}

	// Stage 5：跳转到刚添加的标记机位，验证相机回到保存机位附近
	if (AutoStage == 5)
	{
		if (AutoStageTime >= 0.3f)
		{
			if (PC->GetDevMarkerCount() > 0)
			{
				FVector ExpectedCam = FVector::ZeroVector;
				for (const FFuelDevMarker& M : PC->GetDevMarkers())
				{
					if (M.Id == QaNewMarkerId) { ExpectedCam = M.CamPos; break; }
				}
				PC->FuelDevGoto(QaNewMarkerId);
				const float CamErrM = (float)FVector::Dist(PC->GetDevCamLoc(), ExpectedCam) * 0.01f;
				UE_LOG(LogTemp, Display, TEXT("[P90QA] goto marker #%d camErr=%.2f m selected=%d"), QaNewMarkerId, CamErrM, PC->GetDevSelectedMarker());
				if (CamErrM > 1.0f)
				{
					UE_LOG(LogTemp, Error, TEXT("[P90QA] goto marker camera mismatch (err=%.2f m)"), CamErrM);
				}
			}
			AutoStage = 6;
			AutoStageTime = 0.f;
		}
		return;
	}

	// Stage 6：退出开发者模式（应恢复玩家车 ViewTarget 并保存）
	if (AutoStage == 6)
	{
		if (AutoStageTime >= 0.4f)
		{
			PC->FuelDev(0);
			UE_LOG(LogTemp, Display, TEXT("[P90QA] dev exit active=%d markers=%d file=%s exists=%d"),
				PC->IsDevModeActive() ? 1 : 0, PC->GetDevMarkerCount(), *PC->GetDevDataFile(), IFileManager::Get().FileExists(*PC->GetDevDataFile()) ? 1 : 0);
			if (PC->IsDevModeActive())
			{
				UE_LOG(LogTemp, Error, TEXT("[P90QA] dev mode did not exit"));
			}
			AutoStage = 7;
			AutoStageTime = 0.f;
		}
		return;
	}

	// Stage 7：稳定 0.7s → 截 Dev_03_AfterExit（常规 HUD + 车辆相机恢复）
	if (AutoStage == 7)
	{
		if (AutoStageTime >= 0.7f)
		{
			TakeShot(TEXT("Dev_03_AfterExit"));
			AutoStage = 8;
			AutoStageTime = 0.f;
		}
		return;
	}

	// Stage 8：汇总并退出
	if (AutoStage == 8)
	{
		if (AutoStageTime >= 0.7f)
		{
			UE_LOG(LogTemp, Display, TEXT("[P90QA] dev done markers=%d active=%d file=%s"), PC->GetDevMarkerCount(), PC->IsDevModeActive() ? 1 : 0, *PC->GetDevDataFile());
			AutoShotIdx = 0;
			ExitAutoDemo();
		}
		return;
	}
}
