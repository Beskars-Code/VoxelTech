#pragma once

#include "CoreMinimal.h"
#include "Terrain/VoxelColumnSurface.h"
#include "ModuleBindings/Types/FacingType.g.h"

class FVoxelTerrainCore;
struct VtWorldGenerator;

struct FVoxelGeneratedSection
{
	int32 Level = 0;
	TArray<uint16> Blocks;
	TArray<uint16> Parts;
	TArray<EFacingType> Facings;
};

struct FVoxelGeneratedColumn
{
	FIntPoint Column;
	TArray<FVoxelGeneratedSection> Sections;
	/** One exact surface per block column, x fastest. */
	TArray<FVoxelColumnSurface> Surfaces;
};

/** Immutable full-depth generator. Construction and generation run on workers. */
class VOXELTECH_API FVoxelWorldGenerator
{
public:
	static TSharedPtr<FVoxelWorldGenerator, ESPMode::ThreadSafe> Create(
		TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface, uint64 Seed, FString& Error);
	~FVoxelWorldGenerator();
	FVoxelWorldGenerator(const FVoxelWorldGenerator&) = delete;
	FVoxelWorldGenerator& operator=(const FVoxelWorldGenerator&) = delete;
	TOptional<FVoxelGeneratedColumn> GenerateColumn(const FIntPoint& Column) const;
	int32 HalfSize() const { return WorldHalfSize; }
	int32 Height() const { return WorldHeight; }

private:
	FVoxelWorldGenerator(VtWorldGenerator* InGenerator, TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> InSurface, int32 HalfSize, int32 Height);
	VtWorldGenerator* Generator;
	TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface;
	int32 WorldHalfSize;
	int32 WorldHeight;
};
