#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ULocalPlayer;
class UVoxelBuildingComponent;

/**
 * What stays on screen while playing: the aiming cross, how far the block
 * being broken is, the latest chat lines (fading after a few seconds), the
 * hotbar with the slot in hand framed, the craft being made, and a message
 * while the player waits for the ground under them. Everything reads live game state.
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
	TSharedRef<SWidget> BuildCrosshair() const;
	/** "Loading the land here..." while the player waits for the ground under them, with a hint after a while. */
	TSharedRef<SWidget> BuildWaitingMessage() const;
	TSharedRef<SWidget> BuildHotbar() const;
	/** Shown, except while a screen that shows the same thing itself (the inventory) covers the HUD. */
	TAttribute<EVisibility> UnlessCovered() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ULocalPlayer> Player;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
};
