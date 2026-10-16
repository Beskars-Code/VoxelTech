#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"

class UTexture2D;
class UVoxelIconsSubsystem;
class UVoxelItemsSubsystem;

/**
 * A brush showing an icon that may change, such as the item in a slot or the weather's: it looks the texture up
 * only when the icon asked for changes, or until one was found (one asked for before the game's data arrived).
 */
class VOXELTECH_API FVoxelIconBrush
{
public:
	/** The brush showing that item's icon at Size Slate units, or no brush for no item (an empty slot). */
	const FSlateBrush* Show(UVoxelItemsSubsystem* Items, const FString& Item, float Size);
	/**
	 * The brush showing that icon of definitions/icons (such as "voxeltech:sun"), or no brush for none. It is as wide and
	 * tall as the icon in GUI pixels (one per icon pixel), so any icon draws at the theme's whole-number scale and stays crisp.
	 */
	const FSlateBrush* Show(UVoxelIconsSubsystem* Icons, const FString& Icon);
	/** The same, each icon pixel PixelScale Slate units wide (a whole number keeps it crisp), for icons smaller than the theme's scale. */
	const FSlateBrush* Show(UVoxelIconsSubsystem* Icons, const FString& Icon, float PixelScale);

private:
	const FSlateBrush* Show(const FString& Id, TFunctionRef<UTexture2D*()> Find);

	FSlateBrush Brush;
	/** What the brush shows, set once its texture was found. */
	FString Shown;
};
