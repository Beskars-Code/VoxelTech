#include "UI/Widgets/Controls/SVoxelChoice.h"

#include "UI/VoxelTheme.h"
#include "UI/Widgets/Controls/SVoxelTab.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelChoice"

void SVoxelChoice::Construct(const FArguments& InArgs)
{
	const FOnVoxelChoiceStep OnStep = InArgs._OnStep;
	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab).Label(LOCTEXT("Back", "‹")).OnClicked(FSimpleDelegate::CreateLambda([OnStep]() { OnStep.ExecuteIfBound(-1); }))
		]
		+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).Text(InArgs._Value)
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab).Label(LOCTEXT("On", "›")).OnClicked(FSimpleDelegate::CreateLambda([OnStep]() { OnStep.ExecuteIfBound(1); }))
		]
	];
}

#undef LOCTEXT_NAMESPACE
