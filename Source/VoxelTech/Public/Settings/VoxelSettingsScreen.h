#pragma once

#include "CoreMinimal.h"
#include "UI/VoxelScreen.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ULocalPlayer;

/**
 * The settings, opened from the start menu or the game menu, in two tabs: Graphics (the window, resolution, frame
 * limit, quality, far terrain, effects) and Game (view, mouse, volume, the look-at panel). A change applies at once
 * and closing the screen saves (UVoxelUserSettings); Back or Esc returns to the menu it came from.
 */
class VOXELTECH_API FVoxelSettingsScreen : public FVoxelScreen
{
public:
	FVoxelSettingsScreen(ULocalPlayer& InPlayer, const TSharedRef<FVoxelScreen>& InParent);

	virtual FText GetTitle() const override;
	virtual EHorizontalAlignment GetPlacement() const override { return HAlign_Left; }
	virtual bool IsMenu() const override { return true; }
	virtual bool CoversHud() const override { return Parent->CoversHud(); }
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual bool HandleKey(const FKey& Key) override;
	virtual void OnClosed(APlayerController& Controller) override;

private:
	void Back() const;

	TWeakObjectPtr<ULocalPlayer> Player;
	TSharedRef<FVoxelScreen> Parent;
};
