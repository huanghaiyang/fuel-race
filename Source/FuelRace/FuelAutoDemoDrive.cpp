// ============================================================================
// 文件：FuelAutoDemoDrive.cpp
// 所属模块：GameMode / 自动巡游实现（驾驶、比赛、测试类巡游：-AutoDemo 的各 AutoMode 驾驶相关流程）
// 文件职责（每个函数对应一个 -AutoMode 编号的自动巡游，由 TickAutoDemo 分发，用 AutoStage/AutoPhase 状态机 + AutoStageTime 计时 + TakeShot 截图）：
//   - AutoDemoRace（AutoMode=1 race）：跳过菜单直接 StartEvent(AutoEvent) 并启用玩家自动驾驶；比赛中每秒打印 P23 遥测日志（速度/档位/转速/
//     碾压与撞击计数/赛段），-AutoShotEvery 定时截 Drive_NN，在 3/9.5/17/25 秒截 Auto_Race_01..04；超时 AutoRaceCaptureTime+1.6s 退出；
//     进入 Results 时截 Auto_Race_Result 并延后 1.2s 退出。
//   - AutoDemoFreeRide（AutoMode=2 free）：StartFreeRide 后自动驾驶，按时间线依次截 晴→沙暴→雷暴→暴雪 四张图（每次 CycleFreeRideWeather 后
//     留 2.4~2.5s 让天气稳定），最后退出。
//   - AutoDemoSinai（AutoMode=3 sinai）：0 号西奈 10 赛段拉力全程自动驾驶巡游：若翻转>1.2s 或卡住>2.6s 自动 RecoverToTrack 并计重置次数；
//     每 2s 打印诊断日志（赛段/最近采样/坐标/速度/翻转/卡住/重置数）；延迟 AutoStartDelay 后截 SS01_Start；每当 RaceSeq 前进则 1.5s 后截
//     SSxx_Stage；超时 AutoRaceCaptureTime（默认 430s）或进入 Results 截 SS10_Finish_Result 后退出。
//   - AutoDemoPitch（AutoMode=6 pitch）：单赛段俯仰/稳定性测量：-AutoEvent 或 -PitchStage= 指定赛段（0..9），-PitchAtM= 指定赛段内米数瞬移点
//     （默认 1.5% 处）；把玩家放到赛段入口、设置对应门目标与控制台脚本输入（油门全开、自动驾驶），Phase1 计时 16s：期间同样自动复位，
//     5s/11s 各截 Pitch_Sxx_A/B；16s 后输出峰值/平均俯仰、峰值角速度、最大滞空、最高速度、最大车身穿透与重置数日志，再 0.35s 退出。
//   - AutoDemoHit（AutoMode=7 hit）：碰撞 QA（4 个 Phase）：0/1 = 撞击 SS2 起点直道两侧的可撞护栏排（-16° 斜切驶入，2.8s 内截 Hit_A1_Barriers /
//     Hit_A2_Knock 并记录撞击计数与撞倒物件数）；2/3 = 驶向 SS10 终点龙门架塔腿（静态碰撞体：沿终点直道切线在终点前 42m、右侧 11m 处起步），
//     截 Hit_B1_Approach / Hit_B2_Impact，记录接触前后速度与静态撞击计数以验证停车/反弹；最后 0.4s 退出。
//   - AutoDemoDayCycle（AutoMode=14 daycycle）：24 小时昼夜与天气巡游：8 个时刻表（06:05 日出、08:30 上午、12:30 正午、15:30 下午、
//     17:05 黄金时刻、18:25 黄昏、21:00 夜晚、00:30 午夜城市）分别传送到指定赛段与位置、设时间、停 3.2s 截 Day_xxxx 图；完成后退出。
//   - AutoDemoCelestial（AutoMode=23 cel）：P27 太阳/月亮 QA：6 个镜头表（17:00 面向太阳、17:00 背向太阳无晕影、12:30 正午太阳、18:15 日落、
//     21:00 月亮、00:30 月亮）；每个镜头在 SS2 中点附近生成一台自由相机（FOV 76°）对准太阳/月亮/背离方向，隐藏 HUD 并暂停玩家，
//     3.2s 后截 Cel_xxxx 图并打印太阳/月亮高度角日志；完成后退出。
//   - AutoDemoWind（AutoMode=17 wind）：P6 风场/沙流探针：在 SS02 沙丘观景点（赛段 1 的 12% 处、赛段序号设 1）停住玩家，间隔 2.2s 连截
//     Wind_A/B/C 三帧（配合 FR_WIND_BOOST 验证地形着色器的沙波纹流动、阵风层与飞沙条带在相机/车辆/HUD 不动时仍在动画）；完成后退出。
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
#include "Camera/CameraComponent.h"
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




	// Direct race capture mode: skip menus, start the chosen event with autopilot.
