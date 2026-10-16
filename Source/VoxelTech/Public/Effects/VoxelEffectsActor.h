#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Terrain/VoxelTerrainCore.h"
#include "VoxelEffectsActor.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UTexture2D;

/**
 * Draws every effect particle, one batch per shape (a leaf, a chunk, a puff, a single voxel): each batch is
 * copies of its shape's voxel mesh, each copy placed, sized, turned and tinted by the GPU (M_VoxelEffect) from
 * its particle's three texels in a small float texture that the effects fill every frame. A batch starts small
 * and doubles when more of its particles live; unused copies have size 0, and a batch with none is hidden.
 * Follows the camera, so positions stay small.
 */
UCLASS()
class VOXELTECH_API AVoxelEffectsActor : public AActor
{
	GENERATED_BODY()

public:
	/** The most particles of one shape: the effects library's cap (crates/effects MOST_PER_SHAPE). */
	static constexpr int32 MostPerShape = 1024;

	AVoxelEffectsActor();

	/** Builds a batch per shape (meshes in centimeters at their voxels' own size) and the particle texture,
	 *  drawn with Material (M_VoxelEffect). */
	void Setup(UMaterialInterface* Material, TArray<FVoxelSectionMesh> InShapes);

	/** Moves to the camera's block (Unreal centimeters) and returns where it now stands. */
	FVector Follow(const FVector& Camera);

	/** Where this frame's particles go: MostPerShape times FVoxelEffectsCore::FloatsPerParticle floats per shape. */
	float* Texels() { return Data.GetData(); }

	/** Shows, for each shape, the first Counts[shape] of its particles written into Texels and hides the rest. */
	void Show(const TArray<uint32>& Counts);

private:
	/** Rebuilds a shape's batch with Copies copies of its mesh. */
	void BuildBatch(int32 Shape, int32 Copies);
	/** Clears the particles of a shape that died since last frame, and returns how many texture rows it uses. */
	int32 PrepareShape(int32 Shape, int32 Count);
	/** Uploads the texture rows the shapes use: Rows[shape] rows from each shape's first. */
	void Upload(const TArray<int32>& Rows);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UTexture2D> Particles;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	TArray<FVoxelSectionMesh> Shapes;
	TArray<float> Data;
	/** Copies of each shape's mesh in its batch. */
	TArray<int32> Copies;
	/** Particles of each shape shown last frame, so the ones that died are cleared. */
	TArray<int32> Shown;
};
