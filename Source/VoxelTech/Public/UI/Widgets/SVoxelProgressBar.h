#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** A thin bar filling from the left as something gets done, such as a craft, in the theme's progress color by default, over a dark track. */
class VOXELTECH_API SVoxelProgressBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelProgressBar) : _Done(0.f) {}
		/** How far it is, from 0 to 1. */
		SLATE_ATTRIBUTE(float, Done)
		/** The fill's color, such as a stat's; the theme's progress color by default. */
		SLATE_ARGUMENT(TOptional<FLinearColor>, Color)
		/** Its thickness in GUI pixels; the theme's progress bar thickness by default. */
		SLATE_ARGUMENT(TOptional<float>, Thickness)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
