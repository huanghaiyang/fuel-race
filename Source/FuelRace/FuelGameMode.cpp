// ============================================================================
// 文件：FuelGameMode.cpp
// 所属模块：GameMode（启动初始化、P5 延迟加载管线、P7 严格入场门控、展厅/车辆生成、通用查询）
// 文件职责：
//   实现 AFuelGameMode 中与“启动与加载”相关的逻辑：
//   - 通用查询：GetWeatherGrip/GetHeadlightFactor/GetWindVector 转发给 AFuelWorld（无世界时返回默认值）；GetNextControlForSeq 返回
//     某进度序号对应的下一控制点（开放赛段取 GateControls[Seq]，闭环取 (Seq+1)%N）；GetCheckpointTotal 取检查点总数；ShowBanner 设置横幅；
//     SaveProfile 写存档；PlayUISound 按名称加载并缓存 /Game/FuelRace/Audio/<名> 音效后 2D 播放。
//   - 构造函数与 BeginPlay：设置 ControllerClass/HUDClass 等；解析命令行（-AutoDemo、-AutoMode=race/free/sinai/photo/ui/pitch/hit/col/storm/
//     sandbox/cell/perf/overview/cycle/menutour/boot/wind/props/hud/garage2/spray/fhprobe/cel 映射为 1..23、-Cell/-CellOff/-CellYaw、
//     -AutoEvent/-AutoRaceTime/-AutoShotEvery/-AutoShotDir）；加载存档并归一化调校/零件数组；图形配置（自动巡游用固定预设：照片/沙暴/
//     沙盒/风场/摆件/抛射/FH 探针用 ULTRA，其余 HIGH；交互游戏用玩家存档并 EnsureValid 升级）；-TextureClarity 覆盖；P17 语言选择
//     （命令行 -Lang 优先，其次存档显式选择 bLangChosen，否则默认简体中文）；P5：交互启动不构建世界（标题/菜单为纯 2D），
//     自动巡游（除 boot 模式 16 外）走 BuildWorldImmediate 旧路径。
//   - BuildWorldImmediate / SpawnShowcaseActors / SpawnAIVehicles / GetShowcasePos / GetShowcaseForward / ConfigureShowroom：生成世界、
//     玩家展厅车（置于枢纽展位、可旋转展示、锁定控制并占有视角）、3 台隐藏冻结的 AI 车；
//   - P5 加载管线：BeginLoading 初始化状态并进入 Loading 流程（重置门控、播放确认音效）；TickLoading 按阶段推进：
//     WaitIndex（等待资产注册表扫描，最长 3s）→ Prefetch（高优先级异步请求 /Game/FuelRace 下全部包，句柄持有防止 GC，0.3s 宽限后与
//     世界构建重叠）→ WorldBuild（延迟生成 AFuelWorld 并置 bManualBuild，每帧在 0.20s 时间片内连续执行廉价构建步，重步独占一帧）→
//     SpawnActors（SpawnShowcaseActors）→ WaitReady（P7 门控 + 最短 1.25s/3 帧/进度≥97% 的可视条件后 FinishLoading）；进度以目标值
//     单调平滑显示；FinishLoading 释放预取句柄并按目标启动自由驾驶/车库/赛事，若启动失败则防御性返回标题。
//   - P7 门控：ResetEntryGate 清状态；QueryEntryGate 汇总世界/预取/资产/编辑器网格纹理编译/着色器/PSO/流送计数；TickEntryGate 分三阶段：
//     0a 硬阻塞（世界/预取/资产+着色器编译）永不放行；0b 强制 flush 流送（每帧限 0.15s）并等 PSO 预缓存清零（连续 2 帧零阻塞进入下一阶段，
//     若软阻塞超过 20s 作为安全阀忽略）；1 资源清零后要求渲染线程再完成 4 帧（RenderSettleFrames）才返回 true；
//   - ReturnToMenu：回到菜单：清横幅/闪光/逆行计时、隐藏并冻结 AI 车；重置世界检查点/天气/缓存/路线显示；按目标页决定展厅配置
//     （车库用旋转展示、赛事/地点页对齐选中地区与赛事并更新展示车、其他页面普通展厅）。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelGarageScene.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelAudio.h"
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
#include "UObject/UObjectArray.h"
#include "UObject/GarbageCollection.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "HAL/PlatformMemory.h"

// 函数：GetWeatherGrip / GetHeadlightFactor / GetWindVector —— 转发给世界（天气抓地力、车灯亮度倍率、风向量 cm/s），无世界时返回安全默认值 ──
float AFuelGameMode::GetWeatherGrip() const { return World ? World->GetWeatherGrip() : 1.f; }

float AFuelGameMode::GetHeadlightFactor() const { return World ? World->GetHeadlightFactor() : 0.f; }

FVector AFuelGameMode::GetWindVector() const { return World ? World->GetWindVectorCm() : FVector::ZeroVector; }

// 函数：AFuelGameMode 构造 —— 开启 Tick；不设默认 Pawn，PlayerController 用 AFuelPlayerController，玩家以旁观者起步（自行 Possess 车辆），HUD 用 AFuelHUD ──
AFuelGameMode::AFuelGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AFuelPlayerController::StaticClass();
	bStartPlayersAsSpectators = true;
	HUDClass = AFuelHUD::StaticClass();
}

