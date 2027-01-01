// ============================================================================
// 文件：FuelGameModeAutoDemo.cpp
// 所属模块：GameMode / 自动巡游调度（-AutoDemo 截图与 QA 巡游的总入口）
// 文件职责：
//   - TakeShot：请求引擎截图：路径 = AutoShotDir/<Name>.png（自动创建目录），异步写入（show UI=false），并记录日志（含当前流程/页面/比赛用时）。
//   - ExitAutoDemo：记录总截图数并请求干净退出进程（RequestExit(false)），供自动巡游收尾。
//   - TickAutoDemo：自动巡游总调度：按 -AutoMode 编号把每帧 Tick 分发到 P17 拆分后的各巡游实现（定义在 FuelAutoDemoMenu.cpp /
//     FuelAutoDemoDrive.cpp / FuelAutoDemoMisc.cpp）：20=车库2(P16)、16=延迟加载 boot(P5)、12=性能、8=碰撞球形(collision?)、11=QA 网格单元、
//     15=菜单巡游、5=UI+手柄、9=沙暴、10=沙盒、13=40km 全景、1=驾驶截图、6=俯仰、7=撞击、3=西奈驾驶、14=昼夜循环、23=天体(P27)、
//     17=风场(P6)、4=拍照、18=摆件、19=HUD(P15)、21=车轮抛射(P19)、22=FH 散布探针(P21)、2=自由驾驶；未指定或未知编号走默认巡游
//     AutoDemoDefault（旧式 1 号驾驶巡游等）。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/HUD.h"
// P5 loading pipeline
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetCompilingManager.h"
#include "StaticMeshCompiler.h"
#include "TextureCompiler.h"
#include "ShaderCompiler.h"
// P7 strict entry gate
#include "ContentStreaming.h"
#include "ShaderPipelineCache.h"
#include "FuelGameModeLocal.h"
#include "FuelAutoDemoPad.h"


// ---------------------------------------------------------------------------------------------
// Automated capture / QA tour (-AutoDemo [-AutoMode=race|free] [-AutoEvent=N] [-AutoShotDir=...])
// ---------------------------------------------------------------------------------------------

// 函数：TakeShot —— 向引擎请求截图到 AutoShotDir/<Name>.png（自动创建目录、不带 UI），并打印日志（流程/页面/比赛用时）──
void AFuelGameMode::TakeShot(const FString& Name)
{
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(AutoShotDir, Name + TEXT(".png")));
	IFileManager::Get().MakeDirectory(*AutoShotDir, true);
	FScreenshotRequest::RequestScreenshot(Path, true, false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Screenshot requested: %s (flow=%d page=%d t=%.2f)"), *Path, (int32)Flow, (int32)Page, RaceTime);
}

// 函数：ExitAutoDemo —— 自动巡游收尾：打印总截图数并退出进程 ──
void AFuelGameMode::ExitAutoDemo()
{
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] AutoDemo finished, exiting. shots=%d"), AutoShotIdx);
	FPlatformMisc::RequestExit(false);
}