// ----------------------------------------------------------------------------
// 函数：AutoDemoRace（AutoMode=1）—— 直接开赛截图巡游（详见文件头）：首次调用 StartEvent(AutoEvent) 并开玩家自动驾驶；比赛中每秒输出
//   P23 遥测（速度/档位/转速/碾压/静态碰撞/撞倒/赛段/位置），按 -AutoShotEvery 定时截 Drive_NN，并在 3/9.5/17/25s 截 Auto_Race_01..04；
//   超时退出；进入结算页截 Auto_Race_Result 后延 1.2s 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoRace(float Dt)
{
	if (AutoStage == 0)
	{
		// ── Stage 0：直接开始指定赛事并启用自动驾驶，重置计时与截图序号 ──
		StartEvent(AutoEvent);
		if (Player) Player->SetAutoPilot(true);
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0; AutoShotEveryTimer = 0.f;
		return;
	}
	if (Flow == EFuelFlow::Racing)
	{
		AutoStageTime += Dt;
		// P23 QA telemetry: speed / gear / rpm / crash + crush counters once a second.
		{
			// ── P23 QA 遥测：比赛中每秒打印一次 [FR-P23] 日志（时间、km/h、档位、转速比、碾压/静态/撞倒计数、赛段、位置）──
			AutoStatB += Dt;
			if (AutoStatB >= 1.f && Player)
			{
				AutoStatB = 0.f;
				const FVector PMT = Player->GetChassisWorldPosM();
				UE_LOG(LogTemp, Log, TEXT("[FR-P23] t=%.1f kmh=%.0f gear=%d rpm=%.2f crush=%d static=%d knocked=%d seq=%d place=%d prog=%.3f pos=(%.0f,%.0f)"),
					AutoStageTime, Player->GetSpeedKmh(), Player->GetGear(), Player->GetGearRatio(),
					Player->QaCrushHits, Player->QaStaticHits, Player->QaKnockHits, Player->RaceSeq,
					GetPlayerPlace(), Player->RaceProgress, PMT.X, PMT.Y);
			}
		}
		// Debug: periodic drive screenshots (`-AutoShotEvery=<sec>`): Drive_NNN_SEC.
		// ── 调试：-AutoShotEvery=<秒> 时定时截图 Drive_NN 并记录所在网格单元 ──
		if (AutoShotEvery > 0.1f)
		{
			AutoShotEveryTimer += Dt;
			if (AutoShotEveryTimer >= AutoShotEvery)
			{
				AutoShotEveryTimer = 0.f;
				const FVector PM = Player ? Player->GetChassisWorldPosM() : FVector::ZeroVector;
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] DRIVESHOT t=%.1f seq=%d pos=(%.0f,%.0f) cell=%s"),
					AutoStageTime, Player ? Player->RaceSeq : -1, PM.X, PM.Y,
					*FFuelTerrain::SinaiGridNameCm(PM.X * 100.f, PM.Y * 100.f));
				TakeShot(FString::Printf(TEXT("Drive_%02d"), FMath::RoundToInt(AutoStageTime)));
			}
		}
		// ── 固定时间点截图：Auto_Race_01..04 ──
		static const float Times[4] = { 3.0f, 9.5f, 17.0f, 25.0f };
		if (AutoShotIdx < 4 && AutoStageTime >= Times[AutoShotIdx])
		{
			TakeShot(FString::Printf(TEXT("Auto_Race_%02d"), AutoShotIdx + 1));
			AutoShotIdx++;
		}
		// ── 超时（AutoRaceCaptureTime+1.6s）直接退出巡游 ──
		if (AutoStageTime > AutoRaceCaptureTime + 1.6f)
		{
			ExitAutoDemo();
		}
	}
	else if (Flow == EFuelFlow::Results)
	{
		// ── 进入结算流程：截 Auto_Race_Result，转入阶段 9，1.2s 后退出 ──
		TakeShot(TEXT("Auto_Race_Result"));
		AutoShotIdx++;
		AutoStage = 9;
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

	// Free ride weather tour
// ----------------------------------------------------------------------------
// 函数：AutoDemoFreeRide（AutoMode=2）—— 自由驾驶天气巡游（详见文件头）：StartFreeRide + 自动驾驶，按 AutoShotIdx 时间线交替
//   “等待天气稳定（2.4~2.5s）→ 截图”与“切换下一天气并等 0.5s”；首图前额外留 4.2s 让引擎启动提示消失；依次截 Auto_Free_Clear /
//   Sandstorm / Thunder / Blizzard，最后 1.4s 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoFreeRide(float Dt)
{
	if (AutoStage == 0)
	{
		// ── Stage 0：进入自由驾驶并启用自动驾驶 ──
		StartFreeRide();
		if (Player) Player->SetAutoPilot(true);
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0;
		return;
	}
	if (Flow == EFuelFlow::FreeRide)
	{
		AutoStageTime += Dt;
		// Give the engine startup on-screen notices time to clear, and let each weather settle before the next cycle.
		// ── 时间线各步：AutoShotIdx 0→1 截 Clear；随后奇数步切天气、偶数步等 2.4~2.5s 截 Sandstorm/Thunder/Blizzard；最终步 1.4s 后退出 ──
		if (AutoShotIdx == 0 && AutoStageTime >= 4.2f)
		{
			TakeShot(TEXT("Auto_Free_Clear"));
			AutoShotIdx = 1;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 1 && AutoStageTime >= 0.5f)
		{
			CycleFreeRideWeather();
			AutoShotIdx = 2;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 2 && AutoStageTime >= 2.4f)
		{
			TakeShot(TEXT("Auto_Free_Sandstorm"));
			AutoShotIdx = 3;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 3 && AutoStageTime >= 0.5f)
		{
			CycleFreeRideWeather();
			AutoShotIdx = 4;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 4 && AutoStageTime >= 2.4f)
		{
			TakeShot(TEXT("Auto_Free_Thunder"));
			AutoShotIdx = 5;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 5 && AutoStageTime >= 0.5f)
		{
			CycleFreeRideWeather();
			AutoShotIdx = 6;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 6 && AutoStageTime >= 2.5f)
		{
			TakeShot(TEXT("Auto_Free_Blizzard"));
			AutoShotIdx = 7;
			AutoStageTime = 0.f;
		}
		else if (AutoShotIdx == 7 && AutoStageTime >= 1.4f)
		{
			ExitAutoDemo();
		}
	}
	return;
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoSinai（AutoMode=3）—— 西奈 10 赛段自动驾驶全程巡游（详见文件头）：StartEvent(0) 并开自动驾驶、默认时长 430s；
//   比赛中自动复位翻转/卡住车辆、每 2s 打诊断日志、开局 AutoStartDelay 后截 SS01_Start、每通过一个门 1.5s 后截 SSxx_Stage、超时退出；
//   进入 Results 截 SS10_Finish_Result 并 1.5s 后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoSinai(float Dt)
{
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (Player) Player->SetAutoPilot(true);
		// ── Stage 0：开始 0 号西奈赛事并启用自动驾驶；未指定更长时长时默认 430s；AutoStartDelay=4.2s 让起跑画面稳定 ──
		if (AutoRaceCaptureTime < 120.f) AutoRaceCaptureTime = 430.f;
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0; AutoLastSeq = 0; AutoStartDelay = 4.2f;
		return;
	}
	if (Flow == EFuelFlow::Racing && Player)
	{
		AutoStageTime += Dt;
		// The QA driver behaves like a player pressing R: if it flips or stalls on a steep climb it is put
		// back on the racing line a couple of samples ahead so the tour always completes.
		if (Player->FlipTimer > 1.2f || Player->StuckTimer > 2.6f)
		{
			const FVector RPM = Player->GetChassisWorldPosM();
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] sinai RESET seq=%d cell=%s pos=(%.0f,%.0f,%.0f) flipTime=%.2f stuckTime=%.2f spd=%.1f"),
				Player->RaceSeq, *FFuelTerrain::SinaiGridNameCm(RPM.X * 100.f, RPM.Y * 100.f), RPM.X, RPM.Y, RPM.Z, Player->FlipTimer, Player->StuckTimer, Player->GetForwardSpeed());
			// ── 自动复位：翻转>1.2s 或卡住>2.6s 时打印复位日志、输出附近碰撞体、RecoverToTrack 并重置计时与增加重置计数 ──
			if (World) World->LogCollidersNear(FVector(RPM.X * 100.f, RPM.Y * 100.f, RPM.Z * 100.f), 1600.f);
			Player->RecoverToTrack(true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			++Player->Resets;
		}
		AutoDiagTimer -= Dt;
		if (AutoDiagTimer <= 0.f)
		{
			AutoDiagTimer = 2.f;
			const FVector PM = Player->GetChassisWorldPosM();
			// ── 每 2s 诊断日志：当前赛段、最近路线采样索引/总数、位置、速度、翻转/卡住计时、重置次数 ──
			const int32 NS = FFuelTracks::NearestSampleIndex(0, FVector(PM.X * 100.f, PM.Y * 100.f, 0.f));
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] sinai diag seq=%d sample=%d/%d pos=(%.0f,%.0f,%.0f) spd=%.1f flip=%.1f stuck=%.1f resets=%d"),
				Player->RaceSeq, NS, FFuelTracks::Get(0).Samples.Num(), PM.X, PM.Y, PM.Z,
				Player->GetForwardSpeed(), Player->FlipTimer, Player->StuckTimer, Player->Resets);
		}
		// ── 起跑稳定后截 SS01_Start 图 ──
		if (AutoShotIdx == 0 && AutoStageTime >= AutoStartDelay)
		{
			TakeShot(TEXT("SS01_Start"));
			AutoShotIdx = 1;
		}
		// ── 通过新赛段门：若未到最后一个赛段，安排 1.5s 后截 SSxx_Stage（等通过画面稳定）──
		if (Player->RaceSeq > AutoLastSeq)
		{
			AutoLastSeq = Player->RaceSeq;
			if (AutoLastSeq < FuelConst::SinaiStageCount)
			{
				AutoPendingShotName = FString::Printf(TEXT("SS%02d_Stage"), AutoLastSeq + 1);
				AutoPendingShotTimer = 1.5f;
			}
		}
		// ── 待截：倒计时结束即截图并清空名称 ──
		if (AutoPendingShotTimer > 0.f)
		{
			AutoPendingShotTimer -= Dt;
			if (AutoPendingShotTimer <= 0.f && !AutoPendingShotName.IsEmpty())
			{
				TakeShot(AutoPendingShotName);
				AutoPendingShotName.Empty();
				AutoShotIdx++;
			}
		}
		// ── 超时保护：记录超时日志并退出 ──
		if (AutoStageTime > AutoRaceCaptureTime)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] Sinai tour timeout at seq=%d stageTime=%.1f"), Player->RaceSeq, AutoStageTime);
			ExitAutoDemo();
		}
	}
	// ── 完赛进入结算：截 SS10_Finish_Result，转阶段 9，1.5s 后退出 ──
	else if (Flow == EFuelFlow::Results && AutoStage != 9)
	{
		AutoStage = 9;
		AutoStageTime = 0.f;
		TakeShot(TEXT("SS10_Finish_Result"));
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.5f) ExitAutoDemo();
	}
	return;
}

	// Sinai 10-stage autopilot tour: drive Event 0 end to end, one shot at the start grid and one whenever a gate is cleared.
	// Pitch / stability measurement on one Sinai stage: -AutoMode=pitch -AutoEvent=<stage 0..9> [-NoPitchFix].
	// Teleports the player to the stage entry, hands control to the QA autopilot for 16 s and logs peak/mean body pitch.
