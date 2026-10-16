#pragma once

#include "CoreMinimal.h"

/**
 * The mesh of one lightning strike, built from its seed: a jagged channel from the cloud down to
 * the strike point (the origin), forks off it and off those, a glow where it leaves the cloud and
 * one where it lands. Lines and glows face the camera. M_VoxelLightning reads each vertex's look:
 * red its brightness, green when the leader reaches it (0 at the cloud, 1 at the ground), blue 255
 * on forks (later strokes leave them dim), alpha 255 where it has a white-hot core. UV0 is where
 * the vertex sits from the middle of its line or glow, in half widths.
 */
struct FVoxelLightningShape
{
	/** Width is the white-hot core at the strike, in centimeters; lines are Spread times wider to hold their glow. */
	FVoxelLightningShape(FRandomStream& Random, const FVector& InCamera, float Width, float InSpread);

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2D> Offsets;
	TArray<FColor> Looks;

private:
	struct FPoint
	{
		FVector Position;
		float Width;
		float Brightness;
		/** When the leader gets here, as a share of its trip down the main channel. */
		float Reach;
	};

	void AddForks(FRandomStream& Random, const TArray<FPoint>& Parent, int32 Depth);
	TArray<FPoint> ForkOff(FRandomStream& Random, const TArray<FPoint>& Parent, int32 Depth) const;
	void AddLine(const TArray<FPoint>& Line, bool bFork);
	void AddGlow(const FVector& Center, float Radius, float Brightness, float Reach, bool bCore);

	FVector Camera;
	float Spread;
	/** The main channel's length along its path, in centimeters. */
	float MainLength = 1.f;
};
