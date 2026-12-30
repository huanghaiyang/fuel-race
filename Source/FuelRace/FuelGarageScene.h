#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FuelGarageScene.generated.h"

class UStaticMeshComponent;
class USpotLightComponent;
class UPointLightComponent;
class URectLightComponent;
class UPostProcessComponent;

// ----------------------------------------------------------------------------
// P84-12: self-contained indoor garage / workshop used by the Garage (tuning) page.
// Replaces loading the full open-world map for car customization: one high-detail
// Blender-built shell mesh (SM_Garage_Workshop: room, roll-up door, sign, trusses,
// workbench, tire rack, engine stand/hoist, tool chests, compressor, lamps ...)
// plus a compact real-time light rig. Spawned only when LoadTarget == Garage.
// ----------------------------------------------------------------------------
UCLASS()
class FUELRACE_API AFuelGarageScene : public AActor
{
	GENERATED_BODY()

public:
	AFuelGarageScene();

	// Spawns/loads the workshop mesh and light rig (idempotent).
	void BuildGarage();
	// Shows/hides the whole room + lights (world hidden while in garage, restored when leaving).
	void SetGarageVisible(bool bVisible);
	bool IsBuilt() const { return bBuilt; }

	// Interior floor plane height in cm (matches SM_Garage_Workshop floor top at world Z=0).
	static constexpr float FloorZCm = 0.f;

private:
	UPROPERTY() TObjectPtr<USceneComponent> SceneRoot;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Shell;
	// P84-12: previously unused project prop SM_Prop_MudFlap displayed as workshop decor (spare mudflaps on pegboard / parts crate).
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Props;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> Spots;
	UPROPERTY() TArray<TObjectPtr<URectLightComponent>> Softboxes;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Fills;
	UPROPERTY() TObjectPtr<UPostProcessComponent> PostProcess;
	bool bBuilt = false;
};