#include "UI/VoxelTheme.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

namespace
{
	/** Colors are written as sRGB hex, like docs/design.md; Slate draws in linear color. */
	FLinearColor Hex(const TCHAR* Code, float Alpha = 1.f)
	{
		FLinearColor Color(FColor::FromHex(Code));
		Color.A = Alpha;
		return Color;
	}

	/**
	 * A pixel font from the project's Fonts/ folder (staged with the game by VoxelTech.Build.cs). Monochrome
	 * hinting draws it without smoothing, so at its grid sizes every font pixel lands on whole screen pixels.
	 */
	TSharedPtr<const FCompositeFont> PixelFont(const TCHAR* File)
	{
		return MakeShared<FStandaloneCompositeFont>(NAME_None, FPaths::ProjectDir() / TEXT("Fonts") / File, EFontHinting::Monochrome, EFontLoadingPolicy::LazyLoad);
	}

	/** Slate sizes fonts in points at 96 DPI: a font whose em is EmPixels screen pixels. */
	constexpr float PointsForEm(float EmPixels) { return EmPixels * 72.f / 96.f; }

	FTextBlockStyle ShadowedText(const FSlateFontInfo& Font)
	{
		return FTextBlockStyle()
			.SetFont(Font)
			.SetColorAndOpacity(FVoxelTheme::Text())
			.SetShadowColorAndOpacity(FVoxelTheme::TextShadow())
			.SetShadowOffset(FVoxelTheme::ShadowOffset());
	}
}

FLinearColor FVoxelTheme::Outline() { return Hex(TEXT("05070A")); }
FLinearColor FVoxelTheme::PaperDeep() { return Hex(TEXT("0B0F15")); }
FLinearColor FVoxelTheme::Paper() { return Hex(TEXT("121821")); }
FLinearColor FVoxelTheme::PaperLight() { return Hex(TEXT("1A222D")); }
FLinearColor FVoxelTheme::PaperLit() { return Hex(TEXT("26303D")); }
FLinearColor FVoxelTheme::PaperBright() { return Hex(TEXT("36424F")); }
FLinearColor FVoxelTheme::Rim() { return Hex(TEXT("62748A")); }
FLinearColor FVoxelTheme::Text() { return Hex(TEXT("ECE5D3")); }
FLinearColor FVoxelTheme::FaintText() { return Hex(TEXT("A39E90")); }
FLinearColor FVoxelTheme::Accent() { return Hex(TEXT("FFC65C")); }
FLinearColor FVoxelTheme::RefusalText() { return Hex(TEXT("FF6B5E")); }
FLinearColor FVoxelTheme::DangerFill() { return Hex(TEXT("4A1A1C")); }
FLinearColor FVoxelTheme::DangerText() { return Hex(TEXT("FFB2A8")); }
FLinearColor FVoxelTheme::EmptyBar() { return Hex(TEXT("4B5058")); }
FLinearColor FVoxelTheme::HoverFill() { return PaperLight(); }
FLinearColor FVoxelTheme::SelectedFill() { return Hex(TEXT("FFC65C"), 0.14f); }
FLinearColor FVoxelTheme::MissingOverlay() { return Hex(TEXT("FF6B5E"), 0.22f); }
FLinearColor FVoxelTheme::CountText() { return Text(); }
FLinearColor FVoxelTheme::TextShadow() { return Hex(TEXT("05070A"), 0.85f); }
FLinearColor FVoxelTheme::ChatText() { return Text(); }
FLinearColor FVoxelTheme::ChatName() { return Accent(); }
FLinearColor FVoxelTheme::ChatRefusalText() { return RefusalText(); }
FLinearColor FVoxelTheme::Crosshair() { return Text(); }
FLinearColor FVoxelTheme::SelectedFrame() { return Text(); }
FLinearColor FVoxelTheme::ProgressBar() { return Text(); }
FLinearColor FVoxelTheme::NoDropProgress() { return RefusalText(); }
FLinearColor FVoxelTheme::DurabilityNew() { return Hex(TEXT("4FE04F")); }
FLinearColor FVoxelTheme::DurabilityWorn() { return Hex(TEXT("FF4A3D")); }
FLinearColor FVoxelTheme::DurabilityTrack() { return Hex(TEXT("05070A"), 0.85f); }
FLinearColor FVoxelTheme::Flame() { return Hex(TEXT("FF9A3C")); }
FLinearColor FVoxelTheme::LoadingBackdrop() { return PaperDeep(); }
FLinearColor FVoxelTheme::ProgressFill() { return Text(); }
FLinearColor FVoxelTheme::MinimapUnknown() { return Hex(TEXT("0B0F15"), 0.8f); }
FLinearColor FVoxelTheme::MinimapArrow() { return Text(); }
FLinearColor FVoxelTheme::MinimapArrowOutline() { return Hex(TEXT("05070A"), 0.65f); }

