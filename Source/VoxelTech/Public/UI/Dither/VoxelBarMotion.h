#pragma once

#include "CoreMinimal.h"

/**
 * How a bar moves after its value changed from From to To (0 to 1) Seconds ago. The fill eases there in 0.35 s,
 * its end softening into a dither gradient Soft pixels wide while it moves (one pixel at rest, where the last
 * column holds the exact fraction). A loss leaves a pale chip (from Fill to Chip) that holds 0.3 s, then shrinks
 * and dissolves through the dither levels (ChipLevel) by 0.75 s.
 */
struct VOXELTECH_API FVoxelBarMotion
{
	/** Seconds after a change during which the bar still moves. */
	static constexpr float Duration = 0.75f;

	float Fill = 0.f;
	float Soft = 1.f;
	float Chip = 0.f;
	float ChipLevel = 0.f;

	static FVoxelBarMotion At(float To, float From, float Seconds);
};