// ----------------------------------------------------------------------------
// 函数：BeginPlay —— 游戏模式启动总入口：
//   1) 命令行解析：AutoDemo 开关、AutoMode 名称→编号映射（race=1 … cel=23）、QA 网格单元参数（-Cell/-CellOff/-CellYaw，按逗号拆分偏移）、
//      AutoEvent/AutoRaceTime/AutoShotEvery；自动模式下把截图目录设为 ProjectDir/Screenshots（或 -AutoShotDir）、存档槽改为
//      FuelProfile_Auto、并禁用屏幕引擎提示以免污染截图。
//   2) 读取/创建存档：校正 BestTimes/Medals 长度、选中车辆与涂装、归一化调校与零件数组。
//   3) 图形：自动模式（除 AutoMode 5 UI 巡游外）用 ResetDefaults 固定预设（部分模式升到 ULTRA）；否则 EnsureValid + Apply 应用玩家存档，
//      有升级则保存。随后处理 -TextureClarity 覆盖。
//   4) P17 语言：命令行 -Lang 优先 → 存档显式选择 → 默认简体中文。
//   5) P5：交互启动保持 Flow=Menu/Page=Root 且 World/Player 为空（延迟到玩家确认游玩）；自动巡游（除 boot=16）立即 BuildWorldImmediate。
// ----------------------------------------------------------------------------
void AFuelGameMode::BeginPlay()
{
	Super::BeginPlay();

	// ── 命令行解析：是否处于 -AutoDemo 自动巡游模式，并读取 -AutoMode 字符串 ──
	const TCHAR* Cmd = FCommandLine::Get();
	bAutoDemo = FParse::Param(Cmd, TEXT("AutoDemo"));
	FString ModeStr;
	if (FParse::Value(Cmd, TEXT("AutoMode="), ModeStr))
	{
		ModeStr = ModeStr.ToLower();
		// ── AutoMode 名称→编号表：1 race、2 free、3 sinai、4 photo、5 ui、6 pitch、7 hit、8 col、9 storm、10 sandbox、11 cell、12 perf、
		//    13 overview、14 daycycle、15 menutour、16 boot(P5 延迟加载全流程)、17 wind、18 props、19 hud(P15)、20 garage2(P16)、21 spray(P19)、22 fhprobe(P21)、23 cel(P27) ──
		if (ModeStr == TEXT("race")) AutoMode = 1;
		else if (ModeStr == TEXT("free")) AutoMode = 2;
		else if (ModeStr == TEXT("sinai")) AutoMode = 3;
		else if (ModeStr == TEXT("photo")) AutoMode = 4;
		else if (ModeStr == TEXT("ui")) AutoMode = 5;
		else if (ModeStr == TEXT("pitch")) AutoMode = 6;
		else if (ModeStr == TEXT("hit")) AutoMode = 7;
		else if (ModeStr == TEXT("col")) AutoMode = 8;
		else if (ModeStr == TEXT("storm")) AutoMode = 9;
		else if (ModeStr == TEXT("sandbox")) AutoMode = 10;
		else if (ModeStr == TEXT("cell")) AutoMode = 11;
		else if (ModeStr == TEXT("perf")) AutoMode = 12;
		else if (ModeStr == TEXT("overview")) AutoMode = 13;
		else if (ModeStr == TEXT("daycycle")) AutoMode = 14;
		else if (ModeStr == TEXT("menutour")) AutoMode = 15;
		else if (ModeStr == TEXT("boot")) AutoMode = 16; // P5: deferred-load boot flow (title w/o world -> loading -> race)
		else if (ModeStr == TEXT("wind")) AutoMode = 17; // P6: parked 3-frame wind/sand-flow animation probe
		else if (ModeStr == TEXT("props")) AutoMode = 18; // Sculta prop paddock close-up tour
		else if (ModeStr == TEXT("hud")) AutoMode = 19; // P15 HUD redesign capture tour
		else if (ModeStr == TEXT("garage2")) AutoMode = 20; // P16 tuning workshop + parts + event setup tour
		else if (ModeStr == TEXT("spray")) AutoMode = 21; // P19 wheel roostertail: gravel + sand grain spray QA
		else if (ModeStr == TEXT("fhprobe")) AutoMode = 22; // P21 hollow-scatter close-up probe (FH rock / plant albedo calibration)
		else if (ModeStr == TEXT("cel")) AutoMode = 23; // P27 celestial QA: free camera aimed at sun / moon + facing-sun vignette
		else if (ModeStr == TEXT("tree")) AutoMode = 26; // P43: uprootable tree / woody plant collision + knock QA
		else if (ModeStr == TEXT("nav")) AutoMode = 27; // P44: co-driver pace-note HUD QA (Sinai stage autopilot drive + shots)
		else if (ModeStr == TEXT("mudflap")) AutoMode = 28; // P49: rear soft-body mudflap QA (rest / high-speed / brake close-ups)
		else if (ModeStr == TEXT("vdyn")) AutoMode = 29; // P50: vehicle physics validation (accel / brake / skidpad metrics)
		else if (ModeStr == TEXT("tornado")) AutoMode = 30; // P52: close-up tornado QA (grow-in from tiny to full + base debris/color)
		else if (ModeStr == TEXT("gates")) AutoMode = 31; // P56: checkpoint gate arch tour (anchor placement / grounded legs / no smoke)
		else if (ModeStr == TEXT("bump")) AutoMode = 32; // P58: terrain-pimple launch probe (teleport along route, floor the throttle, report air/maxVz/upG/probe telemetry)
		else if (ModeStr == TEXT("pausefps")) AutoMode = 33; // P67: pause-menu -> resume FPS regression probe (baseline / paused / resumed frame-time buckets)
		else if (ModeStr == TEXT("exit") || ModeStr == TEXT("exittour")) AutoMode = 34; // P71-2: exit-event scene destroy + rebuild QA tour
		else if (ModeStr == TEXT("garage")) AutoMode = 35; // P84-12: dedicated indoor garage load path QA (no world, light workshop only)
		else if (ModeStr == TEXT("dev")) AutoMode = 36; // P90: developer mode free-roam + issue marker persistence QA
		else if (ModeStr == TEXT("oasis")) AutoMode = 37; // P91: valley grove oasis pond visual QA
	else if (ModeStr == TEXT("tumble")) AutoMode = 38; // P91-2: real tumbleweed model close-up QA
	else if (ModeStr == TEXT("eco")) AutoMode = 39; // P92: desert ecology zones QA (oasis bank / Red Sea coast rocks / grove roots)
	else if (ModeStr == TEXT("lights")) AutoMode = 40; // P92-2: headlight toggle QA at night (ON / OFF / ON)
	else if (ModeStr == TEXT("side")) AutoMode = 41; // P95: roadside body-sink QA (both shoulders / banks, visible-mesh penetration + low side shots)
		else AutoMode = 0;
	}
	// QA-grid cell jump (`-AutoDemo -AutoMode=cell -Cell=Q10 [-CellOff=dx,dy metres] [-CellYaw=degrees]`).
	// ── QA 网格跳转参数（-Cell=Q10、-CellOff=dx,dy 米、-CellYaw=度）；-CellOff 含逗号，故 bShouldStopOnSeparator 传 false 才能完整读出 ──
	FParse::Value(Cmd, TEXT("Cell="), AutoCellName);
	FParse::Value(Cmd, TEXT("CellYaw="), AutoCellYaw);
	{
		FString CellOffStr;
		// bShouldStopOnSeparator=false: the value contains a comma (`-CellOff=dx,dy`); the default parser stops at it.
		if (FParse::Value(Cmd, TEXT("CellOff="), CellOffStr, false))
		{
			FString OffA, OffB;
			if (CellOffStr.Split(TEXT(","), &OffA, &OffB))
			{
				AutoCellOffM.X = FCString::Atof(*OffA);
				AutoCellOffM.Y = FCString::Atof(*OffB);
			}
		}
	}
	FParse::Value(Cmd, TEXT("AutoEvent="), AutoEvent);
	FParse::Value(Cmd, TEXT("AutoRaceTime="), AutoRaceCaptureTime);
		FParse::Value(Cmd, TEXT("AutoShotEvery="), AutoShotEvery);
	AutoEvent = FMath::Clamp(AutoEvent, 0, FMath::Max(0, FFuelEvents::Count() - 1));
	AutoRaceCaptureTime = FMath::Clamp(AutoRaceCaptureTime, 6.f, 400.f);
	if (bAutoDemo)
	{
		AutoShotDir = FPaths::ProjectDir() / TEXT("Screenshots");
		FString DirArg;
		if (FParse::Value(Cmd, TEXT("AutoShotDir="), DirArg)) AutoShotDir = DirArg;
		AutoShotDir = FPaths::ConvertRelativePathToFull(AutoShotDir);
		IFileManager::Get().MakeDirectory(*AutoShotDir, true);
		SaveSlotName = TEXT("FuelProfile_Auto");
		// Keep engine notices ("Preparing shaders…") out of the automatic capture frames.
		if (APlayerController* AutoPC = GetWorld()->GetFirstPlayerController()) AutoPC->ConsoleCommand(TEXT("DisableAllScreenMessages"), false);
	}

	// Load or create profile
	// ── 读取/创建存档对象，并校正最佳成绩、奖牌、选中车辆/涂装与 P16 调校/零件数组长度与范围 ──
	Save = Cast<UFuelSaveGame>(UGameplayStatics::LoadGameFromSlot(SaveSlotName, 0));
	if (!Save)
	{
		Save = Cast<UFuelSaveGame>(UGameplayStatics::CreateSaveGameObject(UFuelSaveGame::StaticClass()));
	}
	const int32 EventCount = FFuelEvents::Count();
	if (Save->BestTimes.Num() != EventCount) Save->BestTimes.Init(-1.f, EventCount);
	if (Save->Medals.Num() != EventCount) Save->Medals.Init(0, EventCount);
	Save->SelectedVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
	GarageVehicle = Save->SelectedVehicle;
	GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
	// ── P72：旧档兼容：质感下标与车手数量夹到合法范围（缺字段时取默认值 0 金属 / 4 车手）──
	Save->SelectedFinish = FuelPaint::ClampFinish(Save->SelectedFinish);
	Save->DriversTotal = FMath::Clamp(Save->DriversTotal, FuelConst::MinDrivers, FuelConst::MaxDrivers);
	// ── P78：发车位选择夹到 -1(随机)..DriversTotal-1；旧档缺字段取默认 0 = 杆位 ──
	Save->PlayerGridSlot = FMath::Clamp(Save->PlayerGridSlot, -1, Save->DriversTotal - 1);
	// ── P72 QA: -StartDrivers=N（2..16）/ -StartFinish=0..5 / P78 -StartGridSlot=-1..15 仅自动巡游生效，用于验证 16 车同场、车漆质感与发车位，不影响交互存档 ──
	if (bAutoDemo)
	{
		int32 QADrivers = 0, QAFinish = -1, QAGridSlot = 0;
		if (FParse::Value(Cmd, TEXT("StartDrivers="), QADrivers)) Save->DriversTotal = FMath::Clamp(QADrivers, FuelConst::MinDrivers, FuelConst::MaxDrivers);
		if (FParse::Value(Cmd, TEXT("StartFinish="), QAFinish)) Save->SelectedFinish = FuelPaint::ClampFinish(QAFinish);
		Save->PlayerGridSlot = FMath::Clamp(Save->PlayerGridSlot, -1, Save->DriversTotal - 1);
		if (FParse::Value(Cmd, TEXT("StartGridSlot="), QAGridSlot)) Save->PlayerGridSlot = FMath::Clamp(QAGridSlot, -1, Save->DriversTotal - 1);
	}
	// P16: make sure the persisted tuning sliders / part options exist and are in range.
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());

	// Graphics / display profile. Captures always run on a fixed preset at the command-line resolution
	// so screenshots stay deterministic: the Sinai photo tour (AutoMode 4) renders on ULTRA for the hero
	// shots, every other automated capture runs on HIGH. The interactive game restores the player's saved setup.
	// ── 图形配置分支：自动巡游固定预设（照片/沙暴/沙盒/风场/摆件/抛射/FH 探针切到 ULTRA，其余 HIGH；UI 巡游 AutoMode 5 用玩家存档），
	//    确保截图在命令指定分辨率下确定性输出；交互游戏走 EnsureValid/Apply 并记录日志 ──
	if (bAutoDemo && AutoMode != 5)
	{
		FFuelGraphics::ResetDefaults(Save);
		if (AutoMode == 4 || AutoMode == 9 || AutoMode == 10 || AutoMode == 17 || AutoMode == 18 || AutoMode == 21 || AutoMode == 22 || AutoMode == 28 || AutoMode == 30 || AutoMode == 31) FFuelGraphics::CyclePreset(Save, 1); // HIGH -> ULTRA (sandstorm hero shots too; wind probe matches SS02 ULTRA; P19 spray close-ups too; P21 FH scatter probe; P49 mudflap close-ups; P52 tornado close-ups; P56 gate arch tour)
		// P67 QA: -AutoPreset=low|medium|high|ultra lets a capture/perf run use another preset than the fixed default (ResetDefaults -> HIGH).
		// ── P67 QA：-AutoPreset=low|medium|high|ultra 把自动巡游的固定预设（默认 HIGH）改成指定档位，便于在玩家实际低画质下复现/对比 ──
		FString AutoPresetArg;
		if (FParse::Value(Cmd, TEXT("AutoPreset="), AutoPresetArg))
		{
			AutoPresetArg = AutoPresetArg.ToLower();
			const int32 TargetPreset = AutoPresetArg == TEXT("low") ? 0 : AutoPresetArg == TEXT("medium") ? 1 : AutoPresetArg == TEXT("ultra") ? 3 : -1;
			if (TargetPreset >= 0)
			{
				for (int32 Guard = 0; Guard < 4 && Save->QualityPreset != TargetPreset; ++Guard) FFuelGraphics::CyclePreset(Save, 1);
			}
		}
		FFuelGraphics::Apply(Save, false);
	}
	else
	{
		const bool bUpgraded = FFuelGraphics::EnsureValid(Save);
		FFuelGraphics::Apply(Save, !bAutoDemo || AutoMode == 5);
		if (bUpgraded) SaveProfile();
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Graphics profile loaded (upgraded=%d preset=%s)"), bUpgraded ? 1 : 0, *FFuelGraphics::PresetName(Save->QualityPreset));
	}

	// Optional QA / power-user override: -TextureClarity=1k|2k|4k forces the texture clarity tier for this run.
	FString ClarityArg;
	if (FParse::Value(Cmd, TEXT("TextureClarity="), ClarityArg))
	{
		ClarityArg = ClarityArg.ToLower();
		if (ClarityArg == TEXT("1k") || ClarityArg == TEXT("0")) Save->TextureClarity = 0;
		else if (ClarityArg == TEXT("2k") || ClarityArg == TEXT("1")) Save->TextureClarity = 1;
		else if (ClarityArg == TEXT("4k") || ClarityArg == TEXT("2")) Save->TextureClarity = 2;
		FFuelGraphics::Apply(Save, false);
	}

	// P17 UI language: the game is Simplified Chinese out of the box, independent of the OS locale and of
	// legacy profiles (which never recorded an explicit choice). `-Lang=en|zh` overrides everything; once the
	// player flips Options > Language (Save->bLangChosen) that choice is remembered and wins on later boots.
	// ── P17 语言选择：命令行 -Lang 覆盖一切；否则存档里玩家显式选过(bLangChosen)就用存档语言；否则用默认语言（简体中文）──
	const int32 CmdLang = FFuelLoc::ParseCommandLineLanguage();
	if (CmdLang >= 0) FFuelLoc::SetLanguage(CmdLang);
	else if (Save->bLangChosen) FFuelLoc::SetLanguage(Save->Language);
	else FFuelLoc::SetLanguage(FFuelLoc::DefaultLanguage());
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Language: %s (cmd=%d profile=%d chosen=%d)"), *FFuelLoc::LanguageName(FFuelLoc::GetLanguage()), CmdLang, Save->Language, Save->bLangChosen ? 1 : 0);

	// P5: the interactive boot does NOT build the world here. The title / location / event menus are pure 2D
	// (canvas HUD over a procedural backdrop); terrain, meshes, textures and the vehicle are only loaded when the
	// player commits to play, through the loading pipeline (BeginLoading -> TickLoading -> FinishLoading).
	// Automated capture tours keep the eager world + showcase so their fixed timelines stay intact; the "boot"
	// tour (AutoMode 16) exercises the deferred interactive flow end-to-end.
	Flow = EFuelFlow::Menu;
	Page = EFuelPage::Root;
	RootIndex = 0;
	// ── P5：交互启动（含 boot 模式 16）不构建世界，标题/菜单为纯 2D；其余自动巡游保留旧式立即构建以维持固定时间线 ──
	if (bAutoDemo && AutoMode != 16 && AutoMode != 34 && AutoMode != 35)
	{
		BuildWorldImmediate();
	}
	else
	{
		World = nullptr;
		Player = nullptr;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Title ready: world NOT loaded (deferred until play). Events=%d Vehicles=%d"), EventCount, FFuelVehicles::Count());
	}
}

