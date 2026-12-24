#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "ThirdParty/StableFluids.h"
#include "FuelSandbox.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

/**
 * Hybrid layered sandstorm engine (formerly P0 algorithm sandbox; also runs as the production storm engine).
 *
 * Systems:
 *  1) 2D wind field (u* friction velocity) + 256x256 sand bed: Bagnold flux divergence, Werner lee-shadow shelter,
 *     angle-of-repose avalanching, road-corridor protection, tornado scour core + deposition ring. In production
 *     the bed rolls along with the player so drifts accumulate around the car / tornado cell.
 *  2) 32x32x16 local Eulerian 3D dust solver: semi-Lagrangian advection, buoyancy, vorticity confinement, Jacobi projection.
 *  3) 16-slice atlas + translucent raymarch material (M_SandVolume) reading the GPU texture atlas.
 *  4) Two-shell rotating funnel mesh (M_SandFunnelShell: fast helical UV scroll + rotating arm alpha/ripple),
 *     filament-shell tornado particles, outer veil and ground debris skirt.
 *  5) Ambient storm: camera-wrapped blowing sand streaks (1400) + tumbling flying stones (240, ballistic + drag + vortex pickup).
 */
UCLASS()
class AFuelSandboxActor : public AActor
{
	GENERATED_BODY()

public:
	AFuelSandboxActor();

	virtual void Tick(float DeltaSeconds) override;

	/** Positions the diorama relative to the gameplay camera (parked car at SS2). */
	void InitSandbox(const FVector& CamLoc, const FVector& CamFwd);

	/** Production engine entry: storm cell anchored ahead of the camera and continuously following the player. */
	void InitProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS);

	/** P16: pre-event environment option — 0 = no tornado this session, 1 = standard (default), 2 = strong (1.3x). */
	void SetTornadoMode(int32 Mode);

	/** Called every frame by UFuelSandstormComponent: camera, weather wind, global storm fade (0..1). */
	void UpdateProduction(const FVector& CamLoc, const FVector& CamFwd, const FVector& WindCmS, float Fade);

	/** Wind push + tornado vortex acceleration (m/s^2) for a vehicle at a world-cm position. */
	FVector GetWindAccelAt(const FVector& PosCm) const;

	FString GetDiag() const;
	FString GetMetricsLine() const;
	void LogDiag(const TCHAR* Tag) const;
	float GetDepMaxCm() const { return SandDepMax; }
	float GetDepMeanCm() const { return SandDepMean; }
	bool IsProduction() const { return bProduction; }

private:
	// ---- components ----
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SandMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> TwisterISM; // loose core wisps around the funnel wall
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> VeilISM;    // soft outer dust wisps + ground debris skirt
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> StreakISM;  // ambient blowing sand streaks
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> StoneISM;   // ambient flying stones
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> FunnelMesh;      // two-shell dust funnel (section 0 core, section 1 outer)
	UPROPERTY() TObjectPtr<UStaticMeshComponent> VolumeBox;
	UPROPERTY() TObjectPtr<UTexture2D> VolAtlasTex;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SandMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TwisterMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VeilMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StreakMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StoneMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelCoreMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelOuterMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelRopeInnerMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FunnelRopeOuterMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VolumeMID;

	// ---- sand bed (2D, cm) ----
	static constexpr int32 SandN = 256;          // simulation nodes per side
	static constexpr float SandCellCm = 28.125f; // 72 m span
	static constexpr float SandSpanCm = SandCellCm * (SandN - 1);
	static constexpr int32 DispN = 120;          // rendered quads per side (121 verts)
	static constexpr int32 DispVertsPerSide = DispN + 1;

	TArray<float> SandH;       // deposit thickness relative to initial bed, cm (can be negative = deflation)
	TArray<float> SandTmp;
	TArray<float> SandQx;
	TArray<float> SandQy;
	TArray<float> SandShadow;
	TArray<float> SandRoad;    // cached road-corridor mask per sim cell
	TArray<float> SandLee;     // lee-side erosion damping (from cached height gradient)
	TArray<float> SandDirX;
	TArray<float> SandDirY;
	FVector2D SandOrigin = FVector2D::ZeroVector;

	TArray<FVector> DispVerts;
	TArray<FVector> DispNormals;
	TArray<FVector2D> DispUVs;
	TArray<FLinearColor> DispColors;
	TArray<FProcMeshTangent> DispTangents;
	TArray<float> DispBaseZ;   // cached ground / dune-strip surface height at display vertex
	TArray<float> DispRoad;    // cached road mask at display vertex

	// ---- tornado (TwisterForge-like) ----
	static constexpr int32 Filaments = 40;
	float TornadoHeightCm = 30000.f; // funnel height (grows in / out with TornadoGrow)
	float TornadoGamma = 2.6e8f;   // circulation cm^2/s (Lamb-Oseen)
	float TornadoCoreCm = 1100.f;  // vortex core radius
	float TornadoR0Cm = 3400.f;    // funnel characteristic radius
	// base (full-grown) sizes; P2: tornado is ~1.7x wider / 1.7x taller than P1 and forms at random places
	float TornadoHeightBase = 30000.f, TornadoR0Base = 3400.f, TornadoCoreBase = 1100.f, TornadoGammaBase = 2.6e8f;
	bool bTornadoAnchorValid = false;
	float TornadoLife = 0.f, TornadoLifeSpan = 90.f, TornadoSpawnAge = 0.f, TornadoGrow = 1.f;
	float TornadoHeading = 0.f, TornadoWanderSeed = 0.f, TornadoSpeed = 240.f;
	int32 TornadoAnchorCounter = 0;
