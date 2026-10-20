#include "Render/VoxelLightExtension.h"

#include "Render/VoxelLightScene.h"
#include "SceneView.h"

FVoxelLightExtension::FVoxelLightExtension(const FAutoRegister& AutoRegister, UWorld* World, TSharedRef<FVoxelLightScene, ESPMode::ThreadSafe> InScene)
	: FWorldSceneViewExtension(AutoRegister, World), Scene(MoveTemp(InScene))
{
}

void FVoxelLightExtension::PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily)
{
	Scene->Prepare(GraphBuilder, InViewFamily.GetFeatureLevel());
}

void FVoxelLightExtension::PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView,
	const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures)
{
	Scene->LightView(GraphBuilder, InView, RenderTargets);
}
