#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "ProceduralMeshComponent.h"
#include "FuelSinaiMap.generated.h"

class AFuelWorld;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTextRenderComponent;

/** Samples one Sinai event's rally ribbon (open route) by stage and metres travelled into that stage. */
struct FUELRACE_API FFuelSinaiRouteSampler
{
	const FTrackData* T = nullptr;
	int32 EventIdx = 0;
	int32 NumStages = FuelConst::SinaiStageCount;
	int32 GateSample[FuelConst::SinaiStageCount + 1]; // sample index of the stage start / finish boundaries

	void Init(int32 InEventIdx = -1);
	float StageStartDist(int32 Stage) const;
	float StageLen(int32 Stage) const;
	// World cm on the centreline (or LateralM to the right) at AtM metres into Stage; snaps Z to the carved terrain.
	FVector PosAt(int32 Stage, float AtM, FVector* OutDir = nullptr, float LateralM = 0.f) const;
};

/**
 * Sinai desert rally map (Event 0) — owns every map-specific asset and builder:
 *   - 1024^2 vertex terrain split into 4x4 chunks, Red Sea surface, 10-stage road ribbon and ground overlays
 *   - live tyre tracks laid onto the road ribbon, dev-only QA grid matrix (A1..S20 cells + labels)
 *   - every Sinai bridge/gantry, grandstand, barrier, flag row, dune marker, lamp, tent, palm, boulder, cliff,
 *     Poly Haven scanned rock, Sharm El-Sheikh city block and sponsor hoarding (instanced batches)
 * AFuelWorld only provides shared services (prop factory, scene-collider registry, lighting/weather/sandstorm).
 */
UCLASS()
class FUELRACE_API AFuelSinaiMap : public AActor
{
	GENERATED_BODY()

public:
	AFuelSinaiMap();
	virtual ~AFuelSinaiMap();
	virtual void Tick(float DeltaSeconds) override;

	/** Builds the whole map. Host must be the AFuelWorld that owns this map (shared prop / collider services). */
	void Build(AFuelWorld* InHost);

	// World-cm point on the stage centreline at Fraction (0..1) of that stage's length, on the carved terrain.
	FVector StagePointCm(int32 Stage, float Fraction, FVector* OutDir = nullptr) const;
	// Length of sampler stage K (ctrl GateControl[K-1] -> GateControl[K]); stage 0 = SS1 ... stage 9 = SS10. Metres.
	float StageLengthM(int32 Stage) const;

	/**
	 * Road ribbon visibility (route view: Event 0 or the free-roam / menu backdrop show it). Also clears tyre tracks when hidden.
	 * P11: the road texture ribbon is retired for now (bRoadRibbonEnabled = false): stages drive on the terrain material itself,
	 * RoadMesh stays empty and the RM assets / BuildRoadForEvent code are kept for an easy re-enable.
	 */
	static constexpr bool bRoadRibbonEnabled = false;
	// P28 dead-trunk roadside markers: red ribbon strip grid (3 x 13 vertices, single knotted pin vertex)
	static constexpr int32 RibNX = 2;
	static constexpr int32 RibNY = 12;
	static constexpr int32 RibVerts = (RibNX + 1) * (RibNY + 1);
	void SetRoadVisible(bool bVisible);
	void BuildRoadForEvent(int32 EvIdx);
	void BuildCorridorMeshForEvent(int32 EvIdx);
	/** Dev-only QA grid matrix (100 m cells A1..S20) visibility toggle; no-op in Shipping builds. */
	void SetDevGridVisible(bool bVisible);
	bool IsDevGridVisible() const { return bDevGridVisible; }

protected:
	friend class AFuelWorld; // P5 staged build: AFuelWorld::RunBuildStep drives the sub-builders one step per frame
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	// 4x4 terrain chunk components so frustum / shadow culling can drop ~half of the 1024^2-vertex terrain per view.
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> TerrainChunks;
	// <=2.5 m detail mesh within +-100 m of every stage (2.5 m along the route, 2.5 m lateral near the road,
	// coarser out to 100 m). Rides the exact height field; hides the 19.5 m base terrain triangles near play.
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> CorridorChunks;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SeaMesh;
	// Non-playable low-detail desert skirt from the 40 km edge out to the horizon (hides the square map boundary).
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> HorizonLandMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> OverlayMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RoadMesh;
	// Live tyre tracks laid onto the road ribbon behind the player's wheels (ring buffer of quads).
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TireTrackMesh;
	// P22: ~10 procedural route ruts (印痕) per event: weaving wheel scars that guide the racing line.
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RutsMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> RouteRutsMaster;
	// Dev-only (non-shipping) QA grid over the Sinai route region: 100 m cell outlines + cell id labels (A1..S20).
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> DevGridMesh;
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> DevGridLabels;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> SinaiISMs;
	UPROPERTY() TObjectPtr<UMaterialInterface> RoadMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> GroundMaster;
	// Vertex-alpha feathered variant of M_SinaiGround (translucent, surface-per-pixel lit); strips dissolve into the terrain edge.
	UPROPERTY() TObjectPtr<UMaterialInterface> GroundBlendMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> SeaMaster;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> MapMIDs;
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> MIDCache;
	UPROPERTY() TObjectPtr<AFuelWorld> Host;

