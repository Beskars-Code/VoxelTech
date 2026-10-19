#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "Weather/Effects/VoxelWeatherEffect.h"
#include "Weather/VoxelWeatherCore.h"
#include "VoxelWeatherSubsystem.generated.h"

class AVoxelWeatherActor;
class FVoxelWeatherMap;
class UMaterialParameterCollection;

/**
 * The weather the player sees and hears. Builds the world's weather (crates/weather) from
 * the server's definitions and seed (again when the world gets a new seed), reads the server's weather rows (forced weather and
 * offsets, set by operators with /weather, /wind and /precipitation), and every frame:
 * eases the weather at the camera toward its latest sample, drives the clouds, fog,
 * precipitation and sound (AVoxelWeatherActor), tells the sky (UVoxelSkySubsystem) how dark
 * storms make it and when lightning flashes, feeds wind to plants and leaves
 * (MPC_Weather and the weather map), and plays effects such as lightning through the
 * handler registered for their kind. Never decides game state: every machine computes the
 * same weather from the same rows.
 */
UCLASS()
class VOXELTECH_API UVoxelWeatherSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The weather at the camera, eased toward its latest sample; unset until the weather starts. */
	const FVoxelWeatherSample* GetLocal() const { return Local.GetPtrOrNull(); }
	/** The weather type at the camera, such as "voxeltech:clear"; empty until the weather starts. */
	FString GetLocalWeatherType() const;
	/** The name of the weather type at the camera, such as "Clear"; empty until the weather starts. */
	FString GetLocalWeatherName() const;
	/**
	 * The climate's temperature at the camera, from 0 (coldest) to 1 (hottest), colder higher up; the same value weather
	 * conditions use (snow falls below about 0.3). Unset until the weather starts.
	 */
	TOptional<float> GetLocalTemperature() const;
	/** A temperature from 0 to 1 in degrees Celsius, for screens: 0 is -15, 0.3 (where snow starts) is 0, 1 is 35. */
	static float ToCelsius(float Temperature) { return Temperature * 50.f - 15.f; }
	/** The climate's humidity at the camera, from 0 (dry) to 1 (wet); the same value weather conditions use. Unset until the weather starts. */
	TOptional<float> GetLocalHumidity() const;
	/** The biome at the camera (FVoxelWeatherPlace::Biome, named by FVoxelGameplayCore::BiomeName); unset until the weather starts. */
	TOptional<int32> GetLocalBiome() const;
	/** A humidity from 0 to 1 as a percentage, for screens: 0.42 is 42 %. */
	static float ToPercent(float Humidity) { return Humidity * 100.f; }
	/** The lasting character (biome, climate, average wind) of the place at a block column (x east, z south); unset until the weather starts. */
	TOptional<FVoxelWeatherPlace> GetPlace(int32 X, int32 Z) const;

	/** Lights up the sky for this frame, as lightning does; Strength from 0 to 1, and the brightest call in a frame wins. */
	void Flash(float Strength);

	/** Strikes lightning at a place (Unreal centimeters, on the ground) right now, as the weather would. */
	void StrikeLightning(const FVector& Location);

	/** Thunder from a strike at Location, heard once sound has travelled to the camera. */
	void Thunder(const FVector& Location, float Strength);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** Builds the weather for the world's seed on a worker; a later seed makes this build stale, and FinishStart drops it. */
	void Build(const FWorldType& World);
	/** Takes the weather built for Seed: the first one starts everything, a later one (a new seed) replaces the weather and its map. */
	void FinishStart(TSharedPtr<FVoxelWeatherCore, ESPMode::ThreadSafe> Built, const FString& Error, uint64 Seed);
	/** Makes the weather map from Core, and loads the wind values (MPC_Weather) plants and leaves read with it. */
	void MakeMap();
	void ListenToRows();
	/** Rebuilds Overrides from the server's weather rows for this world. */
	void ReadOverrides();
	void ReadForced(UDbConnection& Db);
	void ReadOffsets(UDbConnection& Db);
	void PlayEvent(const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event);
	bool CameraLocation(FVector& Out) const;
	void UpdateLocal(const FVector& Camera, float DeltaTime);
	void UpdateCollection(float DeltaTime);
	void PlayEvents(const FVector& Camera);

	UFUNCTION()
	void HandleWorldUpdate(const FEventContext& Context, const FWorldType& OldRow, const FWorldType& NewRow);
	UFUNCTION()
	void HandleForcedInsert(const FEventContext& Context, const FForcedWeatherType& NewRow);
	UFUNCTION()
	void HandleForcedUpdate(const FEventContext& Context, const FForcedWeatherType& OldRow, const FForcedWeatherType& NewRow);
	UFUNCTION()
	void HandleForcedDelete(const FEventContext& Context, const FForcedWeatherType& DeletedRow);
	UFUNCTION()
	void HandleOffsetInsert(const FEventContext& Context, const FWeatherOffsetType& NewRow);
	UFUNCTION()
	void HandleOffsetUpdate(const FEventContext& Context, const FWeatherOffsetType& OldRow, const FWeatherOffsetType& NewRow);
	UFUNCTION()
	void HandleOffsetDelete(const FEventContext& Context, const FWeatherOffsetType& DeletedRow);

	TSharedPtr<FVoxelWeatherCore, ESPMode::ThreadSafe> Core;
	uint32 WorldId = 0;
	/** The seed the latest build started for. */
	uint64 WorldSeed = 0;
	bool bStarting = false;
	/** Set once the world goes away, so a build finishing late does nothing. */
	bool bEnded = false;
	FVoxelWeatherOverrides Overrides;
	TOptional<FVoxelWeatherSample> Local;
	FVoxelWeatherPlace CameraPlace;
	TOptional<FIntPoint> CameraPlaceBlock;
	/** UTC seconds up to which effects have been played. */
	double PlayedUntil = 0.0;
	/** The plants' slow sway, advanced faster in stronger wind so a change in speed never jumps. */
	float WindPhase = 0.f;
	/** The brightest lightning flash this frame; cleared once the sky shows it. */
	float FlashLevel = 0.f;
	TSharedPtr<FVoxelWeatherMap> Map;
	/** One handler per effect kind (`lightning`, `roll`); a new kind registers here. */
	TMap<FName, TUniquePtr<IVoxelWeatherEffect>> EffectKinds;
	/** Kinds already reported as having no handler. */
	TSet<FName> UnknownKinds;
	FDelegateHandle TablesHandle;

	UPROPERTY()
	TObjectPtr<AVoxelWeatherActor> Actor;

	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> Collection;
};
