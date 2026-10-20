#pragma once

#include "CoreMinimal.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"
#include "Terrain/VoxelTerrainCore.h"

struct VtEffects;

/** A moment that plays a block's effect once (a block file's `effects`, an effect's `default_for`). Numbered as the
 *  bridge numbers them (VT_TRIGGER_*): a new trigger is added there first. */
enum class EVoxelEffectTrigger : uint8
{
	/** The block disappears: broken, or replaced by air. */
	Break = 0,
};

/** A shape particles take: its mesh (centimeters, centered, at its voxels' own size, with their colors), and whether
 *  its particles are see-through (smoke), drawn blended rather than solid. */
struct FVoxelEffectShape
{
	FVoxelSectionMesh Mesh;
	bool bSeeThrough = false;
};

/** What the effects need to know about the world this frame. Blocks: x east, y up, z south. */
struct FVoxelEffectsFrame
{
	/** The camera, in blocks: ambient effects play near it. */
	FVector Camera = FVector::ZeroVector;
	/** The wind at the camera, in blocks per second along x and z. */
	FVector2f Wind = FVector2f::ZeroVector;
	/** Seconds since the last frame. */
	float Seconds = 0.f;
	/** Particle positions are written relative to this point, in blocks. */
	FVector Origin = FVector::ZeroVector;
};

/**
 * The Rust effects library (crates/effects, through crates/bridge): plays the effects of
 * definitions/effects as particles, small voxel shapes that move, fade and glow. Game thread only.
 */
class VOXELTECH_API FVoxelEffectsCore
{
public:
	/** Floats Step writes per particle: three RGBA texels (place and size, color and opacity, turn and glow). */
	static constexpr int32 FloatsPerParticle = 12;

	/** Returns null and sets OutError when a definition is broken. */
	static TUniquePtr<FVoxelEffectsCore> Create(
		const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed, FString& OutError);

	~FVoxelEffectsCore();
	FVoxelEffectsCore(const FVoxelEffectsCore&) = delete;
	FVoxelEffectsCore& operator=(const FVoxelEffectsCore&) = delete;

	/** Replaces the ambient effects of a chunk column with those of its blocks in Spots (world blocks). */
	void SetColumn(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& Spots);

	/** Plays the effect a block of palette number Number at Block plays once at Trigger, if it has one. */
	void Trigger(EVoxelEffectTrigger Trigger, const FIntVector& Block, uint16 Number);

	/** Plays an effect's bursts once in the block whose lowest corner is Block (blocks), in the colors of
	 *  the block of palette number ColorsOf (0 for none). False when there is no effect with that ID, or it only
	 *  plays on and on (those play from blocks near the camera). */
	bool Play(const FString& Effect, const FVector& Block, uint16 ColorsOf);
	bool FluidContact(uint16 Number, const FVector& Surface, float Influence);

	/** The shapes particles take, in the order Step groups them. */
	TArray<FVoxelEffectShape> Shapes() const;

	/** Moves the particles a frame on and writes them into Texels grouped by shape (FloatsPerParticle each, in
	 *  Unreal's axes and centimeters): shape s from particle s * PerShape on, Counts[s] of them. FloorBelow gives the
	 *  ground height (blocks) under a point (blocks). */
	void Step(const FVoxelEffectsFrame& Frame, TFunctionRef<double(const FVector&)> FloorBelow, float* Texels, int32 PerShape,
		TArray<uint32>& Counts);

private:
	explicit FVoxelEffectsCore(VtEffects* InEffects) : Effects(InEffects) {}

	VtEffects* Effects;
};
