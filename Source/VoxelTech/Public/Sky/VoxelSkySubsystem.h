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
 * make the sky; rain, snow and far terrain read how bright the day is, and fog and the terrain
 * how far under rock the camera is. Never decides game state: every machine computes the same
 * sky from the same row.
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

	/** The far terrain's planet, for the atmosphere: radius in meters (0 for the level's own) and sea level in centimeters. */
	void SetPlanet(double RadiusMeters, double SeaLevel) { if (Actor) { Actor->SetPlanet(RadiusMeters, SeaLevel); } }

	/** What the weather does to the sky; the weather sets it every frame. */
	void SetWeather(const FVoxelSkyWeather& InWeather) { Weather = InWeather; }

	/** How brightly the open sky lights things, from 1 by day down to a little at night (more under a full moon). */
	float GetDaylight() const { return Actor ? Actor->GetDaylight() : 1.f; }
	/** That light in color: the sun's through the air (nearly white high up, red as it sets) plus the night's (white). */
	FLinearColor GetDaylightColor() const { return Actor ? Actor->GetDaylightColor() : FLinearColor::White; }
	/** The minute of the world's day its clock shows (0 to 1439, as the sky shows it, so a local test hold counts); unset before the sky starts. */
	TOptional<int32> GetClockMinute() const;
	/**
	 * How far the camera is under rock, from 0 under the open sky to 1 deep in a cave, like Minecraft shader packs'
	 * eyeBrightnessSmooth: 0 when the sky reaches the camera's block, else the share of 8 blocks 16 blocks around it, at
	 * its height, the sky does not reach either (so a tree's crown or a roof is not rock), eased with a half-life of 0.5 s.
	 */
	float GetUnderRock() const { return UnderRock; }
	/** Whether the camera is under rock, from when GetUnderRock passes 0.75 until it falls below 0.25, so what switches on it does not flap at a cave's mouth. */
	bool IsUnderRock() const { return bUnderRock; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	void FinishStart(TSharedPtr<FVoxelSkyCore, ESPMode::ThreadSafe> Built, const FString& Error);
	void ListenToRows(UDbConnection& Db);
	void ReadClock();
	bool CameraLocation(FVector& Out) const;
	void MeasureUnderRock(const FVector& Camera, float DeltaTime);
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
	float UnderRock = 0.f;
	bool bUnderRock = false;
	FDelegateHandle TablesHandle;

	UPROPERTY()
	TObjectPtr<AVoxelSkyActor> Actor;
};
