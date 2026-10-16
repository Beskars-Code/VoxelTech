#pragma once

#include "CoreMinimal.h"
#include "ModuleBindings/Types/CraftJobType.g.h"
#include "UI/Widgets/SVoxelItemEntry.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class UVoxelCraftingSubsystem;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The inventory's Queue panel, beside the middle column: every queued craft in order, each with what it makes,
 * its name and how many it still makes, and a button to cancel it (the server refunds what was not made); the
 * first, being made, with its progress. Built again whenever the queue changes.
 */
class VOXELTECH_API SVoxelQueuePanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelQueuePanel) {}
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

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	FOnVoxelItemPicked OnHovered;
	FSimpleDelegate OnUnhovered;
	TSharedPtr<SVerticalBox> Jobs;
};
