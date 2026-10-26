#include "Horizon/Tiles/VoxelHorizonTiles.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Async/Async.h"
#include "Horizon/Cache/VoxelHorizonCache.h"
#include "Horizon/Rendering/VoxelHorizonComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	/** The most tiles a selection may want: past it the pixel error grows a quarter at a time until it fits, so the
	 *  finest detail with the farthest reach (about 90,000 tiles, over 2 GB) cannot stall building and the game thread. */
	constexpr int32 MostWanted = 40000;
	/** Unwanted tiles stay on the graphics card this long, unless memory runs short, for when the camera comes back. */
	constexpr double KeepSeconds = 120.0;
	/** Finished tiles uploaded per frame at most. */
	constexpr int32 UploadsPerFrame = 8;
	/** Edits rebuild their tiles once none came for this long, or at the latest this long after the first. */
	constexpr double EditQuietSeconds = 0.25;
	constexpr double EditMostSeconds = 5.0;
	constexpr double TransitionSeconds = 0.25;
	constexpr double ResolveSeconds = 0.05;
	constexpr double TransitionMaxStepSeconds = 0.1;
	constexpr int32 BoundaryChunks = 2;
	/** The solid faces looking up (VoxelHorizonDraw buckets: +x, -x, +y, ...). */
	constexpr int32 UpBucket = 2;

	/** The top of each of a tile's 30 by 30 cells (x fastest, then z), in blocks: just above its highest solid face
	 *  looking up, 0 for none. Such a face's rectangle runs along z (its u axis), then x (VoxelHorizonQuad.h). */
	TArray<uint16> TopsOf(const FVoxelHorizonTileMesh& Mesh)
	{
		constexpr int32 Cells = FVoxelHorizonTileKey::Cells;
		TArray<uint16> Tops;
		Tops.SetNumZeroed(Cells * Cells);
		for (const FVoxelHorizonNodeMesh& Node : Mesh.Nodes)
		{
			int32 First = 0;
			for (int32 Bucket = 0; Bucket < UpBucket; ++Bucket) { First += Node.Counts[Bucket]; }
			for (int32 Index = First; Index < First + int32(Node.Counts[UpBucket]); ++Index)
			{
				const uint32 Low = Node.Quads[Index].Low;
				const int32 X = Low & 31;
				const int32 Z = (Low >> 10) & 31;
				const int32 Along = ((Low >> 15) & 31) + 1;
				const int32 Across = ((Low >> 20) & 31) + 1;
				const uint16 Top = uint16(FMath::Min((Node.Node * Cells + int32((Low >> 5) & 31) + 1) << Mesh.Key.Level, int32(MAX_uint16)));
				for (int32 CellZ = Z; CellZ < FMath::Min(Z + Along, Cells); ++CellZ)
				{
					for (int32 CellX = X; CellX < FMath::Min(X + Across, Cells); ++CellX)
					{
						uint16& Held = Tops[CellX + Cells * CellZ];
						Held = FMath::Max(Held, Top);
					}
				}
			}
		}
		return Tops;
	}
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_Select);
	Last = Selection;
	bWantsSelection = false;
	const double Now = FPlatformTime::Seconds();
	FVoxelHorizonViewpoint View = Selection.View;
	const auto Metadata = [this](const FVoxelHorizonTileKey& Key, FVoxelHorizonTileMetadata& Out) { return MetadataOf(Key, Out); };
	TArray<FVoxelHorizonWanted> List = Core->Select(View, Metadata);
	while (List.Num() > MostWanted && View.PixelError < 32.0)
	{
		View.PixelError *= 1.25;
		List = Core->Select(View, Metadata);
	}
	if (View.PixelError != Selection.View.PixelError && View.PixelError != CappedPixelError)
	{
		UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon: %.1f px would want over %d tiles here; drawing at %.2f px"), Selection.View.PixelError, MostWanted, View.PixelError);
	}
	CappedPixelError = View.PixelError;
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_StoreWanted);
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_QueueBuilds);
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_CancelUnwanted);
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_Tick);
	ApplyStaleEdits();
	Accept(UploadsPerFrame);
	LaunchQueued();
	const bool bShowChanged = bShow != bShown;
	if (bShowChanged)
	{
		bShown = bShow;
		bDrawDirty = true;
	}
	if (!bDrawDirty && !bTransitioning) { return; }
	// Working out what draws visits every wanted tile, a few ms at tens of thousands: while tiles keep arriving or fading,
	// at most every ResolveSeconds (fades count the time that passed, so they keep their pace).
	if (!bShowChanged && FPlatformTime::Seconds() - ResolveTime < ResolveSeconds) { return; }
	bDrawDirty = false;
	ApplyDrawn(ResolveRoots());
}

