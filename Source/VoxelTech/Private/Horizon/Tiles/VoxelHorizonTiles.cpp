#include "Horizon/Tiles/VoxelHorizonTiles.h"

#include "Async/Async.h"
#include "Horizon/Cache/VoxelHorizonCache.h"
#include "Horizon/Rendering/VoxelHorizonComponent.h"

namespace
{
	/** Unwanted tiles stay on the graphics card this long, unless memory runs short, for when the camera comes back. */
	constexpr double KeepSeconds = 120.0;
	/** Finished tiles uploaded per frame at most. */
	constexpr int32 UploadsPerFrame = 8;
	/** Edits rebuild their tiles once none came for this long, or at the latest this long after the first. */
	constexpr double EditQuietSeconds = 0.25;
	constexpr double EditMostSeconds = 5.0;
	constexpr double TransitionSeconds = 0.25;

	bool DescendsFrom(const FVoxelHorizonTileKey& Child, const FVoxelHorizonTileKey& Parent)
	{
		if (Child.Level >= Parent.Level) { return false; }
		const int32 Divisor = 1 << (Parent.Level - Child.Level);
		return FMath::FloorToInt32(double(Child.X) / Divisor) == Parent.X &&
			FMath::FloorToInt32(double(Child.Z) / Divisor) == Parent.Z;
	}
	constexpr double TransitionMaxStepSeconds = 0.1;
	constexpr int32 BoundaryChunks = 2;
}

FVoxelHorizonTiles::FVoxelHorizonTiles(TSharedRef<const FVoxelHorizonCore, ESPMode::ThreadSafe> InCore,
	TSharedRef<const FVoxelHorizonCache, ESPMode::ThreadSafe> InCache, UVoxelHorizonComponent& InTerrain)
	: Core(MoveTemp(InCore)), Cache(MoveTemp(InCache)), Results(MakeShared<FResults, ESPMode::ThreadSafe>()), Terrain(InTerrain)
{
}

FVoxelHorizonTiles::~FVoxelHorizonTiles()
{
	// Running jobs keep what they use and finish into a queue nobody reads.
	for (auto& Pair : Tiles)
	{
		if (Pair.Value.Job) { Pair.Value.Job->bCancelled = true; }
	}
}

void FVoxelHorizonTiles::Select(const FVoxelHorizonSelection& Selection, TFunctionRef<bool(const FVoxelHorizonTileKey&)> CoveredBy)
{
	Last = Selection;
	bWantsSelection = false;
	const double Now = FPlatformTime::Seconds();
	const TArray<FVoxelHorizonWanted> List = Core->Select(Selection.View, [this](const FVoxelHorizonTileKey& Key, FVoxelHorizonTileMetadata& Out) { return MetadataOf(Key, Out); });
	StoreWanted(List, CoveredBy);
	QueueBuilds(Selection, Now);
	// Jobs for tiles no longer wanted give way; their results are dropped when they come back.
	CancelUnwanted();
	Evict(Selection.SlotBudget);
	bDrawDirty = true;
}

bool FVoxelHorizonTiles::MetadataOf(const FVoxelHorizonTileKey& Key, FVoxelHorizonTileMetadata& Out) const
{
	const FTile* Tile = Tiles.Find(Key);
	if (!Tile || !Tile->Metadata) { return false; }
	Out = *Tile->Metadata;
	return true;
}

void FVoxelHorizonTiles::StoreWanted(const TArray<FVoxelHorizonWanted>& List, TFunctionRef<bool(const FVoxelHorizonTileKey&)> CoveredBy)
{
	Wanted.Reset();
	Roots.Reset();
	Covered.Reset();
	for (const FVoxelHorizonWanted& Tile : List) { Wanted.Add(Tile.Key, Tile.bSplit); }
	for (const FVoxelHorizonWanted& Tile : List)
	{
		if (!Wanted.Contains(Tile.Key.Parent())) { Roots.Add(Tile.Key); }
		if (CoveredBy(Tile.Key)) { Covered.Add(Tile.Key); }
	}
}

void FVoxelHorizonTiles::QueueBuilds(const FVoxelHorizonSelection& Selection, double Now)
{
	Queue.Reset();
	for (const auto& Pair : Wanted)
	{
		if (Covered.Contains(Pair.Key)) { continue; }
		FTile& Tile = Tiles.FindOrAdd(Pair.Key);
		Tile.LastWanted = Now;
		if (Tile.NeedsBuild()) { Queue.Add({Pair.Key, Priority(Pair.Key, Selection)}); }
	}
	Queue.Sort([](const FCandidate& A, const FCandidate& B) { return A.Priority > B.Priority; });
}

