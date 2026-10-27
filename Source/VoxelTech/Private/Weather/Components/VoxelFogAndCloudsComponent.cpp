#include "Weather/Components/VoxelFogAndCloudsComponent.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Horizon/VoxelHorizonSubsystem.h"
#include "Sky/VoxelSkySubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelWeather, Log, All);

namespace
{
	/** The haze's glow toward the sun, as shader packs draw it: warm around a low sun, so far trees and hills fade into
	 *  its light. A share of the haze's own color, and how tight the glow is around the sun (higher is tighter). */
	TAutoConsoleVariable<float> SunHaze(TEXT("voxel.Weather.SunHaze"), 2.f,
		TEXT("How brightly the haze glows toward the sun, in the sun's color through the air (0 turns it off)."));
	TAutoConsoleVariable<float> SunHazeTightness(TEXT("voxel.Weather.SunHazeTightness"), 8.f,
		TEXT("How tightly the haze's glow gathers around the sun (the fog's directional inscattering exponent)."));
	/** How much thicker fog gets at full weather fog. */
	constexpr float ThickestFog = 40.f;
	/** The end of the far terrain's reach (voxel.Horizon.Distance, the same from any height), where only this share of
	 *  the far terrain's light is left in the haze (FVoxelSkyHaze, which the sky draws), so where far terrain ends never
	 *  shows and nothing past it needs drawing. */
	constexpr float ReachLight = 0.03f;
	/** In light weather the weather's fog starts this share of the way to the far terrain's reach, so land nearer stays
	 *  crisp; weather fog of ClearFogLimit or more starts it at the camera. */
	TAutoConsoleVariable<float> ClearShare(TEXT("voxel.Weather.ClearFogShare"), 0.4f,
		TEXT("Where light weather's fog starts, as a share of the way to the far terrain's reach (0 starts it at the camera)."));
	constexpr float ClearFogLimit = 0.4f;

	/** How much of the sky's haze shows (FVoxelSkyHaze): all of it up to HazeFogStart of weather fog, none from
	 *  ClearFogLimit up. Thick weather fog already hides far land in its own color, and the sky's haze laid over it would
	 *  bring the land's depth back as bluish silhouettes. */
	constexpr float HazeFogStart = 0.1f;
	float HazeShareOf(float WeatherFog)
	{
		return 1.f - FMath::Clamp((WeatherFog - HazeFogStart) / (ClearFogLimit - HazeFogStart), 0.f, 1.f);
	}

	/** How clear the air is, from 1 without weather fog down to 0 at ClearFogLimit and thicker fog. */
	float ClearnessOf(float WeatherFog)
	{
		return FMath::Square(FMath::Clamp(1.f - WeatherFog / ClearFogLimit, 0.f, 1.f));
	}
	/** Under rock: where the fog starts (centimeters) and how thick it is, even at every height, so far walls fade to
	 *  black from about 120 m and are gone by about 350 m. */
	constexpr float CaveFogStart = 12000.f;
	constexpr float CaveFogDensity = 0.35f;
}

void UVoxelFogAndCloudsComponent::Find(UWorld& World, double SeaLevel)
{
	FindFog(World, SeaLevel);
	HideClouds(World);
	UE_LOG(LogVoxelWeather, Log, TEXT("Weather fog: height fog %s"), Fog.IsValid() ? TEXT("found") : TEXT("missing"));
}

void UVoxelFogAndCloudsComponent::FindFog(UWorld& World, double SeaLevel)
{
	TActorIterator<AExponentialHeightFog> HeightFog(&World);
	if (!HeightFog) { return; }
	Fog = HeightFog->GetComponent();
	// Height fog thins above its base; the level's sits far below the land, so lay it on the sea.
	Fog->SetMobility(EComponentMobility::Movable);
	Fog->SetWorldLocation(FVector(Fog->GetComponentLocation().X, Fog->GetComponentLocation().Y, SeaLevel));
	FogDensity = Fog->FogDensity;
	FogFalloff = Fog->FogHeightFalloff;
	FogOpacity = Fog->FogMaxOpacity;
	FogCutoff = Fog->FogCutoffDistance;
	FogEnd = Fog->EndDistance;
}

