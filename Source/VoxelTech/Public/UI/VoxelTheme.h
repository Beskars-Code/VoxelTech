#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"
#include "Fonts/SlateFontInfo.h"

/**
 * Every color, size and font of the game's screens (docs/design.md): plates of paper over a blur of the
 * world, shaded by dithering between neighboring tones only (UI/Dither/), with an edge of dots that follows
 * the light; flat wells for what is read at a glance; two pixel fonts. Sizes are in GUI pixels: one GUI pixel
 * is Scale screen pixels, so an 18-pixel slot is 54 on screen, and one dither cell is one GUI pixel.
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
	/** Thickness of a well's, a button's or a plate's edge. */
	static constexpr float EdgePixels = 1.f;
	/** Space inside a panel and between its rows. */
	static constexpr float GapPixels = 4.f;
	/** Space between side-by-side groups, such as what is worn and the backpack. */
	static constexpr float GroupGapPixels = 8.f;
	/** Space between a screen placed at the side and the window's edge. */
	static constexpr float SideMarginPixels = 27.f;
	/** Space between the HUD's corners (the minimap, the stat bars, the chat) and the window's edge: close, never touching. */
	static constexpr float HudCornerPixels = 6.f;
	/** How far text casts its hard shadow, so it reads over any background. */
	static constexpr float TextShadowPixels = 0.67f;
	/** How strongly a plate blurs the world behind it. */
	static constexpr float BlurStrength = 8.f;
	/** A plate over the blurred world lets this much of it through (popups, with nothing behind to blur, are solid). */
	static constexpr float PlateOpacity = 0.72f;
	/** A well (a slot, a field) over its plate. */
	static constexpr float WellOpacity = 0.85f;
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
	/** A stat bar's height (the stat icons are 11 pixels, with room above and below), and the space between two bars. */
	static constexpr float StatBarPixels = 19.f;
	static constexpr float StatRowGapPixels = 2.f;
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
	/** Width of the aiming ring at the screen's middle: four lines of three GUI pixels. */
	static constexpr float CrosshairPixels = 5.f;
	/** Thickness of the break progress bar under the aiming ring. */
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

	/**
	 * The paper tones, darkest first: outlines, wells, plates, a plate's lit top and raised controls, hovered
	 * controls, lifts on lit controls. Dither only ever shades between two neighbors.
	 */
	static FLinearColor Outline();
	static FLinearColor PaperDeep();
	static FLinearColor Paper();
	static FLinearColor PaperLight();
	static FLinearColor PaperLit();
	static FLinearColor PaperBright();
	/** Where light catches an edge: a plate's dots, a well's lit side, a button's top-left. */
	static FLinearColor Rim();
	static FLinearColor Text();
	/** Text that stands in for something missing, such as an empty slot's name, and secondary lines. */
	static FLinearColor FaintText();
	/** The one accent: names in the chat, the warmth of the slot in hand. */
	static FLinearColor Accent();
	static FLinearColor RefusalText();
	/** A button that throws something away, once armed ("Click again: new world"), and its label. */
	static FLinearColor DangerFill();
	static FLinearColor DangerText();
	/** The empty part of a stat bar. */
	static FLinearColor EmptyBar();
	/** Under the item of the slot under the pointer, and of the slot in hand. */
	static FLinearColor HoverFill();
	static FLinearColor SelectedFill();
	/** Under an ingredient the player does not carry enough of. */
	static FLinearColor MissingOverlay();
	/** A stack's count, over its icon. */
	static FLinearColor CountText();
	static FLinearColor TextShadow();
	static FLinearColor ChatText();
	/** A speaker's name before their chat line. */
	static FLinearColor ChatName();
	static FLinearColor ChatRefusalText();
	/** The aiming ring, the selected hotbar slot's frame and the break progress. */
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
	/** The minimap's well, which shows where no land is loaded. */
	static FLinearColor MinimapUnknown();
	/** The local player's arrow on the minimap, and its outline. */
	static FLinearColor MinimapArrow();
	static FLinearColor MinimapArrowOutline();

	/** Words (DotGothic16, drawn on its 16-pixel grid): chat, tooltips, menus, names. */
	static FSlateFontInfo WordsFont();
	/** Labels, keys and numbers (Silkscreen, capitals on an 8-pixel grid), Grid screen pixels per font pixel at 1080p. */
	static FSlateFontInfo LabelFont(int32 Grid);

	/** The text shadow's offset, in Slate units. */
	static FVector2D ShadowOffset() { return FVector2D(Px(TextShadowPixels)); }

	/**
	 * Text with a hard dark shadow, so it reads over any background; every screen takes it from here, never by hand.
	 * BodyText: words. LabelText: numbers, keys and short capitals (counts, tabs, the biome's name). TitleText: a
	 * screen's title. TinyText: what fits in a slot's corner (belt keys, an empty slot's name). Override the color
	 * for faint or refusal text.
	 */
	static const FTextBlockStyle& TitleText();
	static const FTextBlockStyle& BodyText();
	static const FTextBlockStyle& LabelText();
	static const FTextBlockStyle& TinyText();
	/** LabelText with a dark outline, for text over colors that change under it (the minimap's N). */
	static const FTextBlockStyle& OutlinedLabelText();

	/** A text box's text, with no background of its own: put it in an inset SVoxelBevel, the well a field sits in. */
	static const FEditableTextBoxStyle& InputStyle();

	/** A slider: a lifted bar and a light handle. */
	static const FSliderStyle& SliderStyle();
};
