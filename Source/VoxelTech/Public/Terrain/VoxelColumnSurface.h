#pragma once

#include "CoreMinimal.h"
#include "ModuleBindings/Types/FacingType.g.h"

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
	EFacingType SolidFacing = EFacingType::Up;

	void Record(uint16 Block, int32 Height, bool bLiquid, bool bSeeThrough, EFacingType Facing)
	{
		if (bLiquid)
		{
			if (LiquidHeight == 0) { LiquidHeight = Height; Liquid = Block; }
			return;
		}
		if (SolidHeight == 0) { SolidHeight = Height; Solid = Block; SolidFacing = Facing; }
		if (!bSeeThrough) { GroundHeight = Height; }
	}
};
