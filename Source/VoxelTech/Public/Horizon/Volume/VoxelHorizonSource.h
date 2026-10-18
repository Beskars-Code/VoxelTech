#pragma once

#include "Horizon/Volume/VoxelHorizonVolume.h"

class FVoxelHorizonWorkReservation;

using FVoxelHorizonVolumePtr = TSharedPtr<const FVoxelHorizonVolume, ESPMode::ThreadSafe>;

struct FVoxelHorizonEditedFacing { uint16 Cell; uint8 Facing; uint8 Reserved = 0; };
struct FVoxelHorizonEditedPart { uint16 Cell; uint16 Part; };
static_assert(sizeof(FVoxelHorizonEditedFacing) == 4);
static_assert(sizeof(FVoxelHorizonEditedPart) == 4);

/** Complete immutable authoritative section. Metadata arrays remain strictly sorted by unique cell. */
struct FVoxelHorizonEditedSection
{
	FIntPoint Chunk = FIntPoint::ZeroValue;
	int32 Level = 0;
	TArray<uint16> Blocks;
	TArray<FVoxelHorizonEditedFacing> Facings;
	TArray<FVoxelHorizonEditedPart> Parts;
	/** Computed once after filling/sorting and before publishing the const snapshot. */
	void SealIdentity();
	FSHAHash Identity;
};

/** All dependencies are owned for the duration of source work; children are absent or NW, NE, SW, SE. */
struct FVoxelHorizonSourceInput
{
	FIntVector Tile = FIntVector::ZeroValue;
	TArray<TSharedRef<const FVoxelHorizonEditedSection, ESPMode::ThreadSafe>> Sections;
	TStaticArray<FVoxelHorizonVolumePtr, 4> Children;
	uint64 MaxRuns = 0;
	TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work;
};
