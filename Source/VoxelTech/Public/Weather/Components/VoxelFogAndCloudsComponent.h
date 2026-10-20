#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weather/VoxelWeatherCore.h"
#include "VoxelFogAndCloudsComponent.generated.h"

class UExponentialHeightFogComponent;

/**
 * The level's fog under the weather, and its clouds put away: thickens and tints the height fog
 * (moved to sea level so mist gathers in low ground) and hides the level's volumetric clouds, since
 * the sky draws blocky clouds from the weather's cloud cover (FVoxelSkyDrawing). Remembers how thick
 * the level made its fog, so clear weather's is that thick; the fog's color is the weather's, lit as
 * the sky lights the land, and under rock it turns into an even, black cave fog. A second layer,
 * even at every height, is the fog barrier: it closes almost fully at the far terrain's end, from
 * any height, so where far terrain stops never shows and nothing past it is drawn. The sun, sky light and
 * exposure belong to the sky (AVoxelSkyActor), which the weather tells how dark and cloudy it is.
 */
UCLASS()
class VOXELTECH_API UVoxelFogAndCloudsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Finds the level's height fog and lays it on the sea (Unreal centimeters), and hides the level's volumetric clouds. */
	void Find(UWorld& World, double SeaLevel);
	/** Shows the weather's fog; it reads the sky (UVoxelSkySubsystem): its daylight color (dim at night, red at sunset) and how far under rock the camera is. */
	void Apply(const FVoxelWeatherSample& Weather);

private:
	void FindFog(UWorld& World, double SeaLevel);
	void HideClouds(UWorld& World);
	void ApplyFog(const FVoxelWeatherSample& Weather);
	/** The even fog that reaches the barrier at the far terrain's end; Start: where the fog starts (centimeters). */
	void ApplyDistanceFog(float UnderRock, float Start);
	/** Where the fog starts, in centimeters: well on the way to the barrier in clear air, nearer as the weather's own
	 *  fog thickens, and the cave fog's start under rock. */
	float FogStart(float WeatherFog, float UnderRock) const;

	TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
	float FogDensity = 0.f;
	float FogFalloff = 0.f;
	float FogOpacity = 1.f;
	float FogCutoff = 0.f;
	float FogEnd = 0.f;
};
