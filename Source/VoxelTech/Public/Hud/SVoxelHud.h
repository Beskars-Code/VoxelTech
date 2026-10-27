#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ULocalPlayer;
class UVoxelBuildingComponent;

/**
 * What stays on screen while playing: the aiming ring at the middle with how far the block being broken is under
 * it; the look-at panel at the top middle (what the crosshair is on); the minimap's place at the top right, with the
 * world's time, weather, temperature, humidity and wind under it; the player's stat bars at the bottom right; the
 * latest chat lines at the bottom left (fading after a few seconds); the hotbar with the slot in hand framed and the
 * craft being made at the bottom middle; and a message while the player waits for the ground under them.
 * Everything reads live game state.
 */
class VOXELTECH_API SVoxelHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelHud) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<ULocalPlayer>, Player)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelBuildingComponent>, Building)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	/** The aiming ring, exactly at the screen's middle. */
	TSharedRef<SWidget> BuildCrosshair() const;
	/** How far the block being broken is, as a bar growing under the aiming ring, red when it will drop nothing. */
	TSharedRef<SWidget> BuildBreakProgress() const;
	/** "Loading the land here..." while the player waits for the ground under them, with a hint after a while. */
	TSharedRef<SWidget> BuildWaitingMessage() const;
	TSharedRef<SWidget> BuildHotbar() const;
	/** The minimap at the top right, and the world strip under it with no glass (the values' shadows keep them readable). */
	TSharedRef<SWidget> BuildWorldCorner() const;
	/** Shown, except while a screen that shows the same thing itself (the inventory) covers the HUD, or the player hides it (F1). */
	TAttribute<EVisibility> UnlessCovered() const;
	/** Shown, except while the player hides the HUD (F1). */
	TAttribute<EVisibility> UnlessHidden() const;
	/** Shown, except while a screen has the pointer: aiming means nothing then. */
	TAttribute<EVisibility> WhileAiming() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ULocalPlayer> Player;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
};
