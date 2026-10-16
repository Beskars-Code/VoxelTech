#pragma once

#include "Hud/Look/VoxelLookMode.h"

/**
 * voxel.Hud.LookInfo debug: the raw data of what the crosshair is on, for developing the game. For a block: its
 * variant, palette number and facing; where it is and the face aimed at; its chunk, section and cell in the section;
 * the light at that face; the biome there; how long it takes to break by hand; whether players edited its section.
 */
class FVoxelLookDebug : public IVoxelLookMode
{
public:
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookBlock& Target) const override;
	/** The light, the biome and the edited mark change without the target changing. */
	virtual float RefreshSeconds() const override;
};
