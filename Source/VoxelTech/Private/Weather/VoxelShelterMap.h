#pragma once

#include "CoreMinimal.h"

class UTexture2D;
class UVoxelTerrainSubsystem;

/**
 * Roof heights around the camera, for precipitation: each texel is the top of the highest
 * solid or liquid block (leaves, roofs and water included, plants not) in one column, in Unreal centimeters,
 * from the blocks the server sent. Re-read a few hundred columns per frame, and again
 * whenever the camera moves away or a while has passed.
 */
class FVoxelShelterMap
{
public:
	/** Columns along each side. */
	static constexpr int32 Side = 64;

	/** A transient 32-bit float texture of Side by Side texels for the result. */
	static UTexture2D* MakeTexture(UObject* Outer);

	explicit FVoxelShelterMap(UTexture2D* InTexture);

	void Update(const UVoxelTerrainSubsystem& Terrain, const FVector& Camera);

	/** The map's corner relative to the camera and its width, in centimeters (x, y, width). */
	FVector4f Area(const FVector& Camera) const;

private:
	/** Starts reading a new map when the camera moved away or a while passed; returns whether it did. */
	bool StartPass(const FVector& Camera);
	/** Reads the next columns of the pass, and uploads the map once all are read. */
	void ReadColumns(const UVoxelTerrainSubsystem& Terrain);
	void Upload();

	TWeakObjectPtr<UTexture2D> Texture;
	TArray<float> Heights;
	/** The corner column of the map being read, and of the one shown. */
	FIntPoint Corner = FIntPoint::ZeroValue;
	FIntPoint ShownCorner = FIntPoint::ZeroValue;
	/** The next column to read; INDEX_NONE between passes. */
	int32 Next = INDEX_NONE;
	double PassStarted = -1.0;
	bool bShown = false;
};
