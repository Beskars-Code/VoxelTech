#pragma once

#include "CoreMinimal.h"
#include "VoxelSkyParams.h"

class UWorld;
class FVoxelLightFarTops;
class FVoxelLightScene;
class FVoxelLightExtension;
struct FVoxelLightBatchBuilder;
struct FVoxelLightFrame;

/** How one palette number takes part in the voxel lighting: the same 72 bytes as the bridge's VtLightBlock. */
struct FVoxelLightBlock
{
	/** 0: sun and light pass (air, liquids); 1: a full opaque cube, stops everything; 2: a partial shape, the sun is traced through Shape. */
	uint8 Kind = 0;
	/** Extra light levels lost entering the cell: 0 air and plants, 1 leaves, 2 water, 15 opaque. */
	uint8 Filter = 0;
	/** Block light the cell gives, 0 to 15 per channel (red, green, blue). */
	uint8 Emit[3] = {};
	/** 1 when sky light falling straight down stops here (opaque blocks, leaves, liquids). */
	uint8 StopsSkyColumn = 0;
	uint8 Reserved[2] = {};
	/** 8 by 8 by 8 cells over the block, bit x + 8 * (y + 8 * z), y up. */
	uint32 Shape[16] = {};
};
static_assert(sizeof(FVoxelLightBlock) == 72, "FVoxelLightBlock must match the bridge's VtLightBlock");

/** The light the sky gives this frame (AVoxelSkyActor works it out). Directions in Unreal world space, light in lux. */
struct FVoxelLightParams
{
	/** Unit vector toward the light that casts shadows: the sun by day, the night's light (moon and sky glow) at night. */
	FVector3f TowardLight = FVector3f(0.f, 0.f, 1.f);
	/** That light's illuminance on a surface facing it. */
	FLinearColor LightColor = FLinearColor::Black;
	/** How wide that light is seen (half its angle, degrees): wider gives softer shadows. */
	float LightRadiusDegrees = 1.5f;
	/** The open sky's illuminance at sky light 15. */
	FLinearColor SkyAmbient = FLinearColor::Black;
	/** Block light's illuminance at level 15, times each block's own light color. */
	FLinearColor BlockLight = FLinearColor::Black;
	/** The blocky clouds, which shade the light where its way crosses one (the sky pass draws the same clouds). */
	FVoxelSkyClouds Clouds;
};

/** A box that casts a shadow (a creature's body part): the box in its own space, and where that space is in the world
 *  this frame (Unreal, centimeters). */
struct FVoxelLightCaster
{
	FMatrix ToWorld = FMatrix::Identity;
	FBox3f Bounds = FBox3f(ForceInit);
};

/** Two heights of one block column, in blocks: where the sky stops shining straight down, and the ground under it. */
struct FVoxelLightTops
{
	/** Just above the highest block that stops sky light falling straight down (opaque blocks, leaves, liquids). */
	uint16 Sky = 0;
	/** Just above the highest opaque block that is not leaves (ground, rock, wood): far away, the air between the two
	 *  (under a canopy) reads moderately lit, and below it dark. */
	uint16 Ground = 0;
};
static_assert(sizeof(FVoxelLightTops) == 4, "FVoxelLightTops is one 32-bit word on the GPU");

/** A square of far land's tops: Cells by Cells cells, each CellBlocks blocks wide, from MinBlock (world x, z). */
struct FVoxelLightFarPatch
{
	FIntPoint MinBlock = FIntPoint::ZeroValue;
	int32 CellBlocks = 1;
	int32 Cells = 0;
	/** Just above the highest solid block of each cell (leaves too, not liquids), x fastest, then z; 0 for none. */
	TConstArrayView<uint16> Tops;
};

/** Where the lighting reads the world. Game thread only. */
class IVoxelLightSource
{
public:
	virtual ~IVoxelLightSource() = default;
	/** A section's 3375 palette numbers (x fastest, then z, then y), by key (chunk x, level, chunk z); false when none is loaded. */
	virtual bool ReadSection(const FIntVector& Key, TArray<uint16>& OutBlocks) const = 0;
	/** A chunk column's 225 tops (x fastest, then z); false when the column is not loaded. */
	virtual bool ReadTops(const FIntPoint& Chunk, TArray<FVoxelLightTops>& OutTops) const = 0;
	/** The far land over a rectangle of blocks (world x, z), as far terrain draws it: Visit gets the patches reaching into
	 *  it, coarse ones first, so finer ones replace them where both lie. None by default. */
	virtual void ReadFarTops(const FIntRect& Blocks, TFunctionRef<void(const FVoxelLightFarPatch&)> Visit) const {}
};

/**
 * The voxel lighting of one world: sky light and colored block light spread through the blocks around the camera on
 * the GPU, soft sun and moon shadows traced through them, and one pass that lights every opaque surface after Unreal
 * fills its surface buffers. It keeps a copy of the 17 by 17 by 17 sections around the camera (and the tops of the
 * 68 by 68 chunk columns around it, and of far land out to 16 km: FVoxelLightFarTops) and pulls what changes from an
 * IVoxelLightSource. Game thread only.
 */
class VOXELLIGHTRENDERING_API FVoxelLightWorld
{
public:
	explicit FVoxelLightWorld(UWorld& World);
	~FVoxelLightWorld();
	FVoxelLightWorld(const FVoxelLightWorld&) = delete;
	FVoxelLightWorld& operator=(const FVoxelLightWorld&) = delete;

