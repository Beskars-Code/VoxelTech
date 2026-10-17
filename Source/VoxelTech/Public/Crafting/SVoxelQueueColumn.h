#pragma once

#include "CoreMinimal.h"
#include "ModuleBindings/Types/CraftJobType.g.h"
#include "UI/Widgets/Items/SVoxelItemEntry.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class UVoxelCraftingSubsystem;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The inventory's craft queue, like Rust's: a column of slots beside the middle column, one per queued craft in
 * order, each showing what it makes and how many it still makes; the first, being made, with a thin progress bar
 * under it. A click cancels a craft (the server refunds what was not made). Nothing shows while nothing is queued.
 * Built again whenever the queue changes, so the crafts below move up when the first one is done.
 */
class VOXELTECH_API SVoxelQueueColumn : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelQueueColumn) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		/** The pointer came over a queued craft's item. */
		SLATE_EVENT(FOnVoxelItemPicked, OnHovered)
		SLATE_EVENT(FSimpleDelegate, OnUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	void Fill();
	TSharedRef<SWidget> MakeJob(const UVoxelCraftingSubsystem& Crafting, const FCraftJobType& Job, bool bFirst) const;
	UVoxelCraftingSubsystem* Crafting() const;
	/** How far the craft being made is, from 0 to 1. */
	float Done() const;
	void Cancel(uint64 Job) const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	FOnVoxelItemPicked OnHovered;
	FSimpleDelegate OnUnhovered;
	TSharedPtr<SVerticalBox> Jobs;
};
