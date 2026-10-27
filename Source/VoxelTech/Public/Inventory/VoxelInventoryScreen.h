#pragma once

#include "CoreMinimal.h"
#include "UI/VoxelScreen.h"
#include "Workshop/VoxelOpenBlock.h"

class FVoxelItemKeys;
class UVoxelBuildingComponent;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The inventory (Tab), which hides the HUD's hotbar and craft strip while open. On the left, the player's
 * picture and the Equipment panel; in the center of the screen, the 3x3 crafting grid above the backpack and
 * the belt, with the craft queue beside them; down the right edge, JEI's item list with bookmarks and history,
 * which turns into an item's recipes (R) or uses (U). A click on a slot sends its stack where it belongs, a
 * right click splits it, a drag moves it to another slot; the keys on the item pointed at are FVoxelItemKeys'.
 * Closing it sends what is left in the crafting grid back to the backpack.
 * Opened on a workbench (Bench), it is the workbench's screen: the crafting panel says "Workbench", workbench recipes
 * craft and fill the grid, and it closes once the workbench is gone or the player walked away.
 */
class VOXELTECH_API FVoxelInventoryScreen : public FVoxelScreen
{
public:
	FVoxelInventoryScreen(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding, const TOptional<FVoxelOpenBlock>& InBench = {});

	virtual FText GetTitle() const override;
	virtual EHorizontalAlignment GetPlacement() const override { return HAlign_Fill; }
	virtual EVerticalAlignment GetVerticalPlacement() const override { return VAlign_Fill; }
	virtual bool IsFramed() const override { return false; }
	/** Its belt and queue take the place of the HUD's hotbar and craft strip. */
	virtual bool CoversHud() const override { return true; }
	/** Tab, and Minecraft's E. */
	virtual TArray<FKey> GetCloseKeys() const override { return {EKeys::Tab, EKeys::E}; }
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual bool HandleKey(const FKey& Key) override;
	virtual bool ShouldStayOpen() const override;
	virtual void OnOpened(APlayerController& Player) override;
	virtual void OnClosed(APlayerController& Player) override;

	/** Shows the item's recipes in the right panel as R does, without adding the item to the history (for playtests). */
	void ShowRecipes(const FString& Item);

private:
	/** Top to bottom: the world strip over the player's picture (drag to turn), the stat bars, the equipment panel. */
	TSharedRef<SWidget> BuildLeft();
	/** What the player wears, wrapping at the panel's width, with room kept for EquipmentRows rows. */
	TSharedRef<SWidget> BuildEquipment();
	/** The crafting panel above the panel of the backpack and the belt. */
	TSharedRef<SWidget> BuildMiddle();
	/** The queued crafts in a column, starting level with the top of the middle. */
	TSharedRef<SWidget> BuildQueue(const TSharedRef<SWidget>& Middle);
	/** The pointer came over an equipment slot. */
	void PointAtWorn(uint32 Slot);

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
	/** The workbench it was opened on; unset for the player's own inventory. */
	TOptional<FVoxelOpenBlock> Bench;
	TSharedRef<FVoxelItemKeys> Keys;
};
