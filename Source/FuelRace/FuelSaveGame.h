#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FuelSaveGame.generated.h"

UCLASS()
class FUELRACE_API UFuelSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 SelectedVehicle = 0;
	UPROPERTY() int32 SelectedColor = 0;
	UPROPERTY() int32 Credits = 0;
	UPROPERTY() TArray<float> BestTimes;
	UPROPERTY() TArray<int32> Medals;
	UPROPERTY() int32 CollectedMask = 0;
	UPROPERTY() float FreeRideDistance = 0.f;
};