#include "Horizon/VoxelHorizonSubsystem.h"

#include "Async/Async.h"
#include "HAL/IConsoleManager.h"
#include "Horizon/Cache/VoxelHorizonSourceStore.h"
#include "Terrain/VoxelTerrainSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	constexpr uint64 RecordLimit = 8ull * 1024 * 1024 - 2048;
	uint64 NativeWorkBytes(uint64 Runs, uint64 Faces, uint64 Sections)
	{
		// Native copy plus growable source/face codec buffers, resident face transfer, views and summaries.
		return sizeof(FVoxelHorizonVolume) * 2 + Runs * 28 + Faces * 64 + Sections * 96 + 65536;
	}
	int64 BudgetBytes()
	{
		const auto* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("voxel.Horizon.CacheMiB"));
		return int64(FMath::Clamp(Setting->GetInt(), 32, 1024)) * 1024 * 1024;
	}
}

FVoxelHorizonSourceInput UVoxelHorizonSubsystem::SourceInput(const FIntVector& Key, bool bChildren) const
{
	FVoxelHorizonSourceInput Input;
	Input.Tile = Key;
	const TSet<FIntPoint>* Columns = EditedColumnsByTile.Find(Key);
	if (Columns)
	{
		for (const auto& Column : *Columns)
		{
			const FEditedLevels& Levels = EditedSections.FindChecked(Column);
			for (const auto& Section : Levels) { Input.Sections.Add(Section.Value); }
		}
	}
	if (bChildren) { CaptureChildren(Input); }
	return Input;
}

void UVoxelHorizonSubsystem::CaptureChildren(FVoxelHorizonSourceInput& Input) const
{
	if (Input.Tile.Z == 0) { return; }
	const auto Keys = Children(Input.Tile);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const auto ChildInput = SourceInput(Keys[Index], false);
		Input.Children[Index] = Sources->Find(Core->BaseInputKey(ChildInput));
		if (Input.Children[Index].IsValid()) { continue; }
		for (auto& Child : Input.Children) { Child.Reset(); }
		return;
	}
}

FVoxelHorizonVolumePtr UVoxelHorizonSubsystem::CurrentSource(const FVoxelHorizonSourceInput& Input) const
{
	const FSHAHash Base = Core->BaseInputKey(Input);
	auto Volume = Sources->Find(Base);
	if (!Volume.IsValid()) { return {}; }
	if (!Input.Children[0].IsValid()) { return Volume; }
	if (Sources->Fingerprint(Base).Get(FSHAHash()) != Core->SourceFingerprint(Input)) { return {}; }
	return Volume;
}

void UVoxelHorizonSubsystem::RefreshNodeSource(const FIntVector& Key, FNode& Node)
{
	if (!Node.bSourceDirty) { return; }
	Node.Source = CurrentSource(SourceInput(Key, true));
	Node.bSourceDirty = false;
}

void UVoxelHorizonSubsystem::RefreshSourceWanted()
{
	SourceWanted.Reset();
	for (const auto& Key : Wanted) { if (WantsFaces(Key)) { SourceWanted.Add(Key); } }
	AddOptionalSources();
}

void UVoxelHorizonSubsystem::RefreshSourcePins()
{
	TSet<FSHAHash> Pins;
	for (const auto& Key : SourceWanted) { Pins.Add(Core->BaseInputKey(SourceInput(Key, false))); }
	PinReadySources(Pins);
	PinPendingSources(Pins);
	for (const auto& Key : Wanted) { if (WantsFaces(Key)) { PinSourceDependencies(Key, Pins); } }
	Sources->Retain(Pins);
	ReleaseSourceRefs();
}

void UVoxelHorizonSubsystem::ReleaseSourceRefs()
{
	for (auto& Pair : Nodes)
	{
		if (SourceWanted.Contains(Pair.Key)) { continue; }
		Pair.Value.Source.Reset();
		Pair.Value.bSourceDirty = true;
		if (!Pair.Value.Ready.IsSet()) { continue; }
		if (Pair.Value.Ready->Source == FReady::ESource::Detailed) { Pair.Value.Ready->Volume.Reset(); }
	}
}

bool UVoxelHorizonSubsystem::WantsFaces(const FIntVector& Key) const
{
	if (!Wanted.Contains(Key)) { return false; }
	return Key.Z != 0 || !DetailedColumns.Contains(FIntPoint(Key.X, Key.Y)) || DetailedHandoffs.Contains(Key);
}

