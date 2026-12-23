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

namespace
{
	int32 CountSetBits(int32 Value)
	{
		int32 C = 0;
		for (int32 i = 0; i < 16; ++i) { if (Value & (1 << i)) ++C; }
		return C;
	}

	const TCHAR* GDriverNames[3] = { TEXT("K. VOLKOV"), TEXT("S. ROURKE"), TEXT("M. ADEYEMI") };
	const int32 GDriverVehicles[3] = { 0, 2, 1 };
	const float GDriverSkill[3] = { 0.915f, 0.975f, 1.025f };
}

float AFuelGameMode::GetWeatherGrip() const { return World ? World->GetWeatherGrip() : 1.f; }
float AFuelGameMode::GetHeadlightFactor() const { return World ? World->GetHeadlightFactor() : 0.f; }
FVector AFuelGameMode::GetWindVector() const { return World ? World->GetWindVectorCm() : FVector::ZeroVector; }

AFuelGameMode::AFuelGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AFuelPlayerController::StaticClass();
	bStartPlayersAsSpectators = true;
	HUDClass = AFuelHUD::StaticClass();
}

void AFuelGameMode::BeginPlay()
{
	Super::BeginPlay();

	const TCHAR* Cmd = FCommandLine::Get();
	bAutoDemo = FParse::Param(Cmd, TEXT("AutoDemo"));
	FString ModeStr;
	if (FParse::Value(Cmd, TEXT("AutoMode="), ModeStr))
	{
		ModeStr = ModeStr.ToLower();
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
		else AutoMode = 0;
	}
	// QA-grid cell jump (`-AutoDemo -AutoMode=cell -Cell=Q10 [-CellOff=dx,dy metres] [-CellYaw=degrees]`).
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

	// Graphics / display profile. Captures always run on a fixed preset at the command-line resolution
	// so screenshots stay deterministic: the Sinai photo tour (AutoMode 4) renders on ULTRA for the hero
	// shots, every other automated capture runs on HIGH. The interactive game restores the player's saved setup.
	if (bAutoDemo && AutoMode != 5)
	{
		FFuelGraphics::ResetDefaults(Save);
		if (AutoMode == 4 || AutoMode == 9 || AutoMode == 10 || AutoMode == 17 || AutoMode == 18) FFuelGraphics::CyclePreset(Save, 1); // HIGH -> ULTRA (sandstorm hero shots too; wind probe matches SS02 ULTRA)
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

	// UI language: -Lang=en / -Lang=zh overrides everything; automated capture tours default to English so
	// their screenshots stay deterministic; the interactive game follows the saved profile / system locale.
	const int32 CmdLang = FFuelLoc::ParseCommandLineLanguage();
	if (CmdLang >= 0) FFuelLoc::SetLanguage(CmdLang);
	else if (bAutoDemo && ((AutoMode >= 1 && AutoMode <= 4) || AutoMode == 9 || AutoMode == 10 || AutoMode == 17 || AutoMode == 18)) FFuelLoc::SetLanguage(FFuelLoc::EN);
	else FFuelLoc::SetLanguage(Save->Language >= 0 ? Save->Language : FFuelLoc::DetectSystemLanguage());
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Language: %s (cmd=%d profile=%d)"), *FFuelLoc::LanguageName(FFuelLoc::GetLanguage()), CmdLang, Save->Language);

	// P5: the interactive boot does NOT build the world here. The title / location / event menus are pure 2D
	// (canvas HUD over a procedural backdrop); terrain, meshes, textures and the vehicle are only loaded when the
	// player commits to play, through the loading pipeline (BeginLoading -> TickLoading -> FinishLoading).
	// Automated capture tours keep the eager world + showcase so their fixed timelines stay intact; the "boot"
	// tour (AutoMode 16) exercises the deferred interactive flow end-to-end.
	Flow = EFuelFlow::Menu;
	Page = EFuelPage::Root;
	RootIndex = 0;
	if (bAutoDemo && AutoMode != 16)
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

void AFuelGameMode::BuildWorldImmediate()
{
	// Legacy eager path: spawn AFuelWorld (its BeginPlay runs the full BuildWorld synchronously), then the showcase.
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World = GetWorld()->SpawnActor<AFuelWorld>(AFuelWorld::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp);
	SpawnShowcaseActors();
}

void AFuelGameMode::SpawnShowcaseActors()
{
	if (!World || Player) return;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Player vehicle in the hub showroom
	const FVector ShowPos = GetShowcasePos();
	const FVector Forward = GetShowcaseForward();
	Player = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(ShowPos.X, ShowPos.Y, 20000.f), FRotator::ZeroRotator, Sp);
	if (Player)
	{
		Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent);
		Player->PlaceAtWorld(ShowPos, Forward, true);
		Player->SetShowroomMode(true, false);
		Player->SetControlsEnabled(false);
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (PC->GetPawn() != Player) PC->Possess(Player);
			PC->SetViewTarget(Player);
		}
	}
	SpawnAIVehicles();

	World->ShowRoute(-1);
	World->SetWeather(EFuelWeather::Clear, true);
	World->SetCachesVisible(false);
	World->SetCheckpointMarker(0, 0, false);
	ConfigureShowroom(false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] GameMode ready. Events=%d Vehicles=%d"), FFuelEvents::Count(), FFuelVehicles::Count());
}

// =====================================================================================================================
// P5 loading pipeline
// =====================================================================================================================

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

int32 AFuelGameMode::QueryEntryGate(FFuelEntryGateStatus& Out) const
{
	FFuelEntryGateStatus S;
	S.bWorldReady = World != nullptr && Player != nullptr && World->IsWorldBuilt();
	S.bPrefetchDone = !LoadHandle.IsValid() || LoadHandle->HasLoadCompleted();
	S.AssetJobs = FMath::Max(0, FAssetCompilingManager::Get().GetNumRemainingAssets());
	S.MeshJobs = FMath::Max(0, FStaticMeshCompilingManager::Get().GetNumRemainingMeshes());
	S.TexJobs = FMath::Max(0, FTextureCompilingManager::Get().GetNumRemainingTextures());
	S.ShaderJobs = GShaderCompilingManager ? FMath::Max(0, GShaderCompilingManager->GetNumRemainingJobs()) : 0;
	S.PsoJobs = (int32)FShaderPipelineCache::NumPrecompilesRemaining();
	S.StreamWant = IStreamingManager::HasShutdown() ? 0 : FMath::Max(0, IStreamingManager::Get().GetNumWantingResources());
	Out = S;
	return S.Total();
}

bool AFuelGameMode::TickEntryGate(float Dt, bool bCountdownWarmup)
{
	const float Now = (float)FPlatformTime::Seconds();
	const TCHAR* Tag = bCountdownWarmup ? TEXT("ENTRY(warmup)") : TEXT("LOAD");
	FFuelEntryGateStatus S;
	QueryEntryGate(S);
	EntryGate = S;
	GateLogTimer -= Dt;

	// ---- Stage 0a: hard blockers (world build / prefetch / asset + shader compilation) - never bypassed ----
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

void AFuelGameMode::TickLoading(float Dt)
{
	if (Flow != EFuelFlow::Loading) return;
	const float Now = (float)FPlatformTime::Seconds();
	const float PhaseElapsed = Now - LoadPhaseStart;
	float Target = LoadProgress;

	switch (LoadPhase)
	{
	case EFuelLoadPhase::WaitIndex:
	{
		Target = 0.03f;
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
				LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority, true, false, TEXT("FuelP5Preload"));
			}
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] LOAD prefetch: %d packages requested (handle=%d) after %.2fs index wait (t=%.2fs)"), Paths.Num(), LoadHandle.IsValid() ? 1 : 0, PhaseElapsed, Now - LoadStartTime);
			LoadPhase = EFuelLoadPhase::Prefetch;
			LoadPhaseStart = Now;
			LoadStageText = TEXT("PRELOADING TEXTURES, MESHES & AUDIO");
		}
		break;
	}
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
	case EFuelLoadPhase::WorldBuild:
	{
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
	case EFuelLoadPhase::SpawnActors:
	{
		Target = 0.92f;
		SpawnShowcaseActors();
		LoadPhase = EFuelLoadPhase::WaitReady;
		LoadPhaseStart = Now;
		LoadReadyFrames = 0;
		LoadStageText = TEXT("STREAMING TEXTURES & SHADERS");
		break;
	}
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
	LoadProgress = FMath::Clamp(Target, 0.f, 1.f);
	const float Rate = FMath::Clamp(Dt * 5.5f, 0.f, 1.f);
	LoadShownProgress = FMath::Max(LoadShownProgress, FMath::Lerp(LoadShownProgress, LoadProgress, Rate));
	LoadShownProgress = FMath::Clamp(LoadShownProgress, 0.f, 0.985f);
}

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

void AFuelGameMode::SpawnAIVehicles()
{
	if (!GetWorld()) return;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 i = 0; i < 3; ++i)
	{
		AFuelVehicle* V = GetWorld()->SpawnActor<AFuelVehicle>(AFuelVehicle::StaticClass(), FVector(0.f, 0.f, 20000.f), FRotator::ZeroRotator, Sp);
		if (!V) continue;
		V->SetAIControlled(true);
		V->ConfigureVehicle(GDriverVehicles[i], i % 3, true, GDriverNames[i], GDriverSkill[i], SelectedEvent);
		V->SetShowroomMode(false);
		V->SetControlsEnabled(false);
		V->SetFrozen(true);
		V->SetActorHiddenInGame(true);
		V->SetActorTickEnabled(false);
		V->PlaceAtWorld(GetShowcasePos() + FVector(i * 900.f, -1500.f, 0.f), GetShowcaseForward(), false);
		AIVehicles.Add(V);
	}
}

