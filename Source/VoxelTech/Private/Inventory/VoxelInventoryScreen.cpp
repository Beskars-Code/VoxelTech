#include "Inventory/VoxelInventoryScreen.h"

#include "Bookmarks/VoxelBookmarksSubsystem.h"
#include "Building/VoxelBuildingComponent.h"
#include "Crafting/SVoxelCraftingPanel.h"
#include "Crafting/SVoxelQueuePanel.h"
#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "History/VoxelHistorySubsystem.h"
#include "Inventory/SVoxelItemBrowser.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Player/VoxelAbilitiesSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelItemSlot.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "UI/Widgets/SVoxelPlayerPreview.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelInventory"

namespace
{
	/** A slot name such as "shirt" as a label: "Shirt". */
	FText SlotLabel(const FString& Slot)
	{
		return FText::FromString(Slot.Left(1).ToUpper() + Slot.RightChop(1).Replace(TEXT("_"), TEXT(" ")));
	}

	/** The belt slot a number key moves a stack to (1 is the first), or INDEX_NONE for any other key. */
	int32 BeltSlotOfKey(const FKey& Key)
	{
		static const FKey Numbers[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Numbers); ++Index)
		{
			if (Key == Numbers[Index])
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}
}

FVoxelInventoryScreen::FVoxelInventoryScreen(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding)
	: World(&InWorld), Items(InWorld.GetSubsystem<UVoxelItemsSubsystem>()), Building(InBuilding)
{
}

