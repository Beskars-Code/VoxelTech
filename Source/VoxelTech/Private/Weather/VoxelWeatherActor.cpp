#include "Weather/VoxelWeatherActor.h"

#include "Components/DecalComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Sky/VoxelSkySubsystem.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Maps/VoxelShelterMap.h"
#include "Weather/Components/VoxelFogAndCloudsComponent.h"
#include "Weather/Components/VoxelPrecipitationComponent.h"
#include "Weather/Components/VoxelWeatherAudioComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelWeather, Log, All);

namespace
{
	/** Half the wet-ground decal's width (the weather map's) and its reach up and down, in centimeters. */
	constexpr double WetHalfWidth = 25600.0;
	constexpr double WetReach = 12000.0;
}

AVoxelWeatherActor::AVoxelWeatherActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	FogAndClouds = CreateDefaultSubobject<UVoxelFogAndCloudsComponent>(TEXT("FogAndClouds"));
	Sound = CreateDefaultSubobject<UVoxelWeatherAudioComponent>(TEXT("Sound"));
	Sound->SetupAttachment(RootComponent);
	WetGround = CreateDefaultSubobject<UDecalComponent>(TEXT("WetGround"));
	WetGround->SetupAttachment(RootComponent);
	// A decal projects along its X axis: point it down.
	WetGround->SetRelativeRotation(FRotator(-90.0, 0.0, 0.0));
	WetGround->DecalSize = FVector(WetReach, WetHalfWidth, WetHalfWidth);
	WetGround->SetVisibility(false);
}

void AVoxelWeatherActor::Setup(const FVoxelWeatherCore& Core)
{
	FogAndClouds->Find(*GetWorld(), Core.SeaLevel());
	Sound->Begin();
	ShelterTexture = FVoxelShelterMap::MakeTexture(this);
	Shelter = MakeShared<FVoxelShelterMap>(ShelterTexture);
	WetGround->SetDecalMaterial(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Weather/M_VoxelWetness.M_VoxelWetness")));
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Weather/M_VoxelPrecipitation.M_VoxelPrecipitation"));
	if (!Material)
	{
		UE_LOG(LogVoxelWeather, Error, TEXT("Weather: /Game/Weather/M_VoxelPrecipitation is missing; run Tools/assets/setup_weather_assets.py with the editor closed. Nothing falls."));
		return;
	}
	for (const FVoxelPrecipitationLook& Look : Core.Precipitations())
	{
		UVoxelPrecipitationComponent* Layer = NewObject<UVoxelPrecipitationComponent>(this, *FString::Printf(TEXT("Precipitation%d"), Precipitation.Num()));
		Layer->SetupAttachment(RootComponent);
		Layer->RegisterComponent();
		Layer->Setup(Look, Material);
		Precipitation.Add(Layer);
		Wets.Add(Look.bWets);
	}
}

void AVoxelWeatherActor::Show(const FVoxelWeatherSample& Weather, const FVector& Camera, float Flash, float MostWet)
{
	SetActorLocation(Camera);
	WetGround->SetVisibility(MostWet > 0.01f && WetGround->GetDecalMaterial() != nullptr);
	FogAndClouds->Apply(Weather);
	if (Shelter) { Shelter->Update(*GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>(), Camera); }
	const FVector4f ShelterArea = Shelter ? Shelter->Area(Camera) : FVector4f::Zero();
	// Drops and flakes glow by themselves, so they dim with storms and the night like everything the sky lights.
	const float Daylight = GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->GetDaylight();
	const float Brightness = FMath::Lerp(1.f, 0.3f, Weather.Darkness) * Daylight + 2.f * Flash;
	float Rain = 0.f;
	for (int32 Index = 0; Index < Precipitation.Num(); ++Index)
	{
		Precipitation[Index]->Show(Weather.Precipitation[Index], Weather.Wind, Camera, Brightness, ShelterTexture, ShelterArea);
		if (Wets[Index]) { Rain = FMath::Max(Rain, Weather.Precipitation[Index]); }
	}
	Sound->SetRain(Rain);
}

FVoxelSkyHaze AVoxelWeatherActor::GetHaze() const
{
	return FogAndClouds->GetHaze();
}

void AVoxelWeatherActor::Thunder(float Delay, float Strength, float Distance)
{
	Sound->Thunder(Delay, Strength, Distance);
}
