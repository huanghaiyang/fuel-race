// ============================================================================
// 文件：FuelGameModeRace.cpp
// 所属模块：GameMode（赛事/自由驾驶/暂停等运行时逻辑：开赛初始化、检查点与圈数判定、完赛结算、车辆碰撞、自由驾驶拾取、主 Tick）
// 文件职责：
//   - StartEvent：开始一场赛事。夹取并激活赛事（FFuelTracks::SetActiveEvent 决定路线/采样/地形层），切 Countdown 流程（倒计时 3.9s），
//     重置 P7 门控与倒计时武装标志（自动巡游直接武装，交互流程需等门控），清各类计时与结果数组；应用环境：BuildEventEnv 得到自定义或
//     赛事签名时间/天气（-StartHour、-StartWeather 命令行 QA 覆盖优先），推送云量偏差/风力倍率/龙卷风模式/时间流速并设置时间与天气；
//     显示路线、隐藏缓存、重置可撞物；按排位（AI1=0、AI2=1、玩家=2、AI3=3：两列×两排）把玩家与 AI 放到发车格（玩家配置车辆、升级、
//     P16 调校滑杆/零件套件、玩家偏好 FOV/转向灵敏度/驾驶辅助；AI 按难度倍率缩放技巧）；初始化分段成绩、检查点计数、目标检查点，
//     最后设置检查点标记与发车信号弹，占有玩家并设视角。
//   - StartFreeRide：进入自由驾驶：切 FreeRide 流程，隐藏冻结 AI 车，隐藏路线、晴天、显示燃料缓存并同步已收集位图，清检查点/可撞物；
//     从存档同步选车/涂装/升级/调校/套件/玩家偏好，把玩家放到 PRIME RIDGE 枢纽锚点 (0,-2600) 朝向 (140,-110)，解锁控制并弹开场横幅。
//   - CycleFreeRideWeather：在晴/沙暴/雷暴/暴雪间循环切换自由驾驶天气并弹对应横幅与音效。
//   - BuildStandings：把玩家与 AI 汇总排序（完赛优先按完赛时间，否则按 RaceProgress 降序）；GetPlayerPlace 取玩家名次（1 起始）。
//   - GetNearestCacheInfo：在未收集缓存中按水平距离找最近一个并返回位置和距离(米)。
//   - CheckRacerCheckpoint：检查点判定（对玩家与 AI 均调用）：到当前目标控制点水平距离进入半径（开放赛段=门半径且至少 34m，闭环=起点 33m/
//     其余 36m）即通过：+18 氮气、检查点计数与闪光；P1 开放拉力（门控制 >=2）为玩家记录每赛段分段时间并与存档 StageBests 比较刷新个人最佳；
//     开放赛段：RaceSeq++，到达最后一道门即完赛（玩家/ AI 各自结算），否则玩家弹“CHECKPOINT x/y // SPLIT 时间 (±差值)”横幅、音效、
//     粒子；闭环：回到起点(0)记一圈，达到圈数即完赛否则刷新最佳圈并弹 LAP 横幅，其他门 RaceSeq++ 弹检查点横幅；随后设置下一目标控制点、
//     更新世界检查点标记与信号弹。
//   - FinishRacer：AI 完赛：标记完赛、记录用时、锁控制。
//   - FinishRaceForPlayer：玩家完赛：记录用时锁控制；未完成 AI 按进度比例外推预计完赛时间（不再出现 ON TRACK）；清检查点/信号弹；
//     P1/P2 本地前 5 成绩榜 TopTimes 排序并记录本次名次；对比历史最佳更新 BestTimes 与 bLastNewBest；按金/银/铜标准时计算奖牌与奖金
//     （金牌 100%、银牌 65%、铜牌 40% 金币、无牌 20%），更新最佳奖牌、累加积分；生成最终排名列表（名字/时间/是否完赛/车型/是否玩家）；
//     记录名次、保存、切 Results 流程与页面、玩家进入展厅展示模式、播放完赛音效与日志。
//   - UpdateRace：比赛每帧更新：累加 RaceTime、衰减 GO 闪光与检查点闪光；对每位车手按到下一控制点距离计算进度 RaceProgress（开放=赛段+比例，
//     闭环=圈×控制点+序号+比例）并调用 CheckRacerCheckpoint（玩家完赛立即返回）；P1 车车接触：2D 胶囊（最小中心距 2.5m）每帧 50/50 分离
//     并施加动量冲量（静止重叠则轻推分开），有冷却地产生火花粒子与玩家车损；最后维护玩家逆行计时 WrongWayTime。
//   - UpdateFreeRide：自由驾驶每帧：P1 90 秒冲刺倒计时结束结算收集数并刷新 FreeRideSprintBest；同步已收集位图；玩家进入缓存 25m 内即收集：
//     置位、世界收集特效、积分 +250、保存、粒子、音效与横幅（全部 12 个时提示完成）。
//   - Tick：GameMode 主循环：HudBlink 与横幅/GO 计时推进；Loading 时驱动 TickLoading（自动巡游同步 TickAutoDemo）并提前返回；
//     Countdown 时：未武装则用 TickEntryGate(warmup) 等门控通过后才武装并重置倒计时（P7：资源排空且起跑网格渲染稳定后才开始 3-2-1），
//     武装后递减时间并在整数秒播放蜂鸣，到 0 转 Racing、解锁所有车控制、弹 GO 横幅、播完赛音与闪光；
//     Racing 时调用 UpdateRace（照片巡游类 AutoMode 4/14/17/18 跳过以免传送触发完赛）；FreeRide 调用 UpdateFreeRide；
//     世界天气相较上次播报变化时（非自动巡游且在自由/赛车流程）弹“锋面到达”横幅；最后自动巡游时驱动 TickAutoDemo。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelAudio.h"
#include "FuelVoice.h"
#include "FuelPaceVoice.h"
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

