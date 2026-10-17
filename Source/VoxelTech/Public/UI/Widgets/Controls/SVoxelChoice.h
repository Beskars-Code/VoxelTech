#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** -1 for a step back, 1 for a step on. */
DECLARE_DELEGATE_OneParam(FOnVoxelChoiceStep, int32);

/** A setting picked among a few values: an arrow back, the value, an arrow on. Whoever owns the values steps them. */
class VOXELTECH_API SVoxelChoice : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelChoice) {}
		SLATE_ATTRIBUTE(FText, Value)
		SLATE_EVENT(FOnVoxelChoiceStep, OnStep)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
