#pragma once

#include "CoreMinimal.h"
#include "Input/DragAndDrop.h"
#include "Styling/SlateBrush.h"

class SWidget;
class UTexture2D;
class UVoxelItemsSubsystem;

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
	 * Starts dragging the stack of Item in Slot of Container. Pointer is where it was grabbed and Corner the slot's
	 * top-left corner, both in screen space; Scale is the slot's size on screen per unit of the ghost's.
	 */
	static TSharedRef<FVoxelItemDragOperation> New(uint64 InContainer, uint32 InSlot, const FString& InItem, UTexture2D* Icon, uint32 Count,
		const FVector2D& Pointer, const FVector2D& Corner, float Scale);

	/** Whether this stack was taken from that slot. */
	bool IsFrom(const TOptional<uint64>& InContainer, uint32 InSlot) const;

	/** Whether the slot it was taken from still holds that item, so the server has not moved it meanwhile. */
	bool IsStillThere(const UVoxelItemsSubsystem& Items) const;

	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override { return Decorator; }
	virtual void OnDragged(const FDragDropEvent& DragDropEvent) override;

	uint64 Container = 0;
	uint32 Slot = 0;
	FString Item;

private:
	TSharedPtr<SWidget> Decorator;
	FSlateBrush IconBrush;
	/** From the pointer to the ghost's corner, so the ghost stays where it was grabbed. */
	FVector2D Grab = FVector2D::ZeroVector;
};
