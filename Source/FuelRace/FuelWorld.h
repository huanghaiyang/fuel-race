#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelTypes.h"
#include "FuelWorld.generated.h"

class AFuelSinaiMap;
class AFuelPrimeMap;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UExponentialHeightFogComponent;
class UPostProcessComponent;
class UVolumetricCloudComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class USoundBase;
class UFuelSandstormComponent;
class AFuelVehicle;

/**
 * AFuelWorld — shared world services for the whole game:
 *   lighting / sky / fog / post-process, weather + particles + puff pools, the sandstorm engine, the prop
 *   material factory (SpawnProp / SpawnPropAt / ApplyPalette) and the analytic scene-collision registry
 *   (solid colliders + knockable small props).
 * Map-specific content lives in its own actor / file:
 *   - AFuelSinaiMap  (FuelSinaiMap.h/.cpp)  : Sinai desert rally, Event 0 (terrain, sea, road, overlays, props, QA grid)
 *   - AFuelPrimeMap  (FuelPrimeMap.h/.cpp)  : Prime Ridge hub + Storm / Whiteout circuit maps (terrain, ribbons, props, caches, scatter)
 * This actor only spawns them, forwards the small public API surface and provides the shared services.
 */
UCLASS()
class FUELRACE_API AFuelWorld : public AActor
{
	GENERATED_BODY()

	friend class AFuelSinaiMap;
	friend class AFuelPrimeMap;

public:
	AFuelWorld();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void BuildWorld();

	// ---- P5 staged world build (deferred loading) ------------------------------------------------------------
	// The interactive boot spawns this actor only when the player commits to play and then drives the build from
	// the loading screen: RunBuildStep(0) .. RunBuildStep(NumBuildSteps()-1), one per frame, so the loading bar
	// advances between the heavy phases. bManualBuild must be set (via SpawnActorDeferred) before BeginPlay.
	bool bManualBuild = false;
	/** True once the final build step ran (lighting / weather / particles / sandstorm alive); Tick guards on it. */
	bool IsWorldBuilt() const { return bWeatherBuilt; }
	/** Number of incremental build steps (heavy phases are split: prime terrain / prime props / lighting / sinai ...). */
	static int32 NumBuildSteps() { return 12; }
	/** Human-readable caption for step (shown on the loading screen). */
	static const TCHAR* BuildStepName(int32 Step);
	/** Runs build step Step (0-based, once each, in ascending order). Blocking: heavy steps can take seconds. */
	void RunBuildStep(int32 Step);
	void SetWeather(EFuelWeather InWeather, bool bInstant);
	/** P16 pre-event environment override: cloud coverage bias (-0.4..+0.5), wind multiplier (0.5..1.5) and tornado mode
	 *  (0 OFF / 1 STANDARD / 2 STRONG). Persists across later SetWeather calls (the bias is re-applied to the target). */
	void SetEnvOverride(float InCloudBias, float InWindScale, int32 InTornadoMode);
	void ShowRoute(int32 EventIdx);
	void SetCheckpointMarker(int32 EventIdx, int32 ControlIdx, bool bVisible);
	void SetCachesVisible(bool bVisible);
	void CollectCache(int32 Index);
	void SetCacheCollectedMask(int32 Mask);
	const TArray<FVector>& GetCachePositions() const;
	FVector GetCachePosition(int32 Index) const;

	EFuelWeather GetWeather() const { return TargetWeather; }
	float GetWeatherGrip() const { return CurGrip; }
	float GetHeadlightFactor() const { return CurHeadlightFactor; }
	FVector GetWindVectorCm() const { return FVector(CurWindX, CurWindY, 0.f); }
	float GetFogDensityNow() const { return CurFogDensity; }
	int32 GetActiveRouteView() const { return ActiveRouteView; }

