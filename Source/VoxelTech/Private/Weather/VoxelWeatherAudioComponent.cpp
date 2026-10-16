#include "Weather/VoxelWeatherAudioComponent.h"

namespace
{
	constexpr int32 Rate = 32000;
	/** Seconds a rumble lasts: short and sharp close by, long and deep far away. */
	constexpr float NearRumble = 2.5f;
	constexpr float FarRumble = 7.f;
	/** The farthest thunder heard, in centimeters. */
	constexpr float FarthestThunder = 400000.f;
	/** How fast levels follow the weather (share per sample). */
	constexpr float Follow = 0.00005f;

	float Soft(float Value) { return Value / (1.f + FMath::Abs(Value)); }
}

UVoxelWeatherSound::UVoxelWeatherSound(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetSampleRate(Rate);
	NumChannels = 1;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = true;
	SoundGroup = SOUNDGROUP_Default;
}

void UVoxelWeatherSound::SetWeather(float InRain, float InWind, float InGusts)
{
	TargetRain = FMath::Clamp(InRain, 0.f, 1.f);
	TargetWind = FMath::Max(InWind, 0.f);
	TargetGusts = FMath::Clamp(InGusts, 0.f, 1.f);
}

void UVoxelWeatherSound::AddThunder(float Delay, float Strength, float Distance)
{
	FRumble Rumble;
	Rumble.StartIn = FMath::RoundToInt(FMath::Max(Delay, 0.f) * Rate);
	Rumble.Strength = FMath::Clamp(Strength, 0.f, 1.f);
	Rumble.Far = FMath::Clamp(Distance / FarthestThunder, 0.f, 1.f);
	FScopeLock Locked(&RumbleLock);
	PendingRumbles.Add(Rumble);
}

float UVoxelWeatherSound::NextNoise()
{
	NoiseState ^= NoiseState << 13;
	NoiseState ^= NoiseState >> 17;
	NoiseState ^= NoiseState << 5;
	return static_cast<float>(NoiseState) / 2147483648.f - 1.f;
}

int32 UVoxelWeatherSound::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	{
		FScopeLock Locked(&RumbleLock);
		Rumbles.Append(MoveTemp(PendingRumbles));
		PendingRumbles.Reset();
	}
	OutAudio.SetNumUninitialized(NumSamples * sizeof(int16));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	const float RainGoal = TargetRain, WindGoal = FMath::Clamp(TargetWind.load() / 90.f, 0.f, 1.5f), Gusts = TargetGusts;
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		Rain += (RainGoal - Rain) * Follow;
		Wind += (WindGoal - Wind) * Follow;
		const float Noise = NextNoise();
		// Rain: bright hiss (noise minus its slow part).
		RainLow += (Noise - RainLow) * 0.25f;
		const float Hiss = (Noise - RainLow) * 0.55f * Rain;
		// Wind: a low, band-limited roar that rises and falls with gusts.
		WindLow += (Noise - WindLow) * 0.02f;
		WindBand += (WindLow - WindBand) * 0.004f;
		GustPhase += (0.11f + 0.25f * Gusts) / Rate;
		const float Gust = 0.65f + 0.35f * FMath::Sin(GustPhase * UE_TWO_PI) * (0.4f + Gusts);
		const float Roar = (WindLow - WindBand) * 7.f * Wind * Gust;
		// Thunder: deep noise under an envelope per rumble.
		ThunderLow += (Noise - ThunderLow) * 0.01f;
		ThunderLower += (ThunderLow - ThunderLower) * 0.05f;
		float Boom = 0.f;
		for (FRumble& Rumble : Rumbles)
		{
			if (Rumble.StartIn > 0) { --Rumble.StartIn; continue; }
			const float Seconds = static_cast<float>(Rumble.Age++) / Rate;
			const float Length = FMath::Lerp(NearRumble, FarRumble, Rumble.Far);
			const float Envelope = FMath::Min(Seconds / 0.04f, 1.f) * FMath::Exp(-3.f * Seconds / Length);
			const float Crack = Seconds < 0.25f ? Noise * (1.f - Rumble.Far) * (1.f - Seconds * 4.f) : 0.f;
			Boom += Rumble.Strength * Envelope * (ThunderLower * 9.f * (1.f - 0.5f * Rumble.Far) + 0.6f * Crack);
		}
		Out[Index] = static_cast<int16>(Soft(Hiss + Roar + Boom) * 26000.f);
	}
	Rumbles.RemoveAll([](const FRumble& Rumble) { return Rumble.StartIn <= 0 && Rumble.Age > Rate * FarRumble * 2; });
	return NumSamples;
}

UVoxelWeatherAudioComponent::UVoxelWeatherAudioComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bAutoActivate = false;
	bAllowSpatialization = false;
	bIsUISound = false;
}

void UVoxelWeatherAudioComponent::Begin()
{
	Weather = NewObject<UVoxelWeatherSound>(this);
	SetSound(Weather);
	Play();
}

void UVoxelWeatherAudioComponent::SetWeather(float Rain, float Wind, float Gusts)
{
	if (Weather) { Weather->SetWeather(Rain, Wind, Gusts); }
}

void UVoxelWeatherAudioComponent::Thunder(float Delay, float Strength, float Distance)
{
	if (Weather) { Weather->AddThunder(Delay, Strength, Distance); }
}