void FVoxelHorizonTiles::CancelUnwanted()
{
	for (auto& Pair : Tiles)
	{
		if (Pair.Value.Job && (!Wanted.Contains(Pair.Key) || Covered.Contains(Pair.Key)))
		{
			Pair.Value.Job->bCancelled = true;
			Pair.Value.Job.Reset();
		}
	}
}

double FVoxelHorizonTiles::Priority(const FVoxelHorizonTileKey& Key, const FVoxelHorizonSelection& Selection) const
{
	// How big the tile's cells look from the camera: coarse and near tiles first, as the view is most wrong there.
	const double Side = static_cast<double>(Key.Side());
	const FVector Camera = Selection.View.Camera;
	const FVector2D Min(Key.X * Side, Key.Z * Side);
	const FVector2D Near(FMath::Clamp(Camera.X, Min.X, Min.X + Side), FMath::Clamp(Camera.Z, Min.Y, Min.Y + Side));
	const double Distance = FMath::Max(FVector2D::Distance(Near, FVector2D(Camera.X, Camera.Z)), 1.0);
	double Priority = double(int64(1) << Key.Level) * Selection.View.Scale / Distance;
	// What the camera looks at comes first among equals.
	const FVector Center(Min.X + Side / 2, Camera.Y, Min.Y + Side / 2);
	const FVector Toward = (Center - Camera).GetSafeNormal();
	if (Distance <= Side || FVector::DotProduct(Toward, Selection.Forward) >= Selection.SeesWithin) { Priority *= 4.0; }
	return Priority;
}

void FVoxelHorizonTiles::Tick(bool bShow)
{
	ApplyStaleEdits();
	Accept(UploadsPerFrame);
	LaunchQueued();
	if (bShow != bShown)
	{
		bShown = bShow;
		bDrawDirty = true;
	}
	if (!bDrawDirty && !bTransitioning) { return; }
	bDrawDirty = false;
	ApplyDrawn(ResolveRoots());
}

void FVoxelHorizonTiles::LaunchQueued()
{
	int32 Next = 0;
	while (Running < Last.Workers && Next < Queue.Num())
	{
		const FVoxelHorizonTileKey Key = Queue[Next++].Key;
		FTile* Tile = Tiles.Find(Key);
		if (!Tile || !Tile->NeedsBuild()) { continue; }
		Launch(Key, *Tile, Last.Samples, Last.SurfaceSamples);
	}
	Queue.RemoveAt(0, Next, EAllowShrinking::No);
}

TArray<FVoxelHorizonDrawTile> FVoxelHorizonTiles::ResolveRoots()
{
	TArray<FVoxelHorizonDrawTile> Drawn;
	ResolveTime = FPlatformTime::Seconds();
	VisitedTransitions.Reset();
	bTransitioning = false;
	if (bShown)
	{
		RefreshDrawRoots();
		for (const FVoxelHorizonTileKey& Root : DrawRoots) { Resolve(Root, Drawn, FVector2f(0.f, 1.f)); }
	}
	for (auto It = Transitions.CreateIterator(); It; ++It)
	{
		if (!VisitedTransitions.Contains(It.Key())) { It.RemoveCurrent(); }
	}
	return Drawn;
}

void FVoxelHorizonTiles::RefreshDrawRoots()
{
	if (Roots.IsEmpty()) { DrawRoots.Reset(); return; }
	if (DrawRoots.IsEmpty()) { DrawRoots = Roots; return; }
	if (Roots[0].Level == DrawRoots[0].Level) { DrawRoots = Roots; return; }
	for (const FVoxelHorizonTileKey& Root : Roots)
	{
		if (!IsRootReady(Root)) { return; }
	}
	DrawRoots = Roots;
}

void FVoxelHorizonTiles::ApplyDrawn(TArray<FVoxelHorizonDrawTile> Drawn)
{
	Drawn.Sort([](const FVoxelHorizonDrawTile& A, const FVoxelHorizonDrawTile& B) { return A.Id < B.Id; });
	if (DrawnTiles == Drawn) { return; }
	DrawnIds.Reset();
	DrawnRanges.Reset();
	for (const FVoxelHorizonDrawTile& Tile : Drawn)
	{
		DrawnIds.Add(Tile.Id);
		DrawnRanges.Add(Tile.Id, Tile.Range);
	}
	DrawnTiles = MoveTemp(Drawn);
	Terrain.SetDrawn(DrawnTiles);
	++DrawnRevision;
}

