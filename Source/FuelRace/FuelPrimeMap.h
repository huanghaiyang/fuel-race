#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "FuelPrimeMap.generated.h"

class AFuelWorld;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Prime Ridge world — the procedural "PR" maps (free-roam festival hub + the Storm / Whiteout circuit events 1..3
 * on the FFuelTerrain heightfield). Owns every asset that belongs to THOSE maps only: procedural terrain mesh,
 * circuit ribbons, festival props & landmarks, checkpoint flare pylons, fuel caches and biome scatter batches.
 * The Sinai desert rally (Event 0) lives in AFuelSinaiMap; AFuelWorld only provides shared services.
 */
UCLASS()
class FUELRACE_API AFuelPrimeMap : public AActor
{
	GENERATED_BODY()

public:
	AFuelPrimeMap();

	/** Builds the whole PR world. Host must be the AFuelWorld that owns this map (prop factory / collider registry). */
	void Build(AFuelWorld* InHost);

	/** Route view visibility: Event -1 shows only ribbon 0 (menu backdrop), Event >= 0 shows the matching ribbon. */
	void ShowRoute(int32 EventIdx);

	/** Places the two checkpoint flare pylons on the active control point and arms/disarms their round colliders. */
	void UpdateCheckpointPylons(int32 EventIdx, int32 ControlIdx, bool bVisible);

	// ---- Fuel caches (Prime Ridge hub collectibles; AFuelWorld forwards its public cache API here) ----
	void SetCachesVisible(bool bVisible);
	void CollectCache(int32 Index);
	void SetCacheCollectedMask(int32 Mask);
	const TArray<FVector>& GetCachePositions() const { return CachePositions; }
	FVector GetCachePosition(int32 Index) const;
	int32 NumCaches() const { return CacheComponents.Num(); }
	int32 NumScatterComponents() const { return ScatterISMs.Num(); }

protected:
	friend class AFuelWorld; // P5 staged build: AFuelWorld::RunBuildStep drives the sub-builders one step per frame
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TerrainMesh;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> RouteMeshes;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RouteMIDs;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePylonL;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePylonR;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CacheComponents;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> ScatterISMs;
	UPROPERTY() TArray<FVector> CachePositions;
	UPROPERTY() TArray<bool> CacheCollected;
	UPROPERTY() TObjectPtr<AFuelWorld> Host;

	int32 PylonColliderL = -1;
	int32 PylonColliderR = -1;

	void BuildTerrain();
	void BuildRouteRibbon(int32 EventIdx);
	void BuildProps();
	void BuildCaches();
	void BuildScatter();
	UInstancedStaticMeshComponent* MakeScatterISM(const FString& MeshPath, const FString& MatKey, const FLinearColor& RockColor, bool bSnowCap, const FLinearColor& FoliageColor = FLinearColor(0.05f, 0.14f, 0.035f));
	void ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance = 3000.f, int32 ColliderKind = 0);
};