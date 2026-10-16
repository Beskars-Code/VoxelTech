#include "UI/Widgets/SVoxelTab.h"

#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelTab::Construct(const FArguments& InArgs)
{
	OnClicked = InArgs._OnClicked;
	const TAttribute<bool> Selected = InArgs._Selected;
	ChildSlot
	[
		SNew(SVoxelBevel)
		.Style_Lambda([Selected]() { return Selected.Get() ? EVoxelBevel::Inset : EVoxelBevel::Raised; })
		[
			SNew(STextBlock)
			.Text(InArgs._Label)
			.TextStyle(&FVoxelTheme::BodyText())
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
	OnClicked.ExecuteIfBound();
	return FReply::Handled();
}

FReply SVoxelTab::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return OnMouseButtonDown(MyGeometry, MouseEvent);
}
