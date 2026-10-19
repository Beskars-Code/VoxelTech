#pragma once

#include "Components/MeshComponent.h"
#include "VoxelCreatureMeshComponent.generated.h"

struct FVoxelPartMesh;
struct FVoxelCreatureMeshData;

/**
 * A whole creature body in one primitive, drawn in one draw (plus its shadow): every part's mesh in one buffer, each
 * vertex moved by its part's placement on the graphics card (FVoxelCreatureVertexFactory). The body component gives
 * it the parts once (SetParts) and their placements every frame (SetPose). Its material needs the Geometry Cache
 * usage, which M_VoxelEntity has (Tools/assets/setup_editor_assets.py).
 */
UCLASS()
class VOXELTECH_API UVoxelCreatureMeshComponent : public UMeshComponent
{
	GENERATED_BODY()

public:
	UVoxelCreatureMeshComponent();

	/** The parts' meshes in part order, vertices in centimeters from each part's joint, and where each joint is at
	 *  rest (centimeters in the body), which sizes its bounds. Rebuilds its render state. */
	void SetParts(const TArray<FVoxelPartMesh>& Parts, const TArray<FVector>& RestJoints);
	/** Where each part goes this frame, in the component's space, in part order. */
	void SetPose(const TArray<FTransform>& Placements);

	FPrimitiveSceneProxy* CreateSceneProxy() override;
	FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	int32 GetNumMaterials() const override { return 1; }

protected:
	void SendRenderDynamicData_Concurrent() override;

private:
	/** Shared with the render thread, which never changes it. */
	TSharedPtr<const FVoxelCreatureMeshData, ESPMode::ThreadSafe> Mesh;
	/** The placements as rows the shader reads (12 floats a part), this frame. */
	TArray<float> Pose;
};
