#pragma once

#include "CoreMinimal.h"

/** Exact top blocks from a complete detailed column; heights are just above the block. */
struct FVoxelColumnSurface
{
	int32 SolidHeight = 0;
	uint16 Solid = 0;
	int32 LiquidHeight = 0;
	uint16 Liquid = 0;
	/** Just above the highest solid block that is not see-through (not leaves): the ground under a canopy or a lake;
	 *  0 when the column has none. The voxel lighting keeps light moderate between it and the top far away. */
	int32 GroundHeight = 0;
};
