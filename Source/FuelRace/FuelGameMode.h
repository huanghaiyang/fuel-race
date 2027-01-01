// ============================================================================
// 文件：FuelGameMode.h
// 所属模块：GameMode（游戏流程总控：菜单/加载/比赛/自由驾驶/暂停/结算/选项的状态模型与接口声明）
// 文件职责：
//   - FFuelEntryGateStatus：P7 严格入场门控快照结构——统计仍在阻塞进入玩法的异步任务（资产编译、网格/纹理编译、着色器编译、
//     PSO 预编译、流送请求）以及世界/预取状态；硬任务(资产+着色器编译、世界、预取)永不放行绕过，软任务(PSO 预缓存+流送)主动排空；
//     提供 HardJobs/SoftJobs/Total/IsHardReady 计算。
//   - EFuelPage：菜单/界面页面枚举（Root 主菜单、Locations 地点选择、Events 赛事选择、Garage 车库展厅、Tune 调校工坊、Parts 零件箱、
//     EventEnv 赛前环境设置、Pause 暂停、Results 结算、Options 选项）。
//   - AFuelGameMode（继承 AGameModeBase）：游戏模式总控类，持有：
//     * 流程与菜单状态：Flow/Page、RootIndex/LocationIndex/EventIndex、两步式菜单（先选地区再选赛事：LocationOfEvent/LocationEventCount/
//       LocationEventAt）、车库与选项状态、暂停索引、选中赛事；
//     * 比赛计时：倒计时、比赛时间、Go 闪光、逆行计时、自由驾驶燃料缓存与天气；最近播报天气（自动天气切换时弹横幅）；
//     * 横幅提示；结算数据（用时、名次、奖牌、奖励、历史最佳、是否新纪录、排名列表）；P1 分段成绩（开放拉力各赛段分段时间与相对
//       个人最佳的差值）、车库升级（发动机/轮胎/氮气）、自由驾驶 90 秒冲刺、难度、AI 归属；
//     * P16 车库调校工坊/零件箱/赛前环境设置：滑杆/槽位/环境行选择索引与配置接口（GetTuningFor 解码物理调校、GetPartOption/
//       SetPartOption 零件选项、ApplyGarageSetupToShowroom 实时预览、AdjustTuneSlider/ApplyTunePreset/ResetGarageTuning、
//       CyclePartOption/ConfirmPartSlot、BuildEventEnv 读取环境覆盖、GetEventDefaultHour 赛事签名发车时刻、EnvRowCount=8 行
//       （时段/天气/云量/风力/龙卷风/时间流速/重置/开始）、AdjustEnvRow/ConfirmEnvRow、ApplyEventEnvPreview 预览推送、
//       MenuAuxKey 页面辅助快捷键 T/P/Tab/R）；难度倍率、升级等级/价格/购买、StartFreeRideSprint；
//     * 核心演员引用：World、Player、AIVehicles、Save、SoundCache、SandboxActor；
//     * 控制器使用的主 API：MenuInput 菜单输入、StartEvent/StartFreeRide、ReturnToMenu、TogglePause、ResetPlayerToTrack、
//       CycleFreeRideWeather、CycleQualityPreset（F2 全局切换画质预设）、SaveProfile、ShowBanner、GetWeatherGrip、GetHeadlightFactor、
//       GetWindVector、GetActiveEvent、GetNextControlForSeq、GetCheckpointTotal、BuildStandings、GetPlayerPlace、GetNearestCacheInfo、
//       GetRootLabel/GetPauseLabel、GetShowcasePos/GetShowcaseForward；
//     * P5 延迟加载：标题菜单不生成世界；玩家确认进入（开赛/自由驾驶/车库展厅）才走 BeginLoading 流程：资产注册表索引→异步预取
//       全部游戏包（FStreamableManager）→分步构建世界（AFuelWorld::RunBuildStep）→生成车辆/展厅→等待着色器与资产编译→执行待办；
//       期间 EFuelFlow::Loading 锁定输入，FinishLoading 后才进入玩法；含加载目标/阶段枚举与进度字段；
//     * P7 严格入场门控（不设超时绕过）：需世界完成、预取完成、资产与着色器编译任务为零、流送与 PSO 预缓存排空且此后渲染线程已呈现
//       数帧；门控在 WaitReady 与倒计时预热(Countdown warmup)各执行一次，IsEntryResourcesReady/GetEntryGateJobs 供 HUD 读取；
//     * 自动化截图/QA 巡游状态：bAutoDemo、AutoMode、AutoEvent、各种计时器、AutoPadRaw（AutoMode 5 合成手柄输入）、阶段/测试状态、
//       AutoMode 11 开发模式 QA 网格单元跳转参数（AutoCellName/AutoCellOffM/AutoCellYaw）、AutoMode 13 全景相机 OverviewCam、
//       AutoMode 21 车轮抛射近景相机 SprayCam；
//     * 私有方法：BuildWorldImmediate（自动巡游的旧式立即构建路径）、PlayUISound、OpenOptions/ApplyGraphicsFromOptions、
//       SpawnAIVehicles、ConfigureShowroom、UpdateRace/UpdateFreeRide、CheckRacerCheckpoint/FinishRacer/FinishRaceForPlayer、
//       TickAutoDemo 调度器及按 -AutoMode 拆分的各自动巡游实现函数（P17 拆到 FuelAutoDemo*.cpp）、TakeShot/ExitAutoDemo；
//       P7 门控状态与 ResetEntryGate/QueryEntryGate/TickEntryGate；存档脏标记与保存槽名。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FuelTypes.h"
#include "FuelGamepad.h"
#include "FuelCopilot.h"
#include "FuelGameMode.generated.h"

