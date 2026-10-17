#include "Crafting/SVoxelRecipeView.h"

#include "Bookmarks/VoxelBookmarksSubsystem.h"
#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/Controls/SVoxelTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelRecipes"

namespace
{
	bool Uses(const FVoxelRecipe& Recipe, const FString& Item)
	{
		return Recipe.Ingredients.ContainsByPredicate([&Item](const FVoxelItemCount& Ingredient) { return Ingredient.Item == Item; });
	}

	/** How many of the item one craft takes: the grid cells that hold it. */
	int32 Needed(const FVoxelRecipe& Recipe, const FString& Item)
	{
		const FVoxelItemCount* Ingredient = Recipe.Ingredients.FindByPredicate([&Item](const FVoxelItemCount& Each) { return Each.Item == Item; });
		return Ingredient ? Ingredient->Count : 0;
	}

	/** A shaped recipe's drawing in the grid's cells, row by row from the top left. */
	TArray<FString> ShapedCells(const FVoxelRecipe& Recipe)
	{
		TArray<FString> Cells;
		Cells.SetNum(FVoxelGameplayCore::GridCells);
		for (int32 Cell = 0; Cell < Recipe.Cells.Num(); ++Cell)
		{
			Cells[Cell / Recipe.Width * FVoxelGameplayCore::GridWidth + Cell % Recipe.Width] = Recipe.Cells[Cell];
		}
		return Cells;
	}

	/** A shapeless recipe's ingredients in the grid's cells, one per cell, in order. */
	TArray<FString> ShapelessCells(const FVoxelRecipe& Recipe)
	{
		TArray<FString> Cells;
		for (const FVoxelItemCount& Ingredient : Recipe.Ingredients)
		{
			for (int32 Copy = 0; Copy < Ingredient.Count; ++Copy)
			{
				Cells.Add(Ingredient.Item);
			}
		}
		Cells.SetNum(FVoxelGameplayCore::GridCells);
		return Cells;
	}
}

void SVoxelRecipeView::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	Item = InArgs._Item;
	OnBack = InArgs._OnBack;
	OnClicked = InArgs._OnClicked;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))
		[
			MakeHeader()
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(Card, SBox)
		]
		+ SVerticalBox::Slot().FillHeight(1.f).VAlign(VAlign_Bottom)
		[
			MakePager()
		]
	];
	Show(InArgs._Mode, InArgs._Recipe);
}

TSharedRef<SWidget> SVoxelRecipeView::MakeHeader()
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Gap, 0.f)
		[
			SNew(SVoxelTab).Label(LOCTEXT("Back", "‹ Back")).OnClicked(OnBack)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Gap, 0.f)
		[
			MakeEntry(Item, 0, false, false)
		]
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0.f, 0.f, Gap, 0.f)
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::TitleText())
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.Text(Items.IsValid() ? Items->ItemName(Item) : FText::FromString(Item))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Gap, 0.f)
		[
			MakeModeChip(EVoxelRecipeView::Recipes, LOCTEXT("RecipesKey", "Recipes (R)"))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			MakeModeChip(EVoxelRecipeView::Uses, LOCTEXT("UsesKey", "Uses (U)"))
		];
}

TSharedRef<SWidget> SVoxelRecipeView::MakeModeChip(EVoxelRecipeView Shown, const FText& Label)
{
	return SNew(SVoxelTab)
		.Label(FText::Format(LOCTEXT("ModeCount", "{0} {1}"), Label, Listed(Shown).Num()))
		.Selected_Lambda([this, Shown]() { return Mode == Shown; })
		.OnClicked(FSimpleDelegate::CreateLambda([this, Shown]() { Show(Shown, FString()); }));
}

TSharedRef<SWidget> SVoxelRecipeView::MakePager()
{
	return SNew(SHorizontalBox)
		.Visibility_Lambda([this]() { return Recipes.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab).Label(LOCTEXT("Previous", "‹")).OnClicked(FSimpleDelegate::CreateLambda([this]() { Turn(-1); }))
		]
		+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::BodyText())
			.Text_Lambda([this]() { return FText::Format(LOCTEXT("Page", "Recipe {0} / {1}"), Index + 1, Recipes.Num()); })
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab).Label(LOCTEXT("Next", "›")).OnClicked(FSimpleDelegate::CreateLambda([this]() { Turn(1); }))
		];
}

void SVoxelRecipeView::Show(EVoxelRecipeView NewMode, const FString& Recipe)
{
	Mode = NewMode;
	Recipes = Listed(Mode);
	Index = FMath::Max(0, Recipes.IndexOfByPredicate([&Recipe](const FVoxelRecipe& Each) { return Each.Id == Recipe; }));
	Card->SetContent(Recipes.IsEmpty() ? MakeNone() : MakeCard(Recipes[Index]));
}

void SVoxelRecipeView::Turn(int32 By)
{
	if (Recipes.IsEmpty())
	{
		return;
	}
	// The pages go round: one back from the first recipe is the last.
	Index = (Index + By + Recipes.Num()) % Recipes.Num();
	Card->SetContent(MakeCard(Recipes[Index]));
}

