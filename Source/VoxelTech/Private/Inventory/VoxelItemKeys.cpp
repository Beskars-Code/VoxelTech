#include "Inventory/VoxelItemKeys.h"

#include "Bookmarks/VoxelBookmarksSubsystem.h"
#include "Building/VoxelBuildingComponent.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "History/VoxelHistorySubsystem.h"
#include "Inventory/SVoxelItemBrowser.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Player/VoxelAbilitiesSubsystem.h"

namespace
{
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

FVoxelItemKeys::FVoxelItemKeys(UWorld& InWorld, TWeakObjectPtr<UVoxelBuildingComponent> InBuilding)
	: World(&InWorld), Items(InWorld.GetSubsystem<UVoxelItemsSubsystem>()), Building(InBuilding)
{
}

TSharedRef<SWidget> FVoxelItemKeys::BuildBrowser()
{
	return SAssignNew(Browser, SVoxelItemBrowser)
		.World(World)
		.Items(Items)
		.OnClicked(FOnVoxelItemPicked::CreateSP(this, &FVoxelItemKeys::Pick))
		.OnHovered(FOnVoxelItemPicked::CreateSP(this, &FVoxelItemKeys::PointAtItem))
		.OnUnhovered(FSimpleDelegate::CreateSP(this, &FVoxelItemKeys::Leave));
}

void FVoxelItemKeys::ShowRecipes(const FString& Item)
{
	if (Browser)
	{
		Browser->ShowRecipes(Item, EVoxelRecipeView::Recipes);
	}
}

bool FVoxelItemKeys::HandleKey(const FKey& Key)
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

bool FVoxelItemKeys::ShowRecipesOf(const FKey& Key)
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

void FVoxelItemKeys::LookUp(const FString& Item, EVoxelRecipeView Mode)
{
	if (UVoxelHistorySubsystem* History = UVoxelHistorySubsystem::Of(World.Get()))
	{
		History->Remember(Item);
	}
	if (Browser)
	{
		Browser->ShowRecipes(Item, Mode);
	}
}

void FVoxelItemKeys::PointAtSlot(uint32 Slot, TOptional<uint64> Container)
{
	UnderPointer = FPointed{FString(), Container, Slot};
}

void FVoxelItemKeys::PointAtCarried(uint64 Container, uint32 Slot)
{
	PointAtSlot(Slot, Container);
}

void FVoxelItemKeys::PointAtItem(const FString& Item)
{
	UnderPointer = FPointed{Item};
}

void FVoxelItemKeys::LeaveSlot(uint32 Slot)
{
	Leave();
}

void FVoxelItemKeys::Leave()
{
	UnderPointer.Reset();
}

FString FVoxelItemKeys::PointedItem() const
{
	if (!UnderPointer || !UnderPointer->Container)
	{
		return UnderPointer ? UnderPointer->Item : FString();
	}
	const FItemStackType* Stack = Items.IsValid() ? Items->StackAt(*UnderPointer->Container, UnderPointer->Slot) : nullptr;
	return Stack ? Stack->Item : FString();
}

void FVoxelItemKeys::MoveToBelt(uint32 BeltSlot)
{
	const FPointed From = UnderPointer.Get(FPointed());
	const TOptional<uint64> Hotbar = Belt();
	const bool bAlreadyThere = From.Container == Hotbar && From.Slot == BeltSlot;
	if (From.Container && Hotbar && !bAlreadyThere && Items->StackAt(*From.Container, From.Slot))
	{
		Items->MoveStack(*From.Container, From.Slot, *Hotbar, BeltSlot);
	}
}

TOptional<uint64> FVoxelItemKeys::Belt() const
{
	return Items.IsValid() ? Items->FindContainer(EContainerKindType::Hotbar) : TOptional<uint64>();
}

void FVoxelItemKeys::Pick(const FString& Item)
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

void FVoxelItemKeys::ToggleBookmark()
{
	const FString Item = PointedItem();
	if (World.IsValid() && !Item.IsEmpty())
	{
		World->GetSubsystem<UVoxelBookmarksSubsystem>()->Toggle(EBookmarkKindType::Item, Item);
	}
}

void FVoxelItemKeys::SaveHistory() const
{
	if (UVoxelHistorySubsystem* History = UVoxelHistorySubsystem::Of(World.Get()))
	{
		History->Save();
	}
}
