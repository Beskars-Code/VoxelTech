#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/**
 * A tab or a button of a screen (the item list's tabs, a recipe's buttons, page arrows): raised, or sunk while selected.
 * A button that cannot act now (a workbench recipe away from a workbench) reads faint and does nothing.
 */
class VOXELTECH_API SVoxelTab : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelTab) : _Usable(true) {}
		SLATE_ATTRIBUTE(FText, Label)
		SLATE_ATTRIBUTE(bool, Selected)
		/** Whether a click does something now; true by default. */
		SLATE_ATTRIBUTE(bool, Usable)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	/** Slate sends the second click of a quick double click here instead: it is a click like the first. */
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

private:
	FSimpleDelegate OnClicked;
	TAttribute<bool> Usable;
};
