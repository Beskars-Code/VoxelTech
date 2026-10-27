#include "UI/Widgets/Items/SVoxelSlotGrid.h"

#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Items/SVoxelItemSlot.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** A slot's click: the grid's OnSlotClicked for that slot, or unbound for the server's quick move. */
	FSimpleDelegate ClickOf(const FOnVoxelSlotClicked& OnSlotClicked, int32 Slot)
	{
		return OnSlotClicked.IsBound()
			? FSimpleDelegate::CreateLambda([OnSlotClicked, Slot]() { OnSlotClicked.Execute(static_cast<uint32>(Slot)); })
			: FSimpleDelegate();
	}
}

void SVoxelSlotGrid::Construct(const FArguments& InArgs)
{
	const UVoxelItemsSubsystem* Items = InArgs._Items.Get();
	const int32 Size = InArgs._Container && Items ? Items->ContainerSize(*InArgs._Container) : 0;
	if (Size == 0)
	{
		// Containers arrive from the server just after connecting.
		ChildSlot
		[
			SNew(STextBlock)
			.Text(NSLOCTEXT("VoxelUI", "ContainerNotReady", "Still arriving from the server. Close and open again."))
			.TextStyle(&FVoxelTheme::BodyText())
			.ColorAndOpacity(FVoxelTheme::FaintText())
		];
		return;
	}
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel);
	const int32 Columns = FMath::Max(1, InArgs._Columns);
	const TAttribute<int32> Selected = InArgs._Selected;
	for (int32 Slot = 0; Slot < Size; ++Slot)
	{
		Grid->AddSlot(Slot % Columns, Slot / Columns)
		[
			SNew(SVoxelItemSlot)
			.Items(InArgs._Items)
			.Container(InArgs._Container)
			.Slot(static_cast<uint32>(Slot))
			.EmptyLabel(InArgs._EmptyLabel)
			.OnClicked(ClickOf(InArgs._OnSlotClicked, Slot))
			.CornerLabel(InArgs._Numbered ? FText::AsNumber(Slot + 1) : FText::GetEmpty())
			.Selected_Lambda([Selected, Slot]() { return Selected.Get() == Slot; })
			.OnHovered(FSimpleDelegate::CreateLambda([OnSlotHovered = InArgs._OnSlotHovered, Slot]() { OnSlotHovered.ExecuteIfBound(static_cast<uint32>(Slot)); }))
			.OnUnhovered(FSimpleDelegate::CreateLambda([OnSlotUnhovered = InArgs._OnSlotUnhovered, Slot]() { OnSlotUnhovered.ExecuteIfBound(static_cast<uint32>(Slot)); }))
		];
	}
	ChildSlot[Grid];
}
