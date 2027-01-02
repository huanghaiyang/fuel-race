// ============================================================================
// 文件：FuelAutoDemoMisc.cpp
// 所属模块：GameMode / 自动巡游实现（拍照、性能、网格、全景、摆件、沙暴、沙盒、默认巡游、车轮抛射等杂项巡游）
// 文件职责（每个函数对应一个 -AutoMode 编号或默认巡游，由 TickAutoDemo 分发，用 AutoStage/AutoPhase 状态机 + 倒计时/定时器 + TakeShot）：
//   - AutoDemoPhoto（AutoMode=4 photo）：西奈 12 张确定性风景照：12 个镜头表（控制点/赛段/比例/名称：SS01 起点→SS02 沙丘→SS03 峡谷→SS04 海岸
//     (转向 -46°)→SS05 干谷→SS06 盐滩→SS07 山地→SS08 迷宫→SS09 砾石→SS10 城市→终点→终点线），每次传送到赛段采样点并保持 3.2s 让纹理流送稳定后截图。
//   - AutoDemoCol（AutoMode=8 col）：路线净空审计：调用 World->LogRouteClearance(6.0, 1.15) 输出 BLOCK/TIGHT 条目后 0.6s 退出。
//   - AutoDemoCell（AutoMode=11 cell）：单网格单元 QA：开启开发网格、等待倒计时结束，按 -Cell= 单元名（A1..S20）+ -CellOff= 米偏移 + -CellYaw=
//     （可选朝向）瞬移，朝向默认取最近路线采样点的切向；停 2.4s 后截 Cell_<名> 图，正常/非法单元处理，1.0s 后退出。
//   - AutoDemoFHProbe（AutoMode=22 fhprobe）：P21 空心散布近景探针：在 -ProbeStage=（默认 7=SS8 迷宫，夹 0..9）赛段上按 -ProbeFracs=（逗号分隔，
//     默认 {0.40,0.43,0.45,0.47,0.49,0.52}）多个比例沿中线停车，每处停 2.6s 截 FH_S<赛段>_f<千分比> 近景，用于检查 FH 岩石/植物反照率与 AO。
//   - AutoDemoPerf（AutoMode=12 perf）：固定视角性能审计：传送到 SS2 16% 处自动驾驶 5~AutoRaceCaptureTime 秒，按原始帧时间（不做 50ms 夹取）
//     统计平均帧耗时/FPS，并采 GPU 帧时间（RHIGetGPUFrameCycles）；可选环境变量 FR_PROFILE_GPU=1 在启动约 3s 时触发 ProfileGPU 表，
//     FR_PERF_SHOTS=1 定时截 4 张 PERF_driveN 图（默认不开启以免卡顿污染计时）；结束时输出 PERF avg/gpu/cpu 日志并退出。
//   - AutoDemoOverview（AutoMode=13 overview）：40km 地图尺度巡游：生成高空调自由相机 OverviewCam 并隐藏 HUD，按阶段依次移动相机截
//     Overview_Coast_40km（红海海岸）、Overview_Erg_40km（远景沙海）、Overview_RouteFootprint_40km（拉力走廊）、DuneRidge_SS02_Air（SS2 沙丘空中）、
//     DuneRidge_SS08_Air（SS8 沙丘空中），最后 0.9s 退出。
//   - AutoDemoProps（AutoMode=18 props）：Sculta 摆件近景巡游：以起点/前向/右向为基准，在 PADDOCK 区域 4 个机位（宽景/摆件排/燃油/赛段锥桶）
//     传送到位停 2.6s 截 SP01..SP04。
//   - AutoDemoStorm（AutoMode=9 storm）：沙暴引擎巡游：SS2 22% 处停车冻结、强制沙暴（瞬时），Phase1 静止 15.5s 观察沙暴渐强、飞沙与沙堆堆积并每 4s
//     截 Storm_01..07；15.5s 后解锁自动驾驶穿过沙暴；28s 输出沙暴指标与帧统计并退出。
//   - AutoDemoSandbox（AutoMode=10 sandbox）：P0 沙暴算法沙盒：SS2 22% 处停车晴天，相机稳定 0.6s 后在视野前右方生成 AFuelSandboxActor 并
//     InitSandbox（并排三个模型：GPU 沙床、局部 3D 欧拉尘体积+光线步进、TwisterForge 风格龙卷风粒子平流）；2.5s 起每 3s 截 Sandbox_01..06 并
//     记录诊断，19.5s 输出帧统计并退出。
//   - AutoDemoDefault：未指定 -AutoMode 时的默认巡游：标题(01_Title)→车库(02_Garage)→赛事路线(03_Events)→开赛自动驾驶(04..07_Race_Action)→
//     结算(08_Results)→退出。
//   - AutoDemoSpray（AutoMode=21 spray）：P19 车轮沙石抛射 QA：SS2 16% 处自动驾驶全油门；Phase A（Stage2）原车追尾相机截 Spray_chase1..4；
//     7.6s 后生成后侧低机位跟随相机 SprayCam（车后 6.6m、左侧 3.4m、上方 1.75m，注视车身上方 42cm，隐藏 HUD），把车放回起点重跑；
//     Phase B（Stage3）每帧更新相机位置朝向，按时间截 Spray_rear1..6，6.4s 后输出完成日志并退出。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "RenderTimer.h"
#include "Components/PrimitiveComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "UObject/UObjectIterator.h"
#include "DynamicRHI.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/HUD.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "EngineUtils.h"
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




	// Sinai deterministic photo tour: park the player at each stage's signature point and capture it.
// ----------------------------------------------------------------------------
// 函数：AutoDemoPhoto（AutoMode=4）—— 西奈 12 张风景照巡游（详见文件头）：StartEvent(0) 后冻结玩家；每张先把玩家贴地传到赛段采样点（SS4 额外
//   转向 -46°），赛段序号同步，停 3.2s 等 4K 地面/道路贴图流送完成（避免 SS03/SS05 低 mip 模糊）再截图，全部完成后 1.2s 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoPhoto(float Dt)
{
	// ── 12 个镜头表：回退控制点 ShotCtrl、赛段 ShotStage、截图名 ShotName（SS01_Start .. SS10_FinishLine）──
	static const int32 ShotCtrl[12] = { 0, 5, 13, 30, 32, 39, 46, 51, 57, 62, 64, 64 };
	static const int32 ShotStage[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9 };
	static const TCHAR* ShotName[12] = {
		TEXT("SS01_Start"), TEXT("SS02_Dunes"), TEXT("SS03_Canyon"), TEXT("SS04_Coast"),
		TEXT("SS05_Wadi"), TEXT("SS06_SaltFlat"), TEXT("SS07_Mountain"), TEXT("SS08_Maze"),
		TEXT("SS09_Gravel"), TEXT("SS10_City"), TEXT("SS10_Finish"), TEXT("SS10_FinishLine")
	};
	const int32 ShotCount = 12;
	static bool bQaCleared = false; // P91：photo QA 只在首次进入 Racing 时强制晴天一次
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
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player)
		{
			// P91 QA：锁定晴天，避免沙尘暴雾霾遮住红海与地表岩石贴图验证
			if (!bQaCleared) { bQaCleared = true; if (World) { World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(10.f); } }
			if (AutoShotIdx < ShotCount)
			{
				if (AutoStageTime <= 0.f)
				{
					const int32 Ctrl = ShotCtrl[AutoShotIdx];
					// Shots that must sit exactly on the carved road ribbon use the world's route sampler; the rest
					// park on a control point. SS4 faces diagonally across the coast, the finish shot rolls through the arch.
					FVector P, D;
					// P2: every shot rides the re-laid Sinai route via the stage sampler. The old control-point table
					// (indices 39..64) was stale after the Gaea re-layout and clamped to the last control for four shots,
					// which is why SS06 / SS08 / SS09 / SS10 all parked on the same off-route flat and showed a grid floor.
					// ── P2：统一使用赛段采样器的比例表 ShotFrac（旧控制点索引在 Gaea 重排路线后失效）；SS4(索引3) 朝向额外右转 46° 面向海岸 ──
					static const float ShotFrac[12] = { 0.012f, 0.12f, 0.30f, 0.92f, 0.35f, 0.45f, 0.52f, 0.40f, 0.42f, 0.56f, 0.90f, 0.86f };
					if (World) { P = World->SinaiStagePointCm(ShotStage[AutoShotIdx], ShotFrac[AutoShotIdx], &D); if (AutoShotIdx == 3) D = FRotator(0.f, -46.f, 0.f).RotateVector(D); }
					else { P = FFuelTracks::ControlPosCm(0, Ctrl); D = FFuelTracks::ControlDir(0, Ctrl); }

					Player->PlaceOnGround(P.X, P.Y, D, true);
					// Keep the HUD stage strip in sync with the stage the shot belongs to.
					Player->RaceSeq = ShotStage[AutoShotIdx];
					// P1: 3.2 s settle so freshly revealed 4K ground / road textures finish streaming before the capture
					// (1.6 s caught low mips on teleports to a brand-new stage: SS03 / SS05 came out blurry).
					// ── P1：每张镜头前 3.2 秒稳定等待，让新赛段的 4K 贴图完成流送后再截 ──
					AutoStageTime = 3.2f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					// ── 稳定后截图并进入下一镜头 ──
					TakeShot(ShotName[AutoShotIdx]);
					AutoShotIdx++;
					AutoStageTime = 0.f;
				}
			}
			else
			{
				AutoStage = 9; AutoStageTime = 0.f;
			}
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
	return;
}

	// QA: static collider clearance audit against the Sinai racing line (logs BLOCK / TIGHT entries, then exits).
// 函数：AutoDemoCol（AutoMode=8）—— 路线净空审计：输出 World->LogRouteClearance(6.0f, 1.15f) 的 BLOCK/TIGHT 日志后 0.6s 退出 ──
void AFuelGameMode::AutoDemoCol(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1;
		// ── 运行净空审计（路线两侧 6m 范围、1.15 倍车宽余量）──
		if (World) World->LogRouteClearance(6.0f, 1.15f);
	}
	AutoStageTime += Dt;
	if (AutoStageTime > 0.6f) ExitAutoDemo();
	return;
}

	// Dev cell jump: park on one QA-matrix cell and take a single shot, so a defect inside one 100 m cell can be
	// inspected in ~20 s instead of replaying the whole 10-stage rally.
// ----------------------------------------------------------------------------
// 函数：AutoDemoCell（AutoMode=11）—— 单 QA 网格单元巡游（详见文件头）：开启开发网格、等待倒计时结束后按 -Cell/-CellOff/-CellYaw 传送，
//   停 2.4s 截 Cell_<单元名>，随后 1.0s 退出；非法单元名直接报错退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoCell(float Dt)
{
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		// ── 开启开发网格（按需懒构建）以便截图中可见单元标签 ──
		if (World) World->SetDevGridVisible(true); // P8: builds the lazy dev grid for cell QA
		if (Player)
		{
			Player->SetAutoPilot(false);
			Player->SetControlsEnabled(false);
			Player->SetFrozen(true);
		}
		AutoStage = 1; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 1)
	{
		// Wait out the 3.9 s start countdown; only then teleport and let the camera/HUD settle for a couple of seconds.
		if (Flow != EFuelFlow::Racing || !Player) return;
		static bool bQaCellCleared = false;
		if (!bQaCellCleared) { bQaCellCleared = true; if (World) { World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(10.f); } }
		if (AutoStageTime <= 0.f)
		{
			AutoStageTime = 2.4f;
			float CX = 0.f, CY = 0.f;
			// ── 解析单元名（A1..S20），非法则报错并退出 ──
			if (!FFuelTerrain::SinaiGridCenterCm(AutoCellName, CX, CY))
			{
				UE_LOG(LogTemp, Error, TEXT("[FuelRace] cell jump: bad -Cell=%s (expected A1..S20)"), *AutoCellName);
				ExitAutoDemo();
				return;
			}
			// ── 单元中心 + 偏移（米→厘米）；朝向默认取最近路线采样点前后两点的切向，-CellYaw 非零时覆盖为指定角度 ──
			const FVector P(CX + AutoCellOffM.X * 100.f, CY + AutoCellOffM.Y * 100.f, 0.f);
			// Face along the nearest point of the Sinai racing line unless -CellYaw overrides it.
			FVector Dir(1.f, 0.f, 0.f);
			const TArray<FVector>& Samples = FFuelTracks::Get(0).Samples;
			if (Samples.Num() > 4)
			{
				int32 BestI = 0;
				float BestD2 = TNumericLimits<float>::Max();
				for (int32 I = 0; I < Samples.Num(); ++I)
				{
					const float DDX = Samples[I].X - P.X, DDY = Samples[I].Y - P.Y;
					const float D2 = DDX * DDX + DDY * DDY;
					if (D2 < BestD2) { BestD2 = D2; BestI = I; }
				}
				Dir = (Samples[FMath::Min(BestI + 2, Samples.Num() - 1)] - Samples[FMath::Max(BestI - 2, 0)]).GetSafeNormal2D();
			}
			// ── 朝向覆盖：把 +X 旋转到 -CellYaw 角度 ──
			if (AutoCellYaw != 0.f) Dir = FRotator(0.f, AutoCellYaw, 0.f).RotateVector(FVector(1.f, 0.f, 0.f));
			int32 NearStage = 0; float NearDist = 0.f;
			FFuelTerrain::SinaiNearest(P.X, P.Y, NearStage, NearDist);
			Player->PlaceOnGround(P.X, P.Y, Dir, true);
			Player->RaceSeq = NearStage;
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] cell jump cell=%s pos=(%.0f,%.0f,%.0f) yaw=%.0f stage=%d offRoute=%.1fm"), *AutoCellName, P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y), FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), NearStage + 1, NearDist * 0.01f);
			return;
		}
		AutoStageTime -= Dt;
		if (AutoStageTime <= 0.f)
		{
			// ── 稳定 2.4s 后截 Cell_<单元名>.png，进入收尾阶段 ──
			TakeShot(FString::Printf(TEXT("Cell_%s"), *AutoCellName));
			AutoStage = 9; AutoStageTime = 0.f;
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.0f) ExitAutoDemo();
	}
	return;
}

// P21 hollow-scatter close-up probe (`-AutoDemo -AutoMode=fhprobe [-ProbeStage=7] [-ProbeFracs=0.42,0.44,0.46]`):
// parks on the stage centreline at several fractions around the SS8 maze hollows and captures the FH rock / plant
// scatter at reading distance, so the albedo calibration / AO can be checked instead of only far silhouettes.
// ----------------------------------------------------------------------------
// 函数：AutoDemoFHProbe（AutoMode=22）—— P21 FH 岩石/植物散布近景探针（详见文件头）：解析 -ProbeStage / -ProbeFracs，冻结玩家，
//   每个比例点沿赛段中线 PlaceOnGround 停 2.6s 后截图 FH_S<st>_f<frac*1000>，完成 1.2s 后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoFHProbe(float Dt)
{
	// ── 探针状态：比例列表（静态保留跨帧）与默认探针赛段 7（SS8 迷宫）──
	static TArray<float> Fracs;
	static int32 ProbeStage = 7;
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
		Fracs.Reset();
		FString FracStr;
		// ── 解析 -ProbeFracs= 逗号分隔列表；未给则用默认 {0.40,0.43,0.45,0.47,0.49,0.52} ──
		if (FParse::Value(FCommandLine::Get(), TEXT("ProbeFracs="), FracStr, false))
		{
			TArray<FString> Parts;
			FracStr.ParseIntoArray(Parts, TEXT(","));
			for (const FString& P : Parts) Fracs.Add(FCString::Atof(*P));
		}
		if (Fracs.Num() == 0)
		{
			for (float F : { 0.40f, 0.43f, 0.45f, 0.47f, 0.49f, 0.52f }) Fracs.Add(F);
		}
		FParse::Value(FCommandLine::Get(), TEXT("ProbeStage="), ProbeStage);
		ProbeStage = FMath::Clamp(ProbeStage, 0, FuelConst::SinaiStageCount - 1);
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player && World)
		{
			// ── 逐点拍摄：赛段中线点 + 切向 → 贴地传送、同步赛段、等 2.6s → 截图并进入下一点 ──
			if (AutoShotIdx < Fracs.Num())
			{
				if (AutoStageTime <= 0.f)
				{
					FVector D;
					// ── 取该赛段指定比例处的位置与切向 ──
					const FVector P = World->SinaiStagePointCm(ProbeStage, Fracs[AutoShotIdx], &D);
					Player->PlaceOnGround(P.X, P.Y, D, true);
					Player->RaceSeq = ProbeStage;
					AutoStageTime = 2.6f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					// ── 截图命名：FH_S<赛段>_f<比例千分位> ──
					TakeShot(FString::Printf(TEXT("FH_S%d_f%03d"), ProbeStage, FMath::RoundToInt(Fracs[AutoShotIdx] * 1000.f)));
					++AutoShotIdx; AutoStageTime = 0.f;
				}
			}
			else
			{
				AutoStage = 9; AutoStageTime = 0.f;
			}
		}
	}
	else if (AutoStage == 9)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.2f) ExitAutoDemo();
	}
}

	// P1: fixed-vantage performance audit (`-AutoDemo -AutoMode=perf [-AutoRaceTime=12]`): drives the SS2 hero
