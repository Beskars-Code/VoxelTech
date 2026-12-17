#pragma once

#include "CoreMinimal.h"
#include "Terrain/VoxelTerrainCore.h"

class FVoxelEffectsCore;
class UVoxelTerrainSubsystem;

/** Refreshes source influence after surrounding fluid changes, without remeshing the terrain. */
class FVoxelLiquidSources
{
public:
	void SetColumn(const FIntPoint& Column, const TArray<FVoxelEffectSpot>& Spots);
	void Invalidate(const FIntRect& Changed, FVoxelEffectsCore& Effects);
	void Update(const UVoxelTerrainSubsystem& Terrain, FVoxelEffectsCore& Effects, const FVector& Camera);

private:
	void Clear(FVoxelEffectsCore& Effects);
	FIntPoint PopClosest(const FIntPoint& Camera);
	void Apply(const FIntPoint& Column, const UVoxelTerrainSubsystem& Terrain, FVoxelEffectsCore& Effects) const;
	TMap<FIntPoint, TArray<FVoxelEffectSpot>> Columns;
	TSet<FIntPoint> Pending;
};