// ----------------------------------------------------------------------------
// 函数：AutoDemoPitch（AutoMode=6）—— 赛段俯仰/稳定性测量巡游（详见文件头）：Phase0 把玩家传送到指定赛段入口（-PitchStage / -PitchAtM），
//   设定门目标、镜头标记与脚本油门+自动驾驶并重置 QA 统计；Phase1 计时 16s：自动复位翻转/卡住，5s 与 11s 各截一张 Pitch_Sxx_A/B，
//   16s 后输出峰值/平均俯仰、峰值角速度、最大滞空、最高速度、最大穿透与重置数日志并清空脚本输入；Phase2 0.35s 后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoPitch(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		if (Player) Player->SetAutoPilot(false);
		AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player) return;
	// ── Phase 0：解析赛段/瞬移点，传送到赛段入口（默认 1.5% 处）并设置对应门目标与自动驾驶脚本输入 ──
	if (AutoPhase == 0)
	{
		int32 Stage = AutoEvent;
		// ── 读取 -PitchStage=（未给则用 -AutoEvent）并夹到 0..9 ──
		FParse::Value(FCommandLine::Get(), TEXT("PitchStage="), Stage);
		Stage = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
		AutoPitchStage = Stage;
		FVector Dir;
		// Optional -PitchAtM=<metres into stage>: QA teleport point for inspecting a specific spot on the stage.
		float PitchAtM = -1.f;
		FParse::Value(FCommandLine::Get(), TEXT("PitchAtM="), PitchAtM);
		const float StageLenM = FMath::Max(1.f, World->SinaiStageLengthM(Stage));
		const float EntryFrac = PitchAtM >= 0.f ? FMath::Clamp(PitchAtM / StageLenM, 0.004f, 0.985f) : 0.015f;
		const FVector P = World->SinaiStagePointCm(Stage, EntryFrac, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		// Put the QA driver at the entry of this stage with the matching gate target so the autopilot follows the stage.
		// ── 与赛段匹配的赛段序号和目标门，让自动驾驶沿该赛段行驶；重置 QA 统计 ──
		Player->RaceSeq = Stage;
		const int32 TargetGate = FFuelTracks::GateControl(0, Stage);
		Player->SetTargetControl(TargetGate);
		World->SetCheckpointMarker(SelectedEvent, TargetGate, true);
		Player->SetAutoPilot(true);
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		Player->ResetQaStats();
		AutoPhase = 1; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] PitchTest start stage=%d pitchFix=%d"), Stage, FParse::Param(FCommandLine::Get(), TEXT("NoPitchFix")) ? 0 : 1);
	}
	// ── Phase 1：16 秒测量窗口：自动复位（翻转>1.2s 或卡住>2.6s）→ 5s 截 A 图 → 11s 截 B 图 → 16s 汇总输出 QA 统计日志并清除脚本输入 ──
	else if (AutoPhase == 1)
	{
		AutoPhaseTime += Dt;
		if (Player->FlipTimer > 1.2f || Player->StuckTimer > 2.6f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] PitchTest recover t=%.2f flip=%.2f stuck=%.2f spd=%.2f pos=(%.0f,%.0f,%.0f)"),
				AutoPhaseTime, Player->FlipTimer, Player->StuckTimer, Player->GetVelocity().Size(),
				Player->GetActorLocation().X, Player->GetActorLocation().Y, Player->GetActorLocation().Z);
			Player->RecoverToTrack(true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			++Player->Resets;
		}
		// ── 5 秒截 Pitch_Sxx_A，11 秒截 Pitch_Sxx_B ──
		if (AutoPhaseTime >= 5.0f && AutoShotIdx == 0)
		{
			TakeShot(FString::Printf(TEXT("Pitch_S%02d_A"), AutoPitchStage + 1));
			++AutoShotIdx;
		}
		if (AutoPhaseTime >= 11.0f && AutoShotIdx == 1)
		{
			TakeShot(FString::Printf(TEXT("Pitch_S%02d_B"), AutoPitchStage + 1));
			++AutoShotIdx;
		}
		// ── 16 秒测量结束：输出峰值/平均俯仰、峰值角速度、最大滞空、最高速度、最大车身穿透与重置次数，停止脚本输入 ──
		if (AutoPhaseTime >= 16.0f)
		{
			const float Mean = Player->QaPitchTime > 0.05f ? Player->QaPitchSumDeg / Player->QaPitchTime : 0.f;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] PitchTest stage=%d pitchFix=%d time=%.1f peakDeg=%.2f meanDeg=%.2f peakRate=%.2f airPeak=%.2f topMps=%.1f bodyPen=%.1f resets=%d"),
				AutoPitchStage + 1, FParse::Param(FCommandLine::Get(), TEXT("NoPitchFix")) ? 0 : 1, AutoPhaseTime,
				Player->QaPitchPeakDeg, Mean, Player->QaPitchRatePeak, Player->QaAirTimePeak, Player->QaTopSpeedMps, Player->QaMaxBodyPenCm, Player->Resets);
			Player->ClearScriptedInput();
			AutoPhase = 2; AutoPhaseTime = 0.f;
		}
	}
	else
	{
		AutoPhaseTime += Dt;
		// ── Phase 2：0.35 秒后退出巡游 ──
		if (AutoPhaseTime >= 0.35f) ExitAutoDemo();
	}
	return;
}

	// Collision QA: (A) plough across the SS1 barrier line / flag poles (knockable props),
	// (B) drive into the SS10 finish-gantry tower leg (static collider) and verify the stop/bounce.
