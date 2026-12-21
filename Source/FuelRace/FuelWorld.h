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
class UFuelSandstormComponent;
class UTextRenderComponent;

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
	/** Sandstorm engine diagnostics (QA): log the current particle / drift / timing metrics line. */
	void LogSandstormMetrics(const FString& Tag) const;
	FString GetSandstormDiag() const;

	// World-cm point on the Sinai stage centreline at Fraction (0..1) of that stage's length, on the carved terrain.
	FVector SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir = nullptr) const;
	// Dev-only QA grid matrix (100 m cells A1..S20) visibility toggle; no-op in Shipping builds.
	void SetDevGridVisible(bool bVisible);
	bool IsDevGridVisible() const { return bDevGridVisible; }
	// Length of Sinai sampler stage K (ctrl GateControl[K-1] -> GateControl[K]); stage 0 = SS1 ... stage 9 = SS10. Metres.
	float SinaiStageLengthM(int32 Stage) const;

	// ---------------------------------------------------------------------------------------------------------
	// Scene collision (vehicle body vs static world + knockable small props)
	// ---------------------------------------------------------------------------------------------------------
	struct FFuelVehicleHit
	{
		float ImpactMps = 0.f;      // strongest normal impact speed resolved this step
		bool bStaticHit = false;    // pushed back by a solid collider (wall, gantry leg, building, cliff, tree...)
		bool bPropKnocked = false;  // a small knockable prop was sent flying
	};

	/** Resolve the vehicle body against every registered scene collider. The body is modelled as three circles
	 *  along the chassis (front / centre / rear). Solid colliders push the car out and reflect its velocity;
	 *  knockable small props (barriers, markers, flag poles, tire stacks, roadside boards, small containers) are
	 *  launched away and stop blocking the car. PosM / VelM / OmegaW use the vehicle's units (m, m/s, rad/s). */
	FFuelVehicleHit ResolveVehicleCollisions(FVector& PosM, FVector& VelM, FVector& OmegaW, const FQuat& RotQ,
		float HalfWidthM, float FrontM, float RearM, float MassKg);

	/** Integrate every knocked prop (gravity, tumbling, ground bounce, friction). Called from Tick. */
	void UpdateKnockables(float Dt);
	/** Restore every knockable prop to its rest pose and re-arm its collider (new event / free ride / reset). */
	void ResetKnockables();
	int32 GetColliderCount() const { return Colliders.Num(); }
	int32 GetKnockableCount() const { return Knockables.Num(); }
	int32 CountKnockedProps() const;
	void LogCollidersNear(const FVector& FromCm, float RadiusCm) const;
	/** QA: scans every enabled collider against the Event-0 (Sinai) racing line and logs those that intrude into the
	 *  drivable lane (road half width + vehicle half width). Used to find static colliders that block the route. */
	void LogRouteClearance(float RoadHalfWidthM, float VehicleHalfWidthM) const;
	/** Centre (cm) + current transform (cm) of the nearest knockable prop, for QA scripting. */
	bool GetNearestKnockableInfo(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, FQuat& OutRot) const;

