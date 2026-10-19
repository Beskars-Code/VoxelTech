#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "Terrain/Generation/VoxelWorldGenerator.h"

/** Bounded worker pipeline. Game-thread callers receive completed full columns. */
class FVoxelColumnGeneration : public TSharedFromThis<FVoxelColumnGeneration, ESPMode::ThreadSafe>
{
public:
	static TSharedRef<FVoxelColumnGeneration, ESPMode::ThreadSafe> Create(
		TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface, uint64 Seed);
	void Update(TArray<FIntPoint> OrderedColumns, int32 WorkerLimit);
	void Pump(int32 WorkerLimit);
	bool TakeCompleted(FVoxelGeneratedColumn& Out);
	void Release(const FIntPoint& Column) { Delivered.Remove(Column); }
	void Cancel() { Cancelled.Store(true); }
	bool IsWanted(const FIntPoint& Column) const { return Wanted.Contains(Column); }
	int32 Pending() const;
	int32 Running() const { return InFlight.Num(); }
	const FString& Problem() const { return Error; }
	TSharedPtr<const FVoxelWorldGenerator, ESPMode::ThreadSafe> GetGenerator() const { return Generator; }

private:
	struct FSetup
	{
		TSharedPtr<FVoxelWorldGenerator, ESPMode::ThreadSafe> Generator;
		FString Error;
	};
	struct FCompleted
	{
		FIntPoint Column;
		TOptional<FVoxelGeneratedColumn> Data;
	};
	void Start(TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface, uint64 Seed);
	void Launch(const FIntPoint& Column);
	void ReadSetup();
	bool CanLaunch(const FIntPoint& Column) const;
	TSharedPtr<FVoxelWorldGenerator, ESPMode::ThreadSafe> Generator;
	TQueue<FSetup, EQueueMode::Mpsc> Setup;
	TQueue<FCompleted, EQueueMode::Mpsc> Completed;
	TSet<FIntPoint> Wanted;
	TArray<FIntPoint> Ordered;
	TSet<FIntPoint> InFlight;
	TSet<FIntPoint> Delivered;
	FString Error;
	TAtomic<bool> Cancelled{false};
};
