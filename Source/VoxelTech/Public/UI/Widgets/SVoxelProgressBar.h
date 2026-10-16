#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** A thin bar filling from the left as something gets done, such as a craft, in the theme's progress color. */
class VOXELTECH_API SVoxelProgressBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelProgressBar) : _Done(0.f) {}
		/** How far it is, from 0 to 1. */
		SLATE_ATTRIBUTE(float, Done)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
