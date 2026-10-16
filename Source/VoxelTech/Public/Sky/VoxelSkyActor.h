#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelSkyActor.generated.h"

struct FVoxelSkyNow;
class FVoxelSkyCore;
class UDirectionalLightComponent;
class UPostProcessComponent;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UStaticMeshComponent;
class UVoxelMoonComponent;
class UVoxelStarsComponent;

/** What the weather does to the sky this frame. */
struct FVoxelSkyWeather
{
	/** How much storms darken it, from 0 to 1. */
	float Darkness = 0.f;
	/** Lightning's light this frame, from 0 to 1. */
	float Flash = 0.f;
};

/**
 * The sky the player sees, following the camera. Turns the level's sun, adds the moon as the
 * atmosphere's second light, the moons (UVoxelMoonComponent), the stars (UVoxelStarsComponent)
 * and CelestialVault's Milky Way dome, keeps the sky light capturing the sky as it changes,
 * and owns the light levels and exposure: day and night from the time, darkness and flashes
 * from the weather. Spawned and driven by UVoxelSkySubsystem.
 */
UCLASS()
class VOXELTECH_API AVoxelSkyActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelSkyActor();

	/** Finds the level's sun and sky light and remembers how bright they were made. */
	void FindLevelSky(UWorld& World);

	/** For a world with a day and night: the sky light starts capturing the changing sky, and the moons, the stars and the Milky Way appear. */
	void BeginDayAndNight(const FVoxelSkyCore& Core);

	/** Shows one moment at the camera. Without Now (a world without a sky) the level's sun stays where it is. */
	void Show(const FVoxelSkyNow* Now, const FVector& Camera, const FVoxelSkyWeather& Weather);

	/** How brightly the open sky lit things at the last Show, as a share of the day's: 1 by day, a little at night. */
	float GetDaylight() const { return Daylight; }
	/** That light in color: the sun's through the air (nearly white high up, red as it sets) plus the night's (white). */
	const FLinearColor& GetDaylightColor() const { return DaylightColor; }

private:
	void Turn(const FVoxelSkyNow& Now, const FVector& Camera);
	void MeasureDaylight(const FVoxelSkyNow* Now);
	void LightUp(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather);
	/** Only one of the sun and the moon lights the land at a time: it casts the shadows and is the main light for translucency, water and fog. */
	void PickLeadingLight(const FVoxelSkyNow& Now);

	TWeakObjectPtr<UDirectionalLightComponent> Sun;
	TWeakObjectPtr<USkyLightComponent> SkyLight;
	TWeakObjectPtr<USkyAtmosphereComponent> Atmosphere;
	float SunIntensity = 0.f;
	float SkyIntensity = 0.f;
	FVector Pole = FVector::UpVector;
	float Daylight = 1.f;
	FLinearColor DaylightColor = FLinearColor::White;

	UPROPERTY()
	TObjectPtr<UDirectionalLightComponent> MoonLight;

	/** Exposure and color: darker in storms and at night, a jump at each lightning flash. */
	UPROPERTY()
	TObjectPtr<UPostProcessComponent> Grade;

	/** Turns with the sky about its pole, carrying the Milky Way and the stars. */
	UPROPERTY()
	TObjectPtr<USceneComponent> Vault;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> DeepSky;

	UPROPERTY()
	TObjectPtr<UVoxelStarsComponent> Stars;

	UPROPERTY()
	TArray<TObjectPtr<UVoxelMoonComponent>> Moons;
};
