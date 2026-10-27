#pragma once

#include "CoreMinimal.h"
#include "Misc/TVariant.h"

class UTexture2D;
class UWorld;

/** A block the crosshair is on, within reach (world blocks: x east, y up, z south). */
struct FVoxelLookBlock
{
	FIntVector Block = FIntVector::ZeroValue;
	/** The side the aim enters it through, as one unit step out of it toward the eye; zero when the eye is inside it. */
	FIntVector Face = FIntVector::ZeroValue;
	/** Its palette number. */
	uint16 Number = 0;

	bool operator==(const FVoxelLookBlock& Other) const { return Block == Other.Block && Face == Other.Face && Number == Other.Number; }
};

/** A creature the crosshair is on, within reach: the server's ID of it (its creature and creature_route rows). */
struct FVoxelLookCreature
{
	uint64 Id = 0;

	bool operator==(const FVoxelLookCreature& Other) const { return Id == Other.Id; }
};

/** A pile of items lying in the world the crosshair is on, nearer than the block behind it: the server's world_item row. */
struct FVoxelLookPile
{
	uint64 Id = 0;
	/** How many lie there now: items joining it describe it again. */
	uint32 Count = 0;

	bool operator==(const FVoxelLookPile& Other) const { return Id == Other.Id && Count == Other.Count; }
};

/** What the crosshair is on: a block, a creature or a pile. Every look mode describes each; the build fails until it does. */
using FVoxelLookTarget = TVariant<FVoxelLookBlock, FVoxelLookCreature, FVoxelLookPile>;

/** What the look-at panel shows: a picture at the left, a title, and lines under it. */
struct FVoxelLookInfo
{
	TWeakObjectPtr<UTexture2D> Picture;
	FText Title;
	TArray<FText> Lines;

	/** A block's item picture and name, which every mode starts from. */
	static FVoxelLookInfo OfBlock(UWorld& World, const FVoxelLookBlock& Block);
	/** A creature's name, which every mode starts from. */
	static FVoxelLookInfo OfCreature(UWorld& World, const FVoxelLookCreature& Creature);
	/** A pile's item picture and name, and how many lie there ("x 12,345"), which every mode starts from. */
	static FVoxelLookInfo OfPile(UWorld& World, const FVoxelLookPile& Pile);
};

/**
 * One way of describing what the crosshair is on. voxel.Hud.LookInfo names the one the look-at panel uses
 * (SVoxelLookPanel registers each under its name); a new mode is a new class and one registration.
 */
class IVoxelLookMode
{
public:
	virtual ~IVoxelLookMode() = default;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookBlock& Block) const = 0;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookCreature& Creature) const = 0;
	virtual FVoxelLookInfo Describe(UWorld& World, const FVoxelLookPile& Pile) const = 0;
	/** Seconds after which its lines may be stale while the target stays the same (light, edits), or 0 when they never are. */
	virtual float RefreshSeconds() const { return 0.f; }
};