	/** Every palette number's light behavior, indexed by palette number. */
	void SetBlocks(TArray<FVoxelLightBlock> Blocks);
	void SetParams(const FVoxelLightParams& Params);
	/** This frame's shadow casters besides the blocks (creatures' parts), nearest first: those within 48 blocks of the
	 *  camera cast, up to MaxCasters. */
	void SetCasters(TArray<FVoxelLightCaster> Casters);
	static constexpr int32 MaxCasters = 1024;
	/** A chunk column's sections or tops changed. */
	void MarkColumnChanged(const FIntPoint& Chunk);
	/** The far land over a rectangle of blocks (world x, z) changed: its far tops are read again soon. */
	void MarkFarChanged(const FIntRect& Blocks);
	/** The planet far terrain is drawn bent around, in blocks: its radius (0 for flat) and how far from the camera it
	 *  stays flat. The lighting raises far surfaces back before it shades them by far land. */
	void SetPlanet(float RadiusBlocks, float FlatBlocks);
	/** The whole world changed: everything is read again. */
	void Reset();
	/** Once a frame: follows the camera (Unreal centimeters), reads what changed and hands it to the GPU. */
	void Update(const FVector& CameraLocation, const IVoxelLightSource& Source);

private:
	/** A section's blocks changed (key: chunk x, level, chunk z): it is read again soon. */
	void MarkSectionChanged(const FIntVector& Key);
	/** Hands the GPU the palette table SetBlocks gave, if any: every slot's light starts over. */
	void TakeNewBlocks(FVoxelLightBatchBuilder& Builder);
	/** Puts the block window around the camera's section: slots taking a new section turn to air until it is read, and
	 *  slots beside the sections that left start over, as their light came partly from there. */
	void MoveWindow(const FIntVector& CameraSection, FVoxelLightBatchBuilder& Builder);
	/** Takes a section into its slot if the slot held another: the slot turns to air until the section is read. */
	void TakeSlot(const FIntVector& Key, FVoxelLightBatchBuilder& Builder);
	/** Marks the slots of the new window beside the sections of the old window that left it. */
	void MarkTrailingSlots(const FIntVector& OldMin, FVoxelLightBatchBuilder& Builder);
	/** Puts the tops window around the camera's chunk column; columns new to it have open sky until read. */
	void MoveHeightWindow(const FIntPoint& CameraChunk, FVoxelLightBatchBuilder& Builder);
	/** Reads the waiting sections and columns, nearest first, a few hundred a frame. */
	void ReadSections(const FIntVector& CameraSection, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder);
	void ReadColumns(const FIntPoint& CameraChunk, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder);
	/** Reads one column's tops into the batch; the column's slots at every height start over. */
	void ReadColumn(const FIntPoint& Chunk, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder);
	void ReadSection(const FIntVector& Key, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder);
	/** A column's tops changed: its slots at every height of the window start over. */
	void MarkColumnSlots(const FIntPoint& Chunk, FVoxelLightBatchBuilder& Builder);
	bool InWindow(const FIntVector& Key) const;
	bool InHeightWindow(const FIntPoint& Chunk) const;
	/** A slot's blocks or tops changed: its light starts over now and is spread again soon, with its neighbors. */
	void MarkChanged(const FIntVector& Key, FVoxelLightBatchBuilder& Builder);
	/** Picks this frame's changed slots to spread light in, nearest the camera first, up to voxel.Light.SpreadBudget
	 *  slots. A changed slot spreads together with the 26 around it (one unit, never split): its old light reached at
	 *  most 14 blocks, so all of it was in those 27, and the slots beyond are valid borders. */
	void PickSpread(const FIntVector& CameraSection, FVoxelLightBatchBuilder& Builder);
	/** The changed slots, nearest the camera first. */
	TArray<int32> ChangedByDistance(const FIntVector& CameraSection) const;
	/** Adds a changed slot and the 26 around it to this frame's spread; false when that would pass Budget slots. */
	bool QueueSpread(int32 Slot, int32 Budget, FVoxelLightBatchBuilder& Builder) const;
	/** Logs how much light was spread over the last second, once a second while there is any. */
	void ReportSpread(int32 Spread);
	int32 MaxTop() const;
	/** The casters as the shadow pass reads them, around the camera (blocks from the block window's corner). */
	void PackCasters(const FVector& CameraBlocks, FVoxelLightFrame& Frame) const;

	TSharedPtr<FVoxelLightScene, ESPMode::ThreadSafe> Scene;
	TSharedPtr<FVoxelLightExtension, ESPMode::ThreadSafe> Extension;
	FVoxelLightParams Params;
	FVector2f Planet = FVector2f::ZeroVector;
	TArray<FVoxelLightCaster> Casters;
	TOptional<TArray<FVoxelLightBlock>> NewBlocks;

	bool bWindowValid = false;
	FIntVector WindowMin = FIntVector::ZeroValue;
	TArray<FIntVector> SlotKeys;
	TSet<FIntVector> PendingSections;
	/** Slots whose blocks or tops changed and whose light (with the 26 around them) waits to spread. */
	TSet<int32> ChangedSlots;
	/** Slots spread over the last second, the most in one frame, and when the second started (the log line). */
	int32 SpreadThisSecond = 0;
	int32 MostInFrame = 0;
	double SecondStart = 0.0;

	bool bHeightWindowValid = false;
	FIntPoint HeightMin = FIntPoint::ZeroValue;
	TArray<FIntPoint> ColumnKeys;
	TArray<uint16> ColumnTops;
	TSet<FIntPoint> PendingColumns;

	TUniquePtr<FVoxelLightFarTops> FarTops;
};