class AFuelVehicle;
class AFuelWorld;
class AFuelGarageScene;
class AFuelSandboxActor;
class UFuelSaveGame;
class USoundBase;
struct FStreamableHandle;

// P7 strict entry gate snapshot: every async job that still blocks entering play (asset compile, shader compile,
// PSO precache, texture/mesh streaming requests) plus world / prefetch state. Hard jobs (asset + shader compilation,
// world, prefetch) are NEVER bypassed; soft jobs (PSO precache + streaming) are flushed actively with StreamAllResources.
// ── 结构体 FFuelEntryGateStatus：P7 严格入场门控快照（资产/网格/纹理/着色器/PSO/流送各计数 + 世界与预取是否就绪）──
struct FFuelEntryGateStatus
{
	int32 AssetJobs = 0;     // FAssetCompilingManager::GetNumRemainingAssets()
	int32 MeshJobs = 0;      // P8 breakdown: FStaticMeshCompilingManager::GetNumRemainingMeshes()
	int32 TexJobs = 0;       // P8 breakdown: FTextureCompilingManager::GetNumRemainingTextures()
	int32 ShaderJobs = 0;    // GShaderCompilingManager->GetNumRemainingJobs()
	int32 PsoJobs = 0;       // FShaderPipelineCache::NumPrecompilesRemaining() (file-cache tasks + on-demand PSO precache)
	int32 StreamWant = 0;    // IStreamingManager::GetNumWantingResources()
	bool bWorldReady = false;
	bool bPrefetchDone = false;
	// ── 门控计算：硬任务 = 资产编译 + 着色器编译（永不放行绕过）；软任务 = PSO 预缓存 + 流送等待（主动 flush）；IsHardReady 表示世界与预取就绪且硬任务清零 ──
	int32 HardJobs() const { return AssetJobs + ShaderJobs; }
	int32 SoftJobs() const { return PsoJobs + StreamWant; }
	int32 Total() const { return HardJobs() + SoftJobs(); }
	bool IsHardReady() const { return bWorldReady && bPrefetchDone && HardJobs() == 0; }
};

UENUM(BlueprintType)
// ── 菜单/界面页面枚举：主菜单、地点、赛事、车库、调校、零件、赛前环境、暂停、结算、选项 ──
enum class EFuelPage : uint8
{
	Root,
	Locations,
	Events,
	Garage,
	Tune,
	Parts,
	EventEnv,
	Pause,
	Results,
	Options
};

