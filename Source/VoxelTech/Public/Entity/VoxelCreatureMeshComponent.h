#pragma once

#include "Components/MeshComponent.h"
#include "VoxelCreatureMeshComponent.generated.h"

struct FVoxelPartMesh;
struct FVoxelCreatureMeshData;

/** One part of a body as a box: where its space is in the world this frame, and the box its voxels fill in centimeters
 *  from its joint. The voxel lighting casts creature shadows from these (UVoxelLightingSubsystem). */
struct FVoxelPartBox
{
	FTransform ToWorld;
	FBox Bounds;
};

/**
 * A whole creature body in one primitive, drawn in one draw (its shadow is the voxel lighting's, cast from GetPartBoxes): every part's mesh in one buffer, each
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
	void SetPose(const TArray<FTransform>& NewPlacements);
	/** Every part's box as posed by the last SetPose; none before the first pose. */
	void GetPartBoxes(TArray<FVoxelPartBox>& Out) const;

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
	/** The same placements as transforms, for GetPartBoxes. */
	TArray<FTransform> Placements;
	/** Each part's box around its vertices, in centimeters from its joint; invalid for a part without any. */
	TArray<FBox> PartBounds;
};
