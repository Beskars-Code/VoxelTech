#pragma once

#include "CoreMinimal.h"
#include "Horizon/VoxelHorizonCore.h"

/** Worker-only owned tile cache. Failed or stale disk entries are ordinary misses. */
class FVoxelHorizonCache : public TSharedFromThis<FVoxelHorizonCache, ESPMode::ThreadSafe>
{
public:
	FVoxelHorizonCache(const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed, uint32 Height);
	~FVoxelHorizonCache();
	/** Deletes this world's tiles from disk once the last tile job is done with the cache: the world's seed changed. */
	void Discard() { bDiscard.Store(true); }
	FSHAHash BaseInputKey(const FVoxelHorizonSourceInput& Input) const;
	FSHAHash SourceFingerprint(const FVoxelHorizonSourceInput& Input) const;
	FString FaceKey(const FSHAHash& SourceIdentity) const;
	FVoxelHorizonVolumePtr LoadSource(const FSHAHash& Key, const FIntVector& Tile, uint64 MaxRuns,
		TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FSHAHash& Fingerprint);
	void QueueStoreSource(const FSHAHash& Key, const FSHAHash& Fingerprint, FVoxelHorizonVolumePtr Volume,
		TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work);
	bool LoadFaces(const FString& Key, FVoxelHorizonMeshes& Meshes, uint64 MaxFaces);
	void StoreFaces(const FString& Key, const FVoxelHorizonMeshes& Meshes);
	const FSHAHash& WorldIdentity() const { return Identity; }
	FString Stats() const;

private:
	struct FEntry { int64 Bytes; FDateTime Used; };
	void Index();
	void StorePayload(const FString& Key, const TArray<uint8>& Bytes, uint64 Token = 0);
	void StoreLocked(const FString& Key, const TArray<uint8>& Bytes);
	uint64 BeginSourceWrite(const FString& Key);
	bool MakeRoom(int64 Bytes);
	FString Oldest() const;
	void Touch(const FString& Path, int64 Bytes);
	FString Root;
	FString World;
	FSHAHash Identity;
	uint32 Height;
	TMap<FString, FEntry> Entries;
	int64 DiskBytes = 0;
	int64 Hits = 0;
	int64 Misses = 0;
	TAtomic<bool> bDiscard{false};
	uint64 NextWriteToken = 0;
	TMap<FString, uint64> SourceWrites;
	mutable FCriticalSection Guard;
};