TArray<FVoxelRecipe> SVoxelRecipeView::Listed(EVoxelRecipeView Shown) const
{
	const UVoxelCraftingSubsystem* Crafting = World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr;
	if (!Crafting)
	{
		return {};
	}
	const FString& Wanted = Item;
	return Crafting->GetRecipes().FilterByPredicate([Shown, &Wanted](const FVoxelRecipe& Recipe)
	{
		return Shown == EVoxelRecipeView::Recipes ? Recipe.Result.Item == Wanted : Uses(Recipe, Wanted);
	});
}

TSharedRef<SWidget> SVoxelRecipeView::MakeNone() const
{
	const FText None = Mode == EVoxelRecipeView::Uses ? LOCTEXT("NoUses", "Nothing is made from this yet.") : LOCTEXT("NoRecipes", "Nothing makes this yet.");
	return SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).ColorAndOpacity(FVoxelTheme::FaintText()).AutoWrapText(true).Text(None);
}

TSharedRef<SWidget> SVoxelRecipeView::MakeCard(const FVoxelRecipe& Recipe) const
{
	const float Group = FVoxelTheme::Px(FVoxelTheme::GroupGapPixels);
	const FText Shape = Recipe.bShaped ? LOCTEXT("Shaped", "shaped") : LOCTEXT("Shapeless", "any arrangement");
	return SNew(SVoxelBevel)
		.Style(EVoxelBevel::Inset)
		.Padding(FMargin(Group))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					MakePattern(Recipe)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Group, 0.f)
				[
					SNew(STextBlock).TextStyle(&FVoxelTheme::TitleText()).Text(FText::FromString(TEXT("→")))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					MakeEntry(Recipe.Result.Item, Recipe.Result.Count, false, true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, Group)
			[
				SNew(STextBlock)
				.TextStyle(&FVoxelTheme::SmallText())
				.ColorAndOpacity(FVoxelTheme::FaintText())
				.Text(FText::Format(LOCTEXT("ByHand", "By hand · {0} s · {1}"), FText::AsNumber(Recipe.Seconds), Shape))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				MakeActions(Recipe)
			]
		];
}

TSharedRef<SWidget> SVoxelRecipeView::MakePattern(const FVoxelRecipe& Recipe) const
{
	const TArray<FString> Cells = Recipe.bShaped ? ShapedCells(Recipe) : ShapelessCells(Recipe);
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	const TSharedRef<SUniformGridPanel> Pattern = SNew(SUniformGridPanel);
	for (int32 Cell = 0; Cell < Cells.Num(); ++Cell)
	{
		const FString Ingredient = Cells[Cell];
		const int32 Need = Needed(Recipe, Ingredient);
		// Red where the player has too few for one craft, counting the grid as putting the recipe in it does.
		const TAttribute<bool> Short = TAttribute<bool>::CreateLambda([WeakWorld, Ingredient, Need]()
		{
			return !Ingredient.IsEmpty() && WeakWorld.IsValid() && WeakWorld->GetSubsystem<UVoxelCraftingSubsystem>()->CountForGrid(Ingredient) < Need;
		});
		Pattern->AddSlot(Cell % FVoxelGameplayCore::GridWidth, Cell / FVoxelGameplayCore::GridWidth)
		[
			MakeEntry(Ingredient, 0, Short, false)
		];
	}
	return Pattern;
}

TSharedRef<SWidget> SVoxelRecipeView::MakeActions(const FVoxelRecipe& Recipe) const
{
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	const FString Id = Recipe.Id;
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab)
			.Label(LOCTEXT("PutInGrid", "+ Put in grid"))
			.OnClicked(FSimpleDelegate::CreateLambda([WeakWorld, Id]()
			{
				// Shift+click puts in as many sets as the player carries; what was in the grid goes back first.
				if (WeakWorld.IsValid())
				{
					WeakWorld->GetSubsystem<UVoxelCraftingSubsystem>()->FillGrid(Id, FSlateApplication::Get().GetModifierKeys().IsShiftDown());
				}
			}))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(FVoxelTheme::Px(FVoxelTheme::GapPixels), 0.f, 0.f, 0.f)
		[
			SNew(SVoxelTab)
			.Label(LOCTEXT("BookmarkRecipe", "★ Bookmark recipe"))
			.Selected_Lambda([WeakWorld, Id]() { return WeakWorld.IsValid() && WeakWorld->GetSubsystem<UVoxelBookmarksSubsystem>()->Has(EBookmarkKindType::Recipe, Id); })
			.OnClicked(FSimpleDelegate::CreateLambda([WeakWorld, Id]()
			{
				if (WeakWorld.IsValid())
				{
					WeakWorld->GetSubsystem<UVoxelBookmarksSubsystem>()->Toggle(EBookmarkKindType::Recipe, Id);
				}
			}))
		];
}

TSharedRef<SWidget> SVoxelRecipeView::MakeEntry(const FString& Shown, int32 Count, TAttribute<bool> Missing, bool bBig) const
{
	return SNew(SVoxelItemEntry)
		.Items(Items)
		.Item(Shown)
		.Count(Count)
		.Missing(Missing)
		.Big(bBig)
		.OnClicked(OnClicked)
		.OnHovered(OnHovered)
		.OnUnhovered(OnUnhovered);
}

#undef LOCTEXT_NAMESPACE
