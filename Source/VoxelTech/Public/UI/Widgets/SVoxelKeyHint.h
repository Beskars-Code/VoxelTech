#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** A key and what it does, such as "R Recipes": the key's name on a light cap, then the action, in small text. */
class VOXELTECH_API SVoxelKeyHint : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelKeyHint) {}
		SLATE_ARGUMENT(FText, Key)
		SLATE_ATTRIBUTE(FText, Action)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
