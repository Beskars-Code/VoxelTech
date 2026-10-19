#include "Horizon/Tiles/VoxelHorizonEdits.h"

#include "Hash/CityHash.h"

namespace
{
	constexpr int64 ChunkBlocks = 15;
	constexpr uint8 MaxLevel = 13;

	/** Blocks [Low, High) east or south that a tile's square and one cell around it cover. */
	void Span(const FVoxelHorizonTileKey& Key, int32 Coordinate, int64& Low, int64& High)
	{
		const int64 Cell = int64(1) << Key.Level;
		Low = Coordinate * Key.Side() - Cell;
		High = (Coordinate + 1) * Key.Side() + Cell;
	}

	bool Overlaps(int64 Low, int64 High, int32 Chunk)
	{
		return Chunk * ChunkBlocks < High && (Chunk + 1) * ChunkBlocks > Low;
	}

	/** The order sections hash in: by chunk column, then level. */
	bool Precedes(const FVoxelHorizonEditedSectionRef& A, const FVoxelHorizonEditedSectionRef& B)
	{
		if (A->Chunk.X != B->Chunk.X) { return A->Chunk.X < B->Chunk.X; }
		if (A->Chunk.Y != B->Chunk.Y) { return A->Chunk.Y < B->Chunk.Y; }
		return A->Level < B->Level;
	}

	/** A hash of the sections in their order, never 0. */
	uint64 HashOf(const TArray<FVoxelHorizonEditedSectionRef>& Sections)
	{
		uint64 Hash = 0;
		for (const FVoxelHorizonEditedSectionRef& Section : Sections)
		{
			Hash = CityHash128to64({Hash, Section->Hash ^ (uint64(uint32(Section->Chunk.X)) << 32 | uint32(Section->Chunk.Y)) ^ uint64(Section->Level) << 56});
			Hash = Hash ? Hash : 1;
		}
		return Hash;
	}
}

void FVoxelHorizonEdits::Set(FVoxelHorizonEditedSectionRef Section)
{
	ByChunk.FindOrAdd(Section->Chunk).Add(Section->Level, Section);
}

void FVoxelHorizonEdits::Remove(const FIntPoint& Chunk, int32 Level)
{
	auto* Levels = ByChunk.Find(Chunk);
	if (!Levels) { return; }
	Levels->Remove(Level);
	if (Levels->IsEmpty()) { ByChunk.Remove(Chunk); }
}

TArray<FVoxelHorizonEditedSectionRef> FVoxelHorizonEdits::Touching(const FVoxelHorizonTileKey& Key, uint64& Hash) const
{
	int64 West, East, North, South;
	Span(Key, Key.X, West, East);
	Span(Key, Key.Z, North, South);
	TArray<FVoxelHorizonEditedSectionRef> Sections;
	for (const auto& Pair : ByChunk)
	{
		if (!Overlaps(West, East, Pair.Key.X) || !Overlaps(North, South, Pair.Key.Y)) { continue; }
		for (const auto& Level : Pair.Value) { Sections.Add(Level.Value); }
	}
	// The same sections in any order give the same hash.
	Sections.Sort(Precedes);
	Hash = HashOf(Sections);
	return Sections;
}

TArray<FVoxelHorizonTileKey> FVoxelHorizonEdits::TilesTouching(const FIntPoint& Chunk)
{
	TArray<FVoxelHorizonTileKey> Keys;
	for (uint8 Level = 0; Level <= MaxLevel; ++Level)
	{
		const FVoxelHorizonTileKey Unit{0, 0, Level};
		const int64 Side = Unit.Side(), Cell = int64(1) << Level;
		const auto Range = [&](int32 Chunk, int32& First, int32& Last)
		{
			First = FMath::FloorToInt32(double(Chunk * ChunkBlocks - Cell) / Side);
			Last = FMath::FloorToInt32(double((Chunk + 1) * ChunkBlocks - 1 + Cell) / Side);
		};
		int32 FirstX, LastX, FirstZ, LastZ;
		Range(Chunk.X, FirstX, LastX);
		Range(Chunk.Y, FirstZ, LastZ);
		for (int32 Z = FirstZ; Z <= LastZ; ++Z)
		{
			for (int32 X = FirstX; X <= LastX; ++X) { Keys.Add({X, Z, Level}); }
		}
	}
	return Keys;
}
