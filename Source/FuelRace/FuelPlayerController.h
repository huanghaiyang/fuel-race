// ============================================================================
// 文件：FuelPlayerController.h
// 所属模块：输入 / HUD 绘制入口（玩家控制器与 HUD 类声明）
// 文件职责：
//   - FLegendEntry：屏幕底部按键图例的一项（Cap 为键帽文字/手柄按键符号，Label 为动作说明）。
//   - AFuelPlayerController（继承 APlayerController）：玩家控制器。对外公开：构造/BeginPlay/PlayerTick（输入处理见 FuelPlayerInput.cpp，
//     手柄逻辑见 FuelGamepad）、DrawFuelHUD（HUD 主绘制入口，按流程分派到各 Draw* 页面函数）、两个开发控制台命令（FuelCell 把玩家车传送
//     到 100m 的 QA 网格单元如 `FuelCell Q10 90`，FuelGrid 显示/隐藏网格与标签）、bUsingGamepad（最近使用的输入设备是否为手柄，影响 HUD
//     按键提示）、SmoothedFPS/SmoothedFrameMs（平滑帧率/帧耗时读数，选项页显示）、GetGamepad。
//     私有：手柄反馈状态 UpdatePadFeedback（震动强度、减震器冲击脉冲与滞空/检查点事件）、DrawLegend（底部按键图例玻璃胶囊）、以及
//     P5/P15/P16 的整套 HUD 页面绘制函数：DrawTitleBackdrop（无世界时的程序化标题背景）、DrawLoading（资源加载界面）、DrawMenuBackdrop、
//     DrawRoot、DrawEvents、DrawLocations、DrawCelestial、DrawGarage、DrawTune、DrawParts、DrawEventEnv、DrawOptions、DrawRaceHud、
//     DrawFreeRideHud、DrawPause、DrawResults、DrawMinimap、DrawSpeedo、DrawCountdown、DrawBanner（实现分别在 FuelHudScreens.cpp /
//     FuelHudRace.cpp / FuelHudGarage.cpp / FuelHudInternal.h）；震动记账字段（低/高频马达、脉冲、上一帧滞空与前进速度、上次检查点闪光）。
//   - AFuelHUD（继承 AHUD）：在 DrawHUD 中把 Canvas 转交给 AFuelPlayerController::DrawFuelHUD。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "FuelGamepad.h"
#include "FuelDevMode.h"
#include "FuelPlayerController.generated.h"

class AFuelGameMode;
class UCanvas;
struct FFuelHudPainter;

/** One entry of a bottom-of-screen control legend (keycap / Xbox glyph + action label). */
// ── 结构体 FLegendEntry：底部按键图例的一项（Cap 键帽文本、Label 本地化动作标签）──
struct FLegendEntry
{
	FString Cap;
	FString Label;
};

