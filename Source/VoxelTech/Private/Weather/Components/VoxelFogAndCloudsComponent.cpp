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
	/** The fog barrier: the end of the far terrain's reach (voxel.Horizon.Distance, the same from any height), where
	 *  only this share of the far terrain's light still reaches the camera, so the fog hides where far terrain ends and
	 *  nothing past it needs drawing. The haze builds up from where it starts to the barrier.
	 *  The renderer divides density by 1000 and integrates with ln(2) before exp2. */
	constexpr double BarrierTransmission = 0.03;
	const double DistanceFogDensityScale = -10.0 * FMath::Loge(BarrierTransmission) / FMath::Square(FMath::Loge(2.0));
	/** In clear air the fog starts this share of the way to the barrier, so land nearer stays crisp while hills farther
	 *  off fade into the haze, as shader packs draw them; weather fog of ClearFogLimit or more starts it at the camera. */
	TAutoConsoleVariable<float> ClearShare(TEXT("voxel.Weather.ClearFogShare"), 0.4f,
		TEXT("Where the haze starts in clear air, as a share of the way to the fog barrier at the far terrain's end (0 starts it at the camera)."));
	constexpr float ClearFogLimit = 0.4f;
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
	Fog->SetFogDensity(FMath::Lerp(FogDensity * (1.f + ThickestFog * Thickness), CaveFogDensity, UnderRock));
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
	ApplyDistanceFog(UnderRock, Start);
}

float UVoxelFogAndCloudsComponent::FogStart(float WeatherFog, float UnderRock) const
{
	const double Reach = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->GetFogRange();
	const float Clearness = FMath::Square(FMath::Clamp(1.f - WeatherFog / ClearFogLimit, 0.f, 1.f));
	const float Clear = static_cast<float>(Reach * 100.0 * ClearShare.GetValueOnGameThread()) * Clearness;
	return FMath::Lerp(Clear, CaveFogStart, UnderRock);
}

void UVoxelFogAndCloudsComponent::ApplyDistanceFog(float UnderRock, float Start)
{
	const double Range = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->GetFogRange();
	const float Open = 1.f - UnderRock;
	const bool bActive = Range * Open > 0.0;
	// Even at every height, so it hides the barrier from high up too; it builds up only past where the fog starts.
	const double Thickening = FMath::Max(Range - Start / 100.0, Range * 0.1);
	const float VisibilityDensity = bActive ? static_cast<float>(DistanceFogDensityScale / Thickening * Open) : 0.f;
	Fog->SetSecondFogDensity(VisibilityDensity);
	Fog->SetSecondFogHeightFalloff(0.f);
	Fog->SetFogMaxOpacity(bActive ? FMath::Max(FogOpacity, static_cast<float>(1.0 - BarrierTransmission)) : FogOpacity);
	// Past the far terrain's range there is only sky, which keeps its own color instead of the haze's.
	Fog->SetFogCutoffDistance(bActive ? static_cast<float>(Range * 100.0 * 1.05) : FogCutoff);
	Fog->SetEndDistance(bActive ? 0.f : FogEnd);
}
