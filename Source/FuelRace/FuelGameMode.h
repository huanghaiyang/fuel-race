#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FuelTypes.h"
#include "FuelGamepad.h"
#include "FuelGameMode.generated.h"

class AFuelVehicle;
class AFuelWorld;
class AFuelSandboxActor;
class UFuelSaveGame;
class USoundBase;
struct FStreamableHandle;

// P7 strict entry gate snapshot: every async job that still blocks entering play (asset compile, shader compile,
// PSO precache, texture/mesh streaming requests) plus world / prefetch state. Hard jobs (asset + shader compilation,
// world, prefetch) are NEVER bypassed; soft jobs (PSO precache + streaming) are flushed actively with StreamAllResources.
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
	int32 HardJobs() const { return AssetJobs + ShaderJobs; }
	int32 SoftJobs() const { return PsoJobs + StreamWant; }
	int32 Total() const { return HardJobs() + SoftJobs(); }
	bool IsHardReady() const { return bWorldReady && bPrefetchDone && HardJobs() == 0; }
};

UENUM(BlueprintType)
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
class FUELRACE_API AFuelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFuelGameMode();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// Flow and menu state (read by HUD/controller)
	EFuelFlow Flow = EFuelFlow::Menu;
	EFuelPage Page = EFuelPage::Root;
	int32 RootIndex = 0;
	int32 LocationIndex = 0;
	int32 EventIndex = 0;
	// P2: two-step menu — pick the region (location) first, then the event inside it.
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
	int32 OptionsIndex = 0;
	int32 OptionsScroll = 0; // first visible row of the scrolling options list
	bool bOptionsFromPause = false;

	// Race timing
	float CountdownTime = 0.f;
	int32 CountdownInt = 3;
	float RaceTime = 0.f;
	float GoFlash = 0.f;
	float WrongWayTime = 0.f;
	int32 FreeRideCaches = 0;
	int32 FreeRideWeatherIdx = 0;
	// Last weather the HUD/banner announced (auto weather shifts from the 24h timetable show a front-arrival banner).
	EFuelWeather LastAnnouncedWeather = EFuelWeather::Clear;

	// Banner
	float BannerTime = 0.f;
	float BannerDuration = 0.f;
	FString BannerTitle;
	FString BannerSub;
	FLinearColor BannerColor = FLinearColor(1.f, 0.3f, 0.04f);

	// Results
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
	TArray<float> LastStageSplits;   // split time per Sinai stage of the current / last run (-1 = not reached)
	TArray<float> LastStageDeltas;   // signed delta vs personal best per stage (+ slower)
	int32 LastResultNewBests = 0;    // stage bests + overall best broken in the last run
	int32 LastResultLocalRank = 0;   // 1-based rank of the last finish time in Save->TopTimes (0 = outside top 5)
	bool bSprintActive = false;
	float SprintTimeLeft = 0.f;
	int32 SprintStartCaches = 0;
	int32 GarageUpgradeSlot = 0;     // 0 engine, 1 tyres, 2 nitro
	float StageStartRaceTime = 0.f;
	float CarContactCooldown = 0.f;

	// ---- P16: garage tuning workshop / parts bin / pre-event environment setup ----
	int32 TuneSlider = 0;            // selected tuning slider (FuelTune::ESlider)
	int32 PartsSlot = 0;             // selected part slot (FuelParts::ESlot)
	int32 EnvRow = 0;                // selected row on the Event Setup screen (0 TIME, 1 WEATHER, 2 CLOUDS, 3 WIND, 4 TORNADO, 5 RESET, 6 START)
	/** Decoded physical tuning of Vehicle from the saved sliders (+ equipped aero pack). */
	FVehicleTuning GetTuningFor(int32 Vehicle) const;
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
	FFuelEventEnv BuildEventEnv() const;
	/** Event's signature start hour (08:24 morning for the Sinai rally, sunrise / noon / golden hour for the others). */
	float GetEventDefaultHour(int32 EventIdx) const;
	/** Event Setup rows: 0 TIME, 1 WEATHER, 2 CLOUDS, 3 WIND, 4 TORNADO, 5 TIME SPEED, 6 RESET, 7 START. */
	static int32 EnvRowCount() { return 8; }
	/** Left/right on a row (Dir = -1 / +1). First edit switches the setup to the custom override. */
	void AdjustEnvRow(int32 Row, int32 Dir);
	/** Confirm on a row: cycle the value (rows 0..5), reset to the event signature (row 6) or start the event (row 7). */
	void ConfirmEnvRow(int32 Row);
	/** Push the saved Event Setup to the world (live menu preview / before the countdown). */
	void ApplyEventEnvPreview(bool bInstant);
	/** Page-specific keys: 0 = T (Tune workshop from Garage / Event Setup from Events), 1 = P (Parts bin),
	 *  2 = Tab (cycle preset / option), 3 = R (reset tuning / reset environment). */
	void MenuAuxKey(int32 Key);

	float GetDifficultyScale() const;
	int32 GetUpgradeLevel(int32 Vehicle, int32 Slot) const;
	int32 GetUpgradeCost(int32 Level) const;
	void CycleUpgradeSlot(int32 Dir);
	/** Buy the next level of the selected upgrade for the garage vehicle (uses Credits). */
	bool TryBuyUpgrade(int32 Slot = -1);
	/** P1: start a 90 s free-ride sprint (most fuel caches collected wins, best saved to the profile). */
	void StartFreeRideSprint();

	// Core actors
	UPROPERTY() TObjectPtr<AFuelWorld> World;
	UPROPERTY() TObjectPtr<AFuelVehicle> Player;
	UPROPERTY() TArray<TObjectPtr<AFuelVehicle>> AIVehicles;
	UPROPERTY() TObjectPtr<UFuelSaveGame> Save;
	UPROPERTY() TMap<FString, TObjectPtr<USoundBase>> SoundCache;

	// API used by controller / vehicles
	void MenuInput(int32 DX, int32 DY, bool bConfirm, bool bBack);
	void StartEvent(int32 EventIdx);
	void StartFreeRide();
	void ReturnToMenu(EFuelPage InPage);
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
	bool GetNearestCacheInfo(FVector& OutPos, float& OutDistM) const;
	FString GetRootLabel(int32 Index) const;
	FString GetPauseLabel(int32 Index) const;
	float GetCurrentLapTime() const { return RaceTime; }
	FVector GetShowcasePos() const;
	FVector GetShowcaseForward() const;

	UPROPERTY() TObjectPtr<AFuelSandboxActor> SandboxActor;

	// ---- P5: deferred world load + resource loading pipeline (the title menu runs with NO world spawned) --------
	// Interactive boot: BeginPlay only builds the 2D title/menus. When the player commits to play (event confirmed,
	// free ride, garage showcase) BeginLoading() runs: asset-registry index -> async prefetch of every game package
	// (FStreamableManager) -> stepwise world build (AFuelWorld::RunBuildStep) -> vehicles/showcase -> wait for shader
	// & asset compilation -> the pending action starts. Input is locked (EFuelFlow::Loading) until FinishLoading().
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
	void BeginLoading(EFuelLoadTarget Target);
	/** Per-frame pipeline pump (called from Tick while Flow == Loading). */
	void TickLoading(float Dt);
	/** All phases ready: switch to the pending action (StartEvent / StartFreeRide / garage showcase). */
	void FinishLoading();
	/** Spawns the player + AI vehicles and puts the showroom camera on the hub showcase. */
	void SpawnShowcaseActors();

	// ---- P7 strict entry gate (no timeout bypass) --------------------------------------------------------------
	// Entering play / starting the start countdown requires: the world is built, the async prefetch finished, there are
	// zero asset-compile and zero shader-compile jobs, the streaming manager + PSO precache are drained (flushed
	// actively), AND the render thread has presented several frames AFTER that point. The gate runs twice: WaitReady
	// (loading screen over the hub showcase) and again as the Countdown warmup (loading screen stays up over the START
	// GRID view until it has been rendered; only then is the 3-2-1 countdown armed).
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
	FString AutoCellName = TEXT("A1");
	FVector2D AutoCellOffM = FVector2D::ZeroVector;
	float AutoCellYaw = 0.f;
	// AutoMode 13 (40 km map overview): free camera for scale/aerial capture.
	UPROPERTY()
	TObjectPtr<AActor> OverviewCam;
	// AutoMode 21 (P19 wheel roostertail): low rear-quarter follow camera for the spray close-ups.
	UPROPERTY()
	TObjectPtr<AActor> SprayCam;