// 函数：BuildWorldImmediate —— 旧式立即构建路径（自动巡游用）：生成 AFuelWorld（其 BeginPlay 同步执行完整构建）再生成展厅车辆 ──
void AFuelGameMode::BuildWorldImmediate()
{
	// Legacy eager path: spawn AFuelWorld (its BeginPlay runs the full BuildWorld synchronously), then the showcase.
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World = GetWorld()->SpawnActor<AFuelWorld>(AFuelWorld::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp);
	SpawnShowcaseActors();
}

// ----------------------------------------------------------------------------
// 函数：SpawnShowcaseActors —— 生成展厅演员：玩家车先在空中生成，配置为 GarageVehicle/GarageColor 并“YOU”名字、放置到枢纽展位、
//   进入展厅模式（关闭控制）、让首个 PlayerController 占有并设为视角目标；生成 3 台 AI 车；隐藏路线、设晴天、隐藏缓存与检查点标记，
//   最后 ConfigureShowroom(false) 配置展厅。
// ----------------------------------------------------------------------------
void AFuelGameMode::SpawnShowcaseActors()
{
	if (!World) return;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Player vehicle in the hub showroom. P84-12: if the player car already exists (coming from the indoor garage
	// with no world before this load), keep it and only make sure the AI grid cars and world showcase are set up.
	const FVector ShowPos = GetShowcasePos();
	const FVector Forward = GetShowcaseForward();
	if (!Player)
	{
		Player = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(ShowPos.X, ShowPos.Y, 20000.f), FRotator::ZeroRotator, Sp);
		if (Player)
		{
			Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent, Save ? Save->SelectedFinish : 0);
			Player->PlaceAtWorld(ShowPos, Forward, true);
			Player->SetShowroomMode(true, false);
			Player->SetControlsEnabled(false);
			if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
			{
				if (PC->GetPawn() != Player) PC->Possess(Player);
				PC->SetViewTarget(Player);
			}
		}
	}
	if (AIVehicles.Num() == 0) SpawnAIVehicles();

	World->ShowRoute(-1);
	World->SetWeather(EFuelWeather::Clear, true);
	World->SetCachesVisible(false);
	World->SetCheckpointMarker(0, 0, false);
	ConfigureShowroom(false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] GameMode ready. Events=%d Vehicles=%d"), FFuelEvents::Count(), FFuelVehicles::Count());
}


// ----------------------------------------------------------------------------
// 函数：SpawnGarageActors（P84-12）—— Garage 加载目标的演员生成：只生成玩家车（无 AI 车、无 AFuelWorld），
//   车房已由 TickLoading 的 WorldBuild 阶段构建；把车放到室内车房地面 (0,0,FloorZ) 并进入车库旋转展示。
// ----------------------------------------------------------------------------
void AFuelGameMode::SpawnGarageActors()
{
	if (!GarageScene)
	{
		FActorSpawnParameters GSp;
		GSp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		GarageScene = GetWorld()->SpawnActor<AFuelGarageScene>(AFuelGarageScene::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, GSp);
	}
	if (GarageScene && !GarageScene->IsBuilt()) GarageScene->BuildGarage();
	UpdateGarageSceneActivity(true);

	if (!Player)
	{
		FActorSpawnParameters Sp;
		Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Player = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(0.f, 0.f, 150.f), FRotator::ZeroRotator, Sp);
	}
	if (!Player) return;
	ConfigureShowroom(true);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] GARAGE actors spawned: player only, world=%d (indoor workshop active=%d)"),
		World ? 1 : 0, bGarageSceneActive ? 1 : 0);
}

// ----------------------------------------------------------------------------
// 函数：UpdateGarageSceneActivity（P84-12）—— 车房/世界展示切换：车房激活时显示车房并隐藏/停 Tick 地图世界；
//   世界存在且未在车库页时显示世界并隐藏车房；没有世界时（纯室内车库流程）车房保持可见作为菜单/车库背景。
// ----------------------------------------------------------------------------
void AFuelGameMode::UpdateGarageSceneActivity(bool bInGarage)
{
	if (!GarageScene)
	{
		bGarageSceneActive = false;
		return;
	}
	const bool bShowGarage = (bInGarage || World == nullptr) && GarageScene->IsBuilt();
	bGarageSceneActive = bShowGarage;
	GarageScene->SetGarageVisible(bShowGarage);
	if (World)
	{
		World->SetActorHiddenInGame(bShowGarage);
		World->SetActorTickEnabled(!bShowGarage);
	}
}

// =====================================================================================================================
// P5 loading pipeline
// =====================================================================================================================

