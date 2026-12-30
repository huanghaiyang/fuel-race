// ============================================================================
// 文件：FuelAutoDemoMenu.cpp
// 所属模块：GameMode / 自动巡游实现（菜单、加载、UI 与 HUD 类巡游：-AutoDemo 的 AutoMode 16/19/20/5/15）
// 文件职责（每个函数对应一个 -AutoMode 编号的巡游，用 AutoStage/AutoShotIdx/AutoStageTime 推进状态机并 TakeShot 截图）：
//   - AutoDemoGarage2（AutoMode=20 garage2）：P16 车库全流程巡游：重置调校为原厂/零件选项为 0/环境为默认并回主菜单；
//     按时间线调用真实的 MenuInput/MenuAuxKey 驱动界面：Root→Locations(G01)→Events(G02)→T 进赛前环境设置(G03)→写入自定义环境
//     （17.1h 黄金时刻沙暴、云量 +0.1、风力 1.2、龙卷风标准）Instant 预览(G04)→选中龙卷风行切为强(G05)→返回 Events/Locations/Root→
//     进车库(G06)→T 进调校工坊(G07)→Tab 切下一预设(G08)→用 AdjustTuneSlider 回调两根滑杆(G09)→回车库→P 进零件箱(G10)→
//     切到轻量化空气动力套件(G11)→回车库展示轻量化外观(G12)→回 Root→再进 Events→T 进环境设置→高亮 START RACE(G13)→确认开赛，
//     打印调校/套件/环境日志并转入开赛分支（1.0s 截 G14_Race_EnvApplied 并打环境生效日志，4.4s 截 G15 后再 6.2s 退出）。
//   - AutoDemoBoot（AutoMode=16 boot）：P5 延迟加载全流程巡游：Stage1 在世界为空时截图/操作标题(B01)、地点(B02)、赛事(B03) 三张纯 2D
//     界面并确认进入赛事触发 Loading；Stage2 在加载中按进度截 B04_Loading_Assets(≥12%)、B05_Loading_World(≥62%)、B06_Loading_Ready(≥93%)，
//     并在倒计时预热门控期间(Countdown 且 IsCountdownWarmup) 截 B06b_Warmup_TrackView；武装后转 Stage3；Stage3 1.5s 截 B07_Race_Ready；
//     Stage4 1.6s 后退出。
//   - AutoDemoMenuTour（AutoMode=15 menutour）：P2 两步式菜单巡游：从 Root 出发依次截 M01_Root → 确认到 Locations（M02 西奈）→
//     下移到 PRIME RIDGE（M03）→ 上移回西奈并确认进 Events（M04）→ 下移到第二场（M05）→ 右切地区到 PRIME RIDGE（M06）→ 返回 Locations（M07）
//     → 退出。
//   - AutoDemoUI（AutoMode=5 ui）：UI+手柄巡游：重置图形默认并应用显示；开启合成手柄（bAutoPadActive=true），每帧用
//     FuelAutoPad::BuildAutoUiPad(AutoStageTime) 生成虚拟 XInput 原始状态交给真实手柄层；按 13 个时间点截 UI01..UI13（主菜单键盘/手柄提示、
//     选项 HIGH/LOW/ULTRA/窗口化/高级渲染页/高级全关、自由驾驶手柄驾驶、回主菜单、暂停、暂停中的选项、比赛手柄 HUD）；59.5s 后退出。
//   - AutoDemoHud（AutoMode=19 hud）：P15 HUD 重做巡游：StartEvent(0) 后按阶段：倒计时 0.75s 截 HUD01_Countdown → GO 横幅出现 0.18s 后截
//     HUD02_GoBanner → 比赛中 4.5s 截 HUD03_Racing 并强制触发检查点闪光 → 0.14s 截 HUD04_CheckpointFlash → 0.8s 调 FinishRaceForPlayer 进结算
//     → 1.1s 截 HUD05_Results → 0.5s 后退出。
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




	// P16 tour (`-AutoDemo -AutoMode=20|garage2`): Event Setup (time / weather / clouds / wind / tornado), then the
	// garage tuning workshop (preset + slider adjust), parts bin (lightweight aero pack hides the roof kit), then starts
	// the event with the custom environment to prove the setup reaches the world.
