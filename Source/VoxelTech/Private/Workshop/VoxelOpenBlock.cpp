#include "Workshop/VoxelOpenBlock.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "ModuleBindings/Tables/BlockEntityTable.g.h"

namespace
{
	/** How far from the block the player may go before its screen closes, in blocks: a little past their reach. */
	constexpr double KeepOpenBlocks = 6.0;

	UDbConnection* ConnectionOf(const UWorld& World)
	{
		const UGameInstance* GameInstance = World.GetGameInstance();
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}
}

bool FVoxelOpenBlock::IsInReach(const UWorld& World) const
{
	UDbConnection* Db = ConnectionOf(World);
	const APlayerController* Controller = World.GetFirstPlayerController();
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	// A broken block's row goes with it.
	if (!Db || !Pawn || Db->Db->BlockEntity->Id->Find(Entity).Id != Entity)
	{
		return false;
	}
	const FVector Eyes = FVoxelMotion::FromUnreal(Pawn->GetPawnViewLocation());
	return FVector::DistSquared(Eyes, FVector(Block) + FVector(0.5)) <= FMath::Square(KeepOpenBlocks);
}
