#pragma once

#include "CoreMinimal.h"

class FVoxelHorizonTiles;
class UMaterialParameterCollection;
class UTexture2D;
class UWorld;
struct FVoxelHorizonTileKey;

/**
 * The hand-off between near terrain and far terrain: which near chunks still draw and their share of the seam's
 * complementary coverage mask. The subsystem follows the blend between selections too. The world, parameter collection
 * and coverage texture belong to the subsystem (its garbage collected properties keep them alive); this object never outlives it.
 */
class FVoxelHorizonHandOff
{
public:
	/** Side of the coverage mask in chunk columns, which is also the coverage texture's size in texels. */
	static constexpr int32 MaskSide = 128;

	/** FollowSeconds is the hand-off interval, capped at 0.05 seconds so a completed fade releases held chunks. */
	FVoxelHorizonHandOff(UWorld& InWorld, UMaterialParameterCollection& InParameters, UTexture2D& InCoverage, double InFollowSeconds);

	/** The chunk columns near terrain draws, but for those in the seam where far terrain fades in over them. */
	TSet<FIntPoint> CoveredColumns(const FVector& Camera, double Radius) const;
	/** Whether near terrain draws every chunk column of the tile, which then needs no far terrain. */
	static bool Covers(const TSet<FIntPoint>& Columns, const FVoxelHorizonTileKey& Key, const FVector& Camera, double Radius);
	/** Keeps chunks outside the radius until their far replacement is ready and their near contribution is zero. */
	void HandOff(const FVoxelHorizonTiles& Tiles, const FVector& Camera, double Radius);
	/** Advances the blend and hand-off every FollowSeconds. Camera is the last selection's, with MAX_dbl in X before
	 *  the first. RadiusNow is asked only when a hand-off runs. */
	void FollowDrawn(const FVoxelHorizonTiles& Tiles, const FVector& Camera, double Now, TFunctionRef<double()> RadiusNow);
	/** Sets the seam where far terrain fades in over near chunks. Reach is how far far terrain reaches, in meters (none
	 *  when zero or less), and Pull how far it moves toward the camera, as a share of its distance. */
	void UpdateSeam(double Radius, double Reach, float Pull);
	/** Advances each actually drawn near column's contribution and uploads the mask only when its bytes or origin change. */
	bool RefreshCoverageMask(const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles);
	/** Gives near terrain back every chunk it received, as when far terrain is off. */
	void ReleaseDetailView();

private:
	bool FarReady(const FIntPoint& Column, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles) const;
	float TargetWeight(const FIntPoint& Column, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles) const;
	float NearWeight(const FIntPoint& Column) const;
	void UpdateWeights(const TSet<FIntPoint>& Shown, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles);
	void FadeColumn(const FIntPoint& Column, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles, float DeltaSeconds);
	bool UploadMask(const FIntPoint& Origin, TArray<uint8> Mask);

	UWorld& World;
	UMaterialParameterCollection& Parameters;
	UTexture2D& Coverage;
	double FollowSeconds;
	double NextHandOff = 0;
	double LastWeightUpdate = -1;
	TMap<FIntPoint, float> NearWeights;
	FIntPoint MaskOrigin = FIntPoint(MAX_int32, MAX_int32);
	TArray<uint8> LastMask;
};
