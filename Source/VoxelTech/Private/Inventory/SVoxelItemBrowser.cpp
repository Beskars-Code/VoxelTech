#include "Inventory/SVoxelItemBrowser.h"

#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/Controls/SVoxelTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "VoxelItemBrowser"

namespace
{
	/** What the switcher shows. */
	constexpr int32 ListPage = 0;
	constexpr int32 RecipesPage = 1;
}

void SVoxelItemBrowser::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	OnClicked = InArgs._OnClicked;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	ChildSlot
	[
		SNew(SVoxelBevel)
		.Style(EVoxelBevel::Raised)
		.Blur(true)
		.Padding(FMargin(Gap))
		[
			// As wide as the list's columns, whichever page shows.
			SNew(SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::SlotPixels) * FVoxelTheme::ItemListColumns)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, Gap)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[MakeTab(EVoxelListSource::All, LOCTEXT("All", "All"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)[MakeTab(EVoxelListSource::Bookmarks, LOCTEXT("Bookmarks", "★ Bookmarks"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)[MakeTab(EVoxelListSource::History, LOCTEXT("History", "History"))]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SAssignNew(Switcher, SWidgetSwitcher)
					+ SWidgetSwitcher::Slot()
					[
						SAssignNew(List, SVoxelItemList)
						.World(World)
						.Items(Items)
						.OnClicked(OnClicked)
						.OnRecipeClicked(FOnVoxelItemPicked::CreateLambda([this](const FString& Recipe) { ShowRecipe(Recipe); }))
						.OnHovered(OnHovered)
						.OnUnhovered(OnUnhovered)
					]
					+ SWidgetSwitcher::Slot()
					[
						SAssignNew(RecipeHolder, SBox)
					]
				]
			]
		]
	];
}

TSharedRef<SWidget> SVoxelItemBrowser::MakeTab(EVoxelListSource Source, const FText& Label)
{
	return SNew(SVoxelTab)
		.Label(Label)
		.Selected_Lambda([this, Source]() { return List->GetSource() == Source; })
		.OnClicked(FSimpleDelegate::CreateLambda([this, Source]()
		{
			List->SetSource(Source);
			ShowList();
		}));
}

void SVoxelItemBrowser::ShowRecipes(const FString& Item, EVoxelRecipeView Mode, const FString& Recipe)
{
	RecipeHolder->SetContent(SNew(SVoxelRecipeView)
		.World(World)
		.Items(Items)
		.Item(Item)
		.Mode(Mode)
		.Recipe(Recipe)
		.OnBack(FSimpleDelegate::CreateLambda([this]() { ShowList(); }))
		.OnClicked(OnClicked)
		.OnHovered(OnHovered)
		.OnUnhovered(OnUnhovered));
	Switcher->SetActiveWidgetIndex(RecipesPage);
}

void SVoxelItemBrowser::ShowList()
{
	Switcher->SetActiveWidgetIndex(ListPage);
	RecipeHolder->SetContent(SNullWidget::NullWidget);
}

void SVoxelItemBrowser::ShowRecipe(const FString& Recipe)
{
	const UVoxelCraftingSubsystem* Crafting = World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr;
	if (const FVoxelRecipe* Found = Crafting ? Crafting->FindRecipe(Recipe) : nullptr)
	{
		ShowRecipes(Found->Result.Item, EVoxelRecipeView::Recipes, Recipe);
	}
}

#undef LOCTEXT_NAMESPACE