FVector AFuelGameMode::GetShowcasePos() const
{
	const FVector H0 = FFuelTracks::ControlPosCm(0, 0);
	const FVector D0 = FFuelTracks::ControlDir(0, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	return H0 + R0 * 2700.f + D0 * 150.f;
}

FVector AFuelGameMode::GetShowcaseForward() const
{
	return FFuelTracks::ControlDir(0, 0);
}

void AFuelGameMode::ConfigureShowroom(bool bGarageOrbit)
{
	if (!Player) return;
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
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent);
	Player->PlaceAtWorld(GetShowcasePos(), GetShowcaseForward(), true);
	Player->SetShowroomMode(true, bGarageOrbit);
	Player->SetControlsEnabled(false);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
}

void AFuelGameMode::PlayUISound(const TCHAR* SoundName, float Volume)
{
	const FString Key(SoundName);
	USoundBase* S = nullptr;
	if (TObjectPtr<USoundBase>* Found = SoundCache.Find(Key)) S = Found->Get();
	if (!S)
	{
		S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/FuelRace/Audio/%s.%s"), SoundName, SoundName));
		if (S) SoundCache.Add(Key, S);
	}
	if (S) UGameplayStatics::PlaySound2D(this, S, Volume);
}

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

void AFuelGameMode::MenuInput(int32 DX, int32 DY, bool bConfirm, bool bBack)
{
	if (Flow == EFuelFlow::Loading) return; // P5: input locked while resources load / the world builds
	if (Flow == EFuelFlow::Countdown || Flow == EFuelFlow::Racing || Flow == EFuelFlow::FreeRide) return;

	switch (Page)
	{
	case EFuelPage::Root:
	{
		if (DY != 0)
		{
			RootIndex = (RootIndex + DY + 5) % 5;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			if (RootIndex == 0)
			{
				// P2: race entry now opens the location picker first (location -> track). Both pages are pure 2D,
				// so this works on the world-less title screen; the world only loads once a track is confirmed.
				Page = EFuelPage::Locations;
				LocationIndex = LocationOfEvent(FMath::Clamp(SelectedEvent, 0, FFuelEvents::Count() - 1));
				EventIndex = LocationEventAt(LocationIndex, 0);
				if (World) World->ShowRoute(EventIndex);
				ConfigureShowroom(false);
			}
			else if (RootIndex == 1)
			{
				// P5: free ride triggers the loading pipeline; StartFreeRide() runs when everything is ready.
				if (World && Player) StartFreeRide();
				else BeginLoading(EFuelLoadTarget::FreeRide);
			}
			else if (RootIndex == 2)
			{
				if (World && Player)
				{
					Page = EFuelPage::Garage;
					GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
					GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
					if (World) World->ShowRoute(-1);
					ConfigureShowroom(true);
				}
				else
				{
					// Showroom needs the world: open the garage page through the loading pipeline.
					GarageVehicle = FMath::Clamp(Save->SelectedVehicle, 0, FFuelVehicles::Count() - 1);
					GarageColor = FMath::Clamp(Save->SelectedColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
					BeginLoading(EFuelLoadTarget::Garage);
				}
			}
			else if (RootIndex == 3)
			{
				OpenOptions(false);
			}
			else
			{
				if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) PC->ConsoleCommand(TEXT("quit"));
			}
		}
		break;
	}
	case EFuelPage::Locations:
	{
		if (DY != 0)
		{
			LocationIndex = (LocationIndex + DY + 2) % 2;
			EventIndex = LocationEventAt(LocationIndex, 0);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			const int32 Loc = LocationIndex;
			const int32 Prev = EventIndex;
			Page = EFuelPage::Events;
			EventIndex = (LocationOfEvent(Prev) == Loc) ? Prev : LocationEventAt(Loc, 0);
			if (World) World->ShowRoute(EventIndex);
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
		}
		break;
	}
	case EFuelPage::Events:
	{
		// P2: events are filtered by the chosen location; left/right switches region, up/down picks the track.
		const int32 Loc = LocationOfEvent(EventIndex);
		const int32 Count = LocationEventCount(Loc);
		if (DY != 0)
		{
			int32 Slot = 0;
			for (int32 I = 0; I < Count; ++I) if (LocationEventAt(Loc, I) == EventIndex) Slot = I;
			Slot = (Slot + DY + Count) % Count;
			EventIndex = LocationEventAt(Loc, Slot);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		else if (DX != 0)
		{
			LocationIndex = (Loc + 1) % 2;
			EventIndex = LocationEventAt(LocationIndex, 0);
			if (World) World->ShowRoute(EventIndex);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			if (World && Player)
			{
				StartEvent(EventIndex);
			}
			else
			{
				// P5: the world is not loaded on the title/selection screens. Confirming the track starts the
				// loading pipeline; FinishLoading() calls StartEvent(EventIndex) once everything is ready.
				BeginLoading(EFuelLoadTarget::Event);
			}
		}
		else if (bBack)
		{
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			LocationIndex = LocationOfEvent(EventIndex);
			ReturnToMenu(EFuelPage::Locations);
		}
		break;
	}
	case EFuelPage::Garage:
	{
		if (DY != 0)
		{
			const int32 VC = FFuelVehicles::Count();
			GarageVehicle = (GarageVehicle + DY + VC) % VC;
			GarageColor = FMath::Clamp(GarageColor, 0, FFuelVehicles::Get(GarageVehicle).Colors.Num() - 1);
			ConfigureShowroom(true);
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
		}
		if (DX != 0)
		{
			const int32 CC = FMath::Max(1, FFuelVehicles::Get(GarageVehicle).Colors.Num());
			GarageColor = (GarageColor + DX + CC) % CC;
			ConfigureShowroom(true);
			PlayUISound(TEXT("SFX_UIMove"), 0.6f);
		}
		if (bConfirm || bBack)
		{
			if (Save)
			{
				Save->SelectedVehicle = GarageVehicle;
				Save->SelectedColor = GarageColor;
			}
			SaveProfile();
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			RootIndex = 0;
			ReturnToMenu(EFuelPage::Root);
		}
		break;
	}
	case EFuelPage::Pause:
	{
		if (DY != 0)
		{
			PauseIndex = (PauseIndex + DY + 4) % 4;
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		if (bConfirm)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			if (PauseIndex == 0)
			{
				TogglePause();
			}
			else if (PauseIndex == 1)
			{
				StartEvent(SelectedEvent);
			}
			else if (PauseIndex == 2)
			{
				OpenOptions(true);
			}
			else
			{
				RootIndex = 0;
				ReturnToMenu(EFuelPage::Events);
			}
		}
		else if (bBack)
		{
			TogglePause();
		}
		break;
	}
	case EFuelPage::Options:
	{
		const int32 Rows = FFuelGraphics::RowCount;
		if (DY != 0)
		{
			OptionsIndex = (OptionsIndex + DY + Rows) % Rows;
			// Keep the selected row inside the scrolling window (12 rows visible at once).
			const int32 Visible = FFuelGraphics::VisibleRows;
			const int32 MaxScroll = FMath::Max(0, Rows - Visible);
			if (OptionsIndex == 0 && DY < 0) OptionsScroll = 0;
			else if (OptionsIndex == Rows - 1 && DY > 0) OptionsScroll = MaxScroll;
			else if (OptionsIndex < OptionsScroll) OptionsScroll = OptionsIndex;
			else if (OptionsIndex >= OptionsScroll + Visible) OptionsScroll = OptionsIndex - Visible + 1;
			OptionsScroll = FMath::Clamp(OptionsScroll, 0, MaxScroll);
			PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		}
		bool bChanged = false;
		bool bDisplayRow = false;
		if (DX != 0)
		{
			if (FFuelGraphics::AdjustRow(Save, OptionsIndex, DX))
			{
				bChanged = true;
				bDisplayRow = (OptionsIndex == FFuelGraphics::RowResolution || OptionsIndex == FFuelGraphics::RowWindowMode);
				PlayUISound(TEXT("SFX_UIMove"), 0.6f);
			}
			else
			{
				PlayUISound(TEXT("SFX_UIMove"), 0.42f);
			}
		}
		if (bConfirm && FFuelGraphics::RowConfirmable(OptionsIndex))
		{
			if (OptionsIndex == FFuelGraphics::RowReset)
			{
				FFuelGraphics::ResetDefaults(Save);
				bChanged = true;
				bDisplayRow = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
			}
			else if (OptionsIndex == FFuelGraphics::RowPreset)
			{
				FFuelGraphics::CyclePreset(Save, 1);
				bChanged = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.65f);
			}
			else if (FFuelGraphics::RowConfirmToggles(OptionsIndex))
			{
				FFuelGraphics::AdjustRow(Save, OptionsIndex, 1);
				bChanged = true;
				PlayUISound(TEXT("SFX_UIConfirm"), 0.65f);
			}
		}
		if (bChanged)
		{
			ApplyGraphicsFromOptions(bDisplayRow);
			SaveProfile();
		}
		if (bBack)
		{
			SaveProfile();
			PlayUISound(TEXT("SFX_UIBack"), 0.6f);
			if (bOptionsFromPause)
			{
				Page = EFuelPage::Pause;
				PauseIndex = 2;
			}
			else
			{
				Page = EFuelPage::Root;
				RootIndex = 3;
			}
		}
		break;
	}
	case EFuelPage::Results:
	{
		if (bConfirm || bBack)
		{
			PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
			RootIndex = bBack ? 0 : 0;
			ReturnToMenu(EFuelPage::Events);
		}
		break;
	}
	default:
		break;
	}
}

