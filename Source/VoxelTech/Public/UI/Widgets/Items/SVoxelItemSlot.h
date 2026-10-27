#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/VoxelIconBrush.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelItemsSubsystem;
struct FItemStackType;

/**
 * One slot of a server container: the stack's icon and count, a worn tool's
 * durability bar, a hover highlight, and the item's tooltip. It always shows what
 * the server holds. A left click asks the server for a quick move (or does the
 * screen's own move), a right click splits the stack, and dragging the stack onto
 * another slot asks the server to move it there.
 */
class VOXELTECH_API SVoxelItemSlot : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelItemSlot) : _Slot(0), _Selected(false) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		/** The container, which may arrive from the server after the slot is built. */
		SLATE_ATTRIBUTE(TOptional<uint64>, Container)
		SLATE_ARGUMENT(uint32, Slot)
		/** Shown in the slot while it is empty, such as "Shirt". */
		SLATE_ARGUMENT(FText, EmptyLabel)
		/** Shown tiny and faint in the top-left corner, such as a belt slot's key. */
		SLATE_ARGUMENT(FText, CornerLabel)
		/** Framed in white and lit from under the item, such as the belt slot in the player's hand. */
		SLATE_ATTRIBUTE(bool, Selected)
		/** The pointer came over the slot, such as for keys to act on its stack. */
		SLATE_EVENT(FSimpleDelegate, OnHovered)
		/** The pointer left the slot. */
		SLATE_EVENT(FSimpleDelegate, OnUnhovered)
		/** A click on its stack, in place of the server's quick move: a chest's screen sends the stack into the chest. */
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	/** Slate sends the second click of a quick double click here instead: it is a click like the first. */
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

private:
	TSharedRef<SWidget> BuildStack();
	const FItemStackType* CurrentStack() const;
	FString CurrentItem() const;
	const FSlateBrush* IconBrush() const;
	FText CountText() const;
	uint32 CurrentWear() const;
	/** How much of a worn tool's durability is left, from 0 to 1; unset while the stack is not a worn tool. */
	TOptional<float> DurabilityLeft() const;
	TSharedRef<SWidget> BuildDurability();
	EVisibility EmptyLabelVisibility() const;
	EVisibility HoverVisibility() const;
	/** The stack in this slot is being dragged away: it shows dimmed until the server moves it. */
	bool IsDragSource() const;
	/** A click: the screen's move when it gave one, else the server's quick move. */
	void Click() const;
	void Split() const;

	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TAttribute<TOptional<uint64>> Container;
	uint32 Slot = 0;
	FSimpleDelegate OnHovered;
	FSimpleDelegate OnUnhovered;
	FSimpleDelegate OnClicked;
	/** The left button went down here and has not become a drag: releasing it is a click. */
	bool bPressed = false;
	/** A dragged stack is over this slot, which highlights as where it would land. */
	bool bDragOver = false;

	mutable FVoxelIconBrush Icon;
};
