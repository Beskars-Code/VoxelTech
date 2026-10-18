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
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UTexture2D;
class FVoxelHorizonSourceStore;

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
	/** Effective finite view radius in meters, or zero when no distance haze is needed. */
	double GetFogRange() const;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;

private:
	struct FRequest
	{
		explicit FRequest(uint32 InRevision) : Revision(InRevision) {}
		uint32 Revision;
		TAtomic<bool> Cancelled{false};
		TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work;
		TArray<FSHAHash> SourcePins;
		bool bOptional = false;
	};
	using FRequestPtr = TSharedPtr<FRequest, ESPMode::ThreadSafe>;
	struct FReady
	{
		enum class ESource : uint8 { Mesh, Detailed };
		TWeakObjectPtr<AVoxelHorizonActor> Actor;
		uint32 Revision = 0;
		int64 Bytes = 0;
		ESource Source = ESource::Mesh;
		FVoxelHorizonVolumePtr Volume;
	};
	struct FNode
	{
		TOptional<FReady> Ready;
		FRequestPtr Pending;
		uint32 Revision = 0;
		double LastUsed = 0;
		double LastCostUse = 0;
		TOptional<int64> RequiredBytes;
		int64 SourceBytes = 32768;
		bool bSourceMeasured = false;
		TOptional<uint32> CostRevision;
		TOptional<uint32> SurfaceRevision;
		FVector2f SurfaceHeightBounds = FVector2f::ZeroVector;
		float SurfaceError = 0;
		bool bShoreline = true;
		bool bUniformWater = false;
		double RetryAfter = 0;
		uint32 OutputScale = 0;
		FVoxelHorizonVolumePtr Source;
		bool bSourceDirty = true;
	};
	struct FResult
	{
		FIntVector Key;
		uint32 Revision;
		TOptional<FVoxelHorizonMeshes> Meshes;
		FVoxelHorizonVolumePtr Volume;
		FSHAHash BaseKey;
		FSHAHash CapturedFingerprint;
		FSHAHash ActualFingerprint;
		FString Error;
		bool bFaces = false;
		FRequestPtr Request;
		double Seconds = 0;
	};
	struct FPreparation
	{
		FIntVector Key;
		uint32 Revision;
		FVoxelHorizonSourceInput Source;
		FVoxelHorizonVolumePtr Existing;
		FSHAHash BaseKey;
		FSHAHash CapturedFingerprint;
		FSHAHash ActualFingerprint;
		uint64 MaxFaces = 0;
		bool bFaces = true;
		FRequestPtr Request;
	};
	using FEditedLevels = TSortedMap<uint8, TSharedRef<const FVoxelHorizonEditedSection, ESPMode::ThreadSafe>>;
	struct FQueuedTile { FIntVector Key; double Priority; bool bCovered = false; };
	void Start();
	bool CanStart() const;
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
	UMaterialInstanceDynamic* CreateTileMaterial(UMaterialInterface* Material);
	void Select(const FVector& Camera);
	void PredictView(double Now);
	bool ShouldPrefetch(const FIntVector& Key, const FBox& Bounds) const;
	void BuildDesiredCut(const FVector2D& Camera);
	int64 DesiredRootBytes() const;
	bool TryRefineDesiredCut(const FIntVector& Key, const FVector2D& Camera, const TSet<FIntVector>& Previous,
		const TSet<FIntPoint>& Rendered, TArray<FQueuedTile>& Candidates, int64& CutBytes);
	void QueueSplit(const FIntVector& Key, const TSet<FIntVector>& Previous, const TSet<FIntPoint>& Rendered,
		TArray<FQueuedTile>& Candidates) const;
	bool IsCoveredForRefinement(const FIntVector& Key, const TSet<FIntPoint>& Rendered) const;
	static bool ColumnsCover(const FIntRect& Bounds, const TSet<FIntPoint>& Rendered);
	TArray<FIntVector> SelectedChildren(const FIntVector& Key, const FVector2D& Camera) const;
	void RetainCostMetadata(const TArray<FIntVector>& Keys);
	int64 EstimateBytes(const FIntVector& Key) const;
	int64 RetainedSplitBytes(const FIntVector& Key) const;
	void RecordMeshCost(const FIntVector& Key, uint32 Revision, int64 Bytes);
	void RecordSurface(FNode& Node, const FIntVector& Key, uint32 Revision, const FVoxelHorizonSurface& Surface);
	void Prioritize();
	static bool HigherPriority(const FQueuedTile& A, const FQueuedTile& B);
	FBox PriorityBounds(const FIntVector& Key) const;
	double ProjectedPriority(const FIntVector& Key) const;
	double RequestPriority(const FIntVector& Key) const;
	FBox TileBounds(const FIntVector& Key) const;
	bool ShouldSplit(const FIntVector& Key) const;
	bool SurfaceNeedsDetail(const FIntVector& Key, const FBox& Bounds) const;
	bool SurfaceErrorNeedsDetail(const FNode& Node, const FBox& Bounds, double Pixels, double Limit) const;
	bool HasEditedColumns(const FIntVector& Key) const;
	void UpdateSeam(double DetailRadius);
	double ViewRange() const;
	double RequestedRange() const;
	TArray<FIntVector> ChooseRoots(const FVector2D& Camera, double Radius) const;
	TArray<FIntVector> RootsAtLevel(const FVector2D& Camera, double Radius, int32 Level) const;
	bool RootsFit(const TArray<FIntVector>& Keys) const;
	bool ValidateRoots(const TArray<FIntVector>& Keys);
	void CaptureRootPins();
	TSet<FIntVector> MinimumRootFallback() const;
	void ConstrainTransitionCut();
	int64 FallbackBytes(const TArray<FIntVector>& Replacement) const;
	int64 AdmissionBudget() const;
	void UpdateAdmissionBudget();
	void StageRoots(const FVector2D& Camera);
	bool PendingRootsReady() const;
	bool IsRenderingRoot(const FIntVector& Key) const;
	int32 ContainingRootLevel(const FIntVector& Key) const;
	void Collect(const FIntVector& Key, const FVector2D& Camera);
	void CacheCoverage();
	void AddCachedAncestors(FIntVector Key, TSet<FIntVector>& Candidates) const;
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
	TArray<FMaterialResource*, TInlineAllocator<3>> MaterialResources() const;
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
	bool IsEssential(const FIntVector& Key) const;
	bool UseDetailedColumn(const FIntVector& Key, FNode& Node);
	bool Launch(const FIntVector& Key);
	bool NeedsFaces(const FIntVector& Key, const FNode& Node) const;
	bool ReadyMatchesSource(const FNode& Node, const FVoxelHorizonVolumePtr& Volume) const;
	FVoxelHorizonSourceInput SourceInput(const FIntVector& Key, bool bChildren) const;
	FVoxelHorizonVolumePtr CurrentSource(const FVoxelHorizonSourceInput& Input) const;
	void RefreshNodeSource(const FIntVector& Key, FNode& Node);
	void CaptureChildren(FVoxelHorizonSourceInput& Input) const;
	bool PrepareWork(FPreparation& Input);
	bool ReservePreparedWork(FPreparation& Input);
	int64 PreparedWorkLimit(const FPreparation& Input) const;
	uint64 WorkBytes(uint64 Runs, uint64 Faces, uint64 Sections) const;
	static bool ReduceWorkLimits(FPreparation& Input);
	void RefreshSourcePins();
	void ReleaseSourceRefs();
	void RefreshSourceWanted();
	void RefreshDetailedCoverage();
	void AddOptionalSources();
	TArray<FIntVector> OptionalGroups() const;
	bool DetailedGroup(const FIntVector& Group) const;
	TArray<FIntVector> GroupSources(const FIntVector& Group) const;
	int64 OptionalGroupBytes(const TArray<FIntVector>& Keys) const;
	void TrimOptionalWarming();
	void PinSourceDependencies(const FIntVector& Key, TSet<FSHAHash>& Pins) const;
	void PinReadySources(TSet<FSHAHash>& Pins) const;
	void PinPendingSources(TSet<FSHAHash>& Pins) const;
	void CaptureSourcePins(FPreparation& Input) const;
	bool OptionalMayLaunch() const;
	bool CoverageWaiting() const;
	bool CoverageNeedsWork(const FIntVector& Key, const FNode& Node) const;
	void PrioritizeWarming();
	bool HasOptionalWarming() const;
	bool OptionalWorkPending() const;
	bool WantsFaces(const FIntVector& Key) const;
	void PublishSource(const FResult& Result);
	void DirtyParentSource(const FIntVector& Key);
	void RecordFailure(const FResult& Result, FNode& Node);
	void AcceptFaces(FNode& Node, FResult Result);
	void Dispatch(FPreparation Input);
	void CancelObsoleteJobs();
	void CancelAllJobs();
	void RecordCompletion(const FResult& Result);
	FNode* TakeRequest(const FResult& Result);
	bool IsCurrentResult(const FResult& Result, const FNode& Node) const;
	void Upload();
	void Accept(FResult Result);
	void Install(FNode& Node, FResult Result, int64 Bytes);
	bool AdmitResult(const FIntVector& Key);
	bool FitsAdmission(const FIntVector& Key) const;
	bool MakeRoom(const FIntVector& Key);
	bool CanRelease(const FIntVector& Key, const FIntVector& Protected) const;
	bool MayReleaseCached(const FIntVector& Key, const FIntVector& Protected) const;
	bool PinnedForTransition(const FIntVector& Key) const;
	static bool IsDescendant(const FIntVector& Key, const FIntVector& Ancestor);
	static void PrioritizeReleases(TArray<FIntVector>& Keys, const FIntVector& Protected);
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
	/** Maintains tile membership for edited columns, including the sampled one-stride border. */
	void UpdateEditedCoverage(const FIntPoint& Column, int32 Delta);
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
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> VolumeMemory = MakeShared<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe>();
	TSharedPtr<FVoxelHorizonSourceStore> Sources;
	TMap<FIntVector, FNode> Nodes;
	/** Sections players edited, by chunk column. Every other section equals the generator's output, so the horizon never reads it. */
	TMap<FIntPoint, FEditedLevels> EditedSections;
	TMap<FIntVector, TSet<FIntPoint>> EditedColumnsByTile;
	TSet<FIntVector> Wanted;
	TSet<FIntVector> SourceWanted;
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
	TArray<FIntVector> PendingRoots;
	TSet<FIntVector> RootTransitionPins;
	double CoveredRange = 0;
	double PendingRange = 0;
	double OptionalResumeAfter = 0;
	int64 AdmissionCeiling = 0;
	bool bReportedRootLimit = false;
	TArray<FQueuedTile> JobQueue;
	TArray<double> MeshCostByLevel;
	FVoxelHorizonView Projection;
	TQueue<FResult> Completed;
	int32 Jobs = 0;
	int64 LaunchedJobs = 0;
	int64 FinishedJobs = 0;
	int64 CancelledJobs = 0;
	double WorkerSeconds = 0;
	double CancelledSeconds = 0;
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
	TObjectPtr<UMaterialInterface> CutoutMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> WaterMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> Parameters;
	UPROPERTY()
	TObjectPtr<UTexture2D> Coverage;
};