UCLASS()
// ── 类 AFuelGameMode：游戏流程总控（状态字段 + 菜单/加载/门控/自动化巡游接口），实现拆分在 FuelGameMode*.cpp 各文件中 ──
class FUELRACE_API AFuelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFuelGameMode();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// Flow and menu state (read by HUD/controller)
	// ── 流程与菜单状态（HUD 与控制器只读）：当前流程(默认主菜单)、当前页面、各页选中索引、车库车辆/涂装、暂停/选项滚动状态 ──
	EFuelFlow Flow = EFuelFlow::Menu;
	EFuelPage Page = EFuelPage::Root;
	int32 RootIndex = 0;
	int32 LocationIndex = 0;
	int32 EventIndex = 0;
	// P2: two-step menu — pick the region (location) first, then the event inside it.
	// ── P2：两步式菜单——先选地区再选赛事。赛事 1、2 属于 PRIME RIDGE(地区 1)，其余属于 SINAI(地区 0)；LocationEventCount 取地区赛事数，LocationEventAt 取某地区第 Slot 场赛事的全局索引（Sinai 顺序 0,3,4,5）──
	static int32 LocationOfEvent(int32 EvIdx) { return (EvIdx == 1 || EvIdx == 2) ? 1 : 0; }
	static int32 LocationEventCount(int32 Loc) { return Loc == 1 ? 2 : 4; }
	static int32 LocationEventAt(int32 Loc, int32 Slot)
	{
		if (Loc == 1) return Slot <= 0 ? 1 : 2;
		static const int32 Map[4] = { 0, 3, 4, 5 };
		return Map[((Slot % 4) + 4) % 4];
	}
	int32 GarageVehicle = 0;
	int32 GarageColor = 0;
	int32 PauseIndex = 0;
	int32 SelectedEvent = 0;
	// Options page (graphics & display)
	// ── 选项页状态：当前行索引、列表滚动首行（滚动窗口）、是否从暂停菜单进入（决定是否全屏压暗）──
	int32 OptionsIndex = 0;
	int32 OptionsScroll = 0; // first visible row of the scrolling options list
	bool bOptionsFromPause = false;

	// Race timing
	// ── 比赛计时：倒计时总时长/当前数字、比赛用时、GO 闪光计时、逆行计时、自由驾驶已收集燃料缓存数、自由驾驶手动天气索引 ──
	float CountdownTime = 0.f;
	int32 CountdownInt = 3;
	float RaceTime = 0.f;
	float GoFlash = 0.f;
	float WrongWayTime = 0.f;
	// ── P62 逆行警报音冷却计时（秒）：<=0 时播一次 SFX_WrongWay 并重置为 1.5s ──
	float WrongWaySfxTimer = 0.f;
	int32 FreeRideCaches = 0;
	int32 FreeRideWeatherIdx = 0;
	// P44 领航系统运行时状态（玩家沿路线的进度/游标/横向偏移）：HUD 绘制领航面板时每帧推进（见 FuelCopilot.h）
	FFuelCopilotState Copilot;
	// Last weather the HUD/banner announced (auto weather shifts from the 24h timetable show a front-arrival banner).
	// ── 上一次横幅播报过的天气：24 小时天气表自动切变时据此触发“锋面到达”横幅 ──
	EFuelWeather LastAnnouncedWeather = EFuelWeather::Clear;

	// Banner
	// ── 顶部横幅状态：剩余时间、总时长、标题、副标题、颜色 ──
	float BannerTime = 0.f;
	float BannerDuration = 0.f;
	FString BannerTitle;
	FString BannerSub;
	FLinearColor BannerColor = FLinearColor(1.f, 0.3f, 0.04f);

	// Results
	// ── 结算数据：上一场用时、名次、奖牌等级(0..3)、奖金、此前最佳、是否刷新个人最佳、榜单车手名/用时/是否完赛/车辆/是否玩家标记列表 ──
	float LastResultTime = 0.f;
	int32 LastResultPlace = 1;
	int32 LastResultMedal = 0;
	float LastResultReward = 0.f;
	float LastResultPrevBest = -1.f;
	bool bLastNewBest = false;
	TArray<FString> ResultNames;
	TArray<float> ResultTimes;
	TArray<bool> ResultFinished;
	TArray<int32> ResultVehicles;
	TArray<int32> ResultIsPlayer;

	// P1: splits (open rally), garage upgrades, free-ride sprint & difficulty
	// ── P1：开放拉力分段成绩（每赛段分段时间，-1 为未到达）、相对个人最佳的有符号差值（正为更慢）、本次刷新纪录数、本场成绩在 TopTimes 中的名次（0=未进前 5）──
	TArray<float> LastStageSplits;   // split time per Sinai stage of the current / last run (-1 = not reached)
	TArray<float> LastStageDeltas;   // signed delta vs personal best per stage (+ slower)
	int32 LastResultNewBests = 0;    // stage bests + overall best broken in the last run
	int32 LastResultLocalRank = 0;   // 1-based rank of the last finish time in Save->TopTimes (0 = outside top 5)
	bool bSprintActive = false;
	float SprintTimeLeft = 0.f;
	int32 SprintStartCaches = 0;
	// ── P1：车库升级槽选中项（0 发动机、1 轮胎、2 氮气）、自由冲刺状态（是否激活/剩余时间/起始缓存数）、赛段起始用时、车与车接触冷却 ──
	int32 GarageUpgradeSlot = 0;     // 0 engine, 1 tyres, 2 nitro
	float StageStartRaceTime = 0.f;
	float CarContactCooldown = 0.f;

	// ---- P16: garage tuning workshop / parts bin / pre-event environment setup ----
	// ── P16：当前选中的调校滑杆 / 零件槽 / 赛前环境设置行（0 时段、1 天气、2 云量、3 风力、4 龙卷风、5 时间流速、6 重置、7 开始）──
	int32 TuneSlider = 0;            // selected tuning slider (FuelTune::ESlider)
	int32 PartsSlot = 0;             // selected part slot (FuelParts::ESlot)
	int32 EnvRow = 0;                // selected row on the Event Setup screen (0 TIME, 1 WEATHER, 2 CLOUDS, 3 WIND, 4 TORNADO, 5 TIME SPEED, 6 DRIVERS, 7 RESET, 8 START)
	/** Decoded physical tuning of Vehicle from the saved sliders (+ equipped aero pack). */
	// 函数组：调校接口 —— GetTuningFor 由存档滑杆(+已装备空气动力套件)解码出该车物理调校；ApplyGarageSetupToShowroom 把调校/套件/升级
	//   实时推到展厅车辆；AdjustTuneSlider 调节选中滑杆 ±Delta；ApplyTunePreset 应用/循环预设；ResetGarageTuning 恢复原厂(全部 0.5)──
	FVehicleTuning GetTuningFor(int32 Vehicle) const;
	// 函数组：零件箱接口 —— 读取/设置某车某槽的当前选项；CyclePartOption 左右切换；ConfirmPartSlot 确认：购买下一级升级或切换选项 ──
	int32 GetPartOption(int32 Vehicle, int32 Slot) const;
	void SetPartOption(int32 Vehicle, int32 Slot, int32 Option);
	/** Push the saved tuning / part pack / upgrade levels of GarageVehicle onto the showroom vehicle (live preview). */
	void ApplyGarageSetupToShowroom();
	/** Adjust the selected tuning slider by Delta (normalised 0..1). */
	void AdjustTuneSlider(float Delta);
	/** Apply the tuning preset to the garage vehicle (PresetIdx 0..2, or cycle when bCycle). */
	void ApplyTunePreset(int32 PresetIdx, bool bCycle = false);
	/** Restore stock tuning (all sliders 0.5) for the garage vehicle. */
	void ResetGarageTuning();
	/** Cycle a part slot option (left/right). */
	void CyclePartOption(int32 Slot, int32 Dir);
	/** Confirm on a part slot: buy the next upgrade level (Engine/Tires/Nitro) or toggle the option. */
	void ConfirmPartSlot(int32 Slot);
	/** P16: pre-event environment override (reads the saved Event Setup values). */
	// 函数组：赛前环境设置 —— BuildEventEnv 读取存档得到最终生效环境（自定义覆盖或赛事签名）；GetEventDefaultHour 返回赛事签名发车小时
	//   （西奈拉力 08:24 清晨，其余为日出/正午/黄金时刻）；EnvRowCount=10 行；AdjustEnvRow 左右调节（首次编辑切换到自定义覆盖）；
	//   ConfirmEnvRow 确认（0..7 循环取值、8 重置回签名、9 开始比赛）；ApplyEventEnvPreview 把设置推送到世界做实时预览/倒计时前生效 ──
	FFuelEventEnv BuildEventEnv() const;
	/** Event's signature start hour (08:24 morning for the Sinai rally, sunrise / noon / golden hour for the others). */
	float GetEventDefaultHour(int32 EventIdx) const;
	/** Event Setup rows: 0 TIME, 1 WEATHER, 2 CLOUDS, 3 WIND, 4 TORNADO, 5 TIME SPEED, 6 DRIVERS, 7 GRID ORDER, 8 RESET, 9 START. */
	static int32 EnvRowCount() { return 10; }
	/** Left/right on a row (Dir = -1 / +1). First edit switches the setup to the custom override. */
	void AdjustEnvRow(int32 Row, int32 Dir);
	/** Confirm on a row: cycle the value (rows 0..7), reset to the event signature (row 8) or start the event (row 9). */
	void ConfirmEnvRow(int32 Row);
	/** Push the saved Event Setup to the world (live menu preview / before the countdown). */
	void ApplyEventEnvPreview(bool bInstant);
	/** Page-specific keys: 0 = T (Tune workshop from Garage / Event Setup from Events), 1 = P (Parts bin),
	 *  2 = Tab (cycle preset / option), 3 = R (reset tuning / reset environment). */
	// 函数：MenuAuxKey —— 页面辅助快捷键：0=T（车库进调校工坊 / 赛事页进环境设置）、1=P（零件箱）、2=Tab（循环预设/选项）、3=R（重置调校/重置环境）──
	void MenuAuxKey(int32 Key);

	// 函数组：升级与难度 —— GetDifficultyScale；GetUpgradeLevel/GetUpgradeCost；CycleUpgradeSlot 切换选中升级槽；TryBuyUpgrade 用积分购买
	//   选中升级的下一级；StartFreeRideSprint 开始 90 秒自由冲刺（收集燃料缓存多者胜，最佳写入存档）──
	float GetDifficultyScale() const;
	int32 GetUpgradeLevel(int32 Vehicle, int32 Slot) const;
	int32 GetUpgradeCost(int32 Level) const;
	void CycleUpgradeSlot(int32 Dir);
	/** Buy the next level of the selected upgrade for the garage vehicle (uses Credits). */
	bool TryBuyUpgrade(int32 Slot = -1);
	/** P1: start a 90 s free-ride sprint (most fuel caches collected wins, best saved to the profile). */
	void StartFreeRideSprint();

	// Core actors
	// ── 核心演员引用：世界、玩家车、AI 车辆数组、存档对象、UI 音效缓存（按名缓存 USoundBase）──
	UPROPERTY() TObjectPtr<AFuelWorld> World;
	// ── P84-12：独立室内车房（Garage 页专用，不加载地图/世界）；bGarageSceneActive 表示当前画面由车房展示 ──
	UPROPERTY() TObjectPtr<AFuelGarageScene> GarageScene;
	bool bGarageSceneActive = false;
	UPROPERTY() TObjectPtr<AFuelVehicle> Player;
	UPROPERTY() TArray<TObjectPtr<AFuelVehicle>> AIVehicles;
	// ── P72：AI 车手分配计划（车型/车漆/质感/名字/技能），SpawnAIVehicles 构建、StartEvent 复用；退出场景时随车辆一并清空 ──
	struct FAIDriverPlan
	{
		int32 Vehicle = 0;
		int32 Color = 0;
		int32 Finish = 0;
		FString Name;
		float Skill = 1.f;
	};
	TArray<FAIDriverPlan> AIDriverPlan;
	UPROPERTY() TObjectPtr<UFuelSaveGame> Save;
	UPROPERTY() TMap<FString, TObjectPtr<USoundBase>> SoundCache;

	// API used by controller / vehicles
	// ── 控制器/车辆使用的主 API：菜单导航输入、开赛/自由驾驶、返回菜单、暂停切换、复位到赛道、切换自由驾驶天气、F2 循环画质预设、
	//    保存档案、显示横幅、天气抓地力/车灯倍率/风向量、当前赛事、下一检查点、检查点总数、排名计算、玩家名次、最近缓存信息、
	//    主菜单/暂停标签文本、展厅相机位置与朝向、当前圈用时间 ──
	void MenuInput(int32 DX, int32 DY, bool bConfirm, bool bBack);
	void StartEvent(int32 EventIdx);
	void StartFreeRide();
	void ReturnToMenu(EFuelPage InPage);
	// P71-2: 退出赛事/自由驾驶回菜单时的场景销毁：停玩家/AI 车音频、脱离控制器视角、销毁车辆/世界/沙盒/QA 相机并清运行态与加载管线；
	//   不触碰菜单本身。DestroyRaceScene 只做销毁；ExitEventToMenu = 销毁 + ReturnToMenu 切到目标页 ──
	void DestroyRaceScene();
	void ExitEventToMenu(EFuelPage InPage);
	void TogglePause();
	void ResetPlayerToTrack();
	void CycleFreeRideWeather();
	/** Cycle the graphics preset at any time (F2 hotkey) and persist it. */
	void CycleQualityPreset(int32 Dir);
	void SaveProfile();
	void ShowBanner(const FString& Title, const FString& Sub, float Duration, FLinearColor Color);

	float GetWeatherGrip() const;
	float GetHeadlightFactor() const;
	FVector GetWindVector() const;
	const FFuelEventDef& GetActiveEvent() const { return FFuelEvents::Get(SelectedEvent); }
	int32 GetNextControlForSeq(int32 Seq) const;
	int32 GetCheckpointTotal() const;
	void BuildStandings(TArray<AFuelVehicle*>& Out) const;
	int32 GetPlayerPlace() const;
	// P79：HUD/暂停页每帧查询名次的复用暂存，避免每次调用动态分配 TArray
	mutable TArray<AFuelVehicle*> StandingsScratch;
	// ── P72：赛事总车手数（玩家 + AI，夹 2..16）；AI 车数 = 总车手 - 1 ──
	int32 GetDriversTotal() const;
	int32 GetAICount() const;
	bool GetNearestCacheInfo(FVector& OutPos, float& OutDistM) const;
	FString GetRootLabel(int32 Index) const;
	FString GetPauseLabel(int32 Index) const;
	float GetCurrentLapTime() const { return RaceTime; }
	// ── P84-12：室内车房当前是否为画面来源（HUD 据此跳过 2D 标题背景图，让 3D 车房可见）──
	bool IsGarageSceneActive() const { return bGarageSceneActive && GarageScene != nullptr; }
	FVector GetShowcasePos() const;
	FVector GetShowcaseForward() const;

	// ── 沙漠流沙/风沙/流体模拟沙盒演员引用（可能为空，由世界按需创建）──
	UPROPERTY() TObjectPtr<AFuelSandboxActor> SandboxActor;

	// ---- P5: deferred world load + resource loading pipeline (the title menu runs with NO world spawned) --------
	// Interactive boot: BeginPlay only builds the 2D title/menus. When the player commits to play (event confirmed,
	// free ride, garage showcase) BeginLoading() runs: asset-registry index -> async prefetch of every game package
	// (FStreamableManager) -> stepwise world build (AFuelWorld::RunBuildStep) -> vehicles/showcase -> wait for shader
	// & asset compilation -> the pending action starts. Input is locked (EFuelFlow::Loading) until FinishLoading().
	// ── P5：延迟加载状态——加载目标（无/赛事/自由驾驶/车库）与加载阶段（无/等待资产索引/预取/世界构建/生成演员/等待就绪）──
	enum class EFuelLoadTarget : uint8 { None, Event, FreeRide, Garage };
	enum class EFuelLoadPhase : uint8 { None, WaitIndex, Prefetch, WorldBuild, SpawnActors, WaitReady };
	EFuelLoadTarget LoadTarget = EFuelLoadTarget::None;
	EFuelLoadPhase LoadPhase = EFuelLoadPhase::None;
	int32 LoadWorldStep = 0;
	float LoadProgress = 0.f;       // target progress of the pipeline (0..1)
	float LoadShownProgress = 0.f;  // smoothed, monotonic progress drawn by the loading screen
	float LoadStartTime = 0.f;      // FPlatformTime::Seconds() when the load began
	float LoadPhaseStart = 0.f;     // FPlatformTime::Seconds() when the current phase began
	int32 LoadAssetTotal = 0;
	int32 LoadAssetLoaded = 0;
	int32 LoadReadyFrames = 0;
	FString LoadStageText;          // caption under the progress bar
	TSharedPtr<FStreamableHandle> LoadHandle;
	EFuelLoadTarget LoadHudTarget = EFuelLoadTarget::None; // destination shown on the loading screen (kept through warmup)
	bool IsLoading() const { return Flow == EFuelFlow::Loading; }
	bool IsWorldLoaded() const { return World != nullptr && Player != nullptr; }
	/** Kick off the loading pipeline towards Target (event, free ride or garage showcase). */
	// 函数组：P5 加载管线 —— BeginLoading 启动加载；TickLoading 每帧泵送（Flow==Loading 时由 Tick 调用）；FinishLoading 全部就绪后进入
	//   待办动作；SpawnShowcaseActors 生成玩家+AI 车辆并把展厅相机对准枢纽展位；IsLoading/IsWorldLoaded 查询状态 ──
	void BeginLoading(EFuelLoadTarget Target);
	/** Per-frame pipeline pump (called from Tick while Flow == Loading). */
	void TickLoading(float Dt);
	/** All phases ready: switch to the pending action (StartEvent / StartFreeRide / garage showcase). */
	void FinishLoading();
	/** Spawns the player + AI vehicles and puts the showroom camera on the hub showcase. */
	void SpawnShowcaseActors();
	/** P84-12: Garage load target — builds the indoor workshop and spawns only the player car (no AFuelWorld, no AI cars). */
	void SpawnGarageActors();
	/** P84-12: toggles workshop visibility / world hiding+ticking for garage vs world presentation. */
	void UpdateGarageSceneActivity(bool bInGarage);

	// ---- P7 strict entry gate (no timeout bypass) --------------------------------------------------------------
	// Entering play / starting the start countdown requires: the world is built, the async prefetch finished, there are
	// zero asset-compile and zero shader-compile jobs, the streaming manager + PSO precache are drained (flushed
	// actively), AND the render thread has presented several frames AFTER that point. The gate runs twice: WaitReady
	// (loading screen over the hub showcase) and again as the Countdown warmup (loading screen stays up over the START
	// GRID view until it has been rendered; only then is the 3-2-1 countdown armed).
	// ── P7 严格入场门控：最新快照 EntryGate；IsCountdownWarmup 表示倒计时预热中（加载界面仍覆盖起跑网格，尚未开始 3-2-1）；IsEntryResourcesReady 为绿字条件；GetEntryGateJobs 取阻塞任务总数 ──
	FFuelEntryGateStatus EntryGate;        // latest snapshot (HUD reads EntryGate.Total())
	bool IsCountdownWarmup() const { return Flow == EFuelFlow::Countdown && Player != nullptr && !bCountdownArmed; }
	bool IsCountdownArmed() const { return bCountdownArmed; }
	/** True once hard + soft jobs are clear and the settle frames are being rendered (loading HUD turns green). */
	bool IsEntryResourcesReady() const { return bEntryResourcesReady; }
	int32 GetEntryGateJobs() const { return EntryGate.Total(); }

	// Automated capture / QA tour
	bool bAutoDemo = false;
	int32 AutoMode = 0;
	int32 AutoEvent = 0;
	float AutoRaceCaptureTime = 34.f;
	float AutoTotalTime = 0.f;
	int32 AutoStage = 0;
	float AutoStageTime = 0.f;
	float AutoShotTimer = 0.f;
	int32 AutoShotIdx = 0;
	FString AutoShotDir;
	// Sinai tour capture state (AutoMode 3 = autopilot drive, AutoMode 4 = teleport photo tour)
	int32 AutoLastSeq = 0;
	float AutoPendingShotTimer = 0.f;
	// Debug: `-AutoShotEvery=<sec>` in AutoMode 1 takes a periodic screenshot while autopilot drives (0 = off).
	float AutoShotEvery = 0.f;
	float AutoShotEveryTimer = 0.f;
	FString AutoPendingShotName;
	float AutoStartDelay = 0.f;
	float AutoDiagTimer = 0.f;
	// AutoMode 5 (UI + gamepad tour): synthetic pad state fed to the controller each frame
	bool bAutoPadActive = false;
	FFuelPadRaw AutoPadRaw;
	// AutoMode 6 (pitch test on a Sinai stage) / AutoMode 7 (collision test): scripted phase timer
	int32 AutoPhase = 0;
	float AutoPhaseTime = 0.f;
	bool bAutoTestInit = false;
	int32 AutoBaseKnock = 0;
	int32 AutoBaseStatic = 0;
	int32 AutoBaseProps = 0;
	float AutoStatA = 0.f;
	float AutoStatB = 0.f;
	int32 AutoPitchStage = 1;
	// AutoMode 11 (dev cell jump): QA-grid cell id (-Cell=Q10), optional in-cell offset (m) and heading override.
	// ── AutoMode 11（开发模式网格跳转）：QA 网格单元名（-Cell=Q10）、单元内偏移（米）与朝向覆盖 ──
	FString AutoCellName = TEXT("A1");
	FVector2D AutoCellOffM = FVector2D::ZeroVector;
	float AutoCellYaw = 0.f;
	// AutoMode 13 (40 km map overview): free camera for scale/aerial capture.
	UPROPERTY()
	// ── AutoMode 13（40km 地图全景）：自由相机；下一项 SprayCam 为 AutoMode 21（P19 车轮沙石抛射）后侧低机位跟随相机 ──
	TObjectPtr<AActor> OverviewCam;
	// AutoMode 21 (P19 wheel roostertail): low rear-quarter follow camera for the spray close-ups.
	UPROPERTY()
	// ── AutoMode 21（车轮沙石抛射特写）近景相机引用 ──
	TObjectPtr<AActor> SprayCam;

