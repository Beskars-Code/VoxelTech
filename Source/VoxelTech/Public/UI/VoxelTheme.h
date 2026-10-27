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
	/** Animated item icons (a torch's flame) loop through this many frames, this many a second. */
	static constexpr int32 IconFrames = 12;
	static constexpr float IconFramesPerSecond = 10.f;
	/** Thickness of a raised or inset edge. */
	static constexpr float EdgePixels = 1.f;
	/** Space inside a panel and between its rows. */
	static constexpr float GapPixels = 4.f;
	/** Space between side-by-side groups, such as what is worn and the backpack. */
	static constexpr float GroupGapPixels = 8.f;
	/** Space between a screen placed at the side and the window's edge. */
	static constexpr float SideMarginPixels = 27.f;
	/** Space between the HUD's right corners (the minimap, the stat bars) and the window's edge: close, never touching. */
	static constexpr float HudCornerPixels = 6.f;
	/** How far text casts its shadow, so it reads over any background. */
	static constexpr float TextShadowPixels = 0.5f;
	/** How thick the outline of outlined text is. */
	static constexpr float TextOutlinePixels = 0.67f;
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
	static constexpr float PreviewPixels = 150.f;
	static constexpr float PreviewWidthPixels = 90.f;
	/** Rows of slots the inventory's equipment panel keeps room for, so it does not grow as wearables are added. */
	static constexpr int32 EquipmentRows = 2;
	/** A stat bar's height, with room for its icon inside (the stat icons are 11 pixels), and the space between two bars. */
	static constexpr float StatBarPixels = 15.f;
	static constexpr float StatRowGapPixels = 2.f;
	/** Space around a stat's icon inside its dark cell at the bar's left end. */
	static constexpr float StatIconInsetPixels = 1.f;
	/** The item list's entries per row; its rows fill the panel's height. */
	static constexpr int32 ItemListColumns = 9;
	/** Slots per row of the backpack and the belt. */
	static constexpr int32 CarryColumns = 9;
	/** The crafting grid's output and a recipe's result: a bigger slot with a bigger icon. */
	static constexpr float OutputSlotPixels = 24.f;
	static constexpr float OutputIconPixels = 20.f;
	/** The craft queue's strip above the hotbar. */
	static constexpr float CraftQueueWidthPixels = 160.f;
	/** Thickness of a progress bar, such as a craft's. */
	static constexpr float ProgressBarPixels = 1.34f;
	/** Seconds a new chat line stays on screen during play, the last of them fading. */
	static constexpr float ChatLineSeconds = 10.f;
	/** Seconds of waiting for the ground before the waiting message asks whether the world generator runs. */
	static constexpr float WaitingHintSeconds = 10.f;
	/** Chat lines shown during play. */
	static constexpr int32 ChatFeedLines = 8;
	/** Width of the aiming ring at the screen's middle. */
	static constexpr float CrosshairPixels = 5.f;
	/** Thickness of the aiming ring; the break progress bar under it is twice as thick. */
	static constexpr float CrosshairLinePixels = 0.67f;
	/** Width of the HUD's stat bars in the bottom-right corner. */
	static constexpr float HudStatsWidthPixels = 90.f;
	/** Seconds after which the look-at panel's debug lines are read again while the crosshair stays on one block (a torch placed beside it changes its light). */
	static constexpr float LookRefreshSeconds = 0.25f;
	/** Width of the break progress bar when the block is about to break. */
	static constexpr float ProgressWidthPixels = 20.f;
	/**
	 * A worn tool's durability bar, like Minecraft's, over the bottom of its icon: this wide, a dark track this tall
	 * with the colored line on its top row, this far above the slot's bottom edge.
	 */
	static constexpr float DurabilityWidthPixels = 13.f;
	static constexpr float DurabilityTrackPixels = 2.f;
	static constexpr float DurabilityLinePixels = 1.f;
	static constexpr float DurabilityInsetPixels = 1.f;
	/** A machine's flame between its input and fuel slots, emptying downward as the fuel burns. */
	static constexpr float FlameWidthPixels = 4.f;
	static constexpr float FlameHeightPixels = 14.f;
	/** Space around a chat line's text and a tab's label. */
	static constexpr float TextPaddingPixels = 1.f;
	static constexpr float SelectedFramePixels = 1.f;
	/** How visible a slot's item stays while it is being dragged away. */
	static constexpr float DraggedOpacity = 0.35f;
	/** The minimap's side: one screen pixel per block at 1080p, as it shows 300 by 300 blocks. */
	static constexpr float MinimapPixels = 100.f;
	/** Slate units per icon pixel in the world strip (time, weather...): smaller than Scale, so the strip stays light. */
	static constexpr float WorldIconScale = 2.f;
	/** The local player's arrow on the minimap, tip to tail. */
	static constexpr float MinimapArrowPixels = 7.f;
	/**
	 * Relief on the minimap, lit from the north-west: a column draws this much brighter per block it stands above its
	 * west and its north neighbor (darker per block below), counting at most MinimapReliefBlocks blocks each.
	 */
	static constexpr float MinimapRelief = 0.06f;
	static constexpr int32 MinimapReliefBlocks = 3;
	/** Water on the minimap darkens with depth, down to MinimapDeepWater of its color at MinimapWaterDepthBlocks deep. */
	static constexpr float MinimapDeepWater = 0.5f;
	static constexpr int32 MinimapWaterDepthBlocks = 10;
	/** A button of the start menu and the game menu. */
	static constexpr float MenuButtonPixels = 90.f;
	/** A settings row: the setting's name, then its control (a choice or a slider). */
	static constexpr float SettingNamePixels = 80.f;
	static constexpr float SettingControlPixels = 110.f;
	/** A slider's bar, its handle, and the room for its value beside it ("100%"). */
	static constexpr float SliderBarPixels = 1.f;
	static constexpr float SliderHandleWidthPixels = 2.f;
	static constexpr float SliderHandleHeightPixels = 6.f;
	static constexpr float SliderValuePixels = 22.f;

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
	/** The break progress while the item in hand will not make the block drop anything (it needs a better tool). */
	static FLinearColor NoDropProgress();
	/** A tool's durability bar: green while new, turning red as it wears, over a dark track. */
	static FLinearColor DurabilityNew();
	static FLinearColor DurabilityWorn();
	static FLinearColor DurabilityTrack();
	/** A machine's burning fuel. */
	static FLinearColor Flame();
	/** Behind the loading screen, while the world is still empty. */
	static FLinearColor LoadingBackdrop();
	static FLinearColor ProgressFill();
	/** Behind a tooltip: it draws in its own window, with no world behind to blur, so it is less see-through than a panel. */
	static FLinearColor TooltipFill();
	/** The cell at a stat bar's left end behind its icon, so an icon in the bar's own color still reads. */
	static FLinearColor StatIconWell();
	/** Behind a key's name in a hint, such as R in "R Recipes". */
	static FLinearColor KeyFill();
	/** The minimap's glass, which shows where no land is loaded. */
	static FLinearColor MinimapUnknown();
	/** The local player's arrow on the minimap, and its outline. */
	static FLinearColor MinimapArrow();
	static FLinearColor MinimapArrowOutline();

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
	/** Small text with a dark outline, for text over colors that change under it (the minimap's N). */
	static const FTextBlockStyle& OutlinedSmallText();

	/** A text box on glass: a dark field sunk into the panel, white text. */
	static const FEditableTextBoxStyle& InputStyle();

	/** A slider on glass: a faint bar and a white handle. */
	static const FSliderStyle& SliderStyle();
};
