#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"
#include "Fonts/SlateFontInfo.h"

/**
 * Every color, size and font of the game's screens: tinted glass over a blur of
 * the world, with ModularUI 2 style bevels (docs/design.md). Sizes are in GUI pixels:
 * one GUI pixel is Scale screen pixels, so an 18-pixel slot is 54 on screen.
 */
struct VOXELTECH_API FVoxelTheme
{
	static constexpr float Scale = 3.f;

	/** GUI pixels to Slate units. */
	static constexpr float Px(float GuiPixels) { return GuiPixels * Scale; }

	static constexpr float SlotPixels = 18.f;
	static constexpr float IconPixels = 16.f;
	/** Thickness of a raised or inset edge. */
	static constexpr float EdgePixels = 1.f;
	/** Space inside a panel and between its rows. */
	static constexpr float GapPixels = 4.f;
	/** Space between side-by-side groups, such as what is worn and the backpack. */
	static constexpr float GroupGapPixels = 8.f;
	/** Space between a screen placed at the side and the window's edge. */
	static constexpr float SideMarginPixels = 27.f;
	/** How far text casts its shadow, so it reads over any background. */
	static constexpr float TextShadowPixels = 0.5f;
	/** How strongly glass blurs the world behind it. */
	static constexpr float BlurStrength = 8.f;
	/** The chat's rectangle in the bottom-left corner. */
	static constexpr float ChatBoxWidthPixels = 200.f;
	static constexpr float ChatBoxHeightPixels = 120.f;
	/** Lines the open chat keeps to scroll back through. */
	static constexpr int32 ChatHistoryLines = 100;
	/** A player's head beside their chat line. */
	static constexpr float HeadPixels = 8.f;
	/**
	 * The player's picture in the inventory: its height, and the width of its middle part that shows (the
	 * picture is square, with the player standing in the middle, turned any way within that width).
	 */
	static constexpr float PreviewPixels = 190.f;
	static constexpr float PreviewWidthPixels = 114.f;
	/** Rows of slots the inventory's Equipment panel keeps room for, so it does not grow as wearables are added. */
	static constexpr int32 EquipmentRows = 4;
	/** The item list's entries per row; its rows fill the panel's height. */
	static constexpr int32 ItemListColumns = 9;
	/** Slots per row of the backpack and the belt. */
	static constexpr int32 CarryColumns = 9;
	/** The crafting grid's output and a recipe's result: a bigger slot with a bigger icon. */
	static constexpr float OutputSlotPixels = 24.f;
	static constexpr float OutputIconPixels = 20.f;
	/** The craft queue's strip above the hotbar. */
	static constexpr float CraftQueueWidthPixels = 160.f;
	/** The inventory's Queue panel beside the middle column, narrow enough to fit before the item browser at 1080p. */
	static constexpr float QueuePanelWidthPixels = 56.f;
	/** Thickness of a progress bar, such as a craft's. */
	static constexpr float ProgressBarPixels = 1.34f;
	/** Seconds a new chat line stays on screen during play, the last of them fading. */
	static constexpr float ChatLineSeconds = 10.f;
	/** Seconds of waiting for the ground before the waiting message asks whether the world generator runs. */
	static constexpr float WaitingHintSeconds = 10.f;
	/** Chat lines shown during play. */
	static constexpr int32 ChatFeedLines = 8;
	/** Size of the aiming cross and thickness of the selected hotbar frame. */
	static constexpr float CrosshairPixels = 5.f;
	/** Thickness of the aiming cross's lines; the break progress bar is twice as thick. */
	static constexpr float CrosshairLinePixels = 0.67f;
	/** Width of the break progress bar when the block is about to break. */
	static constexpr float ProgressWidthPixels = 20.f;
	/** Space around a chat line's text and a tab's label. */
	static constexpr float TextPaddingPixels = 1.f;
	static constexpr float SelectedFramePixels = 1.f;
	/** How visible a slot's item stays while it is being dragged away. */
	static constexpr float DraggedOpacity = 0.35f;

	static FLinearColor PanelFill();
	static FLinearColor PanelLight();
	static FLinearColor PanelShadow();
	static FLinearColor SlotFill();
	static FLinearColor SlotShadow();
	static FLinearColor SlotLight();
	static FLinearColor Text();
	/** Text that stands in for something missing, such as an empty slot's name. */
	static FLinearColor FaintText();
	static FLinearColor RefusalText();
	static FLinearColor HoverOverlay();
	/** A stack's count, over its icon. */
	static FLinearColor CountText();
	static FLinearColor TextShadow();
	static FLinearColor ChatText();
	/** A speaker's name before their chat line. */
	static FLinearColor ChatName();
	/** Over an ingredient the player does not carry enough of. */
	static FLinearColor MissingOverlay();
	/** Behind the text typed into a box. */
	static FLinearColor InputFill();
	static FLinearColor ChatRefusalText();
	/** The aiming cross, the selected hotbar slot's frame and the break progress. */
	static FLinearColor Crosshair();
	static FLinearColor SelectedFrame();
	static FLinearColor ProgressBar();
	/** Behind the loading screen, while the world is still empty. */
	static FLinearColor LoadingBackdrop();
	static FLinearColor ProgressFill();
	/** Behind a tooltip: it draws in its own window, with no world behind to blur, so it is less see-through than a panel. */
	static FLinearColor TooltipFill();
	/** Behind a key's name in a hint, such as R in "R Recipes". */
	static FLinearColor KeyFill();

	static FSlateFontInfo Font(int32 Size);
	static FSlateFontInfo TitleFont() { return Font(16); }
	static FSlateFontInfo BodyFont() { return Font(12); }
	static FSlateFontInfo SmallFont() { return Font(9); }

	/** The text shadow's offset, in Slate units. */
	static FVector2D ShadowOffset() { return FVector2D(Px(TextShadowPixels)); }

	/** Text on glass: white with a soft shadow, so it reads over any background. Override the color for faint or refusal text. */
	static const FTextBlockStyle& TitleText();
	static const FTextBlockStyle& BodyText();
	static const FTextBlockStyle& SmallText();

	/** A text box on glass: a dark field sunk into the panel, white text. */
	static const FEditableTextBoxStyle& InputStyle();
};
