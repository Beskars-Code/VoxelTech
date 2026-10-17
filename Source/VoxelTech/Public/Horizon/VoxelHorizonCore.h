#pragma once

#include "CoreMinimal.h"
#include "PackedNormal.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"

struct VtHorizon;
class FVoxelTerrainCore;
class FVoxelHorizonCache;

/** Tile-local float positions and packed attributes, shared by disk and GPU uploads. */
struct FVoxelHorizonVertex
{
	FVector3f Position;
	FPackedNormal Tangent;
	FPackedNormal Normal;
	FVector2f UV;
	FColor Color;
};
static_assert(sizeof(FVoxelHorizonVertex) == 32);

struct FVoxelHorizonMesh
{
	TArray<FVoxelHorizonVertex> Vertices;
	TArray<uint32> Triangles;
	int64 Bytes() const;
};

/** A tile's column tops, which its children morph from, and how far its parent's columns miss it. */
struct FVoxelHorizonSurface
{
	static constexpr int32 Side = 16;
	TArray<float> Heights;
	FVector2f HeightBounds = FVector2f::ZeroVector;
	float CoarseningError = 0;
	bool bShoreline = false;
	bool bCanMorph = false;
	int64 Bytes() const { return Heights.GetAllocatedSize(); }
};

struct FVoxelHorizonMeshes
{
	FVoxelHorizonMesh Solid;
	FVoxelHorizonMesh Water;
	FVoxelHorizonSurface Surface;
	int64 Bytes() const { return Solid.Bytes() + Water.Bytes() + Surface.Bytes(); }
};

/** One edited section's vertical line of blocks at a sampled block column, bottom to top. */
struct FVoxelHorizonStrip
{
	static constexpr int32 Height = 15;
	FIntPoint Block;
	int32 Level = 0;
	uint16 Blocks[Height] = {};
};

/** Immutable world generator. Construct and mesh on workers; never holds Unreal objects. */
class VOXELTECH_API FVoxelHorizonCore
{
public:
	static TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Create(
		const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette,
		const FVoxelTerrainCore& Surface, uint64 Seed, FString& Error);
	~FVoxelHorizonCore();
	FVoxelHorizonMeshes Mesh(const FIntVector& Tile, const TArray<FVoxelHorizonStrip>& Strips, const TArray<float>& ParentHeights = {}) const;
	FString CacheStats() const;
	/** Deletes this seed's tiles from disk once no tile job uses this generator any more. */
	void DiscardCache();
	int32 HalfSize() const { return WorldHalfSize; }
	int32 Height() const { return WorldHeight; }
	static int32 Span(const FIntVector& Tile) { return 15 * (1 << Tile.Z); }

private:
	FVoxelHorizonCore(VtHorizon* InHorizon, int32 InHalfSize, int32 InHeight, TUniquePtr<FVoxelHorizonCache> InCache);
	VtHorizon* Horizon;
	TUniquePtr<FVoxelHorizonCache> Cache;
	int32 WorldHalfSize;
	int32 WorldHeight;
};
