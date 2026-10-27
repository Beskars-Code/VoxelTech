#include "Hud/Look/VoxelLookDebug.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "ModuleBindings/Tables/CreatureRouteTable.g.h"
#include "ModuleBindings/Tables/CreatureTable.g.h"
#include "ModuleBindings/Tables/WorldItemTable.g.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelTagText.h"
#include "UI/VoxelTheme.h"
#include "UObject/Class.h"
#include "Weather/VoxelWeatherCore.h"
#include "Weather/VoxelWeatherSubsystem.h"

namespace
{
	constexpr int32 Side = FVoxelTerrainCore::SectionBlocks;

	FText Line(const FString& Text)
	{
		return FText::FromString(Text);
	}

	FString Numbers(const FIntVector& Value)
	{
		return FString::Printf(TEXT("%d %d %d"), Value.X, Value.Y, Value.Z);
	}

	/** The chunk (x, z) or section level (y) a block coordinate falls in, rounding down below zero too. */
	int32 SectionOf(int32 Block)
	{
		return FMath::FloorToInt32(static_cast<double>(Block) / Side);
	}

	FText VariantLine(const FVoxelGameplayCore& Core, uint16 Number, const FVoxelBlockState& State)
	{
		const FString FacingName = StaticEnum<EFacingType>()->GetNameStringByValue(static_cast<int64>(State.Facing));
		// Only a later cell of a block taking several (a tall torch's upper half) names its part.
		const FString PartWords = State.Part == 0 ? FString() : FString::Printf(TEXT(", part %d"), static_cast<int32>(State.Part));
		return Line(FString::Printf(TEXT("%s #%d, facing %s%s"), *Core.Variant(Number), static_cast<int32>(Number), *FacingName, *PartWords));
	}

	/** Every block tag holding the variant, "#c:ores/iron, #c:ores". */
	FText TagsLine(const FVoxelGameplayCore& Core, uint16 Number)
	{
		const FString Ids = VoxelTagText::Ids(Core.TagsHolding(EVoxelTagKind::Block, Core.Variant(Number)));
		return Line(Ids.IsEmpty() ? TEXT("No tags") : Ids);
	}

	FText PlaceLine(const FVoxelLookBlock& Target)
	{
		return Line(FString::Printf(TEXT("At %s, face %s"), *Numbers(Target.Block), *Numbers(Target.Face)));
	}

	FText SectionLine(const FIntVector& Block)
	{
		const FIntVector Section(SectionOf(Block.X), SectionOf(Block.Y), SectionOf(Block.Z));
		const FIntVector Cell = Block - Section * Side;
		return Line(FString::Printf(TEXT("Chunk %d %d, section %d, cell %s"), Section.X, Section.Z, Section.Y, *Numbers(Cell)));
	}

	FText LightLine(const FVoxelCellLight& Light)
	{
		return Line(FString::Printf(TEXT("Sky %s, block light %d"), Light.bOpenSky ? TEXT("open") : TEXT("covered"), Light.Block));
	}

	FText BiomeLine(UWorld& World, const FVoxelGameplayCore& Core, const FIntVector& Block)
	{
		const UVoxelWeatherSubsystem* Weather = World.GetSubsystem<UVoxelWeatherSubsystem>();
		const UVoxelTerrainSubsystem* Terrain = World.GetSubsystem<UVoxelTerrainSubsystem>();
		const TOptional<FVoxelWeatherPlace> Place = Weather ? Weather->GetPlace(Block.X, Block.Z) : TOptional<FVoxelWeatherPlace>();
		const FString Name = Place && Terrain ? Core.BiomeName(Terrain->GetWorldType(), Place->Biome) : FString();
		return Line(FString::Printf(TEXT("Biome %s"), Name.IsEmpty() ? TEXT("unknown") : *Name));
	}

	FText BreakLine(const FVoxelGameplayCore& Core, uint16 Number)
	{
		const float Seconds = Core.BreakSeconds(Number, FString());
		return Seconds < 0.f ? Line(TEXT("Never breaks")) : Line(FString::Printf(TEXT("Breaks in %s s by hand"), *FString::SanitizeFloat(Seconds)));
	}