protected:
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TerrainMesh;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> RouteMeshes;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RouteMIDs;
	// Sinai desert rally map (separate terrain, Red Sea surface, ground overlays, sign materials)
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SinaiTerrainMesh;
	// 4x4 terrain chunk components so frustum / shadow culling can drop ~half of the 1024^2-vertex terrain per view.
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> SinaiTerrainChunks;
	// Live tyre tracks laid onto the Sinai road ribbon behind the player's wheels (ring buffer of quads).
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TireTrackMesh;
	// Dev-only (non-shipping) QA grid over the Sinai route region: 100 m cell outlines + cell id labels (A1..S20).
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> DevGridMesh;
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> DevGridLabels;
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
	UPROPERTY() TObjectPtr<UFuelSandstormComponent> Sandstorm;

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

	/** Analytic collision primitive (world cm). Round = vertical cylinder (HalfExt.X = radius), otherwise an
	 *  upright oriented box (HalfExt = local half extents, YawRad around Z). ZMin / ZMax bound the vertical span. */
	struct FFuelCollider
	{
		FVector Center = FVector::ZeroVector;
		FVector HalfExt = FVector::ZeroVector;
		float YawRad = 0.f;
		float BoundRadius = 0.f;
		float ZMin = 0.f;
		float ZMax = 0.f;
		int32 KnockIdx = -1;
		bool bRound = false;
		bool bEnabled = true;
	};

	/** Small prop that can be launched away by a vehicle impact (ISM instance or standalone component). */
	struct FFuelKnockable
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		UStaticMeshComponent* Comp = nullptr;
		int32 InstanceIdx = -1;
		int32 ColliderIdx = -1;
		FTransform RestXf;                           // original source transform (component or ISM instance, world space)
		FVector HalfExtCm = FVector::ZeroVector;     // body-frame half extents (cm, scaled)
		FVector LocalCenterCm = FVector::ZeroVector; // mesh-local bounds centre (cm, unscaled)
		FVector Scale = FVector::OneVector;
		FVector RestCenter = FVector::ZeroVector;    // world cm
		FQuat RestQ = FQuat::Identity;
		FVector CurCenter = FVector::ZeroVector;
		FQuat CurQ = FQuat::Identity;
		FVector LinVel = FVector::ZeroVector;        // cm/s
		FVector AngVel = FVector::ZeroVector;        // rad/s (world axis)
		float MassKg = 40.f;
		bool bActive = false;
		bool bSettled = false;
	};

	int32 AddBoxCollider(const FVector& CenterCm, const FVector& HalfExtCm, float YawRad, float ZMinCm, float ZMaxCm, int32 KnockIdx = -1, bool bEnabled = true);
	int32 AddRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 KnockIdx = -1, bool bEnabled = true);
	void RegisterPropCollider(UStaticMeshComponent* Comp);                 // solid OBB from the mesh bounds
	void RegisterPropRoundCollider(UStaticMeshComponent* Comp, float RadiusCm);
	void RegisterPropKnockable(UStaticMeshComponent* Comp, float MassKg); // knockable OBB from the mesh bounds
	void RegisterISMColliders(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, bool bRound, float RoundRadiusCm, float RoundFactor);
	/** Large rock slabs (cliffs / mesas / spires / scanned cliffs): the mesh AABB is up to 30 x 60 m and, once rotated onto a
	 *  canyon rim, its box corners used to wall off the road on bends. This derives a handful of round colliders from the
	 *  mesh's actual plan-view vertex footprint instead (tighter than the AABB, still solid where the rock really is). */
	void RegisterRockISM(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, int32 MaxCirclesPerInstance = 4);
	/** Pushes rock instances (terrain-clipped, car-height footprint) horizontally away from the racing line until they clear
	 *  the lane by LaneClearCm — canyon-rim slabs that used to cut across hairpin apexes no longer wall off the road. */
	void NudgeRocksClearOfRoute(TArray<FTransform>& Xf, const TCHAR* MeshName, int32 MaxCirclesPerInstance, float LaneClearCm);
	void RegisterISMKnockables(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float MassKg);
	void RegisterGantryLegs(UStaticMeshComponent* Comp, float HalfSpanM, float LegHalfXM, float LegHalfYM, float LegHeightM);
	void RegisterBillboardPosts(UStaticMeshComponent* Comp);
	void KnockProp(int32 KnockIdx, const FVector& Normal, float ImpactCmS, const FVector& ContactCm, const FVector& VehicleVelCmS);
	void RawRegisterKnockable(UInstancedStaticMeshComponent* ISM, UStaticMeshComponent* Comp, int32 InstanceIdx, const FTransform& WorldXf, float MassKg);
	void ApplyKnockableTransform(FFuelKnockable& K, const FVector& CenterCm, const FQuat& Q);

	TArray<FFuelCollider> Colliders;
	TArray<FFuelKnockable> Knockables;
	// Footprint-collider diagnostics (dumped to a text file when `-AutoDiag=<path>` is passed, since Shipping builds have no log).
	int32 DiagRockMeshes = 0;
	int32 DiagRockInstances = 0;
	int32 DiagRockVerts = 0;
	int32 DiagRockNoCpuData = 0;
	int32 DiagRockCircles = 0;
	int32 PylonColliderL = -1;
	int32 PylonColliderR = -1;

	void BuildTerrain();
	void BuildRouteRibbon(int32 EventIdx);
	void BuildSinaiTerrain();
	void BuildSinaiSea();
	void BuildSinaiRoad();
	void InitTireTrackMesh();
	void ClearTireTracks();
	void UpdateTireTracks(float Dt);
	int32 TireTrackHead = 0;
	bool bTireTrackReady = false;
	bool bTireTrackDirty = false;
	FVector TireTrackPrev[4];
	bool bTireTrackValid[4] = { false, false, false, false };
	TArray<FVector> TireTrackVerts;
	TArray<FVector> TireTrackNormals;
	TArray<FVector2D> TireTrackUVs;
	TArray<FLinearColor> TireTrackColors;
	void BuildSinaiOverlays();
	void BuildSinaiProps();
	void BuildSinaiDevGrid();
	bool bDevGridVisible = true;
	void UpdateDevGridLabels();
	TArray<uint8> DevGridLabelOn;
	int32 DevGridCurCell = -1;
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
	void ScatterInstances(UInstancedStaticMeshComponent* ISM, int32 Count, float MinDistM, float MaxDistM, float MinScale, float MaxScale, int32 BiomeMask, int32 Seed, float MinTrackDistance = 3000.f, int32 ColliderKind = 0);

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