#include "Workshop/VoxelBlockScreens.h"

#include "Building/VoxelBuildingComponent.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Inventory/VoxelInventoryScreen.h"
#include "Items/VoxelItemsSubsystem.h"
#include "ModuleBindings/Tables/BlockEntityTable.g.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelScreenSubsystem.h"
#include "Workshop/VoxelBlockScreen.h"
#include "Workshop/VoxelChestSlots.h"
#include "Workshop/VoxelMachineSlots.h"
#include "Workshop/VoxelOpenBlock.h"

namespace
{
	/** The server's block_entity row for the block at Block in the player's world, once it has arrived. */
	TOptional<FVoxelOpenBlock> FindEntity(const UWorld& World, const FIntVector& Block)
	{
		const UVoxelConnectionSubsystem* Connection = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
		UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
		const uint32 WorldId = World.GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldId();
		const TArray<FBlockEntityType> Rows = Db ? Db->Db->BlockEntity->ByPosition->Filter(WorldId, Block.X, Block.Y, Block.Z) : TArray<FBlockEntityType>();
		return Rows.IsEmpty() ? TOptional<FVoxelOpenBlock>() : TOptional<FVoxelOpenBlock>(FVoxelOpenBlock{Rows[0].Id, Block});
	}

	ULocalPlayer* LocalPlayerOf(const UVoxelBuildingComponent& Building)
	{
		const APawn* Pawn = Cast<APawn>(Building.GetOwner());
		const APlayerController* Controller = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
		return Controller ? Controller->GetLocalPlayer() : nullptr;
	}

	TSharedRef<FVoxelScreen> MakeScreen(UWorld& World, UVoxelBuildingComponent& Building, const FVoxelOpenBlock& Opened, const FVoxelBlockUse& Use,
		const FString& Variant)
	{
		switch (Use.Opens)
		{
		case EVoxelOpens::Workbench:
			return MakeShared<FVoxelInventoryScreen>(World, &Building, Opened);
		case EVoxelOpens::Machine:
			return MakeShared<FVoxelBlockScreen>(World, &Building, Opened, FText::FromString(Use.MachineName),
				MakeUnique<FVoxelMachineSlots>(World, Opened.Entity));
		default:
			// Storage, titled with the block's name ("Chest").
			return MakeShared<FVoxelBlockScreen>(World, &Building, Opened, World.GetSubsystem<UVoxelItemsSubsystem>()->ItemName(Variant),
				MakeUnique<FVoxelChestSlots>(World.GetSubsystem<UVoxelItemsSubsystem>(), Opened.Entity));
		}
	}
}

bool VoxelBlockScreens::Open(UVoxelBuildingComponent& Building, const FIntVector& Block)
{
	UWorld* World = Building.GetWorld();
	const FVoxelGameplayCore* Core = World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const uint16 Number = World->GetSubsystem<UVoxelTerrainSubsystem>()->BlockAt(Block);
	const TOptional<FVoxelBlockUse> Use = Core ? Core->BlockUse(Number) : TOptional<FVoxelBlockUse>();
	if (!Use || Use->Opens == EVoxelOpens::Nothing)
	{
		return false;
	}
	const TOptional<FVoxelOpenBlock> Opened = FindEntity(*World, Block);
	ULocalPlayer* Player = LocalPlayerOf(Building);
	if (Opened && Player)
	{
		Player->GetSubsystem<UVoxelScreenSubsystem>()->Open(MakeScreen(*World, Building, *Opened, *Use, Core->Variant(Number)), FKey());
	}
	return true;
}