// P3 single-shot tornado lifecycle: 0=Approach (far -> near, growing), 1=Hold (full size beside the car), 2=Recede (drifts off & dissolves), 3=Done (never respawns this session)
int32 TornadoState = 0;
float TornadoStateT = 0.f;
float TornadoAngStart = 0.3f, TornadoAngHold = 0.45f;
float TornadoSpawnDist = 33000.f, TornadoHoldDist = 11500.f;
float TornadoApproachDur = 12.5f, TornadoHoldDur = 17.f, TornadoRecedeDur = 12.f;
bool bTornadoDone = false;
	// P16: pre-event environment option (0 = off, 1 = standard, 2 = strong)
	int32 TornadoMode = 1;
	// P14 (user): tornado forms >= 1 km from the car (never near it), spins at HALF speed and then roams the whole
	// map on its own (meander heading; map rim + car proximity are repulsors, nothing attracts it to the vehicle).
	float TornadoBirthDur = 18.f;       // grow-in duration at the spot where it formed
	float TornadoSpinScale = 0.5f;      // halves every rotational term (particles, shell scroll, ropes, Lamb-Oseen wind, saltation)
	float TornadoRoamYaw = 0.f;         // current roaming heading (rad)
	float TwisterDtAccum = 0.f;         // accumulator for the far-distance (~12 Hz) twister LOD
	// Stable-fluids gust field (Stam 1999, see ThirdParty/StableFluids.h): advected eddies sampled by BaseWindAt
	FuelThirdParty::FFuelStableFluids2D WindField;
	float WindFieldAccum = 0.f;
	float WindFieldSpan = 30000.f;
	FVector2D TornadoXY = FVector2D::ZeroVector;
	float TornadoBaseZ = 0.f;
	float TornadoPhase = 0.f;
	TArray<FVector> FilamentNodes;
	TArray<float> FilamentRZ;      // funnel radius by node

	// ---- twister particles ----
	static constexpr int32 CoreCount = 1600;   // TwisterISM: loose wisps riding the funnel wall
	static constexpr int32 VeilCount = 2600;   // VeilISM: outer dust wisps + ground debris skirt
	static constexpr int32 TwisterCount = CoreCount + VeilCount;

	// ---- dust funnel shell mesh (2 shells: dense dark core + pale outer sleeve) ----
	static constexpr int32 FunnelRings = 40;
	static constexpr int32 FunnelSegs = 36;
	TArray<FVector> FunnelCoreV, FunnelOuterV;
	TArray<FVector> FunnelCoreN, FunnelOuterN;
	TArray<FVector2D> FunnelCoreUV, FunnelOuterUV;
	TArray<FLinearColor> FunnelCoreC, FunnelOuterC;
	TArray<FProcMeshTangent> FunnelCoreT, FunnelOuterT;
	// Helical dust ropes (2 sets x 3 helices) wrapping upward around the funnel: makes the twist+updraft unmistakable.
	static constexpr int32 RopeHelices = 3;
	static constexpr int32 RopeRings = 56;
	static constexpr int32 RopeSides = 8;
	static constexpr int32 RopeVertsPerHelix = RopeRings * (RopeSides + 1);
	static constexpr int32 RopeVerts = RopeHelices * RopeVertsPerHelix;
	TArray<FVector> RopeInV, RopeInN, RopeOutV, RopeOutN;
	TArray<FVector2D> RopeInUV, RopeOutUV;
	TArray<FLinearColor> RopeInC, RopeOutC;
	TArray<FProcMeshTangent> RopeInT, RopeOutT;
	FVector SunDir = FVector(0.5f, -0.4f, 0.75f);
	// Particle roles: 0 = core wall (Tp = height fraction), 1 = outer envelope, 2 = ground debris skirt (Tp in [0, 0.085]).
	struct FParticle { float Tp = 0.f; float Phase = 0.f; float Size = 100.f; float Seed = 0.f; int32 Strand = 0; int32 Kind = 0; };
	TArray<FParticle> TwisterParticles;
	TArray<FTransform> TwisterXf; // core instances [0, CoreCount)
	TArray<FTransform> VeilXf;    // veil instances [0, VeilCount)

	// ---- ambient storm particles (blowing sand streaks + flying stones) ----
	static constexpr int32 StreakCount = 1700;
	static constexpr int32 StoneCount = 220;
	struct FStreak { FVector Pos = FVector::ZeroVector; float Len = 300.f; float Wid = 40.f; float Seed = 0.f; float ZBias = 0.f; };
	struct FStone { FVector Pos = FVector::ZeroVector; FVector Vel = FVector::ZeroVector; FQuat Rot = FQuat::Identity; FVector AngAxis = FVector::UpVector; float AngSpeed = 6.f; float Radius = 6.f; float Seed = 0.f; };
	TArray<FStreak> Streaks;
	TArray<FStone> Stones;
	TArray<FTransform> StreakXfs;
	TArray<FTransform> StoneXfs;
	FRandomStream AmbRng;

	// ---- 3D local fluid ----
	static constexpr int32 FNx = 32;
	static constexpr int32 FNy = 32;
	static constexpr int32 FNz = 16;
	static constexpr int32 FTotal = FNx * FNy * FNz;
	static constexpr float FCellCm = 120.f; // 48 x 48 m footprint, 16 cells * 180 cm height
	static constexpr float FCellZCm = 180.f;
	static constexpr int32 AtlasCols = 8;
	static constexpr int32 AtlasRows = 2;   // 16 slices exactly
	static constexpr int32 AtlasW = AtlasCols * FNx;
	static constexpr int32 AtlasH = AtlasRows * FNy;

	TArray<float> Fu, Fv, Fw, Fd;
	TArray<float> FuT, FvT, FwT, FdT;
	TArray<float> Fp, FpT, Fdiv;
	FVector FluidOrigin = FVector::ZeroVector; // world cm (min corner)
	TArray<uint8> AtlasPixels;                 // BGRA8
	FUpdateTextureRegion2D AtlasRegion;

	// ---- production / follow state ----
	bool bProduction = false;
	float ProdFade = 1.f;
	bool bProdHasCam = false;
	FVector ProdCamLoc = FVector::ZeroVector;
	FVector ProdCamFwd = FVector::ForwardVector;
	FVector ProdCamRight = FVector::RightVector;
	FVector ProdCamPrev = FVector::ZeroVector;
	FVector ProdWindCm = FVector(2050.f, 520.f, 0.f);
	float ProdSide = 1.f;
	float ProdTornadoGap = 7000.f;
	FVector2D ProdPatchCenter = FVector2D::ZeroVector;
	bool bFluidBoxInit = false;

	// ---- timing ----
	float SandAccum = 0.f;
	float FluidAccum = 0.f;
	float UploadAccum = 0.f;
	float LogAccum = 0.f;
	float SimTime = 0.f;
	float SandLastMs = 0.f, SandEmaMs = 0.f;
	float WindLastMs = 0.f, WindEmaMs = 0.f;
	float FluidLastMs = 0.f, FluidEmaMs = 0.f;
	float TwisterLastMs = 0.f, TwisterEmaMs = 0.f;
	float UploadLastMs = 0.f, UploadEmaMs = 0.f;
	float SandDepMean = 0.f, SandDepMax = 0.f, SandScourMin = 0.f;
	float FluidMean = 0.f, FluidMax = 0.f;
	FVector LastCamLoc = FVector::ZeroVector;
	FVector LastCamRight = FVector::RightVector;
	bool bInited = false;

	// ---- helpers ----
	float SampleSandH(float WX, float WY) const;
	float SampleSandRoad(float WX, float WY) const;
	float SurfaceBaseZ(float WX, float WY, float* OutRoad = nullptr) const;
	void InitSand();
	void RollSandTo(const FVector2D& NewCenter);
	void StepWindAndFlux(float Dt);
	void StepSand(float Dt);
	void UpdateTwisterAxis(float Dt);
	void InitFunnelMesh();
	void UpdateFunnelMesh(float Dt);
	void UpdateFunnelRopes(float Dt);
	void TornadoAxisAt(float T, float& OutX, float& OutY) const; // lateral bend of the funnel axis at height fraction T
	FVector TwisterFlowAt(const FVector& P, float* OutR = nullptr, float* OutRw = nullptr) const;
	FVector BaseWindAt(const FVector& P) const;
	FVector ParticleWindAt(const FVector& P) const;
	void InitTwisterParticles();
	void StepTwister(float Dt);
	void InitAmbientStorm();
	void StepAmbientStorm(float Dt, bool bUpload = true);
	int32 TickParity = 0;
	void ApplyStormFade();
	void UpdateProdFollow(float Dt);
	void InitTornadoSchedule(const FVector& CamLoc, const FVector& FwdFlat);
	void SetTornadoSize(float S);
	void InitWindField();
	void StepWindField(float Dt);
	FVector2D SampleWindField(const FVector& P) const;
	float StoneMeshRadius = 50.f;
	void UpdateProdFluidBox();
	void InitFluid();
	void StepFluid(float Dt);
	void UploadVolumeAtlas();
	void UploadSandMesh();
	int32 FIdx(int32 I, int32 J, int32 K) const { return (K * FNy + J) * FNx + I; }
	FVector SampleFluidVel(float FX, float FY, float FZ) const; // grid coords (float)
	float SampleFluidDensity(float FX, float FY, float FZ) const;
};