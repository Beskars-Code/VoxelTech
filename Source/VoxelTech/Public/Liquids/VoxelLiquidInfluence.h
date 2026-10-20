#pragma once

#include "CoreMinimal.h"

class UVoxelTerrainSubsystem;

/** Bounded local fluid bulk and falling discharge, sampled only from connected loaded cells. */
class FVoxelLiquidInfluence
{
public:
	static float Sample(const UVoxelTerrainSubsystem& Terrain, const FIntVector& Block, bool bImpact = false);
};