	// ---- Dynamic 24h day/night cycle + weather timetable (reference design: UE Day Sequence + Simple Day/Night Cycle:
	// a 24h clock drives an astronomical sun/moon trajectory; sun elevation picks the look (night / twilight / golden /
	// day) and a deterministic 4-hour weather schedule blends clear / sandstorm / thunder through the existing weather rig).
	float GetTimeOfDayHours() const { return TimeOfDayHours; }
	FString GetTimeString() const;
	/** Jump the 24h clock (hours in [0,24)); re-syncs the 4-hour weather slot so manual/event weather is kept to its boundary. */
	void SetTimeOfDayHours(float Hours);
	/** Real minutes for a full 24h cycle (default 24 → 1 real second = 1 game minute; QA: -DayMinutes=). */
	void SetDayMinutes(float InMinutes) { DayMinutes = FMath::Clamp(InMinutes, 0.5f, 600.f); }
	/** P28 (user: "环境菜单支持调整时间流速"): day-cycle speed multiplier. 0 freezes the clock, 1 = normal 24 min day. */
	void SetEnvTimeScale(float Scale) { EnvTimeScale = FMath::Clamp(Scale, 0.f, 32.f); }
	float GetEnvTimeScale() const { return EnvTimeScale; }
	void SetDynamicWeatherEnabled(bool bEnable) { bDynamicWeather = bEnable; }
	bool IsDynamicWeatherEnabled() const { return bDynamicWeather; }
	float GetSunElevationDeg() const { return SunElevationDeg; }
	FVector GetSunDirection() const { return SunDir; }
	FVector GetMoonDirection() const { return MoonDir; }
	FLinearColor GetCurrentSunColor() const { return CurSunColor; }
	// P4 atmosphere depth layering + desert heat shimmer (0 at night / storms, ~1 at hot noon)
	float GetHeatHazeStrength() const { return CurHeatHazeStrength; }
	float GetAerialPerspectiveScale() const { return CurAerialFinal; }
	float GetSecondFogDensity() const { return CurSecondFogFinal; }

	void SpawnDustPuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm);
	void SpawnFlarePuff(const FVector& Pos, const FVector& Vel, float Life, float StartSizeCm, float EndSizeCm);
	void SpawnBurst(const FVector& Pos, int32 Count, float Scale);
	// P19 wheel roostertail: launch one ballistic gravel chunk / one motion-blurred sand grain from a grounded rear
	// wheel (called by the pooled wheel-dust emitter in FuelWorldParticles.cpp; pools live in FuelWorldWheelSpray.cpp).
	void EmitWheelGrit(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF);
	void EmitWheelGrain(AFuelVehicle* V, int32 Wheel, float Inten, float SizeK, float SpeedF, float SlipF);
	void SetFlarePositions(const TArray<FVector>& Positions);
	/** Sandstorm engine diagnostics (QA): log the current particle / drift / timing metrics line. */
	void LogSandstormMetrics(const FString& Tag) const;
	FString GetSandstormDiag() const;

	// Sinai map facade (AFuelSinaiMap owns the implementation):
	// World-cm point on the Sinai stage centreline at Fraction (0..1) of that stage's length, on the carved terrain.
	FVector SinaiStagePointCm(int32 Stage, float Fraction, FVector* OutDir = nullptr) const;
	// Dev-only QA grid matrix (100 m cells A1..S20) visibility toggle; no-op in Shipping builds.
	void SetDevGridVisible(bool bVisible);
	bool IsDevGridVisible() const;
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
		// P25 QA (read by the player-only hit log in AFuelVehicle::UpdatePhysics): what solid collider was hit.
		int32 HitCol = -1;
		FVector HitCenterCm = FVector::ZeroVector;
		float HitRadiusCm = 0.f;
		float HitZMinCm = 0.f;
		float HitZMaxCm = 0.f;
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

	// ---------------------------------------------------------------------------------------------------------
	// P24: dynamic scatter collision.  The scenery streamer (AFuelSinaiMap) creates / destroys scatter cells around the
	// camera at run time ("物体改为动态生成"), so both registries are incremental: solid colliders live in a slot pool
	// inside Colliders (free list, bEnabled toggled on release) and crushables are keyed per streamed cell batch
	// inside a hashed 12 m grid.  These do NOT block the car: grass tufts, gravel, low scrub and small rocks get
	// flattened into the sand by the chassis footprint (with a puff of dust), so off-road feels physical.
	// ---------------------------------------------------------------------------------------------------------
	/** Reserve a round solid collider slot (pooled inside Colliders). Returns the slot index for ReleaseDynamicColliders.
	 *  TreeKnockIdx >= 0 links the slot to a streamed scatter tree that can be uprooted by a hard hit (P26). */
	int32 AcquireDynamicRoundCollider(const FVector& CenterCm, float RadiusCm, float HalfHeightCm, int32 TreeKnockIdx = -1);
	/** Disable + recycle the given collider slots (a streamed scatter cell being unloaded). */
	void ReleaseDynamicColliders(const TArray<int32>& Slots);
	/** Register one HISM instance batch as crushable. RadiusFactor scales the mesh XY bounds into the touch radius.
	 *  bFlingable: pebble / gravel batches — when the car is cornering these get kicked sideways instead of flattened.
	 *  P28: InstanceBase = index of the first instance of this batch inside the HISM (streamed cells append to a
	 *  pooled slot, so the batch no longer starts at instance 0); bAffectsSuspension: flat slab rocks are neither
	 *  flattened nor flung — they jolt the suspension instead (ResolveCrushables reports their touch points). */
	int32 RegisterISMCrushableBatch(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xf, float RadiusFactor, float FlattenZScale, bool bFlingable = false, int32 InstanceBase = 0, bool bAffectsSuspension = false);
	/** Unregister a batch and free every grid entry it owns (a streamed scatter cell being unloaded). */
	void UnregisterCrushableBatch(int32 BatchId);
	/** Flatten / flick every uncrushed instance touched by the three chassis circles this physics step. Returns the count.
	 *  Slab batches (bAffectsSuspension) append their touch point to OutSlabHits (if given) instead. */
	int32 ResolveCrushables(const FVector& PosM, const FVector& Fwd2D, float HalfWidthM, float FrontM, float RearM, float LateralSlipMps = 0.f, float YawRateRad = 0.f, TArray<FVector>* OutSlabHits = nullptr);

	// ---- P26: uprootable streamed trees + flicked pebbles ----------------------------------------------------
	/** Register the rest pose of one streamed tree instance. Returns the tree index stored on its collider. */
	int32 RegisterScatterTree(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& Xf, float HeightCm);
	/** Called by the collision resolver when the car hits a tree collider: uproots it if the impact is hard enough. */
	bool TryKnockTree(int32 TreeIdx, const FVector& Normal, float ImpactMps, const FVector& VehicleVelCmS, const FVector& HitPosCm);
	/** Integrate uprooted trees: topple about the trunk base, fly with the hit velocity, bounce once, settle. */
	void UpdateTreeKnocks(float Dt);
	void FlingCrushableRock(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& RestXf, float RadiusCm, float HalfHeightCm, const FVector& Vel, const FVector& AngAxis, float AngSpeed);
	void UpdateFlyingRocks(float Dt);
	TArray<int32> DeferredTreeFree;
	int32 GetCrushableCount() const { return CrushableItemCount; }

