#include "Render/VoxelSkyExtension.h"

#include "Render/VoxelSkyScene.h"
#include "SceneView.h"

FVoxelSkyExtension::FVoxelSkyExtension(const FAutoRegister& AutoRegister, UWorld* World, TSharedRef<FVoxelSkyScene, ESPMode::ThreadSafe> InScene)
	: FWorldSceneViewExtension(AutoRegister, World), Scene(MoveTemp(InScene))
{
}

void FVoxelSkyExtension::PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily)
{
	Scene->BeginFrame();
}

void FVoxelSkyExtension::PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView,
	const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures)
{
	Scene->NoteView(InView);
}
