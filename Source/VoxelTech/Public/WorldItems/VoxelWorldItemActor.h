#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelWorldItemActor.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FVoxelPartMesh;

/**
 * One item lying in the world (a row of the server's `world_item` table), drawn where it rests as its small model,
 * slowly turning and bobbing like Minecraft's dropped items. A stack shows two or three copies, not its count.
 */
UCLASS()
class VOXELTECH_API AVoxelWorldItemActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelWorldItemActor();

	virtual void Tick(float DeltaSeconds) override;

	/** Draws Copies copies of Model; Phase (seconds) keeps items from turning and bobbing in step. */
	void Show(const FVoxelPartMesh& Model, UMaterialInterface* Material, int32 Copies, float Phase);
	int32 GetShownCopies() const { return Meshes.Num(); }

private:
	/** Turns and bobs above the resting point; the copies hang on it. */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Spin;

	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;

	float Age = 0.f;
};
