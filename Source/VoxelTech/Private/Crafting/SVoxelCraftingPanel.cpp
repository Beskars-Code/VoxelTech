#include "Crafting/SVoxelCraftingPanel.h"

#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelCraftingPanel"

void SVoxelCraftingPanel::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	const UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	const TOptional<uint64> Grid = ItemsSubsystem ? ItemsSubsystem->FindContainer(EContainerKindType::CraftingGrid) : TOptional<uint64>();
	const float Group = FVoxelTheme::Px(FVoxelTheme::GroupGapPixels);
	// The grid, the arrow and the output centered in the panel, the arrow and the output on the grid's middle row.
	ChildSlot
	[
		SNew(SVoxelPanel)
		.Title(InArgs._Title)
		[
			SNew(SBox)
			.HAlign(HAlign_Center)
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
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Group, 0.f)
				[
					SNew(STextBlock).TextStyle(&FVoxelTheme::TitleText()).Text(FText::FromString(TEXT("\u2192")))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					MakeOutput(InArgs)
				]
			]
		]
	];
}

TSharedRef<SWidget> SVoxelCraftingPanel::MakeOutput(const FArguments& InArgs)
{
	return SNew(SVoxelItemEntry)
		.Items(Items)
		.Big(true)
		.Item_Lambda([this]() { const FVoxelRecipe* Recipe = Matched(); return Recipe ? Recipe->Result.Item : FString(); })
		.Count_Lambda([this]() { const FVoxelRecipe* Recipe = Matched(); return Recipe ? Recipe->Result.Count : 0; })
		.Missing_Lambda([this]() { const FVoxelRecipe* Recipe = Matched(); return Recipe && !Crafting()->CraftsHere(*Recipe); })
		.OnClicked(FOnVoxelItemPicked::CreateLambda([this](const FString&) { Craft(); }))
		.OnHovered(InArgs._OnOutputHovered)
		.OnUnhovered(InArgs._OnOutputUnhovered);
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

void SVoxelCraftingPanel::Craft() const
{
	if (UVoxelCraftingSubsystem* Subsystem = Crafting())
	{
		Subsystem->CraftGrid(FSlateApplication::Get().GetModifierKeys().IsShiftDown());
	}
}

#undef LOCTEXT_NAMESPACE