void UVoxelFogAndCloudsComponent::HideClouds(UWorld& World)
{
	for (TActorIterator<AActor> It(&World); It; ++It)
	{
		if (UVolumetricCloudComponent* Clouds = It->FindComponentByClass<UVolumetricCloudComponent>()) { Clouds->SetVisibility(false); }
	}
}

void UVoxelFogAndCloudsComponent::Apply(const FVoxelWeatherSample& Weather)
{
	ApplyFog(Weather);
}

void UVoxelFogAndCloudsComponent::ApplyFog(const FVoxelWeatherSample& Weather)
{
	if (!Fog.IsValid()) { return; }
	const float Gloom = Weather.Darkness;
	const UVoxelSkySubsystem* Sky = GetWorld()->GetSubsystem<UVoxelSkySubsystem>();
	// Under rock it becomes Minecraft's cave fog: even, black and starting further out, so far walls (and any far
	// terrain past them) fade into the dark instead of glowing.
	const float UnderRock = Sky->GetUnderRock();
	const float Open = 1.f - UnderRock;
	const float Thickness = Weather.Fog * Weather.Fog;
	// The level's own thickness was clear air's haze, which the sky's haze is now (ApplyHaze): this fog is only what the
	// weather adds, mist, rain and dust.
	Fog->SetFogDensity(FMath::Lerp(FogDensity * ThickestFog * Thickness, CaveFogDensity, UnderRock));
	// Thick fog hangs lower and lies more evenly.
	Fog->SetFogHeightFalloff(FogFalloff * FMath::Lerp(1.f, 0.6f, Weather.Fog) * Open);
	const float Start = FogStart(Weather.Fog, UnderRock);
	Fog->SetStartDistance(Start);
	// Fog glows in the weather's color in the light that reaches it: clear weather's is the haze of the sky near the
	// horizon, so far land fades into the sky behind it. The sun's light through the air tints it (red at sunset),
	// storms and the night dim it, and the sky atmosphere adds its own blue.
	Fog->SetFogInscatteringColor(Weather.FogColor * Sky->GetDaylightColor() * (FMath::Lerp(1.f, 0.35f, Gloom) * Open));
	Fog->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor::White * Open);
	// Toward the sun the haze glows in the sun's color (needs the sun as the atmosphere's sun light, as it is).
	Fog->SetDirectionalInscatteringColor(Sky->GetDaylightColor() * (SunHaze.GetValueOnGameThread() * FMath::Lerp(1.f, 0.2f, Gloom) * Open));
	Fog->SetDirectionalInscatteringExponent(SunHazeTightness.GetValueOnGameThread());
	Fog->SetDirectionalInscatteringStartDistance(0.f);
	// No volumetric fog: it scatters light by Unreal's shadow maps, which the voxel lighting does without, so it would glow in caves.
	Fog->SetVolumetricFog(false);
	ApplyHaze(Weather.Fog, UnderRock);
}

float UVoxelFogAndCloudsComponent::FogStart(float WeatherFog, float UnderRock) const
{
	const double Reach = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->GetFogRange();
	const float Clear = static_cast<float>(Reach * 100.0 * ClearShare.GetValueOnGameThread()) * ClearnessOf(WeatherFog);
	return FMath::Lerp(Clear, CaveFogStart, UnderRock);
}

void UVoxelFogAndCloudsComponent::ApplyHaze(float WeatherFog, float UnderRock)
{
	const double Range = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->GetFogRange();
	const float Open = 1.f - UnderRock;
	const bool bActive = Range * Open > 0.0;
	// The haze is the sky's (FVoxelSkyHaze): far land fades into the sky atmosphere's own light behind it, building up
	// from the camera to leave ReachLight at the reach, from any height. Under rock the cave fog hides everything far,
	// so the haze fades out with the open air, and in thick weather the weather's fog hides it in its own color.
	Haze.End = bActive ? static_cast<float>(Range) : 0.f;
	Haze.EndLight = bActive ? FMath::Lerp(1.f, ReachLight, Open * HazeShareOf(WeatherFog)) : 1.f;
	Fog->SetSecondFogDensity(0.f);
	Fog->SetFogMaxOpacity(FogOpacity);
	// Past the far terrain's range there is only sky, which keeps its own color instead of the fog's.
	Fog->SetFogCutoffDistance(bActive ? static_cast<float>(Range * 100.0 * 1.05) : FogCutoff);
	Fog->SetEndDistance(bActive ? 0.f : FogEnd);
}
