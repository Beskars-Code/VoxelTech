#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "VoxelStarsComponent.generated.h"

class UDataTable;

/**
 * The stars: CelestialVault's catalog of the brightest stars (as bright and colored as the
 * catalog says), one camera-facing point each, drawn with its star material on the sky's
 * vault. Attach it to the vault mesh it sits on; it turns with it.
 */
UCLASS()
class VOXELTECH_API UVoxelStarsComponent : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	UVoxelStarsComponent();

	/** Places every star from the catalog; returns how many (0 when the CelestialVault content is missing). */
	int32 Build();

private:
	/** One instance per star bright enough to see, with its color and magnitude for the star material. */
	int32 AddStars(const UDataTable& Catalog);
};
