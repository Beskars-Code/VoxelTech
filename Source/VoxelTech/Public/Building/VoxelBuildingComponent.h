#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VoxelBuildingComponent.generated.h"

class UProceduralMeshComponent;

/**
 * Placing and breaking blocks for the player: aims at the block in front of
 * their eyes (within reach), outlines it, breaks it while the break button is
 * held (at once in creative, after the block's hardness in survival) and
 * places the selected hotbar item against the face aimed at. Every change is
 * a request; the server checks it and changes the world.
 */
UCLASS()
class VOXELTECH_API UVoxelBuildingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UVoxelBuildingComponent();

	/** The hotbar slot the hand holds, 0 to 8. */
	int32 GetSelectedSlot() const { return SelectedSlot; }
	void SelectSlot(int32 Slot);
	/** Moves the selection by Delta slots, wrapping around (the mouse wheel). */
	void CycleSlot(int32 Delta);

	void SetBreakHeld(bool bHeld);
	void SetPlaceHeld(bool bHeld);

	/** How far the block being broken is, from 0 to 1; 0 when nothing is being broken. */
	float GetBreakProgress() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** A block aimed at, and the face the aim enters it through (one unit step toward the aimer). */
	struct FTarget
	{
		FIntVector Block;
		FIntVector Face;
	};

	TOptional<FTarget> Aim() const;
	void Break(const FTarget& Target, float DeltaTime);
	void StartBreaking(const FIntVector& Block);
	void AskToBreak(const FIntVector& Block);
	void Place(const FTarget& Target, float DeltaTime);
	void ShowOutline(const TOptional<FTarget>& Target);
	void BuildOutline();

	int32 SelectedSlot = 0;
	bool bBreakHeld = false;
	bool bPlaceHeld = false;
	/** Seconds until another break or place may be asked for while the button stays held. */
	float BreakCooldown = 0.f;
	float PlaceCooldown = 0.f;
	/** The block being broken in survival, and for how long. */
	TOptional<FIntVector> Breaking;
	float BreakSeconds = 0.f;
	float BreakNeeds = 0.f;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Outline;
};
