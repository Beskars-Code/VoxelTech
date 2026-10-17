#pragma once

#include "CoreMinimal.h"
#include "Crafting/SVoxelRecipeView.h"
#include "UI/VoxelScreen.h"

class SVoxelItemBrowser;
class UVoxelBuildingComponent;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The inventory (Tab), which hides the HUD's hotbar and craft strip while open. On the left, the player's
 * picture and the Equipment panel; in the center of the screen, the 3x3 crafting grid above the backpack and
 * the belt, with the craft queue beside them; down the right edge, JEI's item list with bookmarks and history,
 * which turns into an item's recipes (R) or uses (U). A click on a slot sends its stack where it belongs, a
 * right click splits it, a drag moves it to another slot, 1 to 9 move the stack pointed at to that belt
 * slot, and A bookmarks the item pointed at; a click on a listed item takes a full stack in creative and
 * shows its recipes in survival. Closing it sends what is left in the crafting grid back to the backpack.
 */
class VOXELTECH_API FVoxelInventoryScreen : public FVoxelScreen
{
public:
	FVoxelInventoryScreen(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding);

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
	virtual void OnOpened(APlayerController& Player) override;
	virtual void OnClosed(APlayerController& Player) override;

	/** Shows the item's recipes in the right panel as R does, without adding the item to the history (for playtests). */
	void ShowRecipes(const FString& Item);

private:
	/** What the pointer is over: a stack in one of the player's slots, or an item of the list or a recipe. */
	struct FPointed
	{
		FString Item;
		/** Set for a stack in a slot, which 1 to 9 move. */
		TOptional<uint64> Container;
		uint32 Slot = 0;
	};

	/** Top to bottom: the world strip over the player's picture (drag to turn), the stat bars, the equipment panel. */
	TSharedRef<SWidget> BuildLeft();
	/** What the player wears, wrapping at the panel's width, with room kept for EquipmentRows rows. */
	TSharedRef<SWidget> BuildEquipment();
	/** The server's last refusal, one short red line. */
	TSharedRef<SWidget> BuildRefusal();
	/** The crafting panel above the panel of the backpack and the belt. */
	TSharedRef<SWidget> BuildMiddle();
	TSharedRef<SWidget> BuildCarried();
	/** The queued crafts in a column, starting level with the top of the middle. */
	TSharedRef<SWidget> BuildQueue(const TSharedRef<SWidget>& Middle);
	TSharedRef<SWidget> BuildBrowser();
	/** The pointer came over a slot of that container, an equipment slot, or an item of the list or a recipe. */
	void PointAtSlot(uint32 Slot, TOptional<uint64> Container);
	void PointAtWorn(uint32 Slot);
	void PointAtItem(const FString& Item);
	void LeaveSlot(uint32 Slot);
	void Leave();
	/** The item under the pointer now: the stack in that slot, or that item. */
	FString PointedItem() const;
	/** R shows the pointed item's recipes, U its uses. */
	bool ShowRecipesOf(const FKey& Key);
	/** Shows the item's recipes or uses in the right panel and remembers it in the history: the player looked it up. */
	void LookUp(const FString& Item, EVoxelRecipeView Mode);
	/** Moves the stack under the pointer to that belt slot, swapping with what is there. */
	void MoveToBelt(uint32 BeltSlot);
	/** A click on a listed item: a full stack in the slot in hand in creative, its recipes in survival. */
	void Pick(const FString& Item);
	void ToggleBookmark();
	TOptional<uint64> Belt() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
	TSharedPtr<SVoxelItemBrowser> Browser;
	TOptional<FPointed> UnderPointer;
};