// straight on autopilot for N seconds, logs average frame time / FPS and exits.
// ----------------------------------------------------------------------------
// 函数：AutoDemoPerf（AutoMode=12）—— 固定视角性能审计（详见文件头）：Stage1 传送到 SS2 16% 处自动驾驶；Stage2 每帧累计原始 delta（毫秒）、
//   帧数、GPU 帧时间；约 3s/3.5s 时若 FR_PROFILE_GPU 非空触发 ProfileGPU；FR_PERF_SHOTS 非空时定时截 PERF_driveN；达到窗口后输出
//   PERF 平均/GPU/CPU 帧耗时日志并退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoPerf(float Dt)
{
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		AutoStage = 1; AutoShotIdx = 0;
		// ── Stage 0：开始赛事并清零帧时间累加器（AutoStatA=总毫秒、AutoStatB=帧数、AutoPhaseTime=GPU 总毫秒）──
		AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoStage == 1)
	{
		// ── P96 QA 归因开关（仅性能诊断用，默认全关）：FR_P96_CHEAPTERRAIN=1 把地形材质换成廉价 WorldGridMaterial；
		//    FR_P96_NOBG=1 隐藏 40km 背景粗地形块（M_SinaiTerrain，不含近景 MID_M_SinaiTerrain_0 分块）；
		//    FR_P96_NORUTS=1 隐藏路线印痕网格（M_RouteRuts/M_TireTrack）。用来分别测出地形着色 / 背景几何 / 印痕的实际帧耗。──
		{
			static bool bP96TogglesDone = false;
			if (!bP96TogglesDone)
			{
				bP96TogglesDone = true;
				const bool bCheap = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_CHEAPTERRAIN")).IsEmpty();
				const bool bNoBg = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_NOBG")).IsEmpty();
				const bool bNoRuts = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_NORUTS")).IsEmpty();
				if (bCheap || bNoBg || bNoRuts)
				{
					UMaterialInterface* CheapMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
					int32 NTerrain = 0, NBg = 0, NRuts = 0;
					for (TActorIterator<AActor> It(GetWorld()); It; ++It)
					{
						TArray<UProceduralMeshComponent*> Comps;
						It->GetComponents<UProceduralMeshComponent>(Comps);
						for (UProceduralMeshComponent* C : Comps)
						{
							if (!C || C->GetNumSections() <= 0) continue;
							UMaterialInterface* M = C->GetMaterial(0);
							const FString Mn = M ? M->GetName() : FString();
							if (Mn.Contains(TEXT("RouteRuts")) || Mn.Contains(TEXT("TireTrack")))
							{
								if (bNoRuts) { C->SetVisibility(false); ++NRuts; }
							}
							else if (Mn.Contains(TEXT("SinaiTerrain")))
							{
								const bool bMid = Mn.StartsWith(TEXT("MID_"));
								if (bCheap) { C->SetMaterial(0, CheapMat); ++NTerrain; }
								else if (bNoBg && !bMid) { C->SetVisibility(false); ++NBg; }
							}
						}
					}
					UE_LOG(LogTemp, Display, TEXT("[FuelRace] P96 toggles cheap=%d nobg=%d noruts=%d -> terrain=%d bg=%d ruts=%d"),
						bCheap ? 1 : 0, bNoBg ? 1 : 0, bNoRuts ? 1 : 0, NTerrain, NBg, NRuts);
				}
			}
		}
		// ── P96 QA：FR_P96_EXEC="stat unit;stat scenerendering" 在性能窗口开始前执行控制台命令（配合 FR_PERF_SHOTS 截图看引擎统计），默认关闭 ──
		if (const FString ExecEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_EXEC")); !ExecEnv.IsEmpty())
		{
			TArray<FString> Cmds;
			ExecEnv.ParseIntoArray(Cmds, TEXT(";"), true);
			for (const FString& C : Cmds) { if (GEngine) GEngine->Exec(GetWorld(), *C); }
		}
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.16f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->SetFrozen(false);
		Player->SetAutoPilot(true);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	AutoStageTime += Dt;
	// P10: measure the RAW frame delta (UWorld delta, not the 50 ms gameplay-clamped Dt). The old metric saturated at
	// 50.00 ms / 20.0 fps whenever the frame took longer, which hid every change in the slow (>50 ms) regime.
	// ── P10：使用 UWorld 原始 delta（不做 50ms 玩法夹取），否则慢帧 (>50ms) 会被截断掩盖性能变化 ──
	const float RawDt = GetWorld() ? GetWorld()->GetDeltaSeconds() : Dt;
	AutoStatA += RawDt * 1000.f;
	AutoStatB += 1.f;
	AutoPhaseTime += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()); // GPU frame time (last completed frame)
	// ── P96 QA：每秒打一行 1s 桶（t/avg/gpu/frames），把开场流送卡顿与稳态帧率分开看，降低多次运行间的均值噪声 ──
	{
		static float P96BucketNext = 1.f;
		static float P96BucketA = 0.f, P96BucketGpu = 0.f, P96BucketFrames = 0.f;
		static float P96BucketGame = 0.f, P96BucketRender = 0.f, P96BucketRhi = 0.f, P96BucketGWait = 0.f, P96BucketRWait = 0.f;
		P96BucketA += RawDt * 1000.f;
		P96BucketGpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		P96BucketGame += FPlatformTime::ToMilliseconds(GGameThreadTime);
		P96BucketRender += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		P96BucketRhi += FPlatformTime::ToMilliseconds(GRHIThreadTime);
		P96BucketGWait += FPlatformTime::ToMilliseconds(GGameThreadWaitTime);
		P96BucketRWait += FPlatformTime::ToMilliseconds(GRenderThreadWaitTime);
		P96BucketFrames += 1.f;
		if (AutoStageTime >= P96BucketNext)
		{
			UE_LOG(LogTemp, Display, TEXT("[P96QA] t=%.0f avg=%.2f gpu=%.2f frames=%.0f game=%.1f render=%.1f rhi=%.1f gwait=%.1f rwait=%.1f"), P96BucketNext,
				P96BucketA / FMath::Max(1.f, P96BucketFrames), P96BucketGpu / FMath::Max(1.f, P96BucketFrames), P96BucketFrames,
				P96BucketGame, P96BucketRender, P96BucketRhi, P96BucketGWait, P96BucketRWait);
			P96BucketNext += 1.f; P96BucketA = 0.f; P96BucketGpu = 0.f; P96BucketFrames = 0.f; P96BucketGame = 0.f; P96BucketRender = 0.f; P96BucketRhi = 0.f; P96BucketGWait = 0.f; P96BucketRWait = 0.f;
		}
	}
	// ── P96 QA：FR_P96_EXEC_LATE="stat dumpave -start -num=20 -ms=0.1" 在稳态窗口（t>=9s）执行一次，用于抓渲染/游戏线程完整统计树 ──
	{
		static bool bP96LateExec = false;
		if (!bP96LateExec && AutoStageTime >= 9.0f)
		{
			bP96LateExec = true;
			if (const FString LateEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_EXEC_LATE")); !LateEnv.IsEmpty())
			{
				TArray<FString> Cmds;
				LateEnv.ParseIntoArray(Cmds, TEXT(";"), true);
				for (const FString& C : Cmds) { if (GEngine) GEngine->Exec(GetWorld(), *C); }
			}
		}
	}
	// P10 QA-only: env FR_PROFILE_GPU=1 → fire the engine's ProfileGPU table ~3 s into the perf window (needs WITH_PROFILEGPU).
	// ── P10 QA：环境变量 FR_PROFILE_GPU 非空时在 3.0s 与 3.5s 各触发一次引擎 ProfileGPU 表（需 WITH_PROFILEGPU）──
	// ── P96 QA：FR_PROFILE_GPU=late 时把 ProfileGPU 推迟到稳态窗口（7.0s / 7.5s），排除开场流送卡顿对 GPU 表的分摊污染 ──
	if (AutoShotIdx < 4 && AutoStageTime >= (AutoShotIdx < 2 ? (3.0f + 0.5f * AutoShotIdx) : (18.0f + 0.5f * (AutoShotIdx - 2))))
	{
		++AutoShotIdx;
		const FString ProfEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PROFILE_GPU"));
		const bool bLate = ProfEnv.Equals(TEXT("late"), ESearchCase::IgnoreCase);
		if ((AutoShotIdx <= 2 && !ProfEnv.IsEmpty() && !bLate) || (AutoShotIdx > 2 && bLate))
		{
			GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PROFILE_GPU requested #%d"), AutoShotIdx);
		}
	}
	// ── P96 QA：FR_P96_COUNT=1 时在 2.0s 统计场景图元/实例/可移动/可 Tick Actor 数量，定位 InitViews / Tick 规模开销 ──
	{
		static bool bP96Counted = false;
		if (!bP96Counted && AutoStageTime >= 2.0f)
		{
			bP96Counted = true;
			if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_COUNT")).IsEmpty() || !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_HIDE")).IsEmpty())
			{
				TMap<FString, int32> ByClass; TMap<FString, int32> ByMob;
				int32 TotalPrim = 0, MovPrim = 0, StaticPrim = 0, VisPrim = 0, TickActors = 0, TotalActors = 0;
				int64 TotalInst = 0;
				for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
				{
					if (It->GetWorld() != GetWorld() || !IsValid(*It)) continue;
					++TotalPrim;
					ByClass.FindOrAdd(It->GetClass()->GetName())++;
					const EComponentMobility::Type Mob = It->Mobility;
					if (Mob == EComponentMobility::Movable) ++MovPrim; else ++StaticPrim;
					if (It->IsVisible()) ++VisPrim;
					if (const UInstancedStaticMeshComponent* ISM = Cast<UInstancedStaticMeshComponent>(*It)) TotalInst += ISM->GetInstanceCount();
				}
				for (TActorIterator<AActor> It(GetWorld()); It; ++It)
				{
					++TotalActors;
					if (It->IsActorTickEnabled()) ++TickActors;
				}
				ByClass.ValueSort(TGreater<int32>());
				int32 Shown = 0;
				for (const auto& KV : ByClass)
				{
					if (Shown++ >= 14) break;
				}
				UE_LOG(LogTemp, Display, TEXT("[P96COUNT] actors=%d tickingActors=%d prims=%d visible=%d movable=%d static=%d ismInstances=%lld"), TotalActors, TickActors, TotalPrim, VisPrim, MovPrim, StaticPrim, TotalInst);
				FString Top;
				Shown = 0;
				for (const auto& KV : ByClass)
				{
					if (Shown++ >= 14) break;
					Top += FString::Printf(TEXT("%s=%d "), *KV.Key, KV.Value);
				}
				UE_LOG(LogTemp, Display, TEXT("[P96COUNT] top: %s"), *Top);
				// 细项：PMC 按外层 Actor 归类；HISM 按实例数分桶（0 实例的空池组件仍占场景图元）
				TMap<FString, int32> PmcByOuter;
				int32 HisZero = 0, His1 = 0, His2 = 0, HisBig = 0, PmcHidden = 0;
				for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
				{
					if (It->GetWorld() != GetWorld() || !IsValid(*It)) continue;
					if (It->IsA(UProceduralMeshComponent::StaticClass()))
					{
						const UMaterialInterface* Mat0 = It->GetMaterial(0);
						const FString Out = Mat0 ? Mat0->GetName() : FString(TEXT("nullmat"));
						PmcByOuter.FindOrAdd(Out)++;
						if (!It->IsVisible()) ++PmcHidden;
					}
					if (const UInstancedStaticMeshComponent* ISM = Cast<UInstancedStaticMeshComponent>(*It))
					{
						const int32 N = ISM->GetInstanceCount();
						if (N == 0) ++HisZero; else if (N == 1) ++His1; else if (N <= 4) ++His2; else ++HisBig;
					}
				}
				PmcByOuter.ValueSort(TGreater<int32>());
				FString PmcTop; int32 PS = 0;
				for (const auto& KV : PmcByOuter) { if (PS++ >= 8) break; PmcTop += FString::Printf(TEXT("%s=%d "), *KV.Key, KV.Value); }
				UE_LOG(LogTemp, Display, TEXT("[P96COUNT] pmcHidden=%d pmcByOuter: %s | ismInst0=%d inst1=%d inst2to4=%d inst5plus=%d"), PmcHidden, *PmcTop, HisZero, His1, His2, HisBig);
				// P96 A/B：FR_P96_HIDE="ruts,near,his0,his,hismall" 把指定类别图元注销出场景，量化各类对渲染线程 InitViews 的贡献
				const FString HideEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_HIDE"));
				if (!HideEnv.IsEmpty())
				{
					TArray<FString> Tokens; HideEnv.ParseIntoArray(Tokens, TEXT(","), true);
					int32 NHid = 0;
					for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
					{
						if (It->GetWorld() != GetWorld() || !IsValid(*It) || !It->IsRegistered()) continue;
						bool bHide = false;
						const FString Cls = It->GetClass()->GetName();
						const FString Mat = It->GetMaterial(0) ? It->GetMaterial(0)->GetName() : FString();
						if (Tokens.Contains(TEXT("all"))) bHide = true;
						if (Tokens.Contains(TEXT("ruts")) && Mat.Contains(TEXT("RouteRuts"))) bHide = true;
						if (Tokens.Contains(TEXT("near")) && Mat.StartsWith(TEXT("MID_M_SinaiTerrain"))) bHide = true;
						if (Tokens.Contains(TEXT("terr")) && Mat == TEXT("M_SinaiTerrain")) bHide = true;
						if (const UInstancedStaticMeshComponent* ISM = Cast<UInstancedStaticMeshComponent>(*It))
						{
							const int32 N = ISM->GetInstanceCount();
							if (Tokens.Contains(TEXT("his0")) && N == 0) bHide = true;
							if (Tokens.Contains(TEXT("his")) && N > 0) bHide = true;
							if (Tokens.Contains(TEXT("hismall"))) bHide = true;
							if (Tokens.Contains(TEXT("tiny")) && N <= 4) bHide = true;
						}
						if (Tokens.Contains(TEXT("pmc")) && Cls.Contains(TEXT("ProceduralMesh"))) bHide = true;
						if (bHide) { It->UnregisterComponent(); ++NHid; }
					}
					UE_LOG(LogTemp, Display, TEXT("[P96HIDE] env=%s unregistered=%d"), *HideEnv, NHid);
				}
			}
		}
	}
	// P96 QA: env FR_DUMP_MDC=1 → dump MeshDrawCommandStats CSV once at 3.2s (per-mesh per-batch visible triangle attribution).
	// ── P96 QA：环境变量 FR_DUMP_MDC 非空时在 3.2s 触发一次 MeshDrawCommandStats CSV 转储（BasePass 逐网格/逐批次可见三角数归因）──
	{
		const FString MdcEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_DUMP_MDC"));
		const bool bLateMdc = MdcEnv.Equals(TEXT("late"), ESearchCase::IgnoreCase);
		static bool bP96MdcDumped = false;
		static bool bP96MdcLateDumped = false;
		if (!bP96MdcDumped && AutoStageTime >= 3.2f)
		{
			bP96MdcDumped = true;
			if (!MdcEnv.IsEmpty() && !bLateMdc)
			{
				GEngine->Exec(GetWorld(), TEXT("r.MeshDrawCommands.DumpStats"));
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] P96 MDC dump requested"));
			}
		}
		if (!bP96MdcLateDumped && AutoStageTime >= 20.0f)
		{
			bP96MdcLateDumped = true;
			if (bLateMdc)
			{
				GEngine->Exec(GetWorld(), TEXT("r.MeshDrawCommands.DumpStats"));
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] P96 late MDC dump requested"));
			}
		}
	}
	// P11 QA: optional driving screenshots (`FR_PERF_SHOTS=1`) to inspect wheel dust trails / scatter while moving.
	// Env-gated so the plain perf metric path stays untouched (no screenshot hitch in the timing window).
	// ── P11 QA：环境变量 FR_PERF_SHOTS 非空时行驶中每 1.7s 截 PERF_driveN（最多 4 张）；默认关闭以免截图卡顿污染计时 ──
	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PERF_SHOTS")).IsEmpty())
	{
		static float PerfShotNext = 2.6f;
		static int32 PerfShotN = 0;
		if (PerfShotN < 4 && AutoStageTime >= PerfShotNext)
		{
			TakeShot(FString::Printf(TEXT("PERF_drive%d"), ++PerfShotN));
			PerfShotNext = AutoStageTime + 1.7f;
		}
	}
	// ── 统计窗口结束：输出平均帧耗时/FPS/GPU/CPU 日志并退出 ──
	if (AutoStageTime >= FMath::Max(5.f, AutoRaceCaptureTime))
	{
		const float AvgMs = AutoStatA / FMath::Max(1.f, AutoStatB);
		const float GpuMs = AutoPhaseTime / FMath::Max(1.f, AutoStatB);
		// P63 清晰度：把统计窗口内的真实渲染目标像素尺寸与生效的 r.ScreenPercentage 打进 PERF 行，确认内部渲染分辨率与输出分辨率
		FIntPoint VpOutPx(0, 0);
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) VpOutPx = GEngine->GameViewport->Viewport->GetSizeXY();
		const IConsoleVariable* SpCv = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF avg=%.2f ms (%.1f fps) gpu=%.2f ms cpu=%.2f ms frames=%.0f window=%.1fs mode=perf raw=1 out=%dx%d sp=%.1f"),
			AvgMs, 1000.f / FMath::Max(0.001f, AvgMs), GpuMs, AvgMs - GpuMs, AutoStatB, AutoStageTime, VpOutPx.X, VpOutPx.Y, SpCv ? SpCv->GetFloat() : -1.f);
		ExitAutoDemo();
	}
	return;
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoPauseFps（AutoMode=33 pausefps，P67）—— 暂停菜单→恢复掉帧复现探针：
//   Stage0 StartEvent(0)；Stage1 传送到 SS2 16% 处并开启自动驾驶（同 perf）；
//   Stage2 基线：行驶 6s，每秒打一行 [P67QA] 1s 桶（avg/gpu/frames）；
//   到 6s 调 TogglePause()（与 ESC 暂停同一路径，含 SetControlsEnabled(false)+SetFrozen(true)）→ Stage3；
//   Stage3 暂停中 4s（每秒打点，观察暂停界面帧耗时）；到 4s 再 TogglePause() 恢复 → Stage4；
//   Stage4 恢复后行驶 12s（每秒打点），结束时输出 baseline/paused/resumed 三段均值后退出。
//   支持 -AutoPreset=low 在玩家实际低画质下复现。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoPauseFps(float Dt)
{
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		AutoStage = 1; AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
		return;
	}
	if (!Player || !World) return;
	if (AutoStage >= 2 && Flow != EFuelFlow::Racing && Flow != EFuelFlow::Paused) return;
	if (AutoStage == 1)
	{
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.16f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->SetFrozen(false);
		Player->SetAutoPilot(true);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		AutoStage = 2; AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
		return;
	}
	const float RawDt = GetWorld() ? GetWorld()->GetDeltaSeconds() : Dt;
	const float GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	// P75：可配置暂停/恢复观察时长（默认仍 4s / 12s，保持 P67 pausefps 原行为；排查“暂停久等再恢复巨卡”用 -PauseWaitSec= -ResumeWatchSec=）
	static float PauseWaitSec = -1.f;
	static float ResumeWatchSec = -1.f;
	if (PauseWaitSec < 0.f)
	{
		PauseWaitSec = 4.f;
		ResumeWatchSec = 12.f;
		FParse::Value(FCommandLine::Get(), TEXT("PauseWaitSec="), PauseWaitSec);
		FParse::Value(FCommandLine::Get(), TEXT("ResumeWatchSec="), ResumeWatchSec);
	}
	AutoStageTime += RawDt;
	AutoStatA += RawDt * 1000.f; AutoStatB += 1.f; AutoPhaseTime += GpuMs;
	static float SecT = 0.f; static float SecMs = 0.f; static int32 SecN = 0; static float SecGpu = 0.f;
	SecT += RawDt; SecMs += RawDt * 1000.f; ++SecN; SecGpu += GpuMs;
	if (SecT >= 1.f)
	{
		const float Avg1 = SecMs / FMath::Max(1, SecN);
		UE_LOG(LogTemp, Display, TEXT("[P67QA] stage=%d t=%.1f last1s avg=%.2f ms (%.1f fps) gpu=%.2f ms frames=%d flow=%d page=%d"),
			AutoStage, AutoStageTime, Avg1, 1000.f / FMath::Max(0.001f, Avg1), SecGpu / FMath::Max(1, SecN), SecN, (int32)Flow, (int32)Page);
		SecT = 0.f; SecMs = 0.f; SecN = 0; SecGpu = 0.f;
	}
	if (AutoStage == 2 && AutoStageTime >= 6.f)
	{
		const float Avg = AutoStatA / FMath::Max(1.f, AutoStatB);
		UE_LOG(LogTemp, Display, TEXT("[P67QA] phase=baseline t=%.1f avg=%.2f ms (%.1f fps) gpu=%.2f ms frames=%.0f"),
			AutoStageTime, Avg, 1000.f / FMath::Max(0.001f, Avg), AutoPhaseTime / FMath::Max(1.f, AutoStatB), AutoStatB);
		TogglePause();
		AutoStage = 3; AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
		SecT = 0.f; SecMs = 0.f; SecN = 0; SecGpu = 0.f;
		return;
	}
	if (AutoStage == 3 && AutoStageTime >= PauseWaitSec)
	{
		const float Avg = AutoStatA / FMath::Max(1.f, AutoStatB);
		UE_LOG(LogTemp, Display, TEXT("[P67QA] phase=paused t=%.1f avg=%.2f ms (%.1f fps) gpu=%.2f ms frames=%.0f"),
			AutoStageTime, Avg, 1000.f / FMath::Max(0.001f, Avg), AutoPhaseTime / FMath::Max(1.f, AutoStatB), AutoStatB);
		TogglePause();
		AutoStage = 4; AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
		SecT = 0.f; SecMs = 0.f; SecN = 0; SecGpu = 0.f;
		return;
	}
	if (AutoStage == 4 && AutoStageTime >= ResumeWatchSec)
	{
		const float Avg = AutoStatA / FMath::Max(1.f, AutoStatB);
		UE_LOG(LogTemp, Display, TEXT("[P67QA] phase=resumed t=%.1f avg=%.2f ms (%.1f fps) gpu=%.2f ms frames=%.0f"),
			AutoStageTime, Avg, 1000.f / FMath::Max(0.001f, Avg), AutoPhaseTime / FMath::Max(1.f, AutoStatB), AutoStatB);
		ExitAutoDemo();
	}
}

	// 40 km map scale tour (`-AutoMode=overview`): high free cameras showing the Red Sea shelf, far ergs,
	// Gaea mountain rim and the rally corridor footprint. Uses the same single-instance QA harness.