protected:
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	// Maps (each map owns its meshes / materials / runtime state in its own class + file).
	UPROPERTY() TObjectPtr<AFuelSinaiMap> SinaiMap;
	UPROPERTY() TObjectPtr<AFuelPrimeMap> PrimeMap;

	// Shared prop material factory (used by both maps through SpawnPropAt / ApplyPalette).
	UPROPERTY() TObjectPtr<UMaterialInterface> SignMaster;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> SunLight;
	// Soft bluish night fill light (opposite the sun; no atmosphere light). Fades in when the sun drops below the horizon.
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> MoonLight;
	UPROPERTY() TObjectPtr<USkyLightComponent> SkyLight;
	UPROPERTY() TObjectPtr<USkyAtmosphereComponent> SkyAtmosphere;
	UPROPERTY() TObjectPtr<UExponentialHeightFogComponent> HeightFog;
	UPROPERTY() TObjectPtr<UPostProcessComponent> PostProcess;
	// P10: volumetric cloud deck (engine sample material /Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst).
	// Per-weather coverage / density / albedo tint / storm layer are written every frame from UpdateWeatherVisuals.
	UPROPERTY() TObjectPtr<UVolumetricCloudComponent> CloudLayer;
	UPROPERTY() TObjectPtr<UMaterialInterface> CloudMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CloudMID;
	// P4: post-process heat-haze blendable (M_HeatHaze MID) attached to the unbound FUEL post process volume.
	UPROPERTY() TObjectPtr<UMaterialInterface> HeatHazeMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> HeatHazeMID;
	// P14: night-sky starfield post-process blendable (M_FuelStars MID; Night + camera basis written every frame).
	UPROPERTY() TObjectPtr<UMaterialInterface> StarMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StarMID;
	// P27: post-process sun / moon discs + facing-sun vignette (replaces the 2D HUD discs)
	UPROPERTY() TObjectPtr<UMaterialInterface> CelestialMat;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CelestialMID;
	// P6: wind-driven sand-flow shader driver (MPC_FuelWind, sampled by M_SinaiTerrain for ripple creep / gust sheets /
	// saltation streaks / spindrift). Written every frame in UpdateWeatherVisuals from the weather wind vector.
	UPROPERTY() TObjectPtr<class UMaterialParameterCollection> WindMPC;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollectionInstance> WindMPCInst;

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> SnowISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DustPuffISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> FlarePuffISM;
	UPROPERTY() TObjectPtr<UFuelSandstormComponent> Sandstorm;

	// Every standalone prop component spawned through SpawnPropAt (both maps' props end up here for collision / QA).
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PropComponents;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> PaletteMIDs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ParticleMIDs;
	UPROPERTY() TObjectPtr<UMaterialInterface> ParamMaster;
	UPROPERTY() TObjectPtr<UMaterialInterface> ParticleMaster;
	// City building master material (M_BuildingPBR: Poly Haven CC0 plaster / clay / white render / sandstone / concrete)
	UPROPERTY() TObjectPtr<UMaterialInterface> BuildingPBRMaster;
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
		// P10: volumetric cloud deck look (engine m_SimpleVolumetricCloud_Inst parameters).
		float CloudCoverage = -0.30f;                       // Cloud_GlobalCoverage bias (-1 = empty sky .. +1 = overcast)
		float CloudDensity = 0.008f;                        // Cloud_GlobalDensity (extinction per km)
		FLinearColor CloudAlbedo = FLinearColor(0.98f, 0.98f, 0.98f, 0.5f); // Cloud_AlbedoColor (alpha = absorption tint)
		float CloudStorm = 0.f;                             // StormClouds scalar (dark anvil + lightning cells)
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

	// P19 wheel roostertail particles (FuelWorldWheelSpray.cpp) ------------------------------------------------
	// Ballistic gravel chunk: real (decimated scanned) rock mesh, gravity + air drag + ground bounce + tumble.
	struct FSprayGrit
	{
		FVector Pos = FVector::ZeroVector;   // world cm (geometric centre of the chunk)
		FVector Vel = FVector::ZeroVector;   // cm/s
		FVector AngAxis = FVector::UpVector; // world-space tumble axis
		FQuat Rot = FQuat::Identity;
		FVector Scale = FVector::OneVector;  // per-axis irregular proportions x base size multiplier
		float AngSpeed = 0.f;                // rad/s
		float Radius = 2.5f;                 // contact radius cm (half of the smallest extent)
		float Age = 0.f;
		float Life = 1.6f;
		float GroundZ = 0.f;
		uint8 Bounces = 0;
		uint8 Variant = 0;                   // index into GritPools
		bool bActive = false;
	};
	// Motion-blurred sand grain: camera-facing streak quad along its velocity (M_SandTwister, warm sun-lit sand).
	struct FSprayGrain
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.3f;
		float Len = 24.f;                    // streak length at birth (cm)
		float Wid = 2.6f;                    // streak half-width units
		float Seed = 0.f;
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
		int32 TreeIdx = -1;      // P26: uprootable streamed scatter tree index (-1 = none)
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

	/** P26: streamed scatter tree uprooted by a hard hit: pivots on its trunk base, topples along the hit direction,
	 *  flies a little, bounces once and settles lying on the ground. Reuses the HISM instance transform. */
	struct FFuelTreeKnock
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		int32 InstanceIdx = -1;
		int32 ColliderIdx = -1;
		FTransform RestXf;
		FVector Pivot = FVector::ZeroVector;   // world cm (trunk base)
		FVector LinVel = FVector::ZeroVector;  // base velocity cm/s
		FVector TiltAxis = FVector::RightVector;
		FVector FallDir = FVector::ForwardVector;
		float HeightCm = 1500.f;               // scaled tree height
		float Tilt = 0.f;                      // rad, 0 upright .. PI/2 lying
		float TiltRate = 0.f;                  // rad/s
		float GroundZ = 0.f;                   // terrain under the pivot
		bool bActive = false;
		bool bSettled = false;
	};
	/** P26: crushed pebble / gravel instance kicked sideways while the car corners over it. */
	struct FFuelFlyingRock
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		int32 InstanceIdx = -1;
		FTransform RestXf;
		FVector CenterCm = FVector::ZeroVector; // geometric centre (world cm)
		FVector Vel = FVector::ZeroVector;
		FVector AngAxis = FVector::UpVector;
		FQuat Spin = FQuat::Identity;
		float AngSpeed = 0.f;
		float RadiusCm = 18.f;
		float HalfHeightCm = 10.f;
		float GroundZ = 0.f;
		float Age = 0.f;
		uint8 Bounces = 0;
		bool bActive = false;
	};
	TArray<FFuelTreeKnock> TreeKnocks;
	TArray<FFuelFlyingRock> FlyingRocks;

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
	// P24: recycled slots inside Colliders owned by streamed scatter cells (free list).
	TArray<int32> DynColliderFreeList;
	// P24: crushable scatter batches + hashed 12 m grid (one TMap bucket per grid cell; entry = BatchId << 32 | item).
	struct FFuelCrushableBatch
	{
		UInstancedStaticMeshComponent* ISM = nullptr;
		TArray<FTransform> RestXf;     // instance index == item index inside the batch's HISM
		TArray<float> RadiusCm;
		TArray<float> HalfHeightCm;
		TArray<uint8> bCrushed;
		TArray<int64> GridKeys;        // unique grid cells this batch touches (fast unregister)
		float FlattenZ = 0.12f;
		bool bFlingable = false;      // P26: pebbles / gravel flick sideways when the car corners over them
		int32 InstanceBase = 0;       // P28: first HISM instance index owned by this batch (appended streamed cells)
		bool bAffectsSuspension = false; // P28: flat slab rocks: never flattened / flung, they jolt the suspension
	};
	TMap<int32, FFuelCrushableBatch> CrushBatches;
	TMap<int64, TArray<uint64>> CrushGrid;
	int32 NextCrushBatchId = 1;
	int32 CrushableItemCount = 0;
	float CrushMaxRadiusCm = 0.f;
	// Footprint-collider diagnostics (dumped to a text file when `-AutoDiag=<path>` is passed, since Shipping builds have no log).
	int32 DiagRockMeshes = 0;
	int32 DiagRockInstances = 0;
	int32 DiagRockVerts = 0;
	int32 DiagRockNoCpuData = 0;
	int32 DiagRockCircles = 0;

	void BuildLighting();
	void BuildWeatherFX();
	void BuildPuffPools();
	// P19 wheel roostertail (FuelWorldWheelSpray.cpp): gravel-chunk pools + sand-grain streak pool
	void BuildWheelSprayPools();
	void UpdateWheelSpray(float Dt);
	void UpdateParticles(float Dt);
	void UpdatePuffPool(TArray<FPuff>& Pool, UInstancedStaticMeshComponent* ISM, float Dt);
	// P11: rally wheel dust trail — pooled soft puffs emitted from grounded rear wheels (rate = speed x drift/slip x surface)
	void UpdateWheelDustTrails(float Dt);
	void UpdateWeatherVisuals(float Dt);
	void UpdateDayCycle(float Dt);
	FWeatherParams MakeWeatherParams(EFuelWeather W) const;

	UStaticMeshComponent* SpawnProp(const FString& AssetPath, const FVector& PosCm, float YawDeg, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor = FLinearColor(1.f, 0.24f, 0.025f), bool bOnGround = true, float ExtraYaw = 0.f, bool bSnowCap = false, int32 SignVariant = -1);
	UStaticMeshComponent* SpawnPropAt(const FString& AssetPath, const FVector& PosCm, const FRotator& Rot, float Scale, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap = false, int32 SignVariant = -1);
	void ApplyPalette(UStaticMeshComponent* Comp, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap, int32 SignVariant = -1);
	UMaterialInstanceDynamic* GetPaletteMID(const FString& Key, const FLinearColor& RockColor, const FLinearColor& NeonColor, bool bSnowCap);
	UMaterialInstanceDynamic* GetBuildingPBRMID(const FString& Key);
	UMaterialInstanceDynamic* GetSignMID(const FString& SlotKey, int32 Variant);

	TArray<FVector> FlarePositions;
	bool bFlareActive = false;
	float FlareAccum = 0.f;
	float FlareSideAccum = 0.f;
	// P11 wheel dust trail emission state
	float WheelDustAccum = 0.f;
	int32 WheelDustWheel = 0;
	// P19 wheel roostertail pools (FuelWorldWheelSpray.cpp): 4 tumbling gravel-chunk ISMs + 1 sand-grain streak ISM
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> GritISMs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> GritMIDs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> GrainISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GrainMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DustPuffMID;
	TArray<TArray<FSprayGrit>> GritPools;
	TArray<TArray<FTransform>> GritXfs;
	TArray<int32> GritCursor;
	TArray<FSprayGrain> GrainPool;
	TArray<FTransform> GrainXfs;
	int32 GrainCursor = 0;
	float WheelGritAccum = 0.f;
	float WheelGrainAccum = 0.f;
	int32 WheelGritWheel = 0;
	int32 WheelGrainWheel = 0;
	float GritDustCooldown = 0.f;
	// P26 sandstorm "sand stinging the lens": camera-space streak quads (FuelWorldScreenSand.cpp)
	struct FScreenGrain { float RelR = 0.f, RelF = 0.f, RelU = 0.f; float VelF = 0.f, VelR = 0.f, VelU = 0.f; float Len = 24.f, Wid = 2.6f; bool bActive = false; };
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ScreenSandISM;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ScreenSandMID;
	TArray<FScreenGrain> ScreenSandPool;
	TArray<FTransform> ScreenSandXfs;
	float ScreenSandAlpha = 0.f;
	void UpdateScreenSand(float Dt);

	EFuelWeather TargetWeather = EFuelWeather::Clear;
	// P16 pre-event environment override (see SetEnvOverride): cloud coverage bias, wind multiplier, tornado mode.
	float EnvCloudBias = 0.f;
	float EnvWindScale = 1.f;
	int32 EnvTornadoMode = 1;
	// ---- 24h clock + weather schedule state ----
	float TimeOfDayHours = 8.5f;       // game hours [0,24)
	float DayMinutes = 24.f;           // real minutes per full 24h cycle (1 real second = 1 game minute at 24)
	float EnvTimeScale = 1.f;          // P28: Event Setup "TIME SPEED" multiplier (0 = clock frozen)
	bool bDynamicWeather = true;       // 4-hour auto weather schedule (Clear / Sandstorm / Thunder)
	int32 DayIndex = 0;                // days elapsed since world build (seeds the schedule)
	int32 WeatherSlotIndex = -1;       // 4-hour block currently loaded (0..5)
	float SunElevationDeg = 0.f;       // current solar elevation (deg, negative at night)
	FVector SunDir = FVector(0.f, 0.f, 1.f); // unit vector from ground toward the sun (world)
	FVector MoonDir = FVector(0.3f, 0.2f, 0.9f); // unit vector toward the moon disc (opposite sun, clamped above horizon)
	float MoonPhaseRad = 0.6f;         // P27: lunar phase angle driving the M_FuelCelestial terminator (0 = full)
	// Clock-derived look blended with the weather params every frame (see UpdateWeatherVisuals).
	float CurDayFactor = 1.f;          // 0 night .. 1 full day
	float CurNightFactor = 0.f;        // 1 - day
	float CurHeadlightNight = 0.f;     // night/twilight headlight floor
	float CurSunIntensity = 8.f;
	FLinearColor CurSunColor = FLinearColor(1.f, 0.92f, 0.82f);
	float CurSkyIntensity = 1.42f;
	FLinearColor CurSkyColor = FLinearColor(0.82f, 0.89f, 1.f);
	float CurFogDensityFinal = 0.0022f;
	FLinearColor CurFogColorFinal = FLinearColor(0.66f, 0.73f, 0.84f);
	float CurExposureFinal = 0.3f;
	float CurRayleighFinal = 1.35f;
	float CurMieFinal = 0.5f;
	// P4 aerial depth layering: far-distance aerial perspective scale, long-range suspended haze (2nd fog layer),
	// sun-facing directional fog glow and desert heat-shimmer strength (all derived from sun elevation + weather).
	float CurAerialFinal = 2.15f;
	float CurSecondFogFinal = 0.0007f;
	FLinearColor CurDirInscatterFinal = FLinearColor(0.85f, 0.72f, 0.55f);
	float CurHeatHazeStrength = 0.f;
	// P10 volumetric cloud state (cross-faded with the weather like the rest of FWeatherParams, tinted by clock).
	float CurCloudCoverage = -0.30f;
	float CurCloudDensity = 0.008f;
	FLinearColor CurCloudAlbedo = FLinearColor(0.98f, 0.98f, 0.98f, 0.5f);
	float CurCloudStorm = 0.f;
	// P6 wind shader state: integrated advection distance (metres) handed to the material, gust envelope clock, level.
	float WindPhaseM = 0.f;
	float WindGustT = 0.f;
	float CurWindStrength = 0.f;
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