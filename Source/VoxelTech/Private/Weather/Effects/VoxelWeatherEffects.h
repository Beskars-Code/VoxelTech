#pragma once

#include "CoreMinimal.h"
#include "Weather/Effects/VoxelWeatherEffect.h"

class AVoxelRollingActor;

/** `lightning`: a bolt at the strike, a flash over the sky, and thunder once its sound arrives. */
class FVoxelLightningEffect : public IVoxelWeatherEffect
{
public:
	virtual void Play(UVoxelWeatherSubsystem& Weather, const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event) override;
};

/** `roll`: the effect's plant model rolling along the ground with the wind, a few at a time. */
class FVoxelRollEffect : public IVoxelWeatherEffect
{
public:
	virtual void Play(UVoxelWeatherSubsystem& Weather, const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event) override;

private:
	TArray<TWeakObjectPtr<AVoxelRollingActor>> Rolling;
};