UCLASS()
// ── 类 AFuelPlayerController：玩家控制器——输入处理（FuelPlayerInput.cpp）+ 真实 XInput 手柄（FuelGamepad）+ 全部 UCanvas HUD 绘制分派 ──
class FUELRACE_API AFuelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AFuelPlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PlayerTick(float DeltaTime) override;
	// 函数：DrawFuelHUD —— HUD 绘制总入口：按游戏流程（Menu/Loading/Countdown/Racing/Paused/Results/FreeRide）与菜单页面分派到各 Draw* 函数（实现见 FuelPlayerController.cpp）──
	void DrawFuelHUD(UCanvas* InCanvas);

	// ---- Dev console helpers (non-shipping QA; the grid matrix is laid out as 100 m cells A1..S20) ----
	/** Teleport the player car onto a QA-grid cell, e.g. `FuelCell Q10` or `FuelCell Q10 90` (heading override, degrees). */
	UFUNCTION(Exec)
	// 函数：FuelCell（Exec 控制台命令）—— 开发用：把玩家车传送到 QA 网格单元（100m 网格 A1..S20，如 `FuelCell Q10`），可选朝向角覆盖 ──
	void FuelCell(const FString& CellName, float YawDeg = 0.f);
	/** Show / hide the dev QA grid matrix and its cell labels: `FuelGrid 0` / `FuelGrid 1`. */
	UFUNCTION(Exec)
	// 函数：FuelGrid（Exec 控制台命令）—— 开发用：显示/隐藏 QA 网格矩阵与单元标签（`FuelGrid 0` 隐藏）──
	void FuelGrid(int32 Show = 1);

	// ---- P90 developer mode: free-roam camera + issue markers persisted to JSON (non-shipping) ----
	/** Toggle / set developer free-roam mode: `FuelDev` toggles, `FuelDev 1` enters, `FuelDev 0` exits. */
	UFUNCTION(Exec)
	// 函数：FuelDev（Exec 控制台命令）—— 开发者模式开关：`FuelDev` 切换，`FuelDev 1` 进入自由视角，`FuelDev 0` 退出 ──
	void FuelDev(int32 Enable = -1);
	/** Set free-camera speed in metres per second (5..3000): `FuelDevSpeed 200`. */
	UFUNCTION(Exec)
	void FuelDevSpeed(float MetersPerSec);
	/** Drop an issue marker at the current view crosshair with a note: `FuelDevMark 贴图接缝`. */
	UFUNCTION(Exec)
	void FuelDevMark(const FString& Note);
	/** Focus an existing marker (teleports the free camera to its saved pose): `FuelDevGoto 3`. */
	UFUNCTION(Exec)
	void FuelDevGoto(int32 MarkerId);
	/** Delete all issue markers and save. */
	UFUNCTION(Exec)
	void FuelDevClear();
	/** Log every saved issue marker. */
	UFUNCTION(Exec)
	void FuelDevList();

	// ── 开发者模式公开状态/接口（HUD 与 AutoMode=36 自动化 QA 使用；实现见 FuelDevMode.cpp）──
	bool bDevMode = false;
	bool IsDevModeActive() const { return bDevMode; }
	int32 GetDevMarkerCount() const { return DevMarkers.Num(); }
	const FString& GetDevDataFile() const { return DevDataFile; }
	const TArray<FFuelDevMarker>& GetDevMarkers() const { return DevMarkers; }
	int32 GetDevSelectedMarker() const { return DevSelectedMarker; }
	int32 GetDevCategoryIndex() const { return DevCategoryIndex; }
	bool GetDevShowMarkers() const { return bDevShowMarkers; }
	float GetDevSpeedMps() const { return DevSpeedMps; }
	FVector GetDevCamLoc() const { return DevCamLoc; }
	FRotator GetDevCamRot() const { return DevCamRot; }
	/** Synthetic free-camera input for automated QA: Fwd/Right/Up in [-1,1], yaw/pitch rates in deg/s. */
	void DevSetSyntheticInput(float Fwd, float Right, float Up, float YawRate, float PitchRate);
	void LoadDevData();
	void SaveDevData(bool bLog);

	/** True while the XInput gamepad was the last device used (HUD switches its button prompts accordingly). */
	// ── 最近一次输入设备是否为手柄（HUD 据此切换键鼠/手柄按键提示）；以下为选项页显示的平滑帧率与帧耗时读数 ──
	bool bUsingGamepad = false;
	/** Smoothed frame-rate / frame-time readout shown on the options page. */
	float SmoothedFPS = 60.f;
	float SmoothedFrameMs = 16.6f;
	const FFuelGamepad& GetGamepad() const { return Pad; }

