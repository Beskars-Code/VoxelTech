#pragma once

#include "CoreMinimal.h"
#include "Horizon/VoxelHorizonCore.h"

/** Worker-only owned tile cache. Failed or stale disk entries are ordinary misses. */
class FVoxelHorizonCache
{
public:
	FVoxelHorizonCache(const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed);
	FString Key(const FIntVector& Tile, const TArray<FVoxelHorizonColumn>& Columns, const TArray<float>& ParentHeights) const;
	bool Load(const FString& Key, FVoxelHorizonMeshes& Meshes);
	void Store(const FString& Key, const FVoxelHorizonMeshes& Meshes);
	FString Stats() const;

private:
	struct FEntry { int64 Bytes; FDateTime Used; };
	void Index();
	void StorePayload(const FString& Key, const TArray<uint8>& Bytes);
	bool MakeRoom(int64 Bytes);
	bool Remove(const FString& Path);
	FString Oldest() const;
	void Touch(const FString& Path, int64 Bytes);
	FString Root;
	FString World;
	TMap<FString, FEntry> Entries;
	int64 DiskBytes = 0;
	int64 Hits = 0;
	int64 Misses = 0;
	mutable FCriticalSection Guard;
};
