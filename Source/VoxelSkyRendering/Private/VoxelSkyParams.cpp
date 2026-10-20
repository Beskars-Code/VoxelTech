#include "VoxelSkyParams.h"

FVoxelSkyCloudPlace VoxelSkyCloudPlace(const FVoxelSkyClouds& Clouds, const FVector& Camera)
{
	const double CellSize = FMath::Max(Clouds.CellSize, 1.f);
	const FVector2d Place = (FVector2d(Camera.X, Camera.Y) / 100.0 + Clouds.Drift) / CellSize;
	const FVector2d Cell(FMath::FloorToDouble(Place.X), FMath::FloorToDouble(Place.Y));
	// Cells repeat every 2^31 of them: far past where anyone travels, or where the wind carries the pattern in years.
	return {FIntPoint(static_cast<int32>(FMath::Fmod(Cell.X, 2147483648.0)), static_cast<int32>(FMath::Fmod(Cell.Y, 2147483648.0))),
		FVector2f(Place - Cell)};
}
