#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"

class FVoxelLightScene;

/** Runs the voxel lighting in one world's frames: its uploads and light spreading before the views, its shadows and
 *  lighting pass after each view's base pass. */
class FVoxelLightExtension final : public FWorldSceneViewExtension
{
public:
	FVoxelLightExtension(const FAutoRegister& AutoRegister, UWorld* World, TSharedRef<FVoxelLightScene, ESPMode::ThreadSafe> InScene);

	virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily) override;
	virtual void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView,
		const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures) override;

private:
	TSharedRef<FVoxelLightScene, ESPMode::ThreadSafe> Scene;
};
