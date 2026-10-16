#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/SVoxelItemEntry.h"
#include "UI/Widgets/SVoxelSlotGrid.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelCraftingSubsystem;
class UVoxelItemsSubsystem;
class UWorld;
struct FVoxelRecipe;

/**
 * The inventory's Crafting panel, like Minecraft's: the player's 3x3 grid (a server container), an arrow, and
 * what the grid makes with how many, empty when it makes nothing. A click on the output crafts once, Shift+click
 * as many times as the grid allows, and the keys that do so show under it. The Queue panel shows the crafts.
 */
class VOXELTECH_API SVoxelCraftingPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelCraftingPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_EVENT(FOnVoxelSlotHovered, OnSlotHovered)
		SLATE_EVENT(FOnVoxelSlotHovered, OnSlotUnhovered)
		/** The pointer came over the output: the item the grid makes. */
		SLATE_EVENT(FOnVoxelItemPicked, OnOutputHovered)
		SLATE_EVENT(FSimpleDelegate, OnOutputUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	/** The arrow and the output, with the keys that craft under them. */
	TSharedRef<SWidget> MakeOutput(const FArguments& InArgs);
	/** "Click craft 1", "Shift craft all (N)": faint while the grid makes nothing. */
	TSharedRef<SWidget> MakeHints() const;
	UVoxelCraftingSubsystem* Crafting() const;
	/** The recipe the grid makes now, or null. */
	const FVoxelRecipe* Matched() const;
	/** How many times the grid allows crafting it. */
	int32 Crafts() const;
	void Craft() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
};
