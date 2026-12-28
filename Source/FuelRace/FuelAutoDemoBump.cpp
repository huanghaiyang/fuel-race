// ============================================================================
// 文件：FuelAutoDemoBump.cpp
// 所属模块：GameMode / 自动巡游实现 —— P58 地形突起弹飞巡检（AutoMode 32 bump）
// 文件职责：
//   - AutoDemoBump（AutoMode=32，可选 -BumpEvent=0|3|4|5 默认 0、-BumpFracs=0.30,0.60,0.85、-BumpDrive=4.6）：
//     AutoStage 0：读命令行 → StartEvent(Ev)，按“赛段 × 分数”生成巡检段表（SinaiStagePointCm 沿激活赛事中心线取点）；
//     AutoStage 1：等进入 Racing 后锁自动驾驶+脚本油门，开始逐段巡检；
//     AutoStage 2：每段把玩家车 PlaceOnGround 到路线中心线该分数点（车头沿路线切线），设 RaceSeq/TargetControl 指向该赛段终点门，
//       油门到底沿路线行驶 DriveSec 秒（途中翻转>1.2s 或卡住>2.6s 立即判该段 RESET 并跳到下一段），
//       结束后打印 `[P58QA] bump seg=...` 一行（最大滞空/最大向上速度/最大净向上加速度/护板探针穿透与力峰值/车身穿地/俯仰峰/静态碰撞/复位）；
//     AutoStage 3：打印全局最差值 `[P58QA] bump summary ...` 后退出。
//   验收用途：对比“地形小突起弹飞车辆”修复前后的数值（修复前小突起上 upG 可达 20~50g、maxVz 10~25 m/s、air 0.5~2 s；修复后 upG 回落到悬挂上限、maxVz 低、air 短）。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// ----------------------------------------------------------------------------
// 函数：AutoDemoBump（AutoMode=32 bump）—— P58 地形突起弹飞巡检（流程详见文件头）。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoBump(float Dt)
{
	// ── 跨帧状态：巡检段表（Stage, Frac）、赛事索引、已测段数、参数与全局最差值 ──
	struct FSeg { int32 Stage; float Frac; };
	static TArray<FSeg> Segs;
	static int32 BumpEv = 0;
	static int32 SegIdx = 0;
	static float DriveSec = 4.6f;
	static int32 SegResets = 0;
	static float WorstAir = 0.f, WorstVz = 0.f, WorstUpG = 0.f, WorstProbePen = 0.f, WorstProbeG = 0.f;
	static float WorstBodyPen = 0.f, WorstPitch = 0.f;
	static bool bDriving = false;

	if (AutoStage == 0)
	{
		int32 Ev = 0;
		FParse::Value(FCommandLine::Get(), TEXT("BumpEvent="), Ev);
		if (Ev != 3 && Ev != 4 && Ev != 5) Ev = 0;
		BumpEv = Ev;
		DriveSec = 4.6f;
		FParse::Value(FCommandLine::Get(), TEXT("BumpDrive="), DriveSec);
		DriveSec = FMath::Clamp(DriveSec, 1.5f, 12.f);
		FString FracStr = TEXT("0.30,0.60,0.85");
		FParse::Value(FCommandLine::Get(), TEXT("BumpFracs="), FracStr);
		TArray<float> Fracs;
		{
			TArray<FString> Parts;
			FracStr.ParseIntoArray(Parts, TEXT(","), true);
			for (const FString& P : Parts)
			{
				const float F = FCString::Atof(*P);
				if (F > 0.02f && F < 0.98f) Fracs.Add(F);
			}
		}
		if (Fracs.Num() == 0) { Fracs.Add(0.30f); Fracs.Add(0.60f); Fracs.Add(0.85f); }
		Segs.Reset();
		const int32 NumStages = FMath::Clamp(FFuelTracks::GateCount(Ev), 1, FuelConst::SinaiStageCount);
		for (int32 St = 0; St < NumStages; ++St)
		{
			for (float F : Fracs) Segs.Add({ St, F });
		}
		SegIdx = 0;
		SegResets = 0;
		WorstAir = WorstVz = WorstUpG = WorstProbePen = WorstProbeG = WorstBodyPen = WorstPitch = 0.f;
		bDriving = false;
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f;
		StartEvent(Ev);
		UE_LOG(LogTemp, Log, TEXT("[P58QA] bump start event=%d stages=%d segments=%d drive=%.1fs"), Ev, NumStages, Segs.Num(), DriveSec);
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;

	if (AutoStage == 1)
	{
		// ── 倒计时结束进入 Racing：开启自动驾驶 + 脚本油门，准备逐段传送 ──
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->SetAutoPilot(true);
		AutoStage = 2; AutoPhase = 0; AutoPhaseTime = 0.f; bDriving = false;
		return;
	}

	if (AutoStage == 2)
	{
		if (SegIdx >= Segs.Num())
		{
			Player->ClearScriptedInput();
			UE_LOG(LogTemp, Log, TEXT("[P58QA] bump summary ev=%d segs=%d resets=%d worstAir=%.2f worstVz=%.1f worstUpG=%.1f worstProbePen=%.0f worstProbeG=%.1f worstBodyPen=%.1f worstPitch=%.1f"),
				BumpEv, Segs.Num(), SegResets, WorstAir, WorstVz, WorstUpG, WorstProbePen, WorstProbeG, WorstBodyPen, WorstPitch);
			AutoStage = 3; AutoStageTime = 0.f;
			return;
		}
		if (!bDriving)
		{
			// ── 开始新的一段：PlaceOnGround 到路线中心线 → 目标门/检查点标记 → 脚本油门 → 清 QA 统计 ──
			const FSeg& Sg = Segs[SegIdx];
			FVector Dir;
			const FVector P = World->SinaiStagePointCm(Sg.Stage, Sg.Frac, &Dir);
			Dir.Z = 0.f;
			if (!Dir.Normalize()) Dir = FVector::ForwardVector;
			Player->ClearScriptedInput();
			Player->SetFrozen(false);
			Player->SetControlsEnabled(true);
			Player->PlaceOnGround(P.X, P.Y, Dir, true);
			Player->RaceSeq = Sg.Stage;
			const int32 TargetGate = FFuelTracks::GateControl(BumpEv, FMath::Min(Sg.Stage, FFuelTracks::GateCount(BumpEv) - 1));
			Player->SetTargetControl(TargetGate);
			World->SetCheckpointMarker(BumpEv, TargetGate, true);
			Player->SetAutoPilot(true);
			Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
			Player->ResetQaStats();
			AutoPhaseTime = DriveSec;
			bDriving = true;
			return;
		}
		// ── 行驶中：计时递减；翻转>1.2s 或卡住>2.6s 判该段 RESET 提前结束 ──
		AutoPhaseTime -= Dt;
		bool bEnd = AutoPhaseTime <= 0.f;
		bool bResetSeg = false;
		if (Player->FlipTimer > 1.2f || Player->StuckTimer > 2.6f)
		{
			bResetSeg = true;
			bEnd = true;
		}
		if (bEnd)
		{
			const FSeg& Sg = Segs[SegIdx];
			const FVector PM = Player->GetChassisWorldPosM();
			const float T = DriveSec - AutoPhaseTime;
			if (bResetSeg) ++SegResets;
			WorstAir = FMath::Max(WorstAir, Player->QaAirTimePeak);
			WorstVz = FMath::Max(WorstVz, Player->QaMaxVelZMps);
			WorstUpG = FMath::Max(WorstUpG, Player->QaMaxUpAccelG);
			WorstProbePen = FMath::Max(WorstProbePen, Player->QaProbeMaxPenCm);
			WorstProbeG = FMath::Max(WorstProbeG, Player->QaProbeMaxForceG);
			WorstBodyPen = FMath::Max(WorstBodyPen, Player->QaMaxBodyPenCm);
			WorstPitch = FMath::Max(WorstPitch, Player->QaPitchPeakDeg);
			UE_LOG(LogTemp, Log, TEXT("[P58QA] bump seg=%d/%d ev=%d stage=%d frac=%.2f t=%.1f spd=%.0f air=%.2f maxVz=%.1f upG=%.1f probePen=%.0f probeG=%.1f probeSteps=%d bodyPen=%.1f pitch=%.1f static=%d reset=%d pos=(%.0f,%.0f,%.0f)"),
				SegIdx + 1, Segs.Num(), BumpEv, Sg.Stage, Sg.Frac, T, Player->GetForwardSpeed(),
				Player->QaAirTimePeak, Player->QaMaxVelZMps, Player->QaMaxUpAccelG,
				Player->QaProbeMaxPenCm, Player->QaProbeMaxForceG, Player->QaProbeSteps,
				Player->QaMaxBodyPenCm, Player->QaPitchPeakDeg, Player->QaStaticHits, bResetSeg ? 1 : 0,
				PM.X, PM.Y, PM.Z);
			Player->FlipTimer = 0.f;
			Player->StuckTimer = 0.f;
			++SegIdx;
			bDriving = false;
			AutoPhaseTime = 0.f;
		}
		return;
	}

	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 0.5f) ExitAutoDemo();
	}
}