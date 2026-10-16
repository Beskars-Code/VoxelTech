#pragma once

#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "VoxelWeatherAudioComponent.generated.h"

/**
 * Weather sound made on the fly, no audio files: rain hiss, wind that rises and falls
 * with gusts, and thunder rumbles (sharper and sooner close by, deeper far away).
 */
UCLASS()
class VOXELTECH_API UVoxelWeatherSound : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	UVoxelWeatherSound(const FObjectInitializer& ObjectInitializer);

	/** Rain from 0 to 1, wind in km/h, gusts from 0 to 1. Safe from the game thread. */
	void SetWeather(float Rain, float Wind, float Gusts);
	/** A rumble starting after Delay seconds. */
	void AddThunder(float Delay, float Strength, float Distance);

	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
	struct FRumble
	{
		int32 StartIn = 0;
		int32 Age = 0;
		float Strength = 0.f;
		/** 0 close by to 1 far away. */
		float Far = 0.f;
	};

	float NextNoise();

	std::atomic<float> TargetRain{0.f};
	std::atomic<float> TargetWind{0.f};
	std::atomic<float> TargetGusts{0.f};
	FCriticalSection RumbleLock;
	TArray<FRumble> PendingRumbles;

	// Only the audio thread touches these.
	TArray<FRumble> Rumbles;
	uint32 NoiseState = 0x1234567u;
	float Rain = 0.f;
	float Wind = 0.f;
	float RainLow = 0.f;
	float WindLow = 0.f;
	float WindBand = 0.f;
	float ThunderLow = 0.f;
	float ThunderLower = 0.f;
	float GustPhase = 0.f;
};

/** Plays UVoxelWeatherSound in 2D on the camera. */
UCLASS()
class VOXELTECH_API UVoxelWeatherAudioComponent : public UAudioComponent
{
	GENERATED_BODY()

public:
	UVoxelWeatherAudioComponent(const FObjectInitializer& ObjectInitializer);

	void Begin();
	void SetWeather(float Rain, float Wind, float Gusts);
	void Thunder(float Delay, float Strength, float Distance);

private:
	UPROPERTY()
	TObjectPtr<UVoxelWeatherSound> Weather;
};
