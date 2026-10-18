#include "Horizon/VoxelHorizonSubsystem.h"

#include "Async/Async.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Horizon/VoxelHorizonActor.h"
#include "Horizon/Cache/VoxelHorizonSourceStore.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "MaterialShared.h"
#include "RHIGlobals.h"
#include "ShaderCore.h"
#include "Sky/VoxelSkySubsystem.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"
#include "ModuleBindings/Tables/SectionTable.g.h"
#include "ModuleBindings/Tables/WorldTable.g.h"
#include "Terrain/VoxelTerrainSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	TAutoConsoleVariable<int32> Enabled(TEXT("voxel.Horizon"), 1, TEXT("Draw generated distant terrain."));
	TAutoConsoleVariable<float> Range(TEXT("voxel.Horizon.Distance"), 8000.f, TEXT("Distant terrain radius in meters. Zero covers the whole world without a distance fog limit."));
	TAutoConsoleVariable<float> PixelError(TEXT("voxel.Horizon.PixelError"), 2.f, TEXT("Projected terrain cell size in pixels (2..32). Smaller values add detail."));
	TAutoConsoleVariable<float> DetailRange(TEXT("voxel.Horizon.DetailDistance"), 384.f, TEXT("Radius of detailed terrain in meters (60..750)."));
	TAutoConsoleVariable<int32> Workers(TEXT("voxel.Horizon.Workers"), 4, TEXT("Maximum simultaneous horizon mesh jobs (1..4)."));
	TAutoConsoleVariable<int32> Uploads(TEXT("voxel.Horizon.Uploads"), 2, TEXT("Maximum tile uploads per frame (1..4)."));
	TAutoConsoleVariable<int32> CacheMiB(TEXT("voxel.Horizon.CacheMiB"), 768, TEXT("Horizon source, face and reserved-work payload budget in MiB (32..1024)."));
	TAutoConsoleVariable<float> PrefetchSeconds(TEXT("voxel.Horizon.PrefetchSeconds"), 0.75f, TEXT("Camera-motion lookahead in seconds (0..2). Zero disables speculative refinement."));
	TAutoConsoleVariable<int32> ErrorLOD(TEXT("voxel.Horizon.ErrorLOD"), 0, TEXT("Let flat terrain keep cells twice the pixel size, splitting only on measured height error."));
	TAutoConsoleVariable<float> SeamPull(TEXT("voxel.Horizon.SeamPull"), 0.00001f, TEXT("Uniform camera-ray depth bias (0..0.03). Zero disables it; keep this small to avoid exposing skirts over detailed terrain."));
	constexpr int32 MaxSourceLevel = 13;
	constexpr int32 MaskSide = 128;
	constexpr int32 SectionSide = 15;
	constexpr int32 SectionVolume = SectionSide * SectionSide * SectionSide;
	/** The seam where far terrain takes over from detailed chunks (UpdateSeam): it fades in over them across the last
	 *  SeamShare of the detailed radius, covers them out to SeamOverhang centimeters past it (a drawn column reaches at
	 *  most its diagonal, 21 m, farther). A small uniform ray bias separates coincident far and detailed faces. */
	constexpr float SeamShare = 0.125f;
	constexpr float SeamOverhang = 3000.f;
	constexpr double CostMetadataSeconds = 15.0;

	int64 Budget() { return static_cast<int64>(FMath::Clamp(CacheMiB.GetValueOnGameThread(), 32, 1024)) * 1024 * 1024; }
	int32 FloorDiv(int32 Value, int32 Divisor) { return FMath::FloorToInt(static_cast<double>(Value) / Divisor); }
	UDbConnection* Connection(UWorld* World)
	{
		return World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	}
}

bool UVoxelHorizonSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

TStatId UVoxelHorizonSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelHorizonSubsystem, STATGROUP_Tickables);
}

void UVoxelHorizonSubsystem::LogWorkStats() const
{
	const int64 Charged = VolumeMemory->Bytes();
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon workload: visible=%d nodes=%d wanted=%d jobs=%d charged=%.2f MiB active_faces=%.2f"),
		VisibleNodes.Num(), Nodes.Num(), Wanted.Num(), Jobs, Charged / 1048576.0, ResidentBytes / 1048576.0);
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon workers: launched=%lld completed=%lld cancelled=%lld active=%d worker_seconds=%.3f cancelled_seconds=%.3f"),
		LaunchedJobs, FinishedJobs, CancelledJobs, Jobs, WorkerSeconds, CancelledSeconds);
	if (Core) { UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon disk cache: %s"), *Core->CacheStats()); }
}

void UVoxelHorizonSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	bActive = true;
	MeshCostByLevel.Init(256.0 * 1024.0, MaxSourceLevel + 1);
	World.GetSubsystem<UVoxelTerrainSubsystem>()->OnCoreReady.AddUObject(this, &UVoxelHorizonSubsystem::Start);
	UVoxelConnectionSubsystem* Net = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Net->AreTablesReady()) { Start(); return; }
	TablesHandle = Net->OnTablesReady.AddUObject(this, &UVoxelHorizonSubsystem::Start);
}

bool UVoxelHorizonSubsystem::CanStart() const
{
	return bActive && StartTime <= 0 && GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetCore().IsValid();
}

void UVoxelHorizonSubsystem::Start()
{
	if (!CanStart()) { return; }
	UDbConnection* Net = Connection(GetWorld());
	const TArray<FWorldType> Worlds = Net->Db->World->Iter();
	const FString Type = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldType();
	if (Type.IsEmpty()) { return; }
	const FWorldType* World = Worlds.FindByPredicate([&Type](const auto& Row) { return Row.WorldType == Type; });
	if (!World) { UE_LOG(LogVoxelTerrain, Error, TEXT("Horizon: home world is unavailable.")); return; }
	WorldId = World->Id;
	const uint64 Seed = World->Seed;
	if (!CreateMaterials()) { bActive = false; return; }
	FollowEditedSections(Net);
	Net->Db->World->OnUpdate.AddDynamic(this, &UVoxelHorizonSubsystem::WorldUpdated);
	BuildGenerator(Seed);
}

void UVoxelHorizonSubsystem::FollowEditedSections(UDbConnection* Net)
{
	Net->Db->Section->OnInsert.AddDynamic(this, &UVoxelHorizonSubsystem::Inserted);
	Net->Db->Section->OnUpdate.AddDynamic(this, &UVoxelHorizonSubsystem::Updated);
	Net->Db->Section->OnDelete.AddDynamic(this, &UVoxelHorizonSubsystem::Deleted);
	for (const FSectionType& Row : Net->Db->Section->Iter())
	{
		if (IsEditedSection(Row)) { RememberSection(Row); }
	}
}

void UVoxelHorizonSubsystem::BuildGenerator(uint64 Seed)
{
	UDbConnection* Net = Connection(GetWorld());
	TArray<FDefinitionFileType> Files = Net->Db->DefinitionFile->Iter();
	TArray<FBlockPaletteType> Palette = Net->Db->BlockPalette->Iter();
	auto Surface = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetCore();
	auto Ledger = VolumeMemory;
	TWeakObjectPtr<UVoxelHorizonSubsystem> Weak(this);
	WorldSeed = Seed;
	StartTime = FPlatformTime::Seconds();
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon: preparing generator for world %u, seed %llu on a worker"), WorldId, Seed);
	Async(EAsyncExecution::ThreadPool, [Weak, Files = MoveTemp(Files), Palette = MoveTemp(Palette), Surface, Ledger, Seed, Enqueued = StartTime]()
	{
		const double WorkerBegan = FPlatformTime::Seconds();
		FString Error;
		auto Built = FVoxelHorizonCore::Create(Files, Palette, *Surface, Seed, Ledger, Error);
		const double WorkerFinished = FPlatformTime::Seconds();
		UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon generator worker: queue %.3f seconds, create %.3f seconds"),
			WorkerBegan - Enqueued, WorkerFinished - WorkerBegan);
		AsyncTask(ENamedThreads::GameThread, [Weak, Built = MoveTemp(Built), Error, WorkerFinished, Seed]()
		{
			UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon generator completion: game-thread wait %.3f seconds"),
				FPlatformTime::Seconds() - WorkerFinished);
			if (Weak.IsValid() && Weak->bActive) { Weak->FinishStart(Built, Error, Seed); }
		});
	});
}

