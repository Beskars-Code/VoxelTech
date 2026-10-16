#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"

class UVoxelItemsSubsystem;

/** A brush showing an item's icon, which follows the item it is asked for: the picture in a slot or an entry. */
class VOXELTECH_API FVoxelItemIconBrush
{
public:
	/** The brush showing that item's icon at Size Slate units, or no brush for no item (an empty slot). */
	const FSlateBrush* Show(UVoxelItemsSubsystem* Items, const FString& InItem, float Size);

private:
	FSlateBrush Brush;
	/** The item whose icon the brush shows, set once one was found, so the icon is looked up only when the item changes. */
	FString Item;
};
