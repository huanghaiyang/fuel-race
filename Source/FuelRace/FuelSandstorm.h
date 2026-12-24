#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FuelSandstorm.generated.h"

class AFuelWorld;
class AFuelSandboxActor;

/**
 * Production sandstorm engine for FUEL: AFTERBURN.
 *
 * Thin world-facing wrapper around AFuelSandboxActor (the hybrid layered engine):
 *   - 2D Bagnold/Werner sand bed with tornado scour + deposition ring (rolls along with the player)
 *   - local 3D Eulerian dust solver rendered through a slice-atlas raymarch volume
 *   - two-shell rotating dust funnel + filament shell particles + ground debris skirt
 *   - ambient blowing sand streaks + tumbling flying stones (ballistic/drag/vortex)
 *   - aerodynamic push + tornado suction/swirl/lift applied to every vehicle
 *
 * The component keeps the weather integration API used by AFuelWorld (Build / UpdateEngine /
 * GetVehicleWindAccelM / GetMetricsLine / LogMetrics) and spawns the engine actor only while a
 * sandstorm is active.
 */
UCLASS()
class FUELRACE_API UFuelSandstormComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFuelSandstormComponent();

	/** Called once by AFuelWorld after the world is built. */
	void Build(AFuelWorld* InOwnerActor);

	/** Advance the engine. All positions are world-space cm; WindCmS is the weather's base wind (cm/s). */
	void UpdateEngine(float Dt, const FVector& CamPosCm, const FVector& CamFwdW, const FVector& WindCmS, bool bStormActive);

	/** Aerodynamic force (m/s^2) applied by the storm + tornado vortex to a vehicle at a world-cm position. */
	FVector GetVehicleWindAccelM(const FVector& PosCm) const;

	float GetStormAlpha() const { return StormAlpha; }
	int32 GetActiveTornadoCount() const;
	FString GetMetricsLine() const;
	void LogMetrics(const TCHAR* Tag) const;
	/** P16: pre-event tornado option — 0 OFF, 1 STANDARD, 2 STRONG. Applies to the live funnel and future storms. */
	void SetTornadoMode(int32 Mode);
	int32 GetTornadoMode() const { return TornadoMode; }

private:
	UPROPERTY() TObjectPtr<AFuelWorld> OwnerWorld;
	UPROPERTY() TObjectPtr<AFuelSandboxActor> EngineActor;

	bool bBuilt = false;
	bool bStormLatched = false;
	int32 TornadoMode = 1;
	float StormAlpha = 0.f;
	float DensityScale = 1.f;
	float QualityCheckAccum = 0.f;
	FVector LastCamPos = FVector::ZeroVector;
};