// ----------------------------------------------------------------------------
// 函数：AutoDemoGarage（P84-12，AutoMode=35 garage）—— 独立室内车房加载路径 QA：
//   标题无世界（构造器已跳过 immediate world build）→ BeginLoading(Garage) → 加载完成进车库页（应只构建 AFuelGarageScene + 玩家车），
//   等画面稳定后截 Garage_01（原车原色）→ 切颜色截 Garage_02 → 切车辆截 Garage_03 → 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoGarage(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0;
		GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : 0;
		GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : 0;
		// QA hook: FR_QA_VEH=<idx> forces the showroom vehicle (P86 pack car inspection)
		const FString QaVeh = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_VEH"));
		if (!QaVeh.IsEmpty()) { GarageVehicle = FMath::Clamp(FCString::Atoi(*QaVeh), 0, FFuelVehicles::Count() - 1); GarageColor = 0; }
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] GARAGE QA start: world=%d player=%d (expect 0/0 before load)"), World ? 1 : 0, Player ? 1 : 0);
		BeginLoading(EFuelLoadTarget::Garage);
		return;
	}
	AutoStageTime += Dt;
	// Stage 3: after the garage shots, verify the real exit path Garage -> Event loading -> race (world built, AI grid cars, garage hidden).
	if (AutoStage == 3)
	{
		if (Flow == EFuelFlow::Loading) return;
		if (Flow == EFuelFlow::Countdown || Flow == EFuelFlow::Racing)
		{
			if (AutoShotIdx == 6 && AutoStageTime >= 1.2f)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] GARAGE QA -> race: flow=%d world=%d garageActive=%d ai=%d player=%d"),
					(int32)Flow, World ? 1 : 0, bGarageSceneActive ? 1 : 0, AIVehicles.Num(), Player ? 1 : 0);
				TakeShot(TEXT("Garage_04_ToRace"));
				++AutoShotIdx;
			}
			else if (AutoShotIdx >= 7 && AutoStageTime >= 2.2f) { ExitAutoDemo(); }
		}
		return;
	}
	if (Flow == EFuelFlow::Loading) return;
	if (Flow != EFuelFlow::Menu || Page != EFuelPage::Garage) return;
	if (AutoStage == 1)
	{
		AutoStage = 2;
		AutoStageTime = 0.f;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] GARAGE QA ready: world=%d garageScene=%d garageActive=%d player=%d"),
			World ? 1 : 0, GarageScene ? 1 : 0, bGarageSceneActive ? 1 : 0, Player ? 1 : 0);
	}
	if (AutoShotIdx == 0 && AutoStageTime >= 1.0f) { TakeShot(TEXT("Garage_01")); ++AutoShotIdx; }
	else if (AutoShotIdx == 1 && AutoStageTime >= 1.8f) { MenuInput(1, 0, false, false); ++AutoShotIdx; }
	else if (AutoShotIdx == 2 && AutoStageTime >= 2.6f) { TakeShot(TEXT("Garage_02_Color")); ++AutoShotIdx; }
	else if (AutoShotIdx == 3 && AutoStageTime >= 3.4f) { MenuInput(0, 1, false, false); ++AutoShotIdx; }
	else if (AutoShotIdx == 4 && AutoStageTime >= 4.4f) { TakeShot(TEXT("Garage_03_Vehicle")); ++AutoShotIdx; }
	else if (AutoShotIdx >= 5 && AutoStageTime >= 5.2f)
	{
		// Move to Event 0 through the normal loading pipeline to validate the garage -> race transition.
		EventIndex = 0;
		AutoStage = 3;
		AutoStageTime = 0.f;
		AutoShotIdx = 6;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] GARAGE QA leaving garage -> BeginLoading(Event)"));
		BeginLoading(EFuelLoadTarget::Event);
	}
}

