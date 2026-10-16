#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;
struct FVoxelSectionMesh;

/** Builds a static mesh at runtime from a plant's voxel mesh (vertex colors, no collision), so chunks can draw it many times as instances. */
UStaticMesh* MakeVoxelPlantMesh(const FVoxelSectionMesh& Mesh, UMaterialInterface* Material, UObject* Outer);
