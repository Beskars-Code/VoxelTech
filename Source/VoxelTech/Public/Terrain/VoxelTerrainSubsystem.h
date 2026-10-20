#pragma once

#include "CoreMinimal.h"
#include "ConvexVolume.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelColumnSurface.h"
#include "VoxelTerrainSubsystem.generated.h"

class AVoxelChunkActor;
struct FVoxelChunkMeshes;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UTexture2D;
class FVoxelColumnGeneration;
struct FVoxelGeneratedColumn;
struct FVoxelGeneratedSection;

/** How far the first terrain load has come, for the loading screen. */
struct FVoxelTerrainLoad
{
	enum class EStage : uint8
	{
		/** Waiting for the server's tables; Problem says why when the connection or its tables failed. */
		Connecting,
		/** Meshing the sections the server sent; Progress runs from 0 to 1. */
		Loading,
		/** The terrain is shown, but there is no spawn with ground under it yet; Problem says why. */
		WaitingForSpawn,
		/** The terrain cannot start; Problem says why. */
		Failed,
		/** The player stands at spawn. */
		Ready,
	};

	EStage Stage = EStage::Connecting;
	float Progress = 0.f;
	FText Problem;
};

DECLARE_MULTICAST_DELEGATE(FVoxelTerrainCoreReady);
/** Committed detailed columns changed; an empty rectangle means a world reset. */
DECLARE_MULTICAST_DELEGATE_OneParam(FVoxelTerrainColumnsChanged, const FIntRect& /*Chunk columns*/);

/** A block that disappeared (broken, or replaced by air): where it was (world blocks: x east, y up, z south) and what it was. */
struct FVoxelRemovedBlock
{
	FIntVector Block;
	uint16 Number = 0;
};

/** What the terrain keeps about one block besides its palette number. */
struct FVoxelBlockState
{
	/** Up, unless it hangs on a wall (a wall torch). */
	EFacingType Facing = EFacingType::Up;
	/** Which part of its block the cell holds: 0 for the cell it was placed in (and every block taking one cell). */
	uint16 Part = 0;
	/** Whether players edited its section; unset where no section is loaded. */
	TOptional<bool> bEdited;
};

/** The light at a cell, from the sections loaded around it (debug readouts; the voxel lighting, Source/VoxelLightRendering, lights the world). */
struct FVoxelCellLight
{
	/** No opaque block is loaded above it, so the sky lights it (IsOpenSky). */
	bool bOpenSky = false;
	/** The strongest block light reaching it, 0 to 15: a light's level (how many blocks it reaches) minus its distance in blocks. */
	int32 Block = 0;
};

/** A chunk column's blocks playing ambient effects changed (world blocks); empty when the column is gone. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FVoxelEffectSpotsChanged, const FIntPoint& /*Chunk*/, const TArray<FVoxelEffectSpot>& /*Spots*/);
/** Blocks disappeared in one change from the server. A change of more than a few blocks (generating land) is not told. */
DECLARE_MULTICAST_DELEGATE_OneParam(FVoxelBlocksRemoved, const TArray<FVoxelRemovedBlock>& /*Blocks*/);

/**
 * Shows the home world's terrain: receives the sections near the player (UVoxelSectionCells) and keeps a copy
 * of each, meshes each one on a worker thread (never the game thread), and draws each chunk
 * column with one actor, splitting its main surfaces into vertical bands for tighter culling bounds. Finds where new players
 * stand at spawn, and tells when the ground around any spot has loaded so the player can arrive there.
 * Only reads the world: every change goes through the server (Rule 1).
 */
