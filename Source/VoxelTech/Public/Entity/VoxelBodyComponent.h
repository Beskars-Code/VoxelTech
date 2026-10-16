#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "VoxelBodyComponent.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/**
 * A creature's visible body: one voxel mesh per part, placed on its joint, in its
 * appearance plus whatever it wears. Limbs swing while it walks and the head tilts
 * with where it looks, all from its entity file. Sits at the feet, facing the actor's front.
 */
UCLASS()
class VOXELTECH_API UVoxelBodyComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UVoxelBodyComponent();

	/** Builds the body of a creature wearing these item IDs. Call again when what it wears changes. */
	void Show(const FVoxelGameplayCore& Core, uint32 Entity, const TArray<FString>& WornItems);

	/** Whether the owner's own camera sees the body. Hidden in first person; it still casts a shadow. */
	void SetSeenByOwner(bool bSeen);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	UProceduralMeshComponent* MakePart(const FVoxelPartInfo& Info);

	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> PartMeshes;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Material;

	TArray<FVoxelPartInfo> Parts;
	bool bSeenByOwner = true;
	/** Where the limbs are in their swing, from 0 to 1, moving on with distance walked. */
	double Stride = 0.0;
	/** How much the limbs swing, from 0 standing to 1 walking, eased so they settle when stopping. */
	float SwingAmount = 0.f;
	/** Centimeters per stride, from the creature's height. */
	float StrideLength = 150.f;
};
