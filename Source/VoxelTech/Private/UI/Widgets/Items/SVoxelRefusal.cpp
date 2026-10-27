#include "UI/Widgets/Items/SVoxelRefusal.h"

#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelRefusal::Construct(const FArguments& InArgs)
{
	const TWeakObjectPtr<UVoxelItemsSubsystem> Items = InArgs._Items;
	const auto Refusal = [Items]() { return Items.IsValid() ? Items->GetLastRefusal() : FText::GetEmpty(); };
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(0.f)
		.Visibility_Lambda([Refusal]() { return Refusal().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
		[
			SNew(STextBlock)
			.Text_Lambda(Refusal)
			.TextStyle(&FVoxelTheme::BodyText())
			.ColorAndOpacity(FVoxelTheme::RefusalText())
			.AutoWrapText(true)
		]
	];
}
