#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Sky/VoxelSkyDrawing.h"
#include "VoxelSkyActor.generated.h"

struct FVoxelLightParams;
struct FVoxelSkyNow;
class FVoxelSkyCore;
class UDirectionalLightComponent;
class UMaterialParameterCollection;
class UPostProcessComponent;
class USkyAtmosphereComponent;
class UStaticMeshComponent;

/** What the weather does to the sky this frame. */
struct FVoxelSkyWeather
{
	/** How much storms darken it, from 0 to 1. */
	float Darkness = 0.f;
	/** Lightning's light this frame, from 0 to 1. */
	float Flash = 0.f;
	/** How cloudy it is, from 0 (only fair-weather clouds) to 1 (a closed deck). */
	float Clouds = 0.f;
	/** The world's seed, which picks the clouds' pattern. */
	uint32 Seed = 0;
	/** The temperature where the camera is (the weather's scale: 0.3 is 0 C): the aurora shows over cold places. */
	float Temperature = 0.5f;
	/** The haze far land fades into, from the weather's fog (UVoxelFogAndCloudsComponent). */
	FVoxelSkyHaze Haze;
};

/**
 * The sky the player sees, following the camera. Turns the level's sun, adds the moon as the
 * atmosphere's second light and CelestialVault's Milky Way dome, draws the sun and moons as balls
 * of cubes, the stars, the aurora and the blocky clouds (FVoxelSkyDrawing), and owns the light
 * levels and exposure: day and night from the time, darkness and flashes from the weather. Unreal's
 * lights only light the sky; the light on the land goes to the voxel lighting (HandLight). Spawned
 * and driven by UVoxelSkySubsystem.
 */
UCLASS()
class VOXELTECH_API AVoxelSkyActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelSkyActor();
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Finds the level's sun, sky light and atmosphere and remembers how bright and placed they were made. */
	void FindLevelSky(UWorld& World);

	/** For a world with a day and night: the Milky Way appears (the sky drawing adds the moons and stars). */
	void BeginDayAndNight(const FVoxelSkyCore& Core);

	/** Shows one moment at the camera. Without Now (a world without a sky) the level's sun stays where it is. */
	void Show(const FVoxelSkyNow* Now, const FVector& Camera, const FVoxelSkyWeather& Weather);

	/**
	 * Gives the atmosphere the far terrain's round planet (crates/horizon/src/planet.rs): its radius in meters, its top
	 * at sea level (centimeters) under the camera, so the horizon line, the curve of the land and the haze below it all
	 * agree. A radius of 0 puts back the level's own atmosphere.
	 */
	void SetPlanet(double RadiusMeters, double SeaLevel);

	/** How brightly the open sky lit things at the last Show, as a share of the day's: 1 by day, a little at night. */
	float GetDaylight() const { return Daylight; }
	/** The haze's light in color: the sun's through the air (nearly white high up, red as it sets) plus a share of the
	 *  night's, in the moon's blue. */
	const FLinearColor& GetDaylightColor() const { return DaylightColor; }

private:
	void Turn(const FVoxelSkyNow& Now, const FVector& Camera);
	void MeasureDaylight(const FVoxelSkyNow* Now);
	void LightUp(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather);
	/** Tints the atmosphere's sky pink and lavender at golden hour (voxel.Sky.GoldenSky), the level's own color otherwise. */
	void TintSky(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather);
	/** Hands the voxel lighting (UVoxelLightingSubsystem) this frame's light: the sun's or the night's direction and
	 *  light, the open sky's light and color, and block light's brightness; and the materials that draw their own color
	 *  (the water) the same. */
	void HandLight(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather);
	/** Where the light that casts shadows comes from, its color (dimmed by the weather) and how wide it is. */
	void AimLight(const FVoxelSkyNow* Now, float Dimmed, FVoxelLightParams& Params) const;
	/** The open sky's light: its color by the sun's height times its brightness by day, night and weather. */
	FLinearColor OpenSkyAmbient(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather) const;
	/** Writes that light to MPC_Light, with how much of it the camera's place gets (SkyShare: none under rock). */
	void ShareLight(const FVoxelLightParams& Params);
	/** Only one of the sun and the moon lights the land at a time: it is the main light for translucency and fog. */
	void PickLeadingLight(const FVoxelSkyNow& Now);
	/** Puts back the level's own atmosphere after a planet. */
	void RestoreLevelAtmosphere(USkyAtmosphereComponent& Air);
	/** Gives the atmosphere a planet of Radius (km) with its top at SeaLevel (centimeters). */
	void CurvePlanet(USkyAtmosphereComponent& Air, float Radius, double SeaLevel);

	TWeakObjectPtr<UDirectionalLightComponent> Sun;
	TWeakObjectPtr<USkyAtmosphereComponent> Atmosphere;
	/** The level's own atmosphere, put back when far terrain stops curving: its radius (km), placement and ground. */
	float LevelRadius = 0.f;
	uint8 LevelTransformMode = 0;
	FColor LevelGround = FColor::Black;
	FLinearColor LevelSkyLuminance = FLinearColor::White;
	/** While set, the planet's top stays at this height under the camera. */
	TOptional<double> PlanetTop;
	float SunIntensity = 0.f;
	FVector Pole = FVector::UpVector;
	float Daylight = 1.f;
	FLinearColor DaylightColor = FLinearColor::White;
	bool bLightValuesLoaded = false;

	UPROPERTY()
	TObjectPtr<UDirectionalLightComponent> MoonLight;

	/** The sky's light for materials (/Game/Lighting/MPC_Light), loaded on first use. */
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> LightValues;

	/** Exposure and color: darker in storms and at night, a jump at each lightning flash. */
	UPROPERTY()
	TObjectPtr<UPostProcessComponent> Grade;

	/** Turns with the sky about its pole, carrying the Milky Way (and the drawn stars with it). */
	UPROPERTY()
	TObjectPtr<USceneComponent> Vault;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> DeepSky;

	/** The sun and moons, stars, aurora and clouds the voxel sky pass draws. */
	TUniquePtr<FVoxelSkyDrawing> Drawing;
};
