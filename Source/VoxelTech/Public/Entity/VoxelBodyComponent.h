#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Liquids/VoxelLiquidContact.h"
#include "VoxelBodyComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UVoxelCreatureMeshComponent;

/**
 * A creature's visible body: its parts' voxel meshes in its appearance plus whatever it wears, all drawn as one mesh
 * (UVoxelCreatureMeshComponent, one draw for the whole body), each part moved every frame
 * by its animation file (crates/animation): limbs swing and bend, the body bobs and breathes, the head turns with
 * where it looks. The body turns on its own, toward where the creature walks, so it sits at the feet with a world
 * yaw of its own. The owner's UVoxelMotionComponent says how it moves, or the owner sets it every frame (SetState: a
 * creature following the server's route).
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
	/** Everything it does this frame, for an owner with no UVoxelMotionComponent; the owner sets it every frame. */
	void SetState(const FVoxelCreatureState& State) { GivenState = State; }

	/** Tints it red for a moment: it was just hit. Needs the Hurt parameter of M_VoxelEntity. */
	void FlashHurt();
	/** How far it has tipped over onto its side, from 0 standing to 1 lying (it died). */
	void SetTip(float InTip) { Tip = FMath::Clamp(InTip, 0.f, 1.f); }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void OnRegister() override;

private:
	void LoadMaterial();
	/** The one mesh drawing every part, made on the first Show. */
	UVoxelCreatureMeshComponent* GetMesh();
	FVoxelCreatureState ObserveOwner() const;

	UPROPERTY()
	TObjectPtr<UVoxelCreatureMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Material;

	/** Its own copy of Material, made on the first hit, so only this body flashes red. */
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> HurtMaterial;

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
	TOptional<FVoxelCreatureState> GivenState;
	/** Seconds left of its red flash. */
	float HurtLeft = 0.f;
	float Tip = 0.f;
	FVoxelLiquidContact LiquidContact;
};
