#include "Weather/VoxelWeatherCore.h"

#include "Bridge/VoxelBridgeConversions.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Terrain/VoxelTerrainCore.h"

static_assert(FVoxelWeatherSample::MostPrecipitation == VT_WEATHER_MOST_PRECIPITATION, "the precipitation limit must match crates/bridge");

namespace
{
	/** Room for every effect starting in one frame's window. */
	constexpr size_t MostEventsPerCall = 64;

	FLinearColor Linear(const float (&Srgb)[3])
	{
		return FLinearColor::FromSRGBColor(FColor(
			FMath::RoundToInt(Srgb[0] * 255.f), FMath::RoundToInt(Srgb[1] * 255.f), FMath::RoundToInt(Srgb[2] * 255.f)));
	}

	VtWeatherPlace ToRaw(const FVoxelWeatherPlace& Place)
	{
		return VtWeatherPlace{static_cast<uint32_t>(Place.Biome), Place.Temperature, Place.Humidity, Place.Elevation, Place.Wind, Place.Precipitation};
	}

	VtWeatherOverrides ToRaw(const FVoxelWeatherOverrides& Overrides)
	{
		return VtWeatherOverrides{Overrides.Forced, Overrides.ForcedUntil, Overrides.Wind, Overrides.Precipitation};
	}
}

void FVoxelWeatherSample::BlendToward(const FVoxelWeatherSample& Target, float Alpha)
{
	const auto Blend = [Alpha](float& Value, float Goal) { Value = FMath::Lerp(Value, Goal, Alpha); };
	Blend(Clouds, Target.Clouds);
	Blend(Darkness, Target.Darkness);
	Blend(Fog, Target.Fog);
	FogColor = FMath::Lerp(FogColor, Target.FogColor, Alpha);
	Wind = FMath::Lerp(Wind, Target.Wind, Alpha);
	Blend(Gusts, Target.Gusts);
	for (int32 Index = 0; Index < MostPrecipitation; ++Index) { Blend(Precipitation[Index], Target.Precipitation[Index]); }
	Blend(Wetness, Target.Wetness);
	Blend(PrecipitationValue, Target.PrecipitationValue);
	Weather = Target.Weather;
}

TSharedPtr<FVoxelWeatherCore, ESPMode::ThreadSafe> FVoxelWeatherCore::Create(const TArray<FDefinitionFileType>& Files,
	const TArray<FBlockPaletteType>& Palette, const FString& WorldType, uint64 Seed, FString& Error)
{
	FVoxelBridgeStrings Strings;
	TArray<VtDefinitionFile> RawFiles;
	TArray<VtPaletteEntry> RawPalette;
	for (const auto& File : Files) { RawFiles.Add({Strings.Add(File.Path), Strings.Add(File.Text)}); }
	for (const auto& Entry : Palette) { RawPalette.Add({Entry.Number, Strings.Add(Entry.Variant)}); }
	char* RawError = nullptr;
	VtWeather* Weather = vt_weather_new(RawFiles.GetData(), RawFiles.Num(), RawPalette.GetData(), RawPalette.Num(), Strings.Add(WorldType), Seed, &RawError);
	if (!Weather)
	{
		if (RawError)
		{
			Error = UTF8_TO_TCHAR(RawError);
			vt_free_error(RawError);
		}
		return nullptr;
	}
	return MakeShareable(new FVoxelWeatherCore(Weather));
}

