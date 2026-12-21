#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FuelSandstorm.generated.h"

class AFuelWorld;
class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * High-performance sandstorm engine for FUEL: AFTERBURN.
 *
 * One component, five co-operating systems, everything pre-allocated and batched into a handful of draw calls:
 *   1. Wind field   - gusting, meandering 3D wind + analytic tornado vortex velocity (shared by particles, deposits, cars).
 *   2. Blowing sand - 3000 camera-wrapped billboarded sand streaks / wisps in one ISM batch.
 *   3. Sand veils   - 160 huge soft streaming sand curtains hugging the terrain (one ISM batch).
 *   4. Flying stones- 300 tumbling gravel/pebble instances with ballistic + sand-drag physics, terrain bounce and vortex pickup.
 *   5. Tornadoes    - 3 roaming funnels (2-layer ProceduralMesh cone with scrolled turbulence + vertex-alpha wisps),
 *                     plus orbiting skirt / anvil dust puffs in an ISM batch.
 *   6. Sand buildup - a world-anchored 129x129 dynamic drift heightfield around the camera: wind-driven deposition /
 *                     scour, tornado erosion troughs + deposit levees, repose smoothing, road-corridor protection and a
 *                     PBR dune-sand ProceduralMesh overlay refreshed at ~8-10 Hz.
 *
 * The engine owns no collision; the deposit overlay is visual only and is clamped to a thin film on the racing line so
 * vehicle physics / terrain clearance are unaffected.
 */
UCLASS()
class FUELRACE_API UFuelSandstormComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFuelSandstormComponent();

	/** Build all runtime components, particles and meshes. Call once after the owner's world root exists. */
	void Build(AFuelWorld* InOwnerActor);

	/** Advance the engine. All positions are world-space cm; WindCmS is the weather's base wind (cm/s). */
	void UpdateEngine(float Dt, const FVector& CamPosCm, const FVector& CamFwdW, const FVector& WindCmS, bool bStormActive);

	/** Aerodynamic force (m/s^2) applied by the storm + tornado vortex to a vehicle at a world-cm position. */
	FVector GetVehicleWindAccelM(const FVector& PosCm) const;

	float GetStormAlpha() const { return StormAlpha; }
	float GetDepositMaxCm() const { return DepositMaxCm; }
	float GetDepositMeanCm() const { return DepositMeanCm; }
	int32 GetDepositCoverCells() const { return DepositCoverCells; }
	int32 GetActiveTornadoCount() const;
	FString GetMetricsLine() const;
	void LogMetrics(const TCHAR* Tag) const;

	// Pool sizing
	static constexpr int32 StreakMax = 3000;
	static constexpr int32 VeilMax = 160;
	static constexpr int32 StoneMax = 300;
	static constexpr int32 TornadoMax = 3;
	static constexpr int32 SkirtPuffPer = 22;
	static constexpr int32 AnvilPuffPer = 16;
	static constexpr int32 AmbientPuffMax = 36;
	static constexpr int32 PuffMax = AmbientPuffMax + TornadoMax * (SkirtPuffPer + AnvilPuffPer);

	// Dynamic drift map: 129 x 129 vertices (128 x 128 cells) @ 1.1 m -> 140.8 m x 140.8 m world-anchored patch.
	static constexpr int32 DepositN = 129;
	static constexpr int32 DepositCells = DepositN - 1;
	static constexpr float DepositCellCm = 110.f;
	static constexpr float DepositStepDt = 0.10f;
	static constexpr float DepositUploadDt = 0.12f;

