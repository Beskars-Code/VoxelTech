#pragma once

#include "CoreMinimal.h"

class UVoxelBuildingComponent;

/** The screens placed blocks open on right click: a workbench's crafting, a chest's slots, a machine's. */
namespace VoxelBlockScreens
{
	/**
	 * Opens the screen of the block at Block (world blocks) when its definition says it opens one (opens: workbench,
	 * storage or a machine), for the server's block_entity row there. Returns false when it opens nothing, so right
	 * click places against it instead; true for a block that opens something, even while its row is still on its way.
	 */
	VOXELTECH_API bool Open(UVoxelBuildingComponent& Building, const FIntVector& Block);
}
