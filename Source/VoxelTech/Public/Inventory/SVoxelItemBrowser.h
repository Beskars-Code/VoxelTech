#pragma once

#include "CoreMinimal.h"
#include "Crafting/SVoxelRecipeView.h"
#include "Inventory/SVoxelItemList.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SWidgetSwitcher;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The inventory's right side, like JEI: one tall glass panel with the tabs All, Bookmarks and History above
 * the item list, which turns into an item's recipes or uses until Back (the search stays as it was).
 */
class VOXELTECH_API SVoxelItemBrowser : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelItemBrowser) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		/** An item was clicked in the list, the bookmarks, the history or a recipe: up to the screen. */
		SLATE_EVENT(FOnVoxelItemPicked, OnClicked)
		SLATE_EVENT(FOnVoxelItemPicked, OnHovered)
		SLATE_EVENT(FSimpleDelegate, OnUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Shows the item's recipes or uses in place of the list, starting at that recipe when given. */
	void ShowRecipes(const FString& Item, EVoxelRecipeView Mode, const FString& Recipe = FString());
	void ShowList();

private:
	TSharedRef<SWidget> MakeTab(EVoxelListSource Source, const FText& Label);
	/** Shows a bookmarked recipe: among the recipes of what it makes. */
	void ShowRecipe(const FString& Recipe);

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	FOnVoxelItemPicked OnClicked;
	FOnVoxelItemPicked OnHovered;
	FSimpleDelegate OnUnhovered;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TSharedPtr<SVoxelItemList> List;
	TSharedPtr<SBox> RecipeHolder;
};
