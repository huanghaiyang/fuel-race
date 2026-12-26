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


void AFuelGameMode::TickAutoDemo(float Dt)
{
	// P17: one helper per -AutoMode (FuelAutoDemoMenu / Drive / Misc .cpp); the legacy default tour runs otherwise.
	if (AutoMode == 20) { AutoDemoGarage2(Dt); return; }
	if (AutoMode == 16) { AutoDemoBoot(Dt); return; }
	if (AutoMode == 12) { AutoDemoPerf(Dt); return; }
	if (AutoMode == 8) { AutoDemoCol(Dt); return; }
	if (AutoMode == 11) { AutoDemoCell(Dt); return; }
	if (AutoMode == 15) { AutoDemoMenuTour(Dt); return; }
	if (AutoMode == 5) { AutoDemoUI(Dt); return; }
	if (AutoMode == 9) { AutoDemoStorm(Dt); return; }
	if (AutoMode == 10) { AutoDemoSandbox(Dt); return; }
	if (AutoMode == 13) { AutoDemoOverview(Dt); return; }
	if (AutoMode == 1) { AutoDemoRace(Dt); return; }
	if (AutoMode == 6) { AutoDemoPitch(Dt); return; }
	if (AutoMode == 7) { AutoDemoHit(Dt); return; }
	if (AutoMode == 3) { AutoDemoSinai(Dt); return; }
	if (AutoMode == 14) { AutoDemoDayCycle(Dt); return; }
	if (AutoMode == 23) { AutoDemoCelestial(Dt); return; }
	if (AutoMode == 17) { AutoDemoWind(Dt); return; }
	if (AutoMode == 4) { AutoDemoPhoto(Dt); return; }
	if (AutoMode == 18) { AutoDemoProps(Dt); return; }
	if (AutoMode == 19) { AutoDemoHud(Dt); return; }
	if (AutoMode == 21) { AutoDemoSpray(Dt); return; }
	if (AutoMode == 22) { AutoDemoFHProbe(Dt); return; }
	if (AutoMode == 2) { AutoDemoFreeRide(Dt); return; }
	AutoDemoDefault(Dt);
}
