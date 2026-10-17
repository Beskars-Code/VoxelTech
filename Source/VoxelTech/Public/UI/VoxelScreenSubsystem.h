#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "VoxelScreenSubsystem.generated.h"

class FVoxelScreen;
class SWidget;

/**
 * Opens and closes the local player's screens (one at a time). An open screen sits
 * centered over the running game with the pointer shown; Esc or the key that
 * opened it closes it and hands the controls back to the game.
 */
UCLASS()
class VOXELTECH_API UVoxelScreenSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	/** Opens a screen, closing any open one. CloseKey (if valid) closes it again, as Esc does. */
	void Open(const TSharedRef<FVoxelScreen>& Screen, const FKey& CloseKey);
	void Close();
	bool IsOpen() const { return Current.IsValid(); }
	/** Whether the HUD hides: the player hid it (F1), or the open screen shows the hotbar itself. */
	bool IsHudCovered() const;
	/** Hides the HUD, or shows it again (F1), to look at the world or take a clean screenshot. Screens still open over it. */
	void ToggleHud() { bHudHidden = !bHudHidden; }
	bool IsHudHidden() const { return bHudHidden; }

	virtual void Deinitialize() override;

private:
	/** Takes the open screen's widgets off the viewport, cancelling a drag still in progress over them. */
	void RemoveHost(ULocalPlayer* Player);

	TSharedPtr<FVoxelScreen> Current;
	TSharedPtr<SWidget> Host;
	bool bHudHidden = false;
};