// ----------------------------------------------------------------------------
// 函数：TickAutoDemo —— 自动巡游调度器：按 AutoMode 编号分发到对应的巡游实现函数（每个实现按自身计时器推进镜头/状态/截图），
//   未知编号回退到 AutoDemoDefault。各实现（P17 拆分）位于 FuelAutoDemoMenu.cpp（菜单/UI/车库/选项/启动）、FuelAutoDemoDrive.cpp
//   （驾驶/比赛/西奈/昼夜/风/抛射等）、FuelAutoDemoMisc.cpp（拍照/性能/网格/全景/沙暴/天体/摆件/FH 探针等）。
// ----------------------------------------------------------------------------
void AFuelGameMode::TickAutoDemo(float Dt)
{
	// P17: one helper per -AutoMode (FuelAutoDemoMenu / Drive / Misc .cpp); the legacy default tour runs otherwise.
	// ── 编号→巡游实现分发表：每个 AutoMode 每帧只进入对应函数；注意 14=daycycle、17=wind、18=props、21=spray、22=fhprobe、23=cel ──
	if (AutoMode == 20) { AutoDemoGarage2(Dt); return; }
	if (AutoMode == 16) { AutoDemoBoot(Dt); return; }
	if (AutoMode == 12) { AutoDemoPerf(Dt); return; }
	if (AutoMode == 8) { AutoDemoCol(Dt); return; }
	if (AutoMode == 11) { AutoDemoCell(Dt); return; }
	if (AutoMode == 15) { AutoDemoMenuTour(Dt); return; }
	if (AutoMode == 5) { AutoDemoUI(Dt); return; }
	if (AutoMode == 9) { AutoDemoStorm(Dt); return; }
	if (AutoMode == 10) { AutoDemoSandbox(Dt); return; }
	if (AutoMode == 13) { AutoDemoOverview(Dt); return; }
	if (AutoMode == 1) { AutoDemoRace(Dt); return; }
	if (AutoMode == 6) { AutoDemoPitch(Dt); return; }
	if (AutoMode == 7) { AutoDemoHit(Dt); return; }
	if (AutoMode == 3) { AutoDemoSinai(Dt); return; }
	if (AutoMode == 14) { AutoDemoDayCycle(Dt); return; }
	if (AutoMode == 23) { AutoDemoCelestial(Dt); return; }
	if (AutoMode == 17) { AutoDemoWind(Dt); return; }
	if (AutoMode == 4) { AutoDemoPhoto(Dt); return; }
	if (AutoMode == 18) { AutoDemoProps(Dt); return; }
	if (AutoMode == 19) { AutoDemoHud(Dt); return; }
	if (AutoMode == 21) { AutoDemoSpray(Dt); return; }
	if (AutoMode == 22) { AutoDemoFHProbe(Dt); return; }
	if (AutoMode == 26) { AutoDemoTree(Dt); return; } // P43: 撞树/木质物可撞断验证
	if (AutoMode == 27) { AutoDemoNav(Dt); return; }  // P44: 领航系统（路书 HUD）自动驾驶实拍验证
	if (AutoMode == 28) { AutoDemoMudflap(Dt); return; } // P49: 后轮软体挡泥板（静止/高速/刹车近景 QA）
	if (AutoMode == 29) { AutoDemoVdyn(Dt); return; } // P50: 车辆物理指标校验（加速/制动/绕桩遥测）
	if (AutoMode == 30) { AutoDemoTornado(Dt); return; } // P52: 龙卷风近距 QA（成形过程 + 基部近景 + 卷起物/条带颜色）
	if (AutoMode == 31) { AutoDemoGates(Dt); return; } // P56: 检查点拱门巡检（逐个门实拍：平地/坡顶选址、贴地、无烟雾）
	if (AutoMode == 32) { AutoDemoBump(Dt); return; } // P58: 地形突起弹飞巡检（沿路线传送地板油，统计滞空/向上速度/加速度/护板探针遥测）
	if (AutoMode == 33) { AutoDemoPauseFps(Dt); return; } // P67: 暂停菜单→恢复掉帧复现（基线 / 暂停 / 恢复 每秒帧耗时打点）
	if (AutoMode == 34) { AutoDemoExitTour(Dt); return; } // P71-2: 退出赛事销毁场景 + 再次进入重建 QA 巡游
	if (AutoMode == 35) { AutoDemoGarage(Dt); return; } // P84-12: 独立室内车房加载路径 QA（不开地图）
	if (AutoMode == 36) { AutoDemoDev(Dt); return; } // P90: 开发者模式自由相机 + 标记落盘 QA
	if (AutoMode == 37) { AutoDemoOasis(Dt); return; } // P91: 洼地绿洲水池实机截图 QA
	if (AutoMode == 38) { AutoDemoTumble(Dt); return; } // P91-2: 真实风滚草模型近景 QA
	if (AutoMode == 39) { AutoDemoEco(Dt); return; } // P92: 沙漠生态专带 QA（绿洲水岸/红海海岸礁石/树丛枯根）
	if (AutoMode == 40) { AutoDemoLights(Dt); return; } // P92-2: 夜间车灯开关 QA
	if (AutoMode == 41) { AutoDemoSide(Dt); return; } // P95: 赛道两侧车体陷入地面专项巡检
	if (AutoMode == 2) { AutoDemoFreeRide(Dt); return; }
	// ── 默认回退：未指定或未知 -AutoMode 时走旧式默认自动巡游（驾驶+截图）──
	AutoDemoDefault(Dt);
}
