#include "UI/Widgets/SVoxelKeyHint.h"

#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelKeyHint::Construct(const FArguments& InArgs)
{
	const float Padding = FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels);
	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Key)
			.Padding(FMargin(Padding * 2.f, 0.f))
			[
				SNew(STextBlock).Text(InArgs._Key).TextStyle(&FVoxelTheme::LabelText())
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(Padding * 2.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock).Text(InArgs._Action).TextStyle(&FVoxelTheme::BodyText()).ColorAndOpacity(FVoxelTheme::FaintText())
		]
	];
}
