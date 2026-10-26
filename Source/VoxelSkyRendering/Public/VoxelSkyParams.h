#pragma once

#include "CoreMinimal.h"

/** A sun or moon as the sky pass draws it: a ball of cubes far away, with a glow around it. Directions in Unreal world
 *  space; light in the scene's units (before exposure), like the voxel lighting's. */
struct FVoxelSkyBody
{
	/** Unit vector toward its center. */
	FVector3f Direction = FVector3f(0.f, 0.f, 1.f);
	/** How wide it looks, in degrees. */
	float Size = 1.f;
	/** The sun: how bright its face shines. A moon: the light falling on it, which its gray face sends back. */
	FLinearColor Light = FLinearColor::Black;
	/** A moon: unit vector toward what lights it, so the sunlit share of the ball is its phase. Zero for the sun, which
	 *  glows by itself. */
	FVector3f TowardLight = FVector3f::ZeroVector;
	/** The glow around it: its brightness next to the ball, as a share of Light, and how far it reaches in ball widths. */
	float Glow = 0.f;
	float GlowReach = 1.f;
	/** Picks its craters and spots, so each body has its own face. */
	uint32 Seed = 0;
};

/** The night sky's stars. */
struct FVoxelSkyStars
{
	/** How bright they shine (0 by day). */
	float Brightness = 0.f;
	/** Turns a world direction into the turning sky's frame: the stars turn with it about its pole. */
	FMatrix44f WorldToSky = FMatrix44f::Identity;
};

/** The aurora's curtains, high above. */
struct FVoxelSkyAurora
{
	/** How bright they glow (0: none). */
	float Brightness = 0.f;
	/** Their color at the bottom of the curtains and at the top. */
	FLinearColor Low = FLinearColor::Black;
	FLinearColor High = FLinearColor::Black;
};

/** The blocky cloud layer: rounded blocks on a grid of cells at one height. Positions in blocks (x east, y up, z south). */
struct FVoxelSkyClouds
{
	/** Height of the layer's bottom, and how thick it is. */
	float Bottom = 380.f;
	float Thickness = 6.f;
	/** Width of one cell of the grid. */
	float CellSize = 12.f;
	/** Share of the cells holding a cloud: 0 a clear sky, 1 a closed deck. */
	float Coverage = 0.f;
	/** How dark the weather makes them: 0 fair, 1 a storm's underside. */
	float Darkness = 0.f;
	/** How far the wind has carried the pattern (blocks along x and z): a function of the world's clock, so every
	 *  player sees the same clouds at the same moment. */
	FVector2d Drift = FVector2d::ZeroVector;
	/** Picks the pattern: the world's seed. */
	uint32 Seed = 0;
	/** The light reaching them from the whole sky, and from the sun or moon (through the air). */
	FLinearColor SkyLight = FLinearColor::Black;
	FLinearColor SunLight = FLinearColor::Black;
	/** Unit vector (Unreal world space) toward the light that SunLight comes from. */
	FVector3f TowardSun = FVector3f(0.f, 0.f, 1.f);
	/** Blocks from the camera where clouds start fading into the sky behind them, and where they are gone. */
	float FadeStart = 1000.f;
	float FadeEnd = 2500.f;
};

/** The haze far land fades into: the sky atmosphere's own light in each direction (the sky above the horizon, its hazy
 *  ground below), so land meets the sky behind it without a band. Distances in blocks from the camera. */
struct FVoxelSkyHaze
{
	/** Where only EndLight of the land's light is left (the far terrain's reach); it builds up from the camera. */
	float End = 0.f;
	/** What is left of the land's light at End; 1 (or End 0) for no haze. */
	float EndLight = 1.f;
};

/** Where a camera stands in the clouds' wind-carried pattern: its cell, and where in it (0 to 1 along x and z). */
struct FVoxelSkyCloudPlace
{
	FIntPoint Cell = FIntPoint::ZeroValue;
	FVector2f InCell = FVector2f::ZeroVector;
};

/** The place of a camera (Unreal world centimeters) in the clouds' pattern, worked out in doubles (the drift grows with
 *  the clock) before it is split into a cell and a share of it. */
VOXELSKYRENDERING_API FVoxelSkyCloudPlace VoxelSkyCloudPlace(const FVoxelSkyClouds& Clouds, const FVector& Camera);

/** Everything the sky pass draws in a frame. */
struct FVoxelSkyParams
{
	TArray<FVoxelSkyBody> Bodies;
	FVoxelSkyStars Stars;
	FVoxelSkyAurora Aurora;
	FVoxelSkyClouds Clouds;
	FVoxelSkyHaze Haze;
	/** Seconds of the world's clock, wrapped to a few hours: what twinkles and drifts follows it, the same for every
	 *  player. */
	float Seconds = 0.f;
};