void AFuelGameMode::StartEvent(int32 EventIdx)
{
	if (!World || !Player) return;
	const int32 Count = FFuelEvents::Count();
	SelectedEvent = FMath::Clamp(EventIdx, 0, Count - 1);
	FFuelTracks::SetActiveEvent(SelectedEvent); // routes / stage samplers / terrain layer lookups follow the selected event
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	Page = EFuelPage::Events;
	Flow = EFuelFlow::Countdown;
	CountdownTime = 3.9f;
	CountdownInt = 3;
	LastCountdownBeep = 0;
	// P7: the 3-2-1 countdown may not tick until the entry gate armed it (track view loaded + compiled + streamed +
	// rendered). Automated capture tours that start directly on an eagerly built world skip the warmup; the deferred
	// boot tour (AutoMode 16) goes through it like the real interactive flow.
	ResetEntryGate();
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
	{
		float StartHour = World->GetTimeOfDayHours();
		if (FFuelTracks::IsSinaiEvent(SelectedEvent))
		{
			switch (SelectedEvent)
			{
			case 0: StartHour = 8.4f; break;    // Sinai Rally Raid: clear desert morning
			case 3: StartHour = 6.15f; break;   // Sinai Endurance: sunrise
			case 4: StartHour = 12.3f; break;   // Sinai Sprint Cup: high noon
			case 5: StartHour = 16.6f; break;   // Khamsin Rush: golden-hour sandstorm
			default: break;
			}
		}
		World->SetTimeOfDayHours(StartHour);
		World->SetWeather(Def.Weather, false);
	}
	World->ShowRoute(SelectedEvent);
	World->SetCachesVisible(false);
	World->ResetKnockables();

	// Grid slots: AI1=0, AI2=1, PLAYER=2, AI3=3
	const FVector CP0 = FFuelTracks::ControlPosCm(SelectedEvent, 0);
	const FVector D0 = FFuelTracks::ControlDir(SelectedEvent, 0);
	const FVector R0(-D0.Y, D0.X, 0.f);
	auto GridPos = [&](int32 Slot) -> FVector
	{
		const int32 Row = Slot / 2;
		const int32 Col = Slot % 2;
		const float Lateral = (Col == 0) ? -235.f : 235.f;
		return CP0 - D0 * (120.f + Row * 720.f) + R0 * Lateral;
	};

	// Player
	Player->SetActorHiddenInGame(false);
	Player->SetActorTickEnabled(true);
	Player->SetShowroomMode(false);
	Player->SetAutoPilot(bAutoDemo);
	Player->SetAIControlled(false);
	Player->SetFrozen(false);
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, SelectedEvent);
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Player->SetUpgrades(Save->Upgrades[GarageVehicle * 3 + 0], Save->Upgrades[GarageVehicle * 3 + 1], Save->Upgrades[GarageVehicle * 3 + 2]);
		Player->SetPlayerTuning(Save->FOV, Save->SteerSensitivity, Save->DriveAssist != 0);
	}
	LastStageSplits.Init(-1.f, FuelConst::SinaiStageCount);
	LastStageDeltas.Init(0.f, FuelConst::SinaiStageCount);
	LastResultNewBests = 0;
	LastResultLocalRank = 0;
	StageStartRaceTime = 0.f;
	CarContactCooldown = 0.f;
	bSprintActive = false;
	const FVector PStart = GridPos(2);
	Player->PlaceOnGround(PStart.X, PStart.Y, D0, true);
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->LastLapStart = 0.f; Player->BestLap = -1.f; Player->CheckpointFlash = 0.f;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(GetNextControlForSeq(0));
	Player->SetControlsEnabled(false);

	// AI opponents
	const float DiffSkill = GetDifficultyScale();
	const int32 AISlots[3] = { 0, 1, 3 };
	for (int32 i = 0; i < AIVehicles.Num() && i < 3; ++i)
	{
		AFuelVehicle* AI = AIVehicles[i];
		if (!AI) continue;
		AI->SetActorHiddenInGame(false);
		AI->SetActorTickEnabled(true);
		AI->SetShowroomMode(false);
		AI->SetAutoPilot(false);
		AI->SetAIControlled(true);
		AI->SetFrozen(false);
		AI->ConfigureVehicle(GDriverVehicles[i], (i + SelectedEvent) % 3, true, GDriverNames[i], GDriverSkill[i] * DiffSkill, SelectedEvent);
		const FVector AStart = GridPos(AISlots[i]);
		AI->PlaceOnGround(AStart.X, AStart.Y, D0, true);
		AI->RaceLap = 0; AI->RaceSeq = 0; AI->bRaceFinished = false; AI->FinishTime = -1.f;
		AI->RaceProgress = 0.f; AI->CheckpointCount = 0; AI->Resets = 0;
		AI->LastLapStart = 0.f; AI->BestLap = -1.f; AI->CheckpointFlash = 0.f;
		AI->bWrongWay = false; AI->WrongWayTimer = 0.f; AI->StuckTimer = 0.f; AI->FlipTimer = 0.f;
		AI->SetTargetControl(GetNextControlForSeq(0));
		AI->SetControlsEnabled(false);
	}

	// First gate marker + flare
	const int32 FirstTarget = GetNextControlForSeq(0);
	World->SetCheckpointMarker(SelectedEvent, FirstTarget, true);
	World->SetFlarePositions({ FFuelTracks::ControlPosCm(SelectedEvent, FirstTarget) });

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetPawn() != Player) PC->Possess(Player);
		PC->SetViewTarget(Player);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Event %d (%s) starting: laps=%d weather=%s"), SelectedEvent, *Def.Name, Def.Laps, *Def.WeatherName);
}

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
	Player->ConfigureVehicle(GarageVehicle, GarageColor, false, TEXT("YOU"), 1.0f, 0);
	if (Save)
	{
		FFuelGraphics::EnsureValid(Save);
		Player->SetUpgrades(Save->Upgrades[GarageVehicle * 3 + 0], Save->Upgrades[GarageVehicle * 3 + 1], Save->Upgrades[GarageVehicle * 3 + 2]);
		Player->SetPlayerTuning(Save->FOV, Save->SteerSensitivity, Save->DriveAssist != 0);
	}
	Player->RaceLap = 0; Player->RaceSeq = 0; Player->bRaceFinished = false; Player->FinishTime = -1.f;
	Player->RaceProgress = 0.f; Player->CheckpointCount = 0; Player->Resets = 0;
	Player->bWrongWay = false; Player->WrongWayTimer = 0.f; Player->StuckTimer = 0.f; Player->FlipTimer = 0.f;
	Player->SetTargetControl(0);

	// Prime Ridge hub anchor (Event 0 is the Sinai rally map, far east of the Ridge).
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
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Free ride weather -> %s"), *FFuelText::WeatherName(W[Next]));
}

void AFuelGameMode::OpenOptions(bool bFromPause)
{
	bOptionsFromPause = bFromPause;
	Page = EFuelPage::Options;
	OptionsIndex = 0;
	OptionsScroll = 0;
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
}

void AFuelGameMode::ApplyGraphicsFromOptions(bool bDisplayRow)
{
	if (!Save) return;
	// Resolution / window-mode / reset rows may resize the window; capture tours keep their command-line size.
	const bool bDisplay = bDisplayRow && (!bAutoDemo || AutoMode == 5);
	FFuelGraphics::Apply(Save, bDisplay);
	ShowBanner(FFuelLoc::Tf(TEXT("QUALITY  //  %s"), *FFuelGraphics::PresetName(Save->QualityPreset)), FFuelGraphics::PresetDesc(Save->QualityPreset), 1.5f, FLinearColor(0.22f, 0.86f, 1.f));
}

void AFuelGameMode::CycleQualityPreset(int32 Dir)
{
	if (!Save) return;
	FFuelGraphics::CyclePreset(Save, Dir);
	FFuelGraphics::Apply(Save, false);
	SaveProfile();
	ShowBanner(FFuelLoc::Tf(TEXT("QUALITY  //  %s"), *FFuelGraphics::PresetName(Save->QualityPreset)), FFuelGraphics::PresetDesc(Save->QualityPreset), 1.6f, FLinearColor(0.22f, 0.86f, 1.f));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Quality preset cycled -> %s (shadow=%d view=%d fx=%d post=%d scale=%d%% mb=%d)"),
		*FFuelGraphics::PresetName(Save->QualityPreset), Save->ShadowQuality, Save->ViewDistanceQuality, Save->EffectsQuality, Save->PostProcessQuality, Save->ResolutionScale, Save->MotionBlur);
}

void AFuelGameMode::TogglePause()
{
	if (Flow == EFuelFlow::Racing)
	{
		Flow = EFuelFlow::Paused;
		Page = EFuelPage::Pause;
		PauseIndex = 0;
		if (Player) { Player->SetControlsEnabled(false); Player->SetFrozen(true); }
		for (AFuelVehicle* AI : AIVehicles) { if (AI) { AI->SetControlsEnabled(false); AI->SetFrozen(true); } }
		PlayUISound(TEXT("SFX_UIConfirm"), 0.6f);
	}
	else if (Flow == EFuelFlow::Paused)
	{
		Flow = EFuelFlow::Racing;
		Page = EFuelPage::Events;
		PauseIndex = 0;
		if (Player) { Player->SetFrozen(false); Player->SetControlsEnabled(true); }
		for (AFuelVehicle* AI : AIVehicles) { if (AI) { AI->SetFrozen(false); AI->SetControlsEnabled(true); } }
		PlayUISound(TEXT("SFX_UIBack"), 0.6f);
	}
}

void AFuelGameMode::ResetPlayerToTrack()
{
	if (Player && Flow == EFuelFlow::Racing)
	{
		Player->RecoverToTrack(true);
		WrongWayTime = 0.f;
		ShowBanner(FFuelLoc::T(TEXT("VEHICLE RECOVERED")), FFuelLoc::T(TEXT("RESET TO ROUTE  //  +1 RESET")), 1.3f, FLinearColor(0.85f, 0.85f, 0.85f));
		PlayUISound(TEXT("SFX_UIBack"), 0.55f);
	}
	else if (Player && Flow == EFuelFlow::FreeRide)
	{
		Player->RecoverToTrack(false);
		ShowBanner(FFuelLoc::T(TEXT("VEHICLE RECOVERED")), FFuelLoc::T(TEXT("RESET TO NEAREST ROUTE POINT")), 1.5f, FLinearColor(0.85f, 0.85f, 0.85f));
		PlayUISound(TEXT("SFX_UIBack"), 0.55f);
	}
}

