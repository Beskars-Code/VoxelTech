#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelSkyParams.h"
#include "Weather/VoxelWeatherCore.h"
#include "VoxelWeatherActor.generated.h"

class FVoxelShelterMap;
class UDecalComponent;
class UTexture2D;
class UVoxelFogAndCloudsComponent;
class UVoxelPrecipitationComponent;
class UVoxelWeatherAudioComponent;

/**
 * What the weather looks and sounds like around the camera, which it follows: clouds and
 * fog, one precipitation layer per kind the world uses, wet ground (a decal reading the
 * weather map), and the rain and thunder sound. Spawned and driven by UVoxelWeatherSubsystem.
 */
UCLASS()
class VOXELTECH_API AVoxelWeatherActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelWeatherActor();

	/** Makes the precipitation layers and finds the level's sky. */
	void Setup(const FVoxelWeatherCore& Core);

	/**
	 * Shows the weather at the camera; Flash (0 to 1) is lightning's light, MostWet the wettest
	 * ground nearby (0 hides the wet-ground decal). How bright the sky lights things comes from UVoxelSkySubsystem.
	 */
	void Show(const FVoxelWeatherSample& Weather, const FVector& Camera, float Flash, float MostWet);
	/** The haze far land fades into, as the last Show left it: the sky draws it (FVoxelSkyWeather::Haze). */
	FVoxelSkyHaze GetHaze() const;

	/** Thunder heard after Delay seconds, from a strike Distance centimeters away. */
	void Thunder(float Delay, float Strength, float Distance);

private:
	UPROPERTY()
	TObjectPtr<UVoxelFogAndCloudsComponent> FogAndClouds;

	UPROPERTY()
	TObjectPtr<UVoxelWeatherAudioComponent> Sound;

	UPROPERTY()
	TObjectPtr<UDecalComponent> WetGround;

	UPROPERTY()
	TArray<TObjectPtr<UVoxelPrecipitationComponent>> Precipitation;

	/** Which precipitation layers wet the ground (rain does, snow and dust do not). */
	TArray<bool> Wets;

	/** Roof heights around the camera, so rain stops under leaves and roofs. */
	UPROPERTY()
	TObjectPtr<UTexture2D> ShelterTexture;

	TSharedPtr<FVoxelShelterMap> Shelter;
};