FText FVoxelInventoryScreen::GetTitle() const
{
	return LOCTEXT("Title", "Inventory");
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildContent()
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	const TSharedRef<SWidget> Middle = BuildMiddle();
	// The sides share what the middle leaves, so the middle sits in the center of the screen, with the Queue panel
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
					BuildRefusal()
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
			BuildBrowser()
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildLeft()
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	return SNew(SVerticalBox)
		// Room for the world information strip, to come.
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox)
		]
		+ SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(SVoxelPlayerPreview).World(World).Items(Items)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, Gap)
			[
				SNew(STextBlock).Text(LOCTEXT("Turn", "Drag to turn")).TextStyle(&FVoxelTheme::SmallText()).ColorAndOpacity(FVoxelTheme::FaintText())
			]
		]
		// Room for the stat bars across the left side, to come.
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox)
		]
		// On the screen's bottom edge, like the item browser.
		+ SVerticalBox::Slot().AutoHeight()
		[
			BuildEquipment()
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
			.OnUnhovered(FSimpleDelegate::CreateSP(this, &FVoxelInventoryScreen::Leave))
		];
	}
	// Keeps room for a few rows of slots, so the panel does not grow as wearables are added.
	return SNew(SVoxelPanel)
		.Title(LOCTEXT("Equipment", "Equipment"))
		[
			SNew(SBox)
			.HeightOverride(FVoxelTheme::Px(FVoxelTheme::SlotPixels) * FVoxelTheme::EquipmentRows)
			[
				Worn
			]
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildRefusal()
{
	const TWeakObjectPtr<UVoxelItemsSubsystem> WeakItems = Items;
	// Takes no width of its own, so a long refusal wraps instead of widening the middle.
	return SNew(SBox)
		.WidthOverride(0.f)
		[
			SNew(STextBlock)
			.Text_Lambda([WeakItems]() { return WeakItems.IsValid() ? WeakItems->GetLastRefusal() : FText::GetEmpty(); })
			.TextStyle(&FVoxelTheme::BodyText())
			.ColorAndOpacity(FVoxelTheme::RefusalText())
			.AutoWrapText(true)
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildMiddle()
{
	const TOptional<uint64> Grid = Items.IsValid() ? Items->FindContainer(EContainerKindType::CraftingGrid) : TOptional<uint64>();
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))
		[
			SNew(SVoxelCraftingPanel)
			.World(World)
			.Items(Items)
			.OnSlotHovered(FOnVoxelSlotHovered::CreateSP(this, &FVoxelInventoryScreen::PointAtSlot, Grid))
			.OnSlotUnhovered(FOnVoxelSlotHovered::CreateSP(this, &FVoxelInventoryScreen::LeaveSlot))
			.OnOutputHovered(FOnVoxelItemPicked::CreateSP(this, &FVoxelInventoryScreen::PointAtItem))
			.OnOutputUnhovered(FSimpleDelegate::CreateSP(this, &FVoxelInventoryScreen::Leave))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVoxelPanel)
			.Title(LOCTEXT("Backpack", "Backpack"))
			[
				BuildCarried()
			]
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildCarried()
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	const TOptional<uint64> Backpack = Items.IsValid() ? Items->FindContainer(EContainerKindType::Backpack) : TOptional<uint64>();
	const TOptional<uint64> Hotbar = Belt();
	const TWeakObjectPtr<UVoxelBuildingComponent> WeakBuilding = Building;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVoxelSlotGrid)
			.Items(Items)
			.Container(Backpack)
			.Columns(FVoxelTheme::CarryColumns)
			.OnSlotHovered(FOnVoxelSlotHovered::CreateSP(this, &FVoxelInventoryScreen::PointAtSlot, Backpack))
			.OnSlotUnhovered(FOnVoxelSlotHovered::CreateSP(this, &FVoxelInventoryScreen::LeaveSlot))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f, Gap)
		[
			SNew(STextBlock).Text(LOCTEXT("Belt", "Belt")).TextStyle(&FVoxelTheme::TitleText())
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVoxelSlotGrid)
			.Items(Items)
			.Container(Hotbar)
			.Columns(FVoxelTheme::CarryColumns)
			.Numbered(true)
			.Selected_Lambda([WeakBuilding]() { return WeakBuilding.IsValid() ? WeakBuilding->GetSelectedSlot() : INDEX_NONE; })
			.OnSlotHovered(FOnVoxelSlotHovered::CreateSP(this, &FVoxelInventoryScreen::PointAtSlot, Hotbar))
			.OnSlotUnhovered(FOnVoxelSlotHovered::CreateSP(this, &FVoxelInventoryScreen::LeaveSlot))
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildQueue(const TSharedRef<SWidget>& Middle)
{
	const TWeakPtr<SWidget> WeakMiddle = Middle;
	// As tall as the middle, from the top of Crafting to the bottom of Backpack.
	return SNew(SBox)
		.WidthOverride(FVoxelTheme::Px(FVoxelTheme::QueuePanelWidthPixels))
		.HeightOverride_Lambda([WeakMiddle]()
		{
			const TSharedPtr<SWidget> Shown = WeakMiddle.Pin();
			return Shown ? FOptionalSize(static_cast<float>(Shown->GetDesiredSize().Y)) : FOptionalSize();
		})
		[
			SNew(SVoxelQueuePanel)
			.World(World)
			.Items(Items)
			.OnHovered(FOnVoxelItemPicked::CreateSP(this, &FVoxelInventoryScreen::PointAtItem))
			.OnUnhovered(FSimpleDelegate::CreateSP(this, &FVoxelInventoryScreen::Leave))
		];
}

TSharedRef<SWidget> FVoxelInventoryScreen::BuildBrowser()
{
	return SAssignNew(Browser, SVoxelItemBrowser)
		.World(World)
		.Items(Items)
		.OnClicked(FOnVoxelItemPicked::CreateSP(this, &FVoxelInventoryScreen::Pick))
		.OnHovered(FOnVoxelItemPicked::CreateSP(this, &FVoxelInventoryScreen::PointAtItem))
		.OnUnhovered(FSimpleDelegate::CreateSP(this, &FVoxelInventoryScreen::Leave));
}

void FVoxelInventoryScreen::ShowRecipes(const FString& Item)
{
	if (Browser)
	{
		Browser->ShowRecipes(Item, EVoxelRecipeView::Recipes);
	}
}

bool FVoxelInventoryScreen::HandleKey(const FKey& Key)
{
	// Showing recipes or moving stacks would rebuild or change the slots under a stack being dragged.
	if (FSlateApplication::Get().IsDragDropping())
	{
		return false;
	}
	if (Key == EKeys::A)
	{
		ToggleBookmark();
		return true;
	}
	const int32 BeltSlot = BeltSlotOfKey(Key);
	if (BeltSlot != INDEX_NONE)
	{
		MoveToBelt(static_cast<uint32>(BeltSlot));
		return true;
	}
	return ShowRecipesOf(Key);
}

