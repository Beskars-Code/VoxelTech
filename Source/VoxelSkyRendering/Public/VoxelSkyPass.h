#pragma once

#include "CoreMinimal.h"
#include "VoxelSkyParams.h"

class FVoxelSkyExtension;
class FVoxelSkyScene;
class UWorld;

/** The voxel sky in one world's views: the sun and moons as balls of cubes, the stars, the aurora and the blocky clouds,
 *  drawn over Unreal's sky and fog and behind the terrain, before the water, translucency and the sun's light shafts
 *  (so the sun and the gaps between clouds feed the shafts). Owned on the game thread; AVoxelSkyActor hands it the
 *  numbers each frame. Shaders: Shaders/Private/VoxelSky*. */
class VOXELSKYRENDERING_API FVoxelSkyPass
{
public:
	explicit FVoxelSkyPass(UWorld& World);
	~FVoxelSkyPass();

	FVoxelSkyPass(const FVoxelSkyPass&) = delete;
	FVoxelSkyPass& operator=(const FVoxelSkyPass&) = delete;

	/** What to draw from the next frame on. */
	void Set(const FVoxelSkyParams& Params);

private:
	TSharedPtr<FVoxelSkyScene, ESPMode::ThreadSafe> Scene;
	TSharedPtr<FVoxelSkyExtension, ESPMode::ThreadSafe> Extension;
};