void UVoxelHorizonSubsystem::FinishStart(TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Built, const FString& Error, uint64 Seed)
{
	if (Seed != WorldSeed)
	{
		if (Built) { Built->DiscardCache(); }
		return;
	}
	if (!Built) { UE_LOG(LogVoxelTerrain, Error, TEXT("Horizon: %s"), *Error); bActive = false; return; }
	Core = MoveTemp(Built);
	Sources = MakeShared<FVoxelHorizonSourceStore>();
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon: generator ready in %.2f seconds; radius %.0f m, mesh budget %d MiB"),
		FPlatformTime::Seconds() - StartTime, ViewRange(), CacheMiB.GetValueOnGameThread());
}

bool UVoxelHorizonSubsystem::CreateMaterials()
{
	UMaterialInterface* Solid = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Horizon/M_VoxelHorizon.M_VoxelHorizon"));
	UMaterialInterface* Water = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Horizon/M_VoxelHorizonWater.M_VoxelHorizonWater"));
	UMaterialInterface* Cutout = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Horizon/M_VoxelHorizonCutout.M_VoxelHorizonCutout"));
	if (!Solid || !Cutout || !Water)
	{
		UE_LOG(LogVoxelTerrain, Error, TEXT("Horizon materials missing. Run Tools/assets/setup_horizon_assets.py with the editor closed."));
		return false;
	}
	Parameters = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Horizon/MPC_Horizon.MPC_Horizon"));
	if (!Parameters) { return false; }
	Coverage = UTexture2D::CreateTransient(MaskSide, MaskSide, PF_G8, TEXT("HorizonDetailedCoverage"));
	Coverage->SRGB = false;
	Coverage->Filter = TF_Nearest;
	Coverage->AddressX = TA_Clamp;
	Coverage->AddressY = TA_Clamp;
	auto& Mip = Coverage->GetPlatformData()->Mips[0];
	void* Pixels = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memzero(Pixels, MaskSide * MaskSide);
	Mip.BulkData.Unlock();
	Coverage->UpdateResource();
	SolidMaterial = CreateTileMaterial(Solid);
	CutoutMaterial = CreateTileMaterial(Cutout);
	WaterMaterial = CreateTileMaterial(Water);
	return true;
}

UMaterialInstanceDynamic* UVoxelHorizonSubsystem::CreateTileMaterial(UMaterialInterface* Material)
{
	auto* Tiles = UMaterialInstanceDynamic::Create(Material, this);
	Tiles->SetTextureParameterValue(TEXT("DetailedCoverage"), Coverage);
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->BindTileAtlas(*Tiles);
	return Tiles;
}

void UVoxelHorizonSubsystem::Tick(float DeltaTime)
{
	if (!Core) { return; }
	Upload();
	if (!RenderEnabled()) { return; }
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player) { return; }
	FRotator Rotation;
	Player->GetPlayerViewPoint(View, Rotation);
	const double Now = FPlatformTime::Seconds();
	if (Now >= NextSelection)
	{
		PredictView(Now);
		Projection.Update(*Player, View);
		Select(View);
		UpdateCoverage(View);
		CancelObsoleteJobs();
		Prioritize();
		Evict();
		NextSelection = Now + 0.25;
	}
	if (bVisibilityDirty) { UpdateVisibility(); }
	LaunchJobs();
}

bool UVoxelHorizonSubsystem::RenderEnabled()
{
	if (Enabled.GetValueOnGameThread())
	{
		if (!bRendering) { bRendering = true; NextSelection = 0; bVisibilityDirty = true; }
		return true;
	}
	if (!bRendering) { return false; }
	bRendering = false;
	CancelAllJobs();
	HideMeshes();
	ReleaseDetailView();
	return false;
}

void UVoxelHorizonSubsystem::ReleaseDetailView()
{
	DetailedHandoffs.Reset();
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->SetDetailView(View, 1.0e20);
}

void UVoxelHorizonSubsystem::HideMeshes()
{
	VisibleNodes.Reset();
	for (auto& Pair : Nodes)
	{
		if (!Pair.Value.Ready.IsSet()) { continue; }
		if (Pair.Value.Ready->Actor.IsValid()) { Pair.Value.Ready->Actor->SetActorHiddenInGame(true); }
	}
}

TArray<FIntVector> UVoxelHorizonSubsystem::Children(const FIntVector& Key)
{
	const FIntVector Base(Key.X * 2, Key.Y * 2, Key.Z - 1);
	return {Base, Base + FIntVector(1, 0, 0), Base + FIntVector(0, 1, 0), Base + FIntVector(1, 1, 0)};
}

FIntVector UVoxelHorizonSubsystem::Parent(const FIntVector& Key)
{
	return FIntVector(FloorDiv(Key.X, 2), FloorDiv(Key.Y, 2), Key.Z + 1);
}

double UVoxelHorizonSubsystem::Distance(const FIntVector& Key, const FVector2D& Camera)
{
	const double Span = FVoxelHorizonCore::Span(Key);
	const double X = FMath::Max(FMath::Abs(Camera.X - (Key.X + 0.5) * Span) - Span * 0.5, 0.0);
	const double Y = FMath::Max(FMath::Abs(Camera.Y - (Key.Y + 0.5) * Span) - Span * 0.5, 0.0);
	return FMath::Sqrt(X * X + Y * Y);
}

void UVoxelHorizonSubsystem::Select(const FVector& Camera)
{
	const FVector2D Center(Camera.X / 100.0, Camera.Y / 100.0);
	StageRoots(Center);
	Wanted.Reset(); Split.Reset(); CacheCoverage();
	if (PendingRoots.IsEmpty()) { BuildDesiredCut(Center); }
	Coarsening.Reset();
	for (const auto& Root : Roots) { Collect(Root, Center); }
	for (const auto& Root : PendingRoots) { Wanted.Add(Root); Nodes.FindOrAdd(Root).LastUsed = FPlatformTime::Seconds(); }
	RefreshDetailedCoverage();
	RefreshSourceWanted();
	RefreshSourcePins();
	bVisibilityDirty = true;
}

void UVoxelHorizonSubsystem::BuildDesiredCut(const FVector2D& Camera)
{
	const TSet<FIntVector> Previous = MoveTemp(DesiredSplits);
	DesiredSplits.Reset();
	TSet<FIntPoint> Rendered;
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetRenderedChunks(Rendered);
	TArray<FQueuedTile> Candidates;
	TArray<FQueuedTile> Deferred;
	int64 CutBytes = DesiredRootBytes();
	for (const auto& Root : Roots)
	{
		QueueSplit(Root, Previous, Rendered, Candidates);
	}
	while (!Candidates.IsEmpty())
	{
		FQueuedTile Candidate;
		Candidates.HeapPop(Candidate, HigherPriority, EAllowShrinking::No);
		const int64 Before = CutBytes;
		if (!TryRefineDesiredCut(Candidate.Key, Camera, Previous, Rendered, Candidates, CutBytes)) { Deferred.Add(Candidate); }
		if (CutBytes >= Before) { continue; }
		for (const auto& Retry : Deferred) { Candidates.HeapPush(Retry, HigherPriority); }
		Deferred.Reset();
	}
}

