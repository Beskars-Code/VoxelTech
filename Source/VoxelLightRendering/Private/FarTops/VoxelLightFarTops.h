#pragma once

#include "CoreMinimal.h"
#include "VoxelLightBatch.h"

class IVoxelLightSource;

/**
 * The tops of far land around the camera, for shadows and shade past the column tops window: VoxelLightLayout's
 * FarLevels wrapped maps, each FarSide by FarSide texels, a texel FarFirstTexel blocks wide at level 0 and twice as wide
 * at each level above. A texel holds the highest top of the far land in it, from the finest far terrain tile drawn
 * there. Maps follow the camera a page (FarPage by FarPage texels) at a time; a page new to its map, or under far land
 * that changed, is read again from the IVoxelLightSource, nearest the camera first, and handed to the GPU whole. Each
 * texel carries its page's tag, so the shaders never read a page the GPU has not received yet. Game thread only.
 */
class FVoxelLightFarTops
{
public:
	FVoxelLightFarTops();

	/** Forgets every page: all are read again, and the GPU's are cleared first. */
	void Reset();
	/** The far land over a rectangle of blocks (world x, z) changed: the pages under it are read again. */
	void MarkChanged(const FIntRect& Blocks);
	/** Follows the camera (blocks), reads the waiting pages nearest it, a few dozen a frame, into the batch. */
	void Update(const FVector& CameraBlocks, const IVoxelLightSource& Source, FVoxelLightBatch& Batch);
	/** Where each map stands and the highest top in them, for the shaders. */
	void Describe(FVoxelLightFrame& Frame) const;

private:
	struct FLevel
	{
		bool bValid = false;
		/** The lowest page of the map (world pages). */
		FIntPoint PageMin = FIntPoint::ZeroValue;
		/** The world page each slot holds, and the highest top read into it. */
		TArray<FIntPoint> Pages;
		TArray<uint16> PageTops;
		TSet<FIntPoint> Pending;
	};

	/** Puts a map around the camera's page; slots taking a new page wait to be read. */
	void Follow(int32 Level, const FVector& CameraBlocks);
	/** Reads one page of a map from the source and adds it to the batch. */
	void ReadPage(int32 Level, const FIntPoint& Page, const IVoxelLightSource& Source, FVoxelLightBatch& Batch);
	bool InMap(const FLevel& Map, const FIntPoint& Page) const;

	FLevel Levels[VoxelLightLayout::FarLevels];
	bool bClearGpu = true;
};
