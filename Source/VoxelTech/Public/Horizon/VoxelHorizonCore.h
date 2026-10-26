#pragma once

#include "CoreMinimal.h"
#include "Templates/Atomic.h"
#include "VoxelHorizonQuad.h"

struct VtHorizon;
class FVoxelTerrainCore;

/**
 * A far terrain tile (crates/horizon): a level's stack of 30-cell cubes over a 30 by 30 cell square, a cell being
 * 2^Level blocks. Tile (X, Z) spans blocks X * Side() to (X + 1) * Side() east and the same south.
 */
struct FVoxelHorizonTileKey
{
	int32 X = 0;
	int32 Z = 0;
	uint8 Level = 0;

	static constexpr int32 Cells = 30;

	int64 Side() const { return int64(Cells) << Level; }
	FVoxelHorizonTileKey Parent() const { return {FMath::FloorToInt32(X / 2.0), FMath::FloorToInt32(Z / 2.0), uint8(Level + 1)}; }
	FVoxelHorizonTileKey Child(int32 Index) const { return {X * 2 + (Index & 1), Z * 2 + (Index >> 1), uint8(Level - 1)}; }
	/** One number per tile: level in the top bits, then x and z. */
	uint64 Pack() const { return uint64(Level) << 60 | (uint64(uint32(X)) & 0x3FFFFFFF) << 30 | (uint64(uint32(Z)) & 0x3FFFFFFF); }
	static FVoxelHorizonTileKey Unpack(uint64 Packed)
	{
		// x and z are 30-bit signed: shift each to the top of 32 bits and back to spread the sign.
		const int32 X = int32(uint32(Packed >> 30 & 0x3FFFFFFF) << 2) >> 2;
		const int32 Z = int32(uint32(Packed & 0x3FFFFFFF) << 2) >> 2;
		return {X, Z, uint8(Packed >> 60)};
	}
	/** The blocks it spans along x (east) and z (south). */
	FIntRect Blocks() const
	{
		const FIntPoint Min(int32(X * Side()), int32(Z * Side()));
		return FIntRect(Min, Min + FIntPoint(int32(Side())));
	}
	bool operator==(const FVoxelHorizonTileKey& Other) const { return X == Other.X && Z == Other.Z && Level == Other.Level; }
	friend uint32 GetTypeHash(const FVoxelHorizonTileKey& Key) { return GetTypeHash(Key.Pack()); }
};

/** A built tile's height span and observed within-cell height variation, in blocks. */
struct FVoxelHorizonTileMetadata
{
	FIntPoint Heights;
	int32 DetailError = 0;
};

/** One drawn tile's disjoint interval in a shared screen-pixel transition mask. */
struct FVoxelHorizonDrawTile
{
	uint64 Id = 0;
	FVector2f Range = FVector2f(0.f, 1.f);
	bool operator==(const FVoxelHorizonDrawTile& Other) const { return Id == Other.Id && Range == Other.Range; }
};

/** One node of a tile: its quads by bucket (VoxelHorizonDraw::Buckets), and the heights they reach in blocks. */
struct FVoxelHorizonNodeMesh
{
	int32 Node = 0;
	int32 Low = 0;
	int32 High = 0;
	uint32 Counts[VoxelHorizonDraw::Buckets] = {};
	TArray<FVoxelHorizonQuad> Quads;
	/** Empty for coarse nodes, otherwise one material record per quad. */
	TArray<FVoxelHorizonSurface> Surfaces;
};

/** A built tile: its nodes holding quads, bottom up. A tile with none is built and draws nothing. */
struct FVoxelHorizonTileMesh
{
	FVoxelHorizonTileKey Key;
	TArray<FVoxelHorizonNodeMesh> Nodes;
	int32 DetailError = 0;

	/** The lowest and highest heights its quads reach, in blocks; zeros when it has none. */
	FIntPoint Heights() const;
	/** Quad slots it takes in the shared buffer, node headers included. */
	int64 Slots() const;
};

using FVoxelHorizonTileMeshRef = TSharedRef<const FVoxelHorizonTileMesh, ESPMode::ThreadSafe>;

/** A section players edited: its blocks replace the generated ones in far tiles. */
struct FVoxelHorizonEditedSection
{
	FIntPoint Chunk;
	int32 Level = 0;
	TArray<uint16> Blocks;
	TArray<uint8> Facings;
	TArray<uint16> Parts;
	/** Of its blocks, facings and parts, for cache keys. */
	uint64 Hash = 0;
};

using FVoxelHorizonEditedSectionRef = TSharedRef<const FVoxelHorizonEditedSection, ESPMode::ThreadSafe>;

/** Where a camera stands and how it sees, in blocks (x east, y up, z south). */
struct FVoxelHorizonViewpoint
{
	FVector Camera = FVector::ZeroVector;
	/** How far far terrain reaches at least; 0 for the whole world. */
	double Range = 0;
	/** Pixels one block covers one block away. */
	double Scale = 960;
	double PixelError = 4;
	/** 0 keeps the world flat. */
	double PlanetRadius = 0;
	/** How far the world stays flat: near terrain's radius. */
	double Flat = 0;
};

/** A tile the camera wants, and whether it wants the tile's four children instead. */
struct FVoxelHorizonWanted
{
	FVoxelHorizonTileKey Key;
	bool bSplit = false;
};

/** The world generator of one world for far terrain. Immutable: build tiles on any number of threads. */
class VOXELTECH_API FVoxelHorizonCore
{
public:
	static TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Create(const FVoxelTerrainCore& Surface, uint64 Seed, FString& Error);
	~FVoxelHorizonCore();
	FVoxelHorizonCore(const FVoxelHorizonCore&) = delete;
	FVoxelHorizonCore& operator=(const FVoxelHorizonCore&) = delete;

	/** Builds a tile, reading at most Samples by Samples generator columns per cell and the top surfaces of
	 *  SurfaceSamples by SurfaceSamples more. Unset once Cancelled is. */
	TOptional<FVoxelHorizonTileMesh> Build(const FVoxelHorizonTileKey& Key, TConstArrayView<FVoxelHorizonEditedSectionRef> Sections,
		uint32 Samples, uint32 SurfaceSamples, const TAtomic<bool>& Cancelled) const;
	/** The tiles the camera wants, parents first. Metadata gives a built tile's height span and detail error. */
	TArray<FVoxelHorizonWanted> Select(const FVoxelHorizonViewpoint& View,
		TFunctionRef<bool(const FVoxelHorizonTileKey&, FVoxelHorizonTileMetadata&)> Metadata) const;
	/** How far far terrain reaches from the view, in blocks: its range, or farther when the camera stands high enough
	 *  to see past it, so land sinks below the horizon before it ends. 0 for the whole world. Select wants tiles out to it. */
	double Reach(const FVoxelHorizonViewpoint& View) const;

	int32 HalfSize() const { return WorldHalfSize; }
	int32 Height() const { return WorldHeight; }
	int32 SeaLevel() const { return WorldSeaLevel; }

private:
	FVoxelHorizonCore(VtHorizon* InHorizon, int32 InHalfSize, int32 InHeight, int32 InSeaLevel);
	VtHorizon* Horizon;
	int32 WorldHalfSize;
	int32 WorldHeight;
	int32 WorldSeaLevel;
};