void AFuelGameMode::BuildStandings(TArray<AFuelVehicle*>& Out) const
{
	Out.Reset();
	if (Player) Out.Add(Player);
	for (AFuelVehicle* AI : AIVehicles) { if (AI) Out.Add(AI); }
	Out.Sort([](const AFuelVehicle& A, const AFuelVehicle& B)
	{
		if (A.bRaceFinished != B.bRaceFinished) return A.bRaceFinished;
		if (A.bRaceFinished && B.bRaceFinished) return A.FinishTime < B.FinishTime;
		return A.RaceProgress > B.RaceProgress;
	});
}

int32 AFuelGameMode::GetPlayerPlace() const
{
	TArray<AFuelVehicle*> List;
	BuildStandings(List);
	for (int32 i = 0; i < List.Num(); ++i)
	{
		if (List[i] == Player) return i + 1;
	}
	return 1;
}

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

FString AFuelGameMode::GetRootLabel(int32 Index) const
{
	switch (Index)
	{
	case 0: return FFuelLoc::T(TEXT("EVENTS  //  CAREER"));
	case 1: return FFuelLoc::T(TEXT("FREE RIDE  //  OPEN WORLD"));
	case 2: return FFuelLoc::T(TEXT("GARAGE  //  VEHICLES & PAINT"));
	case 3: return FFuelLoc::T(TEXT("OPTIONS  //  GRAPHICS & DISPLAY"));
	case 4: return FFuelLoc::T(TEXT("QUIT TO DESKTOP"));
	default: return TEXT("");
	}
}

FString AFuelGameMode::GetPauseLabel(int32 Index) const
{
	switch (Index)
	{
	case 0: return FFuelLoc::T(TEXT("RESUME EVENT"));
	case 1: return FFuelLoc::T(TEXT("RESTART EVENT"));
	case 2: return FFuelLoc::T(TEXT("GRAPHICS & DISPLAY"));
	case 3: return FFuelLoc::T(TEXT("ABANDON TO EVENTS"));
	default: return TEXT("");
	}
}

void AFuelGameMode::CheckRacerCheckpoint(AFuelVehicle* V)
{
	if (!V || V->bRaceFinished || !World) return;
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const int32 N = Def.ControlMeters.Num();
	if (N < 2) return;
	const int32 Target = GetNextControlForSeq(V->RaceSeq);
	const FVector CP = FFuelTracks::ControlPosCm(SelectedEvent, Target);
	const FVector PP = V->GetActorLocation();
	const float DX = CP.X - PP.X;
	const float DY = CP.Y - PP.Y;
	const bool bOpen = Def.bOpen && Def.GateControls.Num() > 0;
	const float Radius = bOpen ? FMath::Max(Def.GateRadiusCm, 3400.f) : ((Target == 0) ? 3300.f : 3600.f);
	if (DX * DX + DY * DY > Radius * Radius) return;

	V->OnBoostPickup(18.f);
	V->CheckpointCount++;
	V->CheckpointFlash = 1.f;
	const bool bIsPlayer = (V == Player);

	// P1: per-stage split + personal-best tracking on every multi-stage Sinai event (4 / 8 / 10 stages).
		float SplitTime = -1.f, SplitDelta = 0.f;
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
				World->SpawnBurst(CP, 16, 1.15f);
			}
		const int32 NextCtrl = GetNextControlForSeq(V->RaceSeq);
		V->SetTargetControl(NextCtrl);
		if (bIsPlayer)
		{
			World->SetCheckpointMarker(SelectedEvent, NextCtrl, true);
			World->SetFlarePositions({ FFuelTracks::ControlPosCm(SelectedEvent, NextCtrl) });
		}
		return;
	}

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
		if (NextCtrl != 0) World->SetFlarePositions({ FFuelTracks::ControlPosCm(SelectedEvent, NextCtrl) });
	}
}

void AFuelGameMode::FinishRacer(AFuelVehicle* V)
{
	if (!V) return;
	V->bRaceFinished = true;
	V->FinishTime = RaceTime;
	V->SetControlsEnabled(false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] AI %s finished in %.2fs"), *V->GetDriverName(), RaceTime);
}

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
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] RESULT event=%d time=%.2f place=%d medal=%d reward=%.0f newBest=%d"), SelectedEvent, LastResultTime, LastResultPlace, LastResultMedal, LastResultReward, bLastNewBest ? 1 : 0);
}

void AFuelGameMode::UpdateRace(float Dt)
{
	if (!Player) return;
	RaceTime += Dt;
	if (GoFlash > 0.f) GoFlash = FMath::Max(0.f, GoFlash - Dt);
	const FFuelEventDef& Def = FFuelEvents::Get(SelectedEvent);
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());

	TArray<AFuelVehicle*> Racers;
	Racers.Add(Player);
	for (AFuelVehicle* AI : AIVehicles) { if (AI) Racers.Add(AI); }

	for (AFuelVehicle* V : Racers)
	{
		if (!V) continue;
		if (V->CheckpointFlash > 0.f) V->CheckpointFlash = FMath::Max(0.f, V->CheckpointFlash - Dt * 1.8f);
		if (V->bRaceFinished) continue;
		const int32 Target = GetNextControlForSeq(V->RaceSeq);
		const FVector CP = FFuelTracks::ControlPosCm(SelectedEvent, Target);
		const FVector PP = V->GetActorLocation();
		const float Dist = FVector2D::Distance(FVector2D(PP.X, PP.Y), FVector2D(CP.X, CP.Y));
		const float Frac = FMath::Clamp(1.f - Dist / 32000.f, 0.f, 0.96f);
		V->RaceProgress = Def.bOpen ? ((float)V->RaceSeq + Frac) : ((float)V->RaceLap * N + (float)V->RaceSeq + Frac);
		CheckRacerCheckpoint(V);
		if (Flow != EFuelFlow::Racing) return; // player just finished
	}

	// P1: vehicle-to-vehicle contact. Two 2D capsules (2.35 m) push apart with momentum transfer, sparks, camera
	// shake and a little body damage for the player; AI keep racing normally.
	CarContactCooldown = FMath::Max(0.f, CarContactCooldown - Dt);
	for (int32 I = 0; I < Racers.Num(); ++I)
	{
		AFuelVehicle* A = Racers[I];
		if (!A) continue;
		for (int32 J = I + 1; J < Racers.Num(); ++J)
		{
			AFuelVehicle* B = Racers[J];
			if (!B) continue;
			const FVector PA = A->GetChassisWorldPosM() * 100.f;
			const FVector PB = B->GetChassisWorldPosM() * 100.f;
			FVector D = PB - PA; D.Z = 0.f;
			// P0 hard 2D capsule separation: every frame, at any speed (including stationary overlap), split the
	// penetration 50/50 between both cars before applying the velocity impulse. Player<->AI and AI<->AI alike.
		const float Dist0 = D.Size();
		const float MinD = 250.f; // 2.5 m centre distance > 2.3 m chassis capsule diameter (no visual overlap)
		if (Dist0 >= MinD) continue;
		const FVector Nrm = Dist0 > 1.f ? D / Dist0 : FVector(1.f, 0.f, 0.f);
		const float Pen = FMath::Min(MinD - Dist0, 45.f) * 0.5f;
		A->ApplyContactSeparate(-Nrm * Pen * 0.01f);
		B->ApplyContactSeparate(Nrm * Pen * 0.01f);
		const float Closing = FVector::DotProduct(A->GetVelocityM() - B->GetVelocityM(), Nrm); // >0: A drives into B
		const float RelSpeed = FMath::Abs(Closing);
		if (Closing > 0.f)
		{
			A->ApplyExternalPush(-Nrm, -Closing * 0.45f, Closing * 0.05f);
			B->ApplyExternalPush(Nrm, Closing * 0.55f, -Closing * 0.05f);
		}
		else
		{
			// resting overlap: push apart gently so cars cannot stick inside each other
			A->ApplyExternalPush(-Nrm, 0.6f, 0.f);
			B->ApplyExternalPush(Nrm, 0.6f, 0.f);
		}
		if (CarContactCooldown <= 0.f && RelSpeed > 1.2f)
		{
			CarContactCooldown = 0.35f;
			if (World) World->SpawnBurst(FVector((PA.X + PB.X) * 0.5f, (PA.Y + PB.Y) * 0.5f, (PA.Z + PB.Z) * 0.5f + 55.f), 6, 0.7f);
			if (Player && (A == Player || B == Player) && RelSpeed > 3.f) Player->AddDamage(FMath::Clamp(RelSpeed * 0.006f, 0.01f, 0.12f));
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] CAR CONTACT %s vs %s rel=%.1f m/s overlap=%.0fcm -> %.0fcm"), *A->GetDriverName(), *B->GetDriverName(), RelSpeed, MinD - Dist0, FMath::Max(0.f, MinD - (Dist0 + 2.f * Pen)));
		}
		}
	}

	// Track wrong-way timer (used for HUD flash severity)
	if (Player)
	{
		WrongWayTime = Player->bWrongWay ? WrongWayTime + Dt : 0.f;
	}
}

