#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "VoxelMapSubsystem.generated.h"

class FVoxelTerrainCore;
class UTexture2D;
class UVoxelTerrainSubsystem;
struct FPlayerLocationType;
struct FPlayerType;

/** Another online player in the same world, where the server last saw them (blocks: x east, z south). */
struct FVoxelMapPlayer
{
	FSpacetimeDBIdentity Identity;
	FVector2D Position = FVector2D::ZeroVector;
};

/**
 * The land around the local player seen from above, for the minimap: a texture of Side by Side texels, one per block
 * column, in its top block's color (the average color seen looking down on the block, from its definition), lit from
 * the north-west by the height differences, water darker the deeper it is, and transparent where no land is loaded.
 * Column (x, z) always lands on texel (x mod Side, z mod Side), so moving draws only the columns that came in, and a
 * changed section, or a cell of sections arriving, redraws only its own columns. Reads the loaded sections
 * (UVoxelTerrainSubsystem::SampleColumn) for a fraction of a millisecond per frame, nearest columns first. Also keeps
 * where the other online players are, from the server's rows.
 */
UCLASS()
class VOXELTECH_API UVoxelMapSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Blocks along each side of the map. */
	static constexpr int32 Side = 300;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The map, each column at TexelOf it; null until the terrain starts. */
	UTexture2D* GetTexture() const { return Texture; }

	/** The texel showing a column (world blocks x, z): (x mod Side, z mod Side). */
	static FIntPoint TexelOf(const FIntPoint& Column);

	/** The world block (x, z) at the map's north-west corner; unset until the local player stands somewhere. */
	TOptional<FIntPoint> GetCorner() const { return Corner; }

	/** Every other online player in this world. */
	const TArray<FVoxelMapPlayer>& GetOtherPlayers() const { return OtherPlayers; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/**
	 * Columns to draw (world blocks x, z; Max excluded), visited row by row from the column north-west of Area, so
	 * each drawn column knows the heights west and north of it.
	 */
	struct FJob
	{
		FIntRect Area;
		FIntPoint Next;
		/** Heights of the row visited before Next's and of Next's row so far, from the column west of Area on. */
		TArray<int32> Above;
		TArray<int32> Row;
		/** The chunk column redrawn, so a change while it waits is not queued twice. */
		TOptional<FIntPoint> Chunk;
	};

	/** The work done since the queue was last empty; logged when it empties after a big batch (a refill, land arriving). */
	struct FBatchStats
	{
		double Seconds = 0.0;
		double WorstFrame = 0.0;
		int32 Frames = 0;
		int32 Columns = 0;
		/** Columns read that had land loaded (the others cost almost nothing). */
		int32 Land = 0;
	};

	void Start();
	void Listen(UDbConnection& Db, const UVoxelTerrainSubsystem& Terrain);
	/** Each palette number's color seen from above, once. */
	void ReadBlockColors(const FVoxelTerrainCore& Core, UDbConnection& Db);
	void MakeTexture();
	TOptional<FIntPoint> PlayerColumn() const;
	/** Keeps the map centered on the local player's column. */
	void Follow(const FIntPoint& Here);
	/** Forgets the whole map and draws it again, nearest chunk columns first. */
	void Refill(const FIntPoint& Here);
	/** Draws the columns and rows the map gained since it had its corner at OldCorner. */
	void Reveal(const FIntPoint& OldCorner);
	/** Keeps every job to the columns still on the map, and drops the jobs with none left. */
	void ClipJobs();
	void Clip(FJob& Job, const FIntRect& Now);
	void QueueChunk(const FIntPoint& Chunk);
	void QueueStrip(const FIntRect& Area);
	static FJob MakeJob(const FIntRect& Area, const TOptional<FIntPoint>& Chunk);
	/** Draws queued columns for at most the frame's time budget. */
	void Work();
	/** Makes the next waiting job current; false when none is left. */
	bool TakeJob();
	/** Draws a few columns of the current job; returns how many. */
	int32 DrawSome(const UVoxelTerrainSubsystem& Terrain);
	/** Reads and draws one column of a job; true once the job is done. */
	bool Visit(FJob& Job, const UVoxelTerrainSubsystem& Terrain);
	void Measure(double Seconds, int32 Columns);
	void SetTexel(const FIntPoint& Column, const FColor& Color);
	/** Makes an area's texels transparent (it is on the map, at most Side wide). */
	void Erase(const FIntRect& Area);
	/** Sends the changed texels to the texture, one region per run of changed rows and columns. */
	void Upload();
	void UploadArea(const FIntRect& Texels);
	FIntRect Window() const;
	/** Reads every other online player in this world again. */
	void ReadPlayers();
	/** Takes one player's new location, showing or forgetting them. */
	void TakeLocation(const FPlayerLocationType& Row);
	bool IsShown(const FPlayerLocationType& Row, UDbConnection& Db) const;

	void HandleCellReceived(const FIntRect& Chunks);

	UFUNCTION()
	void HandleSectionInsert(const FEventContext& Context, const FSectionType& NewRow);

	UFUNCTION()
	void HandleSectionUpdate(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& NewRow);

	UFUNCTION()
	void HandleSectionDelete(const FEventContext& Context, const FSectionType& DeletedRow);

	UFUNCTION()
	void HandleLocationInsert(const FEventContext& Context, const FPlayerLocationType& NewRow);

	UFUNCTION()
	void HandleLocationUpdate(const FEventContext& Context, const FPlayerLocationType& OldRow, const FPlayerLocationType& NewRow);

	UFUNCTION()
	void HandleLocationDelete(const FEventContext& Context, const FPlayerLocationType& DeletedRow);

	UFUNCTION()
	void HandlePlayerInsert(const FEventContext& Context, const FPlayerType& NewRow);

	UFUNCTION()
	void HandlePlayerUpdate(const FEventContext& Context, const FPlayerType& OldRow, const FPlayerType& NewRow);

	UFUNCTION()
	void HandlePlayerDelete(const FEventContext& Context, const FPlayerType& DeletedRow);

	uint32 WorldId = 0;
	FSpacetimeDBIdentity Me;
	TArray<FVoxelMapPlayer> OtherPlayers;
	/** Each palette number's map color; transparent for air. */
	TArray<FColor> BlockColors;
	/** The texture's texels. */
	TArray<FColor> Pixels;
	/** Texel rows and columns changed since the last upload. */
	TBitArray<> DirtyRows;
	TBitArray<> DirtyColumns;
	/** Upload's runs of changed rows and columns (first, end), kept to reuse their memory. */
	TArray<FIntPoint> RowRuns;
	TArray<FIntPoint> ColumnRuns;
	TOptional<FIntPoint> Corner;
	TArray<FJob> Waiting;
	TOptional<FJob> Current;
	TSet<FIntPoint> QueuedChunks;
	FBatchStats Batch;

	UPROPERTY()
	TObjectPtr<UTexture2D> Texture;
};
