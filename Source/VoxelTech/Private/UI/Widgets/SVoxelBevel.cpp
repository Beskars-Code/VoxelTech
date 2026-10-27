#include "UI/Widgets/SVoxelBevel.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/Dither/VoxelDitherBrushes.h"
#include "UI/Dither/VoxelDitherCanvas.h"
#include "UI/VoxelTheme.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"

namespace
{
	/** The pane itself: a dithered plate, a flat well or a key cap, painted over whatever is behind it. */
	class SVoxelGlass : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoxelGlass) {}
			SLATE_ATTRIBUTE(EVoxelBevel, Style)
			SLATE_ATTRIBUTE(float, Opacity)
			SLATE_ARGUMENT(bool, Blur)
			SLATE_ARGUMENT(TOptional<FLinearColor>, Fill)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Style = InArgs._Style;
			Opacity = InArgs._Opacity;
			bBlur = InArgs._Blur;
			Fill = InArgs._Fill;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D::ZeroVector;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint().CopyWithNewOpacity(InWidgetStyle.GetColorAndOpacityTint().A * Opacity.Get());
			const EVoxelBevel Bevel = Style.Get();
			if (Bevel == EVoxelBevel::Raised)
			{
				const FSlateBrush& Plate = FVoxelDitherBrushes::Get().Plate(FVoxelDitherBrushes::GuiSize(AllottedGeometry), !bBlur);
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &Plate, ESlateDrawEffect::None, Tint);
				return LayerId;
			}
			const FSlateBrush* White = FCoreStyle::Get().GetBrush("GenericWhiteBox");
			const FVector2f Size = AllottedGeometry.GetLocalSize();
			const float Edge = FVoxelTheme::Px(FVoxelTheme::EdgePixels);
			auto Box = [&](const FVector2f& At, const FVector2f& Extent, const FLinearColor& Color)
			{
				if (Extent.X > 0.f && Extent.Y > 0.f)
				{
					FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(Extent, FSlateLayoutTransform(At)), White,
						ESlateDrawEffect::None, Color * Tint);
				}
			};
			// Each strip owns its corners, so no pixel is painted twice and a faded pane shows no darker seams.
			const FVector2f Inside(Size.X - 2.f * Edge, Size.Y - 2.f * Edge);
			if (Bevel == EVoxelBevel::Key)
			{
				const FLinearColor Frame = FVoxelTheme::Outline();
				Box(FVector2f::ZeroVector, FVector2f(Size.X, Edge), Frame);
				Box(FVector2f(0.f, Edge), FVector2f(Edge, Inside.Y), Frame);
				Box(FVector2f(0.f, Size.Y - Edge), FVector2f(Size.X, Edge), Frame);
				Box(FVector2f(Size.X - Edge, Edge), FVector2f(Edge, Inside.Y), Frame);
				Box(FVector2f(Edge, Edge), FVector2f(Inside.X, Edge), FVoxelTheme::PaperBright());
				Box(FVector2f(Edge, 2.f * Edge), FVector2f(Inside.X, Inside.Y - Edge), FVoxelTheme::PaperLit());
				return LayerId;
			}
			FLinearColor Well = Fill.Get(FVoxelTheme::PaperDeep());
			Well.A = FVoxelTheme::WellOpacity;
			FLinearColor TopLeft = FVoxelDitherCanvas::Mix(Well, FVoxelTheme::Outline(), 0.55f);
			FLinearColor BottomRight = FVoxelDitherCanvas::Mix(Well, FVoxelTheme::Rim(), 0.55f);
			TopLeft.A = FVoxelTheme::WellOpacity;
			BottomRight.A = FVoxelTheme::WellOpacity;
			Box(FVector2f::ZeroVector, FVector2f(Size.X, Edge), TopLeft);
			Box(FVector2f(0.f, Edge), FVector2f(Edge, Size.Y - Edge), TopLeft);
			Box(FVector2f(Edge, Size.Y - Edge), FVector2f(Size.X - Edge, Edge), BottomRight);
			Box(FVector2f(Size.X - Edge, Edge), FVector2f(Edge, Size.Y - 2.f * Edge), BottomRight);
			Box(FVector2f(Edge, Edge), Inside, Well);
			return LayerId;
		}

	private:
		TAttribute<EVoxelBevel> Style;
		TAttribute<float> Opacity;
		bool bBlur = false;
		TOptional<FLinearColor> Fill;
	};
}

void SVoxelBevel::Construct(const FArguments& InArgs)
{
	// Blur first, the pane on top, content last.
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
		+ SOverlay::Slot()[SNew(SVoxelGlass).Style(InArgs._Style).Opacity(Opacity).Blur(InArgs._Blur).Fill(InArgs._Fill)]
		+ SOverlay::Slot().Padding(InArgs._Padding.Get(FMargin(FVoxelTheme::Px(FVoxelTheme::EdgePixels))))[InArgs._Content.Widget]
	];
}
