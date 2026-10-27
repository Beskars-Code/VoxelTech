#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelBuildingComponent;
class UVoxelItemsSubsystem;

DECLARE_DELEGATE_TwoParams(FOnVoxelCarriedSlot, uint64 /* Container */, uint32 /* Slot */);

/**
 * What the player carries: the backpack, with the belt a little apart under it, each belt slot numbered by its key
 * and the one in hand framed in white. The inventory shows it in its middle, a chest's and a machine's screen under
 * their own slots.
 */
class VOXELTECH_API SVoxelCarried : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelCarried) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		/** Its selected slot is the belt slot framed in white. */
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelBuildingComponent>, Building)
		/** The pointer came over a slot of the backpack or the belt. */
		SLATE_EVENT(FOnVoxelCarriedSlot, OnSlotHovered)
		SLATE_EVENT(FSimpleDelegate, OnSlotUnhovered)
		/** A click on a stack, in place of the server's quick move: a chest's screen sends it into the chest. */
		SLATE_EVENT(FOnVoxelCarriedSlot, OnSlotClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	/** One container's slots in rows of the theme's carry columns. */
	TSharedRef<SWidget> MakeGrid(const FArguments& InArgs, const TOptional<uint64>& Container, bool bBelt) const;
};
