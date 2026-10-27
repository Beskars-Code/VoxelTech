#include "UI/VoxelTheme.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"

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
}

FLinearColor FVoxelTheme::PanelFill() { return Hex(TEXT("1A1F27"), 0.42f); }
FLinearColor FVoxelTheme::PanelLight() { return Hex(TEXT("FFFFFF"), 0.30f); }
FLinearColor FVoxelTheme::PanelShadow() { return Hex(TEXT("000000"), 0.35f); }
FLinearColor FVoxelTheme::SlotFill() { return Hex(TEXT("000000"), 0.28f); }
FLinearColor FVoxelTheme::SlotShadow() { return Hex(TEXT("000000"), 0.40f); }
FLinearColor FVoxelTheme::SlotLight() { return Hex(TEXT("FFFFFF"), 0.18f); }
FLinearColor FVoxelTheme::Text() { return Hex(TEXT("FFFFFF")); }
FLinearColor FVoxelTheme::FaintText() { return Hex(TEXT("FFFFFF"), 0.55f); }
FLinearColor FVoxelTheme::RefusalText() { return Hex(TEXT("FF7A7A")); }
FLinearColor FVoxelTheme::HoverOverlay() { return Hex(TEXT("FFFFFF"), 0.25f); }
FLinearColor FVoxelTheme::CountText() { return Hex(TEXT("FFFFFF")); }
FLinearColor FVoxelTheme::TextShadow() { return Hex(TEXT("000000"), 0.6f); }
FLinearColor FVoxelTheme::ChatText() { return Hex(TEXT("FFFFFF")); }
FLinearColor FVoxelTheme::ChatName() { return Hex(TEXT("FFE08A")); }
FLinearColor FVoxelTheme::MissingOverlay() { return Hex(TEXT("FF5A5A"), 0.28f); }
FLinearColor FVoxelTheme::InputFill() { return Hex(TEXT("000000"), 0.35f); }
FLinearColor FVoxelTheme::ChatRefusalText() { return Hex(TEXT("FF6E6E")); }
FLinearColor FVoxelTheme::Crosshair() { return Hex(TEXT("FFFFFF"), 0.85f); }
FLinearColor FVoxelTheme::SelectedFrame() { return Hex(TEXT("FFFFFF")); }
FLinearColor FVoxelTheme::ProgressBar() { return Hex(TEXT("FFFFFF"), 0.9f); }
FLinearColor FVoxelTheme::NoDropProgress() { return Hex(TEXT("FF7A7A"), 0.9f); }
FLinearColor FVoxelTheme::DurabilityNew() { return Hex(TEXT("4FE04F")); }
FLinearColor FVoxelTheme::DurabilityWorn() { return Hex(TEXT("FF4A3D")); }
FLinearColor FVoxelTheme::DurabilityTrack() { return Hex(TEXT("000000"), 0.85f); }
FLinearColor FVoxelTheme::Flame() { return Hex(TEXT("FF9A3C")); }
FLinearColor FVoxelTheme::LoadingBackdrop() { return Hex(TEXT("1E2228")); }
FLinearColor FVoxelTheme::ProgressFill() { return Hex(TEXT("3FA34D")); }
FLinearColor FVoxelTheme::TooltipFill() { return Hex(TEXT("1A1F27"), 0.92f); }
FLinearColor FVoxelTheme::StatIconWell() { return Hex(TEXT("1A1F27"), 0.85f); }
FLinearColor FVoxelTheme::KeyFill() { return Hex(TEXT("FFFFFF"), 0.18f); }
FLinearColor FVoxelTheme::MinimapUnknown() { return Hex(TEXT("0B0E13"), 0.8f); }
FLinearColor FVoxelTheme::MinimapArrow() { return Hex(TEXT("FFFFFF")); }
FLinearColor FVoxelTheme::MinimapArrowOutline() { return Hex(TEXT("000000"), 0.65f); }

FSlateFontInfo FVoxelTheme::Font(int32 Size)
{
	return FCoreStyle::GetDefaultFontStyle("Bold", Size);
}

namespace
{
	FTextBlockStyle GlassText(const FSlateFontInfo& Font)
	{
		return FTextBlockStyle()
			.SetFont(Font)
			.SetColorAndOpacity(FVoxelTheme::Text())
			.SetShadowColorAndOpacity(FVoxelTheme::TextShadow())
			.SetShadowOffset(FVoxelTheme::ShadowOffset());
	}
}

const FTextBlockStyle& FVoxelTheme::TitleText()
{
	static const FTextBlockStyle Style = GlassText(TitleFont());
	return Style;
}

const FTextBlockStyle& FVoxelTheme::BodyText()
{
	static const FTextBlockStyle Style = GlassText(BodyFont());
	return Style;
}

const FTextBlockStyle& FVoxelTheme::SmallText()
{
	static const FTextBlockStyle Style = GlassText(SmallFont());
	return Style;
}

const FTextBlockStyle& FVoxelTheme::OutlinedSmallText()
{
	static const FTextBlockStyle Style = []()
	{
		FSlateFontInfo Outlined = SmallFont();
		Outlined.OutlineSettings = FFontOutlineSettings(FMath::RoundToInt32(Px(TextOutlinePixels)), TextShadow().CopyWithNewOpacity(1.f));
		return GlassText(Outlined);
	}();
	return Style;
}

const FEditableTextBoxStyle& FVoxelTheme::InputStyle()
{
	static const FEditableTextBoxStyle Style = []()
	{
		const FSlateColorBrush Field(InputFill());
		return FEditableTextBoxStyle(FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"))
			.SetBackgroundImageNormal(Field)
			.SetBackgroundImageHovered(Field)
			.SetBackgroundImageFocused(Field)
			.SetBackgroundImageReadOnly(Field)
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
		const FSlateColorBrush Bar(SlotLight());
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
