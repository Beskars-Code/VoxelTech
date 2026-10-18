#pragma once

#include "CoreMinimal.h"
#include "Templates/Atomic.h"
#include "Horizon/Volume/VoxelHorizonSource.h"
#include "VoxelHorizonFace.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"

struct VtHorizon;
class FVoxelTerrainCore;
class FVoxelHorizonCache;

struct FVoxelHorizonMesh
{
	TArray<FVoxelHorizonFace> Faces;
	int64 Bytes() const;
};

/** Source-derived selection metadata. Source values never depend on a parent morph. */
struct FVoxelHorizonSurface
{
	FVector2f HeightBounds = FVector2f::ZeroVector;
	float CoarseningError = 0;
	bool bShoreline = false;
	bool bUniformWater = false;
};

struct FVoxelHorizonMeshes
{
private:
	friend class FVoxelHorizonCore;
	// Declared first so face arrays are destroyed before their payload charge.
	TSharedPtr<const FVoxelHorizonFacePayload, ESPMode::ThreadSafe> Payload;

public:
	FVoxelHorizonMeshes() = default;
	FVoxelHorizonMeshes(FVoxelHorizonMeshes&&) = default;
	FVoxelHorizonMeshes& operator=(FVoxelHorizonMeshes&& Other);
	FVoxelHorizonMeshes(const FVoxelHorizonMeshes&) = delete;
	FVoxelHorizonMeshes& operator=(const FVoxelHorizonMeshes&) = delete;
	FVoxelHorizonMesh Solid;
	FVoxelHorizonMesh Cutout;
	FVoxelHorizonMesh Water;
	FVoxelHorizonSurface Surface;
	FVoxelHorizonGrid Grid;
	int64 Bytes() const { return Solid.Bytes() + Cutout.Bytes() + Water.Bytes(); }
	int64 PayloadBytes() const;
};

/** Immutable world generator. Construct and mesh on workers; never holds Unreal objects. */
class VOXELTECH_API FVoxelHorizonCore
{
public:
	static TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Create(
		const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette,
		const FVoxelTerrainCore& Surface, uint64 Seed, TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FString& Error);
	~FVoxelHorizonCore();
	FVoxelHorizonVolumePtr BuildSource(const FVoxelHorizonSourceInput& Input, const TAtomic<bool>& Cancelled,
		FSHAHash& SourceFingerprint, FString& Error) const;
	TOptional<FVoxelHorizonMeshes> Mesh(const FVoxelHorizonVolume& Volume, uint64 MaxFaces,
		const TAtomic<bool>& Cancelled, TSharedRef<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work, FString& Error) const;
	FSHAHash BaseInputKey(const FVoxelHorizonSourceInput& Input) const;
	FSHAHash SourceFingerprint(const FVoxelHorizonSourceInput& Input) const;
	void CommitSource(const FSHAHash& BaseKey, const FSHAHash& Fingerprint, FVoxelHorizonVolumePtr Volume,
		TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work);
	int64 ChargedBytes() const;
	TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> ReserveWork(int64 Bytes, int64 Limit) const;
	uint64 RustWorkBytes(uint64 MaxRuns, uint64 MaxFaces, uint64 Sections) const;
	FString CacheStats() const;
	/** Deletes this seed's tiles from disk once no tile job uses this generator any more. */
	void DiscardCache();
	int32 HalfSize() const { return WorldHalfSize; }
	int32 Height() const { return WorldHeight; }
	static int32 Span(const FIntVector& Tile) { return 15 * (1 << Tile.Z); }

private:
	bool ChargeMeshes(FVoxelHorizonMeshes& Meshes, const TSharedRef<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe>& Work, FString& Error) const;
	FVoxelHorizonVolumePtr LoadSource(const FVoxelHorizonSourceInput& Input, FSHAHash& Fingerprint) const;
	FVoxelHorizonVolumePtr GenerateSource(const FVoxelHorizonSourceInput& Input, const TAtomic<bool>& Cancelled, FString& Error) const;
	TOptional<FVoxelHorizonMeshes> GenerateMesh(const FVoxelHorizonVolume& Volume, uint64 MaxFaces,
		const TAtomic<bool>& Cancelled, FString& Error) const;
	FVoxelHorizonCore(VtHorizon* InHorizon, int32 InHalfSize, int32 InHeight, TSharedRef<FVoxelHorizonCache, ESPMode::ThreadSafe> InCache,
		TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> InMemory);
	VtHorizon* Horizon;
	TSharedRef<FVoxelHorizonCache, ESPMode::ThreadSafe> Cache;
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory;
	int32 WorldHalfSize;
	int32 WorldHeight;
};
