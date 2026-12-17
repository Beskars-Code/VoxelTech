#pragma once

#include "CoreMinimal.h"

/** A fluid palette entry's shared family, state and visual contact settings, read from its definition. */
struct FVoxelFluid
{
	uint16 Family = 0;
	uint8 Amount = 0;
	bool bFalling = false;
	bool bContact = false;
	bool bWaterfall = false;
	float Spacing = 0.6f;
	float Interval = 0.22f;
};