bool UVoxelHorizonSubsystem::TryRefineDesiredCut(const FIntVector& Key, const FVector2D& Camera,
	const TSet<FIntVector>& Previous, const TSet<FIntPoint>& Rendered, TArray<FQueuedTile>& Candidates, int64& CutBytes)
{
	const TArray<FIntVector> Next = SelectedChildren(Key, Camera);
	RetainCostMetadata(Next);
	int64 ChildBytes = 0;
	for (const auto& Child : Next) { ChildBytes += EstimateBytes(Child); }
	const int64 RefinedBytes = CutBytes - EstimateBytes(Key) + RetainedSplitBytes(Key) + ChildBytes;
	if (RefinedBytes > Budget() * 0.75 || CutBytes + ChildBytes > Budget()) { return false; }
	DesiredSplits.Add(Key);
	CutBytes = RefinedBytes;
	for (const auto& Child : Next) { QueueSplit(Child, Previous, Rendered, Candidates); }
	return true;
}

void UVoxelHorizonSubsystem::QueueSplit(const FIntVector& Key, const TSet<FIntVector>& Previous,
	const TSet<FIntPoint>& Rendered, TArray<FQueuedTile>& Candidates) const
{
	if (!ShouldSplit(Key)) { return; }
	const double Bias = Previous.Contains(Key) ? 1.1 : 1.0;
	// Desired detail follows position; view direction only prioritizes pending mesh work.
	const double Pixels = Projection.Pixels(1 << Key.Z, PriorityBounds(Key));
	Candidates.HeapPush(FQueuedTile{Key, Pixels * Bias, IsCoveredForRefinement(Key, Rendered)}, HigherPriority);
}

bool UVoxelHorizonSubsystem::IsCoveredForRefinement(const FIntVector& Key, const TSet<FIntPoint>& Rendered) const
{
	const int32 Side = 1 << Key.Z;
	const int64 GuardedSide = static_cast<int64>(Side) + 2;
	if (GuardedSide * GuardedSide > Rendered.Num()) { return false; }
	const FIntRect Bounds(Key.X * Side - 1, Key.Y * Side - 1, (Key.X + 1) * Side + 1, (Key.Y + 1) * Side + 1);
	return ColumnsCover(Bounds, Rendered);
}

bool UVoxelHorizonSubsystem::ColumnsCover(const FIntRect& Bounds, const TSet<FIntPoint>& Rendered)
{
	for (int32 Y = Bounds.Min.Y; Y < Bounds.Max.Y; ++Y)
	{
		for (int32 X = Bounds.Min.X; X < Bounds.Max.X; ++X)
		{
			if (!Rendered.Contains(FIntPoint(X, Y))) { return false; }
		}
	}
	return true;
}

TArray<FIntVector> UVoxelHorizonSubsystem::SelectedChildren(const FIntVector& Key, const FVector2D& Camera) const
{
	TArray<FIntVector> Result;
	for (const auto& Child : Children(Key))
	{
		if (InView(Child, Camera)) { Result.Add(Child); }
	}
	return Result;
}

void UVoxelHorizonSubsystem::RetainCostMetadata(const TArray<FIntVector>& Keys)
{
	const double Now = FPlatformTime::Seconds();
	for (const auto& Key : Keys)
	{
		if (FNode* Node = Nodes.Find(Key)) { Node->LastCostUse = Now; }
	}
}

int64 UVoxelHorizonSubsystem::EstimateBytes(const FIntVector& Key) const
{
	const FNode* Node = Nodes.Find(Key);
	const int64 Source = Node ? Node->SourceBytes : 32768;
	if (Key.Z == 0 && DetailedColumns.Contains(FIntPoint(Key.X, Key.Y))) { return 0; }
	const int64 Estimated = FMath::CeilToInt64(FMath::Max(MeshCostByLevel[Key.Z], 64.0 * 1024.0));
	if (!Node) { return Estimated + Source; }
	return Node->RequiredBytes.Get(Estimated) + Source;
}

int64 UVoxelHorizonSubsystem::RetainedSplitBytes(const FIntVector& Key) const
{
	if (IsRenderingRoot(Key)) { return EstimateBytes(Key); }
	const FNode* Node = Nodes.Find(Key);
	return Node ? Node->SourceBytes : 32768;
}

void UVoxelHorizonSubsystem::RecordMeshCost(const FIntVector& Key, uint32 Revision, int64 Bytes)
{
	FNode* Node = Nodes.Find(Key);
	if (!Node) { return; }
	Node->LastCostUse = FPlatformTime::Seconds();
	if (Node->Revision == Revision) { Node->RequiredBytes = Bytes; }
	if (Node->CostRevision.IsSet() && *Node->CostRevision == Revision) { return; }
	Node->CostRevision = Revision;
	MeshCostByLevel[Key.Z] = FMath::Lerp(MeshCostByLevel[Key.Z], static_cast<double>(Bytes), 0.0625);
}

double UVoxelHorizonSubsystem::GetFogRange() const
{
	if (!Core || Enabled.GetValueOnGameThread() == 0) { return 0; }
	if (Range.GetValueOnGameThread() <= 0 && ViewRange() >= RequestedRange()) { return 0; }
	return ViewRange();
}

double UVoxelHorizonSubsystem::RequestedRange() const
{
	const double Requested = Range.GetValueOnGameThread();
	if (FMath::IsFinite(Requested) && Requested > 0) { return FMath::Min(FMath::Max(Requested, 1000.0), Core->HalfSize() * 3.0 + SectionSide); }
	const double X = FMath::Abs(View.X / 100.0) + Core->HalfSize();
	const double Y = FMath::Abs(View.Y / 100.0) + Core->HalfSize();
	return FMath::Sqrt(X * X + Y * Y) + SectionSide;
}

double UVoxelHorizonSubsystem::ViewRange() const
{
	const double Requested = RequestedRange();
	return CoveredRange > 0 ? FMath::Min(CoveredRange, Requested) : Requested;
}

FBox UVoxelHorizonSubsystem::TileBounds(const FIntVector& Key) const
{
	const double Span = FVoxelHorizonCore::Span(Key);
	return FBox(FVector(Key.X * Span, Key.Y * Span, 0), FVector((Key.X + 1) * Span, (Key.Y + 1) * Span, Core->Height()));
}

bool UVoxelHorizonSubsystem::SurfaceNeedsDetail(const FIntVector& Key, const FBox& Bounds) const
{
	const double Pixels = Projection.Pixels(1 << Key.Z, Bounds);
	const double Limit = FMath::Clamp(PixelError.GetValueOnGameThread(), 2.f, 32.f);
	const FNode* Node = Nodes.Find(Key);
	if (!Node) { return Pixels > Limit; }
	if (Node->SurfaceRevision != Node->Revision) { return Pixels > Limit; }
	if (Node->bUniformWater) { return Pixels > Limit * 2.0; }
	return SurfaceErrorNeedsDetail(*Node, Bounds, Pixels, Limit);
}

bool UVoxelHorizonSubsystem::SurfaceErrorNeedsDetail(const FNode& Node, const FBox& Bounds, double Pixels, double Limit) const
{
	if (!ErrorLOD.GetValueOnGameThread() || Node.bShoreline) { return Pixels > Limit; }
	// Error is measured from sampled terrain, so retain a spacing guard for unseen ridges.
	const double Error = Projection.Pixels(FMath::Max(Node.SurfaceError * 2.f, 1.f), Bounds);
	return Pixels > Limit * 2.0 || Error > Limit;
}

