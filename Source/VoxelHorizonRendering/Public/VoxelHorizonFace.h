#pragma once

#include "CoreTypes.h"
#include "Math/Vector2D.h"

/** Per-tile decode data; clip bounds are logical X/Z blocks from the unclipped tile origin. */
struct FVoxelHorizonGrid
{
	float CellStrideBlocks;
	FVector2f ClipMinXZBlocks;
	FVector2f ClipMaxXZBlocks;
};

/** One axis-aligned rectangle in logical block coordinates (X east, Y up, Z south). */
struct FVoxelHorizonFace
{
	// X cell, Z cell, direction, sky visibility: eight bits each, low to high.
	// Directions: 0 -X, 1 +X, 2 -Y, 3 +Y, 4 -Z, 5 +Z.
	uint32 Origin;
	// Low 16 bits: U in horizontal coarse cells. High 16 bits: V in coarse cells
	// for horizontal faces, or world blocks for vertical faces.
	// For +/-X, U spans Z; for +/-Z, U spans X; for +/-Y, U spans X and V spans Z.
	uint32 Extent;
	// Low 16 bits: horizontal face plane Y or vertical face bottom Y in blocks.
	// High 16 bits: atlas tile index.
	uint32 HeightAndTile;
	// R, G, B, A: eight bits each, low to high. RGB is sRGB; alpha is linear.
	// Cutout faces use A for average emissivity; their texture alpha holds coverage.
	uint32 Color;
};

static_assert(sizeof(FVoxelHorizonFace) == 16);
static_assert(alignof(FVoxelHorizonFace) == 4);
