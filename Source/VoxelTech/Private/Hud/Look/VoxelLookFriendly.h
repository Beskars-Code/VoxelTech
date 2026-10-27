#pragma once

#include "Hud/Look/VoxelLookMode.h"

/**
 * voxel.Hud.LookInfo friendly: what a player needs to know about what the crosshair is on. For now, its name, for a
 * block the names of its block tags, and for a pile how many lie there.
 */
class FVoxelLookFriendly : public IVoxelLookMode
{
public:
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookBlock& Block) const override;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookCreature& Creature) const override;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookPile& Pile) const override;
};