// ----------------------------------------------------------------------------
// 函数：AutoDemoHit（AutoMode=7）—— 碰撞 QA 巡游（详见文件头）：Phase0/1 撞击 SS2 起点直道护栏排（可撞倒物件），截 Hit_A1_Barriers /
//   Hit_A2_Knock 并打印撞倒数量；Phase2/3 驶向 SS10 终点龙门架塔腿（静态碰撞体），截 Hit_B1_Approach / Hit_B2_Impact 并输出接触前后速度
//   与静态撞击计数；Default 阶段 0.4s 后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoHit(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		if (Player) Player->SetAutoPilot(false);
		AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player) return;
	// ── 按 AutoPhase 分阶段：0 布置 A 测试、1 执行 A、2 布置 B 测试、3 执行 B、其余收尾退出 ──
	switch (AutoPhase)
	{
	case 0:
	{
		// SS2 start straight: barrier rows flank the carriageway from At = 2 m to 164 m (lateral = HW + 1.05 m).
		// SS1 itself (ctrl 0 -> ctrl 4) is the paved Gulf of Suez highway run-in and carries no barrier rows.
		const float LenM = FMath::Max(100.f, World->SinaiStageLengthM(0));
		const float HW = FFuelTerrain::SinaiRoadHalfWidthCm(0) * 0.01f;
		const float LineLat = HW + 1.05f;
		FVector D;
		const FVector P0 = World->SinaiStagePointCm(0, 34.f / LenM, &D);
		D.Z = 0.f; D = D.GetSafeNormal();
		const FVector R(-D.Y, D.X, 0.f);
		// ── A 测试布置：从 SS2 起点 34m 处、右侧护栏线内侧 2.45m 起步，朝与直道成 16° 的方向斜切撞向护栏排；开启脚本油门并记录基线撞倒数 ──
		const float Ang = FMath::DegreesToRadians(16.f);
		const FVector Aim = (D * FMath::Cos(Ang) + R * FMath::Sin(Ang)).GetSafeNormal();
		const FVector S = P0 + R * ((LineLat - 2.45f) * 100.f);
		Player->SetAutoPilot(false);
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(S.X, S.Y, Aim, true);
		Player->ResetQaStats();
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoBaseProps = World->CountKnockedProps();
		AutoPhase = 1; AutoPhaseTime = 0.f; AutoShotIdx = 0; AutoStatA = 0.f; AutoStatB = 0.f; AutoDiagTimer = 0.f;
		FVector StartNear; FQuat StartNearQ;
		World->GetNearestKnockableInfo(S, 1600.f, StartNear, StartNearQ);
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest A start: colliders=%d knockables=%d knockedProps=%d len=%.0f HW=%.1f start=(%.0f,%.0f) dir=(%.2f,%.2f) right=(%.2f,%.2f) nearProp=(%.0f,%.0f,%.0f)"),
			World->GetColliderCount(), World->GetKnockableCount(), AutoBaseProps, LenM, HW, S.X, S.Y, D.X, D.Y, R.X, R.Y, StartNear.X, StartNear.Y, StartNear.Z);
		World->LogCollidersNear(P0 + R * (LineLat * 100.f), 600.f);
		break;
	}
	case 1:
	{
		AutoPhaseTime += Dt;
		AutoDiagTimer -= Dt;
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		// ── A 执行：持续油门，记录最高速度；1.05s 截 Hit_A1_Barriers、1.70s 截 Hit_A2_Knock；每 0.25s 打印追踪日志（位置/速度/撞击/遮挡/最近可撞物）──
		AutoStatA = FMath::Max(AutoStatA, Player->GetForwardSpeed());
		if (AutoPhaseTime >= 1.05f && AutoShotIdx == 0) { TakeShot(TEXT("Hit_A1_Barriers")); ++AutoShotIdx; }
		if (AutoPhaseTime >= 1.70f && AutoShotIdx == 1) { TakeShot(TEXT("Hit_A2_Knock")); ++AutoShotIdx; }
		// QA diagnostic trace (every ~0.25 s): world position, speed, hit counters and what was knocked.
		if (AutoDiagTimer <= 0.f)
		{
			AutoDiagTimer = 0.25f;
			const FVector PM = Player->GetChassisWorldPosM() * 100.f;
			FVector NearC; FQuat NearQ;
			World->GetNearestKnockableInfo(PM, 1600.f, NearC, NearQ);
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest A trace t=%.2f pos=(%.0f,%.0f,%.0f) spd=%.1f knock=%d static=%d knocked=%d nearProp=(%.0f,%.0f,%.0f)"),
				AutoPhaseTime, PM.X, PM.Y, PM.Z, Player->GetForwardSpeed(), Player->QaKnockHits, Player->QaStaticHits, World->CountKnockedProps(),
				NearC.X, NearC.Y, NearC.Z);
		}
		// ── A 结束：输出撞飞/静态撞击/最大冲击/最高速度/车身穿透与被撞倒物件数日志，清输入进入 Phase 2 ──
		if (AutoPhaseTime >= 2.8f)
		{
			const int32 KnockedNow = World->CountKnockedProps();
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest A done: knockHits=%d staticHits=%d maxImpact=%.2f topMps=%.1f bodyPen=%.1f knockedProps=%d (+%d)"),
				Player->QaKnockHits, Player->QaStaticHits, Player->QaMaxImpactMps, AutoStatA, Player->QaMaxBodyPenCm, KnockedNow, KnockedNow - AutoBaseProps);
			Player->ClearScriptedInput();
			AutoPhase = 2; AutoPhaseTime = 0.f;
		}
		break;
	}
	case 2:
	{
		// Gate 8 (SS10 start, highway gantry, legs at +-8.5 m): the +11.2 m landscape lamps and +10.4 m gate flags
		// flank the finish straight, so line up on the +7.9 m lane that meets only the right-hand tower leg.
		// Finish gantry (SS10 end, stage 9 of the route sampler): follow the real finish-straight tangent so the
		// approach lane is measured against the boulevard instead of the control-point chord.
		// ── B 测试布置：在 SS10（赛段 9）终点前 42m 处沿切线右侧偏移 11m 起步，正对终点龙门架塔腿（静态碰撞体）──
		const float Len9 = FMath::Max(100.f, World->SinaiStageLengthM(9));
		FVector Dg;
		const FVector Pend = World->SinaiStagePointCm(9, 1.0f, &Dg);
		const FVector S = World->SinaiStagePointCm(9, 1.f - 42.f / Len9, &Dg) + FVector(-Dg.Y, Dg.X, 0.f) * 1100.f;
		Dg.Z = 0.f; Dg = Dg.GetSafeNormal();
		const FVector Pg = Pend;
		World->LogCollidersNear(Pg, 2400.f);
		Player->SetAutoPilot(false);
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(S.X, S.Y, Dg, true);
		Player->ResetQaStats();
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoBaseProps = World->CountKnockedProps();
		AutoPhase = 3; AutoPhaseTime = 0.f; AutoShotIdx = 0; AutoStatA = 0.f; AutoStatB = -1.f;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest B start: gatePos=(%.0f,%.0f) startPos=(%.0f,%.0f)"),
			Pg.X, Pg.Y, S.X, S.Y);
		break;
	}
	case 3:
	{
		AutoPhaseTime += Dt;
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		const float Spd = Player->GetForwardSpeed();
		// ── B 执行：持续油门直线驶向塔腿；2.10s 截 Hit_B1_Approach；检测到静态撞击后记录接触前后速度并截 Hit_B2_Impact ──
		if (AutoPhaseTime >= 2.10f && AutoShotIdx == 0) { TakeShot(TEXT("Hit_B1_Approach")); ++AutoShotIdx; }
		if (Player->QaStaticHits == 0)
		{
			AutoStatA = Spd; // last frame speed before contact
		}
		else if (AutoShotIdx == 1)
		{
			AutoStatB = Spd; // first frame speed after contact
			TakeShot(TEXT("Hit_B2_Impact"));
			AutoShotIdx = 2;
		}
		// ── B 结束：输出静态撞击/撞飞/最大冲击/接触前后速度/车身穿透/撞倒物件数日志，进入收尾阶段 ──
		if (AutoPhaseTime >= 4.3f)
		{
			const int32 KnockedNow = World->CountKnockedProps();
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] HitTest B done: staticHits=%d knockHits=%d maxImpact=%.2f speedBefore=%.1f speedAfter=%.1f bodyPen=%.1f knockedProps=%d (+%d)"),
				Player->QaStaticHits, Player->QaKnockHits, Player->QaMaxImpactMps, AutoStatA, AutoStatB, Player->QaMaxBodyPenCm, KnockedNow, KnockedNow - AutoBaseProps);
			Player->ClearScriptedInput();
			AutoPhase = 4; AutoPhaseTime = 0.f;
		}
		break;
	}
	default:
	{
		AutoPhaseTime += Dt;
		// ── 收尾：0.4 秒后退出巡游 ──
		if (AutoPhaseTime >= 0.4f) ExitAutoDemo();
		break;
	}
	}
	return;
}

	// 24h day/night + dynamic weather tour: one parked camera per clock hour (sunrise → noon → golden hour → night).