UCLASS()
class VOXELTECH_API UVoxelTerrainSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Fired once the immutable terrain core is available, before section meshing starts. */
	FVoxelTerrainCoreReady OnCoreReady;
	FVoxelTerrainColumnsChanged OnColumnsChanged;
	/** Detailed data known within the 300 by 300 map, including known air. */
	int32 MapKnownBlockColumns() const;
	int32 GenerationPending() const;
	int32 GenerationRunning() const;
	bool IsTravellingFast() const { return GenerationVelocity.SizeSquared() > FMath::Square(3000.0); }
	TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> GetCore() const { return Core; }
	/** Binds the existing tile texture, its surfaces and its layout after OnCoreReady; creates no texture. */
	void BindTileAtlas(UMaterialInstanceDynamic& Target) const;
	/** Shares the near/far ownership texture with every detailed terrain material. */
	void BindHorizonCoverage(UTexture2D* Texture);

	/** Told whenever a drawn chunk column's blocks playing ambient effects change (the effects play them). */
	FVoxelEffectSpotsChanged OnEffectSpotsChanged;
	/** Told when blocks disappear, so their break effect plays for every player who sees it. */
	FVoxelBlocksRemoved OnBlocksRemoved;

	/** The height (blocks) of the top of the first solid or liquid block below the block holding a point (blocks:
	 *  x east, y up, z south); 64 blocks below the point where none is loaded. Plants do not count. */
	double FloorBelow(const FVector& Point) const;

	/** Where the player stands at spawn, once the first terrain load is shown. */
	TOptional<FVector> GetSpawnLocation() const { return bFirstLoadDone ? SpawnLocation : TOptional<FVector>(); }

	/**
	 * Whether the ground around a spot (feet, in blocks: x east, y up, z south) has arrived and is drawn:
	 * the server sent the sections of the columns around it, the chunk column under it is stored,
	 * and it and the stored columns around it are meshed.
	 * Land not generated yet is not ready; columns past the world's edge never exist and do not hold it up.
	 */
	bool IsGroundReady(const FVector& Feet) const;

	/**
	 * The lowest spot at or above Feet (in blocks) where a hitbox (Width by Height blocks) touches no solid
	 * block, so a teleport into land generated after the move never leaves the player inside the ground.
	 */
	FVector LiftOutOfGround(const FVector& Feet, float Width, float Height) const;

	/** Whether a point in the world (Unreal units) is inside a liquid block, such as water. */
	bool IsLiquidAt(const FVector& Location) const;

	/** The palette number of a block, by world block coordinates (x east, y up, z south); 0 where nothing is loaded. */
	uint16 BlockAt(const FIntVector& Block) const;

	/** The way the block at Block (world blocks) faces: up unless it was placed facing a side (a wall torch). */
	EFacingType FacingAt(const FIntVector& Block) const;

	/** Which part of its block the block at Block (world blocks) holds: 0 for the cell it was placed in, and for every
	 *  block taking one cell. */
	uint16 PartAt(const FIntVector& Block) const;

	/** The cell the block at Block (world blocks) was placed in: Block itself unless it holds a later part of a block
	 *  taking several cells (a tall torch's upper half). */
	FIntVector OriginOf(const FIntVector& Block) const;

	/** Whether a ray from Start along Direction (world blocks: x east, y up, z south) hits the block at Block where it
	 *  has something: anywhere in a full block's cube, only on a plant's voxels (a torch's stick, not the air beside it).
	 *  A block taking several cells is tested whole from any of them. */
	bool IsAimedAt(const FIntVector& Block, const FVector& Start, const FVector& Direction) const;

	/** The box around what IsAimedAt can hit in the block at Block, in world blocks (x east, y up, z south): all of a
	 *  block taking several cells. */
	FBox AimBox(const FIntVector& Block) const;

	/** The way a block faces, which part of it the cell holds and whether players edited its section (world blocks). */
	FVoxelBlockState ReadBlockState(const FIntVector& Block) const;

	/** The sky and block light at a cell (world blocks), from the loaded sections and the blocks giving light in them. */
	FVoxelCellLight ReadLight(const FIntVector& Cell) const;

	/** Whether no opaque block is loaded above a cell (world blocks), so the sky lights it: its light passes leaves and other see-through blocks. Cheap enough for every frame. */
	bool IsOpenSky(const FIntVector& Cell) const;

	/** Whether the block at Block (world blocks) is solid and not see-through (not air, a plant, a liquid or leaves); false where nothing is loaded. */
	bool IsOpaqueAt(const FIntVector& Block) const;

	/** The world type shown, such as "voxeltech:terra" (empty until the terrain starts). Its physics moves creatures. */
	FString GetWorldType() const;

	/** The ID of the world shown (0 until the terrain starts). */
	uint32 GetWorldId() const { return WorldId; }

	/** How far the first load has come. */
	FVoxelTerrainLoad GetLoad() const;

	/** The highest solid and highest liquid block of a column (world block x, z), from the sections the server sent;
	 *  unset when none covers it or its chunk column is not loaded yet. */
	TOptional<FVoxelColumnSurface> SampleColumn(int32 X, int32 Z) const;

	/** A loaded section's palette numbers (x fastest, then z, then y) by key (chunk x, level, chunk z); null when none is loaded. */
	const TArray<uint16>* FindSection(const FIntVector& Key) const { return Sections.Find(Key); }

	/** A loaded chunk column's 225 column surfaces (x fastest, then z); null when it is not loaded. */
	const TArray<FVoxelColumnSurface>* FindColumnSurfaces(const FIntPoint& Chunk) const { return ColumnSurfaces.Find(Chunk); }

	/** The top of the loaded ground or water under a point (Unreal centimeters, height ignored); unset where no ground is loaded. */
	TOptional<double> GroundHeight(const FVector& Point) const;

	/** A plant kind's mesh (by palette number), drawn with the plant material; null for a block that is not a plant. */
	UStaticMesh* GetPlantMesh(uint16 Number) const;

	/** Limits detailed meshes; held columns remain visible until their horizon replacement is ready. */
	void SetDetailView(const FVector& Center, double Radius, const TSet<FIntPoint>& HoldColumns = {});
	/** Whether the stored column's conservative bounds touch a detail sphere, in Unreal centimeters. */
	bool IsInsideDetailRange(const FIntPoint& Chunk, const FVector& Center, double Radius) const;

	/** Columns with uploaded, visible detailed geometry, for the horizon's coverage mask. */
	void GetRenderedChunks(TSet<FIntPoint>& Out) const;
	/** Workload counters recorded alongside runtime performance captures. */
	void LogWorkStats() const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** Sections are keyed by (ChunkX, Level, ChunkZ). */
	using FSectionKey = FIntVector;

	void StartTerrain();
	void StartGeneration();
	void PumpGeneration();
	bool RefreshGenerationIdentity();
	void UseGenerationMap(uint64 Seed, bool Clearing);
	void CreateGenerationSource(UDbConnection& Connection);
	bool IsGenerationReady();
	void ApplyGeneratedColumns();
	void ResetGeneratedTerrain();
	void RefreshGenerationRequests();
	void SampleTravel();
	void RecordTravel(const FVector2D& Position, double Now, uint32 Moves);
	void PruneGeneratedColumns();
	void CommitGeneratedColumn(FVoxelGeneratedColumn Column);
	void InstallGeneratedSection(const FIntPoint& Column, FVoxelGeneratedSection Section);
	void RetireGeneratedColumn(const FIntPoint& Column);
	bool IsColumnEdited(const FIntPoint& Column) const;
	bool IsMapDataReady() const;
	FIntRect MapDataWindow() const;
	/** Returns why the terrain cannot start, or an empty text when it can. */
	FText BuildCore(UDbConnection* Connection);
	/** Loads the terrain, liquid and plant materials, and builds each plant kind's mesh. */
	void LoadMaterials();
	void StoreSection(const FSectionType& Row);
	void StoreFacings(const FSectionKey& Key, const FSectionType& Row);
	void StoreParts(const FSectionKey& Key, const FSectionType& Row);
	/** A plant kind's material: lit models (a torch) flicker by their light's `flicker`. */
	UMaterialInterface* PlantKindMaterial(uint16 Number, UMaterialInterface* Plant, UMaterialInterface* GlowModel);
	void RequestMesh(const FSectionKey& Key);
	void RequestMeshWithNeighbors(const FSectionKey& Key);
	void EnqueueMesh(const FSectionKey& Key);
	bool WantsColumn(const FIntPoint& Column) const;
	/** Whether a chunk column is stored and its cell has arrived: a column holding only far sections players edited
	 *  (received everywhere) is not loaded. */
	bool IsColumnLoaded(const FIntPoint& Column) const;
	void RefreshDetailWork();
	/** Where the player stands once arrived; before that, where it waits to arrive. */
	TOptional<FIntPoint> PlayerChunk() const;
	/** The server's spot for the player (where it left, or where the server moved it); spawn for a new player. */
	TOptional<FIntPoint> ArrivalChunk() const;
	/** Chunk columns of sections received around the player: the detail range and a margin. */
	int32 ReceiveRadius() const;
	TSet<FIntPoint> BuildWantedColumns() const;
	void AddCameraColumns(TSet<FIntPoint>& Out) const;
	void AddViewColumns(TSet<FIntPoint>& Out, const FVector& Center, double Radius) const;
	void AddGroundColumns(TSet<FIntPoint>& Out, const FIntPoint& Center) const;
	void AddCollisionColumns(TSet<FIntPoint>& Out) const;
	/** Gives the columns entering CollisionColumns collision and takes it from those leaving, without meshing them again. */
	void RefreshCollision();
	void ResumeColumn(const FIntPoint& Column);
	void RetireDetailColumn(const FIntPoint& Column);
	bool HasReadyDirtyColumn() const;
	void ScheduleMeshDispatch();
	void DispatchMeshes();
	bool DispatchMesh(const FSectionKey& Key);
	static bool DispatchLimitReached(double Began, int32 Launched);
	void FinishMesh(const FSectionKey& Key, uint32 Version, FVoxelCachedSectionMeshes Meshes);
	void ShowMesh(const FSectionKey& Key, uint32 Version, FVoxelCachedSectionMeshes Meshes);
	void ApplyMesh(const FSectionKey& Key, FVoxelCachedSectionMeshes Meshes);
	void ReprioritizeMeshes();
	bool RefreshMeshView();
	bool MeshViewUnchanged(const FVector& Position, const FRotator& Rotation, const FMatrix& Projection) const;
	bool MeshViewNeedsRefresh(bool bEnabled, bool bValid, const FVector& Position, const FRotator& Rotation, const FMatrix& Projection) const;
	void RefreshMeshPriorities();
	bool CacheColumnPriorities();
	int32 ClassifyColumn(const FIntPoint& Column) const;
	int32 ViewColumnPriority(const FIntPoint& Column) const;
	bool IsRequiredColumn(const FIntPoint& Column) const;
	bool IsPredictedGroundColumn(const FIntPoint& Column) const;
	int32 ColumnPriority(const FIntPoint& Column) const;
	bool ColumnBefore(const FIntPoint& A, const FIntPoint& B) const;
	bool MeshBefore(const FSectionKey& A, const FSectionKey& B) const;
	FIntPoint WorkOrigin() const;
	bool IsInitialMesh(const FSectionKey& Key) const;
	bool IsSpawnNeighborhood(const FSectionKey& Key) const;
	/** The chunk column (chunk x, z) holding spawn; SpawnColumn must be set. */
	FIntPoint SpawnChunk() const;
	void InitializeFirstLoad();
	/** Completes the first load once the sections around spawn have arrived and are meshed. */
	void TryCompleteFirstLoad();
	bool IsFirstLoadReceived() const;
	float FirstLoadProgress() const;
	void TrackFirstLoad(const FSectionKey& Key);
	void RebuildInitialColumns();
	void CancelQueuedWork();
	/** Coalesces changed sections into one queued column upload. */
	void MarkChunk(const FIntPoint& Chunk);
	void ScheduleRebuild();
	/** Uploads nearest columns for at most about 1.5 ms, always progressing by at least one. */
	void RebuildDirtyChunks();
	bool IsColumnReady(const FIntPoint& Chunk) const;
	bool IsSectionReady(const FSectionKey& Key) const;
	void RebuildChunk(const FIntPoint& Chunk);
	/** Main surfaces in vertical bands, with the non-shadowing meshes and spots merged across the column. */
	FVoxelChunkMeshes MergeColumn(const FIntPoint& Chunk) const;
	/** Tells OnEffectSpotsChanged a column's spots (column blocks) in world blocks. */
	void TellEffectSpots(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& ColumnSpots) const;
	/** Tells OnBlocksRemoved the blocks a section update turned to air, when there are only a few. */
	void TellRemovedBlocks(const FSectionType& OldRow, const FSectionType& NewRow) const;
	AVoxelChunkActor* FindOrSpawnActor(const FIntPoint& Chunk);
	/** Gives the details material the debug view voxel.Terrain.DetailsDebug asks for. */
	void ShowDetailsDebug() const;
	void FinishFirstLoad(const FSectionKey& Key);
	void CompleteFirstLoad();
	TArray<uint16> PaddedBlocks(const FSectionKey& Key) const;
	TArray<EFacingType> PaddedFacings(const FSectionKey& Key) const;
	/** Finds where a new player stands at spawn, once both the first load and the ground there are in. */
	void TryPlacePlayer();
	bool CanPlacePlayer() const;
	/** Whether a chunk column and the 8 around it are meshed and drawn. */
	bool AreGroundColumnsReady(const FIntPoint& Center) const;
	bool AreGroundDataReady(const FIntPoint& Center) const;
	bool IsBodyBlocked(const FVector& Feet, float Width, float Height) const;
	/** Not air, a plant or a liquid: what a body cannot stand inside. */
	bool IsSolid(uint16 Block) const;
	/** Keeps a loaded chunk column's surfaces from its stored sections (players' edits included), or drops them when it
	 *  is not loaded. */
	void StoreColumnSurfaces(const FIntPoint& Column);
	/** Goes down one section's column (Local x, z) from the top until the ground (the first solid block that is not
	 *  see-through), taking the top solid and top liquid blocks on the way. */
	void ScanSection(FVoxelColumnSurface& Surface, const TArray<uint16>& Section, const TArray<EFacingType>* Facings, int32 Level, const FIntPoint& Local) const;
	void ScanColumn(FVoxelColumnSurface& Surface, const TArray<const TArray<uint16>*>& Levels,
		const TArray<const TArray<EFacingType>*>& Facings, const FIntPoint& Local) const;
	/** The strongest light of a section's blocks giving light reaching a cell (world blocks), 0 when none does. */
	int32 BlockLightFrom(const FSectionKey& Key, const FIntVector& Cell) const;
	void UseSpawn(const FWorldSpawnType& Row);

	UFUNCTION()
	void HandleSectionInsert(const FEventContext& Context, const FSectionType& NewRow);

	UFUNCTION()
	void HandleSectionUpdate(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& NewRow);

	UFUNCTION()
	void HandleSectionDelete(const FEventContext& Context, const FSectionType& DeletedRow);

	UFUNCTION()
	void HandleSpawnInsert(const FEventContext& Context, const FWorldSpawnType& NewRow);

	UFUNCTION()
	void HandleSpawnUpdate(const FEventContext& Context, const FWorldSpawnType& OldRow, const FWorldSpawnType& NewRow);

	TSharedPtr<FVoxelTerrainCore, ESPMode::ThreadSafe> Core;
	TSharedPtr<FVoxelColumnGeneration, ESPMode::ThreadSafe> Generation;
	TSet<FIntPoint> GeneratedColumns;
	TMap<FIntPoint, TArray<FVoxelColumnSurface>> ColumnSurfaces;
	uint64 GenerationSeed = 0;
	uint64 TerrainEpoch = 0;
	bool bGenerationClearing = false;
	FVector2D GenerationPosition = FVector2D::ZeroVector;
	FVector2D GenerationVelocity = FVector2D::ZeroVector;
	double GenerationSampleTime = -1;
	double GenerationRequestTime = -1;
	uint32 GenerationMoves = 0;
	FTimerHandle GenerationTimer;
	uint32 WorldId = 0;
	TMap<FSectionKey, TArray<uint16>> Sections;
	/** The way each block of a section faces, as Sections orders its blocks; only for sections with a block that
	 *  does not face up (a wall torch). */
	TMap<FSectionKey, TArray<EFacingType>> SectionFacings;
	/** Which part of its block each block of a section holds, as Sections orders its blocks; only for sections with a
	 *  later part of a block taking several cells (a tall torch's upper half). */
	TMap<FSectionKey, TArray<uint16>> SectionParts;
	/** The stored sections players edited (the server's `edited`). */
	TSet<FSectionKey> EditedSections;
	/** Bumped on every mesh request, so a slow older mesh never replaces a newer one. */
	TMap<FSectionKey, uint32> MeshVersions;
	TSet<FSectionKey> PendingMeshes;
	TSet<FSectionKey> InFlightMeshes;
	TSet<FSectionKey> QueuedMeshes;
	TMap<FIntPoint, TSet<int32>> StoredLevelsByColumn;
	TSet<FIntPoint> WantedMeshColumns;
	/** The columns with collision (AddCollisionColumns): walking reads blocks, so only the third-person camera hits it. */
	TSet<FIntPoint> CollisionColumns;
	TArray<FSectionKey> MeshQueue;
	FIntPoint MeshQueueOrigin = FIntPoint::ZeroValue;
	FConvexVolume MeshView;
	FVector MeshViewPosition = FVector::ZeroVector;
	FRotator MeshViewRotation = FRotator::ZeroRotator;
	FMatrix MeshProjection = FMatrix::Identity;
	bool bMeshViewValid = false;
	bool bViewPriority = false;
	int32 MeshViewHeight = -1;
	TMap<FIntPoint, int32> MeshColumnPriorities;
	int64 MeshDispatchCounts[4] = {};
	bool bMeshDispatchQueued = false;
	FTimerHandle MeshDispatchTimer;
	FTimerHandle RebuildTimer;
	/** Only spawn's 3 by 3 columns gate arrival; without a stored spawn, the whole initial area does. */
	TSet<FSectionKey> FirstLoadKeys;
	TSet<FSectionKey> FirstLoadRequired;
	TSet<FIntPoint> FirstLoadColumns;
	int32 FirstLoadTotal = 0;
	bool bStarted = false;
	bool bFirstLoadDone = false;
	/** Why the terrain cannot start; empty while it can. */
	FText StartProblem;
	/** The spawn column (world x, z) from the server, before its ground is known. */
	TOptional<FIntPoint> SpawnColumn;
	TOptional<FVector> SpawnLocation;

	/** The latest mesh of every section that has any. */
	TMap<FSectionKey, FVoxelCachedSectionMeshes> SectionMeshes;
	/** Chunk columns to redraw: after the first load, or at the end of this frame. */
	TSet<FIntPoint> DirtyChunks;
	bool bRebuildQueued = false;
	int32 HighestLevel = 0;
	TOptional<FVector> DetailCenter;
	double DetailRadius = 0.0;
	TSet<FIntPoint> DetailHeldColumns;
	bool IsDetailVisible(const FIntPoint& Chunk) const;

	UPROPERTY()
	TMap<FIntPoint, TObjectPtr<AVoxelChunkActor>> ChunkActors;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> HorizonCoverage;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> LiquidMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CutoutMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> DetailsMaterial;

	/** Each face's raised details pattern (color, and height in alpha), in its own atlas (DetailsLayout). */
	UPROPERTY()
	TObjectPtr<UTexture2D> DetailsAtlas;

	/** How each detail takes light (roughness, specular, metallic), laid out like DetailsAtlas. */
	UPROPERTY()
	TObjectPtr<UTexture2D> DetailsSurfaceAtlas;

	/** Centimeters from the camera within which chunks draw raised details: voxel.Terrain.DetailDistance, read once in LoadMaterials. */
	float DetailDistance = 0.f;

	/** Every block's voxels, which the terrain materials step view rays through up close. */
	UPROPERTY()
	TObjectPtr<UTexture2D> DetailAtlas;

	/** Every plant kind's mesh by palette number, drawn as instances by the chunk actors. */
	UPROPERTY()
	TMap<uint16, TObjectPtr<UStaticMesh>> PlantMeshes;

	/** The meshes of plant kinds that look different on a wall (a wall torch), by palette number. */
	UPROPERTY()
	TMap<uint16, TObjectPtr<UStaticMesh>> WallMeshes;

	UPROPERTY()
	TObjectPtr<UTexture2D> Atlas;

	/** How each texel of Atlas takes light (roughness, specular, metallic), laid out like it: the blocks' surfaces. */
	UPROPERTY()
	TObjectPtr<UTexture2D> SurfaceAtlas;
	UPROPERTY()
	TObjectPtr<UTexture2D> AppearanceAtlas;

	FDelegateHandle TablesReadyHandle;
};