// ----------------------------------------------------------------------------
// 函数：AutoDemoOverview（AutoMode=13）—— 40km 全景巡游（详见文件头）：生成高空调相机 OverviewCam 并隐藏 HUD；依次在 6 个机位等待并截图
//   （海岸 40km / 沙海 40km / 路线走廊 40km / SS2 沙丘空中 / SS8 沙丘空中），各机位间用 0.7s 移动；最后 0.9s 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoOverview(float Dt)
{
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
	// ── 取玩家控制器（用于切换视角与隐藏 HUD）──
	APlayerController* OPC = UGameplayStatics::GetPlayerController(this, 0);
	if (!OPC) return;
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing) return;
		static bool bQaOvCleared = false;
		if (!bQaOvCleared) { bQaOvCleared = true; if (World) { World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(10.f); } }
		// ── 首次进入 Stage 1：在红海海岸上空生成自由相机（Sinai 原点西侧 12km、高 6.5km、俯角 -18°、朝向 45°）并设为视角 ──
		if (!OverviewCam)
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			OverviewCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector(FuelConst::SinaiOriginXCm - 1200000.f, -1200000.f, 650000.f), FRotator(-18.f, 45.f, 0.f), SP);
			if (OverviewCam)
			{
				OPC->SetViewTarget(OverviewCam);
				if (AHUD* H = OPC->GetHUD()) H->bShowHUD = false;
			}
		}
		AutoStage = 2; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 2 && OverviewCam)
	{
		AutoStageTime += Dt;
		// ── 机位 1：海岸 40km 全景（停 2.2s 后截 Overview_Coast_40km）──
		if (AutoStageTime >= 2.2f) { TakeShot(TEXT("Overview_Coast_40km")); AutoStage = 3; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 3 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f)
		{
			// ── 机位 2：远景沙海（原点东 2km、南 5km、高 8.8km，俯角 -17°、朝向 28°），停 1.6s 截 Overview_Erg_40km ──
			OverviewCam->SetActorLocationAndRotation(FVector(FuelConst::SinaiOriginXCm + 200000.f, -500000.f, 880000.f), FRotator(-17.f, 28.f, 0.f));
			AutoStage = 4; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 4 && OverviewCam)
	{
		AutoStageTime += Dt;
		// ── 截 Overview_Erg_40km ──
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("Overview_Erg_40km")); AutoStage = 5; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 5 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f)
		{
			// ── 机位 3：拉力路线走廊（原点东 0.8km、南 1.8km、高 3km，俯角 -40°），停 1.6s 截 Overview_RouteFootprint_40km ──
			OverviewCam->SetActorLocationAndRotation(FVector(FuelConst::SinaiOriginXCm + 80000.f, -180000.f, 300000.f), FRotator(-40.f, 12.f, 0.f));
			AutoStage = 6; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 6 && OverviewCam)
	{
		AutoStageTime += Dt;
		// ── 截 Overview_RouteFootprint_40km ──
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("Overview_RouteFootprint_40km")); AutoStage = 7; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 7 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f && World)
		{
			FVector P, D;
			P = World->SinaiStagePointCm(1, 0.45f, &D);
			OverviewCam->SetActorLocationAndRotation(P - D * 90000.f + FVector(0.f, 0.f, 80000.f), FRotator(-24.f, D.Rotation().Yaw, 0.f));
			AutoStage = 8; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 8 && OverviewCam)
	{
		AutoStageTime += Dt;
		// ── 机位 4：SS2 沙丘脊空中（沿赛段切线后退 900m、抬升 800m，俯视前方），1.6s 后截 DuneRidge_SS02_Air ──
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("DuneRidge_SS02_Air")); AutoStage = 9; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 9 && OverviewCam)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.7f && World)
		{
			FVector P, D;
			P = World->SinaiStagePointCm(7, 0.50f, &D);
			OverviewCam->SetActorLocationAndRotation(P - D * 90000.f + FVector(0.f, 0.f, 75000.f), FRotator(-24.f, D.Rotation().Yaw, 0.f));
			AutoStage = 10; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 10 && OverviewCam)
	{
		AutoStageTime += Dt;
		// ── 机位 5：SS8 沙丘脊空中（沿切线后退 900m、抬升 750m），1.6s 后截 DuneRidge_SS08_Air ──
		if (AutoStageTime >= 1.6f) { TakeShot(TEXT("DuneRidge_SS08_Air")); AutoStage = 11; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 11)
	{
		AutoStageTime += Dt;
		// ── 全部机位完成：0.9 秒后退出巡游 ──
		if (AutoStageTime >= 0.9f) ExitAutoDemo();
	}
	return;
}

	// Sculta prop close-up tour: paddock shots at the start line + one stage-side shot.
