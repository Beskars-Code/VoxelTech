#pragma once

#include "Hud/Look/VoxelLookMode.h"

/** voxel.Hud.LookInfo friendly: what a player needs to know about what the crosshair is on. For now, its name. */
class FVoxelLookFriendly : public IVoxelLookMode
{
public:
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookBlock& Block) const override
	{
		return FVoxelLookInfo::OfBlock(World, Block);
	}
};
