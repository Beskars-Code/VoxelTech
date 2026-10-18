#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PawnMovementComponent.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "VoxelMotionComponent.generated.h"

/**
 * Moves a creature with the shared Rust movement (crates/movement): a box hitbox
 * against the block grid, at a fixed 60 steps per second in the server's units,
 * with the drawn position smoothed between steps. The creature's entity file gives
 * its hitbox and speeds, and the world's file its gravity. Movement input comes in
 * through AddMovementInput; jumping through SetJumpHeld.
 */
UCLASS()
class VOXELTECH_API UVoxelMotionComponent : public UPawnMovementComponent
{
	GENERATED_BODY()

public:
	UVoxelMotionComponent();

	/** Which creature this moves as (its hitbox and speeds). Nothing moves until it is set. */
	void SetEntity(uint32 InEntity);

	/** Puts the creature's feet at a location (Unreal units) and starts moving it. */
	void PlaceAt(const FVector& Location);

	/** Puts the creature at a location (Unreal units) and keeps it still there until PlaceAt, such as while the ground loads. */
	void HoldAt(const FVector& Location);

	void SetJumpHeld(bool bHeld) { bJumpHeld = bHeld; }
	/** Runs at the creature's run speed instead of walking. */
	void SetSprinting(bool bInSprinting) { bSprinting = bInSprinting; }
	bool IsSprinting() const { return bSprinting; }
	/** Flies instead of walking (only when the creature has a fly speed). */
	void SetFlying(bool bInFlying) { bFlying = bInFlying; }
	bool IsFlying() const { return bFlying; }
	/** While flying: 1 up, -1 down, 0 hover. */
	void SetRise(float InRise) { Rise = InRise; }
	/** Multiplies walking, running and flying speed (not jumping); 1 is normal. */
	void SetSpeed(float InSpeed) { Speed = InSpeed; }
	bool IsOnGround() const { return Current.bOnGround; }
	/** Where the feet are, in the server's units (blocks: x east, y up, z south). */
	FVector GetBlockPosition() const { return Current.Position; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	TOptional<uint32> Entity;
	bool bPlaced = false;
	bool bJumpHeld = false;
	bool bSprinting = false;
	bool bFlying = false;
	float Rise = 0.f;
	float Speed = 1.f;
	/** Movement input since the last step: frames between steps still count. */
	FVector InputSinceStep = FVector::ZeroVector;
	/** Time not yet simulated, less than one step after each tick. */
	double Pending = 0.0;
	FVoxelMotion Previous;
	FVoxelMotion Current;
};
