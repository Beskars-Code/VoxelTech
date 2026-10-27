#pragma once

#include "CoreMinimal.h"
#include "Crafting/SVoxelRecipeView.h"
#include "InputCoreTypes.h"

class SVoxelItemBrowser;
class SWidget;
class UVoxelBuildingComponent;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The item under the pointer on a screen of items (the inventory, a chest, a furnace) and the keys that act on it,
 * like JEI's: R shows its recipes and U its uses in the item browser, A bookmarks it, 1 to 9 move a pointed stack to
 * that belt slot. It builds that item browser, which the screen shows down its right edge; a click on a listed item
 * takes a full stack in creative and shows its recipes in survival. Screens tell it what their slots and lists are
 * pointed at, and hand it their keys.
 */
class VOXELTECH_API FVoxelItemKeys : public TSharedFromThis<FVoxelItemKeys>
{
public:
	FVoxelItemKeys(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding);

	/** JEI's panel: the item list with bookmarks and history, which turns into an item's recipes or uses. */
	TSharedRef<SWidget> BuildBrowser();

	/** The pointer came over a slot of that container (the stack in it), or over an item of a list or a recipe. */
	void PointAtSlot(uint32 Slot, TOptional<uint64> Container);
	void PointAtCarried(uint64 Container, uint32 Slot);
	void PointAtItem(const FString& Item);
	/** The pointer left what it was over. */
	void LeaveSlot(uint32 Slot);
	void Leave();

	/** A key pressed on the screen: true when it used the key. */
	bool HandleKey(const FKey& Key);
	/** Shows the item's recipes in the browser as R does, without adding the item to the history (for playtests). */
	void ShowRecipes(const FString& Item);
	/** The screen closed: keeps the items looked up (the browser's history) on this computer. */
	void SaveHistory() const;

private:
	/** What the pointer is over: a stack in a slot, or an item of a list or a recipe. */
	struct FPointed
	{
		FString Item;
		/** Set for a stack in a slot, which 1 to 9 move. */
		TOptional<uint64> Container;
		uint32 Slot = 0;
	};

	/** The item under the pointer now: the stack in that slot, or that item. */
	FString PointedItem() const;
	/** R shows the pointed item's recipes, U its uses. */
	bool ShowRecipesOf(const FKey& Key);
	/** Shows the item's recipes or uses in the browser and remembers it in the history: the player looked it up. */
	void LookUp(const FString& Item, EVoxelRecipeView Mode);
	/** Moves the stack under the pointer to that belt slot, swapping with what is there. */
	void MoveToBelt(uint32 BeltSlot);
	/** The player's belt (hotbar) container, once it has arrived. */
	TOptional<uint64> Belt() const;
	/** A click on a listed item: a full stack in the slot in hand in creative, its recipes in survival. */
	void Pick(const FString& Item);
	void ToggleBookmark();

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
	TSharedPtr<SVoxelItemBrowser> Browser;
	TOptional<FPointed> UnderPointer;
};
