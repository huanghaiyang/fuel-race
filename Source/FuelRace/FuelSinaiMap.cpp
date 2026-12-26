// Sinai desert rally map (Event 0) — every builder and runtime state that belongs to THIS map only.
// Extracted from FuelWorld.cpp so each map lives in its own file / actor. AFuelWorld keeps shared services
// (prop factory SpawnPropAt/ApplyPalette, scene collider registry, lighting, weather, sandstorm, particles).
#include "FuelSinaiMap.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "Async/ParallelFor.h"
#include "FuelSinaiInternal.h"


// =================================================================================================
// FFuelSinaiRouteSampler
// =================================================================================================
void FFuelSinaiRouteSampler::Init(int32 InEventIdx)
{
	EventIdx = (InEventIdx < 0) ? FFuelTracks::GetActiveEvent() : InEventIdx;
	if (!FFuelTracks::IsSinaiEvent(EventIdx)) EventIdx = 0;
	T = &FFuelTracks::Get(EventIdx);
	const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
	NumStages = FMath::Clamp(Def.GateControls.Num(), 1, FuelConst::SinaiStageCount);
	for (int32 K = 0; K <= FuelConst::SinaiStageCount; ++K) GateSample[K] = 0;
	GateSample[0] = T->ControlToSample.IsValidIndex(0) ? T->ControlToSample[0] : 0;
	for (int32 K = 0; K < NumStages; ++K)
	{
		const int32 Ctrl = FFuelTracks::GateControl(EventIdx, K);
		GateSample[K + 1] = T->ControlToSample.IsValidIndex(Ctrl) ? T->ControlToSample[Ctrl] : T->Samples.Num() - 1;
	}
}

float FFuelSinaiRouteSampler::StageStartDist(int32 Stage) const
{
	return T->SampleDistances[GateSample[FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1))]];
}

float FFuelSinaiRouteSampler::StageLen(int32 Stage) const
{
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1));
	return FMath::Max(0.f, T->SampleDistances[GateSample[K + 1]] - T->SampleDistances[GateSample[K]]);
}

FVector FFuelSinaiRouteSampler::PosAt(int32 Stage, float AtM, FVector* OutDir, float LateralM) const
{
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, NumStages - 1));
	const int32 S0 = GateSample[K], S1 = GateSample[K + 1];
	const float D0 = T->SampleDistances[S0];
	const float Target = FMath::Clamp(D0 + AtM, D0, T->SampleDistances[S1]);
	int32 I = S0;
	while (I < S1 - 1 && T->SampleDistances[I + 1] < Target) ++I;
	const int32 J = FMath::Min(I + 1, S1);
	const float SegLen = FMath::Max(0.01f, T->SampleDistances[J] - T->SampleDistances[I]);
	const float A = FMath::Clamp((Target - T->SampleDistances[I]) / SegLen, 0.f, 1.f);
	const FVector P = FMath::Lerp(T->Samples[I], T->Samples[J], A);
	FVector D = FMath::Lerp(T->SampleDirs[I], T->SampleDirs[J], A);
	D.Z = 0.f;
	if (!D.Normalize()) D = FVector::ForwardVector;
	const FVector R(-D.Y, D.X, 0.f);
	FVector Out = P + R * (LateralM * 100.f);
	Out.Z = FFuelTerrain::SinaiMeshHeightCm(Out.X, Out.Y);
	if (OutDir) *OutDir = D;
	return Out;
}


// =================================================================================================
// AFuelSinaiMap
// =================================================================================================
AFuelSinaiMap::AFuelSinaiMap()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SinaiRoot"));
	RootComponent = SceneRoot;

	RoadMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiRoadMesh"));
	RoadMesh->SetupAttachment(SceneRoot);
	RoadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RoadMesh->SetMobility(EComponentMobility::Movable);
	RoadMesh->bUseAsyncCooking = false;

	// Tyre-track ribbon ring buffer (procedural quads laid just above the road behind the player's wheels).
	TireTrackMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TireTrackMesh"));
	TireTrackMesh->SetupAttachment(SceneRoot);
	TireTrackMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TireTrackMesh->SetMobility(EComponentMobility::Movable);
	TireTrackMesh->SetCastShadow(false);
	TireTrackMesh->bUseAsyncCooking = false;
	// P22: static procedural route ruts (印痕) — ~10 weaving wheel scars per event, one mesh section per rut.
	RutsMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RouteRutsMesh"));
	RutsMesh->SetupAttachment(SceneRoot);
	RutsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RutsMesh->SetMobility(EComponentMobility::Movable);
	RutsMesh->SetCastShadow(false);
	RutsMesh->bUseAsyncCooking = false;
