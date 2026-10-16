#include "Crafting/SVoxelQueuePanel.h"

#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "UI/Widgets/SVoxelProgressBar.h"
#include "UI/Widgets/SVoxelTab.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelQueuePanel"

void SVoxelQueuePanel::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	ChildSlot
	[
		SNew(SVoxelPanel)
		.Title(LOCTEXT("Queue", "Queue"))
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SAssignNew(Jobs, SVerticalBox)
			]
		]
	];
	if (UVoxelCraftingSubsystem* Subsystem = Crafting())
	{
		Subsystem->OnQueueChanged.AddSP(SharedThis(this), &SVoxelQueuePanel::Fill);
	}
	Fill();
}

void SVoxelQueuePanel::Fill()
{
	Jobs->ClearChildren();
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	const TArray<FCraftJobType> Queue = Subsystem ? Subsystem->GetQueue() : TArray<FCraftJobType>();
	for (int32 Index = 0; Index < Queue.Num(); ++Index)
	{
		Jobs->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))[MakeJob(*Subsystem, Queue[Index], Index == 0)];
	}
	if (Queue.IsEmpty())
	{
		Jobs->AddSlot().AutoHeight()
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::SmallText())
			.ColorAndOpacity(FVoxelTheme::FaintText())
			.AutoWrapText(true)
			.Text(LOCTEXT("Empty", "Nothing queued."))
		];
	}
}

TSharedRef<SWidget> SVoxelQueuePanel::MakeJob(const UVoxelCraftingSubsystem& Crafting, const FCraftJobType& Job, bool bFirst) const
{
	const FVoxelRecipe* Recipe = Crafting.FindRecipe(Job.Recipe);
	const FString Item = Recipe ? Recipe->Result.Item : FString();
	const FText Name = Items.IsValid() ? Items->ItemName(Item) : FText::FromString(Item);
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	const uint64 Id = Job.Id;
	const float Padding = FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SVoxelItemEntry).Items(Items).Item(Item).OnHovered(OnHovered).OnUnhovered(OnUnhovered)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SVoxelTab)
				.Label(LOCTEXT("Cancel", "x"))
				.OnClicked(FSimpleDelegate::CreateLambda([WeakWorld, Id]()
				{
					if (WeakWorld.IsValid())
					{
						WeakWorld->GetSubsystem<UVoxelCraftingSubsystem>()->Cancel(Id);
					}
				}))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Padding, 0.f, 0.f)
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::SmallText())
			.AutoWrapText(true)
			.Text(FText::Format(LOCTEXT("Making", "{0} x{1}"), Name, Crafting.ItemsLeft(Job)))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Padding, 0.f, 0.f)
		[
			SNew(SVoxelProgressBar)
			.Visibility(bFirst ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
			.Done_Lambda([WeakWorld]() { return WeakWorld.IsValid() ? WeakWorld->GetSubsystem<UVoxelCraftingSubsystem>()->GetProgress().Get(0.f) : 0.f; })
		];
}

UVoxelCraftingSubsystem* SVoxelQueuePanel::Crafting() const
{
	return World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr;
}

#undef LOCTEXT_NAMESPACE
