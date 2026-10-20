#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/VoxelIconBrush.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelItemsSubsystem;

DECLARE_DELEGATE_OneParam(FOnVoxelItemPicked, const FString& /* Item */);

/**
 * An item that is not in a container: an entry of the item list, a bookmark, a recipe's ingredient or
 * result, what the crafting grid makes, or a queued craft. Looks like a slot (icon, count, hover, the item's
 * tooltip unless given another with .ToolTip()) and runs OnClicked on a left click. An entry with no item is
 * an empty slot that does nothing.
 */
class VOXELTECH_API SVoxelItemEntry : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelItemEntry) : _Count(0), _Missing(false), _Starred(false), _Big(false), _CanDrag(false) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		/** The item shown, which may change, such as what the crafting grid makes. */
		SLATE_ATTRIBUTE(FString, Item)
		/** Shown in the corner when above 1, such as a recipe's ingredient count. */
		SLATE_ATTRIBUTE(int32, Count)
		/** Tinted red: the player does not carry enough of it. */
		SLATE_ATTRIBUTE(bool, Missing)
		/** Marked with a star: a bookmarked recipe rather than the item itself. */
		SLATE_ARGUMENT(bool, Starred)
		/** A bigger slot with a bigger icon: what the crafting grid or a recipe makes. */
		SLATE_ARGUMENT(bool, Big)
		SLATE_ATTRIBUTE(bool, CanDrag)
		/** The item tag a recipe's slot takes any item of (such as "c:planks"), its items cycling through Item: the tooltip says so. */
		SLATE_ARGUMENT(FString, AnyOf)
		SLATE_EVENT(FOnVoxelItemPicked, OnClicked)
		SLATE_EVENT(FOnVoxelItemPicked, OnHovered)
		SLATE_EVENT(FSimpleDelegate, OnUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	/** Slate sends the second click of a quick double click here instead: it is a click like the first. */
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

private:
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TAttribute<FString> Item;
	TAttribute<bool> CanDrag;
	bool bPressed = false;
	FVoxelIconBrush Icon;
	FOnVoxelItemPicked OnClicked;
	FOnVoxelItemPicked OnHovered;
	FSimpleDelegate OnUnhovered;
};
