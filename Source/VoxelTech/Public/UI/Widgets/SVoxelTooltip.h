#pragma once

#include "CoreMinimal.h"
#include "Widgets/SToolTip.h"

class UVoxelItemsSubsystem;

/**
 * The game's tooltip: a small pane of glass with raised edges. For an item it says what the item is (its name,
 * kind, stack size and how many the player carries) and the keys that work on it (R recipes, U uses,
 * A bookmark); otherwise it shows its text, such as a stat's name. It shows nothing while it has neither, such
 * as over an empty slot.
 */
class VOXELTECH_API SVoxelTooltip : public SToolTip
{
public:
	SLATE_BEGIN_ARGS(SVoxelTooltip) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_ATTRIBUTE(FString, Item)
		/** Shown instead while there is no item. */
		SLATE_ATTRIBUTE(FText, Text)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool IsEmpty() const override;

private:
	FText Name() const;
	/** "Block · stacks to 64 · you carry 16". */
	FText Details() const;

	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TAttribute<FString> Item;
	TAttribute<FText> Text;
};