// ----------------------------------------------------------------------------
// 函数：StartEvent —— 开始一场赛事（详见文件头）：需要世界与玩家已存在；清空比赛/结算状态并布置环境、发车格、玩家与 AI 车辆。
// ----------------------------------------------------------------------------
void AFuelGameMode::StartEvent(int32 EventIdx)
{
	if (!World || !Player) return;
	const int32 Count = FFuelEvents::Count();
	SelectedEvent = FMath::Clamp(EventIdx, 0, Count - 1);
	// ── 激活当前赛事：路线、赛段采样器、地形层查询都跟随 SelectedEvent ──
	FFuelTracks::SetActiveEvent(SelectedEvent); // routes / stage samplers / terrain layer lookups follow the selected event
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	Page = EFuelPage::Events;
	Flow = EFuelFlow::Countdown;
	CountdownTime = 3.0f;
	CountdownInt = 3;
	LastCountdownBeep = 0;
	// P68-2：开赛清空语音队列/冷却，保证倒计时 3-2-1 的人声播报能立即响起
	// P94：同时清空路书语音节流状态（本场第一个弯/直道从头播报）
	FuelVoice::Reset();
	FuelPaceVoice::Reset();
	// P7: the 3-2-1 countdown may not tick until the entry gate armed it (track view loaded + compiled + streamed +
	// rendered). Automated capture tours that start directly on an eagerly built world skip the warmup; the deferred
	// boot tour (AutoMode 16) goes through it like the real interactive flow.
	ResetEntryGate();
	// ── P7：倒计时 3-2-1 在门控武装前不得计时（起跑视角加载完、编译清零、流送完并渲染稳定）。直接开在立即构建世界上的自动巡游跳过预热；
	//    延迟加载的 boot 巡游(AutoMode 16)与真实交互流程一样走门控 ──
	bCountdownArmed = (bAutoDemo && AutoMode != 16);
	RaceTime = 0.f;
	GoFlash = 0.f;
	WrongWayTime = 0.f;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	LastResultTime = 0.f;
	LastResultMedal = 0;
	LastResultReward = 0.f;
	bLastNewBest = false;
	ResultNames.Reset();
	ResultTimes.Reset();
	ResultFinished.Reset();
	ResultVehicles.Reset();
	ResultIsPlayer.Reset();

	// Weather, route visuals, caches. Sinai events start at their signature 24h hour; the clock keeps running during the race.
	// P16: the Event Setup screen can override time / weather / cloud coverage / wind / tornado (Save->bEnvCustom).
	{
		// ── 环境设置：BuildEventEnv 得到最终环境（P16 赛前设置自定义覆盖或赛事签名）；命令行 -StartHour / -StartWeather 仅用于 QA 截图覆盖 ──
		const FFuelEventEnv Env = BuildEventEnv();
		float StartHour = World->GetTimeOfDayHours();
		// P14 QA: an explicit -StartHour=<h> on the command line wins over the event's signature hour (night QA shots).
		float CliHour = 0.f;
		const bool bCliHour = FParse::Value(FCommandLine::Get(), TEXT("StartHour="), CliHour);
		if (!bCliHour)
		{
			if (Env.bCustom) StartHour = Env.Hour;
			else StartHour = GetEventDefaultHour(SelectedEvent);
		}
		EFuelWeather EvWeather = Env.bCustom ? Env.Weather : Def.Weather;
		// P18 QA: -StartWeather=<0 Clear | 1 Sandstorm | 2 Thunder | 3 Blizzard> overrides the event weather for photos.
		int32 CliWeather = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("StartWeather="), CliWeather))
		{
			EvWeather = static_cast<EFuelWeather>(FMath::Clamp(CliWeather, 0, 3));
		}
		// ── 推送环境覆盖到世界：云量偏差、风力倍率、龙卷风模式、P28 时间流速，并设置起始时间与天气（不立即强制过渡）──
		World->SetEnvOverride(Env.CloudBias, Env.WindScale, Env.Tornado);
		World->SetEnvTimeScale(Env.bCustom ? Env.TimeScale : 1.f); // P28: Event Setup time-lapse speed
		World->SetTimeOfDayHours(bCliHour ? CliHour : StartHour);
		World->SetWeather(EvWeather, false);
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Event env: custom=%d hour=%.2f weather=%d cloudBias=%.2f wind=%.2f tornado=%d"),
			Env.bCustom ? 1 : 0, bCliHour ? CliHour : StartHour, static_cast<int32>(EvWeather), Env.CloudBias, Env.WindScale, Env.Tornado);
	}
	World->ShowRoute(SelectedEvent);
	World->SetCachesVisible(false);
	World->ResetKnockables();

	// ── P78：两队（2 列）错落发车格；玩家按可选发车位（随机或 P1..PN）落位，AI 依次占其余槽位；D0 供 PlaceOnGround 朝向使用 ──
	const FVector D0 = FFuelTracks::ControlDir(SelectedEvent, 0);
	const int32 TotalDrivers = FMath::Clamp(GetDriversTotal(), FuelConst::MinDrivers, FuelConst::MaxDrivers);
	const int32 PlayerSlot = FMath::Clamp(ResolvePlayerGridSlot(TotalDrivers), 0, TotalDrivers - 1);
	auto GridPos = [&](int32 Slot) -> FVector
	{
		return GetGridSlotTransform(Slot, SelectedEvent).GetLocation();
	};

	// Player
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetShowroomMode(false);
	// ── P84-12：离开车库进入赛事：隐藏车房并恢复地图世界显示/Tick，清除室内地面覆盖 ──
	UpdateGarageSceneActivity(false);
	Player->SetShowroomGroundZ(-1e9f);
	// ── 玩家车准备：取消隐藏与展厅模式、自动巡游时启用自动驾驶、配置车辆（ GarageVehicle/GarageColor），应用存档升级、P16 调校滑杆、
	//    空气动力套件与玩家驾驶偏好（FOV/转向灵敏度/驾驶辅助）；重置比赛计数并放到发车格，锁定控制 ──
	Player->SetAutoPilot(bAutoDemo);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent, Save ? Save->SelectedFinish : 0);
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Player->SetUpgrades(Save->Upgrades[GarageVehicle * 3 + 0], Save->Upgrades[GarageVehicle * 3 + 1], Save->Upgrades[GarageVehicle * 3 + 2]);
		// P16: garage tuning sliders + equipped part packs follow the player's car onto the stage.
		Player->SetTuning(GetTuningFor(GarageVehicle));
		Player->SetPartsConfig(GetPartOption(GarageVehicle, FuelParts::AeroKit));
		Player->SetPlayerTuning(Save->FOV, Save->SteerSensitivity, Save->DriveAssist != 0);
	}
	LastStageSplits.Init(-1.f, FuelConst::SinaiStageCount);
	LastStageDeltas.Init(0.f, FuelConst::SinaiStageCount);
	LastResultNewBests = 0;
	LastResultLocalRank = 0;
	StageStartRaceTime = 0.f;
	CarContactCooldown = 0.f;
	bSprintActive = false;
	const FVector PStart = GridPos(PlayerSlot);
	Player->PlaceOnGround(PStart.X, PStart.Y, D0, true);
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->LastLapStart = 0.f; Player->BestLap = -1.f; Player->CheckpointFlash = 0.f;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(GetNextControlForSeq(0));
	Player->SetControlsEnabled(false);

	// AI opponents
	// ── P78：按分配计划（BuildAIDriverPlan）逐车配置；依次占用除玩家发车位外的其余槽位，技巧值按难度倍率缩放；重置比赛状态并设首目标控制点，全部锁定控制 ──
	const float DiffSkill = GetDifficultyScale();
	int32 NextGridSlot = 0;
	for (int32 i = 0; i < AIVehicles.Num() && i < AIDriverPlan.Num(); ++i)
	{
		AFuelVehicle* AI = AIVehicles[i];
		if (!AI) continue;
		const FAIDriverPlan& Plan = AIDriverPlan[i];
		AI->SetActorHiddenInGame(false);
		AI->SetActorTickEnabled(true);
		AI->SetShowroomMode(false);
		AI->SetAutoPilot(false);
		AI->SetAIControlled(true);
		AI->SetFrozen(false);
		AI->ConfigureVehicle(Plan.Vehicle, Plan.Color, true, Plan.Name, Plan.Skill * DiffSkill, SelectedEvent, Plan.Finish);
		while (NextGridSlot == PlayerSlot) ++NextGridSlot;
		const int32 AISlot = NextGridSlot++;
		const FVector AStart = GridPos(AISlot);
		AI->PlaceOnGround(AStart.X, AStart.Y, D0, true);
		AI->RaceLap = 0; AI->RaceSeq = 0; AI->bRaceFinished = false; AI->FinishTime = -1.f;
		AI->RaceProgress = 0.f; AI->CheckpointCount = 0; AI->Resets = 0;
		AI->LastLapStart = 0.f; AI->BestLap = -1.f; AI->CheckpointFlash = 0.f;
		AI->bWrongWay = false; AI->WrongWayTimer = 0.f; AI->StuckTimer = 0.f; AI->FlipTimer = 0.f;
		AI->SetTargetControl(GetNextControlForSeq(0));
		AI->SetControlsEnabled(false);
		UE_LOG(LogTemp, Display, TEXT("[FR-P78] Grid slot=%d %s (vehicle=%d color=%d finish=%d)"), AISlot, *Plan.Name, Plan.Vehicle, Plan.Color, Plan.Finish);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-P78] Grid ready: layout=2col-stagger total=%d playerSlot=%d (P%d) ai=%d"),
		TotalDrivers, PlayerSlot, PlayerSlot + 1, FMath::Min(AIVehicles.Num(), AIDriverPlan.Num()));

	// First gate marker (P56: 检查点烟雾柱取消，只保留主世界环道的检查点信号柱；拱门由 AFuelSinaiMap::BuildCheckpointGates 摆放)
	const int32 FirstTarget = GetNextControlForSeq(0);
	// ── 第一道门的检查点标记；让玩家控制器占有玩家并设为视角目标 ──
	World->SetCheckpointMarker(SelectedEvent, FirstTarget, true);

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Event %d (%s) starting: laps=%d weather=%s"), SelectedEvent, *Def.Name, Def.Laps, *Def.WeatherName);
}

// ----------------------------------------------------------------------------
// 函数：StartFreeRide —— 进入自由驾驶（详见文件头）：重置流程为 FreeRide、隐藏 AI 车、世界切为隐藏路线/晴天/显示缓存并同步已收集位图、
//   从存档加载选车/涂装/升级/调校/套件/玩家偏好并放到 PRIME RIDGE 枢纽锚点、解锁控制、弹 FREE RIDE 开场横幅（含已收集进度）与音效。
// ----------------------------------------------------------------------------
void AFuelGameMode::StartFreeRide()
{
	if (!World || !Player) return;
	SelectedEvent = 0;
	FFuelTracks::SetActiveEvent(0);
	Flow = EFuelFlow::FreeRide;
	Page = EFuelPage::Events;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	GoFlash = 0.f;
	FreeRideCaches = CountSetBits(Save ? Save->CollectedMask : 0);
	FreeRideWeatherIdx = 0;

	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->SetControlsEnabled(false);
		AI->SetFrozen(true);
		AI->SetActorHiddenInGame(true);
		AI->SetActorTickEnabled(false);
	}

	World->ShowRoute(-1);
	World->SetWeather(EFuelWeather::Clear, true);
	World->SetCachesVisible(true);
	World->SetCacheCollectedMask(Save ? Save->CollectedMask : 0);
	World->SetCheckpointMarker(0, 0, false);
	World->ResetKnockables();

	GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : 0;
	GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : 0;
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetAutoPilot(false);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->SetShowroomMode(false);
	// ── P84-12：离开车库进入自由驾驶：隐藏车房并恢复地图世界显示/Tick，清除室内地面覆盖 ──
	UpdateGarageSceneActivity(false);
	Player->SetShowroomGroundZ(-1e9f);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, 0, Save ? Save->SelectedFinish : 0);
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Player->SetUpgrades(Save->Upgrades[GarageVehicle * 3 + 0], Save->Upgrades[GarageVehicle * 3 + 1], Save->Upgrades[GarageVehicle * 3 + 2]);
		// P16: garage tuning sliders + equipped part packs follow the player's car onto the stage.
		Player->SetTuning(GetTuningFor(GarageVehicle));
		Player->SetPartsConfig(GetPartOption(GarageVehicle, FuelParts::AeroKit));
		Player->SetPlayerTuning(Save->FOV, Save->SteerSensitivity, Save->DriveAssist != 0);
	}
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(0);
	// P68-2：进入自由驾驶清空语音队列/冷却
	// P94：同时清空路书语音节流状态
	FuelVoice::Reset();
	FuelPaceVoice::Reset();

	// Prime Ridge hub anchor (Event 0 is the Sinai rally map, far east of the Ridge).
	// ── PRIME RIDGE 枢纽锚点（赛事 0 是西奈拉力地图，在 Ridge 很远的东侧）；朝向 (140,-110)，PlaceOnGround 贴地放置 ──
	const FVector H0(0.f, -2600.f, 0.f);
	const FVector D0 = FVector(140.f, -110.f, 0.f).GetSafeNormal();
	Player->PlaceOnGround(H0.X, H0.Y, D0, true);
	Player->SetControlsEnabled(true);

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
	ShowBanner(FFuelLoc::T(TEXT("FREE RIDE")), FFuelLoc::Tf(TEXT("EXPLORE PRIME RIDGE  //  SECURE FUEL CACHES  //  %d / 12"), FreeRideCaches), 3.4f, FLinearColor(0.15f, 0.85f, 1.f));
	PlayUISound(TEXT("SFX_Checkpoint"), 0.8f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Free ride started. Caches already collected: %d"), FreeRideCaches);
}