private:
	/** Legacy eager path (automated capture tours): spawn AFuelWorld (BeginPlay builds it) + vehicles + showroom. */
	// ── 私有辅助：BuildWorldImmediate 旧式立即构建路径（自动截图巡游用：生成 AFuelWorld 并立即构建 + 车辆 + 展厅）；PlayUISound 播放界面音效；
	//    OpenOptions/ApplyGraphicsFromOptions 选项开关与应用；SpawnAIVehicles 生成 AI 车辆；ConfigureShowroom 配置展厅相机；UpdateRace/UpdateFreeRide 每帧更新；
	//    CheckRacerCheckpoint 检查点判定；FinishRacer/FinishRaceForPlayer 完赛处理；TickAutoDemo 自动化调度入口 ──
	void BuildWorldImmediate();
	void PlayUISound(const TCHAR* SoundName, float Volume = 0.7f);
	void OpenOptions(bool bFromPause);
	void ApplyGraphicsFromOptions(bool bDisplayRow);
	void SpawnAIVehicles();
	// ── P72：按总车手数生成 AI 分配计划（P78：车型轮转 + 颜色全局不重复），存入 AIDriverPlan ──
	void BuildAIDriverPlan();
	// ── P78：解析玩家发车位（存档 -1=随机 / 0..N-1=P1..PN）──
	int32 ResolvePlayerGridSlot(int32 TotalDrivers) const;
	// ── P78：按发车格序号（0=首发位）计算 2 列错落发车格位姿（最多 16 车）──
	FTransform GetGridSlotTransform(int32 Slot, int32 EventIdx) const;
	void ConfigureShowroom(bool bGarageOrbit);
	void UpdateRace(float Dt);
	void UpdateFreeRide(float Dt);
	void CheckRacerCheckpoint(AFuelVehicle* V);
	void FinishRacer(AFuelVehicle* V);
	void FinishRaceForPlayer();
	void TickAutoDemo(float Dt);
	// P17: TickAutoDemo is a dispatcher; each -AutoMode lives in its own helper (FuelAutoDemo*.cpp)
	// ── P17：TickAutoDemo 拆分为按 -AutoMode 各自的处理函数（定义在 FuelAutoDemo*.cpp）：车库展示、启动、菜单巡游、UI、HUD、比赛、自由驾驶、
	//    西奈驾驶、俯仰测试、碰撞测试、昼夜循环、天体（太阳/月亮与面向太阳晕影 QA）、风场、拍照模式、碰撞、网格单元、性能、全景、车轮抛射、
	//    FH 空心散布探针、摆件、风暴、沙盒、默认回退；TakeShot 截图命名保存；ExitAutoDemo 退出自动化 ──
	void AutoDemoGarage2(float Dt);
	void AutoDemoBoot(float Dt);
	void AutoDemoMenuTour(float Dt);
	void AutoDemoUI(float Dt);
	void AutoDemoHud(float Dt);
	void AutoDemoRace(float Dt);
	void AutoDemoFreeRide(float Dt);
	void AutoDemoSinai(float Dt);
	void AutoDemoPitch(float Dt);
	void AutoDemoHit(float Dt);
