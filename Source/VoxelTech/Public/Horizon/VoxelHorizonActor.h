#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelHorizonActor.generated.h"

class UVoxelHorizonComponent;

/** Holds the far terrain's one primitive in the world. No collision, shadows or ray tracing geometry. */
UCLASS()
class VOXELTECH_API AVoxelHorizonActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelHorizonActor();
	UVoxelHorizonComponent& GetTerrain() const { return *Terrain; }

private:
	UPROPERTY()
	TObjectPtr<UVoxelHorizonComponent> Terrain;
};
