#pragma once

#include "CoreMinimal.h"
#include "Types/SlateEnums.h"

class APlayerController;
class SWidget;

/**
 * One screen of the game, such as the inventory or a machine's interface. A screen
 * declares its layout from the shared widgets (UI/Widgets) bound to server data;
 * UVoxelScreenSubsystem frames it in a titled panel, shows the pointer and closes it.
 */
class VOXELTECH_API FVoxelScreen : public TSharedFromThis<FVoxelScreen>
{
public:
	virtual ~FVoxelScreen() = default;

	virtual FText GetTitle() const = 0;

	/**
	 * Where the screen sits: centered, to the left when the player should stay visible beside it, or filling
	 * the window (the inventory), which then keeps its own margins.
	 */
	virtual EHorizontalAlignment GetPlacement() const { return HAlign_Center; }
	virtual EVerticalAlignment GetVerticalPlacement() const { return VAlign_Center; }

	/** Whether it sits in a titled panel. The chat does not: it floats over the game. */
	virtual bool IsFramed() const { return true; }

	/** Whether it takes the place of the HUD's hotbar while open, showing the hotbar itself (the inventory). */
	virtual bool CoversHud() const { return false; }

	/** The widget that takes the keyboard when the screen opens (a text box), or null for the screen itself. */
	virtual TSharedPtr<SWidget> GetFocusTarget() const { return nullptr; }

	/** Builds the screen's content, inside the frame. Called each time the screen opens. */
	virtual TSharedRef<SWidget> BuildContent() = 0;

	/** A key pressed while the screen has the keyboard (not while typing in a text box); true when it used the key. */
	virtual bool HandleKey(const FKey& Key) { return false; }

	virtual void OnOpened(APlayerController& Player) {}
	virtual void OnClosed(APlayerController& Player) {}
};