// ----------------------------------------------------------------------------
// 函数：BeginLoading —— P5 加载入口：已在 Loading 则忽略；记录目标、切到 Loading 流程与 WaitIndex 阶段，清零进度/资产计数/就绪帧、
//   设置初始阶段文本、释放旧预取句柄、重置 P7 门控、播放 UI 确认音并记录日志。
// ----------------------------------------------------------------------------
void AFuelGameMode::BeginLoading(EFuelLoadTarget Target)
{
	if (Flow == EFuelFlow::Loading) return;
	LoadTarget = Target;
	Flow = EFuelFlow::Loading;
	LoadPhase = EFuelLoadPhase::WaitIndex;
	LoadWorldStep = 0;
	const float Now = (float)FPlatformTime::Seconds();
	LoadStartTime = Now;
	LoadPhaseStart = Now;
	LoadProgress = 0.02f;
	LoadShownProgress = 0.f;
	LoadAssetTotal = 0;
	LoadAssetLoaded = 0;
	LoadReadyFrames = 0;
	LoadStageText = TEXT("INDEXING GAME RESOURCES");
	LoadHandle.Reset();
	LoadHudTarget = Target;
	ResetEntryGate();
	PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD begin: target=%d world=%d"), (int32)Target, World ? 1 : 0);
}


// =====================================================================================================================
// P7 strict entry gate: resources loaded + rendering settled before the track / countdown may start
// =====================================================================================================================

// 函数：ResetEntryGate —— 清空 P7 门控快照、资源就绪标记、阶段、静默帧、稳定帧起点与日志计时 ──
void AFuelGameMode::ResetEntryGate()
{
	EntryGate = FFuelEntryGateStatus();
	bEntryResourcesReady = false;
	GateStage = 0;
	GateQuietFrames = 0;
	GateSettleFrame = 0;
	GateHardReadySince = 0.f;
	GateLogTimer = 0.f;
}

// 函数：QueryEntryGate —— 采集当前门控快照：世界是否已建、预取句柄是否完成、FAssetCompilingManager 剩余资产数、
//   编辑器下额外统计剩余网格/纹理编译数、GShaderCompilingManager 剩余作业、ShaderPipelineCache 剩余 PSO 预编译数、
//   IStreamingManager 等待中流送资源数，返回总阻塞数 ──
int32 AFuelGameMode::QueryEntryGate(FFuelEntryGateStatus& Out) const
{
	FFuelEntryGateStatus S;
	S.bWorldReady = (World != nullptr && Player != nullptr && World->IsWorldBuilt())
		|| (GarageScene != nullptr && bGarageSceneActive && Player != nullptr && GarageScene->IsBuilt());
	S.bPrefetchDone = !LoadHandle.IsValid() || LoadHandle->HasLoadCompleted();
	S.AssetJobs = FMath::Max(0, FAssetCompilingManager::Get().GetNumRemainingAssets());
	#if WITH_EDITOR
	// Editor-only compiling managers (StaticMeshCompiler.h / TextureCompiler.h are #if WITH_EDITOR); in a packaged
	// Shipping build those jobs are folded into FAssetCompilingManager above.
	S.MeshJobs = FMath::Max(0, FStaticMeshCompilingManager::Get().GetNumRemainingMeshes());
	S.TexJobs = FMath::Max(0, FTextureCompilingManager::Get().GetNumRemainingTextures());
#endif
	S.ShaderJobs = GShaderCompilingManager ? FMath::Max(0, GShaderCompilingManager->GetNumRemainingJobs()) : 0;
	S.PsoJobs = (int32)FShaderPipelineCache::NumPrecompilesRemaining();
	S.StreamWant = IStreamingManager::HasShutdown() ? 0 : FMath::Max(0, IStreamingManager::Get().GetNumWantingResources());
	Out = S;
	return S.Total();
}

// ----------------------------------------------------------------------------
// 函数：TickEntryGate —— P7 严格入场门控每帧泵送（bCountdownWarmup 仅影响日志标签 ENTRY(warmup)/LOAD）：
//   - 先 QueryEntryGate 更新 EntryGate；Stage 0a：硬条件未就绪（世界/预取/资产+着色器编译）时直接返回 false，阶段文本显示编译任务数，
//     每 2.5s 打印一次排空日志；
//   - Stage 0b：对流送中资源调用 StreamAllResources(0.15s) 限时强制 flush 并重新读取等待数；软阻塞 = PSO + 流送；连续 2 帧软阻塞
//     为零才进入渲染稳定阶段；若硬就绪后超过 20s 软阻塞仍未清（驱动异常等），作为安全阀忽略软阻塞直接进入稳定阶段（仅打警告日志）；
//   - Stage 1：要求渲染线程在资源清零后再完成 4 帧（GFrameCounterRenderThread 与 GateSettleFrame 比较），期间显示 RENDER SETTLE 帧数；
//     满足后打印通过日志并返回 true。
// ----------------------------------------------------------------------------
bool AFuelGameMode::TickEntryGate(float Dt, bool bCountdownWarmup)
{
	const float Now = (float)FPlatformTime::Seconds();
	const TCHAR* Tag = bCountdownWarmup ? TEXT("ENTRY(warmup)") : TEXT("LOAD");
	FFuelEntryGateStatus S;
	QueryEntryGate(S);
	EntryGate = S;
	GateLogTimer -= Dt;

	// ---- Stage 0a: hard blockers (world build / prefetch / asset + shader compilation) - never bypassed ----
	// ── Stage 0a：硬阻塞（世界构建 / 预取 / 资产与着色器编译）——永不放行绕过 ──
	if (!S.IsHardReady())
	{
		GateStage = 0;
		bEntryResourcesReady = false;
		GateQuietFrames = 0;
		GateHardReadySince = 0.f;
		LoadStageText = FString::Printf(TEXT("COMPILING SHADERS & ASSETS  //  %d JOBS"), S.Total());
		if (GateLogTimer <= 0.f)
		{
			GateLogTimer = 2.5f;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] %s gate drain: world=%d prefetch=%d asset=%d (mesh=%d tex=%d) shader=%d pso=%d stream=%d"), Tag, S.bWorldReady ? 1 : 0, S.bPrefetchDone ? 1 : 0, S.AssetJobs, S.MeshJobs, S.TexJobs, S.ShaderJobs, S.PsoJobs, S.StreamWant);
		}
		return false;
	}
	if (GateHardReadySince <= 0.f) GateHardReadySince = Now;

	// ---- Stage 0b: force-flush texture/mesh streaming (bounded per frame) and let PSO precache tasks finish ----
	// ── Stage 0b：强制 flush 纹理/网格流送（每帧至多 0.15s，保证加载界面仍能动画）并等 PSO 预缓存完成；软阻塞连续 2 帧为零或硬就绪超 20s 安全阀后进入下一阶段 ──
	int32 StreamBusy = S.StreamWant;
	if (StreamBusy > 0 && !IStreamingManager::HasShutdown())
	{
		// StreamAllResources: flush rendering commands + UpdateResourceStreaming(0, process everything) + block until
		// the requests are in flight/completed, bounded to 0.15 s so the loading screen keeps animating.
		StreamBusy = FMath::Max(0, IStreamingManager::Get().StreamAllResources(0.15f));
		StreamBusy = FMath::Max(StreamBusy, FMath::Max(0, IStreamingManager::Get().GetNumWantingResources()));
	}
	EntryGate.StreamWant = StreamBusy;
	const int32 Soft = S.PsoJobs + StreamBusy;
	const bool bSoftClear = (Soft == 0);
	// Safety valve: if PSO/streaming noise keeps re-arming itself for 20 s (e.g. a driver that never reports zero) we
	// stop waiting on it - hard resources are complete and the render settle still runs.
	const bool bSoftCap = !bSoftClear && GateStage == 0 && (Now - GateHardReadySince) > 20.f;

	if (GateStage == 0)
	{
		if (bSoftClear)
		{
			++GateQuietFrames;
			if (GateQuietFrames >= 2)
			{
				GateStage = 1;
				GateSettleFrame = GFrameCounter;
				bEntryResourcesReady = true;
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] %s gate: resources clear at %.2fs (asset=0 shader=0 pso=%d stream=%d) -> render settle from frame %llu"), Tag, Now - LoadStartTime, S.PsoJobs, StreamBusy, GateSettleFrame);
			}
		}
		else
		{
			GateQuietFrames = 0;
			if (bSoftCap)
			{
				GateStage = 1;
				GateSettleFrame = GFrameCounter;
				bEntryResourcesReady = true;
				UE_LOG(LogTemp, Warning, TEXT("[FuelRace] %s gate: soft blockers still busy after 20s (pso=%d stream=%d) - render settle on hard-ready"), Tag, S.PsoJobs, StreamBusy);
			}
		}
	}

	// ── Stage 1：资源清零后渲染线程必须再完成 4 帧，确保画面稳定后再进入玩法/倒计时 ──
	const int32 RenderSettleFrames = 4; // frames the render thread must complete AFTER the resources went clear
	if (GateStage == 1)
	{
		const int64 Rendered = (int64)GFrameCounterRenderThread - (int64)GateSettleFrame;
		if (GFrameCounterRenderThread >= GateSettleFrame + (uint64)RenderSettleFrames)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] %s gate passed at %.2fs (rendered %lld frames after clear; asset=%d shader=%d pso=%d stream=%d)"), Tag, Now - LoadStartTime, (long long)Rendered, S.AssetJobs, S.ShaderJobs, S.PsoJobs, StreamBusy);
			return true;
		}
		LoadStageText = FString::Printf(TEXT("RENDER SETTLE  //  FRAME %d / %d"), (int32)FMath::Clamp<int64>(Rendered, 0, RenderSettleFrames), RenderSettleFrames);
	}
	else
	{
		LoadStageText = bSoftClear ? FString(TEXT("FINALIZING RENDER PATH"))
			: FString::Printf(TEXT("STREAMING TEXTURES & PSO  //  %d JOBS"), Soft);
	}
	return false;
}

