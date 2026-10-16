#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "VoxelMoonComponent.generated.h"

struct FVoxelMoonNow;
class UMaterialInstanceDynamic;

/**
 * One moon: CelestialVault's moon material (a lit, textured sphere drawn on a plane) far
 * beyond the clouds along the moon's direction, as wide as the moon looks, showing its phase
 * and turned so the lit side faces the sun.
 */
UCLASS()
class VOXELTECH_API UVoxelMoonComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	UVoxelMoonComponent();

	/** Loads the plane and the moon material; false when the CelestialVault content is missing. */
	bool Setup();

	/** Places it for this moment, seen from Camera; Sun is the sun's direction. */
	void Show(const FVoxelMoonNow& Moon, const FVector& Sun, const FVector& Camera);

private:
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;
};
