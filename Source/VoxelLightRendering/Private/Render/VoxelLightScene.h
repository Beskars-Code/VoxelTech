#pragma once

#include "CoreMinimal.h"
#include "RenderGraphDefinitions.h"
#include "RenderGraphResources.h"
#include "VoxelLightBatch.h"

class FGlobalShaderMap;
class FRDGBuilder;
class FSceneView;
struct FRenderTargetBindingSlots;
struct IPooledRenderTarget;

/**
 * The voxel lighting on the GPU: the block window, the column tops window, the far tops, the light levels spread through
 * the blocks and the palette table, and the passes that keep them current and light each view. Render thread only, apart from
 * construction.
 */
class FVoxelLightScene
{
public:
	/** Queues one frame's changes and where the windows stand. */
	void Enqueue(FVoxelLightBatch&& Batch, const FVoxelLightFrame& Frame);

	/** Once per rendered frame, before the views: writes the queued blocks and tops and spreads light where they changed. */
	void Prepare(FRDGBuilder& Graph, ERHIFeatureLevel::Type FeatureLevel);

	/** After a view's base pass: traces the shadows and adds the light to the opaque surfaces it drew into Targets. */
	void LightView(FRDGBuilder& Graph, FSceneView& View, const FRenderTargetBindingSlots& Targets);

	/** Lets go of the GPU memory; nothing runs afterwards. */
	void Release();

	/** The textures and table as this frame's graph sees them. */
	struct FTextures
	{
		FRDGTextureRef Blocks = nullptr;
		FRDGTextureRef ColumnTops = nullptr;
		FRDGTextureRef FarTops = nullptr;
		FRDGTextureRef Light = nullptr;
		FRDGBufferRef Table = nullptr;
		uint32 BlockCount = 0;
	};

private:
	struct FQueued
	{
		FVoxelLightBatch Batch;
		FVoxelLightFrame Frame;
	};

	FTextures RegisterTextures(FRDGBuilder& Graph);
	/** Applies one queued frame: the palette table, the blocks and tops, then the light where they changed. */
	void ApplyQueued(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, FTextures& Textures, FQueued& Item);
	/** Whether this view gets the lighting: the player's view, once the lighting has its textures and is on. */
	bool ShouldLight(const FSceneView& View) const;

	TArray<FQueued> Pending;
	FVoxelLightFrame Frame;
	TRefCountPtr<IPooledRenderTarget> Blocks;
	TRefCountPtr<IPooledRenderTarget> ColumnTops;
	TRefCountPtr<IPooledRenderTarget> FarTops;
	TRefCountPtr<IPooledRenderTarget> Light;
	TRefCountPtr<FRDGPooledBuffer> Table;
	uint32 BlockCount = 0;
	bool bReleased = false;
};
