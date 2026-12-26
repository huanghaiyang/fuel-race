#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "FuelTypes.h"
#include "FuelVehicle.generated.h"

class UStaticMeshComponent;
class UCameraComponent;
class USpotLightComponent;
class UAudioComponent;
class UMaterialInstanceDynamic;

UCLASS()
class FUELRACE_API AFuelVehicle : public APawn
{
	GENERATED_BODY()

public:
	AFuelVehicle();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void ConfigureVehicle(int32 InVehicleType, int32 InColorIndex, bool bInAI, const FString& InDriverName, float InSkill, int32 InEventIdx);
	void ApplyAppearance();
	/** P27: apply the vehicle-only quality tier (FFuelGraphics::GetVehicleQuality) to the car components. */
	void ApplyVehicleQuality();
	void PlaceOnGround(float Xcm, float Ycm, const FVector& ForwardXY, bool bSnapCamNow = true);
	void PlaceAtWorld(const FVector& GroundPosCm, const FVector& ForwardXY, bool bSnapCamNow = true);
	void RecoverToTrack(bool bBehind = true);
	void SetControlsEnabled(bool bEnabled);
	void SetAIControlled(bool bAI);
	void SetAutoPilot(bool bIn) { bAutoPilot = bIn; }
	/** Linear aerodynamic acceleration (m/s^2) pushed by the sandstorm / tornado vortex; overwritten by AFuelWorld every tick. */
	void SetWindAccelM(const FVector& InAccelM) { WindAccelM = InAccelM; }
	/** P23: halt / resume the simulation without touching momentum. bZeroVelocity=true also clears VelM/OmegaW. */
	void SetFrozen(bool bInFrozen, bool bZeroVelocity = false);
	void SetShowroomMode(bool bInShowroom, bool bInGarageOrbit = false);
	void CycleCamera();
	/** P23: right stick horizontal (-1..1) -> camera look-around yaw (chase orbit / hood cam head turn). */
	void SetPadLook(float InPadLookX);
	/** Analog gamepad channels pushed by the player controller every frame (merged with keyboard in ReadPlayerInput). */
	void SetPadInput(float InPadThrottle, float InPadBrake, float InPadSteer, bool bInPadHandbrake, bool bInPadBoost);
	void ResetVehicleState();
	void SetTargetControl(int32 InControlIdx);
	void OnBoostPickup(float Amount);
	/** P1: player camera / steering tuning + drive assist (applied live from the saved profile). */
	void SetPlayerTuning(float InFOV, float InSteerSens, bool bInAssist) { TunedFOV = FMath::Clamp(InFOV, 60.f, 110.f); TunedSens = FMath::Clamp(InSteerSens, 0.4f, 1.6f); bAssist = bInAssist; }
	/** P1: garage upgrades (0..3 each) -> engine / tyres / nitro multipliers. */
	void SetUpgrades(int32 EngineLv, int32 TiresLv, int32 NitroLv);
	/** P16: manual garage tuning (live). Passing nullptr (or all defaults) restores the stock setup. */
	void SetTuning(const FVehicleTuning& InTuning);
	/** P16: modular part-pack state (fuel: lightweight aero pack hides the accessory mesh and drops 18 kg). */
	void SetPartsConfig(int32 InAeroOption);
	/** P16: number of modular part components currently assembled (0 when falling back to the combined mesh). */
	int32 GetPartComponentCount() const { return PartMeshes.Num(); }
	/** P16: true when this vehicle was assembled from the modular part meshes (SM_<Car>_<Slot>). */
	bool IsPartAssembled() const { return bPartAssembled; }
	/** P1: vehicle-to-vehicle bump: push velocity along DirXY, kick yaw and shake the camera. */
	void ApplyExternalPush(const FVector& DirXY, float SpeedMps, float YawKick = 0.f);
	/** P0: hard positional separation from another car (metres, XY only). Keeps capsules from interpenetrating. */
	void ApplyContactSeparate(const FVector& OffsetM);
	/** P1: accumulate body damage 0..1 (penalises engine output, shown on the HUD). */
	void AddDamage(float Amount) { Damage = FMath::Clamp(Damage + Amount, 0.f, 1.f); }
	float GetDamage() const { return Damage; }
	void SetDifficultySkill(float InSkill) { Skill = FMath::Clamp(InSkill, 0.75f, 1.12f); }
	/** QA scripted driving (AutoMode 6 / 7): overrides the player input while active (AI is unaffected). */
	void SetScriptedInput(float InTh, float InBr, float InSt, bool bInHb, bool bInBst);
	void ClearScriptedInput() { bScriptedDrive = false; }
	/** Zero the pitch / collision QA counters (called on spawn, place and before an AutoMode 6 / 7 phase). */
	void ResetQaStats();
	// QA telemetry (read by the autopilot pitch test and the collision test)
	float QaPitchPeakDeg = 0.f;      // max |body pitch relative to the terrain plane| while 2+ wheels are planted
	float QaPitchSumDeg = 0.f;       // integral of |pitch| over grounded time (divide by QaPitchTime for the mean)
	float QaPitchTime = 0.f;
	float QaPitchRatePeak = 0.f;     // max |pitch angular rate| rad/s while grounded
	float QaAirTimePeak = 0.f;
	int32 QaStaticHits = 0;
	int32 QaKnockHits = 0;
	int32 QaCrushHits = 0;   // P23: soft scatter instances flattened by the chassis
	float QaMaxImpactMps = 0.f;
	float QaTopSpeedMps = 0.f;
	float QaMaxBodyPenCm = 0.f;      // deepest underbody (skid-plate) ground penetration seen during the run

