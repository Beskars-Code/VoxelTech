#include "UI/Widgets/VoxelItemIconBrush.h"

#include "Engine/Texture2D.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"

const FSlateBrush* FVoxelItemIconBrush::Show(UVoxelItemsSubsystem* Items, const FString& InItem, float Size)
{
	Brush.ImageSize = FVector2D(Size);
	if (InItem != Item)
	{
		UTexture2D* Icon = InItem.IsEmpty() || !Items ? nullptr : Items->ItemIcon(InItem);
		Brush.SetResourceObject(Icon);
		// Remembered only once drawn, so an item asked for before the game's data arrived is looked up again.
		Item = Icon ? InItem : FString();
	}
	return Brush.GetResourceObject() ? &Brush : FCoreStyle::Get().GetBrush("NoBrush");
}