FVoxelWeatherCore::FVoxelWeatherCore(VtWeather* InWeather)
	: Weather(InWeather)
{
	const VtWeatherInfo Info = vt_weather_info(Weather);
	SeaHeight = Info.sea_level * FVoxelTerrainCore::BlockSize;
	for (uint32 Index = 0; Index < Info.type_count; ++Index)
	{
		const VtWeatherTypeInfo Type = vt_weather_type(Weather, Index);
		Types.Add(ToFString(Type.id));
		Names.Add(ToFString(Type.name));
	}
	for (uint32 Index = 0; Index < Info.precipitation_count; ++Index)
	{
		const VtPrecipitationInfo Raw = vt_weather_precipitation(Weather, Index);
		FVoxelPrecipitationLook& Look = Looks.AddDefaulted_GetRef();
		Look.Id = ToFString(Raw.id);
		Look.Name = ToFString(Raw.name);
		Look.Color = Linear(Raw.color);
		Look.Opacity = Raw.opacity;
		Look.Width = Raw.width * FVoxelTerrainCore::BlockSize;
		Look.Length = Raw.length * FVoxelTerrainCore::BlockSize;
		Look.FallSpeed = Raw.fall_speed * FVoxelTerrainCore::BlockSize;
		Look.Flutter = Raw.flutter * FVoxelTerrainCore::BlockSize;
		Look.WindFollow = Raw.wind_follow;
		Look.Density = Raw.density / 1000.f;
		Look.bWets = Raw.wets;
	}
	for (uint32 Index = 0; Index < Info.effect_count; ++Index)
	{
		const VtEffectInfo Raw = vt_weather_effect(Weather, Index);
		FVoxelWeatherEffectInfo& Effect = EffectInfos.AddDefaulted_GetRef();
		Effect.Id = ToFString(Raw.id);
		Effect.Name = ToFString(Raw.name);
		Effect.Kind = FName(ToFString(Raw.kind));
		Effect.Reach = Raw.reach * FVoxelTerrainCore::BlockSize;
		TSharedPtr<FJsonObject> Settings;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ToFString(Raw.settings)), Settings) && Settings.IsValid())
		{
			Effect.Settings = Settings.ToSharedRef();
		}
	}
}

FVoxelWeatherCore::~FVoxelWeatherCore()
{
	vt_weather_free(Weather);
}

FVoxelWeatherPlace FVoxelWeatherCore::Place(double X, double Z) const
{
	const VtWeatherPlace Raw = vt_weather_place(Weather, X, Z);
	return FVoxelWeatherPlace{static_cast<int32>(Raw.biome), Raw.temperature, Raw.humidity, Raw.elevation, Raw.wind, Raw.precipitation};
}

FVoxelWeatherSample FVoxelWeatherCore::Sample(const FVoxelWeatherPlace& Place, double X, double Z, double Time, const FVoxelWeatherOverrides& Overrides) const
{
	const VtWeatherPlace RawPlace = ToRaw(Place);
	const VtWeatherOverrides RawOverrides = ToRaw(Overrides);
	const VtWeatherSample Raw = vt_weather_sample(Weather, &RawPlace, X, Z, Time, &RawOverrides);
	FVoxelWeatherSample Sample;
	Sample.Weather = static_cast<int32>(Raw.weather);
	Sample.Clouds = Raw.clouds;
	Sample.Darkness = Raw.darkness;
	Sample.Fog = Raw.fog;
	Sample.FogColor = Linear(Raw.fog_color);
	Sample.Wind = FVector2f(Raw.wind_x, Raw.wind_z);
	Sample.Gusts = Raw.gusts;
	for (int32 Index = 0; Index < FVoxelWeatherSample::MostPrecipitation; ++Index) { Sample.Precipitation[Index] = Raw.precipitation[Index]; }
	Sample.Wetness = Raw.wetness;
	Sample.PrecipitationValue = Raw.precipitation_value;
	return Sample;
}

TArray<FVoxelWeatherEvent> FVoxelWeatherCore::Events(double X, double Z, double From, double To, const FVoxelWeatherOverrides& Overrides) const
{
	const VtWeatherOverrides RawOverrides = ToRaw(Overrides);
	VtWeatherEvent Raw[MostEventsPerCall];
	const size_t Count = vt_weather_events(Weather, X, Z, From, To, &RawOverrides, Raw, MostEventsPerCall);
	TArray<FVoxelWeatherEvent> Events;
	for (size_t Index = 0; Index < Count; ++Index)
	{
		const double Block[3] = {Raw[Index].x, Raw[Index].ground, Raw[Index].z};
		Events.Add(FVoxelWeatherEvent{static_cast<int32>(Raw[Index].effect), ToUnreal(Block, FVoxelTerrainCore::BlockSize),
			Raw[Index].time, Raw[Index].seed, Raw[Index].strength});
	}
	return Events;
}