// ----------------------------------------------------------------------------
// 函数：AutoDemoProps（AutoMode=18）—— Sculta 摆件近景巡游（详见文件头）：起点位置/前向/右向为基准，4 个 PADDOCK 机位（宽景、摆件排、
//   燃油区、赛段锥桶）逐个贴地传送、停 2.6s、截 SP01..SP04，最后 1.2s 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoProps(float Dt)
{
	// ── 4 张摆件截图名 ──
	static const TCHAR* PName[4] = { TEXT("SP01_PaddockWide"), TEXT("SP02_PaddockRow"), TEXT("SP03_PaddockFuel"), TEXT("SP04_StageCones") };
	const int32 PCount = 4;
	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow == EFuelFlow::Racing && Player)
		{
			if (AutoShotIdx < PCount)
			{
				if (AutoStageTime <= 0.f)
				{
					// ── 机位基准：赛事 0 号起点位置 P0、前向 D0、右向 R0 ──
					const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
					const FVector D0 = FFuelTracks::ControlDir(0, 0).GetSafeNormal2D();
					const FVector R0(-D0.Y, D0.X, 0.f);
					FVector P, D;
					// ── 四个机位的偏移与朝向：0 起点后 3m 右 5m 斜看宽景；1 后 11.8m 右 9m；2 后 15m 右 13.5m（燃油区）；3 控制点 5（赛段锥桶）──
					if (AutoShotIdx == 0) { P = P0 - D0 * 300.f + R0 * 500.f; D = (D0 * 0.7f + R0 * 0.7f).GetSafeNormal2D(); }
					else if (AutoShotIdx == 1) { P = P0 - D0 * 1180.f + R0 * 900.f; D = (D0 * 0.55f + R0 * 0.84f).GetSafeNormal2D(); }
					else if (AutoShotIdx == 2) { P = P0 - D0 * 1500.f + R0 * 1350.f; D = (D0 * 0.85f + R0 * 0.35f).GetSafeNormal2D(); }
					else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5).GetSafeNormal2D(); }
					Player->PlaceOnGround(P.X, P.Y, D, true);
					AutoStageTime = 2.6f;
				}
				AutoStageTime -= Dt;
				if (AutoStageTime <= 0.f)
				{
					// ── 停 2.6s 后截当前机位并进入下一机位 ──
					TakeShot(PName[AutoShotIdx]);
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

	// Sandstorm engine capture: SS2 dunes vantage, parked hero frame while the storm ramps up + tornado approaches,
	// sand drifts / flying stones accumulate, then autopilot drives through the storm. Logs engine + frame metrics.
// ----------------------------------------------------------------------------
// 函数：AutoDemoStorm（AutoMode=9）—— 沙暴引擎巡游（详见文件头）：Phase0 传送到 SS2 22% 处冻结、强制瞬时沙暴并记录沙暴诊断；
//   Phase1 静止 15.5s 观察沙暴增强/飞沙/堆积，期间从 0.8s 起统计帧时间，每 4s（2.6/6.6/10.6/14.6/18.6/22.6/26.6）记录沙暴指标并截 Storm_01..07；
//   15.5s 后解锁自动驾驶穿过沙暴；28s 输出最终沙暴指标与平均/最差帧耗时/FPS 日志并退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoStorm(float Dt)
{
	// ── 帧时间采样数组（毫秒）──
	static TArray<double> StormFrameMs;
	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		StormFrameMs.Reset();
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoPhase == 0)
	{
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
		// ── 强制瞬时沙暴天气并记录起始沙暴诊断字符串 ──
		World->SetWeather(EFuelWeather::Sandstorm, true);
		AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA start pos=(%.0f,%.0f,%.0f) fx=%s"), P.X, P.Y, P.Z,
			*World->GetSandstormDiag());
		return;
	}
	AutoStageTime += Dt;
	// ── 跳过前 0.8s 抖动后开始累计帧时间 ──
	if (AutoStageTime > 0.8f) StormFrameMs.Add((double)Dt * 1000.0);
	// ── 15.5 秒后：解冻车辆、开放控制并启用自动驾驶穿过沙暴，转入 Phase 2 ──
	if (AutoPhase == 1 && AutoStageTime >= 15.5f)
	{
		Player->SetFrozen(false);
		Player->SetControlsEnabled(true);
		Player->SetAutoPilot(true);
		AutoPhase = 2;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA autopilot engaged at t=%.1f"), AutoStageTime);
	}
	// ── 7 个截图时间点：每次先 LogSandstormMetrics 记录沙暴指标再截 Storm_NN ──
	static const float StormShotTimes[7] = { 2.6f, 6.6f, 10.6f, 14.6f, 18.6f, 22.6f, 26.6f };
	if (AutoShotIdx < 7 && AutoStageTime >= StormShotTimes[AutoShotIdx])
	{
		World->LogSandstormMetrics(FString::Printf(TEXT("storm t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
		TakeShot(FString::Printf(TEXT("Storm_%02d"), AutoShotIdx + 1));
		++AutoShotIdx;
	}
	// ── 28 秒结束：输出最终沙暴指标与帧数/平均帧耗时/平均 FPS/最差帧耗时日志并退出 ──
	if (AutoStageTime >= 28.0f)
	{
		World->LogSandstormMetrics(TEXT("storm final"));
		if (StormFrameMs.Num() > 1)
		{
			double Sum = 0.0, Peak = 0.0;
			for (double V : StormFrameMs) { Sum += V; Peak = FMath::Max(Peak, V); }
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA frames=%d avgFrameMs=%.2f avgFps=%.1f worstFrameMs=%.2f"),
				StormFrameMs.Num(), Sum / StormFrameMs.Num(), 1000.0 / FMath::Max(0.01, Sum / StormFrameMs.Num()), Peak);
		}
		ExitAutoDemo();
	}
	return;
}

	// P0 sandstorm algorithm sandbox (AutoMode=sandbox): SS2 dunes vantage, parked car, three side-by-side dioramas
	// (GPU sand bed, local 3D Eulerian dust volume + raymarch, TwisterForge-style tornado particle advection).
// ----------------------------------------------------------------------------
// 函数：AutoDemoSandbox（AutoMode=10）—— P0 沙暴算法沙盒巡游（详见文件头）：Phase0 传送到 SS2 22% 处冻结、设晴天；Phase1 等 0.6s 相机稳定后
//   取当前相机位置/前向生成 AFuelSandboxActor 并 InitSandbox（并排三套沙暴算法模型）；Phase2 起统计帧时间，从 2.5s 每 3s 记录诊断并截
//   Sandbox_01..06；19.5s 输出最终诊断与帧统计并退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoSandbox(float Dt)
{
	// ── 沙盒帧时间采样数组（毫秒）──
	static TArray<double> SbFrameMs;
	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		SbFrameMs.Reset();
		return;
	}
	if (Flow != EFuelFlow::Racing || !Player || !World) return;
	if (AutoPhase == 0)
	{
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
		// ── 沙盒巡游使用晴天，便于单独观察沙盒模型 ──
		World->SetWeather(EFuelWeather::Clear, true);
		AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA start pos=(%.0f,%.0f,%.0f)"), P.X, P.Y, P.Z);
		return;
	}
	AutoStageTime += Dt;
	// ── 相机在停车后已稳定：取玩家相机位置与朝向，在沙盒演员中按其初始化并排沙床/尘体积/龙卷风模型 ──
	if (AutoPhase == 1 && AutoStageTime >= 0.6f)
	{
		// Camera has settled on the parked car now; anchor the sandbox diorama in front-right of the view.
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.22f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		FVector CamLoc = P; FVector CamFwd = Dir;
		if (APlayerCameraManager* PCM = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			CamLoc = PCM->GetCameraLocation();
			CamFwd = PCM->GetCameraRotation().Vector();
		}
		FActorSpawnParameters Sp2;
		Sp2.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// ── 生成沙盒演员并调用 InitSandbox(CamLoc, CamFwd) 完成场景定位 ──
		SandboxActor = GetWorld()->SpawnActor<AFuelSandboxActor>(AFuelSandboxActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp2);
		if (SandboxActor) SandboxActor->InitSandbox(CamLoc, CamFwd);
		AutoPhase = 2; AutoStageTime = 0.f;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA initialized cam=(%.0f,%.0f,%.0f) fwd=(%.2f,%.2f,%.2f)"),
			CamLoc.X, CamLoc.Y, CamLoc.Z, CamFwd.X, CamFwd.Y, CamFwd.Z);
		return;
	}
	// ── Phase 2：统计帧时间（>1.0s 后开始），按 6 个时间点记录诊断并截 Sandbox_NN ──
	if (AutoPhase < 2 || !SandboxActor) return;
	if (AutoStageTime > 1.0f) SbFrameMs.Add((double)Dt * 1000.0);
	// ── 6 个沙盒截图时间点：每次 LogDiag 记录诊断并截 Sandbox_NN ──
	static const float SbShotTimes[6] = { 2.5f, 5.5f, 8.5f, 11.5f, 14.5f, 17.5f };
	if (AutoShotIdx < 6 && AutoStageTime >= SbShotTimes[AutoShotIdx])
	{
		SandboxActor->LogDiag(*FString::Printf(TEXT("sandbox t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
		TakeShot(FString::Printf(TEXT("Sandbox_%02d"), AutoShotIdx + 1));
		++AutoShotIdx;
	}
	// ── 19.5 秒结束：输出最终诊断与帧统计日志并退出 ──
	if (AutoStageTime >= 19.5f)
	{
		SandboxActor->LogDiag(TEXT("sandbox final"));
		if (SbFrameMs.Num() > 1)
		{
			double Sum = 0.0, Peak = 0.0;
			for (double V : SbFrameMs) { Sum += V; Peak = FMath::Max(Peak, V); }
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA frames=%d avgFrameMs=%.2f avgFps=%.1f worstFrameMs=%.2f"),
				SbFrameMs.Num(), Sum / SbFrameMs.Num(), 1000.0 / FMath::Max(0.01, Sum / SbFrameMs.Num()), Peak);
		}
		ExitAutoDemo();
	}
	return;
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoDefault —— 默认自动巡游（未指定或未知 -AutoMode）：标题(01_Title)→设置车库页并旋转展示(02_Garage)→赛事路线(03_Events)→
//   开始赛事自动驾驶并按时截 04..07_Race_Action（超时退出）→结算页截 08_Results→1.8s 后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoDefault(float Dt)
{
	// Default: title -> garage -> events -> race -> results tour
	switch (AutoStage)
	{
	// ── Stage 0（标题）：2.8s 截 01_Title，4.4s 后切到车库页（选中 1 号车 1 号涂装并旋转展示）──
	case 0: // Title
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 0 && AutoStageTime >= 2.8f)
		{
			TakeShot(TEXT("01_Title"));
			AutoShotIdx = 1;
		}
		if (AutoStageTime >= 4.4f)
		{
			AutoStage = 1;
			AutoStageTime = 0.f;
			Page = EFuelPage::Garage;
			RootIndex = 2;
			GarageVehicle = 1;
			GarageColor = 1;
			ConfigureShowroom(true);
		}
		break;
	}
	// ── Stage 1（车库）：2.4s 截 02_Garage，4.2s 后切到赛事页并显示当前赛事路线 ──
	case 1: // Garage
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 1 && AutoStageTime >= 2.4f)
		{
			TakeShot(TEXT("02_Garage"));
			AutoShotIdx = 2;
		}
		if (AutoStageTime >= 4.2f)
		{
			AutoStage = 2;
			AutoStageTime = 0.f;
			Page = EFuelPage::Events;
			RootIndex = 0;
			EventIndex = AutoEvent;
			if (World) World->ShowRoute(EventIndex);
			ConfigureShowroom(false);
		}
		break;
	}
	// ── Stage 2（赛事路线总览）：2.2s 截 03_Events，3.8s 后开始赛事并启用自动驾驶 ──
	case 2: // Events route overview
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 2 && AutoStageTime >= 2.2f)
		{
			TakeShot(TEXT("03_Events"));
			AutoShotIdx = 3;
		}
		if (AutoStageTime >= 3.8f)
		{
			StartEvent(AutoEvent);
			if (Player) Player->SetAutoPilot(true);
			AutoStage = 3;
			AutoStageTime = 0.f;
			AutoShotIdx = 0;
		}
		break;
	}
	// ── Stage 3（比赛）：2.8/9.0/16.5/25.0s 截 04..07_Race_Action，超时退出；进入结算截 08_Results 并转 Stage 8 ──
	case 3: // Race
	{
		if (Flow == EFuelFlow::Racing)
		{
			AutoStageTime += Dt;
			static const float Times[4] = { 2.8f, 9.0f, 16.5f, 25.0f };
			if (AutoShotIdx < 4 && AutoStageTime >= Times[AutoShotIdx])
			{
				TakeShot(FString::Printf(TEXT("0%d_Race_Action"), 4 + AutoShotIdx));
				AutoShotIdx++;
			}
			if (AutoStageTime > AutoRaceCaptureTime + 2.0f)
			{
				ExitAutoDemo();
			}
		}
		else if (Flow == EFuelFlow::Results && AutoStage != 8)
		{
			AutoStage = 8;
			AutoStageTime = 0.f;
			TakeShot(TEXT("08_Results"));
			AutoShotIdx = 8;
		}
		break;
	}
	// ── Stage 8（结算停留）：1.8s 后退出巡游 ──
	case 8: // Results hold
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.8f) ExitAutoDemo();
		break;
	}
	default:
		break;
	}
}