bool UVoxelHorizonSubsystem::HasEditedColumns(const FIntVector& Key) const
{
	return EditedColumnsByTile.Contains(Key);
}

bool UVoxelHorizonSubsystem::ShouldSplit(const FIntVector& Key) const
{
	if (Key.Z == 0) { return false; }
	const FBox Bounds = TileBounds(Key);
	const double Near = Projection.Distance(Bounds);
	if (Near < 128.0) { return true; }
	return SurfaceNeedsDetail(Key, Bounds);
}

void UVoxelHorizonSubsystem::PredictView(double Now)
{
	const double Elapsed = Now - PreviousViewTime;
	const FVector Movement = View - PreviousView;
	PrefetchOffset = FVector::ZeroVector;
	if (Elapsed > 0 && Elapsed < 2.0)
	{
		if (Movement.SizeSquared() < FMath::Square(51200.0))
		{
			const double Lookahead = FMath::Clamp(PrefetchSeconds.GetValueOnGameThread(), 0.f, 2.f);
			PrefetchOffset = (Movement * (0.01 * Lookahead / Elapsed)).GetClampedToMaxSize(192.0);
		}
	}
	PreviousView = View;
	PreviousViewTime = Now;
}

bool UVoxelHorizonSubsystem::ShouldPrefetch(const FIntVector& Key, const FBox& Bounds) const
{
	if (PrefetchOffset.IsNearlyZero()) { return false; }
	const FBox Predicted = Bounds.ShiftBy(-PrefetchOffset);
	if (!Projection.Sees(Predicted)) { return false; }
	return Projection.Pixels(1 << Key.Z, Predicted) > FMath::Clamp(PixelError.GetValueOnGameThread(), 2.f, 32.f) * 2.0;
}

void UVoxelHorizonSubsystem::Prioritize()
{
	JobQueue.Reset(SourceWanted.Num());
	for (const auto& Key : SourceWanted) { JobQueue.Add({Key, RequestPriority(Key), !WantsFaces(Key)}); }
	JobQueue.Sort(HigherPriority);
}

bool UVoxelHorizonSubsystem::HigherPriority(const FQueuedTile& A, const FQueuedTile& B)
{
	if (A.bCovered != B.bCovered) { return !A.bCovered; }
	if (A.Priority != B.Priority) { return A.Priority > B.Priority; }
	if (A.Key.Z != B.Key.Z) { return A.Key.Z > B.Key.Z; }
	if (A.Key.Y != B.Key.Y) { return A.Key.Y < B.Key.Y; }
	return A.Key.X < B.Key.X;
}

double UVoxelHorizonSubsystem::RequestPriority(const FIntVector& Key) const
{
	if (IsRenderingRoot(Key)) { return TNumericLimits<double>::Max(); }
	if (Coarsening.Contains(Key)) { return TNumericLimits<double>::Max() * 0.5; }
	if (DetailedHandoffs.Contains(Key)) { return TNumericLimits<double>::Max() * 0.25; }
	return ProjectedPriority(Key);
}

FBox UVoxelHorizonSubsystem::PriorityBounds(const FIntVector& Key) const
{
	FBox Bounds = TileBounds(Key);
	const FNode* Node = Nodes.Find(Key);
	if (!Node || Node->SurfaceRevision != Node->Revision) { return Bounds; }
	Bounds.Min.Z = Node->SurfaceHeightBounds.X;
	Bounds.Max.Z = Node->SurfaceHeightBounds.Y;
	return Bounds;
}

double UVoxelHorizonSubsystem::ProjectedPriority(const FIntVector& Key) const
{
	const FBox Bounds = PriorityBounds(Key);
	const double Pixels = Projection.Pixels(1 << Key.Z, Bounds);
	if (Projection.Sees(Bounds)) { return 1.0 + Pixels; }
	if (ShouldPrefetch(Key, TileBounds(Key)))
	{
		const double PredictedPixels = Projection.Pixels(1 << Key.Z, Bounds.ShiftBy(-PrefetchOffset));
		return 0.5 * PredictedPixels / (1.0 + PredictedPixels);
	}
	return 0.25 * Pixels / (1.0 + Pixels);
}

void UVoxelHorizonSubsystem::Collect(const FIntVector& Key, const FVector2D& Camera)
{
	if (!InView(Key, Camera) && !RootTransitionPins.Contains(Key)) { return; }
	Wanted.Add(Key);
	Nodes.FindOrAdd(Key).LastUsed = FPlatformTime::Seconds();
	if (!DesiredSplits.Contains(Key)) { PreserveCoarsening(Key); return; }
	Split.Add(Key);
	for (const auto& Child : Children(Key)) { Collect(Child, Camera); }
}

void UVoxelHorizonSubsystem::CacheCoverage()
{
	CachedCoverageNodes.Reset();
	TSet<FIntVector> Candidates;
	for (const auto& Pair : Nodes)
	{
		if (!Pair.Value.Ready.IsSet()) { continue; }
		CachedCoverageNodes.Add(Pair.Key);
		AddCachedAncestors(Pair.Key, Candidates);
	}
	TArray<FIntVector> Keys = Candidates.Array();
	Keys.Sort([](const FIntVector& A, const FIntVector& B) { return A.Z < B.Z; });
	for (const auto& Key : Keys)
	{
		if (CachedChildrenCover(Key)) { CachedCoverageNodes.Add(Key); }
	}
}

void UVoxelHorizonSubsystem::AddCachedAncestors(FIntVector Key, TSet<FIntVector>& Candidates) const
{
	while (Key.Z < ContainingRootLevel(Key))
	{
		Key = Parent(Key);
		Candidates.Add(Key);
	}
}

bool UVoxelHorizonSubsystem::CachedChildrenCover(const FIntVector& Key) const
{
	if (Key.Z == 0) { return false; }
	for (const auto& Child : Children(Key)) { if (!CachedCoverage(Child)) { return false; } }
	return true;
}

bool UVoxelHorizonSubsystem::CachedCoverage(const FIntVector& Key) const
{
	return !InWorld(Key) || CachedCoverageNodes.Contains(Key);
}

void UVoxelHorizonSubsystem::PreserveCoarsening(const FIntVector& Key)
{
	if (HasUploaded(Key)) { return; }
	if (!CachedChildrenCover(Key)) { return; }
	Coarsening.Add(Key);
	KeepCachedCoverage(Key);
}

void UVoxelHorizonSubsystem::KeepCachedCoverage(const FIntVector& Key)
{
	if (!InWorld(Key)) { return; }
	Wanted.Add(Key);
	Nodes.FindOrAdd(Key).LastUsed = FPlatformTime::Seconds();
	if (HasUploaded(Key)) { return; }
	Split.Add(Key);
	for (const auto& Child : Children(Key)) { KeepCachedCoverage(Child); }
}

bool UVoxelHorizonSubsystem::InWorld(const FIntVector& Key) const
{
	const int32 Span = FVoxelHorizonCore::Span(Key);
	const int32 Border = Core->HalfSize();
	const FIntRect Tile(Key.X * Span, Key.Y * Span, (Key.X + 1) * Span, (Key.Y + 1) * Span);
	return Tile.Min.X < Border && Tile.Max.X > -Border && Tile.Min.Y < Border && Tile.Max.Y > -Border;
}

bool UVoxelHorizonSubsystem::InView(const FIntVector& Key, const FVector2D& Camera) const
{
	return InWorld(Key) && Distance(Key, Camera) <= ViewRange();
}

bool UVoxelHorizonSubsystem::CanCover(const FIntVector& Key) const
{
	const FNode* Node = Nodes.Find(Key);
	if (!Wanted.Contains(Key)) { return true; }
	if (Node && Node->Ready.IsSet()) { return true; }
	return ChildrenCover(Key);
}

