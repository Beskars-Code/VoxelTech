#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VoxelBuildingComponent.generated.h"

class FVoxelGameplayCore;
struct FVoxelItemInfo;
class UProceduralMeshComponent;
class UVoxelTerrainSubsystem;

/**
 * Placing and breaking blocks for the player: aims at the block in front of
 * their eyes (within reach), outlines it, breaks it while the break button is
 * held (at once in creative; in survival after the time the block takes with
 * the item in hand, the server's rule) and places the selected hotbar item
 * against the face aimed at, or opens the block's screen when it opens one (a
 * chest; crouching still places). Every change is a request; the server checks
 * it and changes the world.
 */
UCLASS()
class VOXELTECH_API UVoxelBuildingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** A block aimed at (world blocks: x east, y up, z south), and the face the aim enters it through (one unit step toward the aimer; zero when the eye is inside it). */
	struct FTarget
	{
		FIntVector Block;
		FIntVector Face;
		/** How far along the aim the block is, in blocks. */
		double Distance = 0.0;
	};

	UVoxelBuildingComponent();

	/** How far the player reaches, in blocks. The server allows a little more for lag. */
	static constexpr double ReachBlocks = 5.0;

	/** The block aimed at within reach, as of this frame's tick; unset when none is. */
	const TOptional<FTarget>& GetTarget() const { return Aimed; }
	/** The server's ID of the creature aimed at (nearer than any block), as of this frame's tick; unset when none is. */
	TOptional<uint64> GetAimedCreature() const { return AimedCreature; }

	/** The hotbar slot the hand holds, 0 to 8. */
	int32 GetSelectedSlot() const { return SelectedSlot; }
	void SelectSlot(int32 Slot);
	/** Moves the selection by Delta slots, wrapping around (the mouse wheel). */
	void CycleSlot(int32 Delta);
	/**
	 * Puts the item of the block aimed at in hand, as Minecraft's middle click does: selects its hotbar slot when the
	 * hotbar holds it, otherwise asks the server to bring it into the slot in hand when empty, else the first empty
	 * slot, else the slot in hand (in creative a full stack, which replaces what was there; in survival the backpack's
	 * stack, swapped with it). Nothing happens in survival when the player carries none.
	 */
	void PickBlock();

	void SetBreakHeld(bool bHeld);
	void SetPlaceHeld(bool bHeld);

	/** How far the block being broken is, from 0 to 1; 0 when nothing is being broken. */
	float GetBreakProgress() const;
	/** Whether the block being broken will drop anything with the item in hand: false when it needs a better tool. */
	bool WillBreakDrop() const { return bBreakDrops; }

	/** Whether the hand is at work: breaking the block aimed at, or just after asking to break or place one. The body swings its arm. */
	bool IsSwinging() const { return (bBreakHeld && Aimed.IsSet()) || BreakCooldown > 0.f || PlaceCooldown > 0.f; }
	/** Whether the hand's last swing placed a block rather than broke one; it holds until the next, so a swing ends as it began. */
	bool IsPlacing() const { return bPlacedLast; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	TOptional<FTarget> Aim() const;
	/** The ID of the item that places the block aimed at; empty when none is aimed at. */
	FString AimedItem() const;
	/** The first block within reach whose shape the ray from Start along Direction (blocks) meets, or with
	 * bFluidSources a fluid's source before it (what an empty bucket takes up). */
	TOptional<FTarget> AimAlong(const FVector& Start, const FVector& Direction, const FVoxelGameplayCore& Core,
		const UVoxelTerrainSubsystem& Terrain, bool bFluidSources) const;
	/** The creature the view aims at, nearer than the aimed block (Aimed, so call it after Aim). */
	TOptional<uint64> AimCreature() const;
	/** Hits a creature, at most every AttackSeconds while the button stays held. */
	void Attack(uint64 Creature);
	void Break(const FTarget& Target, float DeltaTime);
	/** Whether the block can be broken at all: an empty bucket aims at fluid too, which never breaks. */
	bool IsBreakable(const FIntVector& Block) const;
	/** Whether the break in progress is of this block with the item in hand now; the time depends on both. */
	bool IsBreakingWithHeld(const FIntVector& Block) const;
	/** Whether the break in progress has lasted the time it needs. */
	bool IsBreakDone() const;
	/** Tells the server the player starts on a block, and times it for the item in hand. */
	void StartBreaking(const FIntVector& Block);
	void AskToBreak(const FIntVector& Block);
	void Place(const FTarget& Target, float DeltaTime);
	/** Opens the screen of the block aimed at when it opens one and the player does not crouch; whether it did. */
	bool OpenAimed(const FTarget& Target);
	/** Uses the item in hand against the face aimed at: pours or takes up a fluid, spawns a creature, or places a block. */
	void UseHeld(const FTarget& Target);
	/** The ID of the item in the selected hotbar slot; empty for an empty hand. */
	FString HeldItemId() const;
	/** The item in the selected hotbar slot, if any. */
	TOptional<FVoxelItemInfo> HeldItem() const;
	void ShowOutline(const TOptional<FTarget>& Target);
	void BuildOutline();
	/** Rebuilds the outline's edges around a box of Size (centimeters, Unreal's axes) from its lowest corner. */
	void ShapeOutline(const FVector& Size);

	/** What Aim found this frame. */
	TOptional<FTarget> Aimed;
	TOptional<uint64> AimedCreature;
	int32 SelectedSlot = 0;
	bool bBreakHeld = false;
	bool bPlaceHeld = false;
	bool bPlacedLast = false;
	/** Seconds until another break or place may be asked for while the button stays held. */
	float BreakCooldown = 0.f;
	float PlaceCooldown = 0.f;
	/** The block being broken in survival, the item it is broken with (the time depends on it), and for how long. */
	TOptional<FIntVector> Breaking;
	FString BreakingWith;
	float BreakSeconds = 0.f;
	float BreakNeeds = 0.f;
	bool bBreakDrops = true;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Outline;
	/** The size of the box the outline is shaped for, in centimeters. */
	FVector OutlineSize = FVector::ZeroVector;
};
