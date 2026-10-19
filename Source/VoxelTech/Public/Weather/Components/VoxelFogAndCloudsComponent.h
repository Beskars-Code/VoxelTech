#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weather/VoxelWeatherCore.h"
#include "VoxelFogAndCloudsComponent.generated.h"

class UExponentialHeightFogComponent;
class UMaterialInstanceDynamic;
class UVolumetricCloudComponent;

/**
 * The level's fog and clouds under the weather: thickens and tints the height fog (moved to
 * sea level so mist gathers in low ground; volumetric fog in mist, sandstorms and storms) and
 * drives the engine's volumetric cloud material (coverage, density, storm clouds). Remembers
 * how thick the level made its fog, so clear weather's is that thick; the fog's color is the
 * weather's, lit as the sky lights the land, and under rock it turns into an even, black cave
 * fog. A second, uniform layer hides the finite horizon's edge even above the sea-level haze.
 * The sun, sky light and exposure belong to the sky (AVoxelSkyActor), which the weather
 * tells how dark it is.
 */
UCLASS()
class VOXELTECH_API UVoxelFogAndCloudsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Finds the level's clouds and height fog, and lays the fog on the sea (Unreal centimeters). */
	void Find(UWorld& World, double SeaLevel);
	/** Shows the weather's fog and clouds; the fog reads the sky (UVoxelSkySubsystem): its daylight color (dim at night, red at sunset) and how far under rock the camera is. */
	void Apply(const FVoxelWeatherSample& Weather);

private:
	void FindFog(UWorld& World, double SeaLevel);
	void FindClouds(UWorld& World);
	void ApplyFog(const FVoxelWeatherSample& Weather);
	void ApplyDistanceFog(float UnderRock);
	/** Where the height fog starts, in centimeters: well into the far terrain's reach in clear air, nearer as the
	 *  weather's own fog thickens, and the cave fog's start under rock. */
	float FogStart(float WeatherFog, float UnderRock) const;

	TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
	TWeakObjectPtr<UVolumetricCloudComponent> Clouds;
	float FogDensity = 0.f;
	float FogFalloff = 0.f;
	float FogOpacity = 1.f;
	float FogCutoff = 0.f;
	float FogEnd = 0.f;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CloudMaterial;
};
