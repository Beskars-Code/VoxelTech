#include "Hud/Look/VoxelLookMode.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"

FVoxelLookInfo FVoxelLookInfo::OfBlock(UWorld& World, const FVoxelLookBlock& Block)
{
	const FVoxelGameplayCore* Core = World.GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	UVoxelItemsSubsystem* Items = World.GetSubsystem<UVoxelItemsSubsystem>();
	// A block's item has its variant's ID and name.
	const FString Item = Core ? Core->Variant(Block.Number) : FString();
	FVoxelLookInfo Info;
	Info.Picture = Items ? Items->ItemIcon(Item) : nullptr;
	Info.Title = Items ? Items->ItemName(Item) : FText::FromString(Item);
	return Info;
}
