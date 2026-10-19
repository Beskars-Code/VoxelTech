#include "Terrain/Generation/VoxelColumnGeneration.h"

#include "Async/Async.h"

TSharedRef<FVoxelColumnGeneration, ESPMode::ThreadSafe> FVoxelColumnGeneration::Create(
	TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface, uint64 Seed)
{
	auto State = MakeShared<FVoxelColumnGeneration, ESPMode::ThreadSafe>();
	State->Start(MoveTemp(Surface), Seed);
	return State;
}

void FVoxelColumnGeneration::Start(TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface, uint64 Seed)
{
	Async(EAsyncExecution::ThreadPool, [Self = AsShared(), Surface = MoveTemp(Surface), Seed]()
	{
		FSetup Result;
		Result.Generator = FVoxelWorldGenerator::Create(Surface, Seed, Result.Error);
		if (!Self->Cancelled.Load()) { Self->Setup.Enqueue(MoveTemp(Result)); }
	});
}

void FVoxelColumnGeneration::Update(TArray<FIntPoint> OrderedColumns, int32 WorkerLimit)
{
	Ordered = MoveTemp(OrderedColumns);
	Wanted.Reset();
	for (const FIntPoint& Column : Ordered) { Wanted.Add(Column); }
	Pump(WorkerLimit);
}

void FVoxelColumnGeneration::Pump(int32 WorkerLimit)
{
	ReadSetup();
	if (!Generator || Cancelled.Load()) { return; }
	for (const FIntPoint& Column : Ordered)
	{
		if (InFlight.Num() >= WorkerLimit) { break; }
		if (CanLaunch(Column)) { Launch(Column); }
	}
}

void FVoxelColumnGeneration::ReadSetup()
{
	FSetup Built;
	if (Setup.Dequeue(Built)) { Generator = MoveTemp(Built.Generator); Error = MoveTemp(Built.Error); }
}

bool FVoxelColumnGeneration::CanLaunch(const FIntPoint& Column) const
{
	return !Delivered.Contains(Column) && !InFlight.Contains(Column);
}

void FVoxelColumnGeneration::Launch(const FIntPoint& Column)
{
	InFlight.Add(Column);
	Async(EAsyncExecution::ThreadPool, [Self = AsShared(), Source = Generator, Column]()
	{
		if (Self->Cancelled.Load()) { return; }
		FCompleted Result{Column, Source->GenerateColumn(Column)};
		if (!Self->Cancelled.Load()) { Self->Completed.Enqueue(MoveTemp(Result)); }
	});
}

bool FVoxelColumnGeneration::TakeCompleted(FVoxelGeneratedColumn& Out)
{
	FCompleted Result;
	while (Completed.Dequeue(Result))
	{
		InFlight.Remove(Result.Column);
		if (!Wanted.Contains(Result.Column) || !Result.Data) { continue; }
		Delivered.Add(Result.Column);
		Out = MoveTemp(*Result.Data);
		return true;
	}
	return false;
}

int32 FVoxelColumnGeneration::Pending() const
{
	int32 Count = 0;
	for (const FIntPoint& Column : Wanted) { Count += !Delivered.Contains(Column); }
	return Count;
}