void FVoxelHorizonTiles::Accept(int32 Limit)
{
	FResult Result;
	for (int32 Taken = 0; Taken < Limit && Results->Dequeue(Result);)
	{
		--Running;
		FTile* Tile = Tiles.Find(Result.Key);
		if (!Tile || Tile->Job != Result.Job) { ++Cancelled; continue; }
		Tile->Job.Reset();
		// A failed build is tried again at the next selection.
		if (!Result.Mesh) { continue; }
		Upload(Result, *Tile);
		++Taken;
	}
}

void FVoxelHorizonTiles::Upload(const FResult& Result, FTile& Tile)
{
	if (Result.bFromDisk) { ++Loaded; }
	else { ++Built; BuildSeconds += Result.Seconds; }
	ResidentSlots += Result.Mesh->Slots() - Tile.Slots;
	Tile.Metadata = FVoxelHorizonTileMetadata{Result.Mesh->Heights(), Result.Mesh->DetailError};
	Tile.Slots = Result.Mesh->Slots();
	Tile.BuiltRevision = Result.Job->Revision;
	Terrain.AddTile(Result.Mesh.ToSharedRef());
	bWantsSelection = true;
	bDrawDirty = true;
}

void FVoxelHorizonTiles::Launch(const FVoxelHorizonTileKey& Key, FTile& Tile, uint32 Samples, uint32 SurfaceSamples)
{
	uint64 EditHash = 0;
	TArray<FVoxelHorizonEditedSectionRef> Sections = Edits.Touching(Key, EditHash);
	// Tiles of other sample counts differ, so they keep their own files.
	const uint64 CacheKey = EditHash ^ uint64(Samples) << 56 ^ uint64(SurfaceSamples) << 48;
	FJobPtr Job = MakeShared<FJob, ESPMode::ThreadSafe>();
	Job->Revision = Tile.Revision;
	Tile.Job = Job;
	++Running;
	Async(EAsyncExecution::ThreadPool, [Core = Core, Cache = Cache, Results = Results, Key, Sections = MoveTemp(Sections), CacheKey, Job, Samples, SurfaceSamples]()
	{
		const double Started = FPlatformTime::Seconds();
		FResult Result{Key, Job};
		if (!Job->bCancelled)
		{
			TOptional<FVoxelHorizonTileMesh> Mesh = Cache->Load(Key, CacheKey);
			Result.bFromDisk = Mesh.IsSet();
			if (!Mesh)
			{
				Mesh = Core->Build(Key, Sections, Samples, SurfaceSamples, Job->bCancelled);
				if (Mesh) { Cache->Save(*Mesh, CacheKey); }
			}
			if (Mesh) { Result.Mesh = MakeShared<const FVoxelHorizonTileMesh, ESPMode::ThreadSafe>(MoveTemp(*Mesh)); }
		}
		Result.Seconds = FPlatformTime::Seconds() - Started;
		Results->Enqueue(MoveTemp(Result));
	});
}

TArray<FVoxelHorizonTileKey> FVoxelHorizonTiles::ReleaseExpired(double Now)
{
	TArray<FVoxelHorizonTileKey> Idle;
	for (auto It = Tiles.CreateIterator(); It; ++It)
	{
		FTile& Tile = It.Value();
		if (IsPinned(It.Key(), Tile)) { continue; }
		if (!Tile.Metadata.IsSet()) { It.RemoveCurrent(); continue; }
		if (Now - Tile.LastWanted > KeepSeconds) { Release(It.Key(), Tile); It.RemoveCurrent(); continue; }
		Idle.Add(It.Key());
	}
	return Idle;
}

bool FVoxelHorizonTiles::IsPinned(const FVoxelHorizonTileKey& Key, const FTile& Tile) const
{
	return Wanted.Contains(Key) || Tile.Job || DrawnIds.Contains(Key.Pack());
}

void FVoxelHorizonTiles::Evict(int64 Budget)
{
	TArray<FVoxelHorizonTileKey> Idle = ReleaseExpired(FPlatformTime::Seconds());
	if (ResidentSlots <= Budget) { return; }
	Idle.Sort([this](const FVoxelHorizonTileKey& A, const FVoxelHorizonTileKey& B) { return Tiles[A].LastWanted < Tiles[B].LastWanted; });
	for (const FVoxelHorizonTileKey& Key : Idle)
	{
		if (ResidentSlots <= Budget * 9 / 10) { break; }
		Release(Key, Tiles[Key]);
		Tiles.Remove(Key);
	}
}