// ----------------------------------------------------------------------------
// 函数：TickLoading —— P5 加载管线状态机（Flow==Loading 时每帧调用）：
//   按 LoadPhase 分支：WaitIndex 等待资产注册表扫描完成（或超 3s 宽限）后进入 Prefetch；Prefetch 读取句柄进度映射到 5%..45%，
//   完成或 0.3s 宽限后进入 WorldBuild 与之重叠；WorldBuild 延迟生成 AFuelWorld(bManualBuild=true) 并在 0.20s 时间片内连续执行
//   构建步（Heavy 步耗时>0.20s 则让出下一帧），进度 45%..90%；SpawnActors 生成车辆演员（92%）；WaitReady 每帧 TickEntryGate
//   并检查最短 1.25s/3 帧/显示进度≥97% 可视条件后 FinishLoading。
//   最后把目标进度夹到 0..1，以 5.5/s 的速率平滑且单调地推向 LoadShownProgress（上限 0.985）。
// ----------------------------------------------------------------------------
void AFuelGameMode::TickLoading(float Dt)
{
	if (Flow != EFuelFlow::Loading) return;
	const float Now = (float)FPlatformTime::Seconds();
	const float PhaseElapsed = Now - LoadPhaseStart;
	float Target = LoadProgress;

	switch (LoadPhase)
	{
	// ── WaitIndex 阶段：等待资产注册表首次扫描结束（最长 3 秒），随后收集 /Game/FuelRace 下全部唯一包路径 ──
	case EFuelLoadPhase::WaitIndex:
	{
		Target = 0.03f;
		// ── P84-12：Garage 目标走独立室内车房：不扫描/预取全地图资源包，直接进入车房构建 ──
		if (LoadTarget == EFuelLoadTarget::Garage)
		{
			LoadAssetTotal = 0;
			LoadAssetLoaded = 0;
			LoadWorldStep = 0;
			LoadPhase = EFuelLoadPhase::WorldBuild;
			LoadPhaseStart = Now;
			LoadStageText = TEXT("BUILDING WORKSHOP");
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD garage target: indoor workshop only (skip map asset prefetch / world build)"));
			break;
		}
		// Asset registry discovery (first launch may still be scanning Content/); bounded wait.
		IAssetRegistry* Reg = IAssetRegistry::Get();
		const bool bIndexing = Reg && Reg->IsLoadingAssets();
		if (!bIndexing || PhaseElapsed > 3.0f)
		{
			// Enter Prefetch: request every game package asynchronously at high priority. The returned handle pins
			// the loaded packages (bManageActiveHandle) until FinishLoading(), so nothing can be GC'd while the
			// world build steps below still reference by path.
			TArray<FSoftObjectPath> Paths;
			if (Reg)
			{
				TArray<FAssetData> Assets;
				Reg->GetAssetsByPath(FName(TEXT("/Game/FuelRace")), Assets, true, false);
				TSet<FName> Seen;
				for (const FAssetData& A : Assets)
				{
					if (!A.PackageName.IsNone() && !Seen.Contains(A.PackageName))
					{
						Seen.Add(A.PackageName);
						Paths.Add(A.GetSoftObjectPath());
					}
				}
			}
			LoadAssetTotal = Paths.Num();
			LoadAssetLoaded = 0;
			if (Paths.Num() > 0)
			{
				// ── 以高优先级异步预取全部游戏包；bManageActiveHandle=true 让句柄钉住已加载包直到 FinishLoading，避免世界构建期间被 GC ──
				LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority, true, false, TEXT("FuelP5Preload"));
			}
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD prefetch: %d packages requested (handle=%d) after %.2fs index wait (t=%.2fs)"), Paths.Num(), LoadHandle.IsValid() ? 1 : 0, PhaseElapsed, Now - LoadStartTime);
			LoadPhase = EFuelLoadPhase::Prefetch;
			LoadPhaseStart = Now;
			LoadStageText = TEXT("PRELOADING TEXTURES, MESHES & AUDIO");
		}
		break;
	}
	// ── Prefetch 阶段：句柄进度映射到 5%..45%；完成（或宽限 0.30s）后切到 WorldBuild，让世界构建与后台包加载重叠 ──
	case EFuelLoadPhase::Prefetch:
	{
		const bool bHas = LoadHandle.IsValid();
		const float HP = bHas ? FMath::Clamp(LoadHandle->GetProgress(), 0.f, 1.f) : 1.f;
		LoadAssetLoaded = FMath::RoundToInt(HP * (float)LoadAssetTotal);
		Target = 0.05f + 0.40f * HP;
		if (!bHas || LoadHandle->HasLoadCompleted() || HP >= 0.999f)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD prefetch done: %d/%d packages in %.2fs (t=%.2fs)"), LoadAssetLoaded, LoadAssetTotal, PhaseElapsed, Now - LoadStartTime);
		}
		// P8: overlap the async package prefetch with the world build. As soon as the request is under way (short grace
		// period) the build steps start on the game thread while the loading threads keep streaming the remaining
		// packages; the strict entry gate still waits for prefetch completion + zero compile jobs before the countdown.
		if (!bHas || LoadHandle->HasLoadCompleted() || HP >= 0.999f || PhaseElapsed >= 0.30f)
		{
			LoadPhase = EFuelLoadPhase::WorldBuild;
			LoadPhaseStart = Now;
			LoadStageText = AFuelWorld::BuildStepName(0);
		}
		break;
	}
	// ── WorldBuild 阶段：首次进入时延迟生成 AFuelWorld 并置 bManualBuild 以免 BeginPlay 跑整体构建；每帧在 0.20s 时间片内连续执行构建步，重步独占一帧；进度 45%..90% ──
	case EFuelLoadPhase::WorldBuild:
	{
		// ── P84-12：Garage 目标：只生成/构建室内车房（不生成 AFuelWorld），隐藏并停 Tick 旧世界（若存在）──
		if (LoadTarget == EFuelLoadTarget::Garage)
		{
			if (!GarageScene)
			{
				FActorSpawnParameters GSp;
				GSp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				GarageScene = GetWorld()->SpawnActor<AFuelGarageScene>(AFuelGarageScene::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, GSp);
			}
			if (GarageScene && !GarageScene->IsBuilt()) GarageScene->BuildGarage();
			UpdateGarageSceneActivity(true);
			Target = 0.88f;
			LoadPhase = EFuelLoadPhase::SpawnActors;
			LoadStageText = TEXT("DEPLOYING VEHICLES");
			break;
		}
		if (!World)
		{
			// Deferred spawn so AFuelWorld::BeginPlay does not run the monolithic build; TickLoading drives the steps.
			AFuelWorld* W = GetWorld()->SpawnActorDeferred<AFuelWorld>(AFuelWorld::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (W)
			{
				W->bManualBuild = true;
				UGameplayStatics::FinishSpawningActor(W, FTransform::Identity);
				World = W;
			}
		}
		if (World && LoadWorldStep < AFuelWorld::NumBuildSteps())
		{
			// P8: run the cheap steps back-to-back inside one frame (0.20 s slice) instead of one step per frame.
			// One-step-per-frame spent ~12 loading frames on 12 steps, and each of those frames also has to service the
			// engine's async asset-compile queue, so the small steps were paying a full frame of wall time each.
			const double FrameStart = FPlatformTime::Seconds();
			while (World && LoadWorldStep < AFuelWorld::NumBuildSteps() && FPlatformTime::Seconds() - FrameStart < 0.20)
			{
				const int32 Step = LoadWorldStep;
				const double T0 = FPlatformTime::Seconds();
				LoadStageText = AFuelWorld::BuildStepName(Step);
				World->RunBuildStep(Step);
				const double T1 = FPlatformTime::Seconds();
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD build step %d/%d '%s' %.2fs (t=%.2fs)"), Step + 1, AFuelWorld::NumBuildSteps(), AFuelWorld::BuildStepName(Step), T1 - T0, T1 - LoadStartTime);
				++LoadWorldStep;
				if (T1 - T0 > 0.20) break; // heavy step (terrain / sea) gets its own frame
			}
		}
		Target = 0.45f + 0.45f * ((float)LoadWorldStep / (float)AFuelWorld::NumBuildSteps());
		if (World && LoadWorldStep >= AFuelWorld::NumBuildSteps())
		{
			LoadPhase = EFuelLoadPhase::SpawnActors;
			LoadStageText = TEXT("DEPLOYING VEHICLES");
		}
		break;
	}
	// ── SpawnActors 阶段：生成展厅演员（进度 92%），随后进入 WaitReady ──
	case EFuelLoadPhase::SpawnActors:
	{
		Target = 0.92f;
		if (LoadTarget == EFuelLoadTarget::Garage) SpawnGarageActors();
		else SpawnShowcaseActors();
		LoadPhase = EFuelLoadPhase::WaitReady;
		LoadPhaseStart = Now;
		LoadReadyFrames = 0;
		LoadStageText = TEXT("STREAMING TEXTURES & SHADERS");
		break;
	}
	// ── WaitReady 阶段：P7 严格就绪门控（无超时绕过），进度在 92%..100% 缓升；当 TickEntryGate 通过且已过 1.25s、至少 3 帧、显示进度≥97% 时调用 FinishLoading ──
	case EFuelLoadPhase::WaitReady:
	{
		// P7 strict ready gate: NO timeout bypass. The bar keeps its 92-100 % climb, but FinishLoading() only runs once
		// TickEntryGate() reports: world built + prefetch complete + zero asset-compile jobs + zero shader-compile jobs
		// + streaming/PSO drained + N frames actually rendered AFTER that (see TickEntryGate).
		++LoadReadyFrames;
		Target = 0.92f + 0.08f * FMath::Clamp(PhaseElapsed / 1.2f, 0.f, 1.f);
		const bool bGatePassed = TickEntryGate(Dt, false);
		const bool bVisualOk = PhaseElapsed >= 1.25f && LoadReadyFrames >= 3 && LoadShownProgress >= 0.97f;
		if (bGatePassed && bVisualOk)
		{
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD ready gate passed after %.2fs (world=1 asset=0 shader=0 stream=0, rendered frames settled)"), PhaseElapsed);
			FinishLoading();
			return;
		}
		break;
	}
	default: break;
	}

	// Smooth, monotonic progress: ease towards the phase target (never backwards).
	// ── 进度平滑：目标值夹到 0..1，按 5.5/s 速率向目标插值，LoadShownProgress 取历史最大值保证单调不回退（上限 0.985，完成时置 1）──
	LoadProgress = FMath::Clamp(Target, 0.f, 1.f);
	const float Rate = FMath::Clamp(Dt * 5.5f, 0.f, 1.f);
	LoadShownProgress = FMath::Max(LoadShownProgress, FMath::Lerp(LoadShownProgress, LoadProgress, Rate));
	LoadShownProgress = FMath::Clamp(LoadShownProgress, 0.f, 0.985f);
}

