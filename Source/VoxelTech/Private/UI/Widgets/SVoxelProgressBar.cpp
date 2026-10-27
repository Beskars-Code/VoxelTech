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
	ChildSlot
	[
		SNew(SBox)
		.HeightOverride(FVoxelTheme::Px(InArgs._Thickness.Get(FVoxelTheme::ProgressBarPixels)))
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
				+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Done]() { return FMath::Clamp(Done.Get(), 0.f, 1.f); }))
				[
					SNew(SImage).Image(FCoreStyle::Get().GetBrush("GenericWhiteBox")).ColorAndOpacity(InArgs._Color.Get(FVoxelTheme::ProgressBar()))
				]
				+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Done]() { return 1.f - FMath::Clamp(Done.Get(), 0.f, 1.f); }))
			]
		]
	];
}
