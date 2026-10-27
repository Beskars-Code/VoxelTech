#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/Items/SVoxelItemEntry.h"
#include "UI/Widgets/Items/SVoxelSlotGrid.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelCraftingSubsystem;
class UVoxelItemsSubsystem;
class UWorld;
struct FVoxelRecipe;

/**
 * The inventory's Crafting panel, like Minecraft's: the player's 3x3 grid (a server container), an arrow, and
 * what the grid makes with how many, empty when it makes nothing, all three centered on one line. A click on the
 * output crafts once, Shift+click as many times as the grid allows. The queue beside it shows the crafts. A workbench
 * recipe made away from a workbench shows red: the server refuses it there.
 */
class VOXELTECH_API SVoxelCraftingPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelCraftingPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		/** Above the grid, such as "Workbench"; none in the player's own inventory. */
		SLATE_ATTRIBUTE(FText, Title)
		SLATE_EVENT(FOnVoxelSlotHovered, OnSlotHovered)
		SLATE_EVENT(FOnVoxelSlotHovered, OnSlotUnhovered)
		/** The pointer came over the output: the item the grid makes. */
		SLATE_EVENT(FOnVoxelItemPicked, OnOutputHovered)
		SLATE_EVENT(FSimpleDelegate, OnOutputUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	/** What the grid makes: a click crafts it. */
	TSharedRef<SWidget> MakeOutput(const FArguments& InArgs);
	UVoxelCraftingSubsystem* Crafting() const;
	/** The recipe the grid makes now, or null. */
	const FVoxelRecipe* Matched() const;
	void Craft() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
};
