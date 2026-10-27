#pragma once

#include "CoreMinimal.h"

class UWorld;

/** The placed block a screen belongs to (a workbench, a chest, a furnace): the server's block_entity row and where it is. */
struct VOXELTECH_API FVoxelOpenBlock
{
	/** Its block_entity ID, which its containers (block_container) and machine row name. */
	uint64 Entity = 0;
	/** World blocks: x east, y up, z south. */
	FIntVector Block = FIntVector::ZeroValue;

	/** Whether its screen may stay open: the block is still there and the player within 6 blocks of it. */
	bool IsInReach(const UWorld& World) const;
};
