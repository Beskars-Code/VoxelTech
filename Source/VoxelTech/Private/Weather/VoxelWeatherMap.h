#pragma once

#include "CoreMinimal.h"
#include "Weather/VoxelWeatherCore.h"

class UTextureRenderTarget2D;

/**
 * The weather map around the camera that plants, leaves and the wet-ground decal read
 * (RT_WeatherMap): each texel is one cell's wind strength (red, km/h / 100) and ground
 * wetness (green), which rises quickly in rain and dries over about two minutes. A worker
 * samples every cell about twice a second, keeping each cell's place, so the game thread
 * only uploads the result. The map follows the camera in whole cells.
 */
class FVoxelWeatherMap
{
public:
	/** Texels along each side, and blocks per texel. */
	static constexpr int32 Side = 64;
	static constexpr int32 CellBlocks = 8;

	FVoxelWeatherMap(TSharedRef<const FVoxelWeatherCore, ESPMode::ThreadSafe> InCore, UTextureRenderTarget2D* InTarget);
	~FVoxelWeatherMap();

	/** Starts a new sampling once the last finished and enough time passed; uploads finished ones. */
	void Update(const FVector& Camera, const FVoxelWeatherOverrides& Overrides);

	/** The map's corner and width in centimeters (x, y, width), for MPC_Weather's MapArea. */
	FVector3f Area() const;

	/** The wettest cell's wetness (0 to 1); the wet-ground decal hides at 0. */
	float GetMostWet() const { return MostWet; }

private:
	struct FJob;

	void Upload(TArray<FColor> Texels);

	TSharedRef<const FVoxelWeatherCore, ESPMode::ThreadSafe> Core;
	TWeakObjectPtr<UTextureRenderTarget2D> Target;
	/** Shared with the worker; holds each cell's place and the latest result. */
	TSharedRef<FJob, ESPMode::ThreadSafe> Job;
	/** The corner cell of the map now shown. */
	FIntPoint ShownCorner = FIntPoint::ZeroValue;
	float MostWet = 0.f;
	double LastStart = -1.0;
};
