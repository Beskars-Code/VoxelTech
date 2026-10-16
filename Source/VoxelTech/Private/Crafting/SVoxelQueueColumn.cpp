#include "Crafting/SVoxelQueueColumn.h"

#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelProgressBar.h"
#include "UI/Widgets/SVoxelTooltip.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "VoxelQueueColumn"

void SVoxelQueueColumn::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	ChildSlot
	[
		SAssignNew(Jobs, SVerticalBox)
	];
	if (UVoxelCraftingSubsystem* Subsystem = Crafting())
	{
		Subsystem->OnQueueChanged.AddSP(SharedThis(this), &SVoxelQueueColumn::Fill);
	}
	Fill();
}

void SVoxelQueueColumn::Fill()
{
	Jobs->ClearChildren();
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	if (!Subsystem)
	{
		return;
	}
	const TArray<FCraftJobType>& Queue = Subsystem->GetQueue();
	for (int32 Index = 0; Index < Queue.Num(); ++Index)
	{
		Jobs->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))[MakeJob(*Subsystem, Queue[Index], Index == 0)];
	}
}

TSharedRef<SWidget> SVoxelQueueColumn::MakeJob(const UVoxelCraftingSubsystem& Crafting, const FCraftJobType& Job, bool bFirst) const
{
	const FVoxelRecipe* Recipe = Crafting.FindRecipe(Job.Recipe);
	const FString Item = Recipe ? Recipe->Result.Item : FString();
	const FText Name = Items.IsValid() ? Items->ItemName(Item) : FText::FromString(Item);
	const uint64 Id = Job.Id;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVoxelItemEntry)
			.Items(Items)
			.Item(Item)
			.Count(Crafting.ItemsLeft(Job))
			.ToolTip(SNew(SVoxelTooltip).Text(FText::Format(LOCTEXT("CancelTip", "{0}\nClick to cancel"), Name)))
			.OnClicked(FOnVoxelItemPicked::CreateLambda([this, Id](const FString&) { Cancel(Id); }))
			.OnHovered(OnHovered)
			.OnUnhovered(OnUnhovered)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels), 0.f, 0.f)
		[
			SNew(SVoxelProgressBar)
			.Visibility(bFirst ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
			.Done_Lambda([this]() { return Done(); })
		];
}

UVoxelCraftingSubsystem* SVoxelQueueColumn::Crafting() const
{
	return World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr;
}

float SVoxelQueueColumn::Done() const
{
	const UVoxelCraftingSubsystem* Subsystem = Crafting();
	return Subsystem ? Subsystem->GetProgress().Get(0.f) : 0.f;
}

void SVoxelQueueColumn::Cancel(uint64 Job) const
{
	if (UVoxelCraftingSubsystem* Subsystem = Crafting())
	{
		Subsystem->Cancel(Job);
	}
}

#undef LOCTEXT_NAMESPACE
