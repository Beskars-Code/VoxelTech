#include "UI/Widgets/SVoxelProgressBar.h"

#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

void SVoxelProgressBar::Construct(const FArguments& InArgs)
{
	const TAttribute<float> Done = InArgs._Done;
	const TAttribute<FLinearColor> Color = InArgs._Color.IsSet() ? InArgs._Color : TAttribute<FLinearColor>(FVoxelTheme::ProgressBar());
	const float Thickness = FVoxelTheme::Px(InArgs._Thickness.Get(FVoxelTheme::ProgressBarPixels));
	const TAttribute<float> Filled = TAttribute<float>::CreateLambda([Done]() { return FMath::Clamp(Done.Get(), 0.f, 1.f); });
	const TAttribute<float> Left = TAttribute<float>::CreateLambda([Done]() { return 1.f - FMath::Clamp(Done.Get(), 0.f, 1.f); });
	const TSharedRef<SWidget> Fill = SNew(SImage)
		.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
		.ColorAndOpacity_Lambda([Color]() { return FSlateColor(Color.Get()); });
	if (InArgs._Orientation == Orient_Vertical)
	{
		// Standing, it fills from the bottom up.
		ChildSlot
		[
			SNew(SBox)
			.WidthOverride(Thickness)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(Left)
				+ SVerticalBox::Slot().FillHeight(Filled)[Fill]
			]
		];
		return;
	}
	ChildSlot
	[
		SNew(SBox)
		.HeightOverride(Thickness)
		[
			SNew(SOverlay)
			// The track, so the part not done yet still reads over any background.
			+ SOverlay::Slot()
			[
				SNew(SImage).Image(FCoreStyle::Get().GetBrush("GenericWhiteBox")).ColorAndOpacity(FVoxelTheme::Outline().CopyWithNewOpacity(0.75f))
			]
			+ SOverlay::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(Filled)[Fill]
				+ SHorizontalBox::Slot().FillWidth(Left)
			]
		]
	];
}
