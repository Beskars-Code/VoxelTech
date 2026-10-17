#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** A tab or a button of a screen (the item list's tabs, a recipe's buttons, page arrows): raised, or sunk while selected. */
class VOXELTECH_API SVoxelTab : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelTab) {}
		SLATE_ATTRIBUTE(FText, Label)
		SLATE_ATTRIBUTE(bool, Selected)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	/** Slate sends the second click of a quick double click here instead: it is a click like the first. */
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

private:
	FSimpleDelegate OnClicked;
};