void FVoxelHorizonTiles::Release(const FVoxelHorizonTileKey& Key, FTile& Tile)
{
	Terrain.RemoveTile(Key);
	ResidentSlots -= Tile.Slots;
	Tile.Metadata.Reset();
	Tile.Slots = 0;
	bDrawDirty = true;
}

void FVoxelHorizonTiles::Invalidate(const FIntPoint& Chunk)
{
	const double Now = FPlatformTime::Seconds();
	if (StaleChunks.IsEmpty()) { FirstStale = Now; }
	StaleChunks.Add(Chunk);
	LatestStale = Now;
}

void FVoxelHorizonTiles::ApplyStaleEdits()
{
	const double Now = FPlatformTime::Seconds();
	const bool bDue = Now - LatestStale >= EditQuietSeconds || Now - FirstStale >= EditMostSeconds;
	if (StaleChunks.IsEmpty() || !bDue) { return; }
	for (const FIntPoint& Chunk : StaleChunks) { InvalidateNow(Chunk); }
	StaleChunks.Reset();
}

void FVoxelHorizonTiles::InvalidateNow(const FIntPoint& Chunk)
{
	for (const FVoxelHorizonTileKey& Key : FVoxelHorizonEdits::TilesTouching(Chunk))
	{
		FTile* Tile = Tiles.Find(Key);
		if (!Tile) { continue; }
		++Tile->Revision;
		bWantsSelection = true;
		if (Tile->Job)
		{
			Tile->Job->bCancelled = true;
			Tile->Job.Reset();
		}
	}
}

bool FVoxelHorizonTiles::IsBuilt(const FVoxelHorizonTileKey& Key) const
{
	const FTile* Tile = Tiles.Find(Key);
	return Tile && Tile->Metadata.IsSet();
}

bool FVoxelHorizonTiles::IsReadyOrCovered(const FVoxelHorizonTileKey& Key) const
{
	return !IntersectsWorld(Key) || Covered.Contains(Key) || IsBuilt(Key);
}

bool FVoxelHorizonTiles::IntersectsWorld(const FVoxelHorizonTileKey& Key) const
{
	const int64 Side = Key.Side();
	const int64 Half = Core->HalfSize();
	return Key.X * Side < Half && (Key.X + 1) * Side > -Half &&
		Key.Z * Side < Half && (Key.Z + 1) * Side > -Half;
}

bool FVoxelHorizonTiles::ChildrenReady(const FVoxelHorizonTileKey& Key) const
{
	if (Key.Level == 0) { return false; }
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVoxelHorizonTileKey Child = Key.Child(Index);
		if (!IsReadyOrCovered(Child)) { return false; }
	}
	return true;
}

void FVoxelHorizonTiles::ResolveChildren(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range)
{
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVoxelHorizonTileKey Child = Key.Child(Index);
		if (IntersectsWorld(Child)) { Resolve(Child, Drawn, Range); }
	}
}

void FVoxelHorizonTiles::DrawBuilt(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range) const
{
	if (Range.X < Range.Y && IsBuilt(Key)) { Drawn.Add({Key.Pack(), Range}); }
}

void FVoxelHorizonTiles::DrawFallback(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range) const
{
	if (IsBuilt(Key)) { DrawBuilt(Key, Drawn, Range); return; }
	if (DrawnIds.IsEmpty()) { return; }
	// A larger root can arrive before all its children. Keep their existing coverage while it builds.
	for (const auto& Pair : Tiles)
	{
		const FVector2f* Previous = DrawnRanges.Find(Pair.Key.Pack());
		if (!Previous) { continue; }
		if (!DescendsFrom(Pair.Key, Key)) { continue; }
		DrawBuilt(Pair.Key, Drawn, FVector2f(FMath::Lerp(Range.X, Range.Y, Previous->X), FMath::Lerp(Range.X, Range.Y, Previous->Y)));
	}
}

void FVoxelHorizonTiles::Resolve(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range)
{
	if (Covered.Contains(Key) || Range.X >= Range.Y) { return; }
	if (Key.Level == 0) { DrawBuilt(Key, Drawn, Range); return; }
	if (!ChildrenReady(Key))
	{
		Transitions.Remove(Key);
		DrawFallback(Key, Drawn, Range);
		return;
	}
	if (!IsBuilt(Key))
	{
		FTransition& Transition = Transitions.FindOrAdd(Key);
		Transition.Progress = 1.f;
		Transition.SampleTime = ResolveTime;
		VisitedTransitions.Add(Key);
		ResolveChildren(Key, Drawn, Range);
		return;
	}
	const float Progress = TransitionProgress(Key, Wanted.FindRef(Key));
	const float Cut = FMath::Lerp(Range.X, Range.Y, 1.f - Progress);
	DrawBuilt(Key, Drawn, FVector2f(Range.X, Cut));
	ResolveChildren(Key, Drawn, FVector2f(Cut, Range.Y));
}