private:
	// ── 手柄状态对象（XInput 轮询/死区/震动）；UpdatePadFeedback 每帧更新震动与冲击脉冲；DrawLegend 绘制底部按键图例 ──
	FFuelGamepad Pad;
	void UpdatePadFeedback(float Dt);
	void DrawLegend(const FFuelHudPainter& P, float X, float Y, const TArray<FLegendEntry>& Items, bool bLastPrimary = false) const;

	// P5: procedural, asset-free title backdrop drawn while GM->World is still nullptr (the title menu no
	// longer builds the 3D world), plus the resource loading screen (EFuelFlow::Loading).
	// ── P5/P15：纯 Canvas 菜单与加载页绘制函数：无世界时的程序化标题背景 + 加载界面 + 菜单压暗底 + 主菜单/赛事/地点/天体/车库 ──
	void DrawTitleBackdrop(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawLoading(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawMenuBackdrop(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawRoot(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawEvents(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawLocations(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawCelestial(FFuelHudPainter& P, AFuelGameMode* GM);
	// ── P16：车库调校工坊(DrawTune)、零件箱(DrawParts)、赛前环境设置(DrawEventEnv)、选项(DrawOptions) 界面绘制 ──
	void DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM);
	// P16: garage tuning workshop / parts bin / pre-event environment setup screens
	void DrawTune(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawParts(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawEventEnv(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawOptions(FFuelHudPainter& P, AFuelGameMode* GM);
	// ── 实机阶段绘制：比赛 HUD、自由驾驶 HUD、暂停、结算、小地图、速度表、倒计时、横幅 ──
	void DrawRaceHud(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawFreeRideHud(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawPause(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawResults(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawMinimap(FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float Size, bool bFreeRide);
	// P59 领航系统路书面板：Forza 风格右侧信息柱（X0/Y0 为面板左上角：比赛与自由驾驶都贴在右上天气卡下方右侧）
	void DrawCopilotPanel(FFuelHudPainter& P, AFuelGameMode* GM, float X0, float Y0);
	void DrawSpeedo(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawCountdown(FFuelHudPainter& P, AFuelGameMode* GM);
	void DrawBanner(FFuelHudPainter& P, AFuelGameMode* GM);
	// P90：开发者模式 HUD 叠加层（准星、世界内标记、顶部信息面板、选中标记详情卡、底部按键提示与 Toast；实现见 FuelHudDev.cpp）
	void DrawDevOverlay(FFuelHudPainter& P, AFuelGameMode* GM);

	// ---- P90 开发者模式运行状态（自由相机、标记、提示、落盘）----
	// ── 自由相机实体（ACameraActor）与位姿/速度；DevLastCam* 用于落盘 lastCamera ──
	TWeakObjectPtr<AActor> DevCamActor;
	FVector DevCamLoc = FVector::ZeroVector;
	FVector DevCamVel = FVector::ZeroVector;
	FRotator DevCamRot = FRotator::ZeroRotator;
	FVector DevLastCamLoc = FVector::ZeroVector;
	FRotator DevLastCamRot = FRotator::ZeroRotator;
	// ── 标记与设置：DevNextMarkerId 单调递增；DevSelectedMarker 为 0 表示无选中 ──
	TArray<FFuelDevMarker> DevMarkers;
	int32 DevNextMarkerId = 1;
	int32 DevSelectedMarker = 0;
	int32 DevCategoryIndex = 0;
	bool bDevShowMarkers = true;
	float DevSpeedMps = 100.f;
	float DevSaveAccum = 0.f;
	bool bDevDataLoaded = false;
	FString DevDataFile;
	// ── Toast 提示与 QA 合成输入 ──
	FString DevToastText;
	double DevToastUntil = 0.0;
	float DevQAForward = 0.f, DevQARight = 0.f, DevQAUp = 0.f;
	float DevQAYawRate = 0.f, DevQAPitchRate = 0.f;
	// ── 开发者模式内部实现（FuelDevMode.cpp）──
	const FString& ResolveDevDataFile();
	void DevToast(const FString& Text, float Seconds = 2.4f);
	bool EnterDevMode();
	void ExitDevMode();
	int32 AddDevMarkerAtView(const FVector& ViewLoc, const FRotator& ViewRot, const FString& Note);
	int32 AddDevMarker(const FString& Note);
	bool DevDeleteSelectedMarker();
	bool DevFocusMarker(FFuelDevMarker& Marker);
	void DevCycleMarker(int32 Dir);
	void TickDevMode(float Dt);

	// Rumble bookkeeping
	// ── 震动记账：低/高频马达当前强度与冲击脉冲、上一帧滞空时间与前进速度（检测起飞/落地）、上次检查点闪光（检测通过检查点）──
	float RumbleLow = 0.f;
	float RumbleHigh = 0.f;
	float RumbleImpulseLow = 0.f;
	float RumbleImpulseHigh = 0.f;
	float PrevAirTime = 0.f;
	float PrevFwdSpeed = 0.f;
	float LastCheckpointFlash = 0.f;
	// ── P72：顶部赛事进度轨 1Hz 缓存——进度比例/检查点序号/上次刷新时刻；进度轨不每帧重算，每秒刷新一次（序号跳变立即刷新）──
	float HudRaceProgressFrac = 0.f;
	int32 HudRaceProgressSeq = -1;
	double HudRaceProgressStamp = -100.0;
};

UCLASS()
// ── 类 AFuelHUD：引擎 HUD，DrawHUD 中调用 AFuelPlayerController::DrawFuelHUD 完成全部即时绘制 ──
class FUELRACE_API AFuelHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};