bool UVoxelHorizonSubsystem::ChildrenCover(const FIntVector& Key) const
{
	if (!Split.Contains(Key)) { return false; }
	for (const auto& Child : Children(Key)) { if (!CanCover(Child)) { return false; } }
	return true;
}

bool UVoxelHorizonSubsystem::HasUploaded(const FIntVector& Key) const
{
	const FNode* Node = Nodes.Find(Key);
	return Node && Node->Ready.IsSet();
}

bool UVoxelHorizonSubsystem::HasMesh(const FIntVector& Key) const
{
	const FNode* Node = Nodes.Find(Key);
	if (!Node || !Node->Ready.IsSet()) { return false; }
	return Node->Ready->Source == FReady::ESource::Mesh;
}

void UVoxelHorizonSubsystem::ResolveChildren(const FIntVector& Key, TSet<FIntVector>& Visible) const
{
	for (const auto& Child : Children(Key)) { Resolve(Child, Visible); }
}

void UVoxelHorizonSubsystem::Resolve(const FIntVector& Key, TSet<FIntVector>& Visible) const
{
	if (!Wanted.Contains(Key)) { return; }
	if (ChildrenCover(Key))
	{
		ResolveChildren(Key, Visible);
		return;
	}
	if (HasUploaded(Key)) { Visible.Add(Key); return; }
	if (Split.Contains(Key)) { ResolveChildren(Key, Visible); }
}

bool UVoxelHorizonSubsystem::IsReady() const
{
	if (!Core || Roots.IsEmpty() || !MaterialsReady()) { return false; }
	for (const auto& Root : Roots) { if (!CanCover(Root)) { return false; } }
	return true;
}

TArray<FMaterialResource*, TInlineAllocator<3>> UVoxelHorizonSubsystem::MaterialResources() const
{
	const EShaderPlatform ShaderPlatform = GetFeatureLevelShaderPlatform_Checked(GetWorld()->GetFeatureLevel());
	return {
		SolidMaterial ? SolidMaterial->GetMaterialResource(ShaderPlatform) : nullptr,
		CutoutMaterial ? CutoutMaterial->GetMaterialResource(ShaderPlatform) : nullptr,
		WaterMaterial ? WaterMaterial->GetMaterialResource(ShaderPlatform) : nullptr};
}

bool UVoxelHorizonSubsystem::MaterialsReady() const
{
	for (const FMaterialResource* Resource : MaterialResources())
	{
		if (!Resource || !Resource->GetGameThreadShaderMap() || !Resource->IsGameThreadShaderMapComplete()) { return false; }
	}
	return true;
}

void UVoxelHorizonSubsystem::SubmitMaterialCompileJobs()
{
#if WITH_EDITOR
	for (FMaterialResource* Resource : MaterialResources())
	{
		if (Resource) { Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal); }
	}
#endif
}

void UVoxelHorizonSubsystem::UpdateVisibility()
{
	RefreshCoverageMask();
	SubmitMaterialCompileJobs();
	const bool bMaterialsReady = MaterialsReady();
	const TSet<FIntVector> Previous = VisibleNodes;
	VisibleNodes.Reset();
	if (bMaterialsReady)
	{
		for (const auto& Root : Roots) { Resolve(Root, VisibleNodes); }
	}
	for (auto& Pair : Nodes)
	{
		if (!Pair.Value.Ready.IsSet()) { continue; }
		if (Pair.Value.Ready->Actor.IsValid())
		{
			Pair.Value.Ready->Actor->SetVisible(VisibleNodes.Contains(Pair.Key));
		}
	}
	UE_LOG(LogVoxelTerrain, Verbose, TEXT("Horizon materials: ready=%d visible=%d previous=%d"),
		static_cast<int32>(bMaterialsReady), VisibleNodes.Num(), Previous.Num());
	AnnounceReady(VisibleNodes.Num());
	bVisibilityDirty = false;
}

void UVoxelHorizonSubsystem::AnnounceReady(int32 VisibleCount)
{
	if (bAnnouncedReady || !IsReady()) { return; }
	bAnnouncedReady = true;
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon coverage ready: %d visible tiles, %d cached, %.1f MiB active faces, %.2f seconds"),
		VisibleCount, Nodes.Num(), ResidentBytes / (1024.0 * 1024.0), FPlatformTime::Seconds() - StartTime);
}

void UVoxelHorizonSubsystem::UpdateCoverage(const FVector& Camera)
{
	if (!IsReady()) { return; }
	DetailedHandoffs.Reset();
	UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	// Under rock, retain received detailed columns instead of substituting distant geometry.
	const bool bUnderRock = GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->IsUnderRock();
	const double Radius = bUnderRock ? 1.0e18 : FMath::Clamp(DetailRange.GetValueOnGameThread(), 60.f, 750.f);
	TSet<FIntPoint> Held;
	PrepareDetailedHandoff(Camera, Radius, Held);
	Terrain->SetDetailView(Camera, Radius * 100.0, Held);
	UpdateSeam(Radius * 100.0);
	TSet<FIntPoint> Columns;
	Terrain->GetRenderedChunks(Columns);
	DropSeamColumns(Columns, Camera, Radius * 100.0);
	ReconcileDetailed(Columns);
}

void UVoxelHorizonSubsystem::RefreshCoverageMask()
{
	TSet<FIntPoint> Columns;
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetRenderedChunks(Columns);
	const FIntPoint Origin = ChooseMaskOrigin(View, Columns);
	const TArray<uint8> Mask = MakeCoverageMask(Columns, Origin);
	if (Origin == MaskOrigin && Mask == LastMask && MaskRange == ViewRange()) { return; }
	UploadCoverage(Origin, Mask);
	const FIntPoint CameraColumn(FMath::FloorToInt(View.X / 1500.0), FMath::FloorToInt(View.Y / 1500.0));
	const FIntPoint Pixel = CameraColumn - Origin;
	const int32 CameraMask = FIntRect(0, 0, MaskSide, MaskSide).Contains(Pixel) ? Mask[Pixel.X + Pixel.Y * MaskSide] : -1;
	UE_LOG(LogVoxelTerrain, Verbose, TEXT("Horizon coverage mask: origin=(%d,%d) camera_column=(%d,%d) camera_mask=%d rendered_columns=%d horizon_ready=%d"),
		Origin.X, Origin.Y, CameraColumn.X, CameraColumn.Y, CameraMask, Columns.Num(), IsReady() ? 1 : 0);
}

void UVoxelHorizonSubsystem::PrepareDetailedHandoff(const FVector& Camera, double Radius, TSet<FIntPoint>& Held)
{
	TSet<FIntPoint> Shown;
	UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	Terrain->GetRenderedChunks(Shown);
	for (const auto& Column : Shown)
	{
		if (Terrain->IsInsideDetailRange(Column, Camera, Radius * 100.0)) { continue; }
		const TOptional<FIntVector> Target = DesiredLeaf(Column);
		if (!Target.IsSet()) { continue; }
		if (HasMesh(*Target)) { continue; }
		DetailedHandoffs.Add(*Target);
		Held.Add(Column);
	}
}

TOptional<FIntVector> UVoxelHorizonSubsystem::DesiredLeaf(const FIntPoint& Column) const
{
	const FIntVector Leaf(Column.X, Column.Y, 0);
	for (int32 Level = ContainingRootLevel(Leaf); Level >= 0; --Level)
	{
		const FIntVector Key(FloorDiv(Column.X, 1 << Level), FloorDiv(Column.Y, 1 << Level), Level);
		if (!Wanted.Contains(Key)) { return {}; }
		if (!Split.Contains(Key) || Coarsening.Contains(Key)) { return Key; }
	}
	return {};
}