bool UVoxelHorizonSubsystem::PrepareWork(FPreparation& Input)
{
	const uint64 Scale = uint64(1) << Nodes.FindChecked(Input.Key).OutputScale;
	Input.Source.MaxRuns = FMath::Min<uint64>(65536 * Scale, RecordLimit / sizeof(FVoxelHorizonBlockRun));
	Input.MaxFaces = FMath::Min<uint64>(32768 * Scale, RecordLimit / sizeof(FVoxelHorizonFace));
	while (!ReservePreparedWork(Input))
	{
		if (!ReduceWorkLimits(Input)) { return false; }
	}
	return true;
}

uint64 UVoxelHorizonSubsystem::WorkBytes(uint64 Runs, uint64 Faces, uint64 Sections) const
{
	const uint64 Rust = Core->RustWorkBytes(Runs, Faces, Sections);
	const uint64 Native = NativeWorkBytes(Runs, Faces, Sections);
	if (Rust > MAX_uint64 - Native) { return MAX_uint64; }
	return Rust + Native;
}

bool UVoxelHorizonSubsystem::ReservePreparedWork(FPreparation& Input)
{
	const uint64 Runs = Input.Existing.IsValid() ? 0 : Input.Source.MaxRuns;
	const uint64 Faces = Input.bFaces ? Input.MaxFaces : 0;
	const uint64 Sections = Runs ? Input.Source.Sections.Num() : 0;
	const uint64 Bytes = WorkBytes(Runs, Faces, Sections);
	const int64 WorkLimit = PreparedWorkLimit(Input);
	if (Bytes > static_cast<uint64>(FMath::Max(WorkLimit, int64(0)))) { return false; }
	Input.Request->Work = Core->ReserveWork(static_cast<int64>(Bytes), WorkLimit);
	Input.Source.Work = Input.Request->Work;
	return Input.Source.Work.IsValid();
}

int64 UVoxelHorizonSubsystem::PreparedWorkLimit(const FPreparation& Input) const
{
	const int64 Limit = IsEssential(Input.Key) ? AdmissionBudget() : BudgetBytes();
	const uint64 Replacement = Input.Request->bOptional ? WorkBytes(225, 225, 0) : 0;
	if (Replacement > static_cast<uint64>(Limit)) { return 0; }
	return Limit - static_cast<int64>(Replacement);
}

bool UVoxelHorizonSubsystem::ReduceWorkLimits(FPreparation& Input)
{
	if (Input.Source.MaxRuns <= 225 && Input.MaxFaces <= 225) { return false; }
	Input.Source.MaxRuns = FMath::Max<uint64>(225, Input.Source.MaxRuns / 2);
	Input.MaxFaces = FMath::Max<uint64>(225, Input.MaxFaces / 2);
	return true;
}

bool UVoxelHorizonSubsystem::Launch(const FIntVector& Key)
{
	FNode& Node = Nodes.FindChecked(Key);
	FPreparation Input{Key, Node.Revision};
	Input.Request = MakeShared<FRequest, ESPMode::ThreadSafe>(Node.Revision);
	Input.Request->bOptional = !WantsFaces(Key);
	Input.Source = SourceInput(Key, true);
	Input.BaseKey = Core->BaseInputKey(Input.Source);
	Input.CapturedFingerprint = Core->SourceFingerprint(Input.Source);
	Input.Existing = CurrentSource(Input.Source);
	Input.ActualFingerprint = Sources->Fingerprint(Input.BaseKey).Get(Input.CapturedFingerprint);
	Input.bFaces = WantsFaces(Key) && MayRefine(Key) && FitsAdmission(Key);
	CaptureSourcePins(Input);
	if (!PrepareWork(Input))
	{
		if (!Input.Request->bOptional) { TrimOptionalWarming(); }
		return false;
	}
	Node.Pending = Input.Request;
	++Jobs; ++LaunchedJobs;
	Dispatch(MoveTemp(Input));
	return true;
}

