#pragma once

#include "Hud/Look/VoxelLookMode.h"

/**
 * voxel.Hud.LookInfo debug: the raw data of what the crosshair is on, for developing the game. For a block: its
 * variant, palette number and facing; its block tags; where it is and the face aimed at; its chunk, section and cell in the section;
 * the light at that face; the biome there; how long it takes to break by hand; the tool and level it needs to drop;
 * whether players edited its section. For a creature: its ID, kind, number and look; where it is going and how; what
 * it does there. For a pile: how many, their wear, its ID and where it rests.
 */
class FVoxelLookDebug : public IVoxelLookMode
{
public:
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookBlock& Target) const override;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookCreature& Creature) const override;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookPile& Pile) const override;
	/** The light, the biome and the edited mark change without the target changing. */
	virtual float RefreshSeconds() const override;
};