// ----------------------------------------------------------------------------
// 函数：AutoDemoDayCycle（AutoMode=14）—— 24 小时昼夜+天气巡游（详见文件头）：StartEvent(0) 后固定 12:00、关动态天气、晴天、冻结玩家；
//   对 8 个时刻表依次瞬移到指定赛段比例处、设时间、停 3.2s 截 Day_xxxx 图；全部完成后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoDayCycle(float Dt)
{
	// ── 8 个镜头表：时刻 DcHour、所在赛段 DcStage、赛段比例 DcT、截图名 DcName（日出/上午/正午/下午/黄金时刻/黄昏/夜晚/午夜城市）──
	static const float DcHour[8] = { 6.05f, 8.5f, 12.4f, 15.4f, 17.05f, 18.25f, 21.0f, 0.4f };
	static const int32 DcStage[8] = { 1, 2, 4, 3, 1, 8, 1, 9 };
	static const float DcT[8] = { 0.5f, 0.5f, 0.5f, 0.92f, 0.62f, 0.5f, 0.5f, 0.35f };
	static const TCHAR* DcName[8] = {
		TEXT("Day_0605_Sunrise"), TEXT("Day_0830_Morning"), TEXT("Day_1230_Noon"), TEXT("Day_1530_Afternoon"),
		TEXT("Day_1705_Golden"), TEXT("Day_1825_Dusk"), TEXT("Day_2100_Night"), TEXT("Day_0030_MidnightCity")
	};
	const int32 N = 8;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (World) { World->SetDayMinutes(720.f); World->SetDynamicWeatherEnabled(false); World->SetWeather(EFuelWeather::Clear, true); }
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player)
		{
			if (AutoShotIdx < N)
			{
				if (AutoStageTime <= 0.f)
				{
					FVector P, D;
					// ── 每个镜头开始：取赛段点位与朝向，贴地传送玩家、同步赛段序号、设置时刻，并进入 3.2s 稳定等待 ──
					if (World) P = World->SinaiStagePointCm(DcStage[AutoShotIdx], DcT[AutoShotIdx], &D);
					else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5); }
					Player->PlaceOnGround(P.X, P.Y, D, true);
					Player->RaceSeq = DcStage[AutoShotIdx];
					if (World) World->SetTimeOfDayHours(DcHour[AutoShotIdx]);
					AutoStageTime = 3.2f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					// ── 稳定后截图并进入下一镜头 ──
					TakeShot(DcName[AutoShotIdx]);
					AutoShotIdx++;
					AutoStageTime = 0.f;
				}
			}
			else { AutoStage = 9; AutoStageTime = 0.f; }
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

	// P27 celestial QA (`-AutoDemo -AutoMode=cel`): a free camera aimed straight at the sun / moon, so the
	// M_FuelCelestial discs and the facing-sun scene vignette can be inspected — the chase camera only reaches
	// ~ +6° above the horizon and never frames a daytime sun.