	FVector GetForward2D() const;
	FVector GetRight2D() const;
	FVector GetVelocityM() const { return VelM; }
	float GetSpeedKmh() const { return SpeedKmh; }
	float GetForwardSpeed() const { return ForwardSpeed; }
	float GetBoostFraction() const { return MaxBoost > 0.f ? FMath::Clamp(BoostMeter / MaxBoost, 0.f, 1.f) : 0.f; }
	FVector GetWheelContactWorld(int32 Index) const;
	FVector GetWheelWorldLocation(int32 Index) const;
	bool IsWheelGrounded(int32 Index) const { return Index >= 0 && Index < 4 && bWheelContact[Index]; }
	FVector GetChassisWorldPosM() const { return PosM; }
	bool IsGroundedAny() const { return NumGrounded > 0; }
	bool IsBoostingNow() const { return bBoosting; }
	bool IsAIDriven() const { return bAIControlled; }
	FString GetDriverName() const { return DriverName; }
	int32 GetVehicleType() const { return VehicleType; }
	int32 GetColorIndex() const { return ColorIndex; }
	int32 GetCameraMode() const { return CameraMode; }
	/** P23: current forward gear 1..6 (0 = reverse / neutral while stopped). */
	int32 GetGear() const { return Gear; }
	/** P23: normalised engine rpm inside the current gear (0..1) for the HUD / audio. */
	float GetGearRatio() const { return GearRatio; }
	/** P23: current camera look-around yaw in degrees (right stick). */
	float GetLookYawDeg() const { return CamLookYawDeg; }
	const FVehicleSpec& GetSpec() const;

	// Race bookkeeping (owned by GameMode)
	int32 RaceLap = 0;
	int32 RaceSeq = 0;
	bool bRaceFinished = false;
	float FinishTime = -1.f;
	float RaceProgress = 0.f;
	int32 CheckpointCount = 0;
	int32 Resets = 0;
	float LastLapStart = 0.f;
	float BestLap = -1.f;
	float CheckpointFlash = 0.f;
	bool bWrongWay = false;
	float WrongWayTimer = 0.f;
	float StuckTimer = 0.f;
	float FlipTimer = 0.f;

	// Gameplay telemetry for HUD and weather FX
	float SpeedKmh = 0.f;
	float ForwardSpeed = 0.f;
	float EngineRPM = 0.f;
	float BoostMeter = 100.f;
	float MaxBoost = 100.f;
	float SteerSmoothed = 0.f;
	float ThrottleSmoothed = 0.f;
	float BrakeSmoothed = 0.f;
	float SurfaceGrip = 1.f;
	float AirTime = 0.f;
	float LastLanding = 0.f;
	float SlipAmount = 0.f;
	bool bBoosting = false;
	bool bOnTrack = false;
	FString SurfaceName = TEXT("PACKED DIRT");
	FString CurrentZone = TEXT("BASE CAMP");
	float ShowcaseAngle = 0.6f;

protected:
	UPROPERTY() TObjectPtr<USceneComponent> RootScene;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> BodyMesh;
	// P16: modular part assembly. BodyRoot carries the body-mesh + part components so the ride-height tuning
	// (and the spring rest-length preview) can move the whole body without touching the wheels.
	UPROPERTY() TObjectPtr<USceneComponent> BodyRoot;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PartMeshes;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> WheelMeshes;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FlameMeshes;
	UPROPERTY() TObjectPtr<UCameraComponent> CameraComp;
	UPROPERTY() TObjectPtr<USpotLightComponent> HeadlightL;
	UPROPERTY() TObjectPtr<USpotLightComponent> HeadlightR;
	UPROPERTY() TObjectPtr<UAudioComponent> EngineAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> WindAudio;
	UPROPERTY() TObjectPtr<UAudioComponent> BoostAudio;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FlameMID;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> PaintMIDs;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> WheelMIDs;

private:
	void ReadPlayerInput(float Dt);
	void UpdateAIInput(float Dt);
	void SimulateStep(float Dt);
	void UpdateVisuals(float Dt);
	void UpdateCamera(float Dt);
	void UpdateAudio(float Dt);
	void UpdateWheelVisual(int32 Index);
	UMaterialInstanceDynamic* MakeParamMaterial(const FLinearColor& Color, float Metallic, float Roughness, float Emissive, FName ParamSet = NAME_None);
	void SetupAudio();
	void UpdateHeadlights();
	int32 AppliedVehQuality = -1;   // P27: last vehicle-quality tier pushed to the components (see ApplyVehicleQuality)
	float SpecFrontSafe() const;
	/** P16: effective spring rest length after the ride-height tuning offset (metres). */
	float EffRestLength() const { return GetSpec().RestLength + Tuning.RideHeightCm * 0.01f; }

