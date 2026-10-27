#pragma once

#include "CoreMinimal.h"
#include "Workshop/VoxelBlockSlots.h"

class UVoxelItemsSubsystem;

/** A chest's slots (a block that opens storage), in rows of 9; a click on the player's stack sends it in. */
class FVoxelChestSlots : public IVoxelBlockSlots
{
public:
	FVoxelChestSlots(TWeakObjectPtr<UVoxelItemsSubsystem> InItems, uint64 InEntity);

	virtual TSharedRef<SWidget> Build(const TSharedRef<FVoxelItemKeys>& Keys) override;
	virtual TOptional<uint64> Into(const FItemStackType& Stack) const override { return Storage; }

private:
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	/** The chest's block_entity ID, and its slots, found when the screen is built. */
	uint64 Entity = 0;
	TOptional<uint64> Storage;
};