void AFuelGameMode::UpdateFreeRide(float Dt)
{
	if (!World || !Player || !Save) return;
	// P1: 90 s free-ride sprint timer (most caches secured before the clock hits zero).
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
		if (D2 < 2500.f * 2500.f)
		{
			Save->CollectedMask |= (1 << i);
			World->CollectCache(i);
			FreeRideCaches = CountSetBits(Save->CollectedMask);
			Save->Credits += 250;
			SaveProfile();
			World->SpawnBurst(Caches[i], 22, 1.4f);
			PlayUISound(TEXT("SFX_Checkpoint"), 0.85f);
			FString Sub = FFuelLoc::Tf(TEXT("+250 CREDITS  //  CACHE %d / 12"), FreeRideCaches);
			if (FreeRideCaches >= Caches.Num() && Caches.Num() > 0) Sub = FFuelLoc::T(TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE"));
			ShowBanner(FFuelLoc::T(TEXT("FUEL CACHE SECURED")), Sub, 2.3f, FLinearColor(1.f, 0.38f, 0.04f));
		}
	}
}

void AFuelGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	HudBlink += Dt;
	if (BannerTime > 0.f) BannerTime = FMath::Max(0.f, BannerTime - Dt);
	if (GoFlash > 0.f) GoFlash = FMath::Max(0.f, GoFlash - Dt);

	// P5: the loading screen owns the frame while the world is half-built; keep the gameplay flow out of Tick.
	if (Flow == EFuelFlow::Loading)
	{
		TickLoading(Dt);
		if (bAutoDemo) TickAutoDemo(Dt);
		return;
	}

	if (Flow == EFuelFlow::Countdown && Player)
	{
		if (!bCountdownArmed)
		{
			// P7: warmup gate over the start-grid view (the loading screen keeps covering the frame, see DrawFlow).
			// The countdown clock does not run until resources are drained AND the grid view has been rendered.
			if (TickEntryGate(Dt, true))
			{
				bCountdownArmed = true;
				CountdownTime = 3.9f;
				CountdownInt = 3;
				LastCountdownBeep = 0;
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] COUNTDOWN armed: track loaded + rendered (gate jobs=%d)"), GetEntryGateJobs());
			}
		}
		if (bCountdownArmed)
		{
			CountdownTime -= Dt;
			const int32 NewInt = FMath::Clamp(FMath::CeilToInt(CountdownTime), 0, 3);
			if (NewInt != LastCountdownBeep && NewInt > 0)
			{
				LastCountdownBeep = NewInt;
				PlayUISound(TEXT("SFX_UIBump"), 0.85f);
			}
			CountdownInt = NewInt;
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
				PlayUISound(TEXT("SFX_Finish"), 0.9f);
			}
		}
	}
	else if (Flow == EFuelFlow::Racing)
	{
		// Deterministic photo tours teleport the player across the whole route; running the race logic then fired the finish
		// (SS9 -> RESULT -> Results flow) and froze the tour at shot 9. The tour keeps its own pacing, so skip race updates.
		if (!(bAutoDemo && (AutoMode == 4 || AutoMode == 14 || AutoMode == 17 || AutoMode == 18))) UpdateRace(Dt);
	}
	else if (Flow == EFuelFlow::FreeRide)
	{
		UpdateFreeRide(Dt);
	}

	// Auto weather shifts from the 24h timetable: announce with a front-arrival banner (photo tours stay clean).
	if (World)
	{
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
			}
		}
	}

	if (bAutoDemo)
	{
		TickAutoDemo(Dt);
	}
}

// ---------------------------------------------------------------------------------------------
// Automated capture / QA tour (-AutoDemo [-AutoMode=race|free] [-AutoEvent=N] [-AutoShotDir=...])
// ---------------------------------------------------------------------------------------------

void AFuelGameMode::TakeShot(const FString& Name)
{
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(AutoShotDir, Name + TEXT(".png")));
	IFileManager::Get().MakeDirectory(*AutoShotDir, true);
	FScreenshotRequest::RequestScreenshot(Path, true, false);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Screenshot requested: %s (flow=%d page=%d t=%.2f)"), *Path, (int32)Flow, (int32)Page, RaceTime);
}

void AFuelGameMode::ExitAutoDemo()
{
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] AutoDemo finished, exiting. shots=%d"), AutoShotIdx);
	FPlatformMisc::RequestExit(false);
}

namespace
{
	struct FAutoPadPress { float T0; float Dur; uint32 Bits; };
	struct FAutoPadHold { float T0; float T1; int16 LX; int16 LY; uint8 LT; uint8 RT; };

	// Scripted virtual XInput pad for `-AutoDemo -AutoMode=ui`: navigates the whole options flow with the
	// gamepad, changes quality presets / resolution / window mode, then starts Free Ride and drives with
	// the right trigger + left stick. Everything goes through the real FFuelGamepad edge detection.
	FFuelPadRaw BuildAutoUiPad(float T)
	{
		static const FAutoPadPress Presses[] =
		{
			// Root: walk down to OPTIONS (index 3)
			{ 1.95f, 0.12f, 0x0002u }, { 2.40f, 0.12f, 0x0002u }, { 2.85f, 0.12f, 0x0002u },
			// A: open options
			{ 4.00f, 0.12f, 0x1000u },
			// Down 6 rows to row 6 TEXTURE CLARITY (rows: 0 preset, 1 scale, 2 shadows, 3 view, 4 fx, 5 post, 6 clarity, 7 mb, 8 resolution, 9 display, 10 vsync, 11 fps, 12 language, 13 GI, 14 reflections, 15 virtual shadows, 16 anti-aliasing, 17 reset)
			{ 4.60f, 0.12f, 0x0002u }, { 4.90f, 0.12f, 0x0002u }, { 5.20f, 0.12f, 0x0002u }, { 5.50f, 0.12f, 0x0002u }, { 5.80f, 0.12f, 0x0002u }, { 6.10f, 0.12f, 0x0002u },
			// Texture clarity 4K -> 2K -> 1K (UI03 shows the 1K tier on HIGH), then 1K -> 2K -> 4K
			{ 6.50f, 0.12f, 0x0004u }, { 6.90f, 0.12f, 0x0004u },
			{ 7.70f, 0.12f, 0x0008u }, { 8.10f, 0.12f, 0x0008u },
			// Back up to row 0 QUALITY PRESET
			{ 8.50f, 0.12f, 0x0001u }, { 8.80f, 0.12f, 0x0001u }, { 9.10f, 0.12f, 0x0001u }, { 9.40f, 0.12f, 0x0001u }, { 9.70f, 0.12f, 0x0001u }, { 10.00f, 0.12f, 0x0001u },
			// PRESET HIGH -> MEDIUM -> LOW
			{ 10.50f, 0.12f, 0x0004u }, { 10.90f, 0.12f, 0x0004u },
			// LOW -> MEDIUM -> HIGH -> ULTRA
			{ 12.70f, 0.12f, 0x0008u }, { 13.10f, 0.12f, 0x0008u }, { 13.50f, 0.12f, 0x0008u },
			// Row 1 RESOLUTION SCALE: 100 -> 90 -> 100
			{ 15.20f, 0.12f, 0x0002u }, { 15.60f, 0.12f, 0x0004u }, { 16.00f, 0.12f, 0x0008u },
			// Down 7 rows to row 8 RENDER RESOLUTION
			{ 16.40f, 0.12f, 0x0002u }, { 16.70f, 0.12f, 0x0002u }, { 17.00f, 0.12f, 0x0002u }, { 17.30f, 0.12f, 0x0002u }, { 17.60f, 0.12f, 0x0002u }, { 17.90f, 0.12f, 0x0002u }, { 18.20f, 0.12f, 0x0002u },
			// Resolution 2560x1440 -> 1920x1080
			{ 18.60f, 0.12f, 0x0004u },
			// Down to row 9 DISPLAY MODE: BORDERLESS -> WINDOWED
			{ 19.00f, 0.12f, 0x0002u }, { 19.40f, 0.12f, 0x0008u },
			// ... -> BORDERLESS
			{ 21.20f, 0.12f, 0x0004u },
			// ---- Advanced rendering rows (13..16) + reset (17): walk down 7 rows so rows 5..16 are in the scroll window (UI12)
			{ 22.20f, 0.12f, 0x0002u }, { 22.55f, 0.12f, 0x0002u }, { 22.90f, 0.12f, 0x0002u }, { 23.25f, 0.12f, 0x0002u },
			{ 23.60f, 0.12f, 0x0002u }, { 23.95f, 0.12f, 0x0002u }, { 24.30f, 0.12f, 0x0002u },
			// Down to row 17 RESET, then back up to row 16 ANTI-ALIASING: HIGH -> LOW -> OFF (0x0004)
			{ 25.10f, 0.12f, 0x0002u }, { 25.50f, 0.12f, 0x0001u }, { 26.00f, 0.12f, 0x0004u }, { 26.40f, 0.12f, 0x0004u },
			// Row 15 VIRTUAL SHADOW MAPS: A toggles OFF
			{ 26.80f, 0.12f, 0x0001u }, { 27.30f, 0.12f, 0x1000u },
			// Row 14 LUMEN REFLECTIONS: HIGH -> LOW -> OFF
			{ 27.70f, 0.12f, 0x0001u }, { 28.10f, 0.12f, 0x0004u }, { 28.50f, 0.12f, 0x0004u },
			// Row 13 LUMEN GI: HIGH -> LOW -> OFF  (UI13 shows all four advanced features OFF, preset -> CUSTOM)
			{ 28.90f, 0.12f, 0x0001u }, { 29.30f, 0.12f, 0x0004u }, { 29.70f, 0.12f, 0x0004u },
			// Down 4 rows to 17 RESET, A restores every default (HIGH preset, full GI / reflections / VSM / TSR)
			{ 31.40f, 0.12f, 0x0002u }, { 31.75f, 0.12f, 0x0002u }, { 32.10f, 0.12f, 0x0002u }, { 32.45f, 0.12f, 0x0002u },
			{ 32.90f, 0.12f, 0x1000u },
			// B: back to root
			{ 34.10f, 0.12f, 0x2000u },
			// Up to FREE RIDE (index 1)
			{ 34.70f, 0.12f, 0x0001u }, { 35.05f, 0.12f, 0x0001u },
			// A: start free ride
			{ 36.20f, 0.12f, 0x1000u },
			// Drive: X nitro, A handbrake, Y camera, START pause/menu
			{ 38.10f, 0.70f, 0x4000u },
			{ 40.10f, 0.35f, 0x1000u },
			{ 41.70f, 0.12f, 0x8000u },
			{ 42.30f, 0.12f, 0x0010u },
			// Back at root (FREE RIDE selected): up to EVENTS, open, start Sinai Event 0
			{ 44.20f, 0.12f, 0x0001u },
			{ 44.65f, 0.12f, 0x1000u },
			{ 45.80f, 0.12f, 0x1000u },
			// START pauses the race; D-pad down to GRAPHICS & DISPLAY; A opens options over the paused race
			{ 51.50f, 0.12f, 0x0010u },
			{ 53.50f, 0.12f, 0x0002u },
			{ 53.95f, 0.12f, 0x0002u },
			{ 54.50f, 0.12f, 0x1000u },
			{ 56.30f, 0.12f, 0x2000u },
			// START resumes the race
			{ 57.20f, 0.12f, 0x0010u },
		};
		static const FAutoPadHold Holds[] =
		{
			{ 36.90f, 41.30f, 0, 0, 0, 255 },
			{ 37.90f, 38.50f, 14000, 0, 0, 255 },
			{ 39.30f, 39.80f, -9000, 0, 0, 255 },
			{ 39.90f, 40.40f, 6000, 0, 0, 255 },
		};
		FFuelPadRaw R;
		R.bConnected = true;
		for (const FAutoPadPress& P : Presses)
		{
			if (T >= P.T0 && T < P.T0 + P.Dur) R.Buttons |= P.Bits;
		}
		for (const FAutoPadHold& H : Holds)
		{
			if (T >= H.T0 && T < H.T1)
			{
				R.ThumbLX = H.LX;
				R.ThumbLY = H.LY;
				R.LeftTrigger = FMath::Max(R.LeftTrigger, H.LT);
				R.RightTrigger = FMath::Max(R.RightTrigger, H.RT);
			}
		}
		return R;
	}
}

