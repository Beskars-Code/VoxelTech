#include "Crafting/SVoxelCraftQueue.h"

#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelProgressBar.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelCraftQueue"

void SVoxelCraftQueue::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	const float CancelSide = FVoxelTheme::Px(9.f);
	const TSharedRef<bool> CancelHovered = MakeShared<bool>(false);
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(FVoxelTheme::Px(FVoxelTheme::CraftQueueWidthPixels))
		.Visibility_Lambda([this]()
		{
			const UVoxelCraftingSubsystem* Subsystem = Crafting();
			return Subsystem && !Subsystem->GetQueue().IsEmpty() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		})
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Raised)
			.Blur(true)
			.Padding(FMargin(Gap))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Gap, 0.f)
				[
					SNew(SImage).Image_Lambda([this]() { return Icon.Show(Items.Get(), MadeItem(), FVoxelTheme::Px(FVoxelTheme::IconPixels)); })
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels))
					[
						SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).AutoWrapText(true).Text_Lambda([this]() { return Line(); })
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SVoxelProgressBar).Done_Lambda([this]() { return Done(); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Gap, 0.f, 0.f, 0.f)
				[
					// A small cross with no button around it, faint until the pointer is on it.
					SNew(SButton)
					.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
					.ContentPadding(0.f)
					.OnHovered_Lambda([CancelHovered]() { *CancelHovered = true; })
					.OnUnhovered_Lambda([CancelHovered]() { *CancelHovered = false; })
					.OnClicked_Lambda([this]()
					{
						CancelFirst();
						return FReply::Handled();
					})
					[
						SNew(SBox)
						.MinDesiredWidth(CancelSide)
						.MinDesiredHeight(CancelSide)
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("Cancel", "×"))
							.TextStyle(&FVoxelTheme::LabelText())
							.ColorAndOpacity_Lambda([CancelHovered]() { return *CancelHovered ? FVoxelTheme::Text() : FVoxelTheme::FaintText(); })
						]
					]
				]
			]
		]
	];
}

UVoxelCraftingSubsystem* SVoxelCraftQueue::Crafting() const
{
	return World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr;
}

const FVoxelRecipe* SVoxelCraftQueue::MadeRecipe() const
{
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	return Subsystem && !Subsystem->GetQueue().IsEmpty() ? Subsystem->FindRecipe(Subsystem->GetQueue()[0].Recipe) : nullptr;
}

FString SVoxelCraftQueue::MadeItem() const
{
	const FVoxelRecipe* Recipe = MadeRecipe();
	return Recipe ? Recipe->Result.Item : FString();
}

FText SVoxelCraftQueue::Line() const
{
	const FVoxelRecipe* Recipe = MadeRecipe();
	if (!Recipe || !Items.IsValid())
	{
		return FText::GetEmpty();
	}
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	const TArray<FCraftJobType>& Queue = Subsystem->GetQueue();
	FNumberFormattingOptions Tenths;
	Tenths.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
	// The items the first job still makes, and the seconds left on the craft under way.
	const FText Making = FText::Format(LOCTEXT("Making", "{0} x{1} · {2} s"), Items->ItemName(Recipe->Result.Item),
		Subsystem->ItemsLeft(Queue[0]), FText::AsNumber(Subsystem->GetSecondsLeft().Get(Recipe->Seconds), &Tenths));
	return Queue.Num() > 1 ? FText::Format(LOCTEXT("Queued", "{0} · {1} queued"), Making, Queue.Num() - 1) : Making;
}

float SVoxelCraftQueue::Done() const
{
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	return Subsystem ? Subsystem->GetProgress().Get(0.f) : 0.f;
}

void SVoxelCraftQueue::CancelFirst() const
{
	UVoxelCraftingSubsystem* Subsystem = Crafting();
	if (Subsystem && !Subsystem->GetQueue().IsEmpty())
	{
		Subsystem->Cancel(Subsystem->GetQueue()[0].Id);
	}
}

#undef LOCTEXT_NAMESPACE
