#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** A raised panel with a title above its content: the frame of every screen and of groups inside one. */
class VOXELTECH_API SVoxelPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelPanel) {}
		SLATE_ATTRIBUTE(FText, Title)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