private:
	/** Legacy eager path (automated capture tours): spawn AFuelWorld (BeginPlay builds it) + vehicles + showroom. */
	void BuildWorldImmediate();
	void PlayUISound(const TCHAR* SoundName, float Volume = 0.7f);
	void OpenOptions(bool bFromPause);
	void ApplyGraphicsFromOptions(bool bDisplayRow);
	void SpawnAIVehicles();
	void ConfigureShowroom(bool bGarageOrbit);
	void UpdateRace(float Dt);
	void UpdateFreeRide(float Dt);
	void CheckRacerCheckpoint(AFuelVehicle* V);
	void FinishRacer(AFuelVehicle* V);
	void FinishRaceForPlayer();
	void TickAutoDemo(float Dt);
	// P17: TickAutoDemo is a dispatcher; each -AutoMode lives in its own helper (FuelAutoDemo*.cpp)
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
	void AutoDemoDayCycle(float Dt);
	void AutoDemoCelestial(float Dt); // P27: free camera aimed at the sun / moon (M_FuelCelestial + facing-sun vignette QA)
	void AutoDemoWind(float Dt);
	void AutoDemoPhoto(float Dt);
	void AutoDemoCol(float Dt);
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
	bool bCountdownArmed = false;      // start countdown allowed to tick (armed by TickEntryGate)
	bool bEntryResourcesReady = false; // hard + soft jobs clear, render settle in progress / done
	int32 GateStage = 0;               // 0 = drain jobs + flush streaming, 1 = wait for rendered frames
	int32 GateQuietFrames = 0;         // consecutive frames with zero blockers
	uint64 GateSettleFrame = 0;        // GFrameCounter snapshot when the render-settle window started
	float GateHardReadySince = 0.f;    // FPlatformTime::Seconds() when hard jobs first reached zero
	float GateLogTimer = 0.f;
	void ResetEntryGate();
	/** Fills Out with the current blocker snapshot; returns the total number of outstanding jobs. */
	int32 QueryEntryGate(FFuelEntryGateStatus& Out) const;
	/** Per-frame gate pump. Returns true when entry may proceed (resources + streaming clear + render settled). */
	bool TickEntryGate(float Dt, bool bCountdownWarmup);

	bool bSaveDirty = false;
	float HudBlink = 0.f;
	float RaceElapsedForAI = 0.f;
	int32 LastCountdownBeep = 0;
	FString SaveSlotName = TEXT("FuelProfile");
};