// ----------------------------------------------------------------------------
// 函数：FinishLoading —— 加载完成：释放预取句柄（世界已自持引用）、清空加载阶段、进度置 1，按加载目标分派到 StartFreeRide / 车库展厅 /
//   StartEvent(EventIndex)；若待办动作未能启动（流程仍为 Loading）则防御性提示并返回标题菜单。
// ----------------------------------------------------------------------------
void AFuelGameMode::FinishLoading()
{
	const EFuelLoadTarget Target = LoadTarget;
	LoadTarget = EFuelLoadTarget::None;
	LoadHandle.Reset(); // the built world holds its own references now; drop the preload pin
	LoadPhase = EFuelLoadPhase::None;
	LoadShownProgress = 1.f;
	const float Total = (float)FPlatformTime::Seconds() - LoadStartTime;
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD complete in %.2fs (packages=%d, world=%d, player=%d) -> target=%d"), Total, LoadAssetTotal, World ? 1 : 0, Player ? 1 : 0, (int32)Target);
	if (Target == EFuelLoadTarget::FreeRide)
	{
		StartFreeRide();
	}
	else if (Target == EFuelLoadTarget::Garage)
	{
		RootIndex = 2;
		ReturnToMenu(EFuelPage::Garage);
	}
	else
	{
		StartEvent(EventIndex);
	}
	if (Flow == EFuelFlow::Loading)
	{
		// Defensive: the pending action refused to start (should not happen once the world/player exist).
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] LOAD complete but pending action did not start; returning to title."));
		ReturnToMenu(EFuelPage::Root);
	}
}

// 函数：GetDriversTotal / GetAICount —— P72：赛事总车手数（玩家 + AI，夹 2..16；无存档回退默认 4）；AI 车数 = 总车手 - 1 ──
int32 AFuelGameMode::GetDriversTotal() const
{
	if (!Save) return FuelConst::DefaultDrivers;
	return FMath::Clamp(Save->DriversTotal, FuelConst::MinDrivers, FuelConst::MaxDrivers);
}

int32 AFuelGameMode::GetAICount() const
{
	return FMath::Max(0, GetDriversTotal() - 1);
}

// 函数：BuildAIDriverPlan —— P78：按 AI 车数生成分配计划。保证：
//   1) 车型轮转覆盖全部车系（优先最少使用/与上一台不同/首名与玩家不同），避免默认 4 车全是同一车型；
//   2) 所有车手（含玩家）车漆颜色全局不重复，按感知色差贪心挑最远色，避免近色/撞色；
//   3) 质感轮换且尽量不重复；(车型,颜色,质感) 组合必然不重复 ──
void AFuelGameMode::BuildAIDriverPlan()
{
	AIDriverPlan.Reset();
	const int32 AI = GetAICount();
	const int32 VCount = FFuelVehicles::Count();
	if (AI <= 0 || VCount <= 0) return;

	const int32 PlayerV = FMath::Clamp(GarageVehicle, 0, VCount - 1);
	const FVehicleSpec& PlayerSpec = FFuelVehicles::Get(PlayerV);
	const int32 PlayerC = FMath::Clamp(GarageColor, 0, FMath::Max(0, PlayerSpec.Colors.Num() - 1));
	const int32 PlayerFinish = Save ? FuelPaint::ClampFinish(Save->SelectedFinish) : 0;
	const int32 FinishCount = FMath::Max(1, FuelPaint::FinishCount());

	// 感知加权 RGB 距离（绿色权重最高、蓝色最低），用于全局撞色规避 ──
	auto ColorDist = [](const FLinearColor& A, const FLinearColor& B) -> float
	{
		const float DR = A.R - B.R, DG = A.G - B.G, DB = A.B - B.B;
		return FMath::Sqrt(0.30f * DR * DR + 0.59f * DG * DG + 0.11f * DB * DB);
	};
	TArray<FLinearColor> UsedColors;
	if (PlayerSpec.Colors.IsValidIndex(PlayerC)) UsedColors.Add(PlayerSpec.Colors[PlayerC]);

	TArray<int32> ModelUse; ModelUse.Init(0, VCount); ModelUse[PlayerV] = 1;
	TArray<int32> FinishUse; FinishUse.Init(0, FinishCount); FinishUse[PlayerFinish] = 1;
	int32 LastModel = PlayerV;
	int32 LastFinish = PlayerFinish;

	for (int32 i = 0; i < AI; ++i)
	{
		FAIDriverPlan Entry;

		// ── 1) 选车型：使用次数最少优先；避开上一台同车型；首名 AI 避开玩家车型 ──
		int32 PickV = 0;
		int32 BestVScore = -1000000;
		for (int32 v = 0; v < VCount; ++v)
		{
			const FVehicleSpec& Spec = FFuelVehicles::Get(v);
			if (Spec.Colors.Num() <= 0) continue;
			int32 Score = -ModelUse[v] * 1000;
			if (v == LastModel) Score -= 160;
			if (i == 0 && v != PlayerV) Score += 80;
			if (v == PlayerV) Score -= 20;
			if (Score > BestVScore) { BestVScore = Score; PickV = v; }
		}
		const FVehicleSpec& Spec = FFuelVehicles::Get(PickV);

		// ── 2) 选颜色：在全局已用颜色中取最小色差最大的色板项（含玩家，颜色严格不重复） ──
		int32 BestC = 0;
		float BestCScore = -1.f;
		for (int32 c = 0; c < Spec.Colors.Num(); ++c)
		{
			if (PickV == PlayerV && c == PlayerC) continue; // 玩家同车同色直接排除
			float MinD = 1e9f;
			for (const FLinearColor& UC : UsedColors) MinD = FMath::Min(MinD, ColorDist(Spec.Colors[c], UC));
			if (UsedColors.Num() == 0) MinD = 1.f;
			if (MinD > BestCScore) { BestCScore = MinD; BestC = c; }
		}

		// ── 3) 选质感：全局使用次数最少优先，避开上一台质感 ──
		int32 BestF = 0;
		int32 BestFScore = -1000000;
		for (int32 f = 0; f < FinishCount; ++f)
		{
			int32 Score = -FinishUse[f] * 100;
			if (f == LastFinish) Score -= 30;
			if (Score > BestFScore) { BestFScore = Score; BestF = f; }
		}

		Entry.Vehicle = PickV;
		Entry.Color = BestC;
		Entry.Finish = BestF;
		const int32 RosterIdx = i % GDriverRosterCount;
		Entry.Name = GDriverNames[RosterIdx];
		Entry.Skill = GDriverSkill[RosterIdx];
		AIDriverPlan.Add(Entry);

		UsedColors.Add(Spec.Colors[BestC]);
		++ModelUse[PickV];
		++FinishUse[BestF];
		LastModel = PickV;
		LastFinish = BestF;
		UE_LOG(LogTemp, Display, TEXT("[FR-P78] AI %02d %s: vehicle=%d(%s) color=%d(%s) finish=%d(%s)"),
			i, *Entry.Name, PickV, *Spec.Name, BestC, Spec.ColorNames.IsValidIndex(BestC) ? *Spec.ColorNames[BestC] : TEXT("?"), BestF, *FuelPaint::FinishName(BestF));
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-P78] Driver plan: total=%d AI=%d models=%d colors=%d (player vehicle=%d color=%d)"),
		GetDriversTotal(), AI, VCount, UsedColors.Num(), PlayerV, PlayerC);
}