	// Configuration
	int32 VehicleType = 0;
	int32 ColorIndex = 0;
	bool bAIControlled = false;
	bool bAutoPilot = false;
	bool bControlsEnabled = false;
	bool bFrozen = true;
	bool bShowroom = true;
	bool bGarageOrbit = false;
	bool bSnapCamera = true;
	bool bAudioReady = false;
	float Skill = 1.f;
	FString DriverName;
	int32 EventIdx = 0;
	int32 TargetControlIdx = 1;
	int32 CameraMode = 0;
	float CameraDistanceSmoothed = 820.f;
	// P23: rigid-attach chase camera state (yaw smoothing + vertical smoothing only -> no fore/aft pumping)
	float CamYawSmoothed = 0.f;
	float CamAnchorZ = 0.f;
	float CamLiftCm = 0.f;
	// P23: right-stick look-around (degrees), smoothed in Tick
	float PadLookX = 0.f;
	float CamLookYawDeg = 0.f;
	// P23: automatic gearbox state
	int32 Gear = 1;
	float GearRatio = 0.f;       // normalised in-gear rpm 0..1
	float GearShiftT = 0.f;      // > 0 while a shift is cutting torque
	float GearShiftDir = 0.f;    // +1 up, -1 down (for the HUD / audio blip)

	// Inputs
	float InThrottle = 0.f;
	float InBrake = 0.f;
	float InSteer = 0.f;
	bool bInHandbrake = false;
	bool bInBoost = false;
	// Gamepad channels (set by AFuelPlayerController)
	float PadThrottle = 0.f;
	float PadBrake = 0.f;
	float PadSteer = 0.f;
	bool bPadHandbrake = false;
	bool bPadBoost = false;

	// Rigid-body state (metres / seconds / radians)
	FVector PosM = FVector::ZeroVector;
	FVector VelM = FVector::ZeroVector;
	FVector WindAccelM = FVector::ZeroVector;
	FQuat RotQ = FQuat::Identity;
	FVector OmegaW = FVector::ZeroVector;
	float HeaveVel = 0.f;

	float WheelSusp[4] = { 0.43f, 0.43f, 0.43f, 0.43f };
	float WheelSpin[4] = { 0.f, 0.f, 0.f, 0.f };
	float WheelOmega[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bWheelContact[4] = { false, false, false, false };
	FVector WheelContactWorld[4];
	float WheelLoad[4] = { 0.f, 0.f, 0.f, 0.f };
	// Symmetric (zero-phase) terrain pre-filter state: effective contact height per wheel after smoothing the
	// high-frequency road chatter so rough stages cannot kick the chassis into wheelies / nose dives.
	float WheelGroundFiltered[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bWheelGroundValid[4] = { false, false, false, false };
	// P28: flat slab-rock jolt (metres added to the ground height under a wheel for a few physics steps).  Slab rocks
	// are never flattened or flung — driving over one kicks the suspension instead.
	float SlabBump[4] = { 0.f, 0.f, 0.f, 0.f };
	// QA scripted input (AutoMode 6 / 7)
	bool bScriptedDrive = false;
	float ScriptTh = 0.f, ScriptBr = 0.f, ScriptSt = 0.f;
	bool bScriptHb = false, bScriptBst = false;
	int32 NumGrounded = 0;
	float AirborneTimer = 0.f;
	float IdleTime = 0.f;
	float BoostIdle = 0.f;
	float SteerAngleRad = 0.f;
	float CameraShakeTime = 0.f;
	// P1 tuning / progression / damage state
	float TunedFOV = 82.f;
	float TunedSens = 1.f;
	bool bAssist = true;
	int32 UpgEngine = 0;
	int32 UpgTires = 0;
	int32 UpgNitro = 0;
	// P16 tuning / modular parts state
	FVehicleTuning Tuning;
	int32 AeroPackOption = 0;
	bool bPartAssembled = false;
	void UpdateBodyHeight();
	float Damage = 0.f;
	float ShowroomTime = 0.f;
	FVector SmoothedCamPos = FVector::ZeroVector;
	FVector SmoothedCamTarget = FVector::ZeroVector;
	bool bHasCamState = false;
	float BodyPitchSmoothed = 0.f;
};