#include "UI/Widgets/Controls/SVoxelTab.h"

#include "Rendering/DrawElements.h"
#include "UI/Dither/VoxelDitherBrushes.h"
#include "UI/VoxelTheme.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** The button's face, stretched over the label's space. */
	class SVoxelButtonFace : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoxelButtonFace) {}
			SLATE_ATTRIBUTE(EVoxelButtonLook, Look)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Look = InArgs._Look;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D::ZeroVector;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			// A button inside something disabled looks disabled too.
			const EVoxelButtonLook Shown = ShouldBeEnabled(bParentEnabled) ? Look.Get() : EVoxelButtonLook::Disabled;
			const FSlateBrush& Face = FVoxelDitherBrushes::Get().Button(FVoxelDitherBrushes::GuiSize(AllottedGeometry), Shown);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &Face, ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint());
			return LayerId;
		}

	private:
		TAttribute<EVoxelButtonLook> Look;
	};
}

void SVoxelTab::Construct(const FArguments& InArgs)
{
	OnClicked = InArgs._OnClicked;
	Usable = InArgs._Usable;
	const TAttribute<bool> Selected = InArgs._Selected;
	const TAttribute<bool> Danger = InArgs._Danger;
	auto LookNow = [this, Selected, Danger]()
	{
		if (!IsEnabled() || !Usable.Get())
		{
			return EVoxelButtonLook::Disabled;
		}
		if (Danger.Get())
		{
			return EVoxelButtonLook::Danger;
		}
		if (Selected.Get())
		{
			return EVoxelButtonLook::Active;
		}
		if (bHeld && IsHovered())
		{
			return EVoxelButtonLook::Pressed;
		}
		return IsHovered() ? EVoxelButtonLook::Hover : EVoxelButtonLook::Idle;
	};
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SVoxelButtonFace).Look_Lambda(LookNow)
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(InArgs._Label)
			.TextStyle(&FVoxelTheme::BodyText())
			.ColorAndOpacity_Lambda([this, Danger]()
			{
				if (!IsEnabled() || !Usable.Get())
				{
					return FVoxelTheme::FaintText();
				}
				return Danger.Get() ? FVoxelTheme::DangerText() : FVoxelTheme::Text();
			})
			.Margin(FMargin(FVoxelTheme::Px(FVoxelTheme::GapPixels), FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels)))
		]
	];
}

FReply SVoxelTab::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	if (!Usable.Get())
	{
		return FReply::Handled();
	}
	// Set first: the click may close the screen this button is on.
	bHeld = true;
	OnClicked.ExecuteIfBound();
	return FReply::Handled();
}

FReply SVoxelTab::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SVoxelTab::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bHeld = false;
	}
	return FReply::Unhandled();
}

void SVoxelTab::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseLeave(MouseEvent);
	bHeld = false;
}