// ----------------------------------------------------------------------------
// 函数：AutoDemoCelestial（AutoMode=23）—— P27 太阳/月亮 QA 巡游（详见文件头）：6 个镜头表（时刻、瞄准目标：0 太阳 / 1 背向太阳 / 2 月亮、
//   截图名）；每个镜头在 SS2 中点附近、背向目标方向水平后退 11m 抬升 3m 处生成自由相机（FOV 76°）对准太阳/月亮或背离方向，
//   隐藏 HUD 并把玩家控制器视角切到该相机，3.2s 后截图并打印太阳/月亮高度角与相机俯仰日志；完成后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoCelestial(float Dt)
{
	// ── 6 个天体镜头表：CelHour 时刻、CelAim 瞄准（0 太阳、1 水平背向太阳、2 月亮）、CelName 截图名 ──
	static const float CelHour[6] = { 17.0f, 17.0f, 12.4f, 18.15f, 21.0f, 0.4f };
	static const int32 CelAim[6] = { 0, 1, 0, 0, 2, 2 }; // 0 = sun, 1 = horizontally away from the sun, 2 = moon
	static const TCHAR* CelName[6] = {
		TEXT("Cel_1700_Sun"), TEXT("Cel_1700_NoVignette"), TEXT("Cel_1230_NoonSun"),
		TEXT("Cel_1815_Sunset"), TEXT("Cel_2100_Moon"), TEXT("Cel_0030_Moon")
	};
	const int32 N = 6;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (World) { World->SetDayMinutes(720.f); World->SetDynamicWeatherEnabled(false); World->SetWeather(EFuelWeather::Clear, true); }
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	// ── 取玩家控制器；后续镜头需要它来切换视角与隐藏 HUD ──
	APlayerController* CPC = UGameplayStatics::GetPlayerController(this, 0);
	if (!CPC || !World) return;
	if (AutoStage == 1 && Flow == EFuelFlow::Racing && Player)
	{
		if (AutoShotIdx < N)
		{
			if (AutoStageTime <= 0.f)
			{
				FVector P, D;
				// ── 每个镜头：以 SS2 中点为目标参考，设置时刻，按 CelAim 选择看向太阳/月亮/背向方向 ──
				P = World->SinaiStagePointCm(1, 0.5f, &D);
				World->SetTimeOfDayHours(CelHour[AutoShotIdx]);
				FVector Tgt(0.f, 1.f, 0.5f);
				// ── 瞄准方向：0=太阳方向，2=月亮方向，1=水平背向太阳且略抬头（无晕影对照）──
				if (CelAim[AutoShotIdx] == 0) Tgt = World->GetSunDirection();
				else if (CelAim[AutoShotIdx] == 2) Tgt = World->GetMoonDirection();
				else { const FVector S = World->GetSunDirection(); Tgt = FVector(-S.X, -S.Y, 0.24f).GetSafeNormal(); }
				Tgt = Tgt.GetSafeNormal();
				const FVector Hn = FVector(-Tgt.X, -Tgt.Y, 0.f).GetSafeNormal();
				const float GZ = FFuelTerrain::HeightCm(P.X, P.Y);
				FVector CamPos(P.X + Hn.X * 1100.f, P.Y + Hn.Y * 1100.f, FFuelTerrain::HeightCm(P.X + Hn.X * 1100.f, P.Y + Hn.Y * 1100.f) + 300.f);
				FActorSpawnParameters SP;
				SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				// ── 相机位置：在参考点水平背向目标后退 11m、离地 3m（由地形高度求 Z），朝向目标生成相机（FOV 76°），切换视角并关闭 HUD；随后停 3.2s 截图 ──
				ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), CamPos, Tgt.Rotation(), SP);
				if (Cam)
				{
					Cam->GetCameraComponent()->SetFieldOfView(76.f);
					CPC->SetViewTarget(Cam);
					if (AHUD* Hh = CPC->GetHUD()) Hh->bShowHUD = false;
				}
				UE_LOG(LogTemp, Display, TEXT("[FR-CEL] shot=%s hour=%.2f sunZ=%.2f moonZ=%.2f camPitch=%.1f groundZ=%.0f"),
					CelName[AutoShotIdx], CelHour[AutoShotIdx], World->GetSunDirection().Z, World->GetMoonDirection().Z, Tgt.Rotation().Pitch, GZ);
				AutoStageTime = 3.2f;
			}
			AutoStageTime -= Dt;
			if (AutoStageTime <= 0.f)
			{
				// ── 截图并进入下一镜头 ──
				TakeShot(CelName[AutoShotIdx]);
				AutoShotIdx++;
				AutoStageTime = 0.f;
			}
		}
		else { AutoStage = 9; AutoStageTime = 0.f; }
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

	// P6 wind/sand-flow probe (`-AutoDemo -AutoMode=17|wind`): parked on the SS02 dune vantage, three frames 2.2 s apart.
	// With FR_WIND_BOOST amplifying the wind level, consecutive frames prove the terrain-shader flow is animating (ripple
	// creep, gust sheets, saltation streaks, spindrift) while the camera, car and HUD stay fixed between captures.
