#pragma once

#include "Components/MeshComponent.h"
#include "Horizon/VoxelHorizonCore.h"
#include "VoxelHorizonComponent.generated.h"

class FVoxelHorizonGpuTiles;

/**
 * All far terrain, in one primitive: the tiles uploaded to the graphics card and which of them draw, every frame in
 * one draw per material (material 0 solid, 1 water). The game thread passes changes along; the render thread keeps
 * the tiles across render state rebuilds.
 */
UCLASS()
class VOXELTECH_API UVoxelHorizonComponent : public UMeshComponent
{
	GENERATED_BODY()

public:
	UVoxelHorizonComponent();

	/** Uploads a built tile, replacing the one at its key. */
	void AddTile(FVoxelHorizonTileMeshRef Mesh);
	void RemoveTile(const FVoxelHorizonTileKey& Key);
	/** The uploaded tiles to draw, by FVoxelHorizonTileKey::Pack. */
	void SetDrawn(TArray<FVoxelHorizonDrawTile> Tiles);
	/** The planet's radius and how far the world stays flat, in blocks (crates/horizon/src/planet.rs), and the share
	 *  of its distance far terrain is pulled toward the camera so it wins over coincident near faces at the seam. */
	void SetPlanet(double Radius, double Flat, double Pull);

	FPrimitiveSceneProxy* CreateSceneProxy() override;
	FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	int32 GetNumMaterials() const override { return 2; }
	void OnUnregister() override;

private:
	TSharedPtr<FVoxelHorizonGpuTiles, ESPMode::ThreadSafe> Gpu;
};
