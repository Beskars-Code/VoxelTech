#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

enum class EVoxelBevel : uint8
{
	/** A plate of paper with a dithered shading and an edge of dots that follows the light: a panel or window that stands out. */
	Raised,
	/** A flat well with no dots: dark along its top and left, light along its bottom and right. A slot, a field, a bar's track. */
	Inset,
	/** A key cap: a light face with one brighter row under the top edge and a dark frame, behind a key's name. */
	Key,
};

/**
 * A pane of paper around its content, in the theme's colors (docs/design.md). Raised is a plate; with Blur, the
 * world behind it is blurred first and shows through the plate (panels, the chat and the HUD), without it the
 * plate is solid (popups, such as tooltips, have nothing behind them to blur). Inset is a well sunk into
 * its plate and Key a key cap. Opacity fades the pane, blur included, such as chat lines fading out.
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
		/** The well's color (Inset only): PaperDeep by default. A plate and a key cap have their own colors. */
		SLATE_ARGUMENT(TOptional<FLinearColor>, Fill)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