// ----------------------------------------------------------------------------
// 函数：AutoDemoWind（AutoMode=17）—— P6 风场/沙流探针（详见文件头）：StartEvent(0) 后冻结玩家（不开自动驾驶），站在 SS02 沙丘观景点
//   （赛段 1 的 12% 处，赛段序号设 1），停 3.2s 后连拍 Wind_A/B/C 三帧（间距 2.2s），最后 1.2s 退出；用于证明相机/车辆/HUD 静止时
//   地形着色器的沙流动画仍在推进。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoWind(float Dt)
{
	// ── 三帧截图名 ──
	static const TCHAR* WindShot[3] = { TEXT("Wind_A"), TEXT("Wind_B"), TEXT("Wind_C") };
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
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1 && Flow == EFuelFlow::Racing && Player)
	{
		if (AutoShotIdx == 0 && AutoStageTime <= 0.f)
		{
			FVector P, D;
			// ── 镜头落点：SS02 沙丘观景点（12% 处），进入 3.2s 纹理流送稳定等待 ──
			if (World) { P = World->SinaiStagePointCm(1, 0.12f, &D); } // SS02 dunes hero vantage
			else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5); }
			Player->PlaceOnGround(P.X, P.Y, D, true);
			Player->RaceSeq = 1;
			AutoStageTime = 3.2f; // same settle as the photo tour (texture streaming)
		}
		AutoStageTime -= Dt;
		if (AutoStageTime <= 0.f)
		{
			// ── 截图一帧，再等 2.2s 截下一帧；三帧完成后进入收尾阶段（1.2s 后退出）──
			TakeShot(WindShot[AutoShotIdx]);
			++AutoShotIdx;
			if (AutoShotIdx >= 3) { AutoStage = 9; AutoStageTime = 0.f; }
			else { AutoStageTime = 2.2f; }
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoTree（AutoMode=26，P43）—— 撞树 QA 巡游：开赛后等流式散布加载 2s，找一棵“仍直立”的可撞断树/木质物碰撞体
//   （先查玩家周围 110m，再沿 10 个赛段各取 4 个采样点、在 140m 内找最近的一棵——棕榈距路≥13.5m，通常靠后者找到）；
//   把玩家传送到目标树后方 45m 处正对树、开全油门冲刺撞击：
//   Phase1：每 0.3s 打印追踪日志（位置/车速/静态撞击/最大冲击/树木统计）；一旦树木记录出现 active（正在倒）或 settled（已躺稳）
//     说明 [P26QA] TreeUprooted 已触发，截 Tree_Hit 进入 Phase2；9 秒内没撞断则截 Tree_Fail 并退出；
//   Phase2：0.5s 后截 Tree_Fall，3.5s 后打印结果日志并截 Tree_After，进入收尾；
//   Phase3：0.5s 后退出自动化。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoTree(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		if (Player) Player->SetAutoPilot(false);
		AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoPhase == 0)
	{
		AutoPhaseTime += Dt;
		if (AutoPhaseTime < 2.0f) return; // ── 等近层流式散布 cell 生成并登记碰撞体 ──
		// ── 找目标树：玩家周围 110m，再沿 10 个赛段各 4 个采样点（t=0.15/0.385/0.62/0.855）140m 内找最近的一棵 ──
		const FVector PM = Player->GetChassisWorldPosM() * 100.f;
		FVector TC = FVector::ZeroVector; float TR = 0.f, TZMin = 0.f, TZMax = 0.f;
		int32 ColIdx = World->FindNearestTreeCollider(PM, 11000.f, TC, TR, TZMin, TZMax);
		if (ColIdx < 0)
		{
			float BestD2 = 14000.f * 14000.f;
			for (int32 St = 0; St < 10 && ColIdx < 0; ++St)
			{
				for (int32 S = 0; S < 4; ++S)
				{
					const FVector P = World->SinaiStagePointCm(St, 0.15f + 0.235f * S);
					FVector C2; float R2, A2, B2;
					const int32 CI = World->FindNearestTreeCollider(P, 14000.f, C2, R2, A2, B2);
					if (CI >= 0)
					{
						const float D2 = FVector::DistSquared2D(P, C2);
						if (D2 < BestD2) { BestD2 = D2; ColIdx = CI; TC = C2; TR = R2; TZMin = A2; TZMax = B2; }
					}
				}
			}
		}
		if (ColIdx < 0)
		{
			UE_LOG(LogTemp, Display, TEXT("[P43QA] TreeTest: no standing tree collider found"));
			ExitAutoDemo();
			return;
		}
		int32 Tot, Stand, Act, Set;
		World->GetTreeKnockStats(Tot, Stand, Act, Set);
		// ── 把玩家放到目标树 -X 方向 45m 处，正对 +X 冲刺 ──
		const FVector Aim(1.f, 0.f, 0.f);
		const FVector S = TC - Aim * 4500.f;
		Player->SetAutoPilot(false);
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(S.X, S.Y, Aim, true);
		Player->ResetQaStats();
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoPhase = 1; AutoPhaseTime = 0.f; AutoShotIdx = 0; AutoDiagTimer = 0.f;
		AutoStatA = TC.Z; AutoStatB = TR;
		UE_LOG(LogTemp, Display, TEXT("[P43QA] TreeTest start: col#%d center=(%.0f,%.0f,%.0f) R=%.0f Z=[%.0f,%.0f] trees=%d standing=%d start=(%.0f,%.0f)"),
			ColIdx, TC.X, TC.Y, TC.Z, TR, TZMin, TZMax, Tot, Stand, S.X, S.Y);
		return;
	}
	if (AutoPhase == 1)
	{
		AutoPhaseTime += Dt;
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		AutoDiagTimer -= Dt;
		if (AutoDiagTimer <= 0.f)
		{
			AutoDiagTimer = 0.30f;
			int32 Tot, Stand, Act, Set;
			World->GetTreeKnockStats(Tot, Stand, Act, Set);
			const FVector PM = Player->GetChassisWorldPosM() * 100.f;
			UE_LOG(LogTemp, Display, TEXT("[P43QA] TreeTest trace t=%.2f pos=(%.0f,%.0f,%.0f) spd=%.1f static=%d maxImpact=%.2f trees=%d standing=%d active=%d settled=%d"),
				AutoPhaseTime, PM.X, PM.Y, PM.Z, Player->GetForwardSpeed(), Player->QaStaticHits, Player->QaMaxImpactMps, Tot, Stand, Act, Set);
		}
		int32 Tot, Stand, Act, Set;
		World->GetTreeKnockStats(Tot, Stand, Act, Set);
		// ── 撞断判定：有树进入 active（倾倒中）或 settled（已躺稳）即成功 ──
		if (Act > 0 || Set > 0)
		{
			if (AutoShotIdx == 0) { TakeShot(TEXT("Tree_Hit")); ++AutoShotIdx; }
			AutoPhase = 2; AutoPhaseTime = 0.f;
			return;
		}
		if (AutoPhaseTime >= 9.f)
		{
			TakeShot(TEXT("Tree_Fail"));
			UE_LOG(LogTemp, Display, TEXT("[P43QA] TreeTest FAIL: static=%d maxImpact=%.2f speed=%.1f trees=%d standing=%d"),
				Player->QaStaticHits, Player->QaMaxImpactMps, Player->GetForwardSpeed(), Tot, Stand);
			Player->ClearScriptedInput();
			ExitAutoDemo();
		}
		return;
	}
	if (AutoPhase == 2)
	{
		AutoPhaseTime += Dt;
		if (AutoShotIdx == 1 && AutoPhaseTime >= 0.5f) { TakeShot(TEXT("Tree_Fall")); ++AutoShotIdx; }
		if (AutoPhaseTime >= 3.5f)
		{
			int32 Tot, Stand, Act, Set;
			World->GetTreeKnockStats(Tot, Stand, Act, Set);
			UE_LOG(LogTemp, Display, TEXT("[P43QA] TreeTest done: static=%d maxImpact=%.2f trees=%d standing=%d active=%d settled=%d"),
				Player->QaStaticHits, Player->QaMaxImpactMps, Tot, Stand, Act, Set);
			TakeShot(TEXT("Tree_After"));
			Player->ClearScriptedInput();
			AutoPhase = 3; AutoPhaseTime = 0.f;
		}
		return;
	}
	AutoPhaseTime += Dt;
	if (AutoPhaseTime >= 0.5f) ExitAutoDemo();
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoNav（AutoMode=27 nav）—— P44 领航系统（路书 HUD）QA 巡游：
//   Stage 0：StartEvent(0) 并启用自动驾驶；进入 Racing 后（AutoPhase 0）把玩家传送到 -NavStage 指定赛段
//     （默认 1 = SS2 北沙海多弯段）段内 -NavAtM 米处（默认段长 30%），对齐门目标并给脚本油门；
//   AutoPhase 1：翻转 >1.2s 或卡住 >2.6s 自动复位；每 0.5s 打印 [P44QA] Nav 日志（进度/横向偏移/当前路书项
//     ——弯道为方向+强度 R4/L2，直道分段为 S 如 S362——距离/是否弯中/修饰/后续两项/车速）；
//     每 5.5s 截一张 Nav_xx（最多 9 张）；-NavTime（默认 62s）后退出。
//   P44b 修复：Phase 1 原先未累加 AutoPhaseTime，导致 -NavTime 超时永远不触发、日志 t 恒为 0。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoNav(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		if (Player) Player->SetAutoPilot(true);
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoPhase = 0;
		AutoPhaseTime = 0.f;
		AutoShotIdx = 0;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	AutoStageTime += Dt;

	// Phase 0：传送到指定赛段内位置（默认 SS2 的 30% 处），对齐门目标并给脚本油门
	if (AutoPhase == 0)
	{
		int32 Stage = 1;
		FParse::Value(FCommandLine::Get(), TEXT("NavStage="), Stage);
		Stage = FMath::Clamp(Stage, 0, FuelConst::SinaiStageCount - 1);
		const float StageLenM = FMath::Max(1.f, World->SinaiStageLengthM(Stage));
		float AtM = -1.f;
		if (!FParse::Value(FCommandLine::Get(), TEXT("NavAtM="), AtM)) AtM = 0.30f * StageLenM;
		AtM = FMath::Clamp(AtM, 20.f, FMath::Max(40.f, StageLenM - 80.f));
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(Stage, FMath::Clamp(AtM / StageLenM, 0.01f, 0.97f), &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->ClearScriptedInput();
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = Stage;
		const int32 TargetGate = FFuelTracks::GateControl(0, Stage);
		Player->SetTargetControl(TargetGate);
		World->SetCheckpointMarker(SelectedEvent, TargetGate, true);
		Player->SetAutoPilot(true);
		Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
		// 触发路书构建并打印统计（[P44QA] PaceRoute）
		const FFuelPaceRoute* PR0 = FFuelCopilot::GetRoute(0);
		UE_LOG(LogTemp, Display, TEXT("[P44QA] NavStart stage=%d atM=%.0f notes=%d"), Stage, AtM, PR0 ? PR0->Notes.Num() : 0);
		AutoPhase = 1;
		AutoPhaseTime = 0.f;
		AutoShotIdx = 0;
		AutoDiagTimer = 0.f;
		AutoPendingShotTimer = 0.f;
		return;
	}

	// P44b：Phase 1 计时累加（日志时间戳与 -NavTime 超时退出都依赖它）
	AutoPhaseTime += Dt;

	// 自动复位（与 AutoDemoSinai 一致：翻转 >1.2s 或卡住 >2.6s 放回赛道）
	if (Player->FlipTimer > 1.2f || Player->StuckTimer > 2.6f)
	{
		UE_LOG(LogTemp, Log, TEXT("[P44QA] Nav reset seq=%d flip=%.2f stuck=%.2f prog=%.0f"), Player->RaceSeq, Player->FlipTimer, Player->StuckTimer, Copilot.ProgressM);
		Player->RecoverToTrack(true);
		Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
		++Player->Resets;
	}

	// 每 0.5s 打印领航状态日志：弯道项输出 "R4"/"L2"，直道分段项输出 "S" + 该分段长度（如 S362）
	AutoDiagTimer -= Dt;
	if (AutoDiagTimer <= 0.f)
	{
		AutoDiagTimer = 0.5f;
		if (const FFuelPaceRoute* PR = FFuelCopilot::GetRoute(SelectedEvent))
		{
			auto NoteTag = [](const FFuelPaceNote& N) -> FString
			{
				if (N.bStraight) return FString::Printf(TEXT("S%d"), FMath::RoundToInt(N.LengthM));
				return FString::Printf(TEXT("%s%d"), N.AngleDeg > 0.f ? TEXT("R") : TEXT("L"), N.Severity);
			};
			FFuelPaceQuery Q;
			FFuelCopilot::Query(*PR, Copilot.ProgressM, Q);
			if (Q.CurIndex >= 0)
			{
				const FFuelPaceNote& N0 = PR->Notes[Q.CurIndex];
				// P45：日志追加 路面类型 / 是否松软 / 下一次路面变化(类型@距离) / 当前路书项地形特征位
				UE_LOG(LogTemp, Display, TEXT("[P44QA] Nav t=%.1f prog=%.0f/%.0f lat=%.1f cur=%s dist=%.0f in=%d mod=%d up1=%s:%.0f up2=%s:%.0f up3=%s:%.0f spd=%.0f | surf=%s loose=%d nxt=%s@%.0f fl=%x"),
					AutoPhaseTime, Copilot.ProgressM, PR->LengthM, Copilot.LateralM,
					*NoteTag(N0), Q.CurDistM, Q.bInCorner ? 1 : 0, (int32)N0.Modifier,
					Q.Count > 0 ? *NoteTag(PR->Notes[Q.UpIndex[0]]) : TEXT("-"), Q.Count > 0 ? Q.UpDistM[0] : 0.f,
					Q.Count > 1 ? *NoteTag(PR->Notes[Q.UpIndex[1]]) : TEXT("-"), Q.Count > 1 ? Q.UpDistM[1] : 0.f,
					Q.Count > 2 ? *NoteTag(PR->Notes[Q.UpIndex[2]]) : TEXT("-"), Q.Count > 2 ? Q.UpDistM[2] : 0.f,
					Player->GetForwardSpeed(),
					FFuelCopilot::SurfaceLocKey(Q.Surface), Q.bSurfaceLoose ? 1 : 0,
					FFuelCopilot::SurfaceLocKey(Q.NextSurface), Q.NextSurfaceDistM, (uint32)N0.Flags);
			}
			else
			{
				UE_LOG(LogTemp, Display, TEXT("[P44QA] Nav t=%.1f prog=%.0f/%.0f lat=%.1f cur=none done=%d spd=%.0f | surf=%s loose=%d nxt=%s@%.0f"), AutoPhaseTime, Copilot.ProgressM, PR->LengthM, Copilot.LateralM, Q.bRouteDone ? 1 : 0, Player->GetForwardSpeed(),
					FFuelCopilot::SurfaceLocKey(Q.Surface), Q.bSurfaceLoose ? 1 : 0, FFuelCopilot::SurfaceLocKey(Q.NextSurface), Q.NextSurfaceDistM);
			}
		}
	}

	// P95：-GndQa=<秒> 时按间隔打印一次全车可见网格逐顶点穿地深度（动态行驶回归验证用）
	float GndQaInt = 0.f;
	if (AutoPhaseTime > 2.f && FParse::Value(FCommandLine::Get(), TEXT("GndQa="), GndQaInt) && GndQaInt > 0.05f)
	{
		if (FMath::FloorToInt(AutoPhaseTime / GndQaInt) != FMath::FloorToInt((AutoPhaseTime - Dt) / GndQaInt))
		{
			Player->QaLogMeshPenetration(TEXT("nav"));
		}
	}

	// 周期截图（每 5.5s 一张，最多 9 张）
	AutoPendingShotTimer += Dt;
	if (AutoPendingShotTimer >= 5.5f && AutoShotIdx < 9)
	{
		AutoPendingShotTimer = 0.f;
		TakeShot(FString::Printf(TEXT("Nav_%02d"), AutoShotIdx));
		++AutoShotIdx;
	}

	// 超时退出（默认 62s，可用 -NavTime= 覆盖）
	float NavTime = 62.f;
	FParse::Value(FCommandLine::Get(), TEXT("NavTime="), NavTime);
	if (AutoPhaseTime >= NavTime)
	{
		Player->ClearScriptedInput();
		UE_LOG(LogTemp, Display, TEXT("[P44QA] NavTest done shots=%d prog=%.0f seq=%d resets=%d"), AutoShotIdx, Copilot.ProgressM, Player->RaceSeq, Player->Resets);
		ExitAutoDemo();
	}
}