// P19 wheel roostertail QA (`-AutoDemo -AutoMode=spray`): autopilot drives the SS2 dune straight on full throttle.
//   phase A (stage 2): stock chase camera — exactly what the player sees while driving
//   phase B (stage 3): low rear-quarter follow camera (~7.2 m back, 1.9 m up, off to the left) — both rear wheels and
//                      the whole gravel / grain fan in frame, HUD hidden
// Add FR_DUST_LOG=1 in the environment to get [FR-DUST] live-particle counts in Saved/Logs/FuelRace.log.
// ----------------------------------------------------------------------------
// 函数：AutoDemoSpray（AutoMode=21）—— P19 车轮沙石抛射 QA 巡游（详见文件头）：Stage1 传送到 SS2 16% 处全油门自动驾驶；Stage2 追尾相机
//   按 1.7/3.1/4.5/5.9s 截 Spray_chase1..4，7.6s 后创建后侧低机位跟随相机 SprayCam 并隐藏 HUD、把车放回起点重跑；Stage3 每帧更新
//   SprayCam 位置朝向（车后 6.6m、左侧 3.4m、上方 1.75m，注视车身上方 42cm），按 1.5..5.5s 截 Spray_rear1..6，6.4s 输出日志退出；
//   若相机丢失则直接退出避免卡死。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoSpray(float Dt)
{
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
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing || !Player || !World) return;
		FVector Dir;
		const FVector P = World->SinaiStagePointCm(1, 0.16f, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		Player->SetFrozen(false);
		Player->SetAutoPilot(true);
		Player->SetControlsEnabled(true);
		Player->PlaceOnGround(P.X, P.Y, Dir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (!Player || !World) return;

	// ── Phase A（Stage 2）：追尾相机视角按 4 个时间点截 Spray_chase1..4；7.6s 后创建跟随相机、隐藏 HUD 并把车放回起点开始 Phase B ──
	if (AutoStage == 2)
	{
		AutoStageTime += Dt;
		// ── Phase A 截图时间点 ──
		static const float ShotAtA[4] = { 1.7f, 3.1f, 4.5f, 5.9f };
		if (AutoShotIdx < 4 && AutoStageTime >= ShotAtA[AutoShotIdx])
		{
			TakeShot(FString::Printf(TEXT("Spray_chase%d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
		if (AutoStageTime >= 7.6f)
		{
			APlayerController* SPC = UGameplayStatics::GetPlayerController(this, 0);
			if (!SprayCam)
			{
				FActorSpawnParameters SP;
				SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				// ── 在车上方生成跟随相机（位置每帧在 Stage 3 更新），切为视角目标并关闭 HUD ──
				SprayCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Player->GetActorLocation() + FVector(0.f, 0.f, 250.f), FRotator::ZeroRotator, SP);
			}
			if (SprayCam && SPC)
			{
				SPC->SetViewTarget(SprayCam);
				if (AHUD* H = SPC->GetHUD()) H->bShowHUD = false;
			}
			// Second pass: put the car back on the launch point so the rear-quarter pass films the same grounded launch
			FVector Dir2;
			const FVector P2 = World->SinaiStagePointCm(1, 0.16f, &Dir2);
			Dir2.Z = 0.f; Dir2 = Dir2.GetSafeNormal();
			Player->PlaceOnGround(P2.X, P2.Y, Dir2, true);
			Player->RaceSeq = 1;
			Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
			AutoStage = 3; AutoStageTime = 0.f; AutoShotIdx = 0;
		}
		return;
	}
	// ── Phase B（Stage 3）：每帧把 SprayCam 放到车后左后侧低位（车后 6.6m、左侧 3.4m、高 1.75m），看向车身上方 42cm；按 6 个时间点截 Spray_rear1..6 ──
	if (AutoStage == 3 && SprayCam)
	{
		const FVector F = Player->GetForward2D();
		const FVector R = Player->GetRight2D();
		const FVector CarLoc = Player->GetActorLocation();
		// ── 跟随相机位置：车位置 - 前向×6.6m - 右向×3.4m + 高度 1.75m；朝向 = 看向车位置上方 42cm ──
		const FVector CamLoc = CarLoc - F * 660.f - R * 340.f + FVector(0.f, 0.f, 175.f);
		const FRotator CamRot = (CarLoc + FVector(0.f, 0.f, 42.f) - CamLoc).Rotation();
		SprayCam->SetActorLocationAndRotation(CamLoc, CamRot);
		AutoStageTime += Dt;
		// ── Phase B 截图时间点（可见双后轮与完整碎石/沙粒扇形）──
		static const float ShotAtB[6] = { 1.5f, 2.3f, 3.1f, 3.9f, 4.7f, 5.5f };
		if (AutoShotIdx < 6 && AutoStageTime >= ShotAtB[AutoShotIdx])
		{
			TakeShot(FString::Printf(TEXT("Spray_rear%d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
		// ── Phase B 结束：输出 SPRAY QA 完成日志与当前速度并退出 ──
		if (AutoStageTime >= 6.4f)
		{
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] SPRAY QA done shots=%d speed=%.1f kmh"), AutoShotIdx + 4, Player->GetSpeedKmh());
			ExitAutoDemo();
		}
		return;
	}
	if (AutoStage == 3)
	{
		// camera actor vanished -> bail out instead of hanging the QA run
		ExitAutoDemo();
	}
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoMudflap（AutoMode=28，P49）—— 后轮软体挡泥板 QA 巡游
// 流程：
//   Stage0：StartEvent(0)，冻结玩家；
//   Stage1：等进入 Racing 后生成跟随相机并隐藏 HUD，把车停到 SS2 16% 起点，切 Stage2；
//   Stage2（静止近景，2.3s）：相机按后轮世界坐标摆机位——1.0s 截 Mudflap_rest1（右后 3/4 近景），1.8s 截 Mudflap_rest2（正后方）；
//     2.3s 后切 Stage3：回到 SS2 16% 起点、解锁并自动驾驶全油门；
//   Stage3（高速后飘，4.3s）：相机跟随右后轮后侧近景；1.4/2.2/3.0/3.8s 截 Mudflap_drive1..4；
//     4.3s 后切 Stage4：关自动驾驶，改脚本全力刹车（SetScriptedInput(0,1,0,false,false)）；
//   Stage4（刹车前甩，1.5s）：0.35s 截 Mudflap_brake1，0.85s 截 Mudflap_brake2，1.5s 输出 MUDFLAP QA 日志并退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoMudflap(float Dt)
{
	if (AutoStage == 0)
	{
		// QA 可选环境变量 FR_QA_VEH=0/1/2：强制用指定车型（Dune/Ridge/Viper）跑挡泥板实拍
		const FString VehEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_VEH"));
		if (!VehEnv.IsEmpty()) GarageVehicle = FMath::Clamp(FCString::Atoi(*VehEnv), 0, FFuelVehicles::Count() - 1);
		AutoEvent = 0;
		StartEvent(0);
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	// 在 SS2 6%..40% 间挑一处“车后方 2.35m 地形不比车下高”的点（挡泥板静置时能自由下垂、不蹭地折弯）
	auto PickFlatSpot = [this](FVector& OutP, FVector& OutDir, float& OutFrac)
	{
		float BestDrop = -1e9f;
		OutFrac = 0.16f;
		OutP = FVector::ZeroVector; OutDir = FVector(1.f, 0.f, 0.f);
		for (float Fr = 0.06f; Fr <= 0.4001f; Fr += 0.02f)
		{
			FVector D;
			const FVector P = World->SinaiStagePointCm(1, Fr, &D);
			D.Z = 0.f; D = D.GetSafeNormal();
			const float Drop = FFuelTerrain::HeightCm(P.X, P.Y) - FFuelTerrain::HeightCm(P.X - D.X * 235.f, P.Y - D.Y * 235.f);
			if (Drop > BestDrop) { BestDrop = Drop; OutP = P; OutDir = D; OutFrac = Fr; }
		}
	};
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing || !Player || !World) return;
		APlayerController* SPC = UGameplayStatics::GetPlayerController(this, 0);
		if (!SprayCam)
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SprayCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Player->GetActorLocation() + FVector(0.f, 0.f, 250.f), FRotator::ZeroRotator, SP);
		}
		if (SprayCam && SPC)
		{
			SPC->SetViewTarget(SprayCam);
			if (AHUD* H = SPC->GetHUD()) H->bShowHUD = false;
		}
		FVector Dir, Pose;
		float Fr;
		PickFlatSpot(Pose, Dir, Fr);
		Player->PlaceOnGround(Pose.X, Pose.Y, Dir, true);
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] MUDFLAP QA rest spot SS2 %.0f%%"), Fr * 100.f);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		Player->SetAutoPilot(false);
		Player->SetControlsEnabled(false);
		Player->SetFrozen(true);
		AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (!Player || !World) return;
	if (!SprayCam) { ExitAutoDemo(); return; }

	const FVector F = Player->GetForward2D();
	const FVector R = Player->GetRight2D();
	const FVector WheelR = Player->GetWheelWorldLocation(3);   // 右后轮世界坐标（含悬挂）

	if (AutoStage == 2)
	{
		// ── 静止近景：0..1.0s 右后 3/4 机位；1.0..1.8s 正后方机位（看两片挡泥板与车尾） ──
		AutoStageTime += Dt;
		FVector CamLoc, LookAt;
		if (AutoStageTime < 1.0f)
		{
			CamLoc = WheelR - F * 82.f + R * 58.f + FVector(0.f, 0.f, 14.f);
			LookAt = WheelR + F * 12.f + FVector(0.f, 0.f, -6.f);
		}
		else
		{
			CamLoc = WheelR - F * 235.f + FVector(0.f, 0.f, 10.f);
			LookAt = WheelR - R * 92.f + F * 35.f + FVector(0.f, 0.f, -5.f);
		}
		SprayCam->SetActorLocationAndRotation(CamLoc, (LookAt - CamLoc).Rotation());
		if (AutoShotIdx == 0 && AutoStageTime >= 1.0f) { TakeShot(TEXT("Mudflap_rest1")); ++AutoShotIdx; }
		if (AutoShotIdx == 1 && AutoStageTime >= 1.8f) { TakeShot(TEXT("Mudflap_rest2")); ++AutoShotIdx; }
		if (AutoStageTime >= 2.3f)
		{
			// 切高速段：重新放回同一平坦起点，解锁并自动驾驶全油门
			FVector Dir2, Pose2;
			float Fr2;
			PickFlatSpot(Pose2, Dir2, Fr2);
			Player->PlaceOnGround(Pose2.X, Pose2.Y, Dir2, true);
			Player->RaceSeq = 1;
			Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
			Player->SetFrozen(false);
			Player->SetAutoPilot(true);
			Player->SetControlsEnabled(true);
			AutoStage = 3; AutoStageTime = 0.f; AutoShotIdx = 0;
		}
		return;
	}
	if (AutoStage == 3)
	{
		// ── 高速段：右侧面近景（右后轮外侧 1.9m，略靠后），可清楚看到挡泥板后飘角度与抖动；1.4/2.2/3.0/3.8s 截 4 张 ──
		const FVector CamLoc = WheelR + R * 150.f - F * 85.f + FVector(0.f, 0.f, 6.f);
		const FVector LookAt = WheelR - F * 48.f + FVector(0.f, 0.f, -26.f);
		SprayCam->SetActorLocationAndRotation(CamLoc, (LookAt - CamLoc).Rotation());
		AutoStageTime += Dt;
		static const float ShotAtC[4] = { 1.4f, 2.2f, 3.0f, 3.8f };
		if (AutoShotIdx < 4 && AutoStageTime >= ShotAtC[AutoShotIdx])
		{
			TakeShot(FString::Printf(TEXT("Mudflap_drive%d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
		if (AutoStageTime >= 4.3f)
		{
			// 切刹车段：关掉自动驾驶，改脚本输入全力刹车（方向 0）
			Player->SetAutoPilot(false);
			Player->ClearScriptedInput();
			Player->SetScriptedInput(0.f, 1.f, 0.f, false, false);
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] MUDFLAP QA drive end spd=%.0f kmh"), Player->GetSpeedKmh());
			AutoStage = 4; AutoStageTime = 0.f; AutoShotIdx = 0;
		}
		return;
	}
	if (AutoStage == 4)
	{
		// ── 刹车段：右侧面近景继续追右后轮，0.35s / 0.85s 截 2 张（挡泥板因惯性前甩），1.5s 结束 ──
		const FVector CamLoc = WheelR + R * 150.f - F * 85.f + FVector(0.f, 0.f, 6.f);
		const FVector LookAt = WheelR - F * 48.f + FVector(0.f, 0.f, -26.f);
		SprayCam->SetActorLocationAndRotation(CamLoc, (LookAt - CamLoc).Rotation());
		AutoStageTime += Dt;
		if (AutoShotIdx == 0 && AutoStageTime >= 0.35f) { TakeShot(TEXT("Mudflap_brake1")); ++AutoShotIdx; }
		if (AutoShotIdx == 1 && AutoStageTime >= 0.85f) { TakeShot(TEXT("Mudflap_brake2")); ++AutoShotIdx; }
		if (AutoStageTime >= 1.5f)
		{
			Player->ClearScriptedInput();
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] MUDFLAP QA done shots=%d spd=%.0f kmh"), AutoShotIdx + 6, Player->GetSpeedKmh());
			ExitAutoDemo();
		}
		return;
	}
	if (AutoStage > 4) ExitAutoDemo();
}
// ----------------------------------------------------------------------------
// 函数：AutoDemoVdyn（AutoMode=29，P50）—— 车辆物理指标校验巡游（加速 / 制动 / 绕桩三项）
// 流程：
//   Stage0：StartEvent(0) 冻结玩家（FR_QA_VEH=0/1/2 可切车型）；
//   Stage1：等进入 Racing 后冻结全部 AI 车（避免测试中被撞）；在 SS1 4%..60% 扫描最平坦点（沿行进方向 20..140m
//           与左右 ±8m 高差最小），打印 `[FuelRace] VDYN spot ...`；
//   Stage2（加速）：静置 0.3s 后脚本全油门 6s：记录 0-100km/h 用时/距离、6s 末车速、峰值轮滑与轮滑时长；
//   Stage3（制动）：回同点，全油门到 100km/h 后切全刹车：记录制动距离/时间、最大航向漂移、横向偏移；
//   Stage4（绕桩）：回同点，全油门到 75km/h 后保持 0.5 油门 + 满方向 3s：记录峰值/均值侧向 g（V×横摆角速度）、
//           最小车速、最大车身侧滑角、峰值轮滑、是否甩尾失控（slipDeg>55）；结束打印 VDYN done 并退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoVdyn(float Dt)
{
	static FVector SpotP = FVector::ZeroVector;
	static FVector SpotDir = FVector::ForwardVector;
	static FVector SpotRight = FVector::RightVector;
	static FVector LastPos = FVector::ZeroVector;
	static FVector PrevDir = FVector::ForwardVector;
	static float SubT = 0.f;
	static int32 Sub = 0;
	static float AccT100 = -1.f, AccD100 = -1.f, AccDist = 0.f, AccPeakSlip = 0.f, AccSlipT = 0.f;
	static float BrFrom = 0.f, BrDist = 0.f, BrTime = 0.f, BrDrift = 0.f, BrLat = 0.f;
	static float TnV0 = 0.f, TnPeakG = 0.f, TnSumG = 0.f, TnSumT = 0.f, TnMinV = 0.f, TnSlip = 0.f, TnPeakSlip = 0.f;
	// ── P64：路径口径（按“速度航向变化率”而不是车头偏航率）的侧向 G，以及高速转向子测试（Stage5）累计量 ──
	static FVector PrevVelDir = FVector::ForwardVector;
	static float TnPathPeakG = 0.f, TnPathSumG = 0.f, TnPathSumT = 0.f;
	static float HsV0 = 0.f, HsPeakG = 0.f, HsSumG = 0.f, HsSumT = 0.f, HsT06 = -1.f, HsT10 = -1.f, HsYawAcc = 0.f, HsYaw1 = 0.f, HsYaw3 = 0.f;
	static float HsMinV = 0.f, HsSlip = 0.f, HsPeakSlip = 0.f, HsVEnd = 0.f, HsDropG = 0.f;
	static float HsTraceNext = 0.f;
	static float TnTraceNext = 0.f;
	static float AirPeakT = 0.f;

	auto ResetAtSpot = [this]()
	{
		Player->ClearScriptedInput();
		Player->PlaceOnGround(SpotP.X, SpotP.Y, SpotDir, true);
		Player->RaceSeq = 1;
		Player->SetTargetControl(FFuelTracks::GateControl(0, 1));
		Player->SetFrozen(true);
		Player->SetControlsEnabled(false);
	};

	if (AutoStage == 0)
	{
		const FString VehEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_VEH"));
		if (!VehEnv.IsEmpty()) GarageVehicle = FMath::Clamp(FCString::Atoi(*VehEnv), 0, FFuelVehicles::Count() - 1);
		AutoEvent = 0;
		StartEvent(0);
		if (Player) { Player->SetAutoPilot(false); Player->SetControlsEnabled(false); Player->SetFrozen(true); Player->bQaSkipWorldCollision = true; }
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing || !Player || !World) return;
		// 冻结 AI 对手（避免行驶中撞上正在做测试的玩家车）
		for (AFuelVehicle* AI : AIVehicles) if (AI) AI->SetFrozen(true, true);
		// 选最平坦测试点：SS1 4%..60% 扫描，沿行进方向 20..140m 与左右 ±8m 高差最小值
		float Best = 1e9f, BestFr = 0.1f;
		for (float Fr = 0.04f; Fr <= 0.6001f; Fr += 0.02f)
		{
			FVector D;
			const FVector P = World->SinaiStagePointCm(0, Fr, &D);
			D.Z = 0.f;
			if (!D.Normalize()) continue;
			const FVector R(-D.Y, D.X, 0.f);
			const float H0 = FFuelTerrain::HeightCm(P.X, P.Y);
			float Dev = 0.f;
			for (int32 K = 1; K <= 7; ++K)
			{
				Dev = FMath::Max(Dev, FMath::Abs(FFuelTerrain::HeightCm(P.X + D.X * 2000.f * K, P.Y + D.Y * 2000.f * K) - H0));
			}
			Dev = FMath::Max(Dev, FMath::Abs(FFuelTerrain::HeightCm(P.X + R.X * 800.f, P.Y + R.Y * 800.f) - H0));
			Dev = FMath::Max(Dev, FMath::Abs(FFuelTerrain::HeightCm(P.X - R.X * 800.f, P.Y - R.Y * 800.f) - H0));
			if (Dev < Best) { Best = Dev; BestFr = Fr; SpotP = P; SpotDir = D; SpotRight = R; }
		}
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN spot SS1 %.0f%% dev=%.0fcm grip=%.2f veh=%d pos=(%.0f,%.0f)"),
			BestFr * 100.f, Best, FFuelTerrain::GripAt(SpotP.X, SpotP.Y), GarageVehicle, SpotP.X, SpotP.Y);
		ResetAtSpot();
		Player->ResetQaStats(); // P58：清零 QA 遥测，结束时打印护板探针触发次数（验证平路驾驶不触发护板接触）
		Sub = 0; SubT = 0.f;
		AutoStage = 2; AutoStageTime = 0.f;
		return;
	}
	if (!Player || !World) return;

	if (AutoStage == 2)
	{
		// ── 加速测试：静置 0.3s → 全油门 6s ──
		if (Sub == 0)
		{
			SubT += Dt;
			if (SubT >= 0.30f)
			{
				Player->SetFrozen(false);
				Player->SetControlsEnabled(true);
				Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
				LastPos = Player->GetChassisWorldPosM();
				AccT100 = -1.f; AccD100 = -1.f; AccDist = 0.f; AccPeakSlip = 0.f; AccSlipT = 0.f;
				Sub = 1; SubT = 0.f;
			}
			return;
		}
		SubT += Dt;
		const FVector P = Player->GetChassisWorldPosM();
		AccDist += FVector::Dist2D(P, LastPos);
		LastPos = P;
		const float V = Player->GetSpeedKmh();
		const float Slip = Player->GetWheelSlipMax();
		AccPeakSlip = FMath::Max(AccPeakSlip, Slip);
		if (Slip > 0.30f) AccSlipT += Dt;
		if (AccT100 < 0.f && V >= 100.f) { AccT100 = SubT; AccD100 = AccDist; }
		if (SubT >= 6.0f)
		{
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN accel t100=%.2f d100=%.0f v6=%.0f dist=%.0f peakSlip=%.2f slipT=%.2f"),
				AccT100, AccD100, V, AccDist, AccPeakSlip, AccSlipT);
			ResetAtSpot();
			Sub = 0; SubT = 0.f;
			AutoStage = 3; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 3)
	{
		// ── 制动测试：全油门到 100km/h → 满刹车至停 ──
		if (Sub == 0)
		{
			SubT += Dt;
			if (SubT >= 0.30f)
			{
				Player->SetFrozen(false);
				Player->SetControlsEnabled(true);
				Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
				Sub = 1; SubT = 0.f;
			}
			return;
		}
		if (Sub == 1)
		{
			SubT += Dt;
			if (Player->GetSpeedKmh() >= 100.f || SubT >= 8.f)
			{
				BrFrom = Player->GetSpeedKmh();
				Player->SetScriptedInput(0.f, 1.f, 0.f, false, false);
				LastPos = Player->GetChassisWorldPosM();
				BrDist = 0.f; BrTime = 0.f; BrDrift = 0.f; BrLat = 0.f;
				Sub = 2; SubT = 0.f;
			}
			return;
		}
		SubT += Dt;
		const FVector P = Player->GetChassisWorldPosM();
		BrDist += FVector::Dist2D(P, LastPos);
		LastPos = P;
		const FVector F = Player->GetForward2D();
		const float YawNow = FMath::Atan2(F.Y, F.X);
		const float YawRef = FMath::Atan2(SpotDir.Y, SpotDir.X);
		BrDrift = FMath::Max(BrDrift, FMath::Abs(FMath::RadiansToDegrees(FMath::FindDeltaAngleRadians(YawNow, YawRef))));
		BrLat = FMath::Max(BrLat, FMath::Abs(FVector::DotProduct(P - SpotP * 0.01f, SpotRight)));
		if (Player->GetSpeedKmh() < 1.5f || SubT >= 6.f)
		{
			BrTime = SubT;
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN brake from=%.0f dist=%.1f t=%.2f drift=%.1f lat=%.2f"),
				BrFrom, BrDist, BrTime, BrDrift, BrLat);
			ResetAtSpot();
			Sub = 0; SubT = 0.f;
			AutoStage = 4; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 4)
	{
		// ── 绕桩测试：全油门到 75km/h → 0.5 油门 + 满方向 3s ──
		if (Sub == 0)
		{
			SubT += Dt;
			if (SubT >= 0.30f)
			{
				Player->SetFrozen(false);
				Player->SetControlsEnabled(true);
				Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
				Sub = 1; SubT = 0.f;
			}
			return;
		}
		if (Sub == 1)
		{
			SubT += Dt;
			if (Player->GetSpeedKmh() >= 75.f || SubT >= 8.f)
			{
				TnV0 = Player->GetSpeedKmh();
				Player->SetScriptedInput(0.5f, 0.f, 1.f, false, false);
				PrevDir = Player->GetForward2D();
				{
					const FVector V3s = Player->GetVelocityM();
					const float Vs = FMath::Sqrt(V3s.X * V3s.X + V3s.Y * V3s.Y);
					PrevVelDir = Vs > 1.5f ? FVector(V3s.X / Vs, V3s.Y / Vs, 0.f) : PrevDir;
				}
				TnPeakG = 0.f; TnSumG = 0.f; TnSumT = 0.f; TnMinV = 1e9f; TnSlip = 0.f; TnPeakSlip = 0.f;
				TnPathPeakG = 0.f; TnPathSumG = 0.f; TnPathSumT = 0.f;
				TnTraceNext = 0.25f;
				Sub = 2; SubT = 0.f;
			}
			return;
		}
		SubT += Dt;
		const FVector F = Player->GetForward2D();
		const FVector V3 = Player->GetVelocityM();
		const FVector V2(V3.X, V3.Y, 0.f);
		const float V = V2.Size();
		const float YawRate = FMath::Atan2(PrevDir.X * F.Y - PrevDir.Y * F.X, FVector::DotProduct(PrevDir, F)) / FMath::Max(Dt, 1e-4f);
		PrevDir = F;
		const float LatG = FMath::Abs(V * YawRate) / 9.81f;
		TnPeakG = FMath::Max(TnPeakG, LatG);
		if (SubT >= 0.6f && SubT <= 2.2f) { TnSumG += LatG * Dt; TnSumT += Dt; }
		// ── P64：路径口径侧向 G —— 用速度方向的变化率（速度航向率）而不是车头偏航率：车头可以靠横摆闭环先转过去，
		//    但车实际走的弧线只看速度矢量；旧读数的 peakLatG 用 F（车头）算，虚高并掩盖了“只减速不转弯” ──
		{
			const FVector Vd = V > 1.5f ? FVector(V2.X / V, V2.Y / V, 0.f) : PrevVelDir;
			const float PathYawRate = FMath::Atan2(PrevVelDir.X * Vd.Y - PrevVelDir.Y * Vd.X, FVector::DotProduct(PrevVelDir, Vd)) / FMath::Max(Dt, 1e-4f);
			PrevVelDir = Vd;
			const float PathG = FMath::Abs(V * PathYawRate) / 9.81f;
			TnPathPeakG = FMath::Max(TnPathPeakG, PathG);
			if (SubT >= 0.6f && SubT <= 2.2f) { TnPathSumG += PathG * Dt; TnPathSumT += Dt; }
		}
		TnMinV = FMath::Min(TnMinV, V);
		if (V > 1.5f)
		{
			const float SlipDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(V2 / V, F), -1.f, 1.f)));
			TnSlip = FMath::Max(TnSlip, SlipDeg);
		}
		TnPeakSlip = FMath::Max(TnPeakSlip, Player->GetWheelSlipMax());
		// ── P91 转向轨迹诊断（每 0.25s 一行）：速度 / 车身侧滑角 / 偏航率 / 前轮转角 / 接地轮数 / 最大轮滑 ──
		if (SubT >= TnTraceNext)
		{
			TnTraceNext += 0.25f;
			const float TraceSlip = V > 1.5f ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(V2 / V, F), -1.f, 1.f))) : 0.f;
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN turn trace t=%.2f v=%.0f slip=%.1f yawRate=%.2f steer=%.1f gnd=%d wslip=%.2f"),
				SubT, V * 3.6f, TraceSlip, Player->GetYawRate(), FMath::RadiansToDegrees(Player->GetSteerAngleRad()),
				Player->GetGroundedCount(), Player->GetWheelSlipMax());
		}
		if (SubT >= 3.0f)
		{
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN turn v0=%.0f peakLatG=%.2f avgLatG=%.2f pathPeakG=%.2f pathAvgG=%.2f minV=%.0f endV=%.0f slipDeg=%.1f peakSlip=%.2f spin=%d"),
				TnV0, TnPeakG, TnSumT > 0.01f ? TnSumG / TnSumT : 0.f, TnPathPeakG, TnPathSumT > 0.01f ? TnPathSumG / TnPathSumT : 0.f,
				TnMinV * 3.6f, V * 3.6f, TnSlip, TnPeakSlip, TnSlip > 55.f ? 1 : 0);
			ResetAtSpot();
			Sub = 0; SubT = 0.f;
			AutoStage = 5; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 5)
	{
		// ── P64 高速转向子测试：全油门到 150km/h → 满油门 + 满方向 3s；按速度航向率量路径侧向 G / 达 0.6g·1.0g 用时 /
		//    航向变化 / 末速（验证“贴抓地上限的锁角”下高速打方向真的走弯而不是只减速）──
		if (Sub == 0)
		{
			SubT += Dt;
			if (SubT >= 0.30f)
			{
				Player->SetFrozen(false);
				Player->SetControlsEnabled(true);
				Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
				Sub = 1; SubT = 0.f;
			}
			return;
		}
		if (Sub == 1)
		{
			SubT += Dt;
			if (Player->GetSpeedKmh() >= 150.f || SubT >= 12.f)
			{
				HsV0 = Player->GetSpeedKmh();
				Player->SetScriptedInput(1.f, 0.f, 1.f, false, false);
				const FVector V3 = Player->GetVelocityM();
				const float V = FMath::Sqrt(V3.X * V3.X + V3.Y * V3.Y);
				PrevVelDir = V > 1.5f ? FVector(V3.X / V, V3.Y / V, 0.f) : Player->GetForward2D();
				HsPeakG = 0.f; HsSumG = 0.f; HsSumT = 0.f; HsT06 = -1.f; HsT10 = -1.f;
				HsYawAcc = 0.f; HsYaw1 = 0.f; HsYaw3 = 0.f;
				HsMinV = 1e9f; HsSlip = 0.f; HsPeakSlip = 0.f; HsDropG = 0.f;
				HsTraceNext = 0.25f;
				Sub = 2; SubT = 0.f;
			}
			return;
		}
		SubT += Dt;
		const FVector F = Player->GetForward2D();
		const FVector V3 = Player->GetVelocityM();
		const FVector V2(V3.X, V3.Y, 0.f);
		const float V = V2.Size();
		const FVector Vd = V > 1.5f ? FVector(V2.X / V, V2.Y / V, 0.f) : PrevVelDir;
		const float PathYawRate = FMath::Atan2(PrevVelDir.X * Vd.Y - PrevVelDir.Y * Vd.X, FVector::DotProduct(PrevVelDir, Vd)) / FMath::Max(Dt, 1e-4f);
		PrevVelDir = Vd;
		const float PathG = FMath::Abs(V * PathYawRate) / 9.81f;
		HsYawAcc += PathYawRate * Dt;
		HsPeakG = FMath::Max(HsPeakG, PathG);
		if (HsT06 < 0.f && PathG >= 0.6f) HsT06 = SubT;
		if (HsT10 < 0.f && PathG >= 1.0f) HsT10 = SubT;
		if (SubT >= 0.5f && SubT <= 2.5f) { HsSumG += PathG * Dt; HsSumT += Dt; }
		HsMinV = FMath::Min(HsMinV, V);
		if (V > 1.5f)
		{
			const float SlipDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(V2 / V, F), -1.f, 1.f)));
			HsSlip = FMath::Max(HsSlip, SlipDeg);
		}
		HsPeakSlip = FMath::Max(HsPeakSlip, Player->GetWheelSlipMax());
		// ── P64 诊断：FR_VDYN_TRACE=1 时每 0.25s 打印一行轨迹（速度 / 路径侧向 G / 车身侧滑角 / 接地轮数 / 位置），
		//    用来区分“高速打方向甩尾”是转向模型问题还是测试路线本身冲出平地/腾空撞地形 ──
		if (SubT >= HsTraceNext)
		{
			HsTraceNext += 0.25f;
			static const bool bTrace = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_VDYN_TRACE")).IsEmpty();
			if (bTrace)
			{
				int32 Ng = 0;
				for (int32 I = 0; I < 4; ++I) { if (Player->IsWheelGrounded(I)) ++Ng; }
				const float SlipNow = V > 1.5f ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(V2 / V, F), -1.f, 1.f))) : 0.f;
				const FVector P = Player->GetChassisWorldPosM();
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN hs t=%.2f v=%.0f pathG=%.2f slip=%.1f gnd=%d pos=(%.0f,%.0f) z=%.1f"),
					SubT, V * 3.6f, PathG, SlipNow, Ng, P.X, P.Y, P.Z);
			}
		}
		if (HsYaw1 == 0.f && SubT >= 1.0f) HsYaw1 = HsYawAcc;
		// ── P64 轨迹诊断（FR_VDYN_TRACE=1）：150→173 km/h 满舵前 1.7s 内 pathG 1.2~1.4g / 滑移角 0.2° / 四轮接地，转向完全正常；
		//    第 ~1.9s 车速 173→35 km/h、位移停住（撞上测试带外散布的岩石/树，probe 为 0 说明不是护板）→ 高速转向窗口取 1.5s，
		//    既能看满舵初期建立侧向 G 的响应，又不会冲出 SS1 48% 的 140m 平整测试带被障碍物打断 ──
		if (SubT >= 1.5f)
		{
			HsYaw3 = HsYawAcc;
			HsVEnd = V * 3.6f;
			HsDropG = (HsV0 - HsVEnd) / 3.6f / 1.5f / 9.81f;
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN hsturn v0=%.0f pathPeakG=%.2f pathAvgG=%.2f t06=%.2f t10=%.2f yaw1s=%.1f yawEnd=%.1f endV=%.0f dropG=%.2f minV=%.0f slip=%.1f peakSlip=%.2f spin=%d"),
				HsV0, HsPeakG, HsSumT > 0.01f ? HsSumG / HsSumT : 0.f, HsT06, HsT10, FMath::RadiansToDegrees(HsYaw1), FMath::RadiansToDegrees(HsYaw3),
				HsVEnd, HsDropG, HsMinV * 3.6f, HsSlip, HsPeakSlip, HsSlip > 55.f ? 1 : 0);
			// P58：全部测试合计的护板探针遥测（平路正常驾驶应为 0 次穿透 / 0 g 护板力）
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN probe steps=%d pen=%.1fcm upG=%.1f bodyPen=%.1f"), Player->QaProbeSteps, Player->QaProbeMaxPenCm, Player->QaMaxUpAccelG, Player->QaMaxBodyPenCm);
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN done"));
			// ── P91 空中姿态子测试（Stage6）：抬升 14m + 前飞 26m/s，分别检测 W(油门) 抬头与 D(转向) 右倾 ──
			ResetAtSpot();
			AirPeakT = 0.f; Sub = 0; SubT = 0.f;
			AutoStage = 6; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 6)
	{
		auto Launch = [this](float Th, float St)
		{
			Player->SetFrozen(false);
			Player->SetControlsEnabled(true);
			Player->PlaceOnGround(SpotP.X, SpotP.Y, SpotDir, true);
			Player->SetFrozen(false);
			Player->SetControlsEnabled(true);
			Player->QaLaunchAir(14.f, FVector(SpotDir.X * 26.f, SpotDir.Y * 26.f, 2.f));
			Player->SetScriptedInput(Th, 0.f, St, false, false);
			AirPeakT = 0.f;
		};
		if (Sub == 0)
		{
			SubT += Dt;
			if (SubT >= 0.30f) { Launch(1.f, 0.f); Sub = 1; SubT = 0.f; }
			return;
		}
		if (Sub == 1)
		{
			SubT += Dt;
			AirPeakT = FMath::Max(AirPeakT, Player->GetAirborneTimer());
			const FVector F = Player->GetChassisQuat().GetForwardVector();
			const float PitchDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(F.Z, -1.f, 1.f)));
			if (SubT >= 0.90f)
			{
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN air pitch airT=%.2f pitchDeg=%.1f (W=抬头, 正值为抬头)"), AirPeakT, PitchDeg);
				ResetAtSpot(); Sub = 2; SubT = 0.f;
			}
			return;
		}
		if (Sub == 2)
		{
			SubT += Dt;
			if (SubT >= 0.30f) { Launch(0.f, 1.f); Sub = 3; SubT = 0.f; }
			return;
		}
		if (Sub == 3)
		{
			SubT += Dt;
			AirPeakT = FMath::Max(AirPeakT, Player->GetAirborneTimer());
			const FVector R = Player->GetChassisQuat().GetRightVector();
			const float RollDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-R.Z, -1.f, 1.f)));
			if (SubT >= 0.90f)
			{
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN air roll airT=%.2f rollDeg=%.1f (D=右倾, 正值为右倾)"), AirPeakT, RollDeg);
				ResetAtSpot(); Sub = 4; SubT = 0.f;
			}
			return;
		}
		// ── P99b 冲坡起飞翻转回归：起飞前就按住 W/D 并保持到腾空（真实玩家冲坡的习惯操作），
		//    落地前车身应保持接近水平，而不是把“按住的地面油门/转向”当空中姿态输入一路后空翻/侧翻 ──
		if (Sub == 4)
		{
			SubT += Dt;
			Player->SetFrozen(false);
			Player->SetControlsEnabled(true);
			Player->SetScriptedInput(1.f, 0.f, 0.f, false, false);
			if (SubT >= 0.40f)
			{
				Player->QaLaunchAir(14.f, FVector(SpotDir.X * 26.f, SpotDir.Y * 26.f, 2.f));
				AirPeakT = 0.f; Sub = 5; SubT = 0.f;
			}
			return;
		}
		if (Sub == 5)
		{
			SubT += Dt;
			AirPeakT = FMath::Max(AirPeakT, Player->GetAirborneTimer());
			const FVector F = Player->GetChassisQuat().GetForwardVector();
			const float PitchDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(F.Z, -1.f, 1.f)));
			if (SubT >= 1.55f)
			{
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN air heldW airT=%.2f pitchDeg=%.1f (按住 W 起飞应保持水平)"), AirPeakT, PitchDeg);
				ResetAtSpot(); Sub = 6; SubT = 0.f;
			}
			return;
		}
		if (Sub == 6)
		{
			SubT += Dt;
			Player->SetFrozen(false);
			Player->SetControlsEnabled(true);
			Player->SetScriptedInput(0.f, 0.f, 1.f, false, false);
			if (SubT >= 0.40f)
			{
				Player->QaLaunchAir(14.f, FVector(SpotDir.X * 26.f, SpotDir.Y * 26.f, 2.f));
				AirPeakT = 0.f; Sub = 7; SubT = 0.f;
			}
			return;
		}
		if (Sub == 7)
		{
			SubT += Dt;
			AirPeakT = FMath::Max(AirPeakT, Player->GetAirborneTimer());
			const FVector R = Player->GetChassisQuat().GetRightVector();
			const float RollDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-R.Z, -1.f, 1.f)));
			if (SubT >= 1.55f)
			{
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN air heldD airT=%.2f rollDeg=%.1f (按住 D 起飞应保持水平)"), AirPeakT, RollDeg);
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] VDYN alldone"));
				Sub = 8;
				ExitAutoDemo();
			}
			return;
		}
		return;
	}
	if (AutoStage > 6) ExitAutoDemo();
}
// ----------------------------------------------------------------------------
// 函数：AutoDemoOasis（AutoMode=37，P91）—— 低洼树丛绿洲水池实机 QA
// 流程：StartEvent(0) 冻结玩家 → 等初始流式散布登记首个绿洲池塘（World->GetSinaiMapQA()->OasisPonds）→
//   把车摆到池塘南侧 24m 面向池心 → 等近层细胞重建/水面着色稳定 4s → 截 Oasis_Pond 后退出。
//   日志：[FuelRace] OASIS pond=(x,y,z) R=... park=... dist=...m
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoOasis(float Dt)
{
	static FVector PondP = FVector::ZeroVector;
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
		AutoStage = 1; AutoStageTime = 0.f;
		return;
	}
	if (!World || !Player) return;
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing) return;
		static bool bQaOasisCleared = false;
		if (!bQaOasisCleared) { bQaOasisCleared = true; World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(10.f); }
		AutoStageTime += Dt;
		AFuelSinaiMap* SM = World->GetSinaiMapQA();
		if (SM && SM->OasisPonds.Num() > 0)
		{
			PondP = SM->OasisPonds[0];
			// 停顿 1.2s 等初始地形/散布稳定，然后传送到池塘正南 24m 处面向池心
			if (AutoStageTime >= 1.2f)
			{
				const float ParkX = PondP.X, ParkY = PondP.Y - 2400.f;
				FVector Dir(PondP.X - ParkX, PondP.Y - ParkY, 0.f);
				Dir = Dir.GetSafeNormal2D();
				Player->PlaceOnGround(ParkX, ParkY, Dir, true);
				Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] OASIS pond=(%.0f,%.0f,%.0f) park=(%.0f,%.0f) dist=24m pending=%d"),
					PondP.X, PondP.Y, PondP.Z, ParkX, ParkY, SM->OasisPonds.Num());
				AutoStage = 2; AutoStageTime = 0.f;
			}
			return;
		}
		if (AutoStageTime >= 14.f)
		{
			UE_LOG(LogTemp, Error, TEXT("[FuelRace] OASIS no pond registered within 14s"));
			ExitAutoDemo();
		}
		return;
	}
	if (AutoStage == 2)
	{
		AutoStageTime += Dt;
		if (AutoStageTime <= Dt) return;
		if (AutoStageTime >= 4.0f)
		{
			// 传送后近层细胞可能已重建水面：再核一次列表并记录离池塘最近的水面/树木日志
			AFuelSinaiMap* SM = World->GetSinaiMapQA();
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] OASIS shot t=%.2f ponds=%d distToPond=%.1fm"), AutoStageTime,
				SM ? SM->OasisPonds.Num() : -1, FVector::Dist2D(Player->GetChassisWorldPosM() * 100.f, PondP) / 100.f);
			TakeShot(TEXT("Oasis_Pond"));
			AutoStage = 3; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.0f) ExitAutoDemo();
	}
}

