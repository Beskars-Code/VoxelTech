#include "UI/Widgets/Controls/SVoxelTab.h"

#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelTab::Construct(const FArguments& InArgs)
{
	OnClicked = InArgs._OnClicked;
	Usable = InArgs._Usable;
	const TAttribute<bool> Selected = InArgs._Selected;
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SVoxelBevel)
			.Style_Lambda([Selected]() { return Selected.Get() ? EVoxelBevel::Inset : EVoxelBevel::Raised; })
			[
				SNew(STextBlock)
				.Text(InArgs._Label)
				.TextStyle(&FVoxelTheme::BodyText())
				.ColorAndOpacity_Lambda([this]() { return FSlateColor(Usable.Get() ? FVoxelTheme::Text() : FVoxelTheme::FaintText()); })
				.Margin(FMargin(FVoxelTheme::Px(FVoxelTheme::GapPixels), FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels)))
			]
		]
		// Lit under the pointer like a slot, so it reads as something to click.
		+ SOverlay::Slot()
		[
			SNew(SImage)
			.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
			.ColorAndOpacity(FVoxelTheme::HoverOverlay())
			.Visibility_Lambda([this]() { return IsHovered() && Usable.Get() ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
		]
	];
}

FReply SVoxelTab::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	if (Usable.Get())
	{
		OnClicked.ExecuteIfBound();
	}
	return FReply::Handled();
}

FReply SVoxelTab::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return OnMouseButtonDown(MyGeometry, MouseEvent);
}
