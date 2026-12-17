#include "VoxelSkyPass.h"

#include "Render/VoxelSkyExtension.h"
#include "Render/VoxelSkyScene.h"
#include "RenderingThread.h"
#include "SceneViewExtension.h"

FVoxelSkyPass::FVoxelSkyPass(UWorld& World)
	: Scene(MakeShared<FVoxelSkyScene, ESPMode::ThreadSafe>())
{
	Extension = FSceneViewExtensions::NewExtension<FVoxelSkyExtension>(&World, Scene.ToSharedRef());
	ENQUEUE_RENDER_COMMAND(VoxelSkyStart)([Target = Scene](FRHICommandListImmediate&) { Target->Start(); });
}

FVoxelSkyPass::~FVoxelSkyPass()
{
	Extension.Reset();
	// The renderer calls the hook on the render thread: let go of it there.
	ENQUEUE_RENDER_COMMAND(VoxelSkyStop)([Released = MoveTemp(Scene)](FRHICommandListImmediate&) mutable
	{
		Released->Stop();
		Released.Reset();
	});
}

void FVoxelSkyPass::Set(const FVoxelSkyParams& Params)
{
	ENQUEUE_RENDER_COMMAND(VoxelSkySet)([Target = Scene, Copy = Params](FRHICommandListImmediate&) mutable
	{
		Target->SetParams(MoveTemp(Copy));
	});
}
