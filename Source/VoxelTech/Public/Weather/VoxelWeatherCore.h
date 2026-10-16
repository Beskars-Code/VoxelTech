#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"

struct VtWeather;

/** The lasting character of a place (see crates/weather `Place`). Blocks, km/h and 0 to 100. */
struct FVoxelWeatherPlace
{
	int32 Biome = 0;
	float Temperature = 0.f;
	float Humidity = 0.f;
	float Elevation = 0.f;
	float Wind = 0.f;
	float Precipitation = 0.f;
};

/** The server's weather rows, as the weather library reads them. */
struct FVoxelWeatherOverrides
{
	/** Weather type index, or INDEX_NONE for natural weather. */
	int32 Forced = INDEX_NONE;
	/** UTC seconds when forced weather ends. */
	double ForcedUntil = 0.0;
	float Wind = 0.f;
	float Precipitation = 0.f;
};

/** The weather at one place and time. */
struct FVoxelWeatherSample
{
	static constexpr int32 MostPrecipitation = 8;

	int32 Weather = 0;
	float Clouds = 0.f;
	float Darkness = 0.f;
	float Fog = 0.f;
	/** Linear color. */
	FLinearColor FogColor = FLinearColor::White;
	/** km/h toward Unreal +X (east) and +Y (south). */
	FVector2f Wind = FVector2f::ZeroVector;
	float Gusts = 0.f;
	TStaticArray<float, MostPrecipitation> Precipitation{InPlace, 0.f};
	float Wetness = 0.f;
	float PrecipitationValue = 0.f;

	/** Moves every value a share `Alpha` (0 to 1) of the way toward `Target`; the weather type, which cannot be blended, takes Target's at once. */
	void BlendToward(const FVoxelWeatherSample& Target, float Alpha);
};

/** How one precipitation kind looks. Lengths in centimeters, speeds in centimeters per second. */
struct FVoxelPrecipitationLook
{
	FString Id;
	FString Name;
	FLinearColor Color = FLinearColor::White;
	float Opacity = 0.f;
	float Width = 0.f;
	float Length = 0.f;
	float FallSpeed = 0.f;
	float Flutter = 0.f;
	float WindFollow = 0.f;
	/** Particles per cubic meter at full strength. */
	float Density = 0.f;
	bool bWets = false;
};

/** One of the world's weather effects. Its kind picks the handler UVoxelWeatherSubsystem plays it with, which reads its own settings. */
struct FVoxelWeatherEffectInfo
{
	FString Id;
	FString Name;
	/** As written in definitions/weather_effects: `lightning`, `roll`. */
	FName Kind;
	/** Centimeters. */
	float Reach = 0.f;
	/** The kind's settings, such as {"color": "#dfe6ff"} for lightning. */
	TSharedRef<FJsonObject> Settings = MakeShared<FJsonObject>();
};

/** One effect starting somewhere. */
struct FVoxelWeatherEvent
{
	int32 Effect = 0;
	/** Unreal centimeters; Z is the ground (or sea surface) under it. */
	FVector Location = FVector::ZeroVector;
	/** UTC seconds it starts. */
	double Time = 0.0;
	uint64 Seed = 0;
	float Strength = 0.f;
};

/**
 * One world's weather from the Rust library (crates/weather through crates/bridge): a pure
 * function of the world's seed, place, UTC time and the server's weather rows. Immutable,
 * so workers may place and sample at the same time. Positions here are in blocks (x east, z south).
 */
class VOXELTECH_API FVoxelWeatherCore
{
public:
	/** Null with an empty Error when the world type has no weather; null with Error set when it failed. */
	static TSharedPtr<FVoxelWeatherCore, ESPMode::ThreadSafe> Create(const TArray<FDefinitionFileType>& Files,
		const TArray<FBlockPaletteType>& Palette, const FString& WorldType, uint64 Seed, FString& Error);
	~FVoxelWeatherCore();

	FVoxelWeatherPlace Place(double X, double Z) const;
	FVoxelWeatherSample Sample(const FVoxelWeatherPlace& Place, double X, double Z, double Time, const FVoxelWeatherOverrides& Overrides) const;
	/** Effects starting at UTC times in [From, To) within reach of (X, Z). */
	TArray<FVoxelWeatherEvent> Events(double X, double Z, double From, double To, const FVoxelWeatherOverrides& Overrides) const;

	const TArray<FString>& TypeIds() const { return Types; }
	const TArray<FString>& TypeNames() const { return Names; }
	const TArray<FVoxelPrecipitationLook>& Precipitations() const { return Looks; }
	const TArray<FVoxelWeatherEffectInfo>& Effects() const { return EffectInfos; }
	/** The sea's surface, in Unreal centimeters. */
	double SeaLevel() const { return SeaHeight; }

	/** km/h in centimeters per second. */
	static constexpr float KmhToCms = 100000.f / 3600.f;

private:
	explicit FVoxelWeatherCore(VtWeather* InWeather);
	VtWeather* Weather;
	double SeaHeight = 0.0;
	TArray<FString> Types;
	TArray<FString> Names;
	TArray<FVoxelPrecipitationLook> Looks;
	TArray<FVoxelWeatherEffectInfo> EffectInfos;
};
