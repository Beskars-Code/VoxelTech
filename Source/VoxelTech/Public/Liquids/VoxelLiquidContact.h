#pragma once

#include "CoreMinimal.h"

class UWorld;
class FVoxelTerrainCore;

/** One body's contact history. Samples loaded fluid surfaces and plays that fluid's contact effect. */
class FVoxelLiquidContact
{
public:
	void Update(UWorld& World, const FVector& FeetCm, float Width, float Height, float Seconds);

private:
	bool Track(const FVoxelTerrainCore* Core, double Moved, float Seconds);
	FVector PreviousFeet = FVector::ZeroVector;
	const FVoxelTerrainCore* PreviousCore = nullptr;
	uint16 Family = 0;
	double Distance = 0.0;
	float Elapsed = 0.f;
	bool bStarted = false;
};