FSlateFontInfo FVoxelTheme::WordsFont()
{
	static const TSharedPtr<const FCompositeFont> Font = PixelFont(TEXT("DotGothic16-Regular.ttf"));
	return FSlateFontInfo(Font, PointsForEm(16.f));
}

FSlateFontInfo FVoxelTheme::LabelFont(int32 Grid)
{
	static const TSharedPtr<const FCompositeFont> Font = PixelFont(TEXT("Silkscreen-Regular.ttf"));
	return FSlateFontInfo(Font, PointsForEm(8.f * Grid));
}

const FTextBlockStyle& FVoxelTheme::TitleText()
{
	static const FTextBlockStyle Style = ShadowedText(LabelFont(3));
	return Style;
}

const FTextBlockStyle& FVoxelTheme::BodyText()
{
	static const FTextBlockStyle Style = ShadowedText(WordsFont());
	return Style;
}

const FTextBlockStyle& FVoxelTheme::LabelText()
{
	static const FTextBlockStyle Style = ShadowedText(LabelFont(2));
	return Style;
}

const FTextBlockStyle& FVoxelTheme::TinyText()
{
	static const FTextBlockStyle Style = ShadowedText(LabelFont(1)).SetShadowOffset(FVector2D::ZeroVector);
	return Style;
}

const FTextBlockStyle& FVoxelTheme::OutlinedLabelText()
{
	static const FTextBlockStyle Style = []()
	{
		FSlateFontInfo Outlined = LabelFont(2);
		Outlined.OutlineSettings = FFontOutlineSettings(1, Outline());
		return ShadowedText(Outlined);
	}();
	return Style;
}

const FEditableTextBoxStyle& FVoxelTheme::InputStyle()
{
	static const FEditableTextBoxStyle Style = []()
	{
		const FSlateNoResource None;
		return FEditableTextBoxStyle(FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"))
			.SetBackgroundImageNormal(None)
			.SetBackgroundImageHovered(None)
			.SetBackgroundImageFocused(None)
			.SetBackgroundImageReadOnly(None)
			.SetForegroundColor(FSlateColor(Text()))
			.SetFocusedForegroundColor(FSlateColor(Text()))
			.SetTextStyle(BodyText())
			.SetPadding(FMargin(Px(TextPaddingPixels) * 2.f, Px(TextPaddingPixels)));
	}();
	return Style;
}

const FSliderStyle& FVoxelTheme::SliderStyle()
{
	static const FSliderStyle Style = []()
	{
		const FSlateColorBrush Bar(PaperBright());
		const FSlateRoundedBoxBrush Handle(Text(), 0.f, FLinearColor::Transparent, 0.f, FVector2f(Px(SliderHandleWidthPixels), Px(SliderHandleHeightPixels)));
		return FSliderStyle(FSliderStyle::GetDefault())
			.SetNormalBarImage(Bar)
			.SetHoveredBarImage(Bar)
			.SetDisabledBarImage(Bar)
			.SetNormalThumbImage(Handle)
			.SetHoveredThumbImage(Handle)
			.SetDisabledThumbImage(Handle)
			.SetBarThickness(Px(SliderBarPixels));
	}();
	return Style;
}
