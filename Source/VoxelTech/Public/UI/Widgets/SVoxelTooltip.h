#pragma once

#include "CoreMinimal.h"
#include "Widgets/SToolTip.h"

class UVoxelItemsSubsystem;

class FVoxelGameplayCore;
struct FVoxelItemInfo;

/**
 * The game's tooltip: a small pane of glass with raised edges. For an item it says what the item is (its name,
 * kind, stack size and how many the player carries; a tool's harvest level, speed, damage and durability left; how
 * long a fuel burns) and the keys that work on it (R recipes, U uses, A bookmark); while Shift is held it adds the
 * item's tags (voxel.Ui.TooltipInfo: their names, or its ID and every tag for debugging). Otherwise it shows its
 * text, such as a stat's name. It shows nothing while it has neither, such as over an empty slot.
 */
class VOXELTECH_API SVoxelTooltip : public SToolTip
{
public:
	SLATE_BEGIN_ARGS(SVoxelTooltip) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_ATTRIBUTE(FString, Item)
		/** The uses a slot's tool has spent (its stack's wear); 0, a new tool, for an item not in a slot. */
		SLATE_ATTRIBUTE(uint32, Wear)
		/** Shown instead while there is no item. */
		SLATE_ATTRIBUTE(FText, Text)
		/** The item tag a recipe's slot takes any item of (such as "c:planks"), its items cycling through Item; said under the name. */
		SLATE_ARGUMENT(FString, AnyOf)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool IsEmpty() const override;

private:
	const FVoxelGameplayCore* Core() const;
	FText Name() const;
	/** Writes both versions of the tag line for the tag a slot takes any item of, or none for an empty AnyOf. */
	void WriteTagLine(const FString& AnyOf);
	/** "Any Planks", or "#c:planks" for debugging; empty when the slot takes one item. */
	const FText& TagLine() const;
	/** "Block · stacks to 64 · you carry 16", then a tool's or a fuel's lines. */
	FText Details() const;
	/** "stacks to 64" in the player's own slots (a chest or a machine may hold another, vt_slot_limit), or "one per slot". */
	FText Stacks(const FString& Shown, const FVoxelItemInfo& Info) const;
	/** What Shift shows: the item's tag names, or its ID and every tag for debugging; empty when there is nothing to show. */
	const FText& ShiftDetails() const;
	/** Writes the shown item's tags into the Shift texts when the item changed (a tag slot cycling, a slot's stack changing). */
	void ReadTags() const;

	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TAttribute<FString> Item;
	TAttribute<uint32> Wear;
	TAttribute<FText> Text;
	/** The tag line, written once: AnyOf never changes. */
	FText AnyOfFriendly;
	FText AnyOfDebug;
	/** The Shift texts of the item they were written for, so a frame only rereads them when the item changed. */
	mutable FString TaggedItem;
	mutable FText TagsFriendly;
	mutable FText TagsDebug;
};