	void BuildTerrain();
	void BuildCorridorMesh();
	void BuildHorizonLand();
	void BuildSea();
	void BuildRoad();
	void BuildRouteRuts(int32 EvIdx);
	void InitTireTrackMesh();
	void ClearTireTracks();
	void UpdateTireTracks(float Dt);
	void BuildOverlays();
	void BuildProps();
	void BuildDevGrid();
	void UpdateDevGridLabels();

	UMaterialInstanceDynamic* MakeSurfaceMID(UMaterialInterface* Master, const TCHAR* TexName, const TCHAR* CacheKey, float UVScale = 1.f, const FLinearColor* Tint = nullptr);
	UInstancedStaticMeshComponent* SpawnISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant = -1);
	UInstancedStaticMeshComponent* SpawnTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale = 1.f);
	// Sculta-authored ground props (SM_Prop_*): keep their own PBR instances (MI_Prop_*), never palette-overridden.
	UInstancedStaticMeshComponent* SpawnPropISM(const TCHAR* MeshName, const TArray<FTransform>& Xf);
	void BuildScultaProps();
	// P11: PolyForge-downloaded Poly Haven desert scatters (SM_FH_* rocks / plants / items) on HISM batches
	// (cluster culling + per-component max draw distance for off-screen / far-away culling).
	// P24: component factory only — instances are added / removed at run time by the streamer below.
	UHierarchicalInstancedStaticMeshComponent* CreateFHScatterComponent(const TCHAR* MeshName, int32 TexCount, bool bFoliage, float CullCm, bool bCastShadow, const TCHAR* TexBaseOverride = nullptr);
	void BuildDesertScatter();
	// P24 runtime streamed scatter (FuelSinaiScatterStream.cpp): cells around the camera are generated on a frame
	// budget, re-levelled (near dense / mid / far silhouette) as the car approaches and released behind it.
	struct FFuelScatterStream;
	FFuelScatterStream* ScatterStream = nullptr;
	void InitScatterStream();
	void UpdateScatterStream(float Dt);

	// P2: Verlet cloth flags (Jakobsen 2001 "Advanced Character Physics"): one procedural mesh for every rally flag.
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> ClothMesh;
	static constexpr int32 ClothNX = 12;
	static constexpr int32 ClothNY = 8;
	static constexpr int32 ClothVertsPerFlag = (ClothNX + 1) * (ClothNY + 1);
	int32 ClothFlagCount = 0;
	TArray<FVector> ClothPos;
	TArray<FVector> ClothPrev;
	TArray<float> ClothPhase;
	TArray<FVector> ClothPinTop;
	// P3 cloth solver state: pole axis XY per flag + smoothed per-flag mean wind direction
	TArray<FVector2D> ClothPoleXY;
	TArray<FVector> ClothWindDir;
	float ClothSimTime = 0.f;
	TArray<FVector> ClothNormals;
	TArray<FVector2D> ClothUVs;
	TArray<FLinearColor> ClothColors;
	TArray<FProcMeshTangent> ClothTangents;
	void BuildClothFlags(const TArray<FTransform>& PoleXf);
	void UpdateClothFlags(float Dt);
	// P28: roadside dead-trunk route markers + Verlet-simulated red cloth ribbons (FuelSinaiRouteMarkers.cpp)
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RibbonMesh;
	UPROPERTY() TObjectPtr<UHierarchicalInstancedStaticMeshComponent> MarkerStickISM;
	int32 RibbonCount = 0;
	TArray<FVector> RibbonPos;
	TArray<FVector> RibbonPrev;
	TArray<FVector> RibbonPin;
	TArray<float> RibbonPhase;
	TArray<FVector> RibbonWindDir;
	TArray<FVector> RibbonNormals;
	TArray<FVector2D> RibbonUVs;
	TArray<FLinearColor> RibbonColors;
	TArray<FProcMeshTangent> RibbonTangents;
	TArray<uint8> RibbonActive;
	float RibbonActiveTimer = -1.f;
	void BuildRouteMarkers(int32 EvIdx);
	void UpdateRouteMarkers(float Dt);
	void BuildDecor();

	int32 TireTrackHead = 0;
	bool bTireTrackReady = false;
	bool bTireTrackDirty = false;
	FVector TireTrackPrev[4];
	bool bTireTrackValid[4] = { false, false, false, false };
	TArray<FVector> TireTrackVerts;
	TArray<FVector> TireTrackNormals;
	TArray<FVector2D> TireTrackUVs;
	TArray<FLinearColor> TireTrackColors;

	bool bDevGridVisible = false;
	// P8: the dev QA grid (1600 text labels + 1.46M line verts, ~0.76 s) is built on first use, not at load.
	bool bDevGridBuilt = false;
	TArray<uint8> DevGridLabelOn;
	int32 DevGridCurCell = -1;
	FVector LastDevCamPos = FVector::ZeroVector;
};