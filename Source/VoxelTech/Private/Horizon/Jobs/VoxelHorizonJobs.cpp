#include "Horizon/VoxelHorizonSubsystem.h"

#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	TAutoConsoleVariable<int32> CancelObsolete(TEXT("voxel.Horizon.CancelObsolete"), 1,
		TEXT("Stop obsolete tile jobs cooperatively. Zero keeps them running for workload comparisons."));
}

void UVoxelHorizonSubsystem::CancelObsoleteJobs()
{
	if (!CancelObsolete.GetValueOnGameThread()) { return; }
	for (auto& Pair : Nodes)
	{
		const FRequestPtr& Request = Pair.Value.Pending;
		if (!Request) { continue; }
		if (Request->Revision == Pair.Value.Revision && SourceWanted.Contains(Pair.Key)) { continue; }
		Request->Cancelled.Store(true);
	}
}

void UVoxelHorizonSubsystem::CancelAllJobs()
{
	for (auto& Pair : Nodes)
	{
		if (Pair.Value.Pending) { Pair.Value.Pending->Cancelled.Store(true); }
	}
}

void UVoxelHorizonSubsystem::RecordCompletion(const FResult& Result)
{
	++FinishedJobs;
	WorkerSeconds += Result.Seconds;
	if (Result.Volume.IsValid() && Result.Error.IsEmpty() && !Result.Request->Cancelled.Load()) { return; }
	++CancelledJobs;
	CancelledSeconds += Result.Seconds;
	UE_LOG(LogVoxelTerrain, Verbose, TEXT("Horizon cancelled: tile=%d,%d,%d seconds=%.4f active=%d"),
		Result.Key.X, Result.Key.Y, Result.Key.Z, Result.Seconds, Jobs);
}

UVoxelHorizonSubsystem::FNode* UVoxelHorizonSubsystem::TakeRequest(const FResult& Result)
{
	FNode* Node = Nodes.Find(Result.Key);
	if (!Node) { return nullptr; }
	if (Node->Pending != Result.Request) { return nullptr; }
	Node->Pending.Reset();
	return Node;
}

bool UVoxelHorizonSubsystem::IsCurrentResult(const FResult& Result, const FNode& Node) const
{
 if (Result.Request->Cancelled.Load()) { return false; }
 if (Result.Revision != Node.Revision || !SourceWanted.Contains(Result.Key)) { return false; }
 const auto Input = SourceInput(Result.Key, true);
 return Result.BaseKey == Core->BaseInputKey(Input) && Result.CapturedFingerprint == Core->SourceFingerprint(Input);
}
