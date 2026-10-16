#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** A raised panel around its content: the frame of every screen and of groups inside one. */
class VOXELTECH_API SVoxelPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelPanel) {}
		/** Above the content; a panel given none has no title row. */
		SLATE_ATTRIBUTE(FText, Title)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