	/** "Harvest pickaxe level 1", "Harvest axe level 0" (it only breaks faster) or "Harvest any tool". */
	FText HarvestLine(const FVoxelGameplayCore& Core, uint16 Number)
	{
		const TOptional<FVoxelBlockUse> Use = Core.BlockUse(Number);
		if (!Use || Use->HarvestTool.IsEmpty())
		{
			return Line(TEXT("Harvest any tool"));
		}
		return Line(FString::Printf(TEXT("Harvest %s level %d"), *Use->HarvestTool, Use->HarvestLevel));
	}

	FText EditedLine(bool bEdited)
	{
		return Line(bEdited ? TEXT("Section edited by players") : TEXT("Section as generated"));
	}
}

FVoxelLookInfo FVoxelLookDebug::Describe(UWorld& World, const FVoxelLookBlock& Target) const
{
	FVoxelLookInfo Info = FVoxelLookInfo::OfBlock(World, Target);
	const FVoxelGameplayCore* Core = World.GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const UVoxelTerrainSubsystem* Terrain = World.GetSubsystem<UVoxelTerrainSubsystem>();
	if (!Core || !Terrain)
	{
		return Info;
	}
	const FVoxelBlockState State = Terrain->ReadBlockState(Target.Block);
	Info.Lines = {
		VariantLine(*Core, Target.Number, State),
		TagsLine(*Core, Target.Number),
		PlaceLine(Target),
		SectionLine(Target.Block),
		// The light where the aim enters the block: the face's cell, or the block itself when the eye is inside it.
		LightLine(Terrain->ReadLight(Target.Block + Target.Face)),
		BiomeLine(World, *Core, Target.Block),
		BreakLine(*Core, Target.Number),
		HarvestLine(*Core, Target.Number),
	};
	if (State.bEdited)
	{
		Info.Lines.Add(EditedLine(*State.bEdited));
	}
	return Info;
}

FVoxelLookInfo FVoxelLookDebug::Describe(UWorld& World, const FVoxelLookCreature& Creature) const
{
	FVoxelLookInfo Info = FVoxelLookInfo::OfCreature(World, Creature);
	const UVoxelConnectionSubsystem* Connection = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
	if (!Db)
	{
		return Info;
	}
	const FCreatureType Row = Db->Db->Creature->Id->Find(Creature.Id);
	const FCreatureRouteType Route = Db->Db->CreatureRoute->CreatureId->Find(Creature.Id);
	const FString Gait = StaticEnum<ERouteGaitType>()->GetNameStringByValue(static_cast<int64>(Route.Gait));
	TArray<FString> Doing;
	if (Route.Actions & EVoxelAction::Eat)
	{
		Doing.Add(TEXT("eats"));
	}
	if (Route.Actions & EVoxelAction::Sit)
	{
		Doing.Add(TEXT("sits"));
	}
	if (Route.Watching.IsSet())
	{
		Doing.Add(TEXT("watches a player"));
	}
	if (Route.Dying)
	{
		Doing.Add(TEXT("dying"));
	}
	Info.Lines = {
		Line(FString::Printf(TEXT("#%llu %s, number %u"), Row.Id, *Row.Entity, Row.Seed)),
		Line(FString::Join(Row.Look, TEXT(", "))),
		Line(FString::Printf(TEXT("%s through %d points at %.1f blocks/s"), *Gait, Route.Points.Num(), Route.Speed)),
		Line(FString::Printf(TEXT("Born at %.0f %.0f %.0f"), Row.X, Row.Y, Row.Z)),
		Line(Doing.IsEmpty() ? TEXT("Then stands") : FString::Printf(TEXT("Then %s"), *FString::Join(Doing, TEXT(", ")))),
		Line(FString::Printf(TEXT("Bit %u times, hurt %u times"), Route.Bites, Route.Hurts)),
	};
	return Info;
}

FVoxelLookInfo FVoxelLookDebug::Describe(UWorld& World, const FVoxelLookPile& Pile) const
{
	FVoxelLookInfo Info = FVoxelLookInfo::OfPile(World, Pile);
	const UVoxelConnectionSubsystem* Connection = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
	if (!Db)
	{
		return Info;
	}
	const FWorldItemType Row = Db->Db->WorldItem->Id->Find(Pile.Id);
	Info.Lines.Append({
		Line(FString::Printf(TEXT("Wear %u"), Row.Wear)),
		Line(FString::Printf(TEXT("#%llu %s at %.2f %.2f %.2f"), Row.Id, *Row.Item, Row.X, Row.Y, Row.Z)),
	});
	return Info;
}

float FVoxelLookDebug::RefreshSeconds() const
{
	return FVoxelTheme::LookRefreshSeconds;
}
