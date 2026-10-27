#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "Horizon/VoxelHorizonCore.h"
#include "Horizon/Tiles/VoxelHorizonEdits.h"

class FVoxelHorizonCache;
class UVoxelHorizonComponent;

/** What a selection needs besides the shared rule: where the camera looks, to build what it sees first. */
struct FVoxelHorizonSelection
{
	FVoxelHorizonViewpoint View;
	/** Unit vector, in blocks' axes. */
	FVector Forward = FVector::ForwardVector;
	/** Cosine of the widest angle off Forward the camera sees. */
	double SeesWithin = 0;
	/** How many tiles may build at once, and the most graphics memory tiles may hold, in quad slots. */
	int32 Workers = 6;
	int64 SlotBudget = 0;
	/** Full generator columns read along each side of a coarse cell, and top surfaces read along each side besides. */
	uint32 Samples = 1;
	uint32 SurfaceSamples = 1;
};

/**
 * Far tiles on the game thread, after Voxy. The camera's position picks the wanted tiles (the shared rule in
 * crates/horizon); each is read from disk or built on a worker, coarse and near first, then uploaded. A wanted
 * tile draws until all its wanted children are ready, so nothing opens while it refines, and turning the camera
 * changes only what builds first.
 */
class FVoxelHorizonTiles
{
public:
	FVoxelHorizonTiles(TSharedRef<const FVoxelHorizonCore, ESPMode::ThreadSafe> InCore,
		TSharedRef<const FVoxelHorizonCache, ESPMode::ThreadSafe> InCache, UVoxelHorizonComponent& InTerrain);
	~FVoxelHorizonTiles();

	/** Picks the wanted tiles. Covered says whether near terrain draws all of a tile, which then needs none. */
	void Select(const FVoxelHorizonSelection& Selection, TFunctionRef<bool(const FVoxelHorizonTileKey&)> Covered);
	/** Uploads finished tiles, starts jobs and updates what draws; draws nothing until bShow (materials compiled). */
	void Tick(bool bShow);
	/** Whether tiles came in (the next selection may split them) or edits made some stale (it queues their rebuild)
	 *  since the last selection. */
	bool WantsSelection() const { return bWantsSelection; }
	/** Rises each time the drawn tiles change, so near terrain can hand over the columns they now cover. */
	uint32 GetDrawnRevision() const { return DrawnRevision; }
	/** The blocks (x, z) where what draws changed since the last call: tiles that came in or went, and drawn tiles
	 *  rebuilt. The voxel lighting reads far land's tops there again. */
	TArray<FIntRect> TakeDrawnChanges() { return MoveTemp(DrawnChanges); }
	/** The drawn tiles reaching into a rectangle of blocks (x, z), coarse ones first, each with the top of its 30 by 30
	 *  cells (x fastest, then z: just above the highest solid face looking up, 0 for none). */
	void ReadDrawnTops(const FIntRect& Blocks, TFunctionRef<void(const FVoxelHorizonTileKey&, TConstArrayView<uint16>)> Visit) const;

	FVoxelHorizonEdits& GetEdits() { return Edits; }
	/** Rebuilds the tiles an edit of this chunk column touches, once edits stop coming for a moment (a burst of
	 *  /setblock lines rebuilds each tile once); each keeps drawing until its new one is ready. */
	void Invalidate(const FIntPoint& Chunk);
	/** Whether far terrain over the chunk column draws as finely as wanted, or has nothing to draw there. */
	bool IsSettled(const FIntPoint& Chunk) const;
	/** Canonical level-0 coverage has completely replaced its parent and reflects the current edits. */
	bool IsBoundaryReady(const FIntPoint& Chunk) const;
	/** Every wanted root draws. */
	bool IsReady() const;
	/** Nothing waits to build or is building: far terrain draws everywhere as finely as wanted. */
	bool IsComplete() const { return Queue.IsEmpty() && Running == 0 && StaleChunks.IsEmpty() && !bWantsSelection && !bTransitioning; }
	FString Stats() const;

private:
	struct FJob
	{
		TAtomic<bool> bCancelled{false};
		uint32 Revision = 0;
	};
	using FJobPtr = TSharedPtr<FJob, ESPMode::ThreadSafe>;

	struct FResult
	{
		FVoxelHorizonTileKey Key;
		FJobPtr Job;
		TSharedPtr<const FVoxelHorizonTileMesh, ESPMode::ThreadSafe> Mesh;
		double Seconds = 0;
		bool bFromDisk = false;
	};
	using FResults = TQueue<FResult, EQueueMode::Mpsc>;

	struct FTile
	{
		/** Set once built and uploaded. */
		TOptional<FVoxelHorizonTileMetadata> Metadata;
		int64 Slots = 0;
		/** The top of each of its cells, from its faces looking up (TopsOf). */
		TArray<uint16> Tops;
		/** Raised when its edits change; a build of an older revision is rebuilt. */
		uint32 Revision = 0;
		uint32 BuiltRevision = 0;
		FJobPtr Job;
		double LastWanted = 0;

		/** Built from its latest edits. */
		bool IsCurrent() const { return Metadata.IsSet() && BuiltRevision == Revision; }
		/** Out of date and with no job on it. */
		bool NeedsBuild() const { return !Job && !IsCurrent(); }
	};

	struct FCandidate
	{
		FVoxelHorizonTileKey Key;
		double Priority;
	};