void UVoxelHorizonSubsystem::ReconcileDetailed(const TSet<FIntPoint>& Columns)
{
	for (const auto& Column : DetailedColumns) { if (!Columns.Contains(Column)) { RetireDetailed(Column); } }
	for (const auto& Column : Columns) { if (!DetailedColumns.Contains(Column)) { DirtyDetailed(Column); } }
	DetailedColumns = Columns;
}

/** Leaves out the columns reaching the seam: they keep their far tiles, which fade in over them there (UpdateSeam). */
void UVoxelHorizonSubsystem::DropSeamColumns(TSet<FIntPoint>& Columns, const FVector& Camera, double DetailRadius)
{
	const double SeamStart = DetailRadius * (1.0 - SeamShare);
	for (auto It = Columns.CreateIterator(); It; ++It)
	{
		const double FarX = FMath::Max(FMath::Abs(Camera.X - It->X * 1500.0), FMath::Abs(Camera.X - (It->X + 1) * 1500.0));
		const double FarY = FMath::Max(FMath::Abs(Camera.Y - It->Y * 1500.0), FMath::Abs(Camera.Y - (It->Y + 1) * 1500.0));
		if (FarX * FarX + FarY * FarY >= SeamStart * SeamStart) { It.RemoveCurrent(); }
	}
}

void UVoxelHorizonSubsystem::RetireDetailed(const FIntPoint& Column)
{
	FNode* Node = Nodes.Find(FIntVector(Column.X, Column.Y, 0));
	if (Node && Node->Ready.IsSet())
	{
		if (Node->Ready->Source == FReady::ESource::Detailed) { Retire(*Node); }
	}
	DirtyDetailed(Column);
	bVisibilityDirty = true;
}

void UVoxelHorizonSubsystem::DirtyDetailed(const FIntPoint& Column)
{
	if (FNode* Node = Nodes.Find(FIntVector(Column.X, Column.Y, 0)))
	{
		++Node->Revision;
		Node->RequiredBytes.Reset();
	}
}

TArray<uint8> UVoxelHorizonSubsystem::MakeCoverageMask(const TSet<FIntPoint>& Columns, const FIntPoint& Origin) const
{
	TArray<uint8> Mask;
	Mask.SetNumZeroed(MaskSide * MaskSide);
	for (const auto& Column : Columns)
	{
		const FIntPoint Pixel = Column - Origin;
		if (Pixel.X >= 0 && Pixel.Y >= 0 && Pixel.X < MaskSide && Pixel.Y < MaskSide) { Mask[Pixel.X + Pixel.Y * MaskSide] = 255; }
	}
	return Mask;
}

FIntPoint UVoxelHorizonSubsystem::ChooseMaskOrigin(const FVector& Camera, const TSet<FIntPoint>& Columns)
{
	FIntPoint Origin(FMath::FloorToInt(Camera.X / 1500.0) - MaskSide / 2, FMath::FloorToInt(Camera.Y / 1500.0) - MaskSide / 2);
	if (Columns.IsEmpty()) { return Origin; }
	FIntPoint First(MAX_int32, MAX_int32);
	FIntPoint Last(MIN_int32, MIN_int32);
	for (const auto& Column : Columns)
	{
		First.X = FMath::Min(First.X, Column.X);
		First.Y = FMath::Min(First.Y, Column.Y);
		Last.X = FMath::Max(Last.X, Column.X);
		Last.Y = FMath::Max(Last.Y, Column.Y);
	}
	if (Last.X - First.X >= MaskSide || Last.Y - First.Y >= MaskSide) { return Origin; }
	Origin.X = FMath::Clamp(Origin.X, Last.X - MaskSide + 1, First.X);
	Origin.Y = FMath::Clamp(Origin.Y, Last.Y - MaskSide + 1, First.Y);
	return Origin;
}

void UVoxelHorizonSubsystem::UploadCoverage(const FIntPoint& Origin, const TArray<uint8>& Mask)
{
	MaskOrigin = Origin;
	LastMask = Mask;
	MaskRange = ViewRange();
	uint8* Pixels = new uint8[Mask.Num()];
	FMemory::Memcpy(Pixels, Mask.GetData(), Mask.Num());
	Coverage->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, MaskSide, MaskSide), MaskSide, 1, Pixels,
		[](uint8* Data, const FUpdateTextureRegion2D* Regions) { delete[] Data; delete Regions; });
	const FLinearColor Bounds(Origin.X * 1500.f, Origin.Y * 1500.f, MaskSide * 1500.f, 0.f);
	auto* Values = GetWorld()->GetParameterCollectionInstance(Parameters);
	Values->SetVectorParameterValue(TEXT("CoverageBounds"), Bounds);
	Values->SetScalarParameterValue(TEXT("HorizonDistance"), MaskRange * 100.0);
}

void UVoxelHorizonSubsystem::UpdateSeam(double DetailRadius)
{
	const float Radius = static_cast<float>(DetailRadius);
	const FLinearColor Seam(Radius * (1.f - SeamShare), Radius, Radius + SeamOverhang, FMath::Clamp(SeamPull.GetValueOnGameThread(), 0.f, 0.03f));
	GetWorld()->GetParameterCollectionInstance(Parameters)->SetVectorParameterValue(TEXT("DetailSeam"), Seam);
}

void UVoxelHorizonSubsystem::LaunchJobs()
{
	PrioritizeWarming();
	if (Jobs >= FMath::Clamp(Workers.GetValueOnGameThread(), 1, 4)) { return; }
	for (const auto& Entry : JobQueue)
	{
		const FIntVector& Key = Entry.Key;
		if (!SourceWanted.Contains(Key)) { continue; }
		FNode& Node = Nodes.FindChecked(Key);
		if (!NeedsJob(Key, Node)) { continue; }
		if (Launch(Key)) { return; }
	}
}

bool UVoxelHorizonSubsystem::NeedsJob(const FIntVector& Key, FNode& Node)
{
	if (Node.Pending.IsValid() || Node.RetryAfter > FPlatformTime::Seconds()) { return false; }
	RefreshNodeSource(Key, Node);
	UseDetailedColumn(Key, Node);
	if (!Node.Source.IsValid()) { return WantsFaces(Key) || OptionalMayLaunch(); }
	return NeedsFaces(Key, Node);
}

bool UVoxelHorizonSubsystem::NeedsFaces(const FIntVector& Key, const FNode& Node) const
{
	if (!WantsFaces(Key)) { return false; }
	if (HasCurrentCoverage(Key, Node)) { return false; }
	return MayRefine(Key) && FitsAdmission(Key);
}

bool UVoxelHorizonSubsystem::ReadyMatchesSource(const FNode& Node, const FVoxelHorizonVolumePtr& Volume) const
{
	if (!Node.Ready.IsSet() || !Volume.IsValid()) { return false; }
	if (!Node.Ready->Volume.IsValid()) { return false; }
	return Node.Ready->Revision == Node.Revision && Node.Ready->Volume->GetIdentity() == Volume->GetIdentity();
}

bool UVoxelHorizonSubsystem::MayRefine(const FIntVector& Key) const
{
	if (IsEssential(Key)) { return true; }
	const FIntVector Fallback = Parent(Key);
	if (!CanCover(Fallback)) { return false; }
	if (IsRenderingRoot(Fallback)) { return true; }
	for (const auto& Sibling : Children(Parent(Fallback)))
	{
		if (!CanCover(Sibling)) { return false; }
	}
	return true;
}

bool UVoxelHorizonSubsystem::HasCurrentCoverage(const FIntVector& Key, const FNode& Node) const
{
	if (ReadyMatchesSource(Node, Node.Source)) { return true; }
	if (Coarsening.Contains(Key) || DetailedHandoffs.Contains(Key)) { return false; }
	return Split.Contains(Key) && ChildrenCover(Key);
}

