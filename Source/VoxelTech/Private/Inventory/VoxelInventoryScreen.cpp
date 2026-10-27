#include "Inventory/VoxelInventoryScreen.h"

#include "Crafting/SVoxelCraftingPanel.h"
#include "Crafting/SVoxelQueueColumn.h"
#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Inventory/SVoxelCarried.h"
#include "Inventory/SVoxelWorldStrip.h"
#include "Inventory/VoxelItemKeys.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Player/SVoxelStatBars.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Items/SVoxelItemSlot.h"
#include "UI/Widgets/Items/SVoxelRefusal.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "UI/Widgets/SVoxelPlayerPreview.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "VoxelInventory"

namespace
{
	/** A slot name such as "shirt" as a label: "Shirt". */
	FText SlotLabel(const FString& Slot)
	{
		return FText::FromString(Slot.Left(1).ToUpper() + Slot.RightChop(1).Replace(TEXT("_"), TEXT(" ")));
	}
}

FVoxelInventoryScreen::FVoxelInventoryScreen(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding, const TOptional<FVoxelOpenBlock>& InBench)
	: World(&InWorld), Items(InWorld.GetSubsystem<UVoxelItemsSubsystem>()), Building(InBuilding), Bench(InBench),
	Keys(MakeShared<FVoxelItemKeys>(InWorld, InBuilding))
{
}

FText FVoxelInventoryScreen::GetTitle() const
{
	return Bench ? LOCTEXT("Workbench", "Workbench") : LOCTEXT("Title", "Inventory");
}

