#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/**
 * The game's button, drawn as a dithered key (UI/Dither/): the menus' buttons, the settings' tabs, the item list's
 * tabs, page arrows and a recipe's buttons. It looks different at rest, under the pointer, held down, selected,
 * disabled and, for a button that throws something away, armed (Danger). A button that cannot act now (a workbench
 * recipe away from a workbench) looks disabled and does nothing.
 */
class VOXELTECH_API SVoxelTab : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelTab) : _Selected(false), _Danger(false), _Usable(true) {}
		SLATE_ATTRIBUTE(FText, Label)
		SLATE_ATTRIBUTE(bool, Selected)
		/** Armed to throw something away: the button turns red. */
		SLATE_ATTRIBUTE(bool, Danger)
		/** Whether a click does something now; true by default. */
		SLATE_ATTRIBUTE(bool, Usable)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	/** Slate sends the second click of a quick double click here instead: it is a click like the first. */
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

private:
	FSimpleDelegate OnClicked;
	TAttribute<bool> Usable;
	/** Whether the left button went down on the button and has not come up yet. */
	bool bHeld = false;
};
