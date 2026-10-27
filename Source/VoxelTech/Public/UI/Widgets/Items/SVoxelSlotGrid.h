#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelItemsSubsystem;

DECLARE_DELEGATE_OneParam(FOnVoxelSlotHovered, uint32 /* Slot */);
DECLARE_DELEGATE_OneParam(FOnVoxelSlotClicked, uint32 /* Slot */);

/** Every slot of a server container, in rows of Columns: a backpack, a chest, a machine's inputs. */
class VOXELTECH_API SVoxelSlotGrid : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelSlotGrid) : _Columns(9), _Numbered(false), _Selected(INDEX_NONE) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_ARGUMENT(TOptional<uint64>, Container)
		SLATE_ARGUMENT(int32, Columns)
		/** Each slot shows its number from 1 in its corner, such as the belt's keys. */
		SLATE_ARGUMENT(bool, Numbered)
		/** The slot framed in white, such as the belt slot in the player's hand; none by default. */
		SLATE_ATTRIBUTE(int32, Selected)
		/** Shown in each slot while it is empty, such as "Fuel". */
		SLATE_ARGUMENT(FText, EmptyLabel)
		SLATE_EVENT(FOnVoxelSlotHovered, OnSlotHovered)
		/** The pointer left that slot. */
		SLATE_EVENT(FOnVoxelSlotHovered, OnSlotUnhovered)
		/** A click on a slot's stack, in place of the server's quick move (SVoxelItemSlot's OnClicked). */
		SLATE_EVENT(FOnVoxelSlotClicked, OnSlotClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
