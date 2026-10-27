#pragma once

#include "CoreMinimal.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Misc/TVariant.h"
#include "UI/Widgets/Items/SVoxelItemEntry.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class UVoxelItemsSubsystem;
class UWorld;

/** Which recipes the view shows. */
enum class EVoxelRecipeView : uint8
{
	/** The recipes that make the item. */
	Recipes,
	/** The recipes that use the item. */
	Uses,
};

/**
 * An item's recipes or uses, one at a time like JEI: a header (Back, the item, how many recipes and uses it
 * has), the recipe's 3x3 pattern (red where the player is short; a slot taking any item of a tag shows its items
 * in turn) and what it makes, how it is made (by hand or at a workbench), buttons
 * that put its ingredients in the crafting grid (Shift: as many as the player carries; a workbench recipe only at a
 * workbench) and bookmark it, and pages. Machine recipes (a furnace's smelting) come after the grid's: what one run
 * takes, what it makes, the machine and how long. Its items are pointed at and clicked like the item list's.
 */
class VOXELTECH_API SVoxelRecipeView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelRecipeView) : _Mode(EVoxelRecipeView::Recipes) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_ARGUMENT(FString, Item)
		SLATE_ARGUMENT(EVoxelRecipeView, Mode)
		/** The recipe shown first, such as a bookmarked one; the first one when empty. */
		SLATE_ARGUMENT(FString, Recipe)
		/** Back to the item list. */
		SLATE_EVENT(FSimpleDelegate, OnBack)
		SLATE_EVENT(FOnVoxelItemPicked, OnClicked)
		SLATE_EVENT(FOnVoxelItemPicked, OnHovered)
		SLATE_EVENT(FSimpleDelegate, OnUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	TSharedRef<SWidget> MakeHeader();
	TSharedRef<SWidget> MakeModeChip(EVoxelRecipeView Shown, const FText& Label);
	TSharedRef<SWidget> MakePager();
	/** A recipe the view lists: one the crafting grid makes, or one a machine runs. */
	using FListed = TVariant<FVoxelRecipe, FVoxelMachineRecipe>;
	TSharedRef<SWidget> MakeCard(const FListed& Recipe) const;
	TSharedRef<SWidget> MakeCardOf(const FVoxelRecipe& Recipe) const;
	TSharedRef<SWidget> MakeCardOf(const FVoxelMachineRecipe& Recipe) const;
	TSharedRef<SWidget> MakePattern(const FVoxelRecipe& Recipe) const;
	/** A machine recipe's inputs, one slot each with its count, red where the player carries too few. */
	TSharedRef<SWidget> MakeInputs(const FVoxelMachineRecipe& Recipe) const;
	TSharedRef<SWidget> MakeActions(const FVoxelRecipe& Recipe) const;
	/** A cell of the pattern or a machine's input: its item, or a tag's items (Choices) in turn, and how many. */
	TSharedRef<SWidget> MakeIngredient(const FString& Ingredient, const TArray<FString>& Choices, int32 Count, TAttribute<bool> Short) const;
	/** AnyOf: the item tag the slot takes any item of, which its tooltip says; empty for one item. */
	TSharedRef<SWidget> MakeEntry(TAttribute<FString> Shown, int32 Count, TAttribute<bool> Missing, bool bBig, const FString& AnyOf = FString()) const;
	TSharedRef<SWidget> MakeNone() const;
	/** Shows that mode's recipes, starting at the recipe with that ID if it is one of them. */
	void Show(EVoxelRecipeView NewMode, const FString& Recipe);
	void Turn(int32 By);
	TArray<FListed> Listed(EVoxelRecipeView Shown) const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	FString Item;
	EVoxelRecipeView Mode = EVoxelRecipeView::Recipes;
	FSimpleDelegate OnBack;
	FOnVoxelItemPicked OnClicked;
	FOnVoxelItemPicked OnHovered;
	FSimpleDelegate OnUnhovered;
	TSharedPtr<SBox> Card;
	/** The recipes of the mode shown, and the one on screen. */
	TArray<FListed> Recipes;
	int32 Index = 0;
};
