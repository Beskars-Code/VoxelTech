#pragma once

#include "CoreMinimal.h"
#include "Input/DragAndDrop.h"
#include "Styling/SlateBrush.h"

class SWidget;
class UTexture2D;
class UVoxelItemsSubsystem;

struct FVoxelItemDragSource
{
	uint64 Container;
	uint32 Slot;
};

/**
 * A stack being dragged from one slot to another. It moves nothing itself: the
 * slot it is dropped on asks the server to move the stack, and both slots change
 * when the server's rows do. Its ghost (the item's icon and count) follows the
 * pointer, held where the slot was grabbed, drawn in the game's window.
 */
class VOXELTECH_API FVoxelItemDragOperation : public FGameDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FVoxelItemDragOperation, FGameDragDropOperation)

	/**
	 * Starts dragging a carried stack, or a creative item when Source is empty, with the ghost held where it was grabbed.
	 */
	static TSharedRef<FVoxelItemDragOperation> New(const SWidget& Widget, const TOptional<FVoxelItemDragSource>& InSource, const FString& InItem, UTexture2D* Icon, uint32 Count,
		const FGeometry& Geometry, const FPointerEvent& MouseEvent);

	/** Whether this stack was taken from that slot. */
	bool IsFrom(const TOptional<uint64>& InContainer, uint32 InSlot) const;

	void DropInto(UVoxelItemsSubsystem& Items, uint64 Container, uint32 Slot) const;

	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override { return Decorator; }
	virtual void OnDragged(const FDragDropEvent& DragDropEvent) override;

private:
	/** No source slot means an item taken from the creative list. */
	TOptional<FVoxelItemDragSource> Source;
	FString Item;
	TSharedPtr<SWidget> Decorator;
	FSlateBrush IconBrush;
	/** From the pointer to the ghost's corner, so the ghost stays where it was grabbed. */
	FVector2D Grab = FVector2D::ZeroVector;
};
