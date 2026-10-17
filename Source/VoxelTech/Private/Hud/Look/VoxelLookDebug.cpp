#include "Hud/Look/VoxelLookDebug.h"

#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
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

	FText BreakLine(const FVoxelBlockInfo& Block)
	{
		return Block.Hardness < 0.f ? Line(TEXT("Never breaks")) : Line(FString::Printf(TEXT("Breaks in %s s by hand"), *FString::SanitizeFloat(Block.Hardness)));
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
		PlaceLine(Target),
		SectionLine(Target.Block),
		// The light where the aim enters the block: the face's cell, or the block itself when the eye is inside it.
		LightLine(Terrain->ReadLight(Target.Block + Target.Face)),
		BiomeLine(World, *Core, Target.Block),
		BreakLine(Core->Block(Target.Number)),
	};
	if (State.bEdited)
	{
		Info.Lines.Add(EditedLine(*State.bEdited));
	}
	return Info;
}

float FVoxelLookDebug::RefreshSeconds() const
{
	return FVoxelTheme::LookRefreshSeconds;
}
