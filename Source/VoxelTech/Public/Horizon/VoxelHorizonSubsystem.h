#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Containers/Queue.h"
#include "Containers/SortedMap.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "Horizon/VoxelHorizonCore.h"
#include "Horizon/VoxelHorizonView.h"
#include "VoxelHorizonSubsystem.generated.h"

class AVoxelHorizonActor;
class FMaterialResource;
class UMaterialInterface;
class UMaterialParameterCollection;
class UTexture2D;

/** Camera-centered distant terrain. Selection and upload stay on the game thread; generation does not. */
UCLASS()
class VOXELTECH_API UVoxelHorizonSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bActive && !IsTemplate(); }
	bool IsReady() const;
	void LogWorkStats() const;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;

private:
	struct FReady
	{
		enum class ESource : uint8 { Mesh, Detailed };
		TWeakObjectPtr<AVoxelHorizonActor> Actor;
		uint32 Revision = 0;
		int64 Bytes = 0;
		ESource Source = ESource::Mesh;
		TArray<float> Heights;
		FVector2f HeightBounds = FVector2f::ZeroVector;
		float CoarseningError = 0;
		bool bShoreline = true;
		TOptional<uint32> ParentRevision;
	};
	struct FNode
	{
		TOptional<FReady> Ready;
		TOptional<uint32> Pending;
		uint32 Revision = 0;
		double LastUsed = 0;
		TOptional<int64> RequiredBytes;
		TOptional<uint32> CostRevision;
		TOptional<uint32> SurfaceRevision;
		float SurfaceError = 0;
		bool bShoreline = true;
	};
	struct FResult
	{
		FIntVector Key;
		uint32 Revision;
		FVoxelHorizonMeshes Meshes;
		TOptional<uint32> ParentRevision;
	};
	struct FPreparation
	{
		FIntVector Key;
		uint32 Revision;
		TArray<FVoxelHorizonStrip> Strips;
		TArray<float> ParentHeights;
		TOptional<uint32> ParentRevision;
	};
	/** An edited chunk column's sections by level: 15 * 15 * 15 blocks, x fastest, then z, then y. */
	using FEditedLevels = TSortedMap<uint8, TArray<uint16>>;
	struct FQueuedTile { FIntVector Key; double Priority; bool bCovered = false; };
	void Start();
	void FollowEditedSections(UDbConnection* Net);
	void BuildGenerator(uint64 Seed);
	/** Takes the generator built for Seed, or drops it with its disk tiles when the world's seed changed meanwhile. */
	void FinishStart(TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Built, const FString& Error, uint64 Seed);
	bool RenderEnabled();
	void ReleaseDetailView();
	void HideMeshes();
	void Unbind();
	void UnbindTerrain();
	bool CreateMaterials();
	void Select(const FVector& Camera);
	void PredictView(double Now);
	bool ShouldPrefetch(const FIntVector& Key, const FBox& Bounds) const;
	void BuildDesiredCut(const FVector2D& Camera);
	bool TryRefineDesiredCut(const FIntVector& Key, const FVector2D& Camera, const TSet<FIntVector>& Previous,
		const TSet<FIntPoint>& Rendered, TArray<FQueuedTile>& Candidates, int64& CutBytes);
	void QueueSplit(const FIntVector& Key, const TSet<FIntVector>& Previous, const TSet<FIntPoint>& Rendered,
		TArray<FQueuedTile>& Candidates) const;
	bool IsCoveredForRefinement(const FIntVector& Key, const TSet<FIntPoint>& Rendered) const;
	static bool ColumnsCover(const FIntRect& Bounds, const TSet<FIntPoint>& Rendered);
	static bool OverlapsPins(const FIntVector& Key, const TSet<FIntVector>& Pins);
	TArray<FIntVector> SelectedChildren(const FIntVector& Key, const FVector2D& Camera) const;
	int64 EstimateBytes(const FIntVector& Key) const;
	void RecordMeshCost(const FIntVector& Key, uint32 Revision, int64 Bytes);
	void Prioritize();
	static bool HigherPriority(const FQueuedTile& A, const FQueuedTile& B);
	FBox PriorityBounds(const FIntVector& Key) const;
	double ProjectedPriority(const FIntVector& Key) const;
	double RequestPriority(const FIntVector& Key) const;
	FBox TileBounds(const FIntVector& Key) const;
	bool ShouldSplit(const FIntVector& Key) const;
	bool SurfaceNeedsDetail(const FIntVector& Key, const FBox& Bounds) const;
	void CaptureParent(FPreparation& Input) const;
	bool CanMorph(const FIntVector& Key, const FReady& Ready, const TSet<FIntVector>& Previous) const;
	void UpdateSeam(double DetailRadius);
	double ViewRange() const;
	void Collect(const FIntVector& Key, const FVector2D& Camera);
	void CacheCoverage();
	static void AddCachedAncestors(FIntVector Key, TSet<FIntVector>& Candidates);
	bool CachedChildrenCover(const FIntVector& Key) const;
	bool CachedCoverage(const FIntVector& Key) const;
	void PreserveCoarsening(const FIntVector& Key);
	void KeepCachedCoverage(const FIntVector& Key);
	bool InWorld(const FIntVector& Key) const;
	bool InView(const FIntVector& Key, const FVector2D& Camera) const;
	bool ChildrenCover(const FIntVector& Key) const;
	bool HasUploaded(const FIntVector& Key) const;
	bool HasMesh(const FIntVector& Key) const;
	void ResolveChildren(const FIntVector& Key, TSet<FIntVector>& Visible) const;
	void Resolve(const FIntVector& Key, TSet<FIntVector>& Visible) const;
	bool CanCover(const FIntVector& Key) const;
	TArray<FMaterialResource*, TInlineAllocator<2>> MaterialResources() const;
	bool MaterialsReady() const;
	void SubmitMaterialCompileJobs();
	void UpdateVisibility();
	void AnnounceReady(int32 VisibleCount);
	void UpdateCoverage(const FVector& Camera);
	void RefreshCoverageMask();
	void PrepareDetailedHandoff(const FVector& Camera, double Radius, TSet<FIntPoint>& Held);
	TOptional<FIntVector> DesiredLeaf(const FIntPoint& Column) const;
	void ReconcileDetailed(const TSet<FIntPoint>& Columns);
	static void DropSeamColumns(TSet<FIntPoint>& Columns, const FVector& Camera, double DetailRadius);
	void RetireDetailed(const FIntPoint& Column);
	void DirtyDetailed(const FIntPoint& Column);
	TArray<uint8> MakeCoverageMask(const TSet<FIntPoint>& Columns, const FIntPoint& Origin) const;
	static FIntPoint ChooseMaskOrigin(const FVector& Camera, const TSet<FIntPoint>& Columns);
	void UploadCoverage(const FIntPoint& Origin, const TArray<uint8>& Mask);
	void LaunchJobs();
	bool NeedsJob(const FIntVector& Key, FNode& Node);
	bool MayRefine(const FIntVector& Key) const;
	bool HasCurrentCoverage(const FIntVector& Key, const FNode& Node) const;
	bool MayRequest(const FIntVector& Key, const FNode& Node) const;
	bool IsEssential(const FIntVector& Key) const;
	bool UseDetailedColumn(const FIntVector& Key, FNode& Node);
	void Launch(const FIntVector& Key);
	void AddStrips(FPreparation& Input, int32 Index) const;
	void Dispatch(FPreparation Input);
	void Upload();
	void Accept(FResult Result);
	void Install(FNode& Node, FResult Result, int64 Bytes);
	bool AdmitResult(const FIntVector& Key, const FNode& Node, int64 Bytes);
	bool FitsAdmission(const FIntVector& Key, int64 Before, int64 After) const;
	bool MakeRoom(const FIntVector& Key, int64 Bytes);
	bool CanRelease(const FIntVector& Key, const FIntVector& Protected) const;
	bool MayReleaseCached(const FIntVector& Key, const FIntVector& Protected) const;
	bool PinnedForTransition(const FIntVector& Key) const;
	static bool IsDescendant(const FIntVector& Key, const FIntVector& Ancestor);
	static void PrioritizeReleases(TArray<FIntVector>& Keys, const FIntVector& Protected);
	int64 ReleasableBytes(const TArray<FIntVector>& Keys, const FIntVector& Protected) const;
	void Evict();
	void RetireCovered();
	bool MayEvict(const FIntVector& Key, const FNode& Node, double Now) const;
	bool HasReadyAncestor(FIntVector Key) const;
	void Retire(FNode& Node);
	void TrimBudget();
	void Invalidate(const FIntPoint& Column);
	void InvalidateLevel(const FIntPoint& Column, int32 Level);
	bool IsEditedSection(const FSectionType& Row) const;
	void RememberSection(const FSectionType& Row);
	static TArray<FIntVector> Children(const FIntVector& Key);
	static FIntVector Parent(const FIntVector& Key);
	static double Distance(const FIntVector& Key, const FVector2D& Camera);

	UFUNCTION()
	void Inserted(const FEventContext& Context, const FSectionType& Row);
	UFUNCTION()
	void Updated(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& Row);
	UFUNCTION()
	void Deleted(const FEventContext& Context, const FSectionType& Row);
	/**
	 * A new seed for this world: drops every far tile of the old one, in memory and on disk, and builds the generator
	 * again. Jobs still meshing for the old seed come back with an older revision, which Accept drops.
	 */
	UFUNCTION()
	void WorldUpdated(const FEventContext& Context, const FWorldType& OldRow, const FWorldType& NewRow);

	TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Core;
	TMap<FIntVector, FNode> Nodes;
	/** Sections players edited, by chunk column. Every other section equals the generator's output, so the horizon never reads it. */
	TMap<FIntPoint, FEditedLevels> EditedSections;
	TSet<FIntVector> Wanted;
	TSet<FIntVector> Split;
	TSet<FIntVector> DesiredSplits;
	TSet<FIntVector> VisibleNodes;
	/** Bottom-up cached coverage, independent of the desired tree and including empty ready tiles. */
	TSet<FIntVector> CachedCoverageNodes;
	/** Coarse leaves awaiting replacement; their cached descendants stay wanted until upload. */
	TSet<FIntVector> Coarsening;
	/** Desired leaves replacing full chunks that are temporarily held outside the detail radius. */
	TSet<FIntVector> DetailedHandoffs;
	TSet<FIntPoint> DetailedColumns;
	TArray<FIntVector> Roots;
	TArray<FQueuedTile> JobQueue;
	TArray<double> MeshCostByLevel;
	FVoxelHorizonView Projection;
	TQueue<FResult> Completed;
	int32 Jobs = 0;
	int64 ResidentBytes = 0;
	uint32 WorldId = 0;
	/** The seed the latest generator build started for; a build for any other seed is stale. */
	uint64 WorldSeed = 0;
	bool bActive = false;
	bool bRendering = true;
	bool bVisibilityDirty = false;
	bool bAnnouncedReady = false;
	double NextSelection = 0;
	double StartTime = 0;
	FVector View = FVector::ZeroVector;
	FVector PreviousView = FVector::ZeroVector;
	FVector PrefetchOffset = FVector::ZeroVector;
	double PreviousViewTime = 0;
	FIntPoint MaskOrigin = FIntPoint(MAX_int32, MAX_int32);
	double MaskRange = 0;
	TArray<uint8> LastMask;
	FDelegateHandle TablesHandle;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SolidMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> WaterMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> Parameters;
	UPROPERTY()
	TObjectPtr<UTexture2D> Coverage;
};
