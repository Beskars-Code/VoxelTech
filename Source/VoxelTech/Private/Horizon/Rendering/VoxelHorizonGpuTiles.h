#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "RHIResources.h"
#include "Horizon/VoxelHorizonCore.h"

class FSceneView;
struct FConvexVolume;
class FRHICommandListImmediate;
class FRHICommandListBase;
class FVoxelHorizonVisibilitySource;

/** One view's pieces for the solid draw and the water draw: two words each (VoxelHorizonDraw). */
struct FVoxelHorizonPieces
{
	TArray<uint32> Solid;
	TArray<uint32> Water;
};

/**
 * Far tiles on the graphics card, after Voxy: every node's header and quads in one shared buffer, and which tiles
 * draw. Each frame a view lists the pieces of its visible nodes, leaving out direction groups that face away, and
 * draws them all at once. Render thread only: the game thread enqueues its changes.
 */
class FVoxelHorizonGpuTiles
{
public:
	void Add(FRHICommandListImmediate& RHICmdList, const FVoxelHorizonTileMesh& Mesh);
	void Remove(uint64 Id);
	void SetDrawn(FRHICommandListImmediate& RHICmdList, TArray<FVoxelHorizonDrawTile> InTiles);
	/** The planet's radius and how far the world stays flat, in blocks, as the shader bends it, and the share of its
	 *  distance far terrain is pulled toward the camera. */
	void SetPlanet(const FVector2f& InPlanet, float InPull);

	/** bAllFaces keeps the direction groups facing away too, for checks. */
	void Collect(const FSceneView& View, FVoxelHorizonPieces& Out, bool bAllFaces = false) const;
	FRHIShaderResourceView* GetQuads() const { return QuadsView; }
	FRHIShaderResourceView* GetSurfaces() const { return SurfacesView; }
	FRHIShaderResourceView* GetFades() const { return FadesView; }
	/** Immutable visibility metadata, rebuilt only when drawn geometry changes. */
	TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> VisibilitySource(FRHICommandListBase& Commands) const;
	const FVector2f& GetPlanet() const { return Planet; }
	float GetPull() const { return Pull; }
	/** Tiles uploaded and drawn and buffer use, for logs. */
	FString Describe() const;

private:
	struct FNode
	{
		int64 Header = 0;
		int64 First[VoxelHorizonDraw::Buckets] = {};
		uint32 Counts[VoxelHorizonDraw::Buckets] = {};
		double Low = 0;
		double High = 0;
	};

	struct FTile
	{
		FVoxelHorizonTileKey Key;
		int64 Start = 0;
		int64 Slots = 0;
		uint32 FadeIndex = 0;
		TArray<FNode> Nodes;
	};

	struct FRange
	{
		int64 Start;
		int64 Count;
	};

	/** A drawn tile's square in blocks, the heights its nodes span, and its nodes in DrawnNodes. */
	struct FDrawnTile
	{
		FVector2D Min;
		FVector2D Max;
		double Low;
		double High;
		int32 FirstNode;
		int32 NodeCount;
	};

	/** The first of Slots free slots, growing the buffer when needed; INDEX_NONE when it cannot grow further. */
	int64 Allocate(FRHICommandListImmediate& RHICmdList, int64 Slots);
	void Release(int64 Start, int64 Slots);
	/** False when the buffer would pass VoxelHorizonDraw::MaxSlots. */
	bool Grow(FRHICommandListImmediate& RHICmdList, int64 Needed);
	void RemoveTile(uint64 Id);
	uint32 AllocateFade(const FVector2f& Range);
	void UploadFades(FRHICommandListImmediate& RHICmdList);
	void UploadTile(FRHICommandListImmediate& RHICmdList, const FVoxelHorizonTileMesh& Mesh, FTile& Tile);
	static void WriteNode(const FVoxelHorizonTileMesh& Mesh, const FVoxelHorizonNodeMesh& Source, FTile& Tile,
		int64 Header, FVoxelHorizonQuad* QuadsOut, FVoxelHorizonSurface* SurfacesOut);
	void InvalidateDrawn();
	FString DescribeState() const;
	double Drop(double Distance) const;
	/** Copies the drawn tiles' nodes into one flat list, so each frame walks it without looking tiles up. */
	void RefreshDrawn() const;
	void VisibilityData(TArray<FIntVector4>& Bounds, TArray<FUintVector4>& Pieces) const;
	/** Adds the pieces of the drawn tile's nodes that the frustum shows. */
	void CollectTile(FVoxelHorizonPieces& Out, const FDrawnTile& Tile, const FVector& Camera, const FConvexVolume& Frustum, bool bAllFaces) const;
	/** Adds a node's pieces: the direction groups whose Faces can face the camera (all of them with bAllFaces), and the water. */
	static void AddNode(FVoxelHorizonPieces& Out, const FNode& Node, const bool (&Faces)[VoxelHorizonDraw::WaterBucket], bool bAllFaces);

	FBufferRHIRef Quads;
	FShaderResourceViewRHIRef QuadsView;
	FBufferRHIRef Surfaces;
	FShaderResourceViewRHIRef SurfacesView;
	FBufferRHIRef Fades;
	FShaderResourceViewRHIRef FadesView;
	TArray<FVector2f> FadeRanges;
	TArray<uint32> FreeFadeIndices;
	int32 FadeCapacity = 0;
	int64 Capacity = 0;
	/** Free slot ranges, by start, never touching. */
	TArray<FRange> Free;
	TMap<uint64, FTile> Tiles;
	TArray<uint64> Drawn;
	mutable TArray<FDrawnTile> DrawnTiles;
	mutable TArray<FNode> DrawnNodes;
	/** Tiles were added, removed or drawn since DrawnTiles was made. */
	mutable bool bDrawnChanged = true;
	mutable TSharedPtr<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> Visibility;
	/** View gathering can run in parallel; it shares only the flattened topology and immutable source. */
	mutable FCriticalSection DrawnMutex;
	FVector2f Planet = FVector2f::ZeroVector;
	float Pull = 0;
};
