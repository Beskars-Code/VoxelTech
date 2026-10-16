#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

enum class EVoxelBevel : uint8
{
	/** Light top-left edge, dark bottom-right: a panel or button that stands out. */
	Raised,
	/** Dark top-left edge, light bottom-right: a slot sunk into its panel. */
	Inset,
	/** No edges: glass behind text, such as the chat. */
	Flat,
};

/**
 * A pane of tinted glass with a one-GUI-pixel bevel around its content, in the
 * theme's colors. With Blur, the world behind it is blurred first (panels, the
 * chat and the HUD); without, it is tinted only (slots inside an already
 * blurred panel). Opacity fades the glass, blur included, such as chat lines
 * fading out.
 */
class VOXELTECH_API SVoxelBevel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelBevel) : _Style(EVoxelBevel::Raised), _Blur(false), _Opacity(1.f) {}
		SLATE_ATTRIBUTE(EVoxelBevel, Style)
		SLATE_ARGUMENT(bool, Blur)
		SLATE_ATTRIBUTE(float, Opacity)
		/** Space around the content; the bevel's edge by default. */
		SLATE_ARGUMENT(TOptional<FMargin>, Padding)
		/** The glass's tint; the style's (panel or slot) by default. */
		SLATE_ARGUMENT(TOptional<FLinearColor>, Fill)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
