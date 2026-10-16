#pragma once

#include "CoreMinimal.h"
#include "Weather/VoxelWeatherCore.h"

class UVoxelWeatherSubsystem;

/**
 * Plays one kind of weather effect (`kind` in definitions/weather_effects), reading that kind's
 * settings from the effect. UVoxelWeatherSubsystem keeps one per kind name and hands it every
 * event of that kind; a new kind (a tornado) is a new implementation plus its registration there.
 */
class IVoxelWeatherEffect
{
public:
	virtual ~IVoxelWeatherEffect() = default;

	virtual void Play(UVoxelWeatherSubsystem& Weather, const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event) = 0;
};
