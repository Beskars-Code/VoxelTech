#include "Workshop/VoxelBlockScreen.h"

#include "Engine/World.h"
#include "Inventory/SVoxelCarried.h"
#include "Inventory/VoxelItemKeys.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Items/SVoxelRefusal.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

FVoxelBlockScreen::FVoxelBlockScreen(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding, const FVoxelOpenBlock& InBlock,
	const FText& InTitle, TUniquePtr<IVoxelBlockSlots> InSlots)
	: World(&InWorld), Items(InWorld.GetSubsystem<UVoxelItemsSubsystem>()), Building(InBuilding), Block(InBlock), Title(InTitle),
	Slots(MoveTemp(InSlots)), Keys(MakeShared<FVoxelItemKeys>(InWorld, InBuilding))
{
}

TSharedRef<SWidget> FVoxelBlockScreen::BuildContent()
{
	// The panel in the middle of the window, the item browser down its right edge as in the inventory.
	return SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SVoxelPanel)
			.Title(Title)
			[
				BuildPanel()
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill)
		[
			Keys->BuildBrowser()
		];
}

TSharedRef<SWidget> FVoxelBlockScreen::BuildPanel()
{
	return SNew(SVerticalBox)
		// Why the server refused a move (the chest is full); a collapsed line keeps no gap.
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))
		[
			SNew(SVoxelRefusal).Items(Items)
		]
		// Centered over the backpack, like the inventory's crafting row.
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			Slots->Build(Keys)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f, 0.f)
		[
			SNew(SVoxelCarried)
			.Items(Items)
			.Building(Building)
			.OnSlotHovered(FOnVoxelCarriedSlot::CreateSP(Keys, &FVoxelItemKeys::PointAtCarried))
			.OnSlotUnhovered(FSimpleDelegate::CreateSP(Keys, &FVoxelItemKeys::Leave))
			.OnSlotClicked(FOnVoxelCarriedSlot::CreateSP(this, &FVoxelBlockScreen::SendIn))
		];
}

void FVoxelBlockScreen::SendIn(uint64 Container, uint32 Slot) const
{
	const FItemStackType* Stack = Items.IsValid() ? Items->StackAt(Container, Slot) : nullptr;
	const TOptional<uint64> Into = Stack ? Slots->Into(*Stack) : TOptional<uint64>();
	if (Into)
	{
		Items->QuickMoveInto(Container, Slot, *Into);
	}
}

bool FVoxelBlockScreen::HandleKey(const FKey& Key)
{
	return Keys->HandleKey(Key);
}

bool FVoxelBlockScreen::ShouldStayOpen() const
{
	return World.IsValid() && Block.IsInReach(*World);
}

void FVoxelBlockScreen::OnOpened(APlayerController& Player)
{
	if (UVoxelItemsSubsystem* ItemsSubsystem = Items.Get())
	{
		ItemsSubsystem->ClearRefusal();
	}
}

void FVoxelBlockScreen::OnClosed(APlayerController& Player)
{
	Keys->SaveHistory();
}
