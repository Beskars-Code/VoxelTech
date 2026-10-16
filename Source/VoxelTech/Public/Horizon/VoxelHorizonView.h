#pragma once

#include "CoreMinimal.h"
#include "ConvexVolume.h"

class APlayerController;

/** Camera projection used by distant terrain selection, in meters. */
class FVoxelHorizonView
{
public:
	void Update(const APlayerController& Player, const FVector& Camera);
	double Distance(const FBox& Bounds) const;
	double Pixels(double Step, const FBox& Bounds) const;
	bool Sees(const FBox& Bounds) const;

private:
	FVector Position = FVector::ZeroVector;
	FConvexVolume Frustum;
	double PixelScale = 960;
	bool bProjected = false;
};
