#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelHorizonActor.generated.h"

class UVoxelHorizonMeshComponent;
class UMaterialInterface;
struct FVoxelHorizonMeshes;

/** A distant tile, with no collision, shadow maps or ray tracing geometry. */
UCLASS()
class VOXELTECH_API AVoxelHorizonActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelHorizonActor();
	/** Shows the tile with the materials every tile shares. */
	void Show(FVoxelHorizonMeshes&& Meshes, UMaterialInterface* Solid, UMaterialInterface* Cutout,
		UMaterialInterface* Water);
	void SetVisible(bool bVisible);

private:
	UPROPERTY()
	TObjectPtr<UVoxelHorizonMeshComponent> Mesh;
};
