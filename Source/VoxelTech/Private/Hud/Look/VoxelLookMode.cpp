#include "Hud/Look/VoxelLookMode.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"
#include "ModuleBindings/Tables/CreatureTable.g.h"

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

FVoxelLookInfo FVoxelLookInfo::OfCreature(UWorld& World, const FVoxelLookCreature& Creature)
{
	FVoxelLookInfo Info;
	const FVoxelGameplayCore* Core = World.GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const UVoxelConnectionSubsystem* Connection = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
	if (!Core || !Db)
	{
		return Info;
	}
	const FCreatureType Row = Db->Db->Creature->Id->Find(Creature.Id);
	const TOptional<uint32> Entity = Core->EntityIndex(Row.Entity);
	Info.Title = FText::FromString(Entity ? Core->EntityName(*Entity) : Row.Entity);
	return Info;
}
