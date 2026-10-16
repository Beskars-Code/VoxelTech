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
struct FVoxelSectionMeshes;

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

/** Draws one chunk column of terrain (all its sections merged) and gives it collision. Spawned and fed by UVoxelTerrainSubsystem. */
UCLASS()
class VOXELTECH_API AVoxelChunkActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelChunkActor();

	/** Replaces the meshes: solid faces and faces of solid blocks giving light (with collision), see-through faces, details
	 *  shells and liquid surfaces (without). */
	void ShowMesh(const FVoxelSectionMeshes& Meshes, const FVoxelChunkMaterials& Materials);

	/** Replaces the plants (grass, flowers): one instance per plant block, of its kind's mesh, without collision. */
	void ShowPlants(const TArray<FVoxelBlockSpot>& Plants, const TMap<uint16, TObjectPtr<UStaticMesh>>& PlantMeshes);

	/** Replaces the point lights: one per block giving light, of its color, reaching its level in blocks,
	 *  CandelaPerLevel bright per level. Lights kept from before stay as they are, so they never blink. */
	void ShowLights(const TArray<FVoxelBlockSpot>& Lights, const TMap<uint16, FVoxelBlockLight>& BlockLights, float CandelaPerLevel);

	/** Calls Visit with every flickering light (a torch's), its steady intensity and how much it flickers. */
	void ForEachFlickeringLight(TFunctionRef<void(UPointLightComponent&, float, float)> Visit) const;

	/** Draws the details' shells only within Distance (centimeters) of the camera, where they have not faded out; none at 0. */
	void SetDetailDistance(float Distance);

	/** Includes this column's mesh components in ray tracing while their bounds are within Distance (centimeters). */
	void SetRayTracingView(const FVector& Center, double Distance);

private:
	UInstancedStaticMeshComponent* PlantComponent(uint16 Number, UStaticMesh* PlantMesh);
	/** Removes every light whose block is not in Wanted. */
	void RemoveLightsBut(const TMap<FIntVector, const FVoxelBlockLight*>& Wanted);
	/** A new point light for the block at Block, colored and sized by ShowLights. */
	UPointLightComponent* NewLightComponent(const FIntVector& Block);
	void FinishSolidCollision();

	void ShowSection(UProceduralMeshComponent& Target, int32 Section, const struct FVoxelSectionMesh& SectionMesh,
		UMaterialInterface* Material, bool bCollision = false);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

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

	/** One point light per block giving light in this chunk column, by block position. */
	UPROPERTY()
	TMap<FIntVector, FVoxelChunkLight> LightComponents;
};
