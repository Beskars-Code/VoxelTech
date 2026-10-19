#pragma once

#include "CoreMinimal.h"
#include "Horizon/VoxelHorizonCore.h"

/** The sections players edited, by chunk column, for far tiles: which a tile touches, and their hash for its cache key. */
class FVoxelHorizonEdits
{
public:
	void Set(FVoxelHorizonEditedSectionRef Section);
	void Remove(const FIntPoint& Chunk, int32 Level);
	/** The sections in the tile's square or one cell around it, with a hash of them all (0 for none). */
	TArray<FVoxelHorizonEditedSectionRef> Touching(const FVoxelHorizonTileKey& Key, uint64& Hash) const;
	/** The tiles of every level whose square or one cell around it holds the chunk column. */
	static TArray<FVoxelHorizonTileKey> TilesTouching(const FIntPoint& Chunk);

private:
	TMap<FIntPoint, TSortedMap<int32, FVoxelHorizonEditedSectionRef>> ByChunk;
};
