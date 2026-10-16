#include "Crafting/SVoxelCraftingPanel.h"

#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelKeyHint.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelCraftingPanel"

void SVoxelCraftingPanel::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	const UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	const TOptional<uint64> Grid = ItemsSubsystem ? ItemsSubsystem->FindContainer(EContainerKindType::CraftingGrid) : TOptional<uint64>();
	ChildSlot
	[
		SNew(SVoxelPanel)
		.Title(LOCTEXT("Crafting", "Crafting"))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SVoxelSlotGrid)
				.Items(Items)
				.Container(Grid)
				.Columns(FVoxelGameplayCore::GridWidth)
				.OnSlotHovered(InArgs._OnSlotHovered)
				.OnSlotUnhovered(InArgs._OnSlotUnhovered)
			]
			// The arrow and the output sit close to the grid, the keys under them.
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f, 0.f, 0.f)
			[
				MakeOutput(InArgs)
			]
		]
	];
}

TSharedRef<SWidget> SVoxelCraftingPanel::MakeOutput(const FArguments& InArgs)
{
	const float Group = FVoxelTheme::Px(FVoxelTheme::GroupGapPixels);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Group, 0.f)
			[
				SNew(STextBlock).TextStyle(&FVoxelTheme::TitleText()).Text(FText::FromString(TEXT("→")))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SVoxelItemEntry)
				.Items(Items)
				.Big(true)
				.Item_Lambda([this]() { const FVoxelRecipe* Recipe = Matched(); return Recipe ? Recipe->Result.Item : FString(); })
				.Count_Lambda([this]() { const FVoxelRecipe* Recipe = Matched(); return Recipe ? Recipe->Result.Count : 0; })
				.OnClicked(FOnVoxelItemPicked::CreateLambda([this](const FString&) { Craft(); }))
				.OnHovered(InArgs._OnOutputHovered)
				.OnUnhovered(InArgs._OnOutputUnhovered)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, Group, 0.f, 0.f)
		[
			MakeHints()
		];
}

TSharedRef<SWidget> SVoxelCraftingPanel::MakeHints() const
{
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
		.Padding(0.f)
		.ColorAndOpacity_Lambda([this]() { return Matched() ? FVoxelTheme::Text() : FVoxelTheme::FaintText(); })
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SVoxelKeyHint).Key(LOCTEXT("Click", "Click")).Action(LOCTEXT("CraftOne", "craft 1"))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f, 0.f, 0.f)
			[
				SNew(SVoxelKeyHint)
				.Key(LOCTEXT("Shift", "Shift"))
				.Action_Lambda([this]()
				{
					const int32 Most = Crafts();
					return Most > 0 ? FText::Format(LOCTEXT("CraftAllCount", "craft all ({0})"), Most) : LOCTEXT("CraftAll", "craft all");
				})
			]
		];
}

UVoxelCraftingSubsystem* SVoxelCraftingPanel::Crafting() const
{
	return World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr;
}

const FVoxelRecipe* SVoxelCraftingPanel::Matched() const
{
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	const int32 Recipe = Subsystem ? Subsystem->GetGridMatch().Recipe : INDEX_NONE;
	return Subsystem && Subsystem->GetRecipes().IsValidIndex(Recipe) ? &Subsystem->GetRecipes()[Recipe] : nullptr;
}

int32 SVoxelCraftingPanel::Crafts() const
{
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	return Subsystem ? Subsystem->GetGridMatch().Crafts : 0;
}

void SVoxelCraftingPanel::Craft() const
{
	if (UVoxelCraftingSubsystem* Subsystem = Crafting())
	{
		Subsystem->CraftGrid(FSlateApplication::Get().GetModifierKeys().IsShiftDown());
	}
}

#undef LOCTEXT_NAMESPACE