#if !UE_BUILD_SHIPPING
	// Dev-only QA matrix overlay (cell outlines + A1..S20 labels); never cooked into Shipping builds.
	DevGridMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("DevGridMesh"));
	DevGridMesh->SetupAttachment(SceneRoot);
	DevGridMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DevGridMesh->SetMobility(EComponentMobility::Movable);
	DevGridMesh->SetCastShadow(false);
	DevGridMesh->bUseAsyncCooking = false;
	DevGridMesh->SetVisibility(false);
#endif
	SeaMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiSeaMesh"));
	SeaMesh->SetupAttachment(SceneRoot);
	SeaMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SeaMesh->SetMobility(EComponentMobility::Movable);
	SeaMesh->SetCastShadow(false);
	SeaMesh->bUseAsyncCooking = false;
	OverlayMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SinaiOverlayMesh"));
	OverlayMesh->SetupAttachment(SceneRoot);
	OverlayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OverlayMesh->SetMobility(EComponentMobility::Movable);
	OverlayMesh->bUseAsyncCooking = false;
	// P28: Verlet-simulated red cloth ribbons of the roadside dead-trunk route markers (one procedural mesh).
	RibbonMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RouteRibbonMesh"));
	RibbonMesh->SetupAttachment(SceneRoot);
	RibbonMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RibbonMesh->SetMobility(EComponentMobility::Movable);
	RibbonMesh->SetCastShadow(false);
	RibbonMesh->bUseAsyncCooking = false;
	RibbonMesh->SetBoundsScale(50.f);
}

void AFuelSinaiMap::Build(AFuelWorld* InHost)
{
	Host = InHost;
	BuildTerrain();
	BuildCorridorMesh();
	BuildHorizonLand();
	BuildSea();
	BuildRoad();
	BuildOverlays();
	BuildProps();
	BuildDecor();
	// P8: dev QA grid is lazy (built on first FuelGrid 1 / cell QA jump); -BuildDevGrid forces it up front.
	if (FParse::Param(FCommandLine::Get(), TEXT("BuildDevGrid"))) BuildDevGrid();
}

void AFuelSinaiMap::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Host) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	// Live tyre tracks behind the player's wheels on the Sinai road ribbon + dev QA grid label LOD.
	UpdateTireTracks(Dt);
	UpdateClothFlags(Dt);
	UpdateRouteMarkers(Dt);
	UpdateDevGridLabels();
	// P24: runtime streamed desert scatter (generate / re-level / release cells around the camera on a budget).
	UpdateScatterStream(Dt);
}

FVector AFuelSinaiMap::StagePointCm(int32 Stage, float Fraction, FVector* OutDir) const
{
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, RS.NumStages - 1));
	return RS.PosAt(K, RS.StageLen(K) * FMath::Clamp(Fraction, 0.f, 1.f), OutDir);
}

float AFuelSinaiMap::StageLengthM(int32 Stage) const
{
	FFuelSinaiRouteSampler RS;
	RS.Init(FFuelTracks::GetActiveEvent());
	const int32 K = FMath::Clamp(Stage, 0, FMath::Max(0, RS.NumStages - 1));
	return RS.StageLen(K);
}

void AFuelSinaiMap::SetRoadVisible(bool bVisible)
{
	// P11: no ribbon -> never show RoadMesh (empty anyway); tyre tracks still clear when hidden.
	if (RoadMesh) RoadMesh->SetVisibility(bVisible && bRoadRibbonEnabled);
	if (RutsMesh) RutsMesh->SetVisibility(bVisible);
	// P28: the dead-trunk ribbons belong to the route view exactly like the ruts
	if (RibbonMesh) RibbonMesh->SetVisibility(bVisible);
	if (MarkerStickISM) MarkerStickISM->SetVisibility(bVisible);
	if (!bVisible) ClearTireTracks();
}

void AFuelSinaiMap::SetDevGridVisible(bool bVisible)
{
	bDevGridVisible = bVisible;
	if (bVisible && !bDevGridBuilt) BuildDevGrid();
	if (DevGridMesh) DevGridMesh->SetVisibility(bVisible);
	for (UTextRenderComponent* Tx : DevGridLabels)
	{
		if (Tx) Tx->SetVisibility(bVisible);
	}
}
