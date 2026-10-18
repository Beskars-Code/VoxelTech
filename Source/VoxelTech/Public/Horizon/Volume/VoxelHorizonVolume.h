#pragma once

#include "CoreMinimal.h"
#include "Containers/StaticArray.h"
#include "Misc/SecureHash.h"
#include <atomic>

enum class EVoxelHorizonProvenance : uint8
{
	ExactLeaf = 0,
	ReducedChildren = 1,
	SampledBootstrap = 2,
	ReducedChildrenWithBootstrap = 3,
};

/** One interval in world-height blocks. Number zero is authoritative air. */
struct FVoxelHorizonBlockRun
{
	uint16 Bottom = 0;
	uint16 Top = 0;
	uint16 Number = 0;
	uint16 Part = 0;
	uint8 Facing = 0;
	uint8 Reserved = 0;
};
static_assert(sizeof(FVoxelHorizonBlockRun) == 10);

struct FVoxelHorizonVolumeContext
{
	FSHAHash WorldIdentity;
	FIntVector Tile = FIntVector::ZeroValue;
	uint32 Height = 0;
	EVoxelHorizonProvenance Provenance = EVoxelHorizonProvenance::SampledBootstrap;
};

/** Row-major Z then X columns; each offset pair selects a complete partition of [0, Height). */
struct FVoxelHorizonVolumeData
{
	static constexpr uint32 Columns = 15 * 15;
	TStaticArray<uint32, Columns + 1> ColumnOffsets{};
	TArray<FVoxelHorizonBlockRun> Runs;
};

class FVoxelHorizonWorkReservation;
class FVoxelHorizonFacePayload;

/** One aggregate charge for source/face payload and reserved work. Not process RSS or allocator overhead. */
class VOXELTECH_API FVoxelHorizonVolumeMemory : public TSharedFromThis<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe>
{
public:
	int64 Bytes() const { return TotalBytes.load(std::memory_order_relaxed); }
	TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> TryReserve(int64 Bytes, int64 Limit);

private:
	friend class FVoxelHorizonVolume;
	friend class FVoxelHorizonWorkReservation;
	friend class FVoxelHorizonFacePayload;
	void AddStorage(int64 Bytes);
	void RemoveStorage(int64 Bytes);
	FCriticalSection Guard;
	std::atomic<int64> TotalBytes{0};
};

/** Remaining work is released once at the end of the job/result lifetime. */
class VOXELTECH_API FVoxelHorizonWorkReservation
{
public:
	~FVoxelHorizonWorkReservation();
	void Consume(int64 Bytes);
	int64 Bytes() const;

private:
	friend class FVoxelHorizonVolumeMemory;
	FVoxelHorizonWorkReservation(TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, int64 Bytes);
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory;
	int64 Remaining;
};

/** Immutable source identity and intervals, independent of actors, mesh neighbors and morph state. */
class VOXELTECH_API FVoxelHorizonVolume
{
public:
	static TSharedPtr<const FVoxelHorizonVolume, ESPMode::ThreadSafe> Create(
		FVoxelHorizonVolumeContext Context, FVoxelHorizonVolumeData Data,
		TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FString& Error);
	~FVoxelHorizonVolume();
	FVoxelHorizonVolume(const FVoxelHorizonVolume&) = delete;
	FVoxelHorizonVolume& operator=(const FVoxelHorizonVolume&) = delete;

	const FVoxelHorizonVolumeContext& GetContext() const { return Context; }
	const FVoxelHorizonVolumeData& GetData() const { return Data; }
	const FSHAHash& GetIdentity() const { return Identity; }
	/** Instance plus allocated run storage, charged once regardless of shared-reference count. */
	int64 Bytes() const { return StorageBytes; }

private:
	FVoxelHorizonVolume(FVoxelHorizonVolumeContext Context, FVoxelHorizonVolumeData Data,
		TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory);
	const FVoxelHorizonVolumeContext Context;
	const FVoxelHorizonVolumeData Data;
	const FSHAHash Identity;
	const TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory;
	const int64 StorageBytes;
};
