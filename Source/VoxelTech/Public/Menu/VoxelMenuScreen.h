#pragma once

#include "CoreMinimal.h"
#include "UI/VoxelScreen.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ULocalPlayer;

enum class EVoxelMenu : uint8
{
	/** At launch, over the world as it loads: Continue enters the game where the player left, New game first asks the server for a fresh map. Esc stays on it. */
	Start,
	/** Esc while playing: Back to game (or Esc again) returns to it. The world goes on meanwhile. */
	Game,
};

/** The start menu and the game menu: a column of buttons at the left, the game going on behind it, then Settings and Quit game. */
class VOXELTECH_API FVoxelMenuScreen : public FVoxelScreen
{
public:
	FVoxelMenuScreen(ULocalPlayer& InPlayer, EVoxelMenu InKind);

	virtual FText GetTitle() const override;
	virtual EHorizontalAlignment GetPlacement() const override { return HAlign_Left; }
	virtual bool IsMenu() const override { return true; }
	virtual bool CoversHud() const override { return Kind == EVoxelMenu::Start; }
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual bool HandleKey(const FKey& Key) override;

private:
	/** New game: a second click sends /newworld terra (a random seed; operators only, the answer shows in the chat) and enters the game; before the game is connected it says so and stays. */
	TSharedRef<SWidget> BuildNewGameButton();

	TWeakObjectPtr<ULocalPlayer> Player;
	EVoxelMenu Kind;
};