	/** Gives a built tile's height span and detail error in Out; false for a tile not built yet. */
	bool MetadataOf(const FVoxelHorizonTileKey& Key, FVoxelHorizonTileMetadata& Out) const;
	/** Replaces the wanted tiles, their roots and the covered ones with the list's. */
	void StoreWanted(const TArray<FVoxelHorizonWanted>& List, TFunctionRef<bool(const FVoxelHorizonTileKey&)> CoveredBy);
	/** Queues the wanted tiles that need a build, the highest priority first. */
	void QueueBuilds(const FVoxelHorizonSelection& Selection, double Now);
	/** Cancels the jobs of tiles no longer wanted or now covered by near terrain. */
	void CancelUnwanted();
	void Accept(int32 Limit);
	/** Records a finished build and sends its mesh to the graphics card. */
	void Upload(const FResult& Result, FTile& Tile);
	/** Starts queued builds while workers are free. */
	void LaunchQueued();
	/** Applies the edits that arrived, once they paused for EditQuietSeconds or the first waited EditMostSeconds. */
	void ApplyStaleEdits();
	void InvalidateNow(const FIntPoint& Chunk);
	void Launch(const FVoxelHorizonTileKey& Key, FTile& Tile, uint32 Samples, uint32 SurfaceSamples);
	void Evict(int64 Budget);
	/** Releases the tiles nobody wants that were never built or are past KeepSeconds; returns the other idle ones. */
	TArray<FVoxelHorizonTileKey> ReleaseExpired(double Now);
	void Release(const FVoxelHorizonTileKey& Key, FTile& Tile);
	/** The tiles to draw, found from the roots down. */
	TArray<FVoxelHorizonDrawTile> ResolveRoots();
	void RefreshDrawRoots();
	void Resolve(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range);
	void ResolveChildren(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range);
	void DrawBuilt(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range) const;
	float TransitionProgress(const FVoxelHorizonTileKey& Key, bool bSplit);
	bool IsFullyDrawn(const FVoxelHorizonTileKey& Key) const;
	bool IsCurrentAndFullyDrawn(const FVoxelHorizonTileKey& Key) const;
	bool HasPendingBoundaryEdits(const FVoxelHorizonTileKey& Key) const;
	void ApplyDrawn(TArray<FVoxelHorizonDrawTile> Drawn);
	/** Notes where what draws changed against the tiles drawn Before, and sorts the drawn tiles by level. */
	void NoteDrawnChanges(const TSet<uint64>& Before);
	/** The tiles drawn last below BelowLevel reaching into a rectangle of blocks, coarse ones first. */
	void ForEachDrawnIn(const FIntRect& Blocks, int32 BelowLevel, TFunctionRef<void(const FVoxelHorizonTileKey&)> Visit) const;
	bool IsPinned(const FVoxelHorizonTileKey& Key, const FTile& Tile) const;
	/** Every wanted child of the tile can draw. */
	bool ChildrenReady(const FVoxelHorizonTileKey& Key) const;
	bool IsBuilt(const FVoxelHorizonTileKey& Key) const;
	bool IntersectsWorld(const FVoxelHorizonTileKey& Key) const;
	void DrawFallback(const FVoxelHorizonTileKey& Key, TArray<FVoxelHorizonDrawTile>& Drawn, FVector2f Range) const;
	bool IsReadyOrCovered(const FVoxelHorizonTileKey& Key) const;
	bool IsRootReady(const FVoxelHorizonTileKey& Key) const;
	double Priority(const FVoxelHorizonTileKey& Key, const FVoxelHorizonSelection& Selection) const;

	TSharedRef<const FVoxelHorizonCore, ESPMode::ThreadSafe> Core;
	TSharedRef<const FVoxelHorizonCache, ESPMode::ThreadSafe> Cache;
	TSharedRef<FResults, ESPMode::ThreadSafe> Results;
	UVoxelHorizonComponent& Terrain;
	FVoxelHorizonEdits Edits;
	TMap<FVoxelHorizonTileKey, FTile> Tiles;
	/** The latest selection: each wanted tile and whether it splits, and the ones near terrain covers. */
	TMap<FVoxelHorizonTileKey, bool> Wanted;
	TArray<FVoxelHorizonTileKey> Roots;
	TSet<FVoxelHorizonTileKey> Covered;
	TArray<FCandidate> Queue;
	TSet<uint64> DrawnIds;
	TArray<FVoxelHorizonDrawTile> DrawnTiles;
	/** The drawn tiles by level, and where what draws changed since TakeDrawnChanges. */
	TArray<FVoxelHorizonTileKey> DrawnByLevel[16];
	TArray<FIntRect> DrawnChanges;
	/** Keep the previous root level visible while replacement roots are still building. */
	TArray<FVoxelHorizonTileKey> DrawRoots;
	TMap<uint64, FVector2f> DrawnRanges;
	struct FTransition { float Progress = 0; double SampleTime = 0; };
	TMap<FVoxelHorizonTileKey, FTransition> Transitions;
	TSet<FVoxelHorizonTileKey> VisitedTransitions;
	double ResolveTime = 0;
	bool bTransitioning = false;
	FVoxelHorizonSelection Last;
	/** The pixel error the last selection drew at, raised from the requested one when it wanted too many tiles. */
	double CappedPixelError = 0;
	int64 ResidentSlots = 0;
	int32 Running = 0;
	/** Chunk columns edited since the last rebuild, and when the first and the latest edit came. */
	TSet<FIntPoint> StaleChunks;
	double FirstStale = 0;
	double LatestStale = 0;
	bool bWantsSelection = false;
	uint32 DrawnRevision = 0;
	bool bDrawDirty = true;
	bool bShown = false;
	int64 Built = 0;
	int64 Loaded = 0;
	int64 Cancelled = 0;
	double BuildSeconds = 0;
};