// 函数：ResolvePlayerGridSlot —— P78：解析玩家发车位。存档 PlayerGridSlot=-1 时随机抽一个槽位；否则按选择的 0..N-1（P1..PN）夹取 ──
int32 AFuelGameMode::ResolvePlayerGridSlot(int32 TotalDrivers) const
{
	const int32 N = FMath::Clamp(TotalDrivers, FuelConst::MinDrivers, FuelConst::MaxDrivers);
	const int32 Saved = Save ? FMath::Clamp(Save->PlayerGridSlot, -1, N - 1) : 0;
	if (Saved >= 0) return Saved;
	return FMath::RandRange(0, N - 1);
}

// 函数：GetGridSlotTransform —— P78：两队（2 列）错落发车格。左列/右列横向 ±2.40m，每排后移 7.6m，
//   右列相对左列再错后 3.8m（前后错落不并排）；首车距起终点线 1.6m；最多 16 车（8 排）──
FTransform AFuelGameMode::GetGridSlotTransform(int32 Slot, int32 EventIdx) const
{
	const FVector CP0 = FFuelTracks::ControlPosCm(EventIdx, 0);
	const FVector D0 = FFuelTracks::ControlDir(EventIdx, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	const int32 S = FMath::Max(0, Slot);
	const int32 Row = S / 2;
	const int32 Col = S % 2;
	constexpr float LateralOffset = 240.f;
	constexpr float RowGap = 760.f;
	constexpr float Stagger = 380.f;
	constexpr float FirstBack = 160.f;
	const float Lateral = (Col == 0) ? -LateralOffset : LateralOffset;
	const float Back = FirstBack + Row * RowGap + Col * Stagger;
	const FVector Pos = CP0 - D0 * Back + R0 * Lateral;
	return FTransform(D0.Rotation(), Pos, FVector(1.f));
}

// 函数：SpawnAIVehicles —— P72：按总车手数生成 AI 车辆（去重计划见 BuildAIDriverPlan）。设为 AI 控制、隐藏、冻结、禁用 Tick，
//   并排放在展厅位置附近（不显示），待开赛时再由比赛逻辑激活 ──
void AFuelGameMode::SpawnAIVehicles()
{
	if (!GetWorld()) return;
	BuildAIDriverPlan();
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector ShowPos = GetShowcasePos();
	const FVector Forward = GetShowcaseForward();
	for (int32 i = 0; i < AIDriverPlan.Num(); ++i)
	{
		const FAIDriverPlan& Entry = AIDriverPlan[i];
		AFuelVehicle* V = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(0.f, 0.f, 20000.f), FRotator::ZeroRotator, Sp);
		if (!V) continue;
		V->SetAIControlled(true);
		V->ConfigureVehicle(Entry.Vehicle, Entry.Color, true, Entry.Name, Entry.Skill, SelectedEvent, Entry.Finish);
		V->SetShowroomMode(false);
		V->SetControlsEnabled(false);
		V->SetFrozen(true);
		V->SetActorHiddenInGame(true);
		V->SetActorTickEnabled(false);
		V->PlaceAtWorld(ShowPos + FVector(i * 900.f, -1500.f, 0.f), Forward, false);
		AIVehicles.Add(V);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-P72] AI vehicles spawned=%d (total drivers=%d)"), AIVehicles.Num(), GetDriversTotal());
}

// 函数：GetShowcasePos / GetShowcaseForward —— 展厅展位：由赛事 0 的起点位置沿其右方向偏移 27m、前向 1.5m 得到，朝向为起点方向 ──
FVector AFuelGameMode::GetShowcasePos() const
{
	// ── P84-12：室内车房激活时展位固定在车房中心地面 ──
	if (bGarageSceneActive && GarageScene) return FVector(0.f, 0.f, AFuelGarageScene::FloorZCm);
	const FVector H0 = FFuelTracks::ControlPosCm(0, 0);
	const FVector D0 = FFuelTracks::ControlDir(0, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	return H0 + R0 * 2700.f + D0 * 150.f;
}

FVector AFuelGameMode::GetShowcaseForward() const
{
	if (bGarageSceneActive && GarageScene) return FVector(1.f, 0.f, 0.f);
	return FFuelTracks::ControlDir(0, 0);
}

// ----------------------------------------------------------------------------
// 函数：ConfigureShowroom —— 配置展厅中的玩家车辆：非车库旋转模式时先从存档同步选中的车辆与颜色；取消隐藏、启用 Tick、关闭自动驾驶/
//   AI 控制/冻结；重新 ConfigureVehicle；P16：调用 ApplyGarageSetupToShowroom 实时预览已保存的调校滑杆与零件套件；放置到展位并
//   进入展厅模式（bGarageOrbit 决定是否自动旋转）；锁定控制；让首个 PlayerController 占有并设为视角目标。
// ----------------------------------------------------------------------------
void AFuelGameMode::ConfigureShowroom(bool bGarageOrbit)
{
	if (!Player) return;
	// ── P84-12：车库页确保独立室内车房已生成并构建（含自动巡游直接进入车库页的情况），再切换车房/世界显示 ──
	if (bGarageOrbit)
	{
		if (!GarageScene)
		{
			FActorSpawnParameters GSp;
			GSp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			GarageScene = GetWorld()->SpawnActor<AFuelGarageScene>(AFuelGarageScene::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, GSp);
		}
		if (GarageScene && !GarageScene->IsBuilt()) GarageScene->BuildGarage();
	}
	UpdateGarageSceneActivity(bGarageOrbit);
	if (!bGarageOrbit)
	{
		GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : GarageVehicle;
		GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : GarageColor;
	}
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetAutoPilot(false);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent, Save ? Save->SelectedFinish : 0);
	// P16: live-preview the saved tuning sliders + part pack (aero kit hides the roof kit / wing mesh).
	ApplyGarageSetupToShowroom();
	// ── P84-12：车房激活时车辆贴合车房地面 Z（不再采样地图地形），否则清除覆盖、照常贴地 ──
	Player->SetShowroomGroundZ(bGarageSceneActive ? AFuelGarageScene::FloorZCm : -1e9f);
	Player->PlaceAtWorld(GetShowcasePos(), GetShowcaseForward(), true);
	Player->SetShowroomMode(true, bGarageOrbit);
	Player->SetControlsEnabled(false);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
}

// 函数：PlayUISound —— P62：统一委托 FuelAudio::Play2D（弱引用缓存加载 /Game/FuelRace/Audio/<名>，音量自动乘全局主音量×音效音量）──
void AFuelGameMode::PlayUISound(const TCHAR* SoundName, float Volume)
{
	// 保留 SoundCache 以维持原有接口语义（仍记录已加载音效），实际播放走 FuelAudio 的全局混音
	const FString Key(SoundName);
	if (!SoundCache.Contains(Key))
	{
		if (USoundBase* S = FuelAudio::Get(SoundName)) SoundCache.Add(Key, S);
	}
	FuelAudio::Play2D(GetWorld(), SoundName, Volume);
}

// 函数：ShowBanner / SaveProfile —— 设置横幅标题/副标题/时长（至少 0.1s）/颜色并把剩余时间重置为时长；SaveProfile 把存档写入当前槽 ──
void AFuelGameMode::ShowBanner(const FString& Title, const FString& Sub, float Duration, FLinearColor Color)
{
	BannerTitle = Title;
	BannerSub = Sub;
	BannerDuration = FMath::Max(0.1f, Duration);
	BannerTime = BannerDuration;
	BannerColor = Color;
}

void AFuelGameMode::SaveProfile()
{
	if (Save) UGameplayStatics::SaveGameToSlot(Save, SaveSlotName, 0);
}

// 函数：GetNextControlForSeq / GetCheckpointTotal —— 进度序号 Seq 对应的下一个控制点（开放赛段取门控制表 GateControls[Seq]，
//   闭环取 (Seq+1)%N）；检查点总数（开放=门数，闭环=控制点数-1 且至少 1）──
int32 AFuelGameMode::GetNextControlForSeq(int32 Seq) const
{
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	if (Def.bOpen && Def.GateControls.Num() > 0)
	{
		return Def.GateControls[FMath::Clamp(Seq, 0, Def.GateControls.Num() - 1)];
	}
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());
	return (Seq + 1) % N;
}

int32 AFuelGameMode::GetCheckpointTotal() const
{
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	if (Def.bOpen && Def.GateControls.Num() > 0) return Def.GateControls.Num();
	return FMath::Max(1, Def.ControlMeters.Num() - 1);
}

