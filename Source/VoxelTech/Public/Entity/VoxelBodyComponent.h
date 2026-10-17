#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "VoxelBodyComponent.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/**
 * A creature's visible body: one voxel mesh per part, in its appearance plus whatever it wears, moved every frame
 * by its animation file (crates/animation): limbs swing and bend, the body bobs and breathes, the head turns with
 * where it looks. The body turns on its own, toward where the creature walks, so it sits at the feet with a world
 * yaw of its own. The owner's UVoxelMotionComponent says how it moves.
 */
UCLASS()
class VOXELTECH_API UVoxelBodyComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UVoxelBodyComponent();

	/** The creature's own number (its animation's rhythm and the colors its wearables vary): the owner's unique ID unless
	 *  set, as the server's number of a creature is. Set it before Show. */
	void SetSeed(uint32 InSeed);

	/** Builds the body of a creature wearing these item IDs (or wearable IDs, such as a creature's variant). Call again
	 *  when what it wears changes or the core is replaced. */
	void Show(const FVoxelGameplayCore& Core, uint32 Entity, const TArray<FString>& WornItems);

	/** Whether the owner's own camera sees the body. Hidden in first person; it still casts a shadow. */
	void SetSeenByOwner(bool bSeen);

	/** Whether its arm swings (breaking, placing, attacking); the owner sets it every frame. */
	void SetSwinging(bool bInSwinging) { bSwinging = bInSwinging; }
	/** What else it does (EVoxelAction bits: crouching, eating, placing); the owner sets it every frame. */
	void SetActions(uint32 InActions) { Actions = InActions; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void OnRegister() override;

private:
	void LoadMaterial();
	void RebuildParts(const FVoxelGameplayCore& Core, uint32 Entity);
	UProceduralMeshComponent* MakePart(const FVoxelPartInfo& Info);
	FVoxelCreatureState ObserveOwner() const;

	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> PartMeshes;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Material;

	/** The core and creature the parts were built from: animating with another core waits for the next Show. */
	const FVoxelGameplayCore* ShownCore = nullptr;
	uint32 ShownEntity = 0;
	TUniquePtr<FVoxelAnimator> Animator;
	/** Where each part goes this frame, reused between frames. */
	TArray<FTransform> Placements;
	bool bSeenByOwner = true;
	bool bSwinging = false;
	uint32 Actions = 0;
	TOptional<uint32> Seed;
};
