#pragma once

#include "CoreMinimal.h"
#include "Framework/SlateDelegates.h"
#include "Widgets/SCompoundWidget.h"

/** A setting on a scale: a bar with a handle to drag, and the value written beside it as the player reads it. */
class VOXELTECH_API SVoxelSlider : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelSlider)
		: _MinValue(0.f)
		, _MaxValue(1.f)
		, _StepSize(0.01f)
	{}
		SLATE_ATTRIBUTE(float, Value)
		SLATE_ARGUMENT(float, MinValue)
		SLATE_ARGUMENT(float, MaxValue)
		SLATE_ARGUMENT(float, StepSize)
		/** Such as "90°" or "100%". */
		SLATE_ATTRIBUTE(FText, ValueText)
		SLATE_EVENT(FOnFloatValueChanged, OnValueChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
