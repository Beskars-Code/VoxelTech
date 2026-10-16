#include "UI/Widgets/SVoxelPanel.h"

#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelPanel::Construct(const FArguments& InArgs)
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	ChildSlot
	[
		SNew(SVoxelBevel)
		.Style(EVoxelBevel::Raised)
		.Blur(true)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(Gap, Gap, Gap, 0.f)
			[
				SNew(STextBlock)
				.Text(InArgs._Title)
				.TextStyle(&FVoxelTheme::TitleText())
			]
			// Fills, so content can keep to the bottom when the panel is stretched beside a taller one.
			+ SVerticalBox::Slot().FillHeight(1.f).Padding(Gap)
			[
				InArgs._Content.Widget
			]
		]
	];
}