bool UVoxelHorizonSubsystem::IsEssential(const FIntVector& Key) const
{
	return IsRenderingRoot(Key) || Coarsening.Contains(Key) || DetailedHandoffs.Contains(Key);
}

bool UVoxelHorizonSubsystem::UseDetailedColumn(const FIntVector& Key, FNode& Node)
{
	if (WantsFaces(Key) || Key.Z != 0) { return false; }
	if (Node.Ready.IsSet())
	{
		if (Node.Ready->Source == FReady::ESource::Detailed)
		{
			Node.Ready->Volume = Node.Source;
			Node.Ready->Revision = Node.Revision;
			return true;
		}
		Retire(Node);
	}
	FReady Ready{nullptr, Node.Revision, 0, FReady::ESource::Detailed};
	Ready.Volume = Node.Source;
	Node.Ready = MoveTemp(Ready);
	bVisibilityDirty = true;
	return true;
}

void UVoxelHorizonSubsystem::Upload()
{
	const double Began = FPlatformTime::Seconds();
	for (int32 Count = 0; Count < FMath::Clamp(Uploads.GetValueOnGameThread(), 1, 4); ++Count)
	{
		FResult Result;
		if (!Completed.Dequeue(Result)) { return; }
		--Jobs;
		RecordCompletion(Result);
		Accept(MoveTemp(Result));
		if (FPlatformTime::Seconds() - Began >= 0.0015) { return; }
	}
}

bool UVoxelHorizonSubsystem::AdmitResult(const FIntVector& Key)
{
	if (FitsAdmission(Key)) { return true; }
	return MakeRoom(Key);
}

bool UVoxelHorizonSubsystem::FitsAdmission(const FIntVector& Key) const
{
	if (Core->ChargedBytes() <= Budget()) { return true; }
	if (!IsEssential(Key)) { return false; }
	return Core->ChargedBytes() <= AdmissionBudget();
}

bool UVoxelHorizonSubsystem::CanRelease(const FIntVector& Key, const FIntVector& Protected) const
{
	if (Key == Protected || IsRenderingRoot(Key)) { return false; }
	if (!HasUploaded(Key)) { return false; }
	return MayReleaseCached(Key, Protected);
}

bool UVoxelHorizonSubsystem::MayReleaseCached(const FIntVector& Key, const FIntVector& Protected) const
{
	if (PinnedForTransition(Key)) { return false; }
	if (!VisibleNodes.Contains(Key)) { return true; }
	if (!IsEssential(Protected) && !Nodes.FindChecked(Protected).Ready.IsSet()) { return false; }
	return HasReadyAncestor(Key);
}

bool UVoxelHorizonSubsystem::IsDescendant(const FIntVector& Key, const FIntVector& Ancestor)
{
	if (Key.Z >= Ancestor.Z) { return false; }
	const int32 Divisor = 1 << (Ancestor.Z - Key.Z);
	return FloorDiv(Key.X, Divisor) == Ancestor.X && FloorDiv(Key.Y, Divisor) == Ancestor.Y;
}

bool UVoxelHorizonSubsystem::PinnedForTransition(const FIntVector& Key) const
{
	if (RootTransitionPins.Contains(Key) || PendingRoots.Contains(Key)) { return true; }
	if (DetailedHandoffs.Contains(Key)) { return true; }
	FIntVector Ancestor = Key;
	while (Ancestor.Z <= ContainingRootLevel(Key))
	{
		if (Coarsening.Contains(Ancestor)) { return true; }
		Ancestor = Parent(Ancestor);
	}
	return false;
}

void UVoxelHorizonSubsystem::PrioritizeReleases(TArray<FIntVector>& Keys, const FIntVector& Protected)
{
	Keys.Sort([&Protected](const FIntVector& A, const FIntVector& B)
	{
		const bool AOwn = IsDescendant(A, Protected);
		const bool BOwn = IsDescendant(B, Protected);
		if (AOwn != BOwn) { return AOwn; }
		return A.Z < B.Z;
	});
}

bool UVoxelHorizonSubsystem::MakeRoom(const FIntVector& Key)
{
	TArray<FIntVector> Keys;
	Nodes.GetKeys(Keys);
	PrioritizeReleases(Keys, Key);
	for (const auto& Candidate : Keys)
	{
		if (FitsAdmission(Key)) { return true; }
		if (!CanRelease(Candidate, Key)) { continue; }
		Retire(Nodes.FindChecked(Candidate));
		bVisibilityDirty = true;
	}
	// Queued render ownership may keep retired payload charged. Retry after it actually releases.
	return FitsAdmission(Key);
}

void UVoxelHorizonSubsystem::RecordSurface(FNode& Node, const FIntVector& Key, uint32 Revision, const FVoxelHorizonSurface& Surface)
{
	Node.SurfaceRevision = Revision;
	Node.SurfaceHeightBounds = Surface.HeightBounds;
	Node.SurfaceError = Surface.CoarseningError;
	Node.bShoreline = Surface.bShoreline;
	// Edited source intervals retain authoritative air and material states.
	Node.bUniformWater = Surface.bUniformWater && !HasEditedColumns(Key);
}

void UVoxelHorizonSubsystem::Install(FNode& Node, FResult Result, int64 Bytes)
{
	const int64 OldBytes = Node.Ready.IsSet() ? Node.Ready->Bytes : 0;
	AVoxelHorizonActor* Actor = Node.Ready.IsSet() ? Node.Ready->Actor.Get() : nullptr;
	if (!Actor && Bytes > 0)
	{
		const double Span = FVoxelHorizonCore::Span(Result.Key) * 100.0;
		Actor = GetWorld()->SpawnActor<AVoxelHorizonActor>(FVector(Result.Key.X * Span, Result.Key.Y * Span, 0.0), FRotator::ZeroRotator);
	}
	FReady Ready{Actor, Result.Revision, Bytes};
	Ready.Volume = Result.Volume;
	if (Actor) { Actor->Show(MoveTemp(*Result.Meshes), SolidMaterial, CutoutMaterial, WaterMaterial); }
	Node.Ready = MoveTemp(Ready);
	Node.RequiredBytes = Bytes;
	ResidentBytes += Bytes - OldBytes;
	bVisibilityDirty = true;
}

void UVoxelHorizonSubsystem::Evict()
{
	const double Now = FPlatformTime::Seconds();
	for (auto It = Nodes.CreateIterator(); It; ++It)
	{
		FNode& Node = It.Value();
		if (!MayEvict(It.Key(), Node, Now)) { continue; }
		Retire(Node);
		if (Node.RequiredBytes.IsSet() && Now - Node.LastCostUse < CostMetadataSeconds) { continue; }
		It.RemoveCurrent();
	}
	RetireCovered();
	TrimBudget();
}

void UVoxelHorizonSubsystem::RetireCovered()
{
	for (auto& Pair : Nodes)
	{
		if (IsRenderingRoot(Pair.Key) || Coarsening.Contains(Pair.Key)) { continue; }
		if (!Split.Contains(Pair.Key)) { continue; }
		if (ChildrenCover(Pair.Key)) { Retire(Pair.Value); }
	}
}

bool UVoxelHorizonSubsystem::MayEvict(const FIntVector& Key, const FNode& Node, double Now) const
{
	if (Wanted.Contains(Key) || SourceWanted.Contains(Key) || Node.Pending.IsValid()) { return false; }
	return Now - Node.LastUsed >= 2.0 || Core->ChargedBytes() >= Budget() * 0.8;
}

