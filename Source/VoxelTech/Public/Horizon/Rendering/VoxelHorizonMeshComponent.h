#pragma once

#include "Components/MeshComponent.h"
#include "Horizon/VoxelHorizonCore.h"
#include "VoxelHorizonMeshComponent.generated.h"

/** Retained tile geometry. Each tile keeps independent visibility and occlusion. */
UCLASS()
class VOXELTECH_API UVoxelHorizonMeshComponent : public UMeshComponent
{
	GENERATED_BODY()

public:
	UVoxelHorizonMeshComponent();
	void SetMeshes(FVoxelHorizonMeshes&& Meshes);
	void OnComponentDestroyed(bool bDestroyingHierarchy) override;
	void OnUnregister() override;
	FPrimitiveSceneProxy* CreateSceneProxy() override;
	FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	int32 GetNumMaterials() const override { return 3; }
	const FVoxelHorizonMeshes& GetMeshes() const { return Data.Get(); }

private:
	TSharedRef<const FVoxelHorizonMeshes, ESPMode::ThreadSafe> Data;
	FBoxSphereBounds LocalBounds = FBoxSphereBounds(ForceInit);
};