void FVoxelHorizonTiles::LaunchQueued()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_LaunchQueued);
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_ResolveRoots);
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_ApplyDrawn);
	Drawn.Sort([](const FVoxelHorizonDrawTile& A, const FVoxelHorizonDrawTile& B) { return A.Id < B.Id; });
	if (DrawnTiles == Drawn) { return; }
	const TSet<uint64> Before = MoveTemp(DrawnIds);
	DrawnIds.Reset();
	DrawnRanges.Reset();
	for (const FVoxelHorizonDrawTile& Tile : Drawn)
	{
		DrawnIds.Add(Tile.Id);
		DrawnRanges.Add(Tile.Id, Tile.Range);
	}
	NoteDrawnChanges(Before);
	DrawnTiles = MoveTemp(Drawn);
	Terrain.SetDrawn(DrawnTiles);
	++DrawnRevision;
}

void FVoxelHorizonTiles::Accept(int32 Limit)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_Accept);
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

void FVoxelHorizonTiles::NoteDrawnChanges(const TSet<uint64>& Before)
{
	for (const uint64 Id : Before)
	{
		if (!DrawnIds.Contains(Id)) { DrawnChanges.Add(FVoxelHorizonTileKey::Unpack(Id).Blocks()); }
	}
	for (TArray<FVoxelHorizonTileKey>& Level : DrawnByLevel) { Level.Reset(); }
	for (const uint64 Id : DrawnIds)
	{
		const FVoxelHorizonTileKey Key = FVoxelHorizonTileKey::Unpack(Id);
		if (Key.Level < UE_ARRAY_COUNT(DrawnByLevel)) { DrawnByLevel[Key.Level].Add(Key); }
		if (!Before.Contains(Id)) { DrawnChanges.Add(Key.Blocks()); }
	}
}

void FVoxelHorizonTiles::ReadDrawnTops(const FIntRect& Blocks, TFunctionRef<void(const FVoxelHorizonTileKey&, TConstArrayView<uint16>)> Visit) const
{
	ForEachDrawnIn(Blocks, UE_ARRAY_COUNT(DrawnByLevel), [this, &Visit](const FVoxelHorizonTileKey& Key)
	{
		const FTile* Tile = Tiles.Find(Key);
		if (Tile && !Tile->Tops.IsEmpty()) { Visit(Key, Tile->Tops); }
	});
}

void FVoxelHorizonTiles::ForEachDrawnIn(const FIntRect& Blocks, int32 BelowLevel, TFunctionRef<void(const FVoxelHorizonTileKey&)> Visit) const
{
	for (int32 Level = FMath::Min(BelowLevel, int32(UE_ARRAY_COUNT(DrawnByLevel))) - 1; Level >= 0; --Level)
	{
		const TArray<FVoxelHorizonTileKey>& Drawn = DrawnByLevel[Level];
		if (Drawn.IsEmpty()) { continue; }
		// The level's tiles under the rectangle: look each up, or go through the level's drawn tiles when they are fewer.
		const double Side = double(FVoxelHorizonTileKey::Cells) * double(int64(1) << Level);
		const FIntPoint Low(FMath::FloorToInt32(Blocks.Min.X / Side), FMath::FloorToInt32(Blocks.Min.Y / Side));
		const FIntPoint High(FMath::FloorToInt32((Blocks.Max.X - 1) / Side), FMath::FloorToInt32((Blocks.Max.Y - 1) / Side));
		if (int64(High.X - Low.X + 1) * (High.Y - Low.Y + 1) > Drawn.Num())
		{
			for (const FVoxelHorizonTileKey& Key : Drawn) { if (Key.Blocks().Intersect(Blocks)) { Visit(Key); } }
			continue;
		}
		for (int32 Z = Low.Y; Z <= High.Y; ++Z)
		{
			for (int32 X = Low.X; X <= High.X; ++X)
			{
				const FVoxelHorizonTileKey Key{X, Z, uint8(Level)};
				if (DrawnIds.Contains(Key.Pack())) { Visit(Key); }
			}
		}
	}
}

void FVoxelHorizonTiles::Upload(const FResult& Result, FTile& Tile)
{
	if (Result.bFromDisk) { ++Loaded; }
	else { ++Built; BuildSeconds += Result.Seconds; }
	ResidentSlots += Result.Mesh->Slots() - Tile.Slots;
	Tile.Metadata = FVoxelHorizonTileMetadata{Result.Mesh->Heights(), Result.Mesh->DetailError};
	Tile.Slots = Result.Mesh->Slots();
	Tile.Tops = TopsOf(*Result.Mesh);
	// A drawn tile rebuilt (an edit) changes what draws without changing which tiles draw.
	if (DrawnIds.Contains(Result.Key.Pack())) { DrawnChanges.Add(Result.Key.Blocks()); }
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
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonTiles_Evict);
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
	Tile.Tops.Empty();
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
	// A larger root can arrive before all its children. Keep their existing coverage (the tiles drawn under it last
	// time) while it builds.
	ForEachDrawnIn(Key.Blocks(), Key.Level, [this, &Drawn, Range](const FVoxelHorizonTileKey& Below)
	{
		const FVector2f* Previous = DrawnRanges.Find(Below.Pack());
		if (Previous) { DrawBuilt(Below, Drawn, FVector2f(FMath::Lerp(Range.X, Range.Y, Previous->X), FMath::Lerp(Range.X, Range.Y, Previous->Y))); }
	});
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