// P91-2：真实风滚草模型近景 QA（AutoMode=38 tumble）：起跑后晴天 10:00，在车前 7m 的平地放置一株 42cm 半径风滚草，
// 停 0.45s 让它自然滚动一小段后截 Tumbleweed_Close，验证真实网格/2K 贴图/滚动姿态/枢轴高度。
void AFuelGameMode::AutoDemoTumble(float Dt)
{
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
		AutoStage = 1; AutoStageTime = 0.f;
		return;
	}
	if (!World || !Player) return;
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing) return;
		static bool bQaTumbleCleared = false;
		if (!bQaTumbleCleared) { bQaTumbleCleared = true; World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(10.f); }
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.4f)
		{
			// 远离发车格与 AI 车辆：向右平移 45m 的平坦砾石地停放，相机/悬挂稳定后再放风滚草
			const FVector PPos0 = Player->GetChassisWorldPosM() * 100.f;
			FVector Fwd0 = Player->GetActorForwardVector(); Fwd0.Z = 0.f; Fwd0 = Fwd0.GetSafeNormal();
			Player->PlaceOnGround(PPos0.X + 4500.f, PPos0.Y, Fwd0, true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			AutoStage = 4; AutoStageTime = 0.f;
			return;
		}
		return;
	}
	if (AutoStage == 4)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 1.6f) return;
		{
			AFuelSinaiMap* SM = World->GetSinaiMapQA();
			const FVector PPos = Player->GetChassisWorldPosM() * 100.f;
			FVector Fwd = Player->GetActorForwardVector(); Fwd.Z = 0.f; Fwd = Fwd.GetSafeNormal();
			const FVector Right(-Fwd.Y, Fwd.X, 0.f);
			const FVector SpawnXY = PPos + Fwd * 520.f + Right * 230.f;
			const float GZ = FFuelTerrain::HeightCm(SpawnXY.X, SpawnXY.Y);
			if (SM) SM->QaSpawnTumbleweedAt(FVector(SpawnXY.X, SpawnXY.Y, GZ), 46.f);
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] TUMBLE spawn=(%.0f,%.0f,%.0f) player=(%.0f,%.0f,%.0f) dist=5.7m"), SpawnXY.X, SpawnXY.Y, GZ, PPos.X, PPos.Y, PPos.Z);
			AutoStage = 2; AutoStageTime = 0.f; AutoPhase = 0;
		}
		return;
	}
	if (AutoStage == 2)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 0.08f && AutoPhase == 0) { AutoPhase = 1; TakeShot(TEXT("Tumbleweed_Close")); }
		if (AutoStageTime >= 0.70f && AutoPhase == 1)
		{
			AutoPhase = 2;
			TakeShot(TEXT("Tumbleweed_Roll"));
			AutoStage = 3; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.0f) ExitAutoDemo();
	}
}