// ----------------------------------------------------------------------------
// 函数：ReturnToMenu —— 返回菜单页：切 Flow=Menu、设 Page、清暂停索引/横幅/GO 闪光/逆行计时；所有 AI 车关闭自动驾驶、锁控制、冻结、隐藏、
//   停 Tick；世界侧清除检查点标记、恢复晴天、隐藏缓存，并按页面显示或隐藏路线（赛事/地点页显示当前赛事路线）；
//   车库页同步存档选车/色并 ConfigureShowroom(true) 旋转展示；赛事/地点页对齐 EventIndex（地点页按 LocationEventAt 选该地区首场）并配展车；
//   其他页面普通展厅配置。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：AFuelGameMode::DestroyRaceScene（P71-2）—— 退出赛事/自由驾驶回菜单时销毁整套已构建的比赛场景：
//   1) 记录销毁前指标（Actor 数 / UObject 数 / 物理内存 MB / 时刻）；
//   2) 控制器脱离被销毁车辆（UnPossess + 视角切回控制器自身），避免野指针视角；
//   3) 玩家车：先 StopAllAudio 停循环音频再 Destroy；
//   4) 全部 AI 车：StopAllAudio 后 Destroy，清空数组；
//   5) 销毁 QA 专用沙盒 Actor / 全景相机 / 抛射特写相机；
//   6) 销毁 AFuelWorld（其 EndPlay 清世界内地图 Actor/引擎 Actor/组件/粒子池/MPC/音频）；
//   7) 复位赛事运行态、结算态、自由驾驶/冲刺态、门控状态与 P5 加载管线，保证再次进入从干净状态重建。
// 说明：重复调用安全（各引用判空）；半加载状态下调用也能把残留 World/Player/句柄清掉。
// ----------------------------------------------------------------------------
void AFuelGameMode::DestroyRaceScene()
{
	// ── 销毁前指标快照 ──
	const double T0 = FPlatformTime::Seconds();
	auto CountWorldActors = [this]() { int32 N = 0; if (UWorld* W = GetWorld()) { for (TActorIterator<AActor> It(W); It; ++It) ++N; } return N; };
	const int32 PreActors = CountWorldActors();
	const int32 PreObjects = GUObjectArray.GetObjectArrayNum();
	const float PreMemMB = FPlatformMemory::GetStats().UsedPhysical / 1048576.f;

	// 1) 控制器：脱离被销毁车辆，视角切回控制器自身，防止残留指向已销毁 Pawn 的 ViewTarget ──
	if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (PC->GetPawn()) PC->UnPossess();
		PC->SetViewTarget(PC);
	}

	// 2) 玩家车：先停音频再销毁 ──
	if (Player)
	{
		Player->StopAllAudio();
		Player->Destroy();
		Player = nullptr;
	}

	// 3) AI 车：逐台停音频并销毁，清空数组 ──
	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->StopAllAudio();
		AI->Destroy();
	}
	AIVehicles.Reset();
	// P72：AI 分配计划随场景一并清空；再次进入赛事时 SpawnAIVehicles 重建 ──
	AIDriverPlan.Reset();

	// 4) QA 专用独立 Actor：沙盒引擎 / 全景相机 / 抛射特写相机 ──
	if (SandboxActor) { SandboxActor->Destroy(); SandboxActor = nullptr; }
	if (OverviewCam) { OverviewCam->Destroy(); OverviewCam = nullptr; }
	if (SprayCam) { SprayCam->Destroy(); SprayCam = nullptr; }

	// 5) 世界 Actor：EndPlay 内销毁地图 Actor/引擎 Actor、清组件/粒子池/MPC/音频 ──
	if (World)
	{
		World->Destroy();
		World = nullptr;
	}
	// ── P84-12：车房 Actor 随场景一并销毁（下次进车库页再按需构建）──
	if (GarageScene)
	{
		GarageScene->Destroy();
		GarageScene = nullptr;
	}
	bGarageSceneActive = false;

	// 6) 复位赛事运行态 ──
	CountdownTime = 0.f;
	CountdownInt = 3;
	RaceTime = 0.f;
	GoFlash = 0.f;
	WrongWayTime = 0.f;
	WrongWaySfxTimer = 0.f;
	FreeRideCaches = 0;
	FreeRideWeatherIdx = 0;
	Copilot = FFuelCopilotState();
	LastAnnouncedWeather = EFuelWeather::Clear;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	BannerTitle.Reset();
	BannerSub.Reset();
	LastCountdownBeep = 0;
	RaceElapsedForAI = 0.f;

	// 7) 复位结算 / 分段 / 冲刺态 ──
	LastResultTime = 0.f;
	LastResultPlace = 1;
	LastResultMedal = 0;
	LastResultReward = 0.f;
	LastResultPrevBest = -1.f;
	bLastNewBest = false;
	ResultNames.Reset(); ResultTimes.Reset(); ResultFinished.Reset();
	ResultVehicles.Reset(); ResultIsPlayer.Reset();
	LastStageSplits.Reset(); LastStageDeltas.Reset();
	LastResultNewBests = 0;
	LastResultLocalRank = 0;
	bSprintActive = false;
	SprintTimeLeft = 0.f;
	SprintStartCaches = 0;
	StageStartRaceTime = 0.f;
	CarContactCooldown = 0.f;

	// 8) 复位门控与 P5 加载管线 ──
	ResetEntryGate();
	bCountdownArmed = false;
	bEntryResourcesReady = false;
	LoadTarget = EFuelLoadTarget::None;
	LoadPhase = EFuelLoadPhase::None;
	LoadWorldStep = 0;
	LoadProgress = 0.f;
	LoadShownProgress = 0.f;
	LoadAssetTotal = 0;
	LoadAssetLoaded = 0;
	LoadReadyFrames = 0;
	LoadStageText.Reset();
	LoadHandle.Reset();
	LoadHudTarget = EFuelLoadTarget::None;
	bAutoPadActive = false;

	// P71: 在帧末安全点请求一次完整 GC，立即回收待删除的 Actor/Component/MID/纹理引用（InTick 中同步 CollectGarbage 会打断 tick 队列，必须用 ForceGarbageCollection）
	if (GEngine) GEngine->ForceGarbageCollection(true);

	// ── 销毁后指标与耗时日志 ──
	const int32 PostActors = CountWorldActors();
	const int32 PostObjects = GUObjectArray.GetObjectArrayNum();
	const float PostMemMB = FPlatformMemory::GetStats().UsedPhysical / 1048576.f;
	const double ElapsedMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	UE_LOG(LogTemp, Display,
		TEXT("[FR-EXITQA] Scene destroyed: actors %d->%d, objs %d->%d, mem %.1f->%.1f MB, %.1f ms"),
		PreActors, PostActors, PreObjects, PostObjects, PreMemMB, PostMemMB, ElapsedMs);
	// P71: 下一帧（帧末 GC 之后）再打一条回收后指标，确认内存/对象数确实回落
	if (UWorld* TW = GetWorld())
	{
		TW->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, PreActors, PreObjects, PreMemMB]()
		{
			UWorld* W2 = GetWorld();
			if (!W2) return;
			int32 N = 0;
			for (TActorIterator<AActor> It(W2); It; ++It) ++N;
			UE_LOG(LogTemp, Display, TEXT("[FR-EXITQA] post-GC: actors=%d objs=%d mem=%.1f MB (pre: actors=%d objs=%d mem=%.1f MB)"),
				N, GUObjectArray.GetObjectArrayNum(), FPlatformMemory::GetStats().UsedPhysical / 1048576.f, PreActors, PreObjects, PreMemMB);
		}));
	}
}

// 函数：AFuelGameMode::ExitEventToMenu（P71-2）—— 退出赛事/自由驾驶回菜单的统一出口：先销毁场景，再走原有 ReturnToMenu 切页/配置菜单 ──
void AFuelGameMode::ExitEventToMenu(EFuelPage InPage)
{
	DestroyRaceScene();
	ReturnToMenu(InPage);
}

void AFuelGameMode::ReturnToMenu(EFuelPage InPage)
{
	Flow = EFuelFlow::Menu;
	Page = InPage;
	PauseIndex = 0;
	BannerTime = 0.f;
	BannerDuration = 0.f;
	GoFlash = 0.f;
	WrongWayTime = 0.f;
	for (AFuelVehicle* AI : AIVehicles)
	{
		if (!AI) continue;
		AI->SetAutoPilot(false);
		AI->SetControlsEnabled(false);
		AI->SetFrozen(true);
		AI->SetShowroomMode(false);
		AI->SetActorHiddenInGame(true);
		AI->SetActorTickEnabled(false);
	}
	if (World)
	{
		World->SetCheckpointMarker(0, 0, false);
		World->SetWeather(EFuelWeather::Clear, true);
		World->SetCachesVisible(false);
		World->ShowRoute((InPage == EFuelPage::Events || InPage == EFuelPage::Locations) ? EventIndex : -1);
	}
	if (InPage == EFuelPage::Garage)
	{
		GarageVehicle = Save ? FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1) : 0;
		GarageColor = Save ? FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1) : 0;
		// QA hook: FR_QA_VEH=<idx> forces the showroom vehicle (P86 pack car inspection)
		const FString QaVeh = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_VEH"));
		if (!QaVeh.IsEmpty()) { GarageVehicle = FMath::Clamp(FCString::Atoi(*QaVeh), 0, FFuelVehicles::Count() - 1); GarageColor = 0; }
		ConfigureShowroom(true);
	}
	else if (InPage == EFuelPage::Events || InPage == EFuelPage::Locations)
	{
		if (InPage == EFuelPage::Locations)
		{
			LocationIndex = LocationOfEvent(FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1));
			EventIndex = LocationEventAt(LocationIndex, 0);
		}
		else
		{
			EventIndex = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
		}
		ConfigureShowroom(false);
	}
	else
	{
		ConfigureShowroom(false);
	}
}