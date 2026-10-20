#pragma once

#include "CoreMinimal.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"

struct VtSky;

/** One moon at one moment. */
struct FVoxelMoonNow
{
	/** Unit direction toward it, in Unreal axes. */
	FVector Direction = FVector::UpVector;
	/** Share of its cycle since new moon (0.5 is full). */
	float Age = 0.f;
	/** Share of its face the sun lights. */
	float Lit = 0.f;
	/** How wide it looks, in degrees. */
	float Size = 1.f;

	/** How strongly it lights the land, from 0 to 1: how much of it is lit, fading in as it rises. */
	float Shine() const;
};

/** The sky at one moment. */
struct FVoxelSkyNow
{
	int64 Day = 0;
	/** Share of the day since midnight (0.5 is noon). */
	double Time = 0.5;
	/** Radians the sky has turned about its pole since noon; the stars turn with it. */
	double Turn = 0.0;
	/** Seconds on the world's clock (UTC plus the server's offset): what drifts with time, the same for every player. */
	double Seconds = 0.0;
	/** Unit direction toward the sun, in Unreal axes. */
	FVector Sun = FVector::UpVector;
	TArray<FVoxelMoonNow> Moons;
};

/**
 * One world's day and night from the Rust library (crates/sky through crates/bridge): the
 * time of day and where the sun and moons stand, a pure function of the world's sky section,
 * UTC time and the server's clock offset (`world_clock`). Immutable.
 */
class VOXELTECH_API FVoxelSkyCore
{
public:
	/** Null with an empty Error when the world type has no sky; null with Error set when it failed. */
	static TSharedPtr<FVoxelSkyCore, ESPMode::ThreadSafe> Create(const TArray<FDefinitionFileType>& Files, const FString& WorldType, FString& Error);
	~FVoxelSkyCore();
	UE_NONCOPYABLE(FVoxelSkyCore);

	/** The sky at Utc with the server's clock Offset (both seconds). A HeldTime (share of the day) holds the clock there on the same day, for tests. */
	FVoxelSkyNow At(double Utc, double Offset, TOptional<double> HeldTime) const;

	/** The axis the sky turns about, in Unreal axes. */
	const FVector& Pole() const { return SkyPole; }
	int32 MoonCount() const { return Moons; }

	/** UTC seconds now. Every game counts time from its own UTC clock, which Windows keeps within about a second of the server's. */
	static double UtcNow();

private:
	explicit FVoxelSkyCore(VtSky* InSky);
	VtSky* Sky;
	double DaySeconds = 0.0;
	int32 Moons = 0;
	FVector SkyPole = FVector::UpVector;
};
