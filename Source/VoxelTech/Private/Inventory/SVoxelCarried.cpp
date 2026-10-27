#include "Inventory/SVoxelCarried.h"

#include "Building/VoxelBuildingComponent.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Items/SVoxelSlotGrid.h"
#include "Widgets/SBoxPanel.h"

void SVoxelCarried::Construct(const FArguments& InArgs)
{
	const UVoxelItemsSubsystem* Items = InArgs._Items.Get();
	const TOptional<uint64> Backpack = Items ? Items->FindContainer(EContainerKindType::Backpack) : TOptional<uint64>();
	const TOptional<uint64> Belt = Items ? Items->FindContainer(EContainerKindType::Hotbar) : TOptional<uint64>();
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeGrid(InArgs, Backpack, false)
		]
		// The belt sits a little apart under the backpack.
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f, 0.f)
		[
			MakeGrid(InArgs, Belt, true)
		]
	];
}

TSharedRef<SWidget> SVoxelCarried::MakeGrid(const FArguments& InArgs, const TOptional<uint64>& Container, bool bBelt) const
{
	const uint64 Id = Container.Get(0);
	const FOnVoxelCarriedSlot OnHovered = InArgs._OnSlotHovered;
	const FSimpleDelegate OnUnhovered = InArgs._OnSlotUnhovered;
	const FOnVoxelCarriedSlot OnClicked = InArgs._OnSlotClicked;
	const TWeakObjectPtr<UVoxelBuildingComponent> Building = InArgs._Building;
	return SNew(SVoxelSlotGrid)
		.Items(InArgs._Items)
		.Container(Container)
		.Columns(FVoxelTheme::CarryColumns)
		.Numbered(bBelt)
		.Selected_Lambda([Building, bBelt]() { return bBelt && Building.IsValid() ? Building->GetSelectedSlot() : INDEX_NONE; })
		.OnSlotHovered(FOnVoxelSlotHovered::CreateLambda([OnHovered, Id](uint32 Slot) { OnHovered.ExecuteIfBound(Id, Slot); }))
		.OnSlotUnhovered(FOnVoxelSlotHovered::CreateLambda([OnUnhovered](uint32 Slot) { OnUnhovered.ExecuteIfBound(); }))
		// Left unbound, the slots do the server's quick move.
		.OnSlotClicked(OnClicked.IsBound()
			? FOnVoxelSlotClicked::CreateLambda([OnClicked, Id](uint32 Slot) { OnClicked.Execute(Id, Slot); })
			: FOnVoxelSlotClicked());
}
