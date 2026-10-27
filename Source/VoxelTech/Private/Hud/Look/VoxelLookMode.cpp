#include "Hud/Look/VoxelLookMode.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"
#include "ModuleBindings/Tables/CreatureTable.g.h"
#include "ModuleBindings/Tables/WorldItemTable.g.h"

#define LOCTEXT_NAMESPACE "VoxelLook"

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

FVoxelLookInfo FVoxelLookInfo::OfPile(UWorld& World, const FVoxelLookPile& Pile)
{
	FVoxelLookInfo Info;
	const UVoxelConnectionSubsystem* Connection = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
	UVoxelItemsSubsystem* Items = World.GetSubsystem<UVoxelItemsSubsystem>();
	if (!Db || !Items)
	{
		return Info;
	}
	// A pile holds any number, so its count reads in full, with thousands apart.
	const FWorldItemType Row = Db->Db->WorldItem->Id->Find(Pile.Id);
	Info.Picture = Items->ItemIcon(Row.Item);
	Info.Title = Items->ItemName(Row.Item);
	Info.Lines.Add(FText::Format(LOCTEXT("PileCount", "x {0}"), FText::AsNumber(Row.Count)));
	return Info;
}

#undef LOCTEXT_NAMESPACE
