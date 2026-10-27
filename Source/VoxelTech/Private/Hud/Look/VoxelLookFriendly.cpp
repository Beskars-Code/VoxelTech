#include "Hud/Look/VoxelLookFriendly.h"

#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "UI/VoxelTagText.h"

FVoxelLookInfo FVoxelLookFriendly::Describe(UWorld& World, const FVoxelLookBlock& Block) const
{
	FVoxelLookInfo Info = FVoxelLookInfo::OfBlock(World, Block);
	const FVoxelGameplayCore* Core = World.GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Core)
	{
		return Info;
	}
	// Block tags hold variants; only the named ones mean something to players ("Ores"), and one named like the
	// block itself ("Iron Ore" on iron ore) would only repeat the title.
	const FString Title = Info.Title.ToString();
	const TArray<FVoxelTag> Tags = Core->TagsHolding(EVoxelTagKind::Block, Core->Variant(Block.Number))
		.FilterByPredicate([&Title](const FVoxelTag& Tag) { return Tag.Name != Title; });
	const FString Names = VoxelTagText::Names(Tags);
	if (!Names.IsEmpty())
	{
		Info.Lines.Add(FText::FromString(Names));
	}
	return Info;
}

FVoxelLookInfo FVoxelLookFriendly::Describe(UWorld& World, const FVoxelLookCreature& Creature) const
{
	return FVoxelLookInfo::OfCreature(World, Creature);
}

FVoxelLookInfo FVoxelLookFriendly::Describe(UWorld& World, const FVoxelLookPile& Pile) const
{
	return FVoxelLookInfo::OfPile(World, Pile);
}
