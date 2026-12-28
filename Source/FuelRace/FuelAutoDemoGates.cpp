// ============================================================================
// 文件：FuelAutoDemoGates.cpp
// 所属模块：GameMode / 自动巡游实现 —— P56 检查点拱门巡检（AutoMode 31 gates）
// 文件职责：
//   - AutoDemoGates（AutoMode=31，可选 -GateEvent=0|3|4|5，默认 0）：
//     AutoStage 0：读命令行 -GateEvent → StartEvent(Ev)，镜头表 = 起点控制点 0（发车龙门）+ 该赛事每个门（GateControl）；
//     AutoStage 1：等进入 Racing 后锁住玩家（关自动驾驶、禁控、冻结）；
//     AutoStage 2：逐个镜头把玩家车沿路线放到拱门前方 46m（触发半径 36m 之外，不会提前触发检查点）、车头朝门架，
//       同步目标控制点并 SetCheckpointMarker 显示检查点标记，停 2.6s 等该区段流送稳定后截图
//       Gate_00_Start / Gate_01 .. Gate_NN，同时打印 [FR-GATE] tour 日志（锚点指标 + flareActive 应为 0 = 检查点无烟雾）；
//     AutoStage 3：全部拍完停 0.8s 后退出。
//   验收要点：每个检查点都有拱门；门架两腿落地不悬空（平地或坡顶选址 + 横梁随横坡贴合）；检查点不再有烟雾柱。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// ----------------------------------------------------------------------------
// 函数：AutoDemoGates（AutoMode=31 gates）—— P56 检查点拱门巡检（流程详见文件头）。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoGates(float Dt)
{
	// ── 跨帧状态：镜头表（每项 = 门控制点下标；首项为起点 0）、赛事索引 ──
	static TArray<int32> ShotCtrls;
	static int32 ShotEvent = 0;

	if (AutoStage == 0)
	{
		int32 Ev = 0;
		FParse::Value(FCommandLine::Get(), TEXT("GateEvent="), Ev);
		if (Ev != 3 && Ev != 4 && Ev != 5) Ev = 0;
		ShotEvent = Ev;
		ShotCtrls.Reset();
		ShotCtrls.Add(0);
		const int32 GateN = FFuelTracks::GateCount(Ev);
		for (int32 G = 0; G < GateN; ++G) ShotCtrls.Add(FFuelTracks::GateControl(Ev, G));
		AutoShotIdx = 0;
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f;
		StartEvent(Ev);
		UE_LOG(LogTemp, Log, TEXT("[FR-GATE] tour start event=%d shots=%d (start + %d gates)"), Ev, ShotCtrls.Num(), GateN);
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;

	if (AutoStage == 1)
	{
		// ── 倒计时结束进入 Racing：关自动驾驶、锁控制并冻结，准备逐门传送到位 ──
		Player->ClearScriptedInput();
		Player->SetAutoPilot(false);
		Player->SetControlsEnabled(false);
		Player->SetFrozen(true);
		AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}

	if (AutoStage == 2)
	{
		if (AutoShotIdx >= ShotCtrls.Num()) { AutoStage = 3; AutoStageTime = 0.f; return; }
		if (AutoStageTime <= 0.f)
		{
			const int32 Ctrl = ShotCtrls[AutoShotIdx];
			const FGateAnchor& A = FFuelTracks::GateAnchor(ShotEvent, Ctrl);
			// ── 玩家停在拱门前方 46m（> 触发半径 36m，不提前触发检查点），车头朝门架 ──
			const FVector P = A.PosCm - A.Dir * 4600.f;
			Player->PlaceOnGround(P.X, P.Y, A.Dir, true);
			Player->RaceSeq = 0;
			Player->SetTargetControl(Ctrl);
			World->SetCheckpointMarker(ShotEvent, Ctrl, true);
			AutoStageTime = 2.6f;
			UE_LOG(LogTemp, Log, TEXT("[FR-GATE] tour shot=%d ctrl=%d anchor=(%.0f,%.0f) ds=%+.0fm tier=%d glon=%.1f%% gcross=%.1f%% crest=%d flareActive=%d"),
				AutoShotIdx, Ctrl, A.PosCm.X, A.PosCm.Y, A.DsM, A.Tier, A.GlonPct, A.GcrossPct, A.bCrest ? 1 : 0, World->IsFlareActive() ? 1 : 0);
			return;
		}
		AutoStageTime -= Dt;
		if (AutoStageTime <= 0.f)
		{
			TakeShot(AutoShotIdx == 0 ? FString(TEXT("Gate_00_Start")) : FString::Printf(TEXT("Gate_%02d"), AutoShotIdx));
			++AutoShotIdx;
			AutoStageTime = 0.f;
			if (AutoShotIdx >= ShotCtrls.Num()) { AutoStage = 3; AutoStageTime = 0.f; }
		}
		return;
	}

	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 0.8f) ExitAutoDemo();
	}
}