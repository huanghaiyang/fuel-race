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
		else if (ModeStr == TEXT("hud")) AutoMode = 19; // P15 HUD redesign capture tour
		else if (ModeStr == TEXT("garage2")) AutoMode = 20; // P16 tuning workshop + parts + event setup tour
		else if (ModeStr == TEXT("spray")) AutoMode = 21; // P19 wheel roostertail: gravel + sand grain spray QA
		else if (ModeStr == TEXT("fhprobe")) AutoMode = 22; // P21 hollow-scatter close-up probe (FH rock / plant albedo calibration)
		else if (ModeStr == TEXT("cel")) AutoMode = 23; // P27 celestial QA: free camera aimed at sun / moon + facing-sun vignette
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
	// P16: make sure the persisted tuning sliders / part options exist and are in range.
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());

	// Graphics / display profile. Captures always run on a fixed preset at the command-line resolution
	// so screenshots stay deterministic: the Sinai photo tour (AutoMode 4) renders on ULTRA for the hero
	// shots, every other automated capture runs on HIGH. The interactive game restores the player's saved setup.
	if (bAutoDemo && AutoMode != 5)
	{
		FFuelGraphics::ResetDefaults(Save);
		if (AutoMode == 4 || AutoMode == 9 || AutoMode == 10 || AutoMode == 17 || AutoMode == 18 || AutoMode == 21 || AutoMode == 22) FFuelGraphics::CyclePreset(Save, 1); // HIGH -> ULTRA (sandstorm hero shots too; wind probe matches SS02 ULTRA; P19 spray close-ups too; P21 FH scatter probe)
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
	// P16: live-preview the saved tuning sliders + part pack (aero kit hides the roof kit / wing mesh).
	ApplyGarageSetupToShowroom();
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