// P43: 撞树/木质物 QA 巡游（AutoMode 26）：找一棵直立的可撞断树/木质物，45m 冲刺撞击并验证 TreeUprooted 触发 + 截图
void AutoDemoTree(float Dt);
	// P44: 领航系统 QA 巡游（AutoMode 27）：传送到西奈某赛段（-NavStage/-NavAtM）自动驾驶，周期截图并打印路书状态日志
	void AutoDemoNav(float Dt);
	// P49: 后轮软体挡泥板 QA 巡游（AutoMode 28）：静止近景 2 张 → SS2 高速自动驾驶追尾后侧 4 张 → 全力刹车前甩 2 张
	void AutoDemoMudflap(float Dt);
	// P50: 车辆物理指标校验巡游（AutoMode 29）：SS1 平坦点 0-100km/h 加速 / 100-0 制动 / 75km/h 绕桩侧向 g 三项遥测
	void AutoDemoVdyn(float Dt);
	// P52: 龙卷风近距 QA 巡游（AutoMode 30 tornado）：晴天沙盒里固定机位拍摄龙卷风成形（由小变大）全过程 + 基部近景（卷起物/条带颜色），
	//   支持环境变量 FR_QA_TW_DIST=<米> / FR_QA_TW_AZ=<度> / FR_QA_TW_BIRTH=<秒>
	void AutoDemoTornado(float Dt);
	void AutoDemoGates(float Dt); // P56: 检查点拱门巡检（AutoMode 31）
	void AutoDemoBump(float Dt);  // P58: 地形突起弹飞巡检（AutoMode 32 bump）
	void AutoDemoPauseFps(float Dt); // P67: 暂停菜单→恢复掉帧复现探针（AutoMode 33 pausefps）
	void AutoDemoExitTour(float Dt); // P71-2: 退出赛事销毁场景 + 重建 QA 巡游（AutoMode 34 exit）
	void AutoDemoGarage(float Dt); // P84-12: 独立室内车房加载路径 QA（AutoMode 35 garage：无世界 → BeginLoading(Garage) → 车房截图）
	void AutoDemoDev(float Dt); // P90: 开发者模式 QA（AutoMode 36 dev：自由相机漫游 + 标记 + JSON 落盘 + 退出恢复）
	void AutoDemoOasis(float Dt); // P91: 洼地绿洲水池 QA（AutoMode 37 oasis：传送到已生成池塘边截图）
	void AutoDemoTumble(float Dt); // P91-2: 真实风滚草模型 QA（AutoMode 38 tumble：车前放置并近景截图）
	void AutoDemoEco(float Dt); // P92: 沙漠生态专带 QA（AutoMode 39 eco：绿洲水岸/红海海岸礁石/树丛枯根）
	void AutoDemoLights(float Dt); // P92-2: 车灯开关 QA（AutoMode 40 lights：夜间开灯/关灯/再开灯三张截图 + 状态日志）
	void AutoDemoSide(float Dt); // P95: 车体陷入地面专项巡检（AutoMode 41 side：赛道两侧路肩/沙坡逐点落车并测量可见网格穿地深度 + 低机位侧拍）
	void AutoDemoDayCycle(float Dt);
	void AutoDemoCelestial(float Dt); // P27: free camera aimed at the sun / moon (M_FuelCelestial + facing-sun vignette QA)
	void AutoDemoWind(float Dt);
	void AutoDemoPhoto(float Dt);
	void AutoDemoCol(float Dt);
	// ── 自动化巡游（截图/QA）：开关与计时器、AutoMode 编号（1 驾驶截图、3 自动驾驶、4 传送拍照、5 UI+手柄、6 俯仰、7 碰撞、11 QA 网格单元、
	//    13 全景、21 车轮抛射近景等）、AutoMode 5 的合成手柄输入 AutoPadRaw ──
	void AutoDemoCell(float Dt);
	void AutoDemoPerf(float Dt);
	void AutoDemoOverview(float Dt);
	void AutoDemoSpray(float Dt);
	void AutoDemoFHProbe(float Dt); // P21 hollow-scatter close-up probe
	void AutoDemoProps(float Dt);
	void AutoDemoStorm(float Dt);
	void AutoDemoSandbox(float Dt);
	void AutoDemoDefault(float Dt);
	void TakeShot(const FString& Name);
	void ExitAutoDemo();

	// P7 entry gate state
	// ── P7 门控内部状态：倒计时是否已解除武装（TickEntryGate 完成后才允许倒计时跳动）、资源是否就绪、门控阶段（0 排空任务+flush 流送，
	//    1 等待已渲染帧数）、连续零阻塞帧计数、渲染稳定窗口起始帧号、硬任务首次清零时刻、日志节流计时 ──
	bool bCountdownArmed = false;      // start countdown allowed to tick (armed by TickEntryGate)
	bool bEntryResourcesReady = false; // hard + soft jobs clear, render settle in progress / done
	int32 GateStage = 0;               // 0 = drain jobs + flush streaming, 1 = wait for rendered frames
	int32 GateQuietFrames = 0;         // consecutive frames with zero blockers
	uint64 GateSettleFrame = 0;        // GFrameCounter snapshot when the render-settle window started
	float GateHardReadySince = 0.f;    // FPlatformTime::Seconds() when hard jobs first reached zero
	float GateLogTimer = 0.f;
	void ResetEntryGate();
	/** Fills Out with the current blocker snapshot; returns the total number of outstanding jobs. */
	// 函数：QueryEntryGate —— 填充当前阻塞任务快照并返回总数；ResetEntryGate 重置门控状态；TickEntryGate 每帧门控泵送，返回是否允许入场
	//   （资源与流送清零且渲染稳定完成）──
	int32 QueryEntryGate(FFuelEntryGateStatus& Out) const;
	/** Per-frame gate pump. Returns true when entry may proceed (resources + streaming clear + render settled). */
	bool TickEntryGate(float Dt, bool bCountdownWarmup);

	// ── 存档脏标记、HUD 闪烁计时、AI 计时基准、上次倒计时蜂鸣数字、存档槽名（FuelProfile）──
	bool bSaveDirty = false;
	float HudBlink = 0.f;
	float RaceElapsedForAI = 0.f;
	int32 LastCountdownBeep = 0;
	FString SaveSlotName = TEXT("FuelProfile");
};