bool FVoxelInventoryScreen::ShouldStayOpen() const
{
	return !Bench || (World.IsValid() && Bench->IsInReach(*World));
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildContent()
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	const TSharedRef<SWidget> Middle = BuildMiddle();
	// The sides share what the middle leaves, so the middle sits in the center of the screen, with the queue
	// hanging off its right and the player's side on the left. The item browser runs down the right edge, over the
	// right side. The sides keep their margins inside their own boxes: padding on a fill slot would take from its
	// share and push the middle off center.
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(SBox)
				.Padding(FMargin(FVoxelTheme::Px(FVoxelTheme::SideMarginPixels), 0.f, FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f))
				[
					BuildLeft()
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				// A refusal shows just above the middle without moving it off center.
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, Gap)
				[
					SNew(SVoxelRefusal).Items(Items)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Middle
				]
				+ SVerticalBox::Slot().FillHeight(1.f).Padding(0.f, Gap, 0.f, 0.f)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(SBox)
				.Padding(FMargin(Gap, 0.f, 0.f, 0.f))
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				[
					BuildQueue(Middle)
				]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill)
		[
			Keys->BuildBrowser()
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildLeft()
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	return SNew(SOverlay)
		// The world strip at the top of the screen, like the item browser's top.
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.f, FVoxelTheme::Px(FVoxelTheme::SideMarginPixels), 0.f, 0.f)
		[
			SNew(SVoxelWorldStrip).World(World)
		]
		// The player in the middle of the screen's height, like the middle column.
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SVoxelPlayerPreview).World(World).Items(Items)
		]
		// The bars across the left side, and the equipment on the screen's bottom edge like the item browser.
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, Gap)
			[
				SNew(SVoxelStatBars).World(World)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildEquipment()
			]
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildEquipment()
{
	const FVoxelGameplayCore* Core = World.IsValid() ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	const int32 SlotCount = Core ? Core->EntityInfo(Core->PlayerEntity()).EquipmentSlotCount : 0;
	const TWeakObjectPtr<UVoxelItemsSubsystem> WeakItems = Items;
	const TAttribute<TOptional<uint64>> Equipment = TAttribute<TOptional<uint64>>::CreateLambda([WeakItems]()
	{
		return WeakItems.IsValid() ? WeakItems->FindContainer(EContainerKindType::Equipment) : TOptional<uint64>();
	});
	// In the player file's order, wrapping at the panel's width.
	const TSharedRef<SWrapBox> Worn = SNew(SWrapBox).UseAllottedSize(true);
	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		Worn->AddSlot()
		[
			SNew(SVoxelItemSlot)
			.Items(Items)
			.Container(Equipment)
			.Slot(static_cast<uint32>(Slot))
			.EmptyLabel(SlotLabel(Core->EquipmentSlot(Core->PlayerEntity(), Slot)))
			.OnHovered(FSimpleDelegate::CreateSP(this, &FVoxelInventoryScreen::PointAtWorn, static_cast<uint32>(Slot)))
			.OnUnhovered(FSimpleDelegate::CreateSP(Keys, &FVoxelItemKeys::Leave))
		];
	}
	// Keeps room for a few rows of slots, so the panel does not grow as wearables are added.
	return SNew(SVoxelPanel)
		[
			SNew(SBox)
			.HeightOverride(FVoxelTheme::Px(FVoxelTheme::SlotPixels) * FVoxelTheme::EquipmentRows)
			[
				Worn
			]
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildMiddle()
{
	const TOptional<uint64> Grid = Items.IsValid() ? Items->FindContainer(EContainerKindType::CraftingGrid) : TOptional<uint64>();
	// At a workbench the panel says so: its grid crafts more than the player's own.
	const TAttribute<FText> Title = Bench ? TAttribute<FText>(GetTitle()) : TAttribute<FText>();
	return SNew(SVerticalBox)
		// As wide as what it holds, centered over the backpack.
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))
		[
			SNew(SVoxelCraftingPanel)
			.World(World)
			.Items(Items)
			.Title(Title)
			.OnSlotHovered(FOnVoxelSlotHovered::CreateSP(Keys, &FVoxelItemKeys::PointAtSlot, Grid))
			.OnSlotUnhovered(FOnVoxelSlotHovered::CreateSP(Keys, &FVoxelItemKeys::LeaveSlot))
			.OnOutputHovered(FOnVoxelItemPicked::CreateSP(Keys, &FVoxelItemKeys::PointAtItem))
			.OnOutputUnhovered(FSimpleDelegate::CreateSP(Keys, &FVoxelItemKeys::Leave))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVoxelPanel)
			[
				SNew(SVoxelCarried)
				.Items(Items)
				.Building(Building)
				.OnSlotHovered(FOnVoxelCarriedSlot::CreateSP(Keys, &FVoxelItemKeys::PointAtCarried))
				.OnSlotUnhovered(FSimpleDelegate::CreateSP(Keys, &FVoxelItemKeys::Leave))
			]
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildQueue(const TSharedRef<SWidget>& Middle)
{
	const TWeakPtr<SWidget> WeakMiddle = Middle;
	// As tall as the middle, so the crafts start level with the top of the crafting panel.
	return SNew(SBox)
		.VAlign(VAlign_Top)
		.HeightOverride_Lambda([WeakMiddle]()
		{
			const TSharedPtr<SWidget> Shown = WeakMiddle.Pin();
			return Shown ? FOptionalSize(static_cast<float>(Shown->GetDesiredSize().Y)) : FOptionalSize();
		})
		[
			SNew(SVoxelQueueColumn)
			.World(World)
			.Items(Items)
			.OnHovered(FOnVoxelItemPicked::CreateSP(Keys, &FVoxelItemKeys::PointAtItem))
			.OnUnhovered(FSimpleDelegate::CreateSP(Keys, &FVoxelItemKeys::Leave))
		];
}

void FVoxelInventoryScreen::ShowRecipes(const FString& Item)
{
	Keys->ShowRecipes(Item);
}

bool FVoxelInventoryScreen::HandleKey(const FKey& Key)
{
	return Keys->HandleKey(Key);
}

void FVoxelInventoryScreen::PointAtWorn(uint32 Slot)
{
	Keys->PointAtSlot(Slot, Items.IsValid() ? Items->FindContainer(EContainerKindType::Equipment) : TOptional<uint64>());
}

void FVoxelInventoryScreen::OnOpened(APlayerController& Player)
{
	if (UVoxelItemsSubsystem* ItemsSubsystem = Items.Get())
	{
		ItemsSubsystem->ClearRefusal();
	}
	// Crafting and filling the grid name the workbench while its screen is open.
	if (UVoxelCraftingSubsystem* Crafting = World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr)
	{
		Crafting->SetBench(Bench ? TOptional<uint64>(Bench->Entity) : TOptional<uint64>());
	}
}

void FVoxelInventoryScreen::OnClosed(APlayerController& Player)
{
	// What is left in the crafting grid goes back to the backpack; what does not fit stays in the grid.
	if (UVoxelCraftingSubsystem* Crafting = World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr)
	{
		Crafting->SetBench({});
		Crafting->EmptyGrid();
	}
	Keys->SaveHistory();
}

#undef LOCTEXT_NAMESPACE