private:
	struct FGrain
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float Len = 100.f;
		float Wid = 20.f;
		float Seed = 0.f;
	};

	struct FStone
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FVector AngVel = FVector::ZeroVector;
		FVector Scale = FVector(0.1f);
		FQuat Q = FQuat::Identity;
		float Radius = 5.f;
		float Rest = 0.35f;
		float Seed = 0.f;
		bool bActive = false;
	};

	struct FTornado
	{
		FVector Pos = FVector::ZeroVector;      // base on the ground, world cm
		float Radius = 1000.f;
		float Height = 13500.f;
		float Seed = 0.f;
		float Age = 0.f;
		float SpinYaw = 0.f;
		float SpinSpeed = 130.f;
		FVector2D Vel = FVector2D::ZeroVector;
		bool bActive = false;
	};

	// ---- construction / helpers ----
	UInstancedStaticMeshComponent* MakeISM(const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count, bool bCastShadow);
	UMaterialInstanceDynamic* MakeSoftMID(UMaterialInterface* Master, const TCHAR* TexName, const FLinearColor& Color, float Opacity);
	void BuildFunnelMesh(int32 TornadoIdx);
	void BuildDepositMesh();

	float GroundCm(float X, float Y) const;
	bool IsInsideDrivable(float X, float Y) const;
	FVector2D SnapToLand(const FVector2D& In, const FVector2D& CamXY) const;

	// ---- wind / vortex ----
	FVector BaseWindAt(const FVector& P, float T) const;
	FVector SampleWind(const FVector& P, float T, bool bWithVortex) const;
	FVector VortexVel(const FVector& P, const FTornado& Tor, float T) const;

	// ---- storm lifecycle ----
	void BeginStorm(const FVector& CamPos, const FVector& Fwd);
	void ResetTornado(int32 Idx, const FVector& CamPos, const FVector& Fwd, int32 Placement);
	void UpdateTornadoes(float Dt, const FVector& CamPos, const FVector& Fwd);
	void UpdateStreaks(float Dt, const FVector& CamPos);
	void UpdateVeils(float Dt, const FVector& CamPos);
	void UpdateStones(float Dt, const FVector& CamPos);
	void UpdatePuffs(float Dt, const FVector& CamPos);
	void RespawnStreak(FGrain& G, bool bInitial);
	void RespawnVeil(FGrain& G, bool bInitial);
	void RespawnStone(FStone& S, bool bInitial);

	// ---- deposits ----
	void RecenterDeposit(const FVector& CamPos, bool bForce);
	void StepDeposit(float StepDt);
	void UploadDepositMesh();

	// ---- data ----
	UPROPERTY() TObjectPtr<AFuelWorld> OwnerWorld;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> StreakISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> VeilISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> StoneISM;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> PuffISM;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> FunnelMeshes;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> DepositMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StreakMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VeilMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StoneMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PuffMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DepositMID;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> FunnelMIDs;

	bool bBuilt = false;
	FRandomStream Rng;
	FVector BaseWindCm = FVector::ZeroVector;
	FVector CamFwdNow = FVector::ForwardVector;
	FVector LastCamPos = FVector::ZeroVector;
	float EngineTime = 0.f;
	float StormTime = 0.f;
	float StormAlpha = 0.f;
	float DensityScale = 1.f;
	bool bStormLatched = false;
	float QualityCheckAccum = 0.f;

	TArray<FGrain> Streaks;
	TArray<FGrain> Veils;
	TArray<FStone> Stones;
	TArray<FTornado> Tornadoes;
	TArray<float> PuffSeed;
	TArray<FTransform> StreakXf;
	TArray<FTransform> VeilXf;
	TArray<FTransform> StoneXf;
	TArray<FTransform> PuffXf;
	TArray<FVector> CoarseWind;
	int32 LastStreakActive = 0;
	int32 LastVeilActive = 0;
	int32 LastStoneActive = 0;

	// deposit field
	TArray<float> Dep;
	TArray<float> DepTmp;
	TArray<float> BaseH;
	TArray<float> Shelter;
	TArray<float> RoadMask;
	TArray<FVector> DepositVerts;
	TArray<FVector> DepositNormals;
	TArray<FVector2D> DepositUVs;
	TArray<FLinearColor> DepositColors;
	TArray<int32> DepositTris;
	FVector DepositOrigin = FVector::ZeroVector;
	bool bDepositReady = false;
	bool bDepositVisible = false;
	bool bHideDepositDebug = false;
	float DepositStepAccum = 0.f;
	float DepositUploadAccum = 0.f;
	float DepositMaxCm = 0.f;
	float DepositMeanCm = 0.f;
	int32 DepositCoverCells = 0;
	int32 DepositDirtySerial = 0;
	int32 LastUploadedSerial = -1;

	// metrics
	float EngineMsEMA = 0.f;
	float EngineMsPeak = 0.f;
	float DepStepMsEMA = 0.f;
	float DepUploadMsEMA = 0.f;
	FString LastDepositLine;
};