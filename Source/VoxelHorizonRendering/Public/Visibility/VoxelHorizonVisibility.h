#pragma once

#include "CoreMinimal.h"
#include "RHIResources.h"
#include "RenderGraphResources.h"

class FSceneView;
class FRHICommandListBase;
class FRDGPooledBuffer;
class FVoxelHorizonVisibilityRenderer;

/** Immutable node bounds and unculled pieces of one drawn-tile revision. */
class VOXELHORIZONRENDERING_API FVoxelHorizonVisibilitySource
{
public:
	~FVoxelHorizonVisibilitySource();
	uint32 CandidateCount() const { return PiecesCount; }
	uint32 SolidCapacity() const { return SolidCount; }
	uint32 WaterCapacity() const { return WaterCount; }

private:
	FVoxelHorizonVisibilitySource(FRHICommandListBase& Commands, TArray<FIntVector4> Bounds, TArray<FUintVector4> Pieces);
	TRefCountPtr<FRDGPooledBuffer> NodeBounds;
	TRefCountPtr<FRDGPooledBuffer> Candidates;
	uint32 PiecesCount = 0;
	uint32 SolidCount = 0;
	uint32 WaterCount = 0;

	friend class FVoxelHorizonVisibilityRenderer;
	friend VOXELHORIZONRENDERING_API TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> MakeHorizonVisibilitySource(
		FRHICommandListBase&, TArray<FIntVector4>, TArray<FUintVector4>);
};

/** One view's GPU-written piece lists and the two indexed indirect draws that consume them. */
class VOXELHORIZONRENDERING_API FVoxelHorizonVisibilityDraw
{
public:
	~FVoxelHorizonVisibilityDraw();
	FShaderResourceViewRHIRef SolidPieces;
	FShaderResourceViewRHIRef WaterPieces;
	FBufferRHIRef Arguments;

private:
	FVoxelHorizonVisibilityDraw(FRHICommandListBase& Commands, uint32 SolidCapacity, uint32 WaterCapacity);
	TRefCountPtr<FRDGPooledBuffer> SolidStorage;
	TRefCountPtr<FRDGPooledBuffer> WaterStorage;
	TRefCountPtr<FRDGPooledBuffer> ArgumentStorage;
	uint32 SolidCount;
	uint32 WaterCount;

	friend class FVoxelHorizonVisibilityRenderer;
};

/** Bounds are paired min/max int4s in blocks (x, height, z); each piece is first quad, packed header/count,
 *  node index and direction bucket (0..5 solid, 6 water). Uploads metadata once. Render thread callers only. */
VOXELHORIZONRENDERING_API TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> MakeHorizonVisibilitySource(
	FRHICommandListBase& Commands, TArray<FIntVector4> Bounds, TArray<FUintVector4> Pieces);

/** Queues compute before the view draws. Null uses the caller's CPU path when compute is unavailable. */
VOXELHORIZONRENDERING_API TSharedPtr<const FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> QueueHorizonVisibility(
	FRHICommandListBase& Commands, TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> Source,
	const FSceneView& View, FVector2f Planet, float Pull, bool bAllFaces);

/** Registers render-graph hooks once the engine exists; releases them and their buffers at module shutdown. */
VOXELHORIZONRENDERING_API void InitializeHorizonVisibility();
VOXELHORIZONRENDERING_API void ReleaseHorizonVisibility();
