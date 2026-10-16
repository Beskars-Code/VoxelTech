#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "Sky/VoxelSkyActor.h"
#include "VoxelSkySubsystem.generated.h"

class FVoxelSkyCore;

/**
 * Day and night. Builds the world's sky (crates/sky) from the server's definitions, reads the
 * server's clock offset (`world_clock`, moved forward by operators with /time), and every
 * frame shows the sky for this moment (AVoxelSkyActor): the sun and moons where the clock puts
 * them, light and exposure for the time and the weather. The weather tells it how dark storms
 * make the sky; rain, snow and far terrain read how bright the day is. Never decides game
 * state: every machine computes the same sky from the same row.
 */
UCLASS()
class VOXELTECH_API UVoxelSkySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** What the weather does to the sky; the weather sets it every frame. */
	void SetWeather(const FVoxelSkyWeather& InWeather) { Weather = InWeather; }

	/** How brightly the open sky lights things, from 1 by day down to a little at night (more under a full moon). */
	float GetDaylight() const { return Actor ? Actor->GetDaylight() : 1.f; }
	/** That light in color: the sun's through the air (nearly white high up, red as it sets) plus the night's (white). */
	FLinearColor GetDaylightColor() const { return Actor ? Actor->GetDaylightColor() : FLinearColor::White; }
	/** The world's time of day as "hh:mm" (24 hours, as the sky shows it, so a local test hold counts), or empty before the sky starts. */
	FString GetClockText() const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	void FinishStart(TSharedPtr<FVoxelSkyCore, ESPMode::ThreadSafe> Built, const FString& Error);
	void ListenToRows(UDbConnection& Db);
	void ReadClock();
	bool CameraLocation(FVector& Out) const;
	/** The sky at this moment by the world's clock, or at the hour voxel.Sky.Hour holds. Needs Core. */
	FVoxelSkyNow NowHere() const;

	UFUNCTION()
	void HandleClockInsert(const FEventContext& Context, const FWorldClockType& NewRow);
	UFUNCTION()
	void HandleClockUpdate(const FEventContext& Context, const FWorldClockType& OldRow, const FWorldClockType& NewRow);
	UFUNCTION()
	void HandleClockDelete(const FEventContext& Context, const FWorldClockType& DeletedRow);

	TSharedPtr<FVoxelSkyCore, ESPMode::ThreadSafe> Core;
	uint32 WorldId = 0;
	bool bStarting = false;
	/** Set once the world goes away, so a build finishing late does nothing. */
	bool bEnded = false;
	/** Seconds operators moved this world's clock forward. */
	double ClockOffset = 0.0;
	FVoxelSkyWeather Weather;
	FDelegateHandle TablesHandle;

	UPROPERTY()
	TObjectPtr<AVoxelSkyActor> Actor;
};
