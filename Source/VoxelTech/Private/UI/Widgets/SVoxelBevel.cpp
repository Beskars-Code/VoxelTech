#include "UI/Widgets/SVoxelBevel.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"

namespace
{
	/** The glass itself: a tinted fill with light and dark edges, painted over whatever is behind it. */
	class SVoxelGlass : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoxelGlass) {}
			SLATE_ATTRIBUTE(EVoxelBevel, Style)
			SLATE_ATTRIBUTE(float, Opacity)
			SLATE_ARGUMENT(TOptional<FLinearColor>, Fill)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Style = InArgs._Style;
			Opacity = InArgs._Opacity;
			Fill = InArgs._Fill;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D::ZeroVector;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const EVoxelBevel Bevel = Style.Get();
			const bool bInset = Bevel == EVoxelBevel::Inset;
			const FSlateBrush* White = FCoreStyle::Get().GetBrush("GenericWhiteBox");
			const FVector2f Size = AllottedGeometry.GetLocalSize();
			const float Edge = FVoxelTheme::Px(FVoxelTheme::EdgePixels);
			const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint().CopyWithNewOpacity(InWidgetStyle.GetColorAndOpacityTint().A * Opacity.Get());
			auto Box = [&](const FVector2f& At, const FVector2f& Extent, const FLinearColor& Color)
			{
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(Extent, FSlateLayoutTransform(At)), White,
					ESlateDrawEffect::None, Color * Tint);
			};
			Box(FVector2f::ZeroVector, Size, Fill.Get(bInset ? FVoxelTheme::SlotFill() : FVoxelTheme::PanelFill()));
			if (Bevel == EVoxelBevel::Flat)
			{
				return LayerId;
			}
			const FLinearColor TopLeft = bInset ? FVoxelTheme::SlotShadow() : FVoxelTheme::PanelLight();
			const FLinearColor BottomRight = bInset ? FVoxelTheme::SlotLight() : FVoxelTheme::PanelShadow();
			// The top and bottom strips own the corners, so no pixel is painted twice through the glass.
			Box(FVector2f::ZeroVector, FVector2f(Size.X, Edge), TopLeft);
			Box(FVector2f(0.f, Edge), FVector2f(Edge, Size.Y - 2.f * Edge), TopLeft);
			Box(FVector2f(0.f, Size.Y - Edge), FVector2f(Size.X, Edge), BottomRight);
			Box(FVector2f(Size.X - Edge, Edge), FVector2f(Edge, Size.Y - 2.f * Edge), BottomRight);
			return LayerId;
		}

	private:
		TAttribute<EVoxelBevel> Style;
		TAttribute<float> Opacity;
		TOptional<FLinearColor> Fill;
	};
}

void SVoxelBevel::Construct(const FArguments& InArgs)
{
	// Blur first, glass on top, content last.
	const TAttribute<float> Opacity = InArgs._Opacity;
	const TSharedRef<SWidget> Behind = InArgs._Blur
		? StaticCastSharedRef<SWidget>(SNew(SBackgroundBlur)
			.BlurStrength_Lambda([Opacity]() { return FVoxelTheme::BlurStrength * Opacity.Get(); })
			.Padding(0.f))
		: SNullWidget::NullWidget;
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[Behind]
		+ SOverlay::Slot()[SNew(SVoxelGlass).Style(InArgs._Style).Opacity(Opacity).Fill(InArgs._Fill)]
		+ SOverlay::Slot().Padding(InArgs._Padding.Get(FMargin(FVoxelTheme::Px(FVoxelTheme::EdgePixels))))[InArgs._Content.Widget]
	];
}
