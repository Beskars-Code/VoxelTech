#pragma once

#include "CoreMinimal.h"
#include "UI/VoxelScreen.h"
#include "Workshop/VoxelBlockSlots.h"
#include "Workshop/VoxelOpenBlock.h"

class UVoxelBuildingComponent;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The screen of a placed block with slots (a chest, a furnace), laid out like the inventory's middle: in the middle of
 * the window one panel titled with the block's name, the block's own slots (IVoxelBlockSlots) over the player's
 * backpack and belt; down the right edge the item browser (JEI's panel), so R, U, A and 1 to 9 work on any stack or
 * item pointed at (FVoxelItemKeys). A click on the player's stack sends it into the block (quick_move_into), Shift or
 * not; a click on the block's sends it back; a drag moves it to the slot it is dropped on. It hides the HUD's corners
 * and hotbar like the inventory, and closes once the block is gone or the player walked away.
 */
class FVoxelBlockScreen : public FVoxelScreen
{
public:
	FVoxelBlockScreen(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding, const FVoxelOpenBlock& InBlock, const FText& InTitle,
		TUniquePtr<IVoxelBlockSlots> InSlots);

	virtual FText GetTitle() const override { return Title; }
	virtual EHorizontalAlignment GetPlacement() const override { return HAlign_Fill; }
	virtual EVerticalAlignment GetVerticalPlacement() const override { return VAlign_Fill; }
	/** It draws its own panel in the middle, beside the item browser. */
	virtual bool IsFramed() const override { return false; }
	/** Its belt and item browser take the place of the HUD's hotbar and corners. */
	virtual bool CoversHud() const override { return true; }
	/** Tab and E close it, as they close the inventory. */
	virtual TArray<FKey> GetCloseKeys() const override { return {EKeys::Tab, EKeys::E}; }
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual bool HandleKey(const FKey& Key) override;
	virtual bool ShouldStayOpen() const override;
	virtual void OnOpened(APlayerController& Player) override;
	virtual void OnClosed(APlayerController& Player) override;

private:
	/** The red refusal line, the block's slots, then the backpack and belt. */
	TSharedRef<SWidget> BuildPanel();
	/** A click on one of the player's stacks: into the block, where its slots say. */
	void SendIn(uint64 Container, uint32 Slot) const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
	FVoxelOpenBlock Block;
	FText Title;
	TUniquePtr<IVoxelBlockSlots> Slots;
	TSharedRef<FVoxelItemKeys> Keys;
};
