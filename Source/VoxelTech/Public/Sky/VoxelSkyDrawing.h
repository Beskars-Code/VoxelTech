#pragma once

#include "CoreMinimal.h"
#include "VoxelSkyParams.h"

class FVoxelSkyPass;
struct FVoxelLightParams;
struct FVoxelSkyNow;
struct FVoxelSkyWeather;
class UWorld;

/** What the sky actor knows of its sky this frame, besides the light it hands the voxel lighting. */
struct FVoxelSkyLightNow
{
	/** The sun's light through the air (lux), even while it sets: how bright its face is drawn. */
	FLinearColor Sunlight = FLinearColor::Black;
	/** The sun's full light (lux), which the night's lights are shares of. */
	float SunIntensity = 0.f;
	/** Turns a world direction into the turning sky's frame, where the Milky Way and the stars sit. */
	FMatrix44f WorldToSky = FMatrix44f::Identity;
};

/** The blocky clouds at a moment, from its light (the sun's or the night's, and the open sky's) and the weather: the sky
 *  pass draws them and the voxel lighting shades the ground under them (FVoxelLightParams::Clouds). */
FVoxelSkyClouds VoxelSkyCloudsOf(const FVoxelSkyNow* Now, const FVoxelLightParams& Light, const FVoxelSkyWeather& Weather);

/**
 * The voxel sky's numbers each frame, for FVoxelSkyPass (Source/VoxelSkyRendering): the sun and the moons as balls of
 * cubes (each moon lit from where its phase puts the sun), the stars at night, the aurora over cold places at night, and
 * the blocky clouds from the weather, drifting with the world's clock. Owned by AVoxelSkyActor, which owns the light.
 */
class FVoxelSkyDrawing
{
public:
	explicit FVoxelSkyDrawing(UWorld& World);
	~FVoxelSkyDrawing();

	/** Draws one moment; without Now (a world without a sky) only the clouds. Light: the light that casts shadows (the
	 *  sun's or the night's), the open sky's light and the clouds, as the voxel lighting gets them. */
	void Show(const FVoxelSkyNow* Now, const FVoxelLightParams& Light, const FVoxelSkyLightNow& Sky, const FVoxelSkyWeather& Weather);

private:
	TUniquePtr<FVoxelSkyPass> Pass;
};
