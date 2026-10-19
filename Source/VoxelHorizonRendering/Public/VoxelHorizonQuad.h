#pragma once

#include "CoreTypes.h"

/**
 * One far terrain rectangle in 8 bytes, as crates/horizon packs it (VtHorizonQuad in voxeltech_bridge.h).
 * Low: the corner cell inside its node (x, y, z: 5 bits each, from bit 0), width - 1 and height - 1 along the
 * face's u and v axes (5 bits each, from bit 15), the direction (3 bits from bit 25: +x, -x, +y, -y, +z, -z) and the
 * sky light in front of it (4 bits from bit 28). High: the tile atlas tile (16 bits), then bit 16 when the tile's
 * alpha holds glow, then from bit 17 (10 bits) a liquid's inset: how many blocks below the top of its cells its surface
 * lies, then bit 27 enables random quarter turns. Axes are the bridge's: x east, y up, z south.
 */
struct FVoxelHorizonQuad
{
	uint32 Low;
	uint32 High;
};

static_assert(sizeof(FVoxelHorizonQuad) == 8);

/** Finest faces' neighbor atlas tiles (+u, -u, +v, -v) and material flags, in bridge order. */
struct FVoxelHorizonSurface
{
	uint16 Tiles[4] = {};
	uint32 Flags = 0;
	/** With flag bit 5: four 7-bit fluid corner heights /96 block, ordered x * 2 + z. */
	uint32 Reserved = 0;
};

static_assert(sizeof(FVoxelHorizonSurface) == 16);

namespace VoxelHorizonDraw
{
	/** Quad groups: opaque faces by direction (+x, -x, +y, -y, +z, -z), then translucent fluid faces. */
	constexpr int32 Buckets = 7;
	constexpr int32 WaterBucket = 6;
	/** Quads one instance draws. A bucket is drawn as pieces of up to this many quads. */
	constexpr uint32 PieceQuads = 32;
	/**
	 * Quad slots before a node's quads: origin (x, z), then (y, level and surface flag), then fade index and a reserved
	 * word. A piece names its node's header, so one draw holds pieces of every node.
	 */
	constexpr uint32 HeaderQuads = 3;
	/** A piece's second word: its node's header slot in the low bits, its quad count - 1 above. */
	constexpr uint32 PieceCountShift = 26;
	constexpr uint32 MaxSlots = 1u << PieceCountShift;
}