// 函数：CycleFreeRideWeather —— 自由驾驶手动切换天气：按 晴→沙暴→雷暴→暴雪 循环，设置世界天气并弹对应标题/描述/颜色横幅与音效 ──
void AFuelGameMode::CycleFreeRideWeather()
{
	if (!World) return;
	const int32 Next = (FreeRideWeatherIdx + 1) % 4;
	FreeRideWeatherIdx = Next;
	static const EFuelWeather W[4] = { EFuelWeather::Clear, EFuelWeather::Sandstorm, EFuelWeather::Thunder, EFuelWeather::Blizzard };
	static const TCHAR* Desc[4] = { TEXT("GOLDEN HOUR ABOVE PRIME RIDGE"), TEXT("SANDSTORM WARNING  //  GRIP -7%"), TEXT("SUPERCELL OVERHEAD  //  VISIBILITY LOW"), TEXT("BLIZZARD  //  GRIP -22%") };
	const FLinearColor Cols[4] = { FLinearColor(1.f, 0.42f, 0.08f), FLinearColor(1.f, 0.62f, 0.2f), FLinearColor(0.45f, 0.55f, 1.f), FLinearColor(0.7f, 0.92f, 1.f) };
	World->SetWeather(W[Next], false);
	ShowBanner(FFuelText::WeatherName(W[Next]), FFuelLoc::T(Desc[Next]), 2.4f, Cols[Next]);
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	// ── P68-2 天气切换语音播报（沙暴 / 雷雨 / 暴雪 警报；晴天不播）──
	if (W[Next] == EFuelWeather::Sandstorm) FuelVoice::Announce(GetWorld(), TEXT("VO_Sandstorm"), 0.95f, FuelVoice::PrioHigh);
	else if (W[Next] == EFuelWeather::Thunder) FuelVoice::Announce(GetWorld(), TEXT("VO_Storm"), 0.95f, FuelVoice::PrioHigh);
	else if (W[Next] == EFuelWeather::Blizzard) FuelVoice::Announce(GetWorld(), TEXT("VO_Blizzard"), 0.95f, FuelVoice::PrioHigh);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Free ride weather -> %s"), *FFuelText::WeatherName(W[Next]));
}

// ----------------------------------------------------------------------------
// 函数：BuildStandings —— 生成实时排名列表：玩家在前、AI 依次加入，按“已完赛优先（按完赛时间升序），否则按赛程进度 RaceProgress 降序”排序；
//   GetPlayerPlace 在列表中找玩家下标并返回 1 起始名次（找不到返回 1）。
// ----------------------------------------------------------------------------
void AFuelGameMode::BuildStandings(TArray<AFuelVehicle*>& Out) const
{
	Out.Reset();
	Out.Reserve(AIVehicles.Num() + 1);
	if (Player) Out.Add(Player);
	for (AFuelVehicle* AI : AIVehicles) { if (AI) Out.Add(AI); }
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const bool bOpenTie = Def.bOpen && Def.GateControls.Num() > 0;
	auto TargetOf = [this, &Def, bOpenTie](const AFuelVehicle& V) -> FVector
	{
		if (bOpenTie)
		{
			const int32 Gate = Def.GateControls[FMath::Clamp(V.RaceSeq, 0, Def.GateControls.Num() - 1)];
			return FFuelTracks::GateAnchorPosCm(SelectedEvent, Gate);
		}
		return FFuelTracks::ControlPosCm(SelectedEvent, GetNextControlForSeq(V.RaceSeq));
	};
	Out.Sort([this, &TargetOf](const AFuelVehicle& A, const AFuelVehicle& B)
	{
		if (A.bRaceFinished != B.bRaceFinished) return A.bRaceFinished;
		if (A.bRaceFinished && B.bRaceFinished) return A.FinishTime < B.FinishTime;
		if (FMath::Abs(A.RaceProgress - B.RaceProgress) > 1e-4f) return A.RaceProgress > B.RaceProgress;
		// ── P79：并列时按各自“下一目标”的距离打破，不再错误地统一拿起点目标比较 ──
		const FVector TA = TargetOf(A);
		const FVector TB = TargetOf(B);
		const float DA = FVector::DistSquared2D(A.GetActorLocation(), TA);
		const float DB = FVector::DistSquared2D(B.GetActorLocation(), TB);
		if (FMath::Abs(DA - DB) > 1.f) return DA < DB;
		return A.GetActorLocation().X + A.GetActorLocation().Y < B.GetActorLocation().X + B.GetActorLocation().Y;
	});
}

int32 AFuelGameMode::GetPlayerPlace() const
{
	StandingsScratch.Reset();
	BuildStandings(StandingsScratch);
	for (int32 i = 0; i < StandingsScratch.Num(); ++i)
	{
		if (StandingsScratch[i] == Player) return i + 1;
	}
	return 1;
}

// 函数：GetNearestCacheInfo —— 在未收集（CollectedMask 位为 0）的缓存中找距玩家水平距离最近的一个，输出位置与距离(米)；无则返回 false ──
bool AFuelGameMode::GetNearestCacheInfo(FVector& OutPos, float& OutDistM) const
{
	bool bFound = false;
	float BestD2 = 1e12f;
	if (World && Player)
	{
		const FVector PP = Player->GetActorLocation();
		const TArray<FVector>& Caches = World->GetCachePositions();
		const int32 Mask = Save ? Save->CollectedMask : 0;
		for (int32 i = 0; i < Caches.Num(); ++i)
		{
			if (Mask & (1 << i)) continue;
			const FVector D = Caches[i] - PP;
			const float D2 = D.X * D.X + D.Y * D.Y;
			if (D2 < BestD2) { BestD2 = D2; OutPos = Caches[i]; bFound = true; }
		}
	}
	OutDistM = bFound ? FMath::Sqrt(BestD2) * 0.01f : 0.f;
	return bFound;
}

