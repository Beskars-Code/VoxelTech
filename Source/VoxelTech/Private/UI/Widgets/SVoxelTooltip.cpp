#include "UI/Widgets/SVoxelTooltip.h"

#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelKeyHint.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelTooltip"

namespace
{
	FText KindOf(const FVoxelItemInfo& Info)
	{
		if (Info.bBlock)
		{
			return LOCTEXT("Block", "Block");
		}
		return Info.WornSlot != INDEX_NONE ? LOCTEXT("Wearable", "Wearable") : LOCTEXT("Item", "Item");
	}
}

void SVoxelTooltip::Construct(const FArguments& InArgs)
{
	Items = InArgs._Items;
	Item = InArgs._Item;
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	// A tooltip draws in a window of its own, so there is no world behind it to blur.
	SToolTip::Construct(SToolTip::FArguments()
		.BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
		.TextMargin(FMargin(0.f))
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Raised)
			.Fill(FVoxelTheme::TooltipFill())
			.Padding(FMargin(Gap, FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels) * 2.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(this, &SVoxelTooltip::Name).TextStyle(&FVoxelTheme::BodyText())
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, Gap)
				[
					SNew(STextBlock).Text(this, &SVoxelTooltip::Details).TextStyle(&FVoxelTheme::SmallText()).ColorAndOpacity(FVoxelTheme::FaintText())
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SVoxelKeyHint).Key(LOCTEXT("RKey", "R")).Action(LOCTEXT("Recipes", "Recipes"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)[SNew(SVoxelKeyHint).Key(LOCTEXT("UKey", "U")).Action(LOCTEXT("Uses", "Uses"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)[SNew(SVoxelKeyHint).Key(LOCTEXT("AKey", "A")).Action(LOCTEXT("Bookmark", "Bookmark"))]
				]
			]
		]);
}

bool SVoxelTooltip::IsEmpty() const
{
	return Item.Get().IsEmpty();
}

FText SVoxelTooltip::Name() const
{
	return Items.IsValid() ? Items->ItemName(Item.Get()) : FText::FromString(Item.Get());
}

FText SVoxelTooltip::Details() const
{
	const UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	const UWorld* World = ItemsSubsystem ? ItemsSubsystem->GetWorld() : nullptr;
	const FVoxelGameplayCore* Core = World ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	const FString Shown = Item.Get();
	const TOptional<FVoxelItemInfo> Info = Core ? Core->Item(Shown) : TOptional<FVoxelItemInfo>();
	if (!Info)
	{
		return FText::GetEmpty();
	}
	return FText::Format(LOCTEXT("Details", "{0} · stacks to {1} · you carry {2}"), KindOf(*Info), Info->Stack, ItemsSubsystem->CountCarried(Shown));
}

#undef LOCTEXT_NAMESPACE
