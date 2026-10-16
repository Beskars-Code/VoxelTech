#include "Weather/VoxelFogAndCloudsComponent.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"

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
	FogInscattering = Fog->FogInscatteringLuminance;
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

void UVoxelFogAndCloudsComponent::Apply(const FVoxelWeatherSample& Weather, const FLinearColor& DaylightColor)
{
	const float Gloom = Weather.Darkness;
	if (Fog.IsValid())
	{
		const float Thickness = Weather.Fog * Weather.Fog;
		Fog->SetFogDensity(FogDensity * (1.f + ThickestFog * Thickness));
		// Thick fog hangs lower and lies more evenly.
		Fog->SetFogHeightFalloff(FogFalloff * FMath::Lerp(1.f, 0.6f, Weather.Fog));
		// Fog glows in the light that reaches it: the sun's through the air (orange at sunset), dim at night, so far
		// land fades into the sky behind it instead of into a grey haze.
		const FLinearColor Lit = Weather.FogColor * FMath::Lerp(1.f, 0.35f, Gloom);
		const FLinearColor Color = FMath::Lerp(FogInscattering, Lit, FMath::Clamp(Weather.Fog * 1.6f, 0.f, 1.f));
		Fog->SetFogInscatteringColor(Color * DaylightColor);
		Fog->SetVolumetricFog(Weather.Fog > 0.12f);
	}
	if (CloudMaterial)
	{
		CloudMaterial->SetScalarParameterValue(Coverage, FMath::Lerp(ClearCoverage, OvercastCoverage, Weather.Clouds));
		CloudMaterial->SetScalarParameterValue(Density, BaseDensity * (1.f + 2.f * Gloom));
		CloudMaterial->SetScalarParameterValue(Storm, FMath::Clamp(Gloom * 1.2f - 0.2f, 0.f, 1.f));
	}
}