// ============================================================================
// 函数：AutoDemoEco（AutoMode=39，P92 沙漠生态专带实机 QA）
// 流程：Stage0 开始 Event0 冻结玩家；Stage1 晴天 10:00，先在起点右侧 45m 平地（FR_ECO_QA=1 时截 Eco_Ring 验 12 种新模型）；
//   Stage2 等 OasisPonds 注册后停到池心正南 19m 面向池心，停 3.6s 截 Eco_Oasis_Bank（池岸湿生植物 + 湿草带）；
//   Stage3 在可玩区按 800m 步长扫描红海海岸点（高 15~240cm 且 16/32m 环内见海见陆），停到岸线内侧 26m 面向海，停 4.0s 截
//   Eco_Coast_Rocks（近层礁块 + 远层大型岩架 + 红海）；Stage4 回到绿洲池东 19m 面向池心，停 3.5s 截 Eco_Grove_Roots（棕榈树丛枯根/树桩）。
// 日志：[FuelRace] ECO pond=... / coast=... / shot ...
// ============================================================================
void AFuelGameMode::AutoDemoEco(float Dt)
{
	static FVector PondP = FVector::ZeroVector;
	static bool bRingShot = false;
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
		AutoStage = 1; AutoStageTime = 0.f;
		return;
	}
	if (!World || !Player) return;
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing) return;
		static bool bQaEcoCleared = false;
		if (!bQaEcoCleared) { bQaEcoCleared = true; World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(10.f); }
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.4f)
		{
			const FVector PPos0 = Player->GetChassisWorldPosM() * 100.f;
			FVector Fwd0 = Player->GetActorForwardVector(); Fwd0.Z = 0.f; Fwd0 = Fwd0.GetSafeNormal();
			Player->PlaceOnGround(PPos0.X + 4500.f, PPos0.Y, Fwd0, true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			AutoStage = 11; AutoStageTime = 0.f; AutoPhase = 0;
		}
		return;
	}
	if (AutoStage == 11)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 2.4f) return;
		// P92 QA 陈列（仅 FR_ECO_QA=1）：先在附近找一块最平坦的开阔地停车（避开起点岩石群遮挡），再用与流式散布同一套
		// CreateFHScatterComponent 在车前摆两排共 12 件新生态模型近景验材质/贴图/比例
		const bool bRing = !bRingShot && !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_ECO_QA")).IsEmpty();
		if (AutoPhase == 0 && bRing)
		{
			bRingShot = true;
			const FVector C0 = Player->GetChassisWorldPosM() * 100.f;
			FVector F0 = Player->GetActorForwardVector(); F0.Z = 0.f; F0 = F0.GetSafeNormal();
			float BestRough = 1.e9f; FVector Best = C0;
			for (int32 DY = -12; DY <= 12; ++DY)
			{
				for (int32 DX = -12; DX <= 12; ++DX)
				{
					if (DX == 0 && DY == 0) continue;
					const FVector P = C0 + FVector(DX * 2000.f, DY * 2000.f, 0.f);
					if (FFuelTerrain::HeightCm(P.X, P.Y) < 600.f) continue;
					float Mn = 1.e9f, Mx = -1.e9f;
					for (int32 A = 0; A < 8; ++A)
					{
						const float Ang = A * 0.78539816f;
						const float Hq = FFuelTerrain::HeightCm(P.X + FMath::Cos(Ang) * 900.f, P.Y + FMath::Sin(Ang) * 900.f);
						Mn = FMath::Min(Mn, Hq); Mx = FMath::Max(Mx, Hq);
					}
					const float Rough = (Mx - Mn) + (FMath::Abs(DX) + FMath::Abs(DY)) * 4.f;
					if (Rough < BestRough) { BestRough = Rough; Best = P; }
				}
			}
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] ECO showcase site (%.0f,%.0f) rough=%.1fcm"), Best.X, Best.Y, BestRough);
			Player->PlaceOnGround(Best.X, Best.Y, F0, true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			AutoPhase = 3; AutoStageTime = 0.f; return;
		}
		if (AutoPhase == 3)
		{
			if (AutoStageTime < 1.8f) return;
			AFuelSinaiMap* SM = World->GetSinaiMapQA();
			const FVector Base = Player->GetChassisWorldPosM() * 100.f;
			FVector Fwd = Player->GetActorForwardVector(); Fwd.Z = 0.f; Fwd = Fwd.GetSafeNormal();
			const FVector Rt(-Fwd.Y, Fwd.X, 0.f);
			auto Put = [&](const TCHAR* Mesh, bool bFol, float Sc, float Ahead, float Side)
			{
				const FVector P = Base + Fwd * Ahead + Rt * Side;
				const float Z = FFuelTerrain::HeightCm(P.X, P.Y);
				const bool bOk = SM && SM->QaSpawnFH(Mesh, 1, bFol, FVector(P.X, P.Y, Z), 18.f, Sc);
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] ECO showcase %s ok=%d at (%.0f,%.0f,%.0f) sc=%.2f"), Mesh, bOk ? 1 : 0, P.X, P.Y, Z, Sc);
			};
			// P92-3：湿生植物已逐株拆成变体（父网格不再保留），陈列改用单株代表
			Put(TEXT("SM_FH_Fern02V2"), true, 2.00f, 1150.f, -900.f);
			Put(TEXT("SM_FH_Celandine01V3"), true, 4.00f, 1150.f, -580.f);
			Put(TEXT("SM_FH_PeriwinklePlantV1"), false, 3.00f, 1150.f, -270.f);
			Put(TEXT("SM_FH_ShrubSorrel01V8"), true, 4.50f, 1120.f, 40.f);
			Put(TEXT("SM_FH_RootCluster01"), false, 1.00f, 1200.f, 380.f);
			Put(TEXT("SM_FH_RootCluster02"), false, 1.10f, 1220.f, 720.f);
			Put(TEXT("SM_FH_SingleRoot"), false, 1.00f, 2000.f, -1100.f);
			Put(TEXT("SM_FH_TreeStump02"), false, 1.00f, 2000.f, -720.f);
			Put(TEXT("SM_FH_CoastRocks05"), false, 0.85f, 2000.f, -350.f);
			Put(TEXT("SM_FH_CoastLandRocks02"), false, 0.68f, 2050.f, 40.f);
			Put(TEXT("SM_FH_CoastLandRocks03"), false, 0.60f, 2100.f, 500.f);
			Put(TEXT("SM_FH_CoastLandRocks04"), false, 0.52f, 2150.f, 1050.f);
			AutoPhase = 1; AutoStageTime = 0.f; return;
		}
		if (AutoPhase == 1)
		{
			if (AutoStageTime < 0.9f) return;
			TakeShot(TEXT("Eco_Ring"));
			AutoPhase = 2; AutoStageTime = 0.f; return;
		}
		if (AutoPhase == 2 && AutoStageTime < 0.5f) return;
		AutoStage = 2; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 2)
	{
		AutoStageTime += Dt;
		AFuelSinaiMap* SM = World->GetSinaiMapQA();
		if (SM && SM->OasisPonds.Num() > 0)
		{
			PondP = SM->OasisPonds[0];
			const float ParkX = PondP.X, ParkY = PondP.Y - 1900.f;
			FVector Dir(PondP.X - ParkX, PondP.Y - ParkY, 0.f);
			Dir = Dir.GetSafeNormal2D();
			Player->PlaceOnGround(ParkX, ParkY, Dir, true);
			Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] ECO pond=(%.0f,%.0f,%.0f) park=(%.0f,%.0f) dist=19m"), PondP.X, PondP.Y, PondP.Z, ParkX, ParkY);
			AutoStage = 21; AutoStageTime = 0.f;
			return;
		}
		if (AutoStageTime >= 16.f)
		{
			UE_LOG(LogTemp, Error, TEXT("[FuelRace] ECO no pond registered within 16s"));
			ExitAutoDemo();
		}
		return;
	}
	if (AutoStage == 21)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 3.8f) return;
		TakeShot(TEXT("Eco_Oasis_Bank"));
		AutoStage = 22; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 22)
	{
		// P92 QA：湿生植物带全部落在水池北半圈（南岸紧邻赛道被净空剔除），从北岸外侧 19m 朝南回看，近景验收水岸植被
		const FVector Dir(0.f, -1.f, 0.f);
		Player->PlaceOnGround(PondP.X, PondP.Y + 1900.f, Dir, true);
		Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
		AutoStage = 23; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 23)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 2.6f) return;
		TakeShot(TEXT("Eco_Oasis_North"));
		AutoStage = 24; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 24)
	{
		// P92 QA 近景：停到北岸第一株长春花（PeriwinklePlant，种子确定，位于池心东 262cm / 北 1227cm）以北 4.5m 处朝南验比例
		const FVector Dir(0.f, -1.f, 0.f);
		Player->PlaceOnGround(PondP.X + 262.f, PondP.Y + 1677.f, Dir, true);
		Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] ECO close park=(%.0f,%.0f)"), PondP.X + 262.f, PondP.Y + 1677.f);
		AutoStage = 25; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 25)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 2.2f) return;
		TakeShot(TEXT("Eco_Oasis_Close"));
		AutoStage = 3; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 0.6f) return;
		// 扫描红海海岸：可玩区 40km，800m 步长，候选点高程 15~240cm，160/320m 环内既见海(<=12cm)又见陆(>120cm)
		const float OX = FuelConst::SinaiOriginXCm;
		const float Half = FuelConst::SinaiHalfCm;
		bool bFound = false;
		FVector CoastP(0.f, 0.f, 0.f), SeaDir(0.f, 0.f, 0.f);
		float ParkX = 0.f, ParkY = 0.f, ParkZ = 0.f;
		for (int32 GY = 0; GY < 50 && !bFound; ++GY)
		{
			for (int32 GX = 0; GX < 50 && !bFound; ++GX)
			{
				const float X = OX - Half + 90000.f + GX * 80000.f;
				const float Y = -Half + 90000.f + GY * 80000.f;
				const float H = FFuelTerrain::HeightCm(X, Y);
				if (H < 15.f || H > 240.f) continue;
				float MinH = 1.e9f, MaxH = -1.e9f;
				int32 LowA = -1;
				for (int32 A = 0; A < 8; ++A)
				{
					const float Ang = A * 0.78539816f;
					const float Cx = FMath::Cos(Ang), Sy = FMath::Sin(Ang);
					const float H1 = FFuelTerrain::HeightCm(X + Cx * 16000.f, Y + Sy * 16000.f);
					const float H2 = FFuelTerrain::HeightCm(X + Cx * 32000.f, Y + Sy * 32000.f);
					const float Hs = FMath::Min(H1, H2);
					if (Hs < MinH) { MinH = Hs; LowA = A; }
					MaxH = FMath::Max(MaxH, FMath::Max(H1, H2));
				}
				if (MinH > 12.f || MaxH < 140.f || LowA < 0) continue;
				const float Ang = LowA * 0.78539816f;
				SeaDir = FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f);
				// 退到岸线内侧 26m 处停车（保证地面在滩涂以上），面向海
				ParkX = X - SeaDir.X * 2600.f; ParkY = Y - SeaDir.Y * 2600.f;
				ParkZ = FFuelTerrain::HeightCm(ParkX, ParkY);
				if (ParkX < OX - Half + 2000.f || ParkX > OX + Half - 2000.f || ParkY < -Half + 2000.f || ParkY > Half - 2000.f) continue;
				if (ParkZ < 25.f || ParkZ > 800.f) continue;
				CoastP = FVector(X, Y, H);
				bFound = true;
			}
		}
		if (!bFound)
		{
			UE_LOG(LogTemp, Error, TEXT("[FuelRace] ECO coast site not found"));
			ExitAutoDemo();
			return;
		}
		Player->PlaceOnGround(ParkX, ParkY, SeaDir, true);
		Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] ECO coast=(%.0f,%.0f,%.0f) park=(%.0f,%.0f,%.0f) dir=(%.2f,%.2f) shoreDist=26m"),
			CoastP.X, CoastP.Y, CoastP.Z, ParkX, ParkY, ParkZ, SeaDir.X, SeaDir.Y);
		AutoStage = 31; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 31)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 4.2f) return;
		TakeShot(TEXT("Eco_Coast_Rocks"));
		AutoStage = 4; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 4)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 0.6f) return;
		const float ParkX = PondP.X + 1900.f, ParkY = PondP.Y;
		FVector Dir(PondP.X - ParkX, PondP.Y - ParkY, 0.f);
		Dir = Dir.GetSafeNormal2D();
		Player->PlaceOnGround(ParkX, ParkY, Dir, true);
		Player->FlipTimer = 0.f; Player->StuckTimer = 0.f;
		AutoStage = 41; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 41)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 3.8f) return;
		TakeShot(TEXT("Eco_Grove_Roots"));
		AutoStage = 5; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 5)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.0f) ExitAutoDemo();
	}
}

