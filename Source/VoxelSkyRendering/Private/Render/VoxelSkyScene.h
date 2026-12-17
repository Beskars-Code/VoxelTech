#pragma once

#include "CoreMinimal.h"
#include "SceneView.h"
#include "VoxelSkyParams.h"

class FPostOpaqueRenderParameters;
class FRHIUniformBuffer;

/** The voxel sky's render-thread side: the numbers to draw, which views belong to its world, and the pass itself, run by
 *  the renderer's post-opaque hook (after Unreal's sky and fog, before translucency and the light shafts' bloom).
 *  Everything here runs on the render thread. */
class FVoxelSkyScene final : public TSharedFromThis<FVoxelSkyScene, ESPMode::ThreadSafe>
{
public:
	/** Hooks the renderer's post-opaque step. */
	void Start();
	/** Lets go of the hook; nothing is drawn after. */
	void Stop();

	void SetParams(FVoxelSkyParams InParams) { Params = MoveTemp(InParams); }
	/** Forgets last frame's views: a new frame of this world begins. */
	void BeginFrame() { Views.Reset(); }
	/** Remembers a view of this world (met after its base pass), so the hook draws into it and no other world's. */
	void NoteView(const FSceneView& View);

private:
	struct FNotedView
	{
		TUniformBufferRef<FViewUniformShaderParameters> ViewBuffer;
		/** Where its camera is, in Unreal world centimeters. */
		FVector Origin;
	};

	void DrawView(FPostOpaqueRenderParameters& Parameters);
	const FNotedView* FindView(const FRHIUniformBuffer* ViewBuffer) const;

	FVoxelSkyParams Params;
	TArray<FNotedView> Views;
	FDelegateHandle Hook;
};
