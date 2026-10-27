#include "UI/Dither/VoxelBarMotion.h"

FVoxelBarMotion FVoxelBarMotion::At(float To, float From, float Seconds)
{
	const float Eased = 1.f - FMath::Pow(1.f - FMath::Min(1.f, Seconds / 0.35f), 3.f);
	FVoxelBarMotion Motion;
	Motion.Fill = From + (To - From) * Eased;
	Motion.Soft = 1.f + 12.f * (1.f - Eased) * FMath::Min(1.f, FMath::Abs(To - From) * 4.f);
	Motion.Chip = Motion.Fill;
	if (To < From)
	{
		const float Gone = FMath::Clamp((Seconds - 0.3f) / 0.45f, 0.f, 1.f);
		Motion.Chip = From + (To - From) * Gone;
		Motion.ChipLevel = 0.85f * (1.f - Gone);
	}
	return Motion;
}
