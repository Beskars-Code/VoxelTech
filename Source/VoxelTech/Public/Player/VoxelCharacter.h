#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "VoxelCharacter.generated.h"

class SWidget;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class USpringArmComponent;
class UVoxelBodyComponent;
class UVoxelBuildingComponent;
class UVoxelMotionComponent;
struct FInputActionValue;

/** Where the player's camera is. F5 cycles through them. */
enum class EVoxelView : uint8
{
	FirstPerson,
	/** Third person, from behind. */
	Behind,
	/** Third person, facing the player. */
	Front,
};

/**
 * The player: the player creature's voxel body and its movement (both from its
 * entity file), a camera with three views, placing and breaking blocks, the
 * hotbar, chat and the inventory. Arrives where the server says it is (where it
 * left, or spawn for a new player) once the ground there has loaded, and again
 * after every server move such as /tp; until then it waits, frozen.
 *
 * WASD walks, the mouse looks, Space jumps (double-tap to fly when allowed,
 * then Space rises and Shift sinks), left click breaks, right click places,
 * 1 to 9 and the wheel pick the hotbar slot, F5 changes the view, Tab opens the
 * inventory (the creative one in creative), T or Enter opens the chat and /
 * opens it ready for a command.
 */
UCLASS()
class VOXELTECH_API AVoxelCharacter : public APawn
{
	GENERATED_BODY()

public:
	AVoxelCharacter();

	/** Puts the player's feet at a location and lets them walk. */
	void ArriveAt(const FVector& Location);

	/** Whether the player stands in the world and moves (not waiting for ground). */
	bool HasArrived() const { return bArrived; }

	/** When the game began holding the player still for the ground under them to load; unset while they stand in the world. */
	TOptional<double> GetWaitingSince() const { return WaitingSince; }

	EVoxelView GetView() const { return View; }
	void SetView(EVoxelView NewView);

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

private:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void StartJump();
	/** Arrives at the server's location for the player, or at spawn, once the ground there has loaded. */
	void TryArrive();
	void StopJump();
	void SetDescend(bool bHeld);
	void UpdateRise();
	void CycleView();
	void OpenInventory();
	void OpenChat(FString Start);
	void SelectHotbarSlot(int32 Slot);
	void ScrollHotbar(const FInputActionValue& Value);
	void ReportLocation();
	bool ShouldStopFlying() const;
	void ShowHud();

	/** Builds or rebuilds the body from what the player wears on the server. */
	void ShowBody();
	void HandleContainerChanged(uint64 Container);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UVoxelMotionComponent> Motion;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UVoxelBodyComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UVoxelBuildingComponent> Building;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	// Input is built in code, so the game needs no input assets.
	UPROPERTY()
	TObjectPtr<UInputMappingContext> Controls;

	UPROPERTY()
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY()
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY()
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY()
	TObjectPtr<UInputAction> DescendAction;

	UPROPERTY()
	TObjectPtr<UInputAction> ViewAction;

	UPROPERTY()
	TObjectPtr<UInputAction> InventoryAction;

	UPROPERTY()
	TObjectPtr<UInputAction> BreakAction;

	UPROPERTY()
	TObjectPtr<UInputAction> PlaceAction;

	UPROPERTY()
	TObjectPtr<UInputAction> ChatAction;

	UPROPERTY()
	TObjectPtr<UInputAction> CommandAction;

	UPROPERTY()
	TObjectPtr<UInputAction> HotbarScrollAction;

	/** Keys 1 to 9 pick hotbar slots 0 to 8. */
	UPROPERTY()
	TArray<TObjectPtr<UInputAction>> HotbarSlotActions;

	EVoxelView View = EVoxelView::FirstPerson;
	bool bArrived = false;
	TOptional<double> WaitingSince;
	bool bJumpHeld = false;
	bool bDescendHeld = false;
	/** When Space was last pressed, to notice a double tap. */
	double LastJumpPress = -1.0;
	double LastLocationReport = -1.0;
	TSharedPtr<SWidget> Hud;
	FDelegateHandle GameplayReadyHandle;
	FDelegateHandle ContainerChangedHandle;
	FDelegateHandle MovedHandle;
};
