#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/**
 * A thin bar filling as something gets done, such as a craft, in the theme's progress color by default: from the
 * left over a dark track, or standing (Orient_Vertical) from the bottom, such as a machine's fuel in its well.
 */
class VOXELTECH_API SVoxelProgressBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelProgressBar) : _Done(0.f), _Orientation(Orient_Horizontal) {}
		/** How far it is, from 0 to 1. */
		SLATE_ATTRIBUTE(float, Done)
		/** The fill's color, such as a stat's or a tool's wear; the theme's progress color by default. */
		SLATE_ATTRIBUTE(FLinearColor, Color)
		/** Its thickness in GUI pixels; the theme's progress bar thickness by default. */
		SLATE_ARGUMENT(TOptional<float>, Thickness)
		SLATE_ARGUMENT(EOrientation, Orientation)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