// ============================================================================
// P92-2 QA：夜间车灯开关验收
//   Stage0 起 Event0 冻结 → Stage1 Clear 21:00 夜间，停 2.6s 截 Lights_ON → 切换关灯，停 0.9s 截 Lights_OFF
//   → 再切换开灯，停 0.9s 截 Lights_ON2 → 1.0s 后退出。每步打日志 Headlights QA on=... inten=...
// ============================================================================
void AFuelGameMode::AutoDemoLights(float Dt)
{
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
		AutoStage = 1; AutoStageTime = 0.f;
		return;
	}
	if (!World || !Player) return;
	if (AutoStage == 1)
	{
		if (Flow != EFuelFlow::Racing) return;
		static bool bLightSetup = false;
		if (!bLightSetup) { bLightSetup = true; World->SetWeather(EFuelWeather::Clear, true); World->SetTimeOfDayHours(21.f); }
		AutoStageTime += Dt;
		if (AutoStageTime < 2.6f) return;
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] Headlights QA stage=ON on=%d inten=%.0f"), Player->AreHeadlightsOn() ? 1 : 0, Player->GetHeadlightIntensityForQA());
		TakeShot(TEXT("Lights_ON"));
		AutoStage = 2; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 2)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 0.7f) return;
		Player->ToggleHeadlights();
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] Headlights QA stage=OFF on=%d inten=%.0f"), Player->AreHeadlightsOn() ? 1 : 0, Player->GetHeadlightIntensityForQA());
		AutoStage = 3; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 0.9f) return;
		TakeShot(TEXT("Lights_OFF"));
		AutoStage = 4; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 4)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 0.6f) return;
		Player->ToggleHeadlights();
		UE_LOG(LogTemp, Display, TEXT("[FuelRace] Headlights QA stage=ON2 on=%d inten=%.0f"), Player->AreHeadlightsOn() ? 1 : 0, Player->GetHeadlightIntensityForQA());
		AutoStage = 5; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 5)
	{
		AutoStageTime += Dt;
		if (AutoStageTime < 0.9f) return;
		TakeShot(TEXT("Lights_ON2"));
		AutoStage = 6; AutoStageTime = 0.f;
		return;
	}
	if (AutoStage == 6)
	{
		AutoStageTime += Dt;
		if (AutoStageTime > 1.0f) ExitAutoDemo();
	}
}

// ============================================================================
// P95 QA：车体陷入地面专项巡检（AutoMode=41 side）
//   起 Event0 进入 Racing 后，把玩家车依次 PlaceOnGround 到赛段中心线两侧路肩/沙坡上：
//   关闭控制（手刹+脚刹）使其自然落地，等待悬挂/探针/重力收敛（-SideTime=秒，默认 2.4），
//   分别在落地后 0.12s（初瞬态）与稳定后打印 [FR-GROUNDQA]（全车可见网格逐顶点真实穿地深度、四轮底部离地间隙、
//   悬挂/接地/坡度/探针数），并用固定低机位 3/4 侧拍留证，随后换下一个点；全部完成恢复镜头并退出。
//   参数：-SideTime=秒（每点稳定时长）；-SideOnly=下标（只测单点）；-SideScan=1（现场扫描全部赛段两侧 1.8~9m 内最陡的 16 个互距>500m 的点）。
// ============================================================================
void AFuelGameMode::AutoDemoSide(float Dt)
{
	struct FSidePose { int32 Stage; float Frac; int32 Side; float ExtraM; };
	static TArray<FSidePose> Poses;
	static bool bBuilt = false;

	if (AutoStage == 0)
	{
		AutoEvent = 0;
		StartEvent(0);
		if (Player)
		{
			Player->SetAutoPilot(false);
			Player->SetControlsEnabled(false);
		}
		AutoStage = 1; AutoStageTime = 0.f;
		AutoPhase = -1; AutoPhaseTime = 0.f;
		AutoPitchStage = 0; AutoPendingShotTimer = 0.f;
		return;
	}
	if (Flow != EFuelFlow::Racing || !World || !Player) return;
	AutoStageTime += Dt;

	if (!bBuilt)
	{
		bBuilt = true;
		int32 Scan = 0;
		FParse::Value(FCommandLine::Get(), TEXT("SideScan="), Scan);
		if (Scan == 1)
		{
			// 现场扫描：所有赛段中心线两侧 1.8/3.5/6/9m，2% 段长步进求地形法线坡度，取最陡且互距 > 500m 的 16 个点
			struct FCand { FSidePose P; float Slope; FVector Pos; };
			TArray<FCand> Cands;
			for (int32 S = 0; S < FuelConst::SinaiStageCount; ++S)
			{
				const float Len = World->SinaiStageLengthM(S);
				if (Len < 300.f) continue;
				for (float Fr = 0.05f; Fr <= 0.951f; Fr += 0.02f)
				{
					FVector Dir;
					const FVector C = World->SinaiStagePointCm(S, Fr, &Dir);
					Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
					const FVector R(-Dir.Y, Dir.X, 0.f);
					const float HW = FMath::Clamp(FFuelTerrain::SinaiRoadHalfWidthCm(S) * 0.01f, 2.f, 12.f);
					for (int32 Side = -1; Side <= 1; Side += 2)
					{
						const float ExArr[4] = { 1.8f, 3.5f, 6.f, 9.f };
						for (int32 Ei = 0; Ei < 4; ++Ei)
						{
							const FVector Q = C + R * (Side * (HW + ExArr[Ei]) * 100.f);
							const FVector N = FFuelTerrain::NormalAt(Q.X, Q.Y);
							const float Slope = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(N.Z, -1.f, 1.f)));
							FCand& Nd = Cands.AddDefaulted_GetRef();
							Nd.P = { S, Fr, Side, ExArr[Ei] }; Nd.Slope = Slope; Nd.Pos = Q;
						}
					}
				}
			}
			Cands.Sort([](const FCand& A, const FCand& B) { return A.Slope > B.Slope; });
			TArray<FVector> ChosenPos;
			for (const FCand& Cd : Cands)
			{
				if (Poses.Num() >= 16) break;
				bool bNear = false;
				for (const FVector& CP : ChosenPos)
				{
					if (FVector::DistSquared2D(CP, Cd.Pos) < FMath::Square(50000.f)) { bNear = true; break; }
				}
				if (bNear) continue;
				Poses.Add(Cd.P); ChosenPos.Add(Cd.Pos);
				UE_LOG(LogTemp, Display, TEXT("[FR-GROUNDQA] scanPick n=%d stage=%d frac=%.2f side=%d extra=%.1f slope=%.1f pos=(%.0f,%.0f)"),
					Poses.Num() - 1, Cd.P.Stage, Cd.P.Frac, Cd.P.Side, Cd.P.ExtraM, Cd.Slope, Cd.Pos.X, Cd.Pos.Y);
			}
		}
		else
		{
			Poses = {
				{0, 0.20f, +1, 2.f}, {0, 0.20f, -1, 6.f},
				{1, 0.25f, +1, 2.f}, {1, 0.25f, -1, 2.f}, {1, 0.60f, +1, 7.f}, {1, 0.60f, -1, 7.f},
				{2, 0.35f, +1, 2.f}, {2, 0.35f, -1, 5.f},
				{4, 0.40f, +1, 6.f}, {4, 0.40f, -1, 2.f},
				{6, 0.25f, +1, 2.f}, {6, 0.25f, -1, 2.f}, {6, 0.55f, +1, 6.f}, {6, 0.55f, -1, 6.f},
				{8, 0.45f, +1, 2.f}, {8, 0.45f, -1, 5.f},
			};
		}
	}
	const int32 NumPoses = Poses.Num();
	float Settle = 2.4f;
	FParse::Value(FCommandLine::Get(), TEXT("SideTime="), Settle);
	int32 Only = -1;
	FParse::Value(FCommandLine::Get(), TEXT("SideOnly="), Only);
	if (AutoPhase < 0) AutoPhase = (Only >= 0 && Only < NumPoses) ? Only : 0;

	// 子步骤：0=摆放并开始计时；1=落地稳定（0.12s 先测一次初瞬态，Settle 秒后正式测量+截图）；2=拍后 0.5s 进下一个点
	if (AutoPitchStage == 0)
	{
		if (AutoPhase >= NumPoses) { Player->bQaCamOverride = false; UE_LOG(LogTemp, Display, TEXT("[FR-GROUNDQA] SideTest done poses=%d"), AutoPhase); ExitAutoDemo(); return; }
		const FSidePose& Ps = Poses[AutoPhase];
		const float HWm = FMath::Clamp(FFuelTerrain::SinaiRoadHalfWidthCm(Ps.Stage) * 0.01f, 2.f, 12.f);
		const float LatM = Ps.Side * (HWm + Ps.ExtraM);
		FVector Dir;
		const FVector C = World->SinaiStagePointCm(Ps.Stage, Ps.Frac, &Dir);
		Dir.Z = 0.f; Dir = Dir.GetSafeNormal();
		const FVector R(-Dir.Y, Dir.X, 0.f);
		FVector Q = C + R * (LatM * 100.f);
		Q.Z = FFuelTerrain::HeightCm(Q.X, Q.Y);
		Player->ClearScriptedInput();
		Player->SetAutoPilot(false);
		Player->SetFrozen(false);
		Player->SetControlsEnabled(false);
		Player->PlaceOnGround(Q.X, Q.Y, Dir, true);
		Player->RaceSeq = Ps.Stage;
		// 低机位 3/4 侧拍：机位在靠路一侧、车前 7.5m、侧向 5.5m、地面之上 2.3m，看向车身中部（约 9.3m 外完整入画）
		FVector CamXY = Q - R * (Ps.Side * 550.f) + Dir * 750.f;
		const float CamGZ = FFuelTerrain::HeightCm(CamXY.X, CamXY.Y);
		Player->QaCamPos = FVector(CamXY.X, CamXY.Y, CamGZ + 230.f);
		Player->QaCamTarget = FVector(Q.X, Q.Y, Q.Z + 80.f);
		Player->QaCamFOV = 55.f;
		Player->bQaCamOverride = true;
		Player->ResetQaStats();
		UE_LOG(LogTemp, Display, TEXT("[FR-GROUNDQA] place idx=%d stage=%d frac=%.2f roadHW=%.1fm lat=%.1fm pos=(%.0f,%.0f,%.0f)"),
			AutoPhase, Ps.Stage, Ps.Frac, HWm, LatM, Q.X, Q.Y, Q.Z);
		AutoPitchStage = 1; AutoPhaseTime = 0.f; AutoPendingShotTimer = 0.f;
		return;
	}
	if (AutoPitchStage == 1)
	{
		AutoPhaseTime += Dt;
		const FSidePose& Ps = Poses[AutoPhase];
		const TCHAR* SideStr = Ps.Side > 0 ? TEXT("R") : TEXT("L");
		if (AutoPendingShotTimer == 0.f && AutoPhaseTime >= 0.12f)
		{
			AutoPendingShotTimer = 1.f; // 已打印初瞬态
			Player->QaLogMeshPenetration(FString::Printf(TEXT("side%02d_early_S%d_%s%.0f"), AutoPhase, Ps.Stage, SideStr, Ps.ExtraM));
		}
		if (AutoPhaseTime < Settle) return;
		Player->QaLogMeshPenetration(FString::Printf(TEXT("side%02d_S%d_%s%.0f"), AutoPhase, Ps.Stage, SideStr, Ps.ExtraM));
		TakeShot(FString::Printf(TEXT("Side_%02d_S%d_%s%d"), AutoPhase, Ps.Stage, SideStr, FMath::RoundToInt(Ps.ExtraM)));
		AutoPitchStage = 2; AutoPhaseTime = 0.f;
		return;
	}
	if (AutoPitchStage == 2)
	{
		AutoPhaseTime += Dt;
		if (AutoPhaseTime < 0.5f) return;
		++AutoPhase;
		AutoPitchStage = 0; AutoPhaseTime = 0.f;
		if (Only >= 0)
		{
			Player->bQaCamOverride = false;
			UE_LOG(LogTemp, Display, TEXT("[FR-GROUNDQA] SideTest done single=%d"), Only);
			ExitAutoDemo();
		}
	}
}