// ----------------------------------------------------------------------------
// 函数：AutoDemoGarage2（AutoMode=20）—— P16 车库全流程巡游（详见文件头）：第一次调用重置调校/零件/环境并回主菜单；随后按 AutoShotIdx
//   时间线逐步调用 MenuInput/MenuAuxKey 走完 地点→赛事→赛前环境设置（自定义+强龙卷风）→车库→调校→零件→再开赛，最后在开赛分支
//   截 G14/G15 并退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoGarage2(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		// ── 初始化：归一化调校/零件数组、滑杆恢复原厂(0.5)、零件选项归零、环境覆盖关闭、页面回 Root/Locations/Events 并配置展厅 ──
		FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
		for (int32 i = 0; i < FuelTune::NumSliders; ++i) Save->VehicleTune[GarageVehicle * FuelTune::NumSliders + i] = FuelTune::DefaultNorm;
		for (int32 s = 0; s < FuelParts::Count; ++s) SetPartOption(GarageVehicle, s, 0);
		Save->bEnvCustom = false; Save->EnvCloudBias = 0.f; Save->EnvWindScale = 1.f; Save->EnvTornado = 1;
		Page = EFuelPage::Root; RootIndex = 0; Flow = EFuelFlow::Menu; LocationIndex = 0; EventIndex = 0;
		ConfigureShowroom(false);
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Garage2QA start: partAssembled=%d partComponents=%d"), Player && Player->IsPartAssembled() ? 1 : 0, Player ? Player->GetPartComponentCount() : 0);
		return;
	}
	// ── 开赛分支：1.0s 截 G14_Race_EnvApplied（打印当前时间/天气/太阳高度角验证环境已生效），4.4s 截 G15，6.2s 后退出 ──
	if (Flow == EFuelFlow::Countdown || Flow == EFuelFlow::Racing)
	{
		AutoStageTime += Dt;
		if (AutoShotIdx == 0 && Flow == EFuelFlow::Racing && AutoStageTime >= 1.0f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] Garage2QA race start: hour=%.2f weather=%d sunElev=%.1f"), World ? World->GetTimeOfDayHours() : -1.f, World ? (int32)World->GetWeather() : -1, World ? World->GetSunElevationDeg() : 0.f);
			TakeShot(TEXT("G14_Race_EnvApplied")); ++AutoShotIdx;
		}
		else if (AutoShotIdx == 1 && AutoStageTime >= 4.4f)
		{
			TakeShot(TEXT("G15_Race_EnvApplied_2")); ++AutoShotIdx;
		}
		else if (AutoShotIdx >= 2 && AutoStageTime >= 6.2f)
		{
			ExitAutoDemo();
		}
		return;
	}
	AutoStageTime += Dt;
	switch (AutoShotIdx)
	{
	// ── 菜单脚本时间线（step 0..34）：注释标明每步操作——确认进 Locations、截图、进 Events、T 进环境设置、截图；写入自定义环境并预览 ──
	case 0: if (AutoStageTime >= 1.4f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Root -> Locations
	case 1: if (AutoStageTime >= 2.2f) { TakeShot(TEXT("G01_Locations")); ++AutoShotIdx; } break;
	case 2: if (AutoStageTime >= 2.8f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Locations -> Events
	case 3: if (AutoStageTime >= 3.8f) { TakeShot(TEXT("G02_Events")); ++AutoShotIdx; } break;
	case 4: if (AutoStageTime >= 4.4f) { MenuAuxKey(0); ++AutoShotIdx; } break;                   // T -> Event Setup
	case 5: if (AutoStageTime >= 5.4f) { TakeShot(TEXT("G03_EventSetup_EventDefault")); ++AutoShotIdx; } break;
	case 6:
		if (AutoStageTime >= 6.0f)
		{
			// custom environment: golden-hour sandstorm, heavier cloud deck, stronger wind
			// ── 写入自定义环境：17.1h 黄金时刻沙暴、云量偏差 +0.1、风力 1.2、龙卷风标准，并立即(Instant)预览到世界 ──
			Save->bEnvCustom = true;
			Save->EnvHour = 17.1f;
			Save->EnvWeather = static_cast<int32>(EFuelWeather::Sandstorm);
			Save->EnvCloudBias = 0.1f;
			Save->EnvWindScale = 1.2f;
			Save->EnvTornado = 1;
			ApplyEventEnvPreview(true);
			++AutoShotIdx;
		}
		break;
	case 7: if (AutoStageTime >= 7.2f) { TakeShot(TEXT("G04_EventSetup_Custom")); ++AutoShotIdx; } break;
	// ── 选中龙卷风行(EnvRow=4) 确认切换为标准→强 并截图 G05 ──
	case 8: if (AutoStageTime >= 7.8f) { EnvRow = 4; MenuInput(0, 0, true, false); ++AutoShotIdx; } break; // TORNADO standard -> strong
	case 9: if (AutoStageTime >= 9.0f) { TakeShot(TEXT("G05_EventSetup_StrongTornado")); ++AutoShotIdx; } break;
	// ── 连续返回：环境设置→Events→Locations→Root ──
	case 10: if (AutoStageTime >= 9.6f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;   // back -> Events
	case 11: if (AutoStageTime >= 10.4f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Locations
	case 12: if (AutoStageTime >= 11.2f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Root
	// ── Root 下移两项到 Garage 并确认，截 G06_Garage_Stock ──
	case 13: if (AutoStageTime >= 11.8f) { MenuInput(0, 1, false, false); MenuInput(0, 1, false, false); MenuInput(0, 0, true, false); ++AutoShotIdx; } break; // Root -> Garage
	case 14: if (AutoStageTime >= 13.2f) { TakeShot(TEXT("G06_Garage_Stock")); ++AutoShotIdx; } break;
	// ── T 进入调校工坊，截 G07_Tune_Stock ──
	case 15: if (AutoStageTime >= 13.8f) { MenuAuxKey(0); ++AutoShotIdx; } break;                 // T -> Tuning Workshop
	case 16: if (AutoStageTime >= 14.8f) { TakeShot(TEXT("G07_Tune_Stock")); ++AutoShotIdx; } break;
	// ── Tab 循环到下一预设(DUNE SPRINT)，截 G08 ──
	case 17: if (AutoStageTime >= 15.4f) { MenuAuxKey(2); ++AutoShotIdx; } break;                 // Tab -> next preset (DUNE SPRINT)
	case 18: if (AutoStageTime >= 16.4f) { TakeShot(TEXT("G08_Tune_PresetDuneSprint")); ++AutoShotIdx; } break;
	// ── 手动调两根滑杆（第 5 根 -0.10、第 1 根 +0.10），截 G09_Tune_Adjusted ──
	case 19: if (AutoStageTime >= 17.0f) { TuneSlider = 4; AdjustTuneSlider(-0.10f); TuneSlider = 0; AdjustTuneSlider(0.10f); ++AutoShotIdx; } break;
	case 20: if (AutoStageTime >= 18.0f) { TakeShot(TEXT("G09_Tune_Adjusted")); ++AutoShotIdx; } break;
	case 21: if (AutoStageTime >= 18.6f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Garage
	// ── 回车库后按 P 进零件箱，截 G10_Parts_Bin ──
	case 22: if (AutoStageTime >= 19.2f) { MenuAuxKey(1); ++AutoShotIdx; } break;                 // P -> Parts bin
	case 23: if (AutoStageTime >= 20.2f) { TakeShot(TEXT("G10_Parts_Bin")); ++AutoShotIdx; } break;
	// ── 选中 AeroKit 槽右切到 LIGHTWEIGHT 轻量化套件并截 G11；回车库截 G12_Garage_LightweightPack ──
	case 24: if (AutoStageTime >= 20.8f) { PartsSlot = FuelParts::AeroKit; MenuInput(1, 0, false, false); ++AutoShotIdx; } break; // -> LIGHTWEIGHT pack
	case 25: if (AutoStageTime >= 21.8f) { TakeShot(TEXT("G11_Parts_Lightweight")); ++AutoShotIdx; } break;
	case 26: if (AutoStageTime >= 22.4f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // back -> Garage
	case 27: if (AutoStageTime >= 23.6f) { TakeShot(TEXT("G12_Garage_LightweightPack")); ++AutoShotIdx; } break;
	case 28: if (AutoStageTime >= 24.2f) { MenuInput(0, 0, false, true); ++AutoShotIdx; } break;  // Garage -> Root
	case 29: if (AutoStageTime >= 24.6f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Root -> Locations
	case 30: if (AutoStageTime >= 25.0f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;   // Locations -> Events
	case 31: if (AutoStageTime >= 25.4f) { MenuAuxKey(0); ++AutoShotIdx; } break;                 // T -> Event Setup
	// ── 高亮最后一行 START RACE 并截 G13_EventSetup_ReadyToStart ──
	case 32: if (AutoStageTime >= 25.8f) { EnvRow = EnvRowCount() - 1; ++AutoShotIdx; } break;    // highlight START RACE
	case 33: if (AutoStageTime >= 26.6f) { TakeShot(TEXT("G13_EventSetup_ReadyToStart")); ++AutoShotIdx; } break;
	// ── 确认开始比赛：打印调校/套件/环境参数日志，MenuInput 确认 START RACE → StartEvent，并重置截图计数转入开赛分支 ──
	case 34:
		if (AutoStageTime >= 27.2f)
		{
			const FVehicleTuning Tn = GetTuningFor(GarageVehicle);
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] Garage2QA start race: tuning power=%.2f top=%.2f grip=%.2f steer=%.2f ride=%+.1fcm spring=%.2f arb=%.2f boost=%.2f mass=%.3f aero=%d env(custom=%d hour=%.2f weather=%d cloud=%+.1f wind=%.1f tornado=%d)"),
				Tn.Power, Tn.TopSpeed, Tn.Grip, Tn.Steering, Tn.RideHeightCm, Tn.SpringRate, Tn.AntiRoll, Tn.Boost, Tn.MassScale,
				GetPartOption(GarageVehicle, FuelParts::AeroKit), Save->bEnvCustom ? 1 : 0, Save->EnvHour, Save->EnvWeather, Save->EnvCloudBias, Save->EnvWindScale, Save->EnvTornado);
			MenuInput(0, 0, true, false); // confirm START RACE -> StartEvent(EventIndex)
			// Hand over to the race-capture branch above (Flow == Countdown/Racing): restart its shot counter/timer.
			AutoShotIdx = 0; AutoStageTime = 0.f;
		}
		break;
	default: break;
	}
	return;
}

	// P5: deferred-boot tour (`-AutoDemo -AutoMode=16|boot`): proves the title/location/event menus run with NO world
	// (World == nullptr), then walks the loading pipeline (registry -> async prefetch -> stepwise world build ->
	// spawn -> ready gate) and captures the loading screen, then confirms the race starts with a ready world.
// ----------------------------------------------------------------------------
// 函数：AutoDemoBoot（AutoMode=16）—— P5 延迟加载全流程巡游（详见文件头）：Stage1 无世界标题/地点/赛事三张 2D 界面并触发 Loading；
//   Stage2 按加载进度截 B04/B05/B06 并在倒计时预热门控期间截 B06b_Warmup_TrackView；武装后 Stage3 截 B07_Race_Ready；Stage4 退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoBoot(float Dt)
{
	// ── Stage 0：记录启动时世界/玩家均为空（验证标题页不加载世界）──
	if (AutoStage == 0) { AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0; UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA start: world=%d player=%d"), World ? 1 : 0, Player ? 1 : 0); return; }
	if (AutoStage == 1)
	{
		AutoStageTime += Dt;
		switch (AutoShotIdx)
		{
		// ── Stage 1：无世界状态下截 B01_Title_NoWorld → 确认进 Locations 截 B02 → 确认进 Events 截 B03 → 再确认进入 Loading ──
		case 0: if (AutoStageTime >= 2.2f) { UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA title shot: world=%d player=%d"), World ? 1 : 0, Player ? 1 : 0); TakeShot(TEXT("B01_Title_NoWorld")); ++AutoShotIdx; } break;
		case 1: if (AutoStageTime >= 3.3f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
		case 2: if (AutoStageTime >= 4.9f) { TakeShot(TEXT("B02_Locations_NoWorld")); ++AutoShotIdx; } break;
		case 3: if (AutoStageTime >= 5.8f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
		case 4: if (AutoStageTime >= 7.4f) { TakeShot(TEXT("B03_Events_NoWorld")); ++AutoShotIdx; } break;
		case 5: if (AutoStageTime >= 8.3f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
		default: break;
		}
		// ── 进入 Loading 流程后转 Stage 2 ──
		if (AutoShotIdx >= 6 && Flow == EFuelFlow::Loading)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA loading started t=%.2f world=%d"), AutoStageTime, World ? 1 : 0);
			AutoStage = 2; AutoShotIdx = 0; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 2)
	{
		// ── Stage 2：按显示进度阈值截图：≥12% 截 B04_Loading_Assets、≥62% 截 B05_Loading_World、≥93% 截 B06_Loading_Ready ──
		if (AutoShotIdx == 0 && LoadShownProgress >= 0.12f) { TakeShot(TEXT("B04_Loading_Assets")); ++AutoShotIdx; }
		else if (AutoShotIdx == 1 && LoadShownProgress >= 0.62f) { TakeShot(TEXT("B05_Loading_World")); ++AutoShotIdx; }
		else if (AutoShotIdx == 2 && LoadShownProgress >= 0.93f) { TakeShot(TEXT("B06_Loading_Ready")); ++AutoShotIdx; }
		// ── P7：倒计时预热门控期间（加载界面仍覆盖起跑网格）截 B06b_Warmup_TrackView 并记录门控状态日志 ──
		else if (AutoShotIdx == 3 && Flow == EFuelFlow::Countdown && IsCountdownWarmup())
		{
			// P7: loading screen still covers the start-grid view while the entry gate drains/during render settle
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA warmup shot: gate jobs=%d stage=%d resourcesReady=%d"), GetEntryGateJobs(), GateStage, IsEntryResourcesReady() ? 1 : 0);
			TakeShot(TEXT("B06b_Warmup_TrackView"));
			++AutoShotIdx;
		}
		// ── 倒计时已武装（门控通过）：加载流程完成，转 Stage 3 ──
		if (Flow == EFuelFlow::Countdown && IsCountdownArmed())
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA loading finished: flow=%d world=%d player=%d shots=%d"), (int32)Flow, World ? 1 : 0, Player ? 1 : 0, AutoShotIdx);
			AutoStage = 3; AutoStageTime = 0.f;
		}
		return;
	}
	if (AutoStage == 3)
	{
		AutoStageTime += Dt;
		// ── Stage 3：进入比赛就绪后 1.5s 截 B07_Race_Ready，转 Stage 4（1.6s 后退出）──
		if (AutoStageTime >= 1.5f) { TakeShot(TEXT("B07_Race_Ready")); AutoStage = 4; AutoStageTime = 0.f; }
		return;
	}
	if (AutoStage == 4)
	{
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.6f) ExitAutoDemo();
		return;
	}
	return;
}

	// P2: scripted location -> event menu walk (verifies the two-step flow + the new UI pages with real screenshots).
// ----------------------------------------------------------------------------
// 函数：AutoDemoMenuTour（AutoMode=15）—— P2 两步式菜单巡游（详见文件头）：从 Root 开始用 MenuInput 走 地点↔赛事↔地区切换 的完整路径，
//   每个界面稳定后截图 M01..M07，最后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoMenuTour(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
		Page = EFuelPage::Root; RootIndex = 0; Flow = EFuelFlow::Menu; LocationIndex = 0; EventIndex = 0;
		ConfigureShowroom(false);
		return;
	}
	AutoStageTime += Dt;
	switch (AutoShotIdx)
	{
	// ── 菜单巡游脚本：M01 Root →确认→ M02 Locations(Sinai) →下移→ M03 Locations(Prime) →上移并确认→ M04 Events(Sinai) →下移→ M05 →右切地区→ M06 Events(Prime) →返回→ M07 ──
	case 0: if (AutoStageTime >= 1.6f) { TakeShot(TEXT("M01_Root")); AutoShotIdx++; } break;
	case 1: if (AutoStageTime >= 2.3f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break;
	case 2: if (AutoStageTime >= 4.0f) { TakeShot(TEXT("M02_Locations_Sinai")); AutoShotIdx++; } break;
	// ── 在 Locations 页下移到 PRIME RIDGE ──
	case 3: if (AutoStageTime >= 4.7f) { MenuInput(0, 1, false, false); AutoShotIdx++; } break;
	case 4: if (AutoStageTime >= 6.3f) { TakeShot(TEXT("M03_Locations_Prime")); AutoShotIdx++; } break;
	// ── 上移回西奈并确认进入 Events 页 ──
	case 5: if (AutoStageTime >= 7.0f) { MenuInput(0, 1, false, false); MenuInput(0, 0, true, false); AutoShotIdx++; } break;
	case 6: if (AutoStageTime >= 8.8f) { TakeShot(TEXT("M04_Events_Sinai")); AutoShotIdx++; } break;
	case 7: if (AutoStageTime >= 9.5f) { MenuInput(0, 1, false, false); AutoShotIdx++; } break;
	case 8: if (AutoStageTime >= 11.1f) { TakeShot(TEXT("M05_Events_Sinai_2")); AutoShotIdx++; } break;
	// ── 在 Events 页右切地区到 PRIME RIDGE ──
	case 9: if (AutoStageTime >= 11.8f) { MenuInput(1, 0, false, false); AutoShotIdx++; } break;
	case 10: if (AutoStageTime >= 13.4f) { TakeShot(TEXT("M06_Events_Prime")); AutoShotIdx++; } break;
	case 11: if (AutoStageTime >= 14.2f) { MenuInput(0, 0, false, true); AutoShotIdx++; } break;
	case 12: if (AutoStageTime >= 15.9f) { TakeShot(TEXT("M07_Locations_Back")); AutoShotIdx++; } break;
	// ── 返回 Locations 截 M07 后退出巡游 ──
	case 13: if (AutoStageTime >= 17.5f) { ExitAutoDemo(); AutoShotIdx++; } break;
	default: break;
	}
	return;
}

	// UI + gamepad tour: options page driven by a synthetic XInput pad, then a gamepad-driven Free Ride.
// ----------------------------------------------------------------------------
// 函数：AutoDemoUI（AutoMode=5）—— UI+手柄合成输入巡游（详见文件头）：重置图形默认、同步语言、开合成手柄，按 FuelAutoPad 脚本驱动整个
//   选项流程/自由驾驶/暂停/赛事，按 13 个时间点截 UI01..UI13，59.5s 后退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoUI(float Dt)
{
	if (AutoStage == 0)
	{
		AutoStage = 1;
		AutoStageTime = 0.f;
		AutoShotIdx = 0;
		// ── 首次调用：重置默认图形并应用显示、把当前语言写回存档保存、回主菜单并配置展厅、开启合成手柄模式 ──
		FFuelGraphics::ResetDefaults(Save);
		FFuelGraphics::Apply(Save, true);
		// Keep the profile's language in sync with the running UI (-Lang= override or the saved choice).
		Save->Language = FFuelLoc::GetLanguage();
		SaveProfile();
		Page = EFuelPage::Root;
		RootIndex = 0;
		Flow = EFuelFlow::Menu;
		ConfigureShowroom(false);
		bAutoPadActive = true;
		AutoPadRaw = FFuelPadRaw();
		return;
	}
	AutoStageTime += Dt;
	bAutoPadActive = true;
	// ── 每帧：开启合成手柄并由脚本按运行时间生成原始手柄输入（FuelAutoPlayerTick 中会送入 Pad.ProcessRaw 走真实边沿检测）──
	AutoPadRaw = FuelAutoPad::BuildAutoUiPad(AutoStageTime);
	struct FUiShot { float T; const TCHAR* Name; };
	// ── 13 个截图时间表（时间秒 → 截图名）：UI01..UI06、UI12/UI13 选项各状态、UI07 自由驾驶、UI08 主菜单、UI09 暂停、UI10 暂停中选项、UI11 比赛 HUD ──
	static const FUiShot Shots[] =
	{
		{ 1.70f, TEXT("UI01_Root_Keyboard") },
		{ 3.60f, TEXT("UI02_Root_Gamepad") },
		{ 7.30f, TEXT("UI03_Options_High") },
		{ 12.30f, TEXT("UI04_Options_Low") },
		{ 14.80f, TEXT("UI05_Options_Ultra") },
		{ 20.80f, TEXT("UI06_Options_Windowed") },
		{ 24.85f, TEXT("UI12_Options_Advanced") },
		{ 30.60f, TEXT("UI13_Options_AdvancedOff") },
		{ 40.50f, TEXT("UI07_FreeRide_GamepadDrive") },
		{ 43.20f, TEXT("UI08_Root_AfterGamepad") },
		{ 52.80f, TEXT("UI09_Pause_Gamepad") },
		{ 55.80f, TEXT("UI10_Options_FromPause") },
		{ 58.50f, TEXT("UI11_Race_GamepadHud") },
	};
	const int32 ShotCount = UE_ARRAY_COUNT(Shots);
	// ── 到点截图并递增序号 ──
	if (AutoShotIdx < ShotCount && AutoStageTime >= Shots[AutoShotIdx].T)
	{
		TakeShot(Shots[AutoShotIdx].Name);
		AutoShotIdx++;
	}
	// ── 59.5 秒后退出巡游 ──
	if (AutoStageTime > 59.5f)
	{
		ExitAutoDemo();
	}
	return;
}

	// P15 HUD redesign capture tour (`-AutoDemo -AutoMode=hud`): countdown -> GO banner -> racing cluster -> checkpoint edge flash -> results card.
// ----------------------------------------------------------------------------
// 函数：AutoDemoHud（AutoMode=19）—— P15 HUD 重做巡游（详见文件头）：倒计时→GO 横幅→比赛 HUD→检查点闪光→强制完赛进结算→HUD05 截图→退出。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoHud(float Dt)
{
	if (AutoStage == 0)
	{
		StartEvent(0);
		AutoStage = 1; AutoPhase = 0; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	// ── 等待加载流程结束且玩家存在（P5 延迟加载时开始赛事会先经过 Loading）──
	if (Flow == EFuelFlow::Loading || !Player) return;
	AutoStageTime += Dt;
	if (AutoPhase == 0)
	{
		// ── 阶段 0：倒计时开始 0.75s 截 HUD01_Countdown ──
		if (Flow == EFuelFlow::Countdown && AutoStageTime >= 0.75f) { TakeShot(TEXT("HUD01_Countdown")); AutoPhase = 1; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 1)
	{
		// ── 阶段 1：GO 横幅已显现约 0.18s 后截 HUD02_GoBanner ──
		if (Flow == EFuelFlow::Racing && BannerTime > 0.f && BannerTime <= BannerDuration - 0.18f) { TakeShot(TEXT("HUD02_GoBanner")); AutoPhase = 2; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 2)
	{
		// ── 阶段 2：比赛进行 4.5s 截 HUD03_Racing，随后强制置检查点闪光 0.95 以演示边缘闪光 ──
		if (AutoStageTime >= 4.5f) { TakeShot(TEXT("HUD03_Racing")); Player->CheckpointFlash = 0.95f; AutoPhase = 3; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 3)
	{
		// ── 阶段 3：闪光最强时（0.14s）截 HUD04_CheckpointFlash，随后暂停进入 P59 暂停页截图阶段 ──
		if (AutoStageTime >= 0.14f) { TakeShot(TEXT("HUD04_CheckpointFlash")); TogglePause(); AutoPhase = 31; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 31)
	{
		// ── 阶段 3b（P59）：暂停页出现 0.5s 后截 HUD04b_Pause（截图请求在帧末抓取，故下一阶段再恢复，避免同帧切回 Racing）──
		if (AutoStageTime >= 0.5f) { TakeShot(TEXT("HUD04b_Pause")); AutoPhase = 32; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 32)
	{
		// ── 阶段 3c（P59）：等暂停页截图落盘后恢复比赛，继续结算流程 ──
		if (AutoStageTime >= 0.4f) { TogglePause(); AutoPhase = 4; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 4)
	{
		// ── 阶段 4：0.8s 后直接调用 FinishRaceForPlayer 进入结算页 ──
		if (AutoStageTime >= 0.8f) { FinishRaceForPlayer(); AutoPhase = 5; AutoStageTime = 0.f; }
	}
	else if (AutoPhase == 5)
	{
		// ── 阶段 5：结算页出现 1.1s 后截 HUD05_Results ──
		if (AutoStageTime >= 1.1f) { TakeShot(TEXT("HUD05_Results")); AutoPhase = 6; AutoStageTime = 0.f; }
	}
	// ── 阶段 6：0.5 秒后退出巡游 ──
	else if (AutoStageTime >= 0.5f) { ExitAutoDemo(); }
	return;
}

// ----------------------------------------------------------------------------
// 函数：AutoDemoExitTour（AutoMode=34 exit / exittour）—— P71-2 退出赛事销毁场景 + 再次进入重建 QA 巡游。
// 走真实交互路径（MenuInput / TogglePause / ExitEventToMenu / FinishRaceForPlayer / BeginLoading），不用直接构造世界：
//   S0  启动校验：无世界（标题纯 2D）；
//   S1  菜单逐级进赛事：Root→Locations→Events→EventEnv→START，触发 Loading；
//   S2  等待第一次构建完成（倒计时武装）；
//   S3  开赛行驶 2.5s → 暂停；
//   S4  暂停页选“放弃回赛事页”（PauseIndex=3）→ 校验 World/Player/AI/Sandbox 已销毁，截 EXIT_01_EventsNoWorld；
//   S5  再次进入同一赛事（Events→EventEnv→START）触发重建；
//   S6  等待第二次重建完成；
//   S7  重建后行驶 2.5s，截 EXIT_02_ReenterDrive；
//   S8  结算路径：FinishRaceForPlayer 进结算 → 确认返回 → 校验销毁，截 EXIT_03_ResultsBack；
//   S9  Events→Locations→Root，RootIndex=1 进自由驾驶加载；
//   S10 等待 FreeRide 就绪；
//   S11 自由驾驶 1.5s → 走与 ESC 完全相同的 ExitEventToMenu(Root) → 校验销毁，截 EXIT_04_FreeRideBack；
//   S12 退出进程。
// 每个等待阶段带 40s 超时安全阀，超时记录日志后退出，避免加载/门控异常时挂死。
// ----------------------------------------------------------------------------
void AFuelGameMode::AutoDemoExitTour(float Dt)
{
	// ── 超时安全阀：非收尾阶段等待超过 40s 直接退出（避免加载/门控异常时挂死）──
	if (AutoStage > 0 && AutoStage < 12 && AutoStageTime > 40.f)
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-EXITQA] ExitTour timeout at stage=%d flow=%d world=%d player=%d"), AutoStage, (int32)Flow, World ? 1 : 0, Player ? 1 : 0);
		ExitAutoDemo();
		return;
	}

	switch (AutoStage)
	{
	case 0:
	{
		UE_LOG(LogTemp, Display, TEXT("[FR-EXITQA] ExitTour start: world=%d player=%d ai=%d flow=%d"), World ? 1 : 0, Player ? 1 : 0, AIVehicles.Num(), (int32)Flow);
		AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0; AutoPhase = 0;
		Page = EFuelPage::Root; RootIndex = 0; EventIndex = 0;
		return;
	}
	case 1: // Root→Locations→Events→EventEnv→START 触发 Loading
	{
		AutoStageTime += Dt;
		switch (AutoShotIdx)
		{
		case 0: if (AutoStageTime >= 1.2f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break;
		case 1: if (AutoStageTime >= 2.2f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break;
		case 2: if (AutoStageTime >= 3.2f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break;
		case 3: if (AutoStageTime >= 4.2f) { EnvRow = EnvRowCount() - 1; MenuInput(0, 0, true, false); AutoShotIdx++; } break; // P78: START is the last row (index 9)
		}
		if (Flow == EFuelFlow::Loading) { AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0; }
		return;
	}
	case 2: // 等待第一次构建完成（倒计时武装）
	{
		if (Flow == EFuelFlow::Countdown && IsCountdownArmed()) { AutoStage = 3; AutoStageTime = 0.f; AutoPhase = 0; }
		return;
	}
	case 3: // 开赛行驶 2.5s → 暂停
	{
		if (Flow != EFuelFlow::Racing) return;
		if (AutoPhase == 0) { if (Player) Player->SetAutoPilot(true); AutoPhase = 1; }
		AutoStageTime += Dt;
		if (AutoStageTime >= 2.5f) { TogglePause(); AutoStage = 4; AutoStageTime = 0.f; AutoShotIdx = 0; }
		return;
	}
	case 4: // 暂停页放弃 → 销毁场景并校验
	{
		if (Flow != EFuelFlow::Paused) return;
		PauseIndex = 3;
		MenuInput(0, 0, true, false); // 走暂停页“放弃回赛事页”真实出口 → ExitEventToMenu(Events)
		UE_LOG(LogTemp, Display, TEXT("[FR-EXITQA] after abandon: world=%d player=%d ai=%d sandbox=%d flow=%d page=%d"),
			World ? 1 : 0, Player ? 1 : 0, AIVehicles.Num(), SandboxActor ? 1 : 0, (int32)Flow, (int32)Page);
		TakeShot(TEXT("EXIT_01_EventsNoWorld"));
		AutoStage = 5; AutoStageTime = 0.f; AutoShotIdx = 0;
		return;
	}
	case 5: // 再次进入同一赛事
	{
		AutoStageTime += Dt;
		switch (AutoShotIdx)
		{
		case 0: if (AutoStageTime >= 1.2f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break; // Events→EventEnv
		case 1: if (AutoStageTime >= 2.2f) { EnvRow = EnvRowCount() - 1; MenuInput(0, 0, true, false); AutoShotIdx++; } break; // P78: START is the last row (index 9)
		}
		if (Flow == EFuelFlow::Loading) { AutoStage = 6; AutoStageTime = 0.f; AutoShotIdx = 0; }
		return;
	}
	case 6: // 等待第二次重建完成
	{
		if (Flow == EFuelFlow::Countdown && IsCountdownArmed()) { AutoStage = 7; AutoStageTime = 0.f; AutoPhase = 0; }
		return;
	}
	case 7: // 重建后行驶 2.5s → 截图
	{
		if (Flow != EFuelFlow::Racing) return;
		if (AutoPhase == 0) { if (Player) Player->SetAutoPilot(true); AutoPhase = 1; }
		AutoStageTime += Dt;
		if (AutoStageTime >= 2.5f)
		{
			TakeShot(TEXT("EXIT_02_ReenterDrive"));
			AutoStage = 8; AutoStageTime = 0.f;
		}
		return;
	}
	case 8: // 结算路径：FinishRaceForPlayer → 确认返回销毁
	{
		if (Flow != EFuelFlow::Results)
		{
			FinishRaceForPlayer();
			return;
		}
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.0f)
		{
			MenuInput(0, 0, true, false); // 结算页确认 → ExitEventToMenu(Events)
			UE_LOG(LogTemp, Display, TEXT("[FR-EXITQA] after results: world=%d player=%d ai=%d sandbox=%d flow=%d page=%d"),
				World ? 1 : 0, Player ? 1 : 0, AIVehicles.Num(), SandboxActor ? 1 : 0, (int32)Flow, (int32)Page);
			TakeShot(TEXT("EXIT_03_ResultsBack"));
			AutoStage = 9; AutoStageTime = 0.f; AutoShotIdx = 0;
		}
		return;
	}
	case 9: // Events→Locations→Root，RootIndex=1 进自由驾驶加载
	{
		AutoStageTime += Dt;
		switch (AutoShotIdx)
		{
		case 0: if (AutoStageTime >= 0.8f) { MenuInput(0, 0, false, true); AutoShotIdx++; } break; // Events→Locations
		case 1: if (AutoStageTime >= 1.6f) { MenuInput(0, 0, false, true); AutoShotIdx++; } break; // Locations→Root
		case 2: if (AutoStageTime >= 2.4f) { RootIndex = 1; MenuInput(0, 0, true, false); AutoShotIdx++; } break;
		}
		if (Flow == EFuelFlow::Loading) { AutoStage = 10; AutoStageTime = 0.f; AutoShotIdx = 0; }
		return;
	}
	case 10: // 等待 FreeRide 就绪
	{
		if (Flow == EFuelFlow::FreeRide && World && Player) { AutoStage = 11; AutoStageTime = 0.f; AutoPhase = 0; }
		return;
	}
	case 11: // 自由驾驶 1.5s → 走与 ESC 完全相同的出口销毁
	{
		if (Flow != EFuelFlow::FreeRide) return;
		if (AutoPhase == 0) { if (Player) Player->SetAutoPilot(true); AutoPhase = 1; }
		AutoStageTime += Dt;
		if (AutoStageTime >= 1.5f)
		{
			ExitEventToMenu(EFuelPage::Root); // 与 FreeRide ESC/Start 完全相同的出口函数
			UE_LOG(LogTemp, Display, TEXT("[FR-EXITQA] after free-ride ESC: world=%d player=%d ai=%d sandbox=%d flow=%d page=%d"),
				World ? 1 : 0, Player ? 1 : 0, AIVehicles.Num(), SandboxActor ? 1 : 0, (int32)Flow, (int32)Page);
			TakeShot(TEXT("EXIT_04_FreeRideBack"));
			AutoStage = 12; AutoStageTime = 0.f;
		}
		return;
	}
	default:
		ExitAutoDemo();
		return;
	}
}
