#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "FuelWorld.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class USoundBase;

UCLASS()
class FUELRACE_API AFuelWorld : public AActor
{
	GENERATED_BODY()

public:
	AFuelWorld();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void BuildWorld();
	void SetWeather(EFuelWeather InWeather, bool bInstant);
	void ShowRoute(int32 EventIdx);
	void SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible);
	void SetCachesVisible(bool bVisible);
	void CollectCache(int32 Index);
	void SetCacheCollectedMask(int32 Mask);
	const TArray<FVector>& GetCachePositions() const { return CachePositions; }
	FVector GetCachePosition(int32 Index) const;

	EFuelWeather GetWeather() const { return TargetWeather; }
	float GetWeatherGrip() const { return CurGrip; }
	float GetHeadlightFactor() const { return CurHeadlightFactor; }
	FVector GetWindVectorCm() const { return FVector(CurWindX, CurWindY, 0.f); }
	float GetFogDensityNow() const { return CurFogDensity; }

	void SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm);
	void SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm);
	void SpawnBurst(const FVector& Pos, int32 Count, float Scale);
	void SetFlarePositions(const TArray<FVector>& Positions);

	// World-cm point on the Sinai stage centreline at Fraction (0..1) of that stage's length, on the carved terrain.
	FVector SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir = nullptr) const;

protected:
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TerrainMesh;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> RouteMeshes;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RouteMIDs;
	// Sinai desert rally map (separate terrain, Red Sea surface, ground overlays, sign materials)
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SinaiTerrainMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SinaiSeaMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SinaiOverlayMesh;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> SinaiISMs;
	UPROPERTY() TObjectPtr<UMaterialInterface> SignMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> RoadMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> GroundMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> SeaMaster;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> SunLight;
	UPROPERTY() TObjectPtr<USkyLightComponent> SkyLight;
	UPROPERTY() TObjectPtr<USkyAtmosphereComponent> SkyAtmosphere;
	UPROPERTY() TObjectPtr<UExponentialHeightFogComponent> HeightFog;
	UPROPERTY() TObjectPtr<UPostProcessComponent> PostProcess;

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> SnowISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustPuffISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> FlarePuffISM;

	UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePylonL;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePylonR;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PropComponents;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CacheComponents;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> ScatterISMs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> PaletteMIDs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ParticleMIDs;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PylonMID;
	UPROPERTY() TObjectPtr<UMaterialInterface> ParamMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> ParticleMaster;
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> MIDCache;
	UPROPERTY() TObjectPtr<USoundBase> ThunderSound;

private:
	struct FWeatherParams
	{
		float SunIntensity = 9.f;
		FLinearColor SunColor = FLinearColor(1.f, 0.78f, 0.56f);
		float SunPitch = -24.f;
		float SunYaw = -55.f;
		float SkyIntensity = 1.25f;
		FLinearColor SkyColor = FLinearColor(0.85f, 0.9f, 1.f);
		float FogDensity = 0.012f;
		FLinearColor FogColor = FLinearColor(0.68f, 0.42f, 0.23f);
		float FogFalloff = 0.18f;
		float MieScale = 1.4f;
		float RayleighScale = 1.0f;
		float ExposureBias = 0.25f;
		float HeadlightFactor = 0.f;
		float Grip = 1.f;
		float WindX = 0.f;
		float WindY = 0.f;
	};

	struct FPuff
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.f;
		float StartSize = 100.f;
		float EndSize = 300.f;
		bool bActive = false;
	};

	void BuildTerrain();
	void BuildRouteRibbon(int32 EventIdx);
	void BuildSinaiTerrain();
	void BuildSinaiSea();
	void BuildSinaiRoad();
	void BuildSinaiOverlays();
	void BuildSinaiProps();
	void BuildLighting();
	void BuildProps();
	void BuildScatter();
	void BuildWeatherFX();
	void BuildPuffPools();
	void BuildCaches();
	void UpdateParticles(float Dt);
	void UpdatePuffPool(TArray<FPuff>& Pool, UInstancedStaticMeshComponent* ISM, float Dt);
	void UpdateWeatherVisuals(float Dt);
	FWeatherParams MakeWeatherParams(EFuelWeather W) const;

	UStaticMeshComponent* SpawnProp(const FString& AssetPath, const FVector& PosCm, float YawDeg, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor = FLinearColor(1.f, 0.24f, 0.025f), bool bOnGround = true, float ExtraYaw = 0.f, bool bSnowCap = false, int32 SignVariant = -1);
	UStaticMeshComponent* SpawnPropAt(const FString& AssetPath, const FVector& PosCm, const FRotator& Rot, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap = false, int32 SignVariant = -1);
	void ApplyPalette(UStaticMeshComponent* Comp, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant = -1);
	UMaterialInstanceDynamic* GetPaletteMID(const FString& Key, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap);
	UMaterialInstanceDynamic* GetSignMID(const FString& SlotKey, int32 Variant);
	UInstancedStaticMeshComponent* SpawnSinaiISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const FLinearColor& RockColor, int32 SignVariant = -1);
	UInstancedStaticMeshComponent* SpawnSinaiTexturedISM(const TCHAR* MeshName, const TArray<FTransform>& Xf, const TCHAR* TexName, float UVScale = 1.f);
	UMaterialInstanceDynamic* MakeSinaiSurfaceMID(UMaterialInterface* Master, const TCHAR* TexName, const TCHAR* CacheKey, float UVScale = 1.f);
	UInstancedStaticMeshComponent* MakeScatterISM(const FString& MeshPath, const FString& MatKey, const FLinearColor& RockColor, bool bSnowCap, const FLinearColor& FoliageColor = FLinearColor(0.05f, 0.14f, 0.035f));
	void ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance = 3000.f);

	TArray<FVector> CachePositions;
	TArray<bool> CacheCollected;
	TArray<FVector> FlarePositions;
	bool bFlareActive = false;
	float FlareAccum = 0.f;
	float FlareSideAccum = 0.f;

	EFuelWeather TargetWeather = EFuelWeather::Clear;
	FWeatherParams CurParams;
	FWeatherParams TgtParams;
	float CurGrip = 1.f;
	float CurFogDensity = 0.012f;
	float CurHeadlightFactor = 0.f;
	float CurWindX = 0.f;
	float CurWindY = 0.f;
	float LightningTimer = 4.f;
	float FlashTimer = 0.f;
	float FlashIntensity = 0.f;

	struct FParticle { FVector Pos; FVector Vel; float Phase; float Seed; float Size; };
	TArray<FParticle> RainParts;
	TArray<FParticle> SnowParts;
	TArray<FParticle> SandParts;
	TArray<FTransform> RainTransforms;
	TArray<FTransform> SnowTransforms;
	TArray<FTransform> SandTransforms;

	TArray<FPuff> DustPool;
	TArray<FPuff> FlarePool;
	TArray<FTransform> DustPoolTransforms;
	TArray<FTransform> FlarePoolTransforms;
	int32 DustCursor = 0;
	int32 FlareCursor = 0;

	FVector LastCamPos = FVector::ZeroVector;
	bool bWeatherBuilt = false;
	float ParticleTime = 0.f;
	int32 ActiveRouteView = -1;
};