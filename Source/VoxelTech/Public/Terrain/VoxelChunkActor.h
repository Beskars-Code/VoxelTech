#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelChunkActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPointLightComponent;
class UProceduralMeshComponent;
class UStaticMesh;
struct FVoxelBlockLight;
struct FVoxelBlockSpot;
struct FVoxelChunkMeshes;
struct FVoxelChunkMeshBand;

/** The materials a chunk column draws with. */
struct FVoxelChunkMaterials
{
	UMaterialInterface* Terrain = nullptr;
	/** See-through blocks (leaves), with their gaps cut out. */
	UMaterialInterface* Cutout = nullptr;
	/** The raised details drawn on the shells above faces. */
	UMaterialInterface* Details = nullptr;
	UMaterialInterface* Liquid = nullptr;
};

/** One block's point light, with what flickering it needs. */
USTRUCT()
struct FVoxelChunkLight
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UPointLightComponent> Component;

	/** Candela when it is not flickering. */
	float Intensity = 0.f;

	/** How much it flickers, 0 (steady) to 1. */
	float Flicker = 0.f;
};

/** Draws one chunk column with main surfaces in vertical bands and collision near the player. Spawned and fed by UVoxelTerrainSubsystem. */
UCLASS()
class VOXELTECH_API AVoxelChunkActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelChunkActor();

	/** Replaces the meshes: solid faces and faces of solid blocks giving light (with collision when bCollision), see-through
	 *  faces, details shells and liquid surfaces (without). */
	void ShowMesh(const FVoxelChunkMeshes& Meshes, const FVoxelChunkMaterials& Materials, bool bCollision);

	/** Gives the solid and light-giving faces collision or takes it away, without uploading the meshes again. Collision
	 *  cooks on worker threads and appears a few frames later. */
	void SetCollision(bool bCollision);

	/** Replaces the plants (grass, flowers): one instance per plant block, of its kind's mesh, without collision. A plant
	 *  facing a side (a wall torch) shows its kind's wall mesh, when it has one, turned to its facing. */
	void ShowPlants(const TArray<FVoxelBlockSpot>& Plants, const TMap<uint16, TObjectPtr<UStaticMesh>>& PlantMeshes,
		const TMap<uint16, TObjectPtr<UStaticMesh>>& WallMeshes);

	/** Replaces the point lights: one per block giving light, of its color, reaching its level in blocks,
	 *  CandelaPerLevel bright per level, where its flame is (a wall torch's leans out from the wall). Lights kept
	 *  from before stay as they are, so they never blink. */
	void ShowLights(const TArray<FVoxelBlockSpot>& Lights, const TMap<uint16, FVoxelBlockLight>& BlockLights, float CandelaPerLevel);

	/** Calls Visit with every flickering light (a torch's), its steady intensity and how much it flickers. */
	void ForEachFlickeringLight(TFunctionRef<void(UPointLightComponent&, float, float)> Visit) const;

	/** Draws the details' shells only within Distance (centimeters) of the camera, where they have not faded out; none at 0. */
	void SetDetailDistance(float Distance);

	/** Includes this column's mesh components in ray tracing while their bounds are within Distance (centimeters), the
	 *  details' volumes only when bDetails: their material draws along the camera's rays alone, and ray tracing, which
	 *  ignores its mask, would take each shell for a solid lid a quarter block over its face. */
	void SetRayTracingView(const FVector& Center, double Distance, bool bDetails);

private:
	UProceduralMeshComponent& FindOrCreateSurfaceBand(int32 Level);
	void ShowSurfaceBand(UProceduralMeshComponent& Target, const FVoxelChunkMeshBand& Band, const FVoxelChunkMaterials& Materials);
	void RemoveUnusedSurfaceBands(TConstArrayView<FVoxelChunkMeshBand> Bands);

	/** Shows each kind's instances in ByKind with its mesh in Meshes, on its component in Components; clears the others. */
	void ShowInstances(const TMap<uint16, TArray<FTransform>>& ByKind, const TMap<uint16, TObjectPtr<UStaticMesh>>& Meshes,
		TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Components);
	UInstancedStaticMeshComponent* PlantComponent(uint16 Number, UStaticMesh* PlantMesh,
		TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Components);
	/** Removes every light whose block is not in Wanted. */
	void RemoveLightsBut(const TMap<FIntVector, const FVoxelBlockSpot*>& Wanted);
	/** A new point light, placed, colored and sized by ShowLights. */
	UPointLightComponent* NewLightComponent();

	/** Shows one section without collision (SetCollision gives it). */
	void ShowSection(UProceduralMeshComponent& Target, int32 Section, const struct FVoxelSectionMesh& SectionMesh,
		UMaterialInterface* Material);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	/** Additional main surfaces, by vertical band; band zero uses the root mesh. */
	UPROPERTY()
	TMap<int32, TObjectPtr<UProceduralMeshComponent>> SurfaceBands;

	/** The raised details' shells: their own component, so they cast no shadows (their rays only make sense from the camera). */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> DetailsMesh;

	/** Faces of solid blocks that give light (lamps): their own component, so they cast no shadows, or they would hold
	 *  their own light in. Other blocks still shadow it. */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> LitMesh;

	/** One instanced mesh per plant kind (palette number) in this chunk column. */
	UPROPERTY()
	TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>> PlantComponents;

	/** One instanced mesh per plant kind on walls (wall torches) in this chunk column. */
	UPROPERTY()
	TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>> WallComponents;

	/** One point light per block giving light in this chunk column, by block position. */
	UPROPERTY()
	TMap<FIntVector, FVoxelChunkLight> LightComponents;
};
