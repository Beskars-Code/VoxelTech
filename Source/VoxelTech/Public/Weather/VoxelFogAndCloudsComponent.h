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
 * how the level looked, so clear weather looks as the level was made. The sun, sky light and
 * exposure belong to the sky (AVoxelSkyActor), which the weather tells how dark it is.
 */
UCLASS()
class VOXELTECH_API UVoxelFogAndCloudsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Finds the level's clouds and height fog, and lays the fog on the sea (Unreal centimeters). */
	void Find(UWorld& World, double SeaLevel);
	/** DaylightColor is UVoxelSkySubsystem::GetDaylightColor: fog glows less at night, and red at sunset. */
	void Apply(const FVoxelWeatherSample& Weather, const FLinearColor& DaylightColor);

private:
	void FindFog(UWorld& World, double SeaLevel);
	void FindClouds(UWorld& World);

	TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
	TWeakObjectPtr<UVolumetricCloudComponent> Clouds;
	float FogDensity = 0.f;
	float FogFalloff = 0.f;
	FLinearColor FogInscattering = FLinearColor::White;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CloudMaterial;
};