void UVoxelHorizonSubsystem::Retire(FNode& Node)
{
	if (!Node.Ready.IsSet()) { return; }
	if (Node.Ready->Actor.IsValid()) { Node.Ready->Actor->Destroy(); }
	ResidentBytes -= Node.Ready->Bytes;
	if (Node.Ready->Revision == Node.Revision && !Node.RequiredBytes.IsSet()) { Node.RequiredBytes = Node.Ready->Bytes; }
	Node.Ready.Reset();
}

bool UVoxelHorizonSubsystem::HasReadyAncestor(FIntVector Key) const
{
	while (Key.Z < ContainingRootLevel(Key))
	{
		Key = Parent(Key);
		const FNode* Ancestor = Nodes.Find(Key);
		if (Ancestor && Ancestor->Ready.IsSet()) { return true; }
	}
	return false;
}

void UVoxelHorizonSubsystem::TrimBudget()
{
	if (Core->ChargedBytes() <= Budget()) { return; }
	TArray<FIntVector> Keys;
	Nodes.GetKeys(Keys);
	Keys.Sort([](const FIntVector& A, const FIntVector& B) { return A.Z < B.Z; });
	for (const auto& Key : Keys)
	{
		if (Core->ChargedBytes() <= Budget()) { break; }
		if (PinnedForTransition(Key)) { continue; }
		if (!HasReadyAncestor(Key)) { continue; }
		Retire(Nodes.FindChecked(Key));
	}
	bVisibilityDirty = true;
}

void UVoxelHorizonSubsystem::Invalidate(const FIntPoint& Column)
{
	for (int32 Level = 0; Level <= MaxSourceLevel; ++Level)
	{
		InvalidateLevel(Column, Level);
	}
}

void UVoxelHorizonSubsystem::InvalidateLevel(const FIntPoint& Column, int32 Level)
{
	for (int32 Z = -1; Z <= 1; ++Z)
	{
		for (int32 X = -1; X <= 1; ++X)
		{
			const FIntVector Key(FloorDiv(Column.X, 1 << Level) + X, FloorDiv(Column.Y, 1 << Level) + Z, Level);
			if (FNode* Node = Nodes.Find(Key)) { ++Node->Revision; Node->RequiredBytes.Reset(); Node->bSourceDirty = true; Node->bSourceMeasured = false; }
		}
	}
}

bool UVoxelHorizonSubsystem::IsEditedSection(const FSectionType& Row) const
{
	return Row.Edited && Row.WorldId == WorldId && Row.Blocks.Num() == SectionVolume;
}

void UVoxelHorizonSubsystem::RememberSection(const FSectionType& Row)
{
	auto Section = MakeShared<FVoxelHorizonEditedSection, ESPMode::ThreadSafe>();
	Section->Chunk = FIntPoint(Row.ChunkX, Row.ChunkZ);
	Section->Level = Row.Level;
	Section->Blocks = Row.Blocks;
	Section->Facings.Reserve(Row.Facings.Num());
	for (const auto& Entry : Row.Facings) { Section->Facings.Add({Entry.Cell, static_cast<uint8>(Entry.Facing)}); }
	Section->Facings.Sort([](const FVoxelHorizonEditedFacing& A, const FVoxelHorizonEditedFacing& B) { return A.Cell < B.Cell; });
	Section->Parts.Reserve(Row.Parts.Num());
	for (const auto& Entry : Row.Parts) { Section->Parts.Add({Entry.Cell, Entry.Part}); }
	Section->Parts.Sort([](const FVoxelHorizonEditedPart& A, const FVoxelHorizonEditedPart& B) { return A.Cell < B.Cell; });
	Section->SealIdentity();
	const FIntPoint Column(Row.ChunkX, Row.ChunkZ);
	if (!EditedSections.Contains(Column)) { UpdateEditedCoverage(Column, 1); }
	EditedSections.FindOrAdd(Column).Add(Row.Level, Section);
}

void UVoxelHorizonSubsystem::UpdateEditedCoverage(const FIntPoint& Column, int32 Delta)
{
	for (int32 Level = 0; Level <= MaxSourceLevel; ++Level)
	{
		const FIntVector Key(FloorDiv(Column.X, 1 << Level), FloorDiv(Column.Y, 1 << Level), Level);
		if (Delta > 0) { EditedColumnsByTile.FindOrAdd(Key).Add(Column); continue; }
		TSet<FIntPoint>* Columns = EditedColumnsByTile.Find(Key);
		if (!Columns) { continue; }
		Columns->Remove(Column);
		if (Columns->IsEmpty()) { EditedColumnsByTile.Remove(Key); }
	}
}

void UVoxelHorizonSubsystem::Inserted(const FEventContext& Context, const FSectionType& Row)
{
	if (!IsEditedSection(Row)) { return; }
	RememberSection(Row);
	Invalidate(FIntPoint(Row.ChunkX, Row.ChunkZ));
}

void UVoxelHorizonSubsystem::Updated(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& Row)
{
	Inserted(Context, Row);
}

void UVoxelHorizonSubsystem::Deleted(const FEventContext& Context, const FSectionType& Row)
{
	if (!IsEditedSection(Row)) { return; }
	const FIntPoint Chunk(Row.ChunkX, Row.ChunkZ);
	FEditedLevels* Levels = EditedSections.Find(Chunk);
	if (!Levels) { return; }
	Levels->Remove(Row.Level);
	if (Levels->IsEmpty())
	{
		UpdateEditedCoverage(Chunk, -1);
		EditedSections.Remove(Chunk);
	}
	Invalidate(Chunk);
}

void UVoxelHorizonSubsystem::WorldUpdated(const FEventContext& Context, const FWorldType& OldRow, const FWorldType& NewRow)
{
	if (NewRow.Id != WorldId || NewRow.Seed == WorldSeed) { return; }
	CancelAllJobs();
	if (Core) { Core->DiscardCache(); }
	Core.Reset();
	Sources.Reset(); Roots.Reset(); PendingRoots.Reset(); RootTransitionPins.Reset(); CoveredRange = 0; AdmissionCeiling = 0; SourceWanted.Reset();
	for (auto& Pair : Nodes)
	{
		Retire(Pair.Value);
		++Pair.Value.Revision;
		Pair.Value.RequiredBytes.Reset();
		Pair.Value.Source.Reset();
		Pair.Value.bSourceDirty = true;
		Pair.Value.bSourceMeasured = false;
	}
	bAnnouncedReady = false;
	ReleaseDetailView();
	BuildGenerator(NewRow.Seed);
}

void UVoxelHorizonSubsystem::Deinitialize()
{
	bActive = false;
	CancelAllJobs();
	Unbind();
	for (auto& Pair : Nodes) { Retire(Pair.Value); }
	Nodes.Empty();
	Sources.Reset();
	if (Core) { UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon cache: %s"), *Core->CacheStats()); }
	Core.Reset();
	Super::Deinitialize();
}

void UVoxelHorizonSubsystem::Unbind()
{
	UnbindTerrain();
	const UGameInstance* Instance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	UVoxelConnectionSubsystem* Net = Instance ? Instance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
	if (Net)
	{
		Net->OnTablesReady.Remove(TablesHandle);
		if (UDbConnection* Db = Net->GetConnection())
		{
			Db->Db->Section->OnInsert.RemoveAll(this);
			Db->Db->Section->OnUpdate.RemoveAll(this);
			Db->Db->Section->OnDelete.RemoveAll(this);
			Db->Db->World->OnUpdate.RemoveAll(this);
		}
	}
}

void UVoxelHorizonSubsystem::UnbindTerrain()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	if (UVoxelTerrainSubsystem* Terrain = World->GetSubsystem<UVoxelTerrainSubsystem>())
	{
		Terrain->OnCoreReady.RemoveAll(this);
	}
}
