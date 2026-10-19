#pragma once

#include "CoreMinimal.h"

/** Exact top blocks from a complete detailed column; heights are just above the block. */
struct FVoxelColumnSurface
{
	int32 SolidHeight = 0;
	uint16 Solid = 0;
	int32 LiquidHeight = 0;
	uint16 Liquid = 0;
};
