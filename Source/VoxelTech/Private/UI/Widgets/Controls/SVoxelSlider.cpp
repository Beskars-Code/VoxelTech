#include "UI/Widgets/Controls/SVoxelSlider.h"

#include "UI/VoxelTheme.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelSlider::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
		[
			SNew(SSlider)
			.Style(&FVoxelTheme::SliderStyle())
			// The screen keeps the keyboard, so Esc still works while the handle is held.
			.IsFocusable(false)
			.MinValue(InArgs._MinValue)
			.MaxValue(InArgs._MaxValue)
			.StepSize(InArgs._StepSize)
			.MouseUsesStep(true)
			.Value(InArgs._Value)
			.OnValueChanged(InArgs._OnValueChanged)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FVoxelTheme::Px(FVoxelTheme::GapPixels), 0.f, 0.f, 0.f)
		[
			SNew(SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::SliderValuePixels))
			[
				SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).Justification(ETextJustify::Right).Text(InArgs._ValueText)
			]
		]
	];
}
