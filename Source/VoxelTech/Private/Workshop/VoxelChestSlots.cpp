#include "Workshop/VoxelChestSlots.h"

#include "Inventory/VoxelItemKeys.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Items/SVoxelSlotGrid.h"

FVoxelChestSlots::FVoxelChestSlots(TWeakObjectPtr<UVoxelItemsSubsystem> InItems, uint64 InEntity) : Items(InItems), Entity(InEntity)
{
}

TSharedRef<SWidget> FVoxelChestSlots::Build(const TSharedRef<FVoxelItemKeys>& Keys)
{
	Storage = Items.IsValid() ? Items->FindBlockContainer(Entity, ESlotRoleType::Storage) : TOptional<uint64>();
	return SNew(SVoxelSlotGrid)
		.Items(Items)
		.Container(Storage)
		.Columns(FVoxelTheme::CarryColumns)
		.OnSlotHovered(FOnVoxelSlotHovered::CreateSP(Keys, &FVoxelItemKeys::PointAtSlot, Storage))
		.OnSlotUnhovered(FOnVoxelSlotHovered::CreateSP(Keys, &FVoxelItemKeys::LeaveSlot));
}