// ----------------------------------------------------------------------------
// 函数：CheckRacerCheckpoint —— 检查点/赛段/圈数判定（对玩家与 AI 通用，详见文件头）：
//   先判距离是否进入半径；通过后统一给 +18 氮气、计数与闪光；随后为玩家在开放拉力中计算赛段 split 与个人最佳；开放赛段 RaceSeq++
//   到最后门则完赛；闭环 Target==0 记圈（达到圈数完赛、否则刷最佳圈），其他门 RaceSeq++；最后更新目标控制点与世界检查点标记。
// ----------------------------------------------------------------------------
void AFuelGameMode::CheckRacerCheckpoint(AFuelVehicle* V)
{
	if (!V || V->bRaceFinished || !World) return;
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const int32 N = Def.ControlMeters.Num();
	if (N < 2) return;
	const int32 Target = GetNextControlForSeq(V->RaceSeq);
	const bool bOpen = Def.bOpen && Def.GateControls.Num() > 0;
	// ── P56：开放赛的门中心取拱门锚点（FFuelTracks::GateAnchor：沿路线挑的平地/坡顶），触发点与拱门位置一致；闭环仍用控制点 ──
	const FVector CP = bOpen ? FFuelTracks::GateAnchorPosCm(SelectedEvent, Target) : FFuelTracks::ControlPosCm(SelectedEvent, Target);
	const FVector PP = V->GetActorLocation();
	const float DX = CP.X - PP.X;
	const float DY = CP.Y - PP.Y;
	// ── 检查点触发半径：开放赛段取门半径且至少 34m；闭环起点 33m、其他门 36m；超出半径直接返回 ──
	const float Radius = bOpen ? FMath::Max(Def.GateRadiusCm, 3400.f) : ((Target == 0) ? 3300.f : 3600.f);
	if (DX * DX + DY * DY > Radius * Radius) return;

	// ── 通过任意检查点：+18 氮气、检查点计数 +1、触发 HUD 闪光；bIsPlayer 区分是否玩家 ──
	V->OnBoostPickup(18.f);
	V->CheckpointCount++;
	V->CheckpointFlash = 1.f;
	const bool bIsPlayer = (V == Player);

	// P1: per-stage split + personal-best tracking on every multi-stage Sinai event (4 / 8 / 10 stages).
		float SplitTime = -1.f, SplitDelta = 0.f;
		// ── P1：多赛段西奈拉力的分段成绩——每个门即一个赛段（SS1..SSn），记录本段耗时、与存档 StageBests 的差值，刷新个人最佳时差值归零 ──
		bool bSinaiRally = (Def.bOpen && Def.GateControls.Num() >= 2 && Save);
		if (bSinaiRally && bIsPlayer && V->RaceSeq >= 1 && V->RaceSeq <= Def.GateControls.Num())
		{
			FFuelGraphics::EnsureValid(Save);
			const int32 StageIdx = V->RaceSeq - 1;
			SplitTime = RaceTime - StageStartRaceTime;
			StageStartRaceTime = RaceTime;
			if (LastStageSplits.Num() != FuelConst::SinaiStageCount) LastStageSplits.Init(-1.f, FuelConst::SinaiStageCount);
			if (LastStageDeltas.Num() != FuelConst::SinaiStageCount) LastStageDeltas.Init(0.f, FuelConst::SinaiStageCount);
			LastStageSplits[StageIdx] = SplitTime;
			const float Best = Save->StageBests.IsValidIndex(StageIdx) ? Save->StageBests[StageIdx] : -1.f;
			SplitDelta = (Best > 0.f) ? (SplitTime - Best) : 0.f;
			LastStageDeltas[StageIdx] = SplitDelta;
			if (Best <= 0.f || SplitTime < Best)
			{
				Save->StageBests[StageIdx] = SplitTime;
				++LastResultNewBests;
				SplitDelta = 0.f;
				LastStageDeltas[StageIdx] = 0.f;
			}
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPLIT SS%d %.2fs delta %+.2fs (best %.2fs)"), StageIdx + 1, SplitTime, SplitDelta, Save->StageBests[StageIdx]);
		}
		// Open point-to-point rally: every gate advances one stage, the final gate is the finish line.
		// ── 开放点对点拉力：RaceSeq++；到达最后一道门即终点（玩家走 FinishRaceForPlayer，AI 走 FinishRacer）；否则玩家弹含 SPLIT 差值的检查点横幅、音效与粒子 ──
		if (bOpen)
		{
			V->RaceSeq++;
			const int32 GateN2 = Def.GateControls.Num();
			if (V->RaceSeq >= GateN2)
			{
				V->RaceSeq = GateN2;
				if (bIsPlayer) FinishRaceForPlayer();
				else FinishRacer(V);
				return;
			}
			if (bIsPlayer)
			{
				FString Sub = FFuelText::StageName(V->RaceSeq);
				if (SplitTime >= 0.f)
				{
					Sub = (SplitDelta <= -0.005f || SplitDelta == 0.f)
						? FFuelLoc::Tf(TEXT("%s  //  SPLIT %s"), *Sub, *FFuelText::FormatTime(SplitTime))
						: FFuelLoc::Tf(TEXT("%s  //  SPLIT %s  (+%.2fs)"), *Sub, *FFuelText::FormatTime(SplitTime), SplitDelta);
				}
				ShowBanner(FFuelLoc::Tf(TEXT("CHECKPOINT %d / %d"), V->RaceSeq, GateN2), Sub, 1.7f, Def.Accent);
				PlayUISound(TEXT("SFX_Checkpoint"), 0.8f);
				// ── P68-2 领航员语音：过半提示 / 最后冲刺 / 普通过点 ──
				if (V->RaceSeq * 2 == GateN2) FuelVoice::Announce(GetWorld(), TEXT("VO_Halfway"), 0.95f, FuelVoice::PrioNormal);
				else if (V->RaceSeq + 1 >= GateN2) FuelVoice::Announce(GetWorld(), TEXT("VO_FinalStretch"), 0.95f, FuelVoice::PrioNormal);
				else FuelVoice::Announce(GetWorld(), TEXT("VO_Checkpoint"), 0.90f, FuelVoice::PrioLow);
				// P56：开放赛检查点不再喷尘土烟（用户“将烟雾去掉”）——过门反馈改由拱门 + 横幅 + 音效承担（闭环赛道的 SpawnBurst 保留）
			}
		const int32 NextCtrl = GetNextControlForSeq(V->RaceSeq);
		V->SetTargetControl(NextCtrl);
		if (bIsPlayer)
		{
			World->SetCheckpointMarker(SelectedEvent, NextCtrl, true);
		}
		return;
	}

	// ── 闭环赛道：回到起点记一圈，达到 Def.Laps 即完赛；否则重置序号、刷新最佳圈并弹 LAP 横幅与音效；非起点门则 RaceSeq++ 并弹检查点提示 ──
	if (Target == 0)
	{
		V->RaceLap++;
		if (V->RaceLap >= Def.Laps)
		{
			V->RaceSeq = 0;
			if (bIsPlayer) FinishRaceForPlayer();
			else FinishRacer(V);
			return;
		}
		V->RaceSeq = 0;
		if (bIsPlayer)
		{
			const float LapTime = RaceTime - V->LastLapStart;
			if (V->BestLap < 0.f || LapTime < V->BestLap) V->BestLap = LapTime;
			V->LastLapStart = RaceTime;
			ShowBanner(FFuelLoc::Tf(TEXT("LAP %d / %d"), V->RaceLap + 1, Def.Laps), FFuelLoc::Tf(TEXT("LAP TIME %s  //  +18 BOOST"), *FFuelText::FormatTime(LapTime)), 1.9f, Def.Accent);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.85f);
			// ── P68-2 闭环语音：进入最后一圈播报“最后一圈”，其余圈提示检查点 ──
			if (V->RaceLap + 1 >= Def.Laps) FuelVoice::Announce(GetWorld(), TEXT("VO_FinalLap"), 0.95f, FuelVoice::PrioNormal);
			else FuelVoice::Announce(GetWorld(), TEXT("VO_Checkpoint"), 0.90f, FuelVoice::PrioLow);
			World->SpawnBurst(CP, 18, 1.4f);
		}
	}
	else
	{
		V->RaceSeq++;
		if (bIsPlayer)
		{
			ShowBanner(FFuelLoc::Tf(TEXT("CHECKPOINT %d / %d"), V->RaceSeq, FMath::Max(1, N - 1)), FFuelLoc::T(TEXT("+18 BOOST  //  KEEP THE PEDAL DOWN")), 1.3f, Def.Accent);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.8f);
			World->SpawnBurst(CP, 12, 1.05f);
		}
	}

	const int32 NextCtrl = GetNextControlForSeq(V->RaceSeq);
	V->SetTargetControl(NextCtrl);
	if (bIsPlayer)
	{
		World->SetCheckpointMarker(SelectedEvent, NextCtrl, true);
	}
}

// 函数：FinishRacer —— AI 完赛：标记 bRaceFinished、记录 FinishTime、锁控制并记录日志 ──
void AFuelGameMode::FinishRacer(AFuelVehicle* V)
{
	if (!V) return;
	V->bRaceFinished = true;
	V->FinishTime = RaceTime;
	V->SetControlsEnabled(false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] AI %s finished in %.2fs"), *V->GetDriverName(), RaceTime);
}