float FVoxelHorizonTiles::TransitionProgress(const FVoxelHorizonTileKey& Key, bool bSplit)
{
	FTransition* Transition = Transitions.Find(Key);
	if (!Transition) { Transition = &Transitions.Add(Key, FTransition{0.f, ResolveTime}); }
	const float Target = bSplit ? 1.f : 0.f;
	const float Step = float(FMath::Clamp(ResolveTime - Transition->SampleTime, 0.0, TransitionMaxStepSeconds) / TransitionSeconds);
	Transition->Progress = FMath::Clamp(Transition->Progress + FMath::Sign(Target - Transition->Progress) * Step, 0.f, 1.f);
	Transition->SampleTime = ResolveTime;
	VisitedTransitions.Add(Key);
	bTransitioning |= Transition->Progress != Target;
	return Transition->Progress;
}

bool FVoxelHorizonTiles::IsFullyDrawn(const FVoxelHorizonTileKey& Key) const
{
	const FVector2f* Range = DrawnRanges.Find(Key.Pack());
	return Range && Range->X <= 0.f && Range->Y >= 1.f;
}

bool FVoxelHorizonTiles::IsCurrentAndFullyDrawn(const FVoxelHorizonTileKey& Key) const
{
	const FTile* Tile = Tiles.Find(Key);
	return Tile && Tile->IsCurrent() && IsFullyDrawn(Key);
}

bool FVoxelHorizonTiles::IsSettled(const FIntPoint& Chunk) const
{
	bool bWanted = false;
	for (uint8 Level = 0; Level <= 13; ++Level)
	{
		const int32 Span = BoundaryChunks << Level;
		const FVoxelHorizonTileKey Key{FMath::FloorToInt32(double(Chunk.X) / Span), FMath::FloorToInt32(double(Chunk.Y) / Span), Level};
		const bool* Split = Wanted.Find(Key);
		bWanted |= Split != nullptr;
		if (!Split) { continue; }
		if (*Split) { continue; }
		return IsCurrentAndFullyDrawn(Key);
	}
	return !bWanted;
}

bool FVoxelHorizonTiles::HasPendingBoundaryEdits(const FVoxelHorizonTileKey& Key) const
{
	for (int32 Z = Key.Z * BoundaryChunks - 1; Z <= (Key.Z + 1) * BoundaryChunks; ++Z)
	{
		for (int32 X = Key.X * BoundaryChunks - 1; X <= (Key.X + 1) * BoundaryChunks; ++X)
		{
			if (StaleChunks.Contains(FIntPoint(X, Z))) { return true; }
		}
	}
	return false;
}

bool FVoxelHorizonTiles::IsBoundaryReady(const FIntPoint& Chunk) const
{
	const FVoxelHorizonTileKey Key{FMath::FloorToInt32(double(Chunk.X) / BoundaryChunks), FMath::FloorToInt32(double(Chunk.Y) / BoundaryChunks), 0};
	if (HasPendingBoundaryEdits(Key)) { return false; }
	return IsCurrentAndFullyDrawn(Key);
}

bool FVoxelHorizonTiles::IsRootReady(const FVoxelHorizonTileKey& Key) const
{
	return IsReadyOrCovered(Key) || ChildrenReady(Key);
}

bool FVoxelHorizonTiles::IsReady() const
{
	if (!bShown || Roots.IsEmpty()) { return false; }
	for (const FVoxelHorizonTileKey& Root : Roots)
	{
		if (!IsRootReady(Root)) { return false; }
	}
	return true;
}

FString FVoxelHorizonTiles::Stats() const
{
	int32 ReadyRoots = 0;
	for (const FVoxelHorizonTileKey& Root : Roots) { ReadyRoots += IsRootReady(Root) ? 1 : 0; }
	return FString::Printf(TEXT("wanted %d (roots %d, %d ready), drawn %d, queued %d, building %d, resident %d tiles (%.1f MiB), built %lld (%.1f s), from disk %lld, dropped %lld"),
		Wanted.Num(), Roots.Num(), ReadyRoots, DrawnIds.Num(), Queue.Num(), Running, Tiles.Num(), ResidentSlots * (sizeof(FVoxelHorizonQuad) + sizeof(FVoxelHorizonSurface)) / 1048576.0,
		Built, BuildSeconds, Loaded, Cancelled);
}
