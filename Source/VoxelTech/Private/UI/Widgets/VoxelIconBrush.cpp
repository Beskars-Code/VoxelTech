#include "UI/Widgets/VoxelIconBrush.h"

#include "Engine/Texture2D.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelIconsSubsystem.h"
#include "UI/VoxelTheme.h"

const FSlateBrush* FVoxelIconBrush::Show(UVoxelItemsSubsystem* Items, const FString& Item, float Size)
{
	Brush.ImageSize = FVector2D(Size);
	return Show(Item, [Items, &Item]() { return Items ? Items->ItemIcon(Item) : nullptr; });
}

const FSlateBrush* FVoxelIconBrush::Show(UVoxelIconsSubsystem* Icons, const FString& Icon)
{
	return Show(Icons, Icon, FVoxelTheme::Scale);
}

const FSlateBrush* FVoxelIconBrush::Show(UVoxelIconsSubsystem* Icons, const FString& Icon, float PixelScale)
{
	const FSlateBrush* Result = Show(Icon, [Icons, &Icon]() { return Icons ? Icons->Icon(Icon) : nullptr; });
	if (const UTexture2D* Texture = Cast<UTexture2D>(Brush.GetResourceObject()))
	{
		Brush.ImageSize = FVector2D(Texture->GetSizeX() * PixelScale, Texture->GetSizeY() * PixelScale);
	}
	return Result;
}

const FSlateBrush* FVoxelIconBrush::Show(const FString& Id, TFunctionRef<UTexture2D*()> Find)
{
	if (Id != Shown)
	{
		UTexture2D* Texture = Id.IsEmpty() ? nullptr : Find();
		Brush.SetResourceObject(Texture);
		// Remembered only once found, so an icon asked for before the game's data arrived is looked up again.
		Shown = Texture ? Id : FString();
	}
	return Brush.GetResourceObject() ? &Brush : FCoreStyle::Get().GetBrush("NoBrush");
}