// ----------------------------------------------------------------------------
// 函数：FinishRaceForPlayer —— 玩家完赛结算（详见文件头）：锁所有车控制并外推未完赛 AI 用时 → 清检查点/信号弹 → 记录成绩到 TopTimes
//   前 5 并计算名次 → 更新个人最佳 → 计算金/银/铜奖牌与奖金、写回最佳奖牌、累加积分 → 生成排名结果列表 → 记录名次、保存 →
//   切 Results 流程/页面、玩家进入展厅展示、播完赛音效并输出结果日志。
// ----------------------------------------------------------------------------
void AFuelGameMode::FinishRaceForPlayer()
{
	if (!Player || !World || !Save) return;
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	Player->bRaceFinished = true;
	Player->FinishTime = RaceTime;
	Player->SetControlsEnabled(false);
	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->SetControlsEnabled(false);
		// P1: no more "ON TRACK" rows - unfinished AIs get a projected finish time from their progress ratio.
		if (!AI->bRaceFinished)
		{
			const float Ratio = (Def.bOpen && Def.GateControls.Num() > 0)
				? FMath::Clamp(AI->RaceProgress / (float)Def.GateControls.Num(), 0.08f, 0.99f)
				: (Def.Laps > 0 ? FMath::Clamp(AI->RaceProgress / (float)(Def.Laps * FMath::Max(1, Def.ControlMeters.Num() - 1)), 0.08f, 0.99f) : 0.5f);
			// ── P1：未完赛 AI 不再显示 ON TRACK，按进度比例外推预计完赛时间（开放=已过门数比例，闭环=进度 / 圈数×每圈门数，夹 8%..99%）──
			AI->FinishTime = RaceTime / Ratio;
			AI->bRaceFinished = true;
		}
	}
	World->SetCheckpointMarker(SelectedEvent, 0, false);
	World->SetFlarePositions({});

	LastResultTime = RaceTime;
	// P1/P2: local leaderboard (top 5 finish times per save profile, ascending) + rank of this run.
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		// ── P1/P2：本地成绩榜（每存档保留最快 5 次，升序），记录本次名次 LastResultLocalRank（未进前 5 记 0）──
		Save->TopTimes.Add(RaceTime);
		Save->TopTimes.Sort();
		LastResultLocalRank = Save->TopTimes.Find(RaceTime) + 1;
		if (Save->TopTimes.Num() > 5) Save->TopTimes.SetNum(5);
		if (LastResultLocalRank > 5) LastResultLocalRank = 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] TOP TIMES: %s | this run rank=%d"), *FString::JoinBy(Save->TopTimes, TEXT(", "), [](float T) { return FString::Printf(TEXT("%.2f"), T); }), LastResultLocalRank);
	}
	const float PrevBest = Save->BestTimes.IsValidIndex(SelectedEvent) ? Save->BestTimes[SelectedEvent] : -1.f;
	LastResultPrevBest = PrevBest;
	bLastNewBest = (PrevBest < 0.f) || (RaceTime < PrevBest);
	if (bLastNewBest && Save->BestTimes.IsValidIndex(SelectedEvent)) Save->BestTimes[SelectedEvent] = RaceTime;

	// ── 奖牌与奖金：金牌=全额 RewardGold、银牌 65%、铜牌 40%、无牌 20% 参与奖；刷新最佳奖牌并累加积分 ──
	int32 Medal = 0;
	float Reward = Def.RewardGold * 0.2f;
	if (RaceTime <= Def.ParGold) { Medal = 3; Reward = Def.RewardGold; }
	else if (RaceTime <= Def.ParSilver) { Medal = 2; Reward = Def.RewardGold * 0.65f; }
	else if (RaceTime <= Def.ParBronze) { Medal = 1; Reward = Def.RewardGold * 0.4f; }
	int32 PrevMedal = Save->Medals.IsValidIndex(SelectedEvent) ? Save->Medals[SelectedEvent] : 0;
	if (Medal > PrevMedal && Save->Medals.IsValidIndex(SelectedEvent)) Save->Medals[SelectedEvent] = Medal;
	LastResultMedal = Medal;
	LastResultReward = FMath::RoundToFloat(Reward);
	Save->Credits += FMath::RoundToInt(LastResultReward);

	TArray<AFuelVehicle*> Sorted;
	BuildStandings(Sorted);
	ResultNames.Reset(); ResultTimes.Reset(); ResultFinished.Reset(); ResultVehicles.Reset(); ResultIsPlayer.Reset();
	for (AFuelVehicle* V : Sorted)
	{
		if (!V) continue;
		ResultNames.Add(V->GetDriverName());
		ResultTimes.Add(V->bRaceFinished ? V->FinishTime : -1.f);
		ResultFinished.Add(V->bRaceFinished);
		ResultVehicles.Add(V->GetVehicleType());
		ResultIsPlayer.Add(V == Player ? 1 : 0);
	}
	LastResultPlace = GetPlayerPlace();
	SaveProfile();

	// ── 切到结算流程/页面，清 GO 闪光、横幅与蜂鸣状态，玩家车进入展厅展示模式，播放完赛音效 ──
	Flow = EFuelFlow::Results;
	Page = EFuelPage::Results;
	GoFlash = 0.f;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	LastCountdownBeep = 0;
	if (Player)
	{
		Player->SetShowroomMode(true, false);
	}
	PlayUISound(TEXT("SFX_Finish"), 0.95f);
	// P62：完赛叠加反馈——新纪录叠播 NewBest 提示音，否则有奖牌时叠播 Reward 奖励音
	if (bLastNewBest) PlayUISound(TEXT("SFX_NewBest"), 0.55f);
	else if (LastResultMedal > 0) PlayUISound(TEXT("SFX_Reward"), 0.5f);
	// ── P68-2 完赛语音：先播“完赛”，刷新纪录时接播“新的最佳成绩”（高优先级排队）──
	FuelVoice::Announce(GetWorld(), TEXT("VO_Finish"), 1.0f, FuelVoice::PrioHigh);
	if (bLastNewBest) FuelVoice::Announce(GetWorld(), TEXT("VO_NewRecord"), 0.95f, FuelVoice::PrioNormal);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RESULT event=%d time=%.2f place=%d medal=%d reward=%.0f newBest=%d"), SelectedEvent, LastResultTime, LastResultPlace, LastResultMedal, LastResultReward, bLastNewBest ? 1 : 0);
}

