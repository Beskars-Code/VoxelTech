#pragma once

#include "Hud/Look/VoxelLookMode.h"

/** voxel.Hud.LookInfo friendly: what a player needs to know about what the crosshair is on. For now, its name, and for a block the names of its block tags. */
class FVoxelLookFriendly : public IVoxelLookMode
{
public:
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookBlock& Block) const override;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookCreature& Creature) const override;
};
