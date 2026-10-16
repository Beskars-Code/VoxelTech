#pragma once

#include "CoreMinimal.h"
#include "Widgets/SToolTip.h"

class UVoxelItemsSubsystem;

/**
 * An item's tooltip in the theme: a small pane of glass with raised edges saying what the item is (its name,
 * kind, stack size and how many the player carries) and the keys that work on it (R recipes, U uses,
 * A bookmark). It shows nothing while there is no item, such as over an empty slot.
 */
class VOXELTECH_API SVoxelTooltip : public SToolTip
{
public:
	SLATE_BEGIN_ARGS(SVoxelTooltip) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_ATTRIBUTE(FString, Item)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool IsEmpty() const override;

private:
	FText Name() const;
	/** "Block · stacks to 64 · you carry 16". */
	FText Details() const;

	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TAttribute<FString> Item;
};
