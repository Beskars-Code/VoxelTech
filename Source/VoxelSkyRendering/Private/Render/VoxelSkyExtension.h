#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"

class FVoxelSkyScene;

/** Tells the voxel sky which views of a frame belong to its world: the renderer's post-opaque hook runs for every
 *  world's views. */
class FVoxelSkyExtension final : public FWorldSceneViewExtension
{
public:
	FVoxelSkyExtension(const FAutoRegister& AutoRegister, UWorld* World, TSharedRef<FVoxelSkyScene, ESPMode::ThreadSafe> InScene);

	virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily) override;
	virtual void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView,
		const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures) override;

private:
	TSharedRef<FVoxelSkyScene, ESPMode::ThreadSafe> Scene;
};