// ----------------------------------------------------------------------------
// 函数：UpdateRace —— 比赛每帧更新（详见文件头）：计时与闪光衰减 → 每位车手计算进度并检查检查点 → 车车碰撞分离与冲量/火花/车损 →
//   维护玩家逆行计时。
// ----------------------------------------------------------------------------
void AFuelGameMode::UpdateRace(float Dt)
{
	if (!Player) return;
	RaceTime += Dt;
	if (GoFlash > 0.f) GoFlash = FMath::Max(0.f, GoFlash - Dt);
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());
	const bool bOpenProg = Def.bOpen && Def.GateControls.Num() > 0;
	const int32 CtrlN = Def.ControlMeters.Num();

	// P79：固定容量栈数组替代每帧 TArray 分配（车手上限 16）
	AFuelVehicle* RacerPtrs[FuelConst::MaxDrivers];
	int32 NumRacers = 0;
	if (Player) RacerPtrs[NumRacers++] = Player;
	for (AFuelVehicle* AI : AIVehicles)
	{
		if (AI && NumRacers < FuelConst::MaxDrivers) RacerPtrs[NumRacers++] = AI;
	}

	// P79 连续赛段进度：把车辆投影到“本赛段控制点折线”上得到 0..1 的连续比例。
	// 旧实现只按到下一门距离 320m 内线性给分，长赛段 (>320m) 大部分时间 Frac=0，同赛段车辆进度完全相同，实时排名退化错乱。
	auto ComputeStageFrac = [&Def, bOpenProg, CtrlN](int32 RaceSeq, const FVector& PP) -> float
	{
		if (CtrlN < 2) return 0.f;
		const FVector2D PM(PP.X * 0.01f, PP.Y * 0.01f);
		int32 PrevCtrl = 0, TargetCtrl = 0;
		if (bOpenProg)
		{
			const int32 LastGate = Def.GateControls.Num() - 1;
			const int32 Gi = FMath::Clamp(RaceSeq, 0, LastGate);
			TargetCtrl = FMath::Clamp(Def.GateControls[Gi], 0, CtrlN - 1);
			PrevCtrl = Gi > 0 ? FMath::Clamp(Def.GateControls[Gi - 1], 0, CtrlN - 1) : 0;
		}
		else
		{
			PrevCtrl = FMath::Clamp(RaceSeq, 0, CtrlN - 1);
			TargetCtrl = (PrevCtrl + 1) % CtrlN;
		}
		if (PrevCtrl == TargetCtrl) return 0.995f;
		float Acc = 0.f, BestAlong = 0.f, BestD2 = TNumericLimits<float>::Max();
		int32 Cur = PrevCtrl;
		for (int32 Step = 0; Step < CtrlN; ++Step)
		{
			int32 Next = 0;
			if (bOpenProg)
			{
				if (Cur >= TargetCtrl) break;
				Next = Cur + 1;
			}
			else
			{
				Next = (Cur + 1) % CtrlN;
			}
			const FVector2D A(Def.ControlMeters[Cur].X, Def.ControlMeters[Cur].Y);
			const FVector2D B(Def.ControlMeters[Next].X, Def.ControlMeters[Next].Y);
			const FVector2D AB = B - A;
			const float Len2 = AB.SizeSquared();
			const float Len = FMath::Sqrt(Len2);
			const float T = Len2 > 1e-4f ? FVector2D::DotProduct(PM - A, AB) / Len2 : 0.f;
			const float Along = Acc + T * Len;
			const float TC = FMath::Clamp(T, 0.f, 1.f);
			const float D2 = FVector2D::DistSquared(PM, A + AB * TC);
			if (D2 < BestD2) { BestD2 = D2; BestAlong = Along; }
			Acc += Len;
			Cur = Next;
			if (Cur == TargetCtrl) break;
		}
		if (Acc <= 1.f) return 0.f;
		// 允许起跑格在控制点 0 后方产生小幅负值（clamp -0.05），保证发车顺序单调且过门不倒退
		return FMath::Clamp(BestAlong / Acc, -0.05f, 0.995f);
	};

	for (int32 RI = 0; RI < NumRacers; ++RI)
	{
		AFuelVehicle* V = RacerPtrs[RI];
		if (!V) continue;
		if (V->CheckpointFlash > 0.f) V->CheckpointFlash = FMath::Max(0.f, V->CheckpointFlash - Dt * 1.8f);
		if (V->bRaceFinished) continue;
		// ── 赛程进度：开放(赛段+连续比例) / 闭环(圈×N+序号+连续比例)（P79 改为控制点折线投影，同时省去每车每帧一次地形高度采样）──
		const FVector PP = V->GetActorLocation();
		const float Frac = ComputeStageFrac(V->RaceSeq, PP);
		V->RaceProgress = Def.bOpen ? ((float)V->RaceSeq + Frac) : ((float)V->RaceLap * N + (float)V->RaceSeq + Frac);
		CheckRacerCheckpoint(V);
		if (Flow != EFuelFlow::Racing) return; // player just finished
	}

	// P1: vehicle-to-vehicle contact. Two 2D capsules (2.35 m) push apart with momentum transfer, sparks, camera
	// shake and a little body damage for the player; AI keep racing normally.
	// ── P1：车与车接触——两两遍历所有车手，用 2D 胶囊（最小中心距 2.5m）做硬分离并交换动量 ──
	CarContactCooldown = FMath::Max(0.f, CarContactCooldown - Dt);
	// P79：先缓存每车底盘位置/朝向/凸包半径，再以 O(1) 包围圆粗筛前置到凸包构造之前（原来每个 pair 都先构造两车凸包再筛）
	FVector RacerPosCm[FuelConst::MaxDrivers];
	FQuat RacerRotQ[FuelConst::MaxDrivers];
	float RacerBoundCm[FuelConst::MaxDrivers];
	for (int32 I = 0; I < NumRacers; ++I)
	{
		AFuelVehicle* V = RacerPtrs[I];
		RacerPosCm[I] = V ? V->GetChassisWorldPosM() * 100.f : FVector::ZeroVector;
		RacerRotQ[I] = V ? V->GetActorQuat() : FQuat::Identity;
		RacerBoundCm[I] = V ? V->GetCollisionHullRadiusCm() : 0.f;
	}
	for (int32 I = 0; I < NumRacers; ++I)
	{
		AFuelVehicle* A = RacerPtrs[I];
		if (!A) continue;
		for (int32 J = I + 1; J < NumRacers; ++J)
		{
			AFuelVehicle* B = RacerPtrs[J];
			if (!B) continue;
			const FVector PA = RacerPosCm[I];
			const FVector PB = RacerPosCm[J];
			const float BoundA = RacerBoundCm[I];
			const float BoundB = RacerBoundCm[J];
			const float DistSq = FVector2D::DistSquared(FVector2D(PA.X, PA.Y), FVector2D(PB.X, PB.Y));
			// P75/P79：两车都有有效凸包时先做包围圆粗筛；仅可能相交的极少数 pair 才构造世界凸包
			bool bHullPair = false;
			FVector Nrm = FVector::ForwardVector;
			float OverlapCm = 0.f;
			FVector2D Contact2((PA.X + PB.X) * 0.5f, (PA.Y + PB.Y) * 0.5f); // 世界 XY（cm）接触点；胶囊回退用两车中心中点
			if (BoundA > 1.f && BoundB > 1.f)
			{
				if (DistSq >= FMath::Square(BoundA + BoundB)) continue;
				FuelCollision2D::FPoly HullA, HullB;
				A->GetCollisionHullWorld2D(PA, RacerRotQ[I], HullA);
				B->GetCollisionHullWorld2D(PB, RacerRotQ[J], HullB);
				if (HullA.Num() >= 3 && HullB.Num() >= 3)
				{
					bHullPair = true;
					FVector2D N2(0.f, 0.f), Hit2(0.f, 0.f);
					if (!FuelCollision2D::ConvexOverlap(HullA, HullB, N2, OverlapCm, Hit2)) continue;
					// N2 为把 A 推离 B 的方向；此处约定 Nrm 指向 A→B（A 沿 -Nrm、B 沿 +Nrm 分离）
					Nrm = FVector(-N2.X, -N2.Y, 0.f);
					Contact2 = Hit2;
				}
			}
			if (!bHullPair)
			{
				FVector D = PB - PA; D.Z = 0.f;
				// 2D 胶囊回退：中心距 < 2.5m 时用法向接触处理（不再无条件硬分离 50%）
				const float Dist0 = D.Size();
				const float MinD = 250.f; // 2.5 m centre distance > 2.3 m chassis capsule diameter
				if (Dist0 >= MinD) continue;
				Nrm = Dist0 > 1.f ? D / Dist0 : FVector(1.f, 0.f, 0.f);
				OverlapCm = MinD - Dist0;
			}
			if (!Nrm.Normalize()) continue;
			const FVector RelV = A->GetVelocityM() - B->GetVelocityM();
			const float Closing = FVector::DotProduct(RelV, Nrm); // >0: A drives into B
			const float RelSpeed = FMath::Abs(Closing);

			// ── P80 车车碰撞物理（修复旧版三个问题）──
			// 旧版：A 传 (-Nrm, -Closing*0.45) 双负相乘把 A 又推向 B；YawKick 固定 ±Closing*0.05 不看接触点，
			// 导致所有碰撞都向同一方向偏；每次接触无论大小都硬分离 50%+0.6m/s 弹开并给 8% 垂直上抛。
			// 新版：真实接触点力臂算角冲量（左右/前后碰撞旋转方向各异）+ 低恢复系数法向冲量 + 库仑切向摩擦 +
			// 低速小穿透只做小比例软纠偏，无弹性弹开、无 Z 上抛。
			const float PenCm = FMath::Min(OverlapCm, 60.f);
			const float Harsh = FMath::Clamp(FMath::Max(FMath::Max(Closing, 0.f) / 8.f, PenCm / 40.f), 0.f, 1.f);
			const float CorrEachCm = PenCm * (0.12f + 0.25f * Harsh); // 每车纠正量：轻擦 ~12% 穿透，重撞 ~37%，同帧多 pair 不抖动
			if (CorrEachCm > 0.01f)
			{
				const FVector Off = Nrm * (CorrEachCm * 0.01f);
				A->ApplyContactSeparate(-Off);
				B->ApplyContactSeparate(Off);
				// 同步本帧缓存位置，后续与第三辆车的 pair 用更新后的位置判定，避免连锁重复推挤
				RacerPosCm[I].X -= Off.X * 100.f; RacerPosCm[I].Y -= Off.Y * 100.f;
				RacerPosCm[J].X += Off.X * 100.f; RacerPosCm[J].Y += Off.Y * 100.f;
			}

			if (Closing > 0.02f)
			{
				const float MassA = FMath::Max(A->GetSpec().Mass, 100.f);
				const float MassB = FMath::Max(B->GetSpec().Mass, 100.f);
				const float InertA = FMath::Max(A->GetSpec().YawInertia, 300.f);
				const float InertB = FMath::Max(B->GetSpec().YawInertia, 300.f);
				// 接触点相对两车质心的力臂（m）；Contact2 为世界 cm
				const FVector2D RA((Contact2.X - PA.X) * 0.01f, (Contact2.Y - PA.Y) * 0.01f);
				const FVector2D RB((Contact2.X - PB.X) * 0.01f, (Contact2.Y - PB.Y) * 0.01f);
				const FVector2D N2D(Nrm.X, Nrm.Y);
				const float RxnA = RA.X * N2D.Y - RA.Y * N2D.X;
				const float RxnB = RB.X * N2D.Y - RB.Y * N2D.X;
				// 法向有效质量（含转动项）：1/(1/mA + 1/mB + (r×n)^2/I_A + (r×n)^2/I_B)
				const float KNormal = 1.f / MassA + 1.f / MassB + (RxnA * RxnA) / InertA + (RxnB * RxnB) / InertB;
				// 恢复系数：小碰撞≈0（完全非弹性，不弹开），仅 >2m/s 才逐渐到 0.16
				const float Restitution = 0.02f + 0.14f * FMath::Clamp((Closing - 2.f) / 10.f, 0.f, 1.f);
				const float Jn = (1.f + Restitution) * Closing / FMath::Max(KNormal, 1e-5f);
				// 速度增量限制（防止 solver 叠加尖峰把车打飞；碰撞不应产生垂直分量）
				const float DvA = FMath::Min(Jn / MassA, 16.f);
				const float DvB = FMath::Min(Jn / MassB, 16.f);
				const float YawA = FMath::Clamp(-Jn * RxnA / InertA, -2.2f, 2.2f);
				const float YawB = FMath::Clamp( Jn * RxnB / InertB, -2.2f, 2.2f);

				// 切向摩擦（库仑上限 μ|Jn|）：并排擦碰时只互相“蹭”并带一点反作用偏航，不把两车弹开
				const FVector VtVec = RelV - Nrm * Closing;
				const float VtMag = VtVec.Size();
				const FVector TDir = VtMag > 0.03f ? VtVec / VtMag : FVector::ZeroVector;
				float DvAt = 0.f, DvBt = 0.f, YawAt = 0.f, YawBt = 0.f;
				if (VtMag > 0.03f)
				{
					const FVector& T = TDir; // A 相对 B 的切向速度方向
					const FVector2D T2D(T.X, T.Y);
					const float RxtA = RA.X * T2D.Y - RA.Y * T2D.X;
					const float RxtB = RB.X * T2D.Y - RB.Y * T2D.X;
					const float KTan = 1.f / MassA + 1.f / MassB + (RxtA * RxtA) / InertA + (RxtB * RxtB) / InertB;
					const float Jt = FMath::Min(0.28f * Jn, VtMag / FMath::Max(KTan, 1e-5f)); // μ=0.28
					DvAt = FMath::Min(Jt / MassA, 6.f);
					DvBt = FMath::Min(Jt / MassB, 6.f);
					// A 受 -T*Jt、B 受 +T*Jt
					YawAt = FMath::Clamp(-Jt * RxtA / InertA, -1.5f, 1.5f);
					YawBt = FMath::Clamp( Jt * RxtB / InertB, -1.5f, 1.5f);
				}
				A->ApplyExternalPush(-Nrm, DvA, YawA);
				B->ApplyExternalPush( Nrm, DvB, YawB);
				if (DvAt > 0.f && !TDir.IsNearlyZero())
				{
					A->ApplyExternalPush(-TDir, DvAt, YawAt);
					B->ApplyExternalPush( TDir, DvBt, YawBt);
				}
			}
		// ── 相对速度 >1.2m/s 且冷却已过（0.35s）：中点产生火花粒子；涉及玩家且 >3m/s 时按速度加车身损伤 ──
		if (CarContactCooldown <= 0.f && RelSpeed > 1.2f)
		{
			CarContactCooldown = 0.35f;
			if (World) World->SpawnBurst(FVector((PA.X + PB.X) * 0.5f, (PA.Y + PB.Y) * 0.5f, (PA.Z + PB.Z) * 0.5f + 55.f), 6, 0.7f);
			if (Player && (A == Player || B == Player) && RelSpeed > 3.f) Player->AddDamage(FMath::Clamp(RelSpeed * 0.006f, 0.01f, 0.12f));
			// P62：车对车碰撞音（仅涉及玩家时；>6m/s 重撞，其余轻撞）
			if (Player && (A == Player || B == Player))
			{
				const TCHAR* Snd = RelSpeed > 6.f ? TEXT("SFX_Collision_Heavy") : TEXT("SFX_Collision_Light");
				FuelAudio::Play2D(GetWorld(), Snd, FMath::Clamp(0.35f + RelSpeed * 0.06f, 0.35f, 0.9f), 1.0f, 0.08f);
			}
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] CAR CONTACT %s vs %s rel=%.1f m/s overlap=%.0fcm (%s)"), *A->GetDriverName(), *B->GetDriverName(), RelSpeed, OverlapCm, bHullPair ? TEXT("hull") : TEXT("capsule"));
		}
		}
	}

	// Track wrong-way timer (used for HUD flash severity)
	if (Player)
	{
		// ── 逆行计时：用于 HUD 警示闪烁强度 ──
		const bool bWasWrongWay = WrongWayTime > 0.35f;
		WrongWayTime = Player->bWrongWay ? WrongWayTime + Dt : 0.f;
		// ── P62 逆行语音警示：逆行持续 0.35s 后每 1.5s 播一次双低音警报，恢复正常立刻清计时 ──
		if (Player->bWrongWay && WrongWayTime > 0.35f)
		{
			// ── P68-2：刚进入逆行状态时播报一次“方向错误，请掉头”（同一段逆行只播一次）──
			if (!bWasWrongWay) FuelVoice::Announce(GetWorld(), TEXT("VO_WrongWay"), 0.95f, FuelVoice::PrioHigh);
			WrongWaySfxTimer -= Dt;
			if (WrongWaySfxTimer <= 0.f)
			{
				WrongWaySfxTimer = 1.5f;
				PlayUISound(TEXT("SFX_WrongWay"), 0.8f);
			}
		}
		else
		{
			WrongWaySfxTimer = 0.f;
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：UpdateFreeRide —— 自由驾驶每帧：P1 90 秒冲刺倒计时与结算（收集数 = 当前已收集位数 - 起始位数，刷新 FreeRideSprintBest）；
//   同步世界缓存已收集位图；检测玩家与每个未收集缓存水平距离 <25m 即收集：置位、CollectCache、计数、+250 积分、保存、粒子、音效与横幅。
// ----------------------------------------------------------------------------
void AFuelGameMode::UpdateFreeRide(float Dt)
{
	if (!World || !Player || !Save) return;
	// P1: 90 s free-ride sprint timer (most caches secured before the clock hits zero).
	// ── P1：90 秒自由冲刺计时：每秒递减，到 0 结算本次收集数、刷新最佳、保存并弹 SPRINT COMPLETE 横幅 ──
	if (bSprintActive)
	{
		SprintTimeLeft -= Dt;
		if (SprintTimeLeft <= 0.f)
		{
			bSprintActive = false;
			SprintTimeLeft = 0.f;
			const int32 Gained = FMath::Max(0, CountSetBits(Save->CollectedMask) - SprintStartCaches);
			const bool bNewBest = Gained > Save->FreeRideSprintBest;
			if (bNewBest) Save->FreeRideSprintBest = Gained;
			SaveProfile();
			ShowBanner(FFuelLoc::T(TEXT("SPRINT COMPLETE")), FFuelLoc::Tf(TEXT("%d CACHES  //  BEST %d%s"), Gained, Save->FreeRideSprintBest, bNewBest ? TEXT("  //  NEW BEST") : TEXT("")), 2.8f, FLinearColor(1.f, 0.45f, 0.08f));
			PlayUISound(TEXT("SFX_Finish"), 0.85f);
			if (bNewBest) PlayUISound(TEXT("SFX_NewBest"), 0.6f);
			// ── P68-2 冲刺结算语音：新纪录播“新的最佳成绩”，否则播“完赛” ──
			FuelVoice::Announce(GetWorld(), bNewBest ? TEXT("VO_NewRecord") : TEXT("VO_Finish"), 0.95f, FuelVoice::PrioHigh);
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPRINT finished: %d caches (best %d)"), Gained, Save->FreeRideSprintBest);
		}
	}
	World->SetCacheCollectedMask(Save->CollectedMask);
	const TArray<FVector>& Caches = World->GetCachePositions();
	const FVector PP = Player->GetActorLocation();
	for (int32 i = 0; i < Caches.Num(); ++i)
	{
		if (Save->CollectedMask & (1 << i)) continue;
		const FVector D = Caches[i] - PP;
		const float D2 = D.X * D.X + D.Y * D.Y;
		// ── 拾取判定：水平距离 <2500cm（25m）即收集该缓存：更新位图/世界视觉、计数、+250 积分、保存、粒子与音效，并弹横幅（全部 12 个时提示完成）──
		if (D2 < 2500.f * 2500.f)
		{
			Save->CollectedMask |= (1 << i);
			World->CollectCache(i);
			FreeRideCaches = CountSetBits(Save->CollectedMask);
			Save->Credits += 250;
			SaveProfile();
			World->SpawnBurst(Caches[i], 22, 1.4f);
			PlayUISound(TEXT("SFX_FuelPickup"), 0.9f);
			// ── P68-2 燃料缓存收集语音（低优先级：连续收集时由语音冷却自动节流）──
			FuelVoice::Announce(GetWorld(), TEXT("VO_FuelPickup"), 0.88f, FuelVoice::PrioLow);
			FString Sub = FFuelLoc::Tf(TEXT("+250 CREDITS  //  CACHE %d / 12"), FreeRideCaches);
			if (FreeRideCaches >= Caches.Num() && Caches.Num() > 0) Sub = FFuelLoc::T(TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE"));
			ShowBanner(FFuelLoc::T(TEXT("FUEL CACHE SECURED")), Sub, 2.3f, FLinearColor(1.f, 0.38f, 0.04f));
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：Tick —— GameMode 主循环（详见文件头）：Dt 夹到 0.05s；推进 HudBlink/横幅/GO 计时；Loading 时只跑 TickLoading；Countdown 时先门控
//   预热武装再递减倒计时（每秒蜂鸣）并在归零转入 Racing；Racing 跑 UpdateRace（照片巡游类跳过）；FreeRide 跑 UpdateFreeRide；
//   检测 24 小时天气表自动切变并弹锋面横幅；最后自动巡游驱动 TickAutoDemo。
// ----------------------------------------------------------------------------
void AFuelGameMode::Tick(float DeltaSeconds)
{
	// P96 QA：每秒打印一次各 Actor Tick 的累计耗时（ms/秒）与调用次数，定位 Game TaskGraph Tasks 热点
	{
		static double LastP96 = FPlatformTime::Seconds();
		const double NowP96 = FPlatformTime::Seconds();
		if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_P96_TICKTIME")).IsEmpty() && NowP96 - LastP96 >= 1.0)
		{
			UE_LOG(LogTemp, Display, TEXT("[P96ACT] map=%.1f(%d) world=%.1f(%d) veh=%.1f(%d) gm=%.1f(%d) pc=%.1f(%d) ms/s"),
				GFuelP96ActSec[FP96A_MAP] * 1000.0, GFuelP96ActCalls[FP96A_MAP],
				GFuelP96ActSec[FP96A_WORLD] * 1000.0, GFuelP96ActCalls[FP96A_WORLD],
				GFuelP96ActSec[FP96A_VEH] * 1000.0, GFuelP96ActCalls[FP96A_VEH],
				GFuelP96ActSec[FP96A_GM] * 1000.0, GFuelP96ActCalls[FP96A_GM],
				GFuelP96ActSec[FP96A_PC] * 1000.0, GFuelP96ActCalls[FP96A_PC]);
			LastP96 = NowP96;
			for (int32 I = 0; I < FP96A_COUNT; ++I) { GFuelP96ActSec[I] = 0.0; GFuelP96ActCalls[I] = 0; }
		}
	}
	FFuelP96Scope P96ActScope(FP96A_GM);
	Super::Tick(DeltaSeconds);
	// P63 清晰度：输出视口像素落定/变化后按内部 3D 像素预算重算 r.ScreenPercentage（视口像素未变时直接返回，开销可忽略）
	FFuelGraphics::RefreshScreenBudget();
	// P65 音频自愈看门狗：监测音频设备丢失/重建与“该响却没在播”的循环组件，自动硬复位重播（修复偶现进入游戏无声）
	FuelAudio::TickHealth(GetWorld());
	// P68-2 语音播报队列推进（当前语音播完后接播待播项）
	FuelVoice::Tick(GetWorld());
	// P94 路书语音播报：比赛/自由驾驶中按 P93 路书查询结果驱动领航员人声（低优先级连播，赛事播报到达立即打断）
	if (Player && (Flow == EFuelFlow::Racing || Flow == EFuelFlow::FreeRide))
	{
		FuelPaceVoice::Tick(GetWorld(), SelectedEvent, Player->GetActorLocation());
	}
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	HudBlink += Dt;
	if (BannerTime > 0.f) BannerTime = FMath::Max(0.f, BannerTime - Dt);
	if (GoFlash > 0.f) GoFlash = FMath::Max(0.f, GoFlash - Dt);

	// P5: the loading screen owns the frame while the world is half-built; keep the gameplay flow out of Tick.
	// ── P5：加载中由加载界面主导帧（世界处于半构建状态），不跑玩法流程；自动巡游仍继续驱动截图巡游 ──
	if (Flow == EFuelFlow::Loading)
	{
		TickLoading(Dt);
		if (bAutoDemo) TickAutoDemo(Dt);
		return;
	}

	if (Flow == EFuelFlow::Countdown && Player)
	{
		// ── P7：倒计时预热门控（加载界面仍覆盖起跑网格）：TickEntryGate(warmup) 通过后才武装倒计时并重置为 3.9s/数字 3 ──
		if (!bCountdownArmed)
		{
			// P7: warmup gate over the start-grid view (the loading screen keeps covering the frame, see DrawFlow).
			// The countdown clock does not run until resources are drained AND the grid view has been rendered.
			if (TickEntryGate(Dt, true))
			{
				bCountdownArmed = true;
				CountdownTime = 3.0f;
				CountdownInt = 3;
				LastCountdownBeep = 0;
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] COUNTDOWN armed: track loaded + rendered (gate jobs=%d)"), GetEntryGateJobs());
			}
		}
		// ── 倒计时递减：整数秒切换时播放蜂鸣；归零转入 Racing、清比赛用时、GO 闪光 1.25s、解锁玩家与 AI 控制、弹 GO 横幅与完赛音效 ──
		if (bCountdownArmed)
		{
			CountdownTime -= Dt;
			const int32 NewInt = FMath::Clamp(FMath::CeilToInt(CountdownTime), 0, 3);
			if (NewInt != LastCountdownBeep && NewInt > 0)
			{
				LastCountdownBeep = NewInt;
				// P62：倒计时使用专用蜂鸣（现代赛车起跑节奏），与旧 UI 碰撞音分开
				PlayUISound(TEXT("SFX_Countdown_Beep"), 0.9f);
				// ── P68-2 倒计时人声：3 / 2 / 1 各播一条导航领航员语音（高优先级，立即播报）──
				FuelVoice::Announce(GetWorld(), NewInt == 3 ? TEXT("VO_Count_3") : (NewInt == 2 ? TEXT("VO_Count_2") : TEXT("VO_Count_1")), 0.95f, FuelVoice::PrioHigh);
			}
			CountdownInt = NewInt;
			// ── 倒计时结束：进入比赛流程（Flow=Racing），开放所有车辆控制，弹 GO! 横幅 ──
			if (CountdownTime <= 0.f)
			{
				Flow = EFuelFlow::Racing;
				RaceTime = 0.f;
				CountdownInt = 0;
				GoFlash = 1.25f;
				const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
				Player->SetControlsEnabled(true);
				for (AFuelVehicle* AI : AIVehicles) { if (AI) AI->SetControlsEnabled(true); }
				ShowBanner(FFuelLoc::T(TEXT("GO!")), FFuelLoc::T(Def.Subtitle), 1.05f, Def.Accent);
				// P62：GO 使用高八度长音 + 上扫呼啸（不再复用完赛号角）
				PlayUISound(TEXT("SFX_Countdown_Go"), 0.95f);
				// ── P68-2 出发人声：GO! ──
				FuelVoice::Announce(GetWorld(), TEXT("VO_Go"), 1.0f, FuelVoice::PrioHigh);
			}
		}
	}
	else if (Flow == EFuelFlow::Racing)
	{
		// Deterministic photo tours teleport the player across the whole route; running the race logic then fired the finish
		// (SS9 -> RESULT -> Results flow) and froze the tour at shot 9. The tour keeps its own pacing, so skip race updates.
		// ── 照片/昼夜/风场/摆件巡游会把玩家瞬移穿过整条路线，若跑比赛逻辑会误触发完赛并冻结巡游，故这些模式跳过 UpdateRace ──
		if (!(bAutoDemo && (AutoMode == 4 || AutoMode == 14 || AutoMode == 17 || AutoMode == 18))) UpdateRace(Dt);
	}
	else if (Flow == EFuelFlow::FreeRide)
	{
		UpdateFreeRide(Dt);
	}

	// Auto weather shifts from the 24h timetable: announce with a front-arrival banner (photo tours stay clean).
	if (World)
	{
		// ── 24 小时天气表自动切变播报：世界当前天气与上次播报不同且处于自由驾驶/赛事流程（非自动巡游）时弹“锋面到达”横幅（含抓地力提示）──
		const EFuelWeather WNow = World->GetWeather();
		if (WNow != LastAnnouncedWeather)
		{
			LastAnnouncedWeather = WNow;
			if (!bAutoDemo && (Flow == EFuelFlow::FreeRide || Flow == EFuelFlow::Racing))
			{
				static const TCHAR* ShiftDesc[4] = { TEXT("CLEAR SKIES  //  OPEN DESERT"), TEXT("SANDSTORM FRONT  //  GRIP -8%"), TEXT("THUNDERCELLS  //  VISIBILITY LOW"), TEXT("BLIZZARD  //  GRIP -28%") };
				const FLinearColor ShiftCol[4] = { FLinearColor(1.f, 0.42f, 0.08f), FLinearColor(1.f, 0.62f, 0.2f), FLinearColor(0.45f, 0.55f, 1.f), FLinearColor(0.7f, 0.92f, 1.f) };
				const int32 WI = FMath::Clamp(static_cast<int32>(WNow), 0, 3);
				ShowBanner(FFuelText::WeatherName(WNow), FFuelLoc::T(ShiftDesc[WI]), 2.4f, ShiftCol[WI]);
				// ── P68-2 锋面到达语音播报：沙暴 / 雷雨 / 暴雪；晴天静谧不播 ──
				if (WNow == EFuelWeather::Sandstorm) FuelVoice::Announce(GetWorld(), TEXT("VO_Sandstorm"), 0.95f, FuelVoice::PrioHigh);
				else if (WNow == EFuelWeather::Thunder) FuelVoice::Announce(GetWorld(), TEXT("VO_Storm"), 0.95f, FuelVoice::PrioHigh);
				else if (WNow == EFuelWeather::Blizzard) FuelVoice::Announce(GetWorld(), TEXT("VO_Blizzard"), 0.95f, FuelVoice::PrioHigh);
			}
		}
	}

	if (bAutoDemo)
	{
		TickAutoDemo(Dt);
	}
}