void UVoxelHorizonSubsystem::Dispatch(FPreparation Input)
{
	auto Generator = Core;
	TWeakObjectPtr<UVoxelHorizonSubsystem> Weak(this);
	Async(EAsyncExecution::ThreadPool, [Weak, Generator, Input = MoveTemp(Input)]() mutable
	{
		const double Began = FPlatformTime::Seconds();
		FResult Result{Input.Key, Input.Revision};
		Result.Request = Input.Request;
		Result.BaseKey = Input.BaseKey;
		Result.CapturedFingerprint = Input.CapturedFingerprint;
		Result.ActualFingerprint = Input.ActualFingerprint;
		Result.bFaces = Input.bFaces;
		Result.Volume = MoveTemp(Input.Existing);
		if (!Result.Volume.IsValid()) { Result.Volume = Generator->BuildSource(Input.Source, Input.Request->Cancelled, Result.ActualFingerprint, Result.Error); }
		if (Result.Volume.IsValid() && Input.bFaces) { Result.Meshes = Generator->Mesh(*Result.Volume, Input.MaxFaces, Input.Request->Cancelled, Input.Request->Work.ToSharedRef(), Result.Error); }
		Result.Seconds = FPlatformTime::Seconds() - Began;
		AsyncTask(ENamedThreads::GameThread, [Weak, Result = MoveTemp(Result)]() mutable
		{
			if (!Weak.IsValid() || !Weak->bActive) { return; }
			Weak->Completed.Enqueue(MoveTemp(Result));
		});
	});
}

void UVoxelHorizonSubsystem::PublishSource(const FResult& Result)
{
	const auto Previous = Sources->Fingerprint(Result.BaseKey);
	const bool Changed = Sources->Publish(Result.BaseKey, Result.ActualFingerprint, Result.Volume);
	if (Changed || Previous.Get(FSHAHash()) != Result.ActualFingerprint)
	{
		Core->CommitSource(Result.BaseKey, Result.ActualFingerprint, Result.Volume, Result.Request->Work);
	}
	Nodes.FindChecked(Result.Key).SourceBytes = Result.Volume->Bytes();
	FNode& Node = Nodes.FindChecked(Result.Key);
	Node.bSourceMeasured = true;
	Node.Source = Sources->Find(Result.BaseKey);
	Node.bSourceDirty = false;
	if (!Changed) { return; }
	DirtyParentSource(Result.Key);
	NextSelection = 0;
}

void UVoxelHorizonSubsystem::DirtyParentSource(const FIntVector& Key)
{
	FNode* Above = Nodes.Find(Parent(Key));
	if (!Above) { return; }
	const auto Input = SourceInput(Parent(Key), true);
	if (!Input.Children[0].IsValid()) { return; }
	if (Sources->Fingerprint(Core->BaseInputKey(Input)).Get(FSHAHash()) == Core->SourceFingerprint(Input)) { return; }
	Above->bSourceDirty = true;
}

void UVoxelHorizonSubsystem::RecordFailure(const FResult& Result, FNode& Node)
{
	if (Result.Request->Cancelled.Load()) { return; }
	Node.RetryAfter = FPlatformTime::Seconds() + 2.0;
	Node.OutputScale = FMath::Min(Node.OutputScale + 1, uint32(6));
	Node.RequiredBytes = FMath::Max(Node.RequiredBytes.Get(0), BudgetBytes());
	UE_LOG(LogVoxelTerrain, Warning, TEXT("Horizon retained fallback after tile %d,%d,%d failed: %s"),
		Result.Key.X, Result.Key.Y, Result.Key.Z, *Result.Error);
}

void UVoxelHorizonSubsystem::Accept(FResult Result)
{
	FNode* Node = TakeRequest(Result);
	if (!Node) { return; }
	if (!IsCurrentResult(Result, *Node)) { return; }
	if (!Result.Volume.IsValid()) { RecordFailure(Result, *Node); return; }
	PublishSource(Result);
	if (!WantsFaces(Result.Key)) { UseDetailedColumn(Result.Key, *Node); return; }
	if (!Result.bFaces) { return; }
	AcceptFaces(*Node, MoveTemp(Result));
}

void UVoxelHorizonSubsystem::AcceptFaces(FNode& Node, FResult Result)
{
	if (!Result.Meshes.IsSet()) { RecordFailure(Result, Node); return; }
	if (ReadyMatchesSource(Node, Result.Volume)) { return; }
	const int64 Bytes = Result.Meshes->PayloadBytes();
	RecordMeshCost(Result.Key, Result.Revision, Bytes);
	RecordSurface(Node, Result.Key, Result.Revision, Result.Meshes->Surface);
	if (!AdmitResult(Result.Key)) { Node.RequiredBytes = Bytes; return; }
	Install(Node, MoveTemp(Result), Bytes);
}