void AFuelGameMode::TickAutoDemo(float Dt)
{
	// P5: deferred-boot tour (`-AutoDemo -AutoMode=16|boot`): proves the title/location/event menus run with NO world
	// (World == nullptr), then walks the loading pipeline (registry -> async prefetch -> stepwise world build ->
	// spawn -> ready gate) and captures the loading screen, then confirms the race starts with a ready world.
	if (AutoMode == 16)
	{
		if (AutoStage == 0) { AutoStage = 1; AutoStageTime = 0.f; AutoShotIdx = 0; UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA start: world=%d player=%d"), World ? 1 : 0, Player ? 1 : 0); return; }
		if (AutoStage == 1)
		{
			AutoStageTime += Dt;
			switch (AutoShotIdx)
			{
			case 0: if (AutoStageTime >= 2.2f) { UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA title shot: world=%d player=%d"), World ? 1 : 0, Player ? 1 : 0); TakeShot(TEXT("B01_Title_NoWorld")); ++AutoShotIdx; } break;
			case 1: if (AutoStageTime >= 3.3f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
			case 2: if (AutoStageTime >= 4.9f) { TakeShot(TEXT("B02_Locations_NoWorld")); ++AutoShotIdx; } break;
			case 3: if (AutoStageTime >= 5.8f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
			case 4: if (AutoStageTime >= 7.4f) { TakeShot(TEXT("B03_Events_NoWorld")); ++AutoShotIdx; } break;
			case 5: if (AutoStageTime >= 8.3f) { MenuInput(0, 0, true, false); ++AutoShotIdx; } break;
			default: break;
			}
			if (AutoShotIdx >= 6 && Flow == EFuelFlow::Loading)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA loading started t=%.2f world=%d"), AutoStageTime, World ? 1 : 0);
				AutoStage = 2; AutoShotIdx = 0; AutoStageTime = 0.f;
			}
			return;
		}
		if (AutoStage == 2)
		{
			if (AutoShotIdx == 0 && LoadShownProgress >= 0.12f) { TakeShot(TEXT("B04_Loading_Assets")); ++AutoShotIdx; }
			else if (AutoShotIdx == 1 && LoadShownProgress >= 0.62f) { TakeShot(TEXT("B05_Loading_World")); ++AutoShotIdx; }
			else if (AutoShotIdx == 2 && LoadShownProgress >= 0.93f) { TakeShot(TEXT("B06_Loading_Ready")); ++AutoShotIdx; }
			else if (AutoShotIdx == 3 && Flow == EFuelFlow::Countdown && IsCountdownWarmup())
			{
				// P7: loading screen still covers the start-grid view while the entry gate drains/during render settle
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] BootQA warmup shot: gate jobs=%d stage=%d resourcesReady=%d"), GetEntryGateJobs(), GateStage, IsEntryResourcesReady() ? 1 : 0);
				TakeShot(TEXT("B06b_Warmup_TrackView"));
				++AutoShotIdx;
			}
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

	// P1: fixed-vantage performance audit (`-AutoDemo -AutoMode=perf [-AutoRaceTime=12]`): drives the SS2 hero
// straight on autopilot for N seconds, logs average frame time / FPS and exits.
	if (AutoMode == 12)
	{
		if (AutoStage == 0)
		{
			AutoEvent = 0;
			StartEvent(0);
			AutoStage = 1; AutoShotIdx = 0;
			AutoStageTime = 0.f; AutoStatA = 0.f; AutoStatB = 0.f; AutoPhaseTime = 0.f;
			return;
		}
		if (Flow != EFuelFlow::Racing || !Player || !World) return;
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
			AutoStage = 2; AutoStageTime = 0.f; AutoShotIdx = 0;
			return;
		}
		AutoStageTime += Dt;
		// P10: measure the RAW frame delta (UWorld delta, not the 50 ms gameplay-clamped Dt). The old metric saturated at
		// 50.00 ms / 20.0 fps whenever the frame took longer, which hid every change in the slow (>50 ms) regime.
		const float RawDt = GetWorld() ? GetWorld()->GetDeltaSeconds() : Dt;
		AutoStatA += RawDt * 1000.f;
		AutoStatB += 1.f;
		AutoPhaseTime += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()); // GPU frame time (last completed frame)
		// P10 QA-only: env FR_PROFILE_GPU=1 → fire the engine's ProfileGPU table ~3 s into the perf window (needs WITH_PROFILEGPU).
		if (AutoShotIdx < 2 && AutoStageTime >= 3.0f + 0.5f * AutoShotIdx)
		{
			++AutoShotIdx;
			if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PROFILE_GPU")).IsEmpty())
			{
				GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
				UE_LOG(LogTemp, Display, TEXT("[FuelRace] PROFILE_GPU requested #%d"), AutoShotIdx);
			}
		}
		// P11 QA: optional driving screenshots (`FR_PERF_SHOTS=1`) to inspect wheel dust trails / scatter while moving.
		// Env-gated so the plain perf metric path stays untouched (no screenshot hitch in the timing window).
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
		if (AutoStageTime >= FMath::Max(5.f, AutoRaceCaptureTime))
		{
			const float AvgMs = AutoStatA / FMath::Max(1.f, AutoStatB);
			const float GpuMs = AutoPhaseTime / FMath::Max(1.f, AutoStatB);
			UE_LOG(LogTemp, Display, TEXT("[FuelRace] PERF avg=%.2f ms (%.1f fps) gpu=%.2f ms cpu=%.2f ms frames=%.0f window=%.1fs mode=perf raw=1"),
				AvgMs, 1000.f / FMath::Max(0.001f, AvgMs), GpuMs, AvgMs - GpuMs, AutoStatB, AutoStageTime);
			ExitAutoDemo();
		}
		return;
	}

	// QA: static collider clearance audit against the Sinai racing line (logs BLOCK / TIGHT entries, then exits).
	if (AutoMode == 8)
	{
		if (AutoStage == 0)
		{
			AutoStage = 1;
			if (World) World->LogRouteClearance(6.0f, 1.15f);
		}
		AutoStageTime += Dt;
		if (AutoStageTime > 0.6f) ExitAutoDemo();
		return;
	}

	// Dev cell jump: park on one QA-matrix cell and take a single shot, so a defect inside one 100 m cell can be
	// inspected in ~20 s instead of replaying the whole 10-stage rally.
	if (AutoMode == 11)
	{
		if (AutoStage == 0)
		{
			AutoEvent = 0;
			StartEvent(0);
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
			if (AutoStageTime <= 0.f)
			{
				AutoStageTime = 2.4f;
				float CX = 0.f, CY = 0.f;
				if (!FFuelTerrain::SinaiGridCenterCm(AutoCellName, CX, CY))
				{
					UE_LOG(LogTemp, Error, TEXT("[FuelRace] cell jump: bad -Cell=%s (expected A1..S20)"), *AutoCellName);
					ExitAutoDemo();
					return;
				}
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

	// P2: scripted location -> event menu walk (verifies the two-step flow + the new UI pages with real screenshots).
	if (AutoMode == 15)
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
		case 0: if (AutoStageTime >= 1.6f) { TakeShot(TEXT("M01_Root")); AutoShotIdx++; } break;
		case 1: if (AutoStageTime >= 2.3f) { MenuInput(0, 0, true, false); AutoShotIdx++; } break;
		case 2: if (AutoStageTime >= 4.0f) { TakeShot(TEXT("M02_Locations_Sinai")); AutoShotIdx++; } break;
		case 3: if (AutoStageTime >= 4.7f) { MenuInput(0, 1, false, false); AutoShotIdx++; } break;
		case 4: if (AutoStageTime >= 6.3f) { TakeShot(TEXT("M03_Locations_Prime")); AutoShotIdx++; } break;
		case 5: if (AutoStageTime >= 7.0f) { MenuInput(0, 1, false, false); MenuInput(0, 0, true, false); AutoShotIdx++; } break;
		case 6: if (AutoStageTime >= 8.8f) { TakeShot(TEXT("M04_Events_Sinai")); AutoShotIdx++; } break;
		case 7: if (AutoStageTime >= 9.5f) { MenuInput(0, 1, false, false); AutoShotIdx++; } break;
		case 8: if (AutoStageTime >= 11.1f) { TakeShot(TEXT("M05_Events_Sinai_2")); AutoShotIdx++; } break;
		case 9: if (AutoStageTime >= 11.8f) { MenuInput(1, 0, false, false); AutoShotIdx++; } break;
		case 10: if (AutoStageTime >= 13.4f) { TakeShot(TEXT("M06_Events_Prime")); AutoShotIdx++; } break;
		case 11: if (AutoStageTime >= 14.2f) { MenuInput(0, 0, false, true); AutoShotIdx++; } break;
		case 12: if (AutoStageTime >= 15.9f) { TakeShot(TEXT("M07_Locations_Back")); AutoShotIdx++; } break;
		case 13: if (AutoStageTime >= 17.5f) { ExitAutoDemo(); AutoShotIdx++; } break;
		default: break;
		}
		return;
	}

	// UI + gamepad tour: options page driven by a synthetic XInput pad, then a gamepad-driven Free Ride.
	if (AutoMode == 5)
	{
		if (AutoStage == 0)
		{
			AutoStage = 1;
			AutoStageTime = 0.f;
			AutoShotIdx = 0;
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
		AutoPadRaw = BuildAutoUiPad(AutoStageTime);
		struct FUiShot { float T; const TCHAR* Name; };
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
		if (AutoShotIdx < ShotCount && AutoStageTime >= Shots[AutoShotIdx].T)
		{
			TakeShot(Shots[AutoShotIdx].Name);
			AutoShotIdx++;
		}
		if (AutoStageTime > 59.5f)
		{
			ExitAutoDemo();
		}
		return;
	}

	// Sandstorm engine capture: SS2 dunes vantage, parked hero frame while the storm ramps up + tornado approaches,
	// sand drifts / flying stones accumulate, then autopilot drives through the storm. Logs engine + frame metrics.
	if (AutoMode == 9)
	{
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
			World->SetWeather(EFuelWeather::Sandstorm, true);
			AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA start pos=(%.0f,%.0f,%.0f) fx=%s"), P.X, P.Y, P.Z,
				*World->GetSandstormDiag());
			return;
		}
		AutoStageTime += Dt;
		if (AutoStageTime > 0.8f) StormFrameMs.Add((double)Dt * 1000.0);
		if (AutoPhase == 1 && AutoStageTime >= 15.5f)
		{
			Player->SetFrozen(false);
			Player->SetControlsEnabled(true);
			Player->SetAutoPilot(true);
			AutoPhase = 2;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] StormQA autopilot engaged at t=%.1f"), AutoStageTime);
		}
		static const float StormShotTimes[7] = { 2.6f, 6.6f, 10.6f, 14.6f, 18.6f, 22.6f, 26.6f };
		if (AutoShotIdx < 7 && AutoStageTime >= StormShotTimes[AutoShotIdx])
		{
			World->LogSandstormMetrics(FString::Printf(TEXT("storm t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
			TakeShot(FString::Printf(TEXT("Storm_%02d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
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
	if (AutoMode == 10)
	{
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
			World->SetWeather(EFuelWeather::Clear, true);
			AutoPhase = 1; AutoStageTime = 0.f; AutoShotIdx = 0;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA start pos=(%.0f,%.0f,%.0f)"), P.X, P.Y, P.Z);
			return;
		}
		AutoStageTime += Dt;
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
			SandboxActor = GetWorld()->SpawnActor<AFuelSandboxActor>(AFuelSandboxActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Sp2);
			if (SandboxActor) SandboxActor->InitSandbox(CamLoc, CamFwd);
			AutoPhase = 2; AutoStageTime = 0.f;
			UE_LOG(LogTemp, Log, TEXT("[FuelRace] SandboxQA initialized cam=(%.0f,%.0f,%.0f) fwd=(%.2f,%.2f,%.2f)"),
				CamLoc.X, CamLoc.Y, CamLoc.Z, CamFwd.X, CamFwd.Y, CamFwd.Z);
			return;
		}
		if (AutoPhase < 2 || !SandboxActor) return;
		if (AutoStageTime > 1.0f) SbFrameMs.Add((double)Dt * 1000.0);
		static const float SbShotTimes[6] = { 2.5f, 5.5f, 8.5f, 11.5f, 14.5f, 17.5f };
		if (AutoShotIdx < 6 && AutoStageTime >= SbShotTimes[AutoShotIdx])
		{
			SandboxActor->LogDiag(*FString::Printf(TEXT("sandbox t=%.1f shot=%d"), AutoStageTime, AutoShotIdx + 1));
			TakeShot(FString::Printf(TEXT("Sandbox_%02d"), AutoShotIdx + 1));
			++AutoShotIdx;
		}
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

	// 40 km map scale tour (`-AutoMode=overview`): high free cameras showing the Red Sea shelf, far ergs,
	// Gaea mountain rim and the rally corridor footprint. Uses the same single-instance QA harness.
	if (AutoMode == 13)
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
		APlayerController* OPC = UGameplayStatics::GetPlayerController(this, 0);
		if (!OPC) return;
		if (AutoStage == 1)
		{
			if (Flow != EFuelFlow::Racing) return;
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
			if (AutoStageTime >= 2.2f) { TakeShot(TEXT("Overview_Coast_40km")); AutoStage = 3; AutoStageTime = 0.f; }
			return;
		}
		if (AutoStage == 3 && OverviewCam)
		{
			AutoStageTime += Dt;
			if (AutoStageTime >= 0.7f)
			{
				OverviewCam->SetActorLocationAndRotation(FVector(FuelConst::SinaiOriginXCm + 200000.f, -500000.f, 880000.f), FRotator(-17.f, 28.f, 0.f));
				AutoStage = 4; AutoStageTime = 0.f;
			}
			return;
		}
		if (AutoStage == 4 && OverviewCam)
		{
			AutoStageTime += Dt;
			if (AutoStageTime >= 1.6f) { TakeShot(TEXT("Overview_Erg_40km")); AutoStage = 5; AutoStageTime = 0.f; }
			return;
		}
		if (AutoStage == 5 && OverviewCam)
		{
			AutoStageTime += Dt;
			if (AutoStageTime >= 0.7f)
			{
				OverviewCam->SetActorLocationAndRotation(FVector(FuelConst::SinaiOriginXCm + 80000.f, -180000.f, 300000.f), FRotator(-40.f, 12.f, 0.f));
				AutoStage = 6; AutoStageTime = 0.f;
			}
			return;
		}
		if (AutoStage == 6 && OverviewCam)
		{
			AutoStageTime += Dt;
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
			if (AutoStageTime >= 1.6f) { TakeShot(TEXT("DuneRidge_SS08_Air")); AutoStage = 11; AutoStageTime = 0.f; }
			return;
		}
		if (AutoStage == 11)
		{
			AutoStageTime += Dt;
			if (AutoStageTime >= 0.9f) ExitAutoDemo();
		}
		return;
	}

	// Direct race capture mode: skip menus, start the chosen event with autopilot.
	if (AutoMode == 1)
	{
		if (AutoStage == 0)
		{
			StartEvent(AutoEvent);
			if (Player) Player->SetAutoPilot(true);
			AutoStage = 1;
			AutoStageTime = 0.f;
			AutoShotIdx = 0;
			return;
		}
		if (Flow == EFuelFlow::Racing)
		{
			AutoStageTime += Dt;
			static const float Times[4] = { 3.0f, 9.5f, 17.0f, 25.0f };
			if (AutoShotIdx < 4 && AutoStageTime >= Times[AutoShotIdx])
			{
				TakeShot(FString::Printf(TEXT("Auto_Race_%02d"), AutoShotIdx + 1));
				AutoShotIdx++;
			}
			if (AutoStageTime > AutoRaceCaptureTime + 1.6f)
			{
				ExitAutoDemo();
			}
		}
		else if (Flow == EFuelFlow::Results)
		{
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

	// Sinai 10-stage autopilot tour: drive Event 0 end to end, one shot at the start grid and one whenever a gate is cleared.
	// Pitch / stability measurement on one Sinai stage: -AutoMode=pitch -AutoEvent=<stage 0..9> [-NoPitchFix].
	// Teleports the player to the stage entry, hands control to the QA autopilot for 16 s and logs peak/mean body pitch.
	if (AutoMode == 6)
	{
		if (AutoStage == 0)
		{
			StartEvent(0);
			if (Player) Player->SetAutoPilot(false);
			AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
			return;
		}
		if (Flow != EFuelFlow::Racing || !Player) return;
		if (AutoPhase == 0)
		{
			int32 Stage = AutoEvent;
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
			if (AutoPhaseTime >= 0.35f) ExitAutoDemo();
		}
		return;
	}

	// Collision QA: (A) plough across the SS1 barrier line / flag poles (knockable props),
	// (B) drive into the SS10 finish-gantry tower leg (static collider) and verify the stop/bounce.
	if (AutoMode == 7)
	{
		if (AutoStage == 0)
		{
			StartEvent(0);
			if (Player) Player->SetAutoPilot(false);
			AutoStage = 1; AutoPhase = 0; AutoPhaseTime = 0.f; AutoShotIdx = 0;
			return;
		}
		if (Flow != EFuelFlow::Racing || !Player) return;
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
			if (AutoPhaseTime >= 0.4f) ExitAutoDemo();
			break;
		}
		}
		return;
	}

	if (AutoMode == 3)
	{
		if (AutoStage == 0)
		{
			AutoEvent = 0;
			StartEvent(0);
			if (Player) Player->SetAutoPilot(true);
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
				const int32 NS = FFuelTracks::NearestSampleIndex(0, FVector(PM.X * 100.f, PM.Y * 100.f, 0.f));
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] sinai diag seq=%d sample=%d/%d pos=(%.0f,%.0f,%.0f) spd=%.1f flip=%.1f stuck=%.1f resets=%d"),
					Player->RaceSeq, NS, FFuelTracks::Get(0).Samples.Num(), PM.X, PM.Y, PM.Z,
					Player->GetForwardSpeed(), Player->FlipTimer, Player->StuckTimer, Player->Resets);
			}
			if (AutoShotIdx == 0 && AutoStageTime >= AutoStartDelay)
			{
				TakeShot(TEXT("SS01_Start"));
				AutoShotIdx = 1;
			}
			if (Player->RaceSeq > AutoLastSeq)
			{
				AutoLastSeq = Player->RaceSeq;
				if (AutoLastSeq < FuelConst::SinaiStageCount)
				{
					AutoPendingShotName = FString::Printf(TEXT("SS%02d_Stage"), AutoLastSeq + 1);
					AutoPendingShotTimer = 1.5f;
				}
			}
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
			if (AutoStageTime > AutoRaceCaptureTime)
			{
				UE_LOG(LogTemp, Log, TEXT("[FuelRace] Sinai tour timeout at seq=%d stageTime=%.1f"), Player->RaceSeq, AutoStageTime);
				ExitAutoDemo();
			}
		}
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

	// 24h day/night + dynamic weather tour: one parked camera per clock hour (sunrise → noon → golden hour → night).
	if (AutoMode == 14)
	{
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

	// P6 wind/sand-flow probe (`-AutoDemo -AutoMode=17|wind`): parked on the SS02 dune vantage, three frames 2.2 s apart.
	// With FR_WIND_BOOST amplifying the wind level, consecutive frames prove the terrain-shader flow is animating (ripple
	// creep, gust sheets, saltation streaks, spindrift) while the camera, car and HUD stay fixed between captures.
	if (AutoMode == 17)
	{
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
				if (World) { P = World->SinaiStagePointCm(1, 0.12f, &D); } // SS02 dunes hero vantage
				else { P = FFuelTracks::ControlPosCm(0, 5); D = FFuelTracks::ControlDir(0, 5); }
				Player->PlaceOnGround(P.X, P.Y, D, true);
				Player->RaceSeq = 1;
				AutoStageTime = 3.2f; // same settle as the photo tour (texture streaming)
			}
			AutoStageTime -= Dt;
			if (AutoStageTime <= 0.f)
			{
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

	// Sinai deterministic photo tour: park the player at each stage's signature point and capture it.
	if (AutoMode == 4)
	{
		static const int32 ShotCtrl[12] = { 0, 5, 13, 30, 32, 39, 46, 51, 57, 62, 64, 64 };
		static const int32 ShotStage[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9 };
		static const TCHAR* ShotName[12] = {
			TEXT("SS01_Start"), TEXT("SS02_Dunes"), TEXT("SS03_Canyon"), TEXT("SS04_Coast"),
			TEXT("SS05_Wadi"), TEXT("SS06_SaltFlat"), TEXT("SS07_Mountain"), TEXT("SS08_Maze"),
			TEXT("SS09_Gravel"), TEXT("SS10_City"), TEXT("SS10_Finish"), TEXT("SS10_FinishLine")
		};
		const int32 ShotCount = 12;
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
						static const float ShotFrac[12] = { 0.012f, 0.12f, 0.30f, 0.92f, 0.35f, 0.45f, 0.52f, 0.40f, 0.42f, 0.56f, 0.90f, 0.86f };
						if (World) { P = World->SinaiStagePointCm(ShotStage[AutoShotIdx], ShotFrac[AutoShotIdx], &D); if (AutoShotIdx == 3) D = FRotator(0.f, -46.f, 0.f).RotateVector(D); }
						else { P = FFuelTracks::ControlPosCm(0, Ctrl); D = FFuelTracks::ControlDir(0, Ctrl); }

						Player->PlaceOnGround(P.X, P.Y, D, true);
						// Keep the HUD stage strip in sync with the stage the shot belongs to.
						Player->RaceSeq = ShotStage[AutoShotIdx];
						// P1: 3.2 s settle so freshly revealed 4K ground / road textures finish streaming before the capture
						// (1.6 s caught low mips on teleports to a brand-new stage: SS03 / SS05 came out blurry).
						AutoStageTime = 3.2f;
					}
					AutoStageTime -= Dt;
					if (AutoStageTime <= 0.f)
					{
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

	// Sculta prop close-up tour: paddock shots at the start line + one stage-side shot.
	if (AutoMode == 18)
	{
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
						const FVector P0 = FFuelTracks::ControlPosCm(0, 0);
						const FVector D0 = FFuelTracks::ControlDir(0, 0).GetSafeNormal2D();
						const FVector R0(-D0.Y, D0.X, 0.f);
						FVector P, D;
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

	// Free ride weather tour
	if (AutoMode == 2)
	{
		if (AutoStage == 0)
		{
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

	// Default: title -> garage -> events -> race -> results tour
	switch (AutoStage)
	{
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
// ---------------------------------------------------------------------------------------------
// P1: difficulty, garage upgrades, free-ride sprint
// ---------------------------------------------------------------------------------------------

float AFuelGameMode::GetDifficultyScale() const
{
	switch (Save ? FMath::Clamp(Save->Difficulty, 0, 2) : 1)
	{
	case 0: return 0.94f;
	case 2: return 1.045f;
	default: return 1.0f;
	}
}

int32 AFuelGameMode::GetUpgradeLevel(int32 Vehicle, int32 Slot) const
{
	if (!Save || !Save->Upgrades.IsValidIndex(Vehicle * 3 + Slot)) return 0;
	return FMath::Clamp(Save->Upgrades[Vehicle * 3 + Slot], 0, 3);
}

int32 AFuelGameMode::GetUpgradeCost(int32 Level) const
{
	static const int32 Costs[3] = { 900, 1800, 3200 };
	return Costs[FMath::Clamp(Level, 0, 2)];
}

void AFuelGameMode::CycleUpgradeSlot(int32 Dir)
{
	GarageUpgradeSlot = ((GarageUpgradeSlot + Dir) % 3 + 3) % 3;
	PlayUISound(TEXT("SFX_UIMove"), 0.7f);
}

bool AFuelGameMode::TryBuyUpgrade(int32 Slot)
{
	if (!Save) return false;
	FFuelGraphics::EnsureValid(Save);
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot >= 0 ? Slot : GarageUpgradeSlot, 0, 2);
	const int32 Idx = V * 3 + S;
	const int32 Lv = Save->Upgrades[Idx];
	static const FLinearColor Gold(1.f, 0.72f, 0.12f);
	const TCHAR* PartName = S == 0 ? TEXT("ENGINE") : (S == 1 ? TEXT("TYRES") : TEXT("NITRO"));
	if (Lv >= 3)
	{
		ShowBanner(FFuelLoc::T(TEXT("UPGRADE MAXED")), FFuelLoc::Tf(TEXT("%s ALREADY LEVEL 3 / 3"), PartName), 1.6f, Gold);
		PlayUISound(TEXT("SFX_UIBack"), 0.7f);
		return false;
	}
	const int32 Cost = GetUpgradeCost(Lv);
	if (Save->Credits < Cost)
	{
		ShowBanner(FFuelLoc::T(TEXT("NOT ENOUGH CREDITS")), FFuelLoc::Tf(TEXT("NEED %d  //  HAVE %d"), Cost, Save->Credits), 1.8f, FLinearColor(1.f, 0.3f, 0.1f));
		PlayUISound(TEXT("SFX_UIBack"), 0.8f);
		return false;
	}
	Save->Credits -= Cost;
	Save->Upgrades[Idx] = Lv + 1;
	SaveProfile();
	if (Player)
	{
		Player->SetUpgrades(Save->Upgrades[V * 3 + 0], Save->Upgrades[V * 3 + 1], Save->Upgrades[V * 3 + 2]);
	}
	ShowBanner(FFuelLoc::Tf(TEXT("%s UPGRADED"), PartName), FFuelLoc::Tf(TEXT("LEVEL %d / 3  //  -%d CREDITS"), Lv + 1, Cost), 2.0f, Gold);
	PlayUISound(TEXT("SFX_UIConfirm"), 0.85f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] UPGRADE vehicle=%d slot=%s -> Lv%d cost=%d credits=%d"), V, PartName, Lv + 1, Cost, Save->Credits);
	return true;
}

void AFuelGameMode::StartFreeRideSprint()
{
	if (!Save || Flow != EFuelFlow::FreeRide || bSprintActive) return;
	bSprintActive = true;
	SprintTimeLeft = 90.f;
	SprintStartCaches = CountSetBits(Save->CollectedMask);
	ShowBanner(FFuelLoc::T(TEXT("90 SECOND SPRINT")), FFuelLoc::Tf(TEXT("SECURE AS MANY CACHES AS POSSIBLE  //  BEST %d"), Save->FreeRideSprintBest), 2.6f, FLinearColor(1.f, 0.45f, 0.08f));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.8f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPRINT start caches=%d best=%d"), SprintStartCaches, Save->FreeRideSprintBest);
}