bool FVoxelInventoryScreen::ShowRecipesOf(const FKey& Key)
{
	const FString Item = PointedItem();
	const bool bRecipes = Key == EKeys::R;
	if (Item.IsEmpty() || !(bRecipes || Key == EKeys::U))
	{
		return false;
	}
	LookUp(Item, bRecipes ? EVoxelRecipeView::Recipes : EVoxelRecipeView::Uses);
	return true;
}

void FVoxelInventoryScreen::LookUp(const FString& Item, EVoxelRecipeView Mode)
{
	if (UVoxelHistorySubsystem* History = UVoxelHistorySubsystem::Of(World.Get()))
	{
		History->Remember(Item);
	}
	Browser->ShowRecipes(Item, Mode);
}

void FVoxelInventoryScreen::PointAtSlot(uint32 Slot, TOptional<uint64> Container)
{
	UnderPointer = FPointed{FString(), Container, Slot};
}

void FVoxelInventoryScreen::PointAtWorn(uint32 Slot)
{
	PointAtSlot(Slot, Items.IsValid() ? Items->FindContainer(EContainerKindType::Equipment) : TOptional<uint64>());
}

void FVoxelInventoryScreen::PointAtItem(const FString& Item)
{
	UnderPointer = FPointed{Item};
}

void FVoxelInventoryScreen::LeaveSlot(uint32 Slot)
{
	Leave();
}

void FVoxelInventoryScreen::Leave()
{
	UnderPointer.Reset();
}

FString FVoxelInventoryScreen::PointedItem() const
{
	if (!UnderPointer || !UnderPointer->Container)
	{
		return UnderPointer ? UnderPointer->Item : FString();
	}
	const FItemStackType* Stack = Items.IsValid() ? Items->StackAt(*UnderPointer->Container, UnderPointer->Slot) : nullptr;
	return Stack ? Stack->Item : FString();
}

TOptional<uint64> FVoxelInventoryScreen::Belt() const
{
	return Items.IsValid() ? Items->FindContainer(EContainerKindType::Hotbar) : TOptional<uint64>();
}

void FVoxelInventoryScreen::MoveToBelt(uint32 BeltSlot)
{
	const FPointed From = UnderPointer.Get(FPointed());
	const TOptional<uint64> Hotbar = Belt();
	const bool bAlreadyThere = From.Container == Hotbar && From.Slot == BeltSlot;
	if (From.Container && Hotbar && !bAlreadyThere && Items->StackAt(*From.Container, From.Slot))
	{
		Items->MoveStack(*From.Container, From.Slot, *Hotbar, BeltSlot);
	}
}

void FVoxelInventoryScreen::Pick(const FString& Item)
{
	const bool bCreative = World.IsValid() && World->GetSubsystem<UVoxelAbilitiesSubsystem>()->IsCreative();
	if (!bCreative)
	{
		LookUp(Item, EVoxelRecipeView::Recipes);
		return;
	}
	if (Items.IsValid())
	{
		Items->CreativeTake(Item, static_cast<uint32>(Building.IsValid() ? Building->GetSelectedSlot() : 0));
	}
}

void FVoxelInventoryScreen::ToggleBookmark()
{
	const FString Item = PointedItem();
	if (World.IsValid() && !Item.IsEmpty())
	{
		World->GetSubsystem<UVoxelBookmarksSubsystem>()->Toggle(EBookmarkKindType::Item, Item);
	}
}

void FVoxelInventoryScreen::OnOpened(APlayerController& Player)
{
	if (UVoxelItemsSubsystem* ItemsSubsystem = Items.Get())
	{
		ItemsSubsystem->ClearRefusal();
	}
}

void FVoxelInventoryScreen::OnClosed(APlayerController& Player)
{
	// What is left in the crafting grid goes back to the backpack; what does not fit stays in the grid.
	if (UVoxelCraftingSubsystem* Crafting = World.IsValid() ? World->GetSubsystem<UVoxelCraftingSubsystem>() : nullptr)
	{
		Crafting->EmptyGrid();
	}
	if (UVoxelHistorySubsystem* History = UVoxelHistorySubsystem::Of(World.Get()))
	{
		History->Save();
	}
}

#undef LOCTEXT_NAMESPACE
