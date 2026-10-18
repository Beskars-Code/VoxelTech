#include "Horizon/VoxelHorizonSubsystem.h"

#include "HAL/IConsoleManager.h"
#include "Horizon/Cache/VoxelHorizonSourceStore.h"

namespace
{
	int64 TargetBytes()
	{
		const auto* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("voxel.Horizon.CacheMiB"));
		return int64(FMath::Clamp(Setting->GetInt(), 32, 1024)) * 1024 * 1024;
	}
}

bool UVoxelHorizonSubsystem::DetailedGroup(const FIntVector& Group) const
{
	for (const auto& Leaf : Children(Group))
	{
		if (!DetailedColumns.Contains(FIntPoint(Leaf.X, Leaf.Y))) { return false; }
	}
	return true;
}

TArray<FIntVector> UVoxelHorizonSubsystem::OptionalGroups() const
{
	TSet<FIntVector> Unique;
	for (const auto& Column : DetailedColumns) { Unique.Add(Parent(FIntVector(Column.X, Column.Y, 0))); }
	auto Groups = Unique.Array();
	const FVector2D Camera(View.X / 100.0, View.Y / 100.0);
	Groups.Sort([&Camera](const FIntVector& A, const FIntVector& B)
	{
		const double Left = Distance(A, Camera), Right = Distance(B, Camera);
		if (Left != Right) { return Left < Right; }
		if (A.Y != B.Y) { return A.Y < B.Y; }
		return A.X < B.X;
	});
	return Groups;
}

TArray<FIntVector> UVoxelHorizonSubsystem::GroupSources(const FIntVector& Group) const
{
	auto Keys = Children(Group);
	const int32 Last = ContainingRootLevel(Keys[0]);
	FIntVector Key = Group;
	while (Key.Z <= Last) { Keys.Add(Key); Key = Parent(Key); }
	return Keys;
}

int64 UVoxelHorizonSubsystem::OptionalGroupBytes(const TArray<FIntVector>& Keys) const
{
	int64 Bytes = 0;
	for (const auto& Key : Keys)
	{
		if (SourceWanted.Contains(Key)) { continue; }
		const FNode* Node = Nodes.Find(Key);
		// The native source record cap is a conservative bound until this tile has a measured source.
		Bytes += Node && Node->bSourceMeasured ? Node->SourceBytes : 8ll * 1024 * 1024;
	}
	return Bytes;
}

void UVoxelHorizonSubsystem::AddOptionalSources()
{
	if (!OptionalMayLaunch()) { return; }
	const int64 Share = TargetBytes() / 8;
	int64 Used = 0;
	for (const auto& Group : OptionalGroups())
	{
		if (!DetailedGroup(Group)) { continue; }
		const auto Keys = GroupSources(Group);
		const int64 Bytes = OptionalGroupBytes(Keys);
		if (Bytes > Share - Used) { continue; }
		Used += Bytes;
		for (const auto& Key : Keys)
		{
			SourceWanted.Add(Key);
			Nodes.FindOrAdd(Key).LastUsed = FPlatformTime::Seconds();
		}
	}
}

void UVoxelHorizonSubsystem::PinReadySources(TSet<FSHAHash>& Pins) const
{
	for (const auto& Pair : Nodes)
	{
		if (!Pair.Value.Ready.IsSet()) { continue; }
		if (Pair.Value.Ready->Source != FReady::ESource::Mesh) { continue; }
		const auto& Volume = Pair.Value.Ready->Volume;
		if (Volume.IsValid()) { Pins.Add(Core->BaseInputKey(SourceInput(Pair.Key, false))); }
	}
}

void UVoxelHorizonSubsystem::PinPendingSources(TSet<FSHAHash>& Pins) const
{
	for (const auto& Pair : Nodes)
	{
		if (!Pair.Value.Pending.IsValid()) { continue; }
		for (const auto& Key : Pair.Value.Pending->SourcePins) { Pins.Add(Key); }
	}
}

void UVoxelHorizonSubsystem::PinSourceDependencies(const FIntVector& Key, TSet<FSHAHash>& Pins) const
{
	const FNode* Node = Nodes.Find(Key);
	if (!Node) { return; }
	if (!Node->bSourceDirty && Node->Source.IsValid()) { return; }
	const auto Input = SourceInput(Key, true);
	for (const auto& Child : Input.Children)
	{
		if (Child.IsValid()) { Pins.Add(Core->BaseInputKey(SourceInput(Child->GetContext().Tile, false))); }
	}
}

void UVoxelHorizonSubsystem::CaptureSourcePins(FPreparation& Input) const
{
	Input.Request->SourcePins.Add(Input.BaseKey);
	for (const auto& Child : Input.Source.Children)
	{
		if (Child.IsValid()) { Input.Request->SourcePins.Add(Core->BaseInputKey(SourceInput(Child->GetContext().Tile, false))); }
	}
}

bool UVoxelHorizonSubsystem::CoverageNeedsWork(const FIntVector& Key, const FNode& Node) const
{
	if (Node.Pending.IsValid()) { return true; }
	if (Node.RetryAfter > FPlatformTime::Seconds()) { return false; }
	if (Node.bSourceDirty || !Node.Source.IsValid()) { return true; }
	return !HasCurrentCoverage(Key, Node) && MayRefine(Key);
}

bool UVoxelHorizonSubsystem::CoverageWaiting() const
{
	for (const auto& Key : Wanted)
	{
		if (!WantsFaces(Key)) { continue; }
		const FNode* Node = Nodes.Find(Key);
		if (!Node) { return true; }
		if (CoverageNeedsWork(Key, *Node)) { return true; }
	}
	return false;
}

bool UVoxelHorizonSubsystem::OptionalMayLaunch() const
{
	if (FPlatformTime::Seconds() < OptionalResumeAfter) { return false; }
	if (AdmissionBudget() > TargetBytes()) { return false; }
	return !CoverageWaiting();
}

void UVoxelHorizonSubsystem::TrimOptionalWarming()
{
	OptionalResumeAfter = FPlatformTime::Seconds() + 2.0;
	for (auto It = SourceWanted.CreateIterator(); It; ++It) { if (!WantsFaces(*It)) { It.RemoveCurrent(); } }
	for (auto& Pair : Nodes)
	{
		if (!Pair.Value.Pending.IsValid()) { continue; }
		if (Pair.Value.Pending->bOptional) { Pair.Value.Pending->Cancelled.Store(true); }
	}
	RefreshSourcePins();
}

void UVoxelHorizonSubsystem::PrioritizeWarming()
{
	if (!HasOptionalWarming()) { return; }
	if (CoverageWaiting()) { TrimOptionalWarming(); }
}

void UVoxelHorizonSubsystem::RefreshDetailedCoverage()
{
	for (const auto& Key : Wanted)
	{
		if (Key.Z != 0) { continue; }
		UseDetailedColumn(Key, Nodes.FindChecked(Key));
	}
}

bool UVoxelHorizonSubsystem::HasOptionalWarming() const
{
	for (const auto& Key : SourceWanted) { if (!WantsFaces(Key)) { return true; } }
	return OptionalWorkPending();
}

bool UVoxelHorizonSubsystem::OptionalWorkPending() const
{
	for (const auto& Pair : Nodes)
	{
		const auto& Request = Pair.Value.Pending;
		if (!Request.IsValid()) { continue; }
		if (!Request->bOptional) { continue; }
		if (!Request->Cancelled.Load()) { return true; }
	}
	return false;
}
