#include "Weather/Components/VoxelFogAndCloudsComponent.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Horizon/VoxelHorizonSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sky/VoxelSkySubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelWeather, Log, All);

namespace
{
	/** The engine cloud material's controls (/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud). */
	const FName Coverage(TEXT("Cloud_GlobalCoverage"));
	const FName Density(TEXT("Cloud_GlobalDensity"));
	const FName Storm(TEXT("StormClouds"));
	/** Coverage from scattered clouds to a closed deck, and the material's own density. */
	constexpr float ClearCoverage = -0.35f;
	constexpr float OvercastCoverage = 0.7f;
	constexpr float BaseDensity = 0.008f;
	/** How much thicker fog gets at full weather fog. */
	constexpr float ThickestFog = 40.f;
	/** How much of the far terrain's light reaches the camera from the end of its range when the fog starts at the
	 *  camera (about 45% in clear air, where FogStart pushes the start out): a light haze, since far terrain fades out
	 *  by itself over its last stretch (M_VoxelHorizon) and the planet's curve hides the rest.
	 *  The renderer divides density by 1000 and integrates with ln(2) before exp2. */
	constexpr double DistanceFogTransmission = 0.25;
	const double DistanceFogDensityScale = -10.0 * FMath::Loge(DistanceFogTransmission) / FMath::Square(FMath::Loge(2.0));
	/** In clear air the height fog starts this share of the far terrain's reach away, so the nearer land stays crisp
	 *  (as Distant Horizons keeps its first 40% clear); weather fog of ClearFogLimit or more starts it at the camera. */
	constexpr double ClearShare = 0.4;
	constexpr float ClearFogLimit = 0.4f;
	/** Under rock: where the fog starts (centimeters) and how thick it is, even at every height, so far walls fade to
	 *  black from about 120 m and are gone by about 350 m. */
	constexpr float CaveFogStart = 12000.f;
	constexpr float CaveFogDensity = 0.35f;
}

void UVoxelFogAndCloudsComponent::Find(UWorld& World, double SeaLevel)
{
	FindFog(World, SeaLevel);
	FindClouds(World);
	UE_LOG(LogVoxelWeather, Log, TEXT("Weather fog and clouds: height fog %s, clouds %s"),
		Fog.IsValid() ? TEXT("found") : TEXT("missing"), CloudMaterial ? *CloudMaterial->Parent->GetName() : TEXT("missing"));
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

void UVoxelFogAndCloudsComponent::FindClouds(UWorld& World)
{
	for (TActorIterator<AActor> It(&World); It && !Clouds.IsValid(); ++It)
	{
		Clouds = It->FindComponentByClass<UVolumetricCloudComponent>();
	}
	if (!Clouds.IsValid() || !Clouds->GetMaterial()) { return; }
	CloudMaterial = UMaterialInstanceDynamic::Create(Clouds->GetMaterial(), this);
	Clouds->SetMaterial(CloudMaterial);
}

void UVoxelFogAndCloudsComponent::Apply(const FVoxelWeatherSample& Weather)
{
	const float Gloom = Weather.Darkness;
	ApplyFog(Weather);
	if (CloudMaterial)
	{
		CloudMaterial->SetScalarParameterValue(Coverage, FMath::Lerp(ClearCoverage, OvercastCoverage, Weather.Clouds));
		CloudMaterial->SetScalarParameterValue(Density, BaseDensity * (1.f + 2.f * Gloom));
		CloudMaterial->SetScalarParameterValue(Storm, FMath::Clamp(Gloom * 1.2f - 0.2f, 0.f, 1.f));
	}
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
	Fog->SetStartDistance(FogStart(Weather.Fog, UnderRock));
	// Fog glows in the weather's color in the light that reaches it: clear weather's is the haze of the sky near the
	// horizon, so far land fades into the sky behind it. The sun's light through the air tints it (red at sunset),
	// storms and the night dim it, and the sky atmosphere adds its own blue.
	Fog->SetFogInscatteringColor(Weather.FogColor * Sky->GetDaylightColor() * (FMath::Lerp(1.f, 0.35f, Gloom) * Open));
	Fog->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor::White * Open);
	Fog->SetVolumetricFog(Weather.Fog > 0.12f && !Sky->IsUnderRock());
	ApplyDistanceFog(UnderRock);
}

float UVoxelFogAndCloudsComponent::FogStart(float WeatherFog, float UnderRock) const
{
	const double Reach = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->GetFogRange();
	const float Clearness = FMath::Square(FMath::Clamp(1.f - WeatherFog / ClearFogLimit, 0.f, 1.f));
	const float Clear = static_cast<float>(Reach * 100.0 * ClearShare) * Clearness;
	return FMath::Lerp(Clear, CaveFogStart, UnderRock);
}

void UVoxelFogAndCloudsComponent::ApplyDistanceFog(float UnderRock)
{
	const double Range = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->GetFogRange();
	const float Open = 1.f - UnderRock;
	const bool bActive = Range * Open > 0.0;
	const float VisibilityDensity = bActive ? static_cast<float>(DistanceFogDensityScale / Range * Open) : 0.f;
	Fog->SetSecondFogDensity(VisibilityDensity);
	Fog->SetSecondFogHeightFalloff(0.f);
	Fog->SetFogMaxOpacity(bActive ? FMath::Max(FogOpacity, static_cast<float>(1.0 - DistanceFogTransmission)) : FogOpacity);
	// Past the far terrain's range there is only sky, which keeps its own color instead of the haze's.
	Fog->SetFogCutoffDistance(bActive ? static_cast<float>(Range * 100.0 * 1.05) : FogCutoff);
	Fog->SetEndDistance(bActive ? 0.f : FogEnd);
}
