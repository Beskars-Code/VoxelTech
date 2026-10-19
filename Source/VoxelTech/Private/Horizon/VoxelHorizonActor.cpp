#include "Horizon/VoxelHorizonActor.h"

#include "Horizon/Rendering/VoxelHorizonComponent.h"

AVoxelHorizonActor::AVoxelHorizonActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Terrain = CreateDefaultSubobject<UVoxelHorizonComponent>(TEXT("Horizon"));
	RootComponent = Terrain;
}
