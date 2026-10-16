#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelWaterViewActor.generated.h"

class UPostProcessComponent;

/**
 * The underwater view: a blue-green haze over the whole screen while the
 * camera is inside a liquid block. Spawned by UVoxelTerrainSubsystem.
 */
UCLASS()
class VOXELTECH_API AVoxelWaterViewActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelWaterViewActor();
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPostProcessComponent> Underwater